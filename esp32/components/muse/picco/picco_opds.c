/*
 * BOOX Picco — OPDS 1.2 Catalog Browser & Direct Downloader.
 */

#include "picco_opds.h"
#include "picco_opds_parse.h"
#include "picco_hw.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "picco_http.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "picco.opds";

static EXT_RAM_BSS_ATTR picco_opds_server_t s_servers[PICCO_OPDS_MAX_SERVERS];
static int s_server_count;
static int s_sources_bad;
bool picco_opds_add_server(const char *name, const char *url,
                           const char *search_tmpl);
int picco_opds_sources_bad(void) { return s_sources_bad; }

/* Default search template "<url>/search?query={q}": only when it fits
 * whole (a truncated template searches the wrong path), and without
 * doubling the slash when the catalog URL already ends in one. */
static bool opds_default_tmpl(const char *url, char *out, size_t cap)
{
    size_t ul = strlen(url);
    while (ul > 0 && url[ul - 1] == '/') ul--;
    int w = snprintf(out, cap, "%.*s/search?query={q}", (int)ul, url);
    return w >= 0 && (size_t)w < cap;
}

void picco_opds_init(void)
{
    s_server_count = 0;
    s_sources_bad = 0;

    /* Built-in legitimate public-domain OPDS catalogs */
    /* Gutenberg first: biggest free catalog, no account. Then
     * Standard Ebooks new releases, Open Library/Archive public
     * domain, and Wikisource featured texts (all free/community). */
    strlcpy(s_servers[s_server_count].name, "Project Gutenberg", sizeof(s_servers[0].name));
    strlcpy(s_servers[s_server_count].url, "https://www.gutenberg.org/ebooks.opds/", sizeof(s_servers[0].url));
    strlcpy(s_servers[s_server_count].search_tmpl, "https://www.gutenberg.org/ebooks/search.opds/?query={q}",
            sizeof(s_servers[0].search_tmpl));
    s_server_count++;

    /* Standard Ebooks: the OPDS feed is Patrons-only (401), but the
     * New Releases Atom feed is open to everyone and carries direct
     * epub enclosures. No search template: newest only, honestly. */
    strlcpy(s_servers[s_server_count].name, "Standard Ebooks (New)", sizeof(s_servers[0].name));
    strlcpy(s_servers[s_server_count].url, "https://standardebooks.org/feeds/atom/new-releases", sizeof(s_servers[0].url));
    s_servers[s_server_count].search_tmpl[0] = '\0';
    s_server_count++;

    /* Open Library / Internet Archive OPDS 2.0 JSON. Search is
     * pinned to ebook_access:public (free/public-domain); the
     * parser also drops borrow-only offers from browse feeds. */
    strlcpy(s_servers[s_server_count].name, "Open Library (Archive)", sizeof(s_servers[0].name));
    strlcpy(s_servers[s_server_count].url, "https://openlibrary.org/opds/", sizeof(s_servers[0].url));
    strlcpy(s_servers[s_server_count].search_tmpl,
            "https://openlibrary.org/opds/search?query={q}%20ebook_access%3Apublic&limit=24",
            sizeof(s_servers[0].search_tmpl));
    s_server_count++;

    /* Wikisource: community-proofread texts. Browse = Featured
     * texts category, search = MediaWiki opensearch; downloads are
     * generated epubs from WS Export. */
    strlcpy(s_servers[s_server_count].name, "Wikisource (Featured)", sizeof(s_servers[0].name));
    strlcpy(s_servers[s_server_count].url,
            "https://en.wikisource.org/w/api.php?action=query&list=categorymembers&cmtitle=Category:Featured_texts&cmlimit=50&format=json",
            sizeof(s_servers[0].url));
    strlcpy(s_servers[s_server_count].search_tmpl,
            "https://en.wikisource.org/w/api.php?action=opensearch&search={q}&limit=24&namespace=0&format=json",
            sizeof(s_servers[0].search_tmpl));
    s_server_count++;

    /* Custom catalogs (Harry): /sdcard/.picco_state/sources.txt,
     * one per line "Name|https://host/opds" with optional third
     * field search template containing {q}; # comments. https
     * only, except http on LAN hosts (Calibre/Komga at home).
     * Malformed lines counted for a Catalog toast, never fatal. */
    {
        FILE *sf = fopen("/sdcard/.picco_state/sources.txt", "rb");
        if (sf) {
            char line[512];
            while (fgets(line, sizeof(line), sf)) {
                char *nl = strpbrk(line, "\r\n");
                if (nl) *nl = '\0';
                char *t = line;
                while (*t == ' ' || *t == '\t') t++;
                if (!*t || *t == '#') continue;
                char *bar = strchr(t, '|');
                if (!bar || bar == t) { s_sources_bad++; continue; }
                *bar = '\0';
                char *url = bar + 1;
                char *bar2 = strchr(url, '|');
                char *tmpl = NULL;
                if (bar2) { *bar2 = '\0'; tmpl = bar2 + 1; }
                if (!picco_opds_url_allowed(url)) {
                    s_sources_bad++;
                    continue;
                }
                if (!picco_opds_add_server(t, url,
                                           tmpl && tmpl[0] ? tmpl : NULL))
                    s_sources_bad++;
            }
            fclose(sf);
            if (s_sources_bad)
                ESP_LOGW(TAG, "sources.txt: %d malformed line(s) skipped",
                         s_sources_bad);
        }
    }

    /* Load additional user-configured OPDS servers (Calibre-Web, Komga, Kavita) from SD */
    FILE *f = fopen("/sdcard/picco_config.json", "rb");
    if (!f) return;
    long sz = -1;
    if (fseek(f, 0, SEEK_END) == 0) sz = ftell(f);
    if (fseek(f, 0, SEEK_SET) != 0) sz = -1;
    if (sz > 0 && sz < 16384) {
        char *buf = (char *)heap_caps_malloc((size_t)sz + 1,
                                             MALLOC_CAP_SPIRAM |
                                                 MALLOC_CAP_8BIT);
        if (buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
            buf[sz] = '\0';
            cJSON *root = cJSON_Parse(buf);
            cJSON *arr = root ? cJSON_GetObjectItem(root, "opds_servers") : NULL;
            if (cJSON_IsArray(arr)) {
                int n = cJSON_GetArraySize(arr);
                for (int i = 0; i < n && s_server_count < PICCO_OPDS_MAX_SERVERS; ++i) {
                    cJSON *it = cJSON_GetArrayItem(arr, i);
                    cJSON *nm = cJSON_GetObjectItem(it, "name");
                    cJSON *ur = cJSON_GetObjectItem(it, "url");
                    cJSON *tm = cJSON_GetObjectItem(it, "search_tmpl");
                    if (!cJSON_IsString(tm))
                        tm = cJSON_GetObjectItem(it, "search");
                    /* Skip URLs that don't fit rather than truncating into
                     * a wrong host/path. */
                    bool tmpl_ok = false;
                    if (cJSON_IsString(ur)) {
                        if (cJSON_IsString(tm) && tm->valuestring[0] &&
                            strlen(tm->valuestring) < sizeof(s_servers[0].search_tmpl) &&
                            picco_opds_url_allowed(tm->valuestring) &&
                            strstr(tm->valuestring, "{q}")) {
                            strlcpy(s_servers[s_server_count].search_tmpl,
                                    tm->valuestring,
                                    sizeof(s_servers[s_server_count].search_tmpl));
                            tmpl_ok = true;
                        } else { /* invalid tmpl: default, don't drop catalog */
                            tmpl_ok = opds_default_tmpl(
                                ur->valuestring,
                                s_servers[s_server_count].search_tmpl,
                                sizeof(s_servers[s_server_count].search_tmpl));
                        }
                    }
                    if (cJSON_IsString(nm) && cJSON_IsString(ur) && tmpl_ok &&
                        strlen(ur->valuestring) < sizeof(s_servers[0].url) &&
                        picco_opds_url_allowed(ur->valuestring)) {
                        bool dup = false;
                        for (int k = 0; k < s_server_count; k++)
                            if (!strcmp(s_servers[k].url, ur->valuestring))
                                dup = true;
                        if (dup) continue;
                        strlcpy(s_servers[s_server_count].name, nm->valuestring, sizeof(s_servers[0].name));
                        picco_opds_trim_utf8(s_servers[s_server_count].name);
                        picco_opds_clean_text(s_servers[s_server_count].name);
                        if (!s_servers[s_server_count].name[0]) continue;
                        strlcpy(s_servers[s_server_count].url, ur->valuestring, sizeof(s_servers[0].url));
                        s_server_count++;
                    }
                }
            }
            if (root) cJSON_Delete(root);
        }
        free(buf);
    }
    fclose(f);
}

bool picco_opds_add_server(const char *name, const char *url, const char *search_tmpl)
{
    if (!name || !url || !url[0] || s_server_count >= PICCO_OPDS_MAX_SERVERS) return false;
    /* Skip over-long URLs rather than truncating into a wrong host/path. */
    if (strlen(url) >= sizeof(s_servers[0].url) || !picco_opds_url_allowed(url)) return false;
    if (search_tmpl && search_tmpl[0] &&
        (strlen(search_tmpl) >= sizeof(s_servers[0].search_tmpl) ||
         !picco_opds_url_allowed(search_tmpl) || !strstr(search_tmpl, "{q}")))
        return false;   /* no {q}: search would hit the wrong URL */
    for (int i = 0; i < s_server_count; ++i) {
        if (strcmp(s_servers[i].url, url) == 0) return false;   /* already there */
    }
    picco_opds_server_t *s = &s_servers[s_server_count];
    if (search_tmpl && search_tmpl[0])
        strlcpy(s->search_tmpl, search_tmpl, sizeof(s->search_tmpl));
    else if (!opds_default_tmpl(url, s->search_tmpl, sizeof(s->search_tmpl)))
        return false;
    strlcpy(s->name, name, sizeof(s->name));
    picco_opds_trim_utf8(s->name);
    picco_opds_clean_text(s->name);
    if (!s->name[0]) return false;   /* a blank catalog button */
    strlcpy(s->url, url, sizeof(s->url));
    s_server_count++;
    return true;
}

int picco_opds_server_count(void) { return s_server_count; }

const picco_opds_server_t *picco_opds_get_server(int idx)
{
    if (idx < 0 || idx >= s_server_count) return NULL;
    return &s_servers[idx];
}

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    int64_t deadline_us;   /* whole-fetch wall clock (see fetch) */
    bool timed_out;
} opds_buf_t;

static esp_err_t opds_http_ev(esp_http_client_event_t *evt)
{
    opds_buf_t *b = (opds_buf_t *)evt->user_data;
    if (!b) return ESP_OK;
    /* Every event, not just data: a trickling header/body stream
     * keeps resetting the per-op timeout, so only the wall clock
     * ends it. Expiry is flagged so the retry loop below does not
     * spend the same budget again on a fresh attempt. */
    if (picco_http_deadline_expired(b->deadline_us)) {
        b->timed_out = true;
        return ESP_ERR_TIMEOUT;
    }
    if (evt->event_id != HTTP_EVENT_ON_DATA || evt->data_len <= 0) return ESP_OK;
    if (picco_http_is_redirect(evt->client)) return ESP_OK;
    if (b->len + evt->data_len + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 16384;
        while (nc < b->len + evt->data_len + 1) nc *= 2;
        /* 512 KB: OPDS2 JSON publications carry subjects/covers
         * and a 24-result Archive search outgrows the old 256 KB. */
        if (nc > 512 * 1024) return ESP_ERR_NO_MEM;
        char *nb = (char *)heap_caps_realloc(b->buf, nc, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!nb) return ESP_ERR_NO_MEM;
        b->buf = nb;
        b->cap = nc;
    }
    memcpy(b->buf + b->len, evt->data, evt->data_len);
    b->len += evt->data_len;
    b->buf[b->len] = '\0';
    return ESP_OK;
}

/* Find "<name" where the next char ends the tag name, so "<titles>"
 * or "<linkfoo>" never matches "<title"/"<link". */
static const char *find_tag(const char *p, const char *end,
                            const char *open_tag)
{
    size_t tl = strlen(open_tag);
    while ((p = strstr(p, open_tag)) != NULL && p + tl <= end) {
        char c = p[tl];
        if (c == '>' || c == ' ' || c == '\t' || c == '\n' ||
            c == '\r' || c == '/')
            return p;
        p += tl;
    }
    return NULL;
}

static void extract_tag(const char *start, const char *end, const char *open_tag, const char *close_tag,
                        char *out, size_t cap)
{
    out[0] = '\0';
    const char *a = find_tag(start, end, open_tag);
    if (!a || a >= end) return;
    a = strchr(a, '>');
    if (!a || a >= end) return;
    a++;
    const char *b = strstr(a, close_tag);
    if (!b || b > end) return;
    if (strncmp(a, "<![CDATA[", 9) == 0) {
        a += 9;
        const char *cd = strstr(a, "]]>");
        if (cd && cd < b) b = cd;
    }
    size_t n = (size_t)(b - a);
    if (n >= cap) n = cap - 1;
    memcpy(out, a, n);
    out[n] = '\0';
    picco_opds_trim_utf8(out);
    picco_opds_xml_decode(out);
}

/* Returns false if the value would truncate (caller skips the link:
 * a truncated signed href fetches the wrong thing). */
static bool extract_attr(const char *tag_start, const char *tag_end, const char *attr, char *out, size_t cap)
{
    out[0] = '\0';
    size_t alen = strlen(attr);
    const char *p = tag_start;
    while ((p = strstr(p, attr)) != NULL && p < tag_end) {
        /* Require a word boundary so data-href= / values containing
         * href= don't match. */
        if (p > tag_start && (p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n' || p[-1] == '\r')) break;
        p += alen;
    }
    if (!p || p >= tag_end) return true;
    p += alen;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '=') return true;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    char q = *p;
    if (q != '"' && q != '\'') return true;
    p++;
    const char *e = strchr(p, q);
    if (!e || e > tag_end) return true;
    size_t n = (size_t)(e - p);
    if (n >= cap) return false;
    memcpy(out, p, n);
    out[n] = '\0';
    picco_opds_xml_decode(out);
    return true;
}

esp_err_t picco_opds_fetch(const char *url, picco_opds_entry_t *out, int max_out, int *out_count)
{
    if (!url || !out || !out_count || max_out <= 0) return ESP_ERR_INVALID_ARG;
    *out_count = 0;

    /* HTTP 0 = transport failure: retry 3 tries with backoff (same
     * as MangaDex); a real status is reported at once. */
    static const char *alpn[] = {"http/1.1", NULL};
    opds_buf_t body = {0};
    char final_url[640];
    strlcpy(final_url, url, sizeof(final_url));
    /* One budget for the whole fetch, retries included: 256 KB cap
     * at a slow-but-real rate plus redirect hops fits in 120 s,
     * while three trickling attempts would otherwise hold the
     * heavy slot for as long as the server cares to drip. */
    int64_t deadline_us = picco_http_deadline_in_ms(120000);
    for (int attempt = 0; attempt < 3; attempt++) {
        if (attempt) vTaskDelay(pdMS_TO_TICKS(attempt == 1 ? 800 : 2000));
        free(body.buf);
        memset(&body, 0, sizeof(body));
        body.deadline_us = deadline_us;
        esp_http_client_config_t cfg = {
            .url = url,
            .event_handler = opds_http_ev,
            .user_data = &body,
            .user_agent = "PiccoMuse/0.1 (BOOX Picco e-reader)",
            .crt_bundle_attach = esp_crt_bundle_attach,
            .alpn_protos = alpn,
            .buffer_size = 8192,
            .buffer_size_tx = 4096,
            .timeout_ms = 30000,
            .max_redirection_count = 5,
        };
        esp_http_client_handle_t cli = esp_http_client_init(&cfg);
        if (!cli) { free(body.buf); return ESP_ERR_NO_MEM; }
        esp_err_t err = esp_http_client_perform(cli);
        int code = esp_http_client_get_status_code(cli);
        /* Relative hrefs resolve against where redirects landed,
         * not the pre-redirect catalog URL. */
        if (err == ESP_OK && code == 200) {
            char got[640];
            if (esp_http_client_get_url(cli, got, sizeof(got)) == ESP_OK &&
                picco_opds_url_ok(got))
                strlcpy(final_url, got, sizeof(final_url));
        }
        esp_http_client_cleanup(cli);
        if (err == ESP_OK && code == 200 && body.buf) break;
        ESP_LOGW(TAG, "fetch try %d %s: %s, HTTP %d", attempt + 1, url,
                 esp_err_to_name(err), code);
        /* Deadline expiry is never retryable: the budget is spent,
         * and a fresh attempt against a trickling server just
         * spends it again. A 200 cut short by the deadline lands
         * here too (err != ESP_OK), not in the success break. */
        bool retryable = !body.timed_out &&
                         !picco_http_deadline_expired(deadline_us) &&
                         (code == 0 || code == 429 || code == 502 ||
                          code == 503 || code == 504);
        if (!retryable || attempt == 2) {
            bool timed_out = body.timed_out ||
                             picco_http_deadline_expired(deadline_us);
            free(body.buf);
            if (timed_out) return ESP_ERR_TIMEOUT;
            return code == 401 || code == 403 ? ESP_ERR_NOT_ALLOWED
                                              : ESP_FAIL;
        }
    }

    if (!picco_opds_body_is_feed(body.buf)) {
        /* HTTP 200 but error JSON / HTML login / truncated feed:
         * a fetch failure, not "No results". */
        ESP_LOGW(TAG, "fetch %s: 200 but not a feed", url);
        free(body.buf);
        return ESP_FAIL;
    }
    /* JSON catalogs: Open Library OPDS 2.0, Wikisource MediaWiki.
     * Entry layouts are identical, so parse straight into out. */
    _Static_assert(sizeof(picco_opds2_entry_t) == sizeof(picco_opds_entry_t),
                   "opds entry layout");
    {
        const char *j = body.buf;
        while (*j == ' ' || *j == '\t' || *j == '\n' || *j == '\r') j++;
        if (*j == '{' || *j == '[') {
            int count = picco_opds2_parse(body.buf, final_url,
                                          (picco_opds2_entry_t *)out,
                                          max_out);
            if (count == 0)
                count = picco_wikisource_parse(body.buf,
                                               (picco_opds2_entry_t *)out,
                                               max_out);
            free(body.buf);
            *out_count = count;
            ESP_LOGI(TAG, "JSON catalog fetched %d entries from %s",
                     count, url);
            return ESP_OK;
        }
    }

    const char *p = body.buf;
    int count = 0;
    while (count < max_out &&
           (p = find_tag(p, body.buf + body.len, "<entry")) != NULL) {
        const char *end = strstr(p, "</entry>");
        if (!end) break;

        picco_opds_entry_t *e = &out[count];
        memset(e, 0, sizeof(*e));
        extract_tag(p, end, "<title", "</title>", e->title, sizeof(e->title));
        extract_tag(p, end, "<name", "</name>", e->author, sizeof(e->author));
        picco_opds_clean_text(e->title);
        picco_opds_clean_text(e->author);

        /* Best-ranked readable download wins (open-access epub
         * over sample/borrow/DRM), then a real sub-feed link. */
        const char *lp = p;
        char fallback_href[224] = {0};
        char acq_href[224] = {0};
        int best_score = 0;
        while ((lp = find_tag(lp, end, "<link")) != NULL && lp < end) {
            const char *le = strchr(lp, '>');
            if (!le || le > end) break;
            char href[224], type[192], rel[192];
            bool fits = extract_attr(lp, le, "href", href, sizeof(href));
            extract_attr(lp, le, "type", type, sizeof(type));
            extract_attr(lp, le, "rel", rel, sizeof(rel));
            if (fits && href[0]) {
                int score = picco_opds_link_score(type, rel, href);
                char resolved[224];
                if (score > best_score &&
                    picco_opds_resolve(final_url, href, resolved,
                                       sizeof(resolved))) {
                    best_score = score;
                    strlcpy(acq_href, resolved, sizeof(acq_href));
                } else if (!fallback_href[0] &&
                           picco_opds_atom_fallback_ok(type, rel)) {
                    picco_opds_resolve(final_url, href, fallback_href,
                                       sizeof(fallback_href));
                }
            }
            lp = le + 1;
        }
        if (!e->href[0] && acq_href[0]) {
            strlcpy(e->href, acq_href, sizeof(e->href));
            e->is_download = true;
        }
        if (!e->href[0] && fallback_href[0]) {
            strlcpy(e->href, fallback_href, sizeof(e->href));
            e->is_download = false;
        }
        if (e->title[0] && e->href[0]) count++;
        p = end + 8;
    }

    free(body.buf);
    *out_count = count;
    ESP_LOGI(TAG, "OPDS fetched %d entries from %s", count, url);
    return ESP_OK;
}

static bool url_encode(const char *src, char *dst, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; src[i]; ++i) {
        if (j + 4 >= cap) { dst[j] = '\0'; return false; }
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.') {
            dst[j++] = (char)c;
        } else if (c == ' ') {
            /* %20, not '+': templates may put {q} in a path segment. */
            dst[j++] = '%'; dst[j++] = '2'; dst[j++] = '0';
        } else {
            dst[j++] = '%';
            dst[j++] = hex[c >> 4];
            dst[j++] = hex[c & 0x0F];
        }
    }
    dst[j] = '\0';
    return true;
}

esp_err_t picco_opds_search(int server_idx, const char *query,
                            picco_opds_entry_t *out, int max_out, int *out_count)
{
    const picco_opds_server_t *srv = picco_opds_get_server(server_idx);
    if (!srv || !query) return ESP_ERR_INVALID_ARG;
    if (!srv->search_tmpl[0]) return ESP_ERR_NOT_SUPPORTED;
    char enc[384];   /* 127-char query, percent-encoded */
    if (!url_encode(query, enc, sizeof(enc))) return ESP_ERR_INVALID_ARG;

    char url[640];
    const char *ph = strstr(srv->search_tmpl, "{q}");
    int w = ph ? snprintf(url, sizeof(url), "%.*s%s%s",
                          (int)(ph - srv->search_tmpl), srv->search_tmpl,
                          enc, ph + 3)
               : snprintf(url, sizeof(url), "%s?query=%s", srv->url, enc);
    if (w < 0 || (size_t)w >= sizeof(url)) return ESP_ERR_INVALID_ARG;
    return picco_opds_fetch(url, out, max_out, out_count);
}

/* Byte-for-byte identity: title+size alone declared a different
 * same-size book "already have" and never downloaded it. */
static bool opds_files_identical(const char *a, const char *b, size_t size)
{
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    if (!fa || !fb) {
        if (fa) fclose(fa);
        if (fb) fclose(fb);
        return false;
    }
    uint8_t *bufs = (uint8_t *)heap_caps_malloc(
        8192, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool same = bufs != NULL;
    size_t left = size;
    while (same && left > 0) {
        size_t take = left > 4096 ? 4096 : left;
        if (fread(bufs, 1, take, fa) != take ||
            fread(bufs + 4096, 1, take, fb) != take ||
            memcmp(bufs, bufs + 4096, take) != 0)
            same = false;
        left -= take;
    }
    free(bufs);
    fclose(fa);
    fclose(fb);
    return same;
}

esp_err_t picco_opds_download(const picco_opds_entry_t *entry, char *saved_path, size_t path_cap,
                              bool *already)
{
    if (already) *already = false;
    if (!entry || !entry->href[0] || !picco_sd_mounted()) return ESP_ERR_INVALID_STATE;

    const char *ext = picco_opds_download_ext(entry->href);
    bool is_cbz = strcmp(ext, "cbz") == 0;
    bool is_pdf = strcmp(ext, "pdf") == 0;
    char safe[64];
    size_t j = 0;
    bool any_alnum = false;
    for (size_t i = 0; entry->title[i] && j + 1 < sizeof(safe); ++i) {
        unsigned char c = (unsigned char)entry->title[i];
        if (isalnum(c) || c == '-' || c == '_') {
            safe[j++] = (char)c;
            if (isalnum(c)) any_alnum = true;
        } else if (j > 0 && safe[j - 1] != '_') {
            safe[j++] = '_'; /* collapse runs: CJK/punct -> one '_' */
        }
    }
    while (j > 0 && (safe[j - 1] == '_' || safe[j - 1] == '-')) j--;
    safe[j] = '\0';
    if (!any_alnum) {
        /* A title with no ASCII letters/digits (all CJK, say) would
         * collapse to the same name for every book: suffix a short
         * href hash so distinct downloads keep distinct files. */
        uint32_t h = 2166136261u;
        for (const char *p = entry->href; *p; ++p) { h ^= (uint8_t)*p; h *= 16777619u; }
        snprintf(safe, sizeof(safe), "download-%04lx",
                 (unsigned long)(h & 0xffff));
    }
    /* A book titled "CON"/"Aux" must not land as CON.epub, which
     * Windows can't create or show over USB drive mode. */
    if (picco_fat_reserved_base(safe, strlen(safe)))
        strlcat(safe, "_", sizeof(safe));

    char path[192];
    snprintf(path, sizeof(path), "/sdcard/%s/%s.%s",
             is_cbz ? "manga" : "books", safe, ext);

    static const char *dl_alpn[] = {"http/1.1", NULL};
    esp_http_client_config_t cfg = {
        .url = entry->href,
        .user_agent = "PiccoMuse/0.1 (BOOX Picco e-reader)",
        .alpn_protos = dl_alpn,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
        .timeout_ms = 30000,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) return ESP_ERR_NO_MEM;

    int64_t dl_start_us = esp_timer_get_time();
    int code = picco_http_open_follow(cli);   /* Gutenberg and others redirect downloads */
    if (code < 0) {
        esp_http_client_cleanup(cli);
        return ESP_FAIL;
    }
    if (code != 200) {
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        return ESP_FAIL;
    }

    /* Download to .part and rename on success, like sync: a truncated or
     * failed download must not leave a broken book, nor clobber a good
     * same-title copy already on the card. */
    char part_path[200];
    strlcpy(part_path, path, sizeof(part_path));
    strlcat(part_path, ".part", sizeof(part_path));
    mkdir(is_cbz ? "/sdcard/manga" : "/sdcard/books", 0777);   /* fresh card */
    FILE *f = fopen(part_path, "wb");
    if (!f) {
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        return ESP_FAIL;
    }
    int64_t want = esp_http_client_get_content_length(cli);
    /* A hostile/broken server must not stream until the card fills. */
    const size_t cap = 512u * 1024u * 1024u;
    if (want > (int64_t)cap) {
        fclose(f);
        remove(part_path);
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        return ESP_FAIL;
    }
    uint8_t *buf = (uint8_t *)heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t total = 0;
    int r = 0;
    bool ok = buf != NULL;
    /* EPUB/CBZ are zip containers, PDF starts %PDF: an HTML error
     * page served with HTTP 200 must not be saved as a broken book.
     * The magic check spans reads: a 1-byte first chunk is not a
     * rejection. */
    char magic[4] = {0, 0, 0, 0};
    size_t magic_want = is_pdf ? 4 : 2;
    size_t magic_got = 0;
    /* Scaled wall clock (~16 KiB/s floor, 5-30 min): a flat cap would
     * break a legit large CBZ on slow Wi-Fi, no cap let a trickling
     * server hold the heavy slot for hours. */
    int64_t dl_budget_us = want > 0 ? (want / 16384 + 60) * 1000000LL
                                    : 600000000LL;
    if (dl_budget_us < 300000000LL) dl_budget_us = 300000000LL;
    if (dl_budget_us > 1800000000LL) dl_budget_us = 1800000000LL;
    while (ok && (r = esp_http_client_read(cli, (char *)buf, 4096)) > 0) {
        if (esp_timer_get_time() - dl_start_us > dl_budget_us) { ok = false; break; }
        if (magic_got < magic_want) {
            size_t take = (size_t)r < magic_want - magic_got
                              ? (size_t)r : magic_want - magic_got;
            memcpy(magic + magic_got, buf, take);
            magic_got += take;
            if (magic_got == magic_want &&
                (is_pdf ? memcmp(magic, "%PDF", 4) != 0
                        : (magic[0] != 'P' || magic[1] != 'K'))) {
                ok = false;
                break;
            }
        }
        if (fwrite(buf, 1, (size_t)r, f) != (size_t)r) { ok = false; break; }
        total += (size_t)r;
        if (total > cap) { ok = false; break; }
    }
    if (r < 0) ok = false;
    bool complete = esp_http_client_is_complete_data_received(cli);
    free(buf);
    if (fclose(f) != 0) ok = false;
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    if (total == 0 || (want >= 0 && total != (size_t)want) ||
        (want < 0 && !complete)) ok = false;
    if (!ok) {
        remove(part_path);
        ESP_LOGW(TAG, "OPDS download failed (%u bytes): %s", (unsigned)total, path);
        return ESP_FAIL;
    }
    /* Resolve the destination by identity, not title+size: an
     * existing file only counts as "already have" when its bytes
     * match; a different same-title book keeps both copies under
     * a href-hash suffix (walking -2, -3... on hash collisions,
     * which used to overwrite via the .bak swap). */
    {
        uint32_t h = 2166136261u;
        for (const char *q = entry->href; *q; ++q) {
            h ^= (uint8_t)*q;
            h *= 16777619u;
        }
        bool placed = false;
        for (int cand = 0; cand < 10 && !placed; cand++) {
            char dest[192];
            if (cand == 0)
                strlcpy(dest, path, sizeof(dest));
            else if (cand == 1)
                snprintf(dest, sizeof(dest), "/sdcard/%s/%s-%04lx.%s",
                         is_cbz ? "manga" : "books", safe,
                         (unsigned long)(h & 0xffff), ext);
            else
                snprintf(dest, sizeof(dest), "/sdcard/%s/%s-%04lx-%d.%s",
                         is_cbz ? "manga" : "books", safe,
                         (unsigned long)(h & 0xffff), cand, ext);
            struct stat st;
            if (stat(dest, &st) != 0 || !S_ISREG(st.st_mode)) {
                if (rename(part_path, dest) != 0) break;
                strlcpy(path, dest, sizeof(path));
                placed = true;
            } else if (st.st_size == (off_t)total &&
                       opds_files_identical(part_path, dest, total)) {
                remove(part_path);
                strlcpy(path, dest, sizeof(path));
                if (already) *already = true;
                placed = true;
            }
        }
        if (!placed) {
            remove(part_path);
            return ESP_FAIL;
        }
    }
    if (saved_path && path_cap) {
        if (strlcpy(saved_path, path, path_cap) >= path_cap)
            saved_path[0] = '\0'; /* never hand back a clipped path */
    }
    ESP_LOGI(TAG, "Downloaded OPDS item -> %s", path);
    return ESP_OK;
}
