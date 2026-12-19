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
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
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

void picco_opds_init(void)
{
    s_server_count = 0;

    /* Built-in legitimate public-domain OPDS catalogs */
    /* Gutenberg first: it is the one that works without an account. Standard
     * Ebooks' OPDS feed answers 401 unless you are a Patrons Circle member. */
    strlcpy(s_servers[s_server_count].name, "Project Gutenberg", sizeof(s_servers[0].name));
    strlcpy(s_servers[s_server_count].url, "https://www.gutenberg.org/ebooks.opds/", sizeof(s_servers[0].url));
    strlcpy(s_servers[s_server_count].search_tmpl, "https://www.gutenberg.org/ebooks/search.opds/?query={q}",
            sizeof(s_servers[0].search_tmpl));
    s_server_count++;

    strlcpy(s_servers[s_server_count].name, "Standard Ebooks (Patrons)", sizeof(s_servers[0].name));
    strlcpy(s_servers[s_server_count].url, "https://standardebooks.org/feeds/opds", sizeof(s_servers[0].url));
    strlcpy(s_servers[s_server_count].search_tmpl, "https://standardebooks.org/feeds/opds/all?query={q}",
            sizeof(s_servers[0].search_tmpl));
    s_server_count++;

    /* Load additional user-configured OPDS servers (Calibre-Web, Komga, Kavita) from SD */
    FILE *f = fopen("/sdcard/picco_config.json", "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz > 0 && sz < 16384) {
        char *buf = (char *)malloc((size_t)sz + 1);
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
                    /* Skip URLs that don't fit rather than truncating into
                     * a wrong host/path. */
                    if (cJSON_IsString(nm) && cJSON_IsString(ur) &&
                        strlen(ur->valuestring) < sizeof(s_servers[0].url)) {
                        strlcpy(s_servers[s_server_count].name, nm->valuestring, sizeof(s_servers[0].name));
                        strlcpy(s_servers[s_server_count].url, ur->valuestring, sizeof(s_servers[0].url));
                        snprintf(s_servers[s_server_count].search_tmpl,
                                 sizeof(s_servers[0].search_tmpl), "%.150s/search?query={q}", ur->valuestring);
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
    if (strlen(url) >= sizeof(s_servers[0].url)) return false;
    if (search_tmpl && strlen(search_tmpl) >= sizeof(s_servers[0].search_tmpl)) return false;
    for (int i = 0; i < s_server_count; ++i) {
        if (strcmp(s_servers[i].url, url) == 0) return false;   /* already there */
    }
    picco_opds_server_t *s = &s_servers[s_server_count];
    strlcpy(s->name, name, sizeof(s->name));
    strlcpy(s->url, url, sizeof(s->url));
    if (search_tmpl && search_tmpl[0]) strlcpy(s->search_tmpl, search_tmpl, sizeof(s->search_tmpl));
    else snprintf(s->search_tmpl, sizeof(s->search_tmpl), "%.150s/search?query={q}", url);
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
} opds_buf_t;

static esp_err_t opds_http_ev(esp_http_client_event_t *evt)
{
    opds_buf_t *b = (opds_buf_t *)evt->user_data;
    if (!b || evt->event_id != HTTP_EVENT_ON_DATA || evt->data_len <= 0) return ESP_OK;
    if (picco_http_is_redirect(evt->client)) return ESP_OK;
    if (b->len + evt->data_len + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 16384;
        while (nc < b->len + evt->data_len + 1) nc *= 2;
        if (nc > 256 * 1024) return ESP_ERR_NO_MEM;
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

static void extract_tag(const char *start, const char *end, const char *open_tag, const char *close_tag,
                        char *out, size_t cap)
{
    out[0] = '\0';
    const char *a = strstr(start, open_tag);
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
        if (p > tag_start && (p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n')) break;
        p += alen;
    }
    if (!p || p >= tag_end) return true;
    p += alen;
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
    if (!url || !out || !out_count) return ESP_ERR_INVALID_ARG;
    *out_count = 0;

    /* HTTP 0 = transport failure: retry 3 tries with backoff (same
     * as MangaDex); a real status is reported at once. */
    static const char *alpn[] = {"http/1.1", NULL};
    opds_buf_t body = {0};
    for (int attempt = 0; attempt < 3; attempt++) {
        if (attempt) vTaskDelay(pdMS_TO_TICKS(attempt == 1 ? 800 : 2000));
        free(body.buf);
        memset(&body, 0, sizeof(body));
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
        esp_http_client_cleanup(cli);
        if (err == ESP_OK && code == 200 && body.buf) break;
        ESP_LOGW(TAG, "fetch try %d %s: %s, HTTP %d", attempt + 1, url,
                 esp_err_to_name(err), code);
        if (code != 0 || attempt == 2) {
            free(body.buf);
            return code == 401 || code == 403 ? ESP_ERR_NOT_ALLOWED
                                              : ESP_FAIL;
        }
    }

    const char *p = body.buf;
    int count = 0;
    while (count < max_out && (p = strstr(p, "<entry")) != NULL) {
        const char *end = strstr(p, "</entry>");
        if (!end) break;

        picco_opds_entry_t *e = &out[count];
        memset(e, 0, sizeof(*e));
        extract_tag(p, end, "<title", "</title>", e->title, sizeof(e->title));
        extract_tag(p, end, "<name", "</name>", e->author, sizeof(e->author));

        /* Prefer epub/cbz acquisition; a PDF/other acquisition link is
         * only a fallback (keep scanning for epub/cbz), then sub-feed. */
        const char *lp = p;
        char fallback_href[224] = {0};
        char acq_href[224] = {0};
        while ((lp = strstr(lp, "<link")) != NULL && lp < end) {
            const char *le = strchr(lp, '>');
            if (!le || le > end) break;
            char href[224], type[96], rel[96];
            bool fits = extract_attr(lp, le, "href=", href, sizeof(href));
            extract_attr(lp, le, "type=", type, sizeof(type));
            extract_attr(lp, le, "rel=", rel, sizeof(rel));
            if (fits && href[0]) {
                if (strstr(type, "epub") || strstr(type, "cbz")) {
                    if (picco_opds_resolve(url, href, e->href, sizeof(e->href)))
                        e->is_download = true;
                    break;
                } else if (!acq_href[0] && strstr(rel, "acquisition")) {
                    picco_opds_resolve(url, href, acq_href, sizeof(acq_href));
                } else if (!fallback_href[0] && strstr(type, "atom+xml")) {
                    picco_opds_resolve(url, href, fallback_href, sizeof(fallback_href));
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
            dst[j++] = '+';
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
    char enc[128];
    if (!url_encode(query, enc, sizeof(enc))) return ESP_ERR_INVALID_ARG;

    char url[320];
    const char *ph = strstr(srv->search_tmpl, "{q}");
    int w = ph ? snprintf(url, sizeof(url), "%.*s%s%s",
                          (int)(ph - srv->search_tmpl), srv->search_tmpl,
                          enc, ph + 3)
               : snprintf(url, sizeof(url), "%s?query=%s", srv->url, enc);
    if (w < 0 || (size_t)w >= sizeof(url)) return ESP_ERR_INVALID_ARG;
    return picco_opds_fetch(url, out, max_out, out_count);
}

esp_err_t picco_opds_download(const picco_opds_entry_t *entry, char *saved_path, size_t path_cap)
{
    if (!entry || !entry->href[0] || !picco_sd_mounted()) return ESP_ERR_INVALID_STATE;

    /* .cbz as a case-insensitive suffix of the path component only: a
     * query string mentioning .cbz must not misclassify an EPUB. */
    bool is_cbz = false;
    {
        size_t hlen = strcspn(entry->href, "?#");
        if (hlen >= 4) {
            const char *tail = entry->href + hlen - 4;
            is_cbz = tail[0] == '.' && (tail[1] == 'c' || tail[1] == 'C') &&
                     (tail[2] == 'b' || tail[2] == 'B') && (tail[3] == 'z' || tail[3] == 'Z');
        }
    }
    char safe[64];
    size_t j = 0;
    for (size_t i = 0; entry->title[i] && j + 1 < sizeof(safe); ++i) {
        unsigned char c = (unsigned char)entry->title[i];
        safe[j++] = (isalnum(c) || c == '-' || c == '_') ? (char)c : '_';
    }
    safe[j] = '\0';
    if (!safe[0]) strlcpy(safe, "download", sizeof(safe));

    char path[192];
    snprintf(path, sizeof(path), "/sdcard/%s/%s.%s",
             is_cbz ? "manga" : "books", safe, is_cbz ? "cbz" : "epub");

    esp_http_client_config_t cfg = {
        .url = entry->href,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
        .timeout_ms = 30000,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) return ESP_ERR_NO_MEM;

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
    /* Same sanitized title but a different size = a different book: keep
     * both by suffixing a short href hash instead of overwriting. */
    struct stat st;
    if (want > 0 && stat(path, &st) == 0 && st.st_size != (off_t)want) {
        uint32_t h = 2166136261u;
        for (const char *p = entry->href; *p; ++p) { h ^= (uint8_t)*p; h *= 16777619u; }
        char alt[192];
        snprintf(alt, sizeof(alt), "/sdcard/%s/%s-%04lx.%s",
                 is_cbz ? "manga" : "books", safe, (unsigned long)(h & 0xffff),
                 is_cbz ? "cbz" : "epub");
        fclose(f);
        remove(part_path);
        strlcpy(path, alt, sizeof(path));
        strlcpy(part_path, path, sizeof(part_path));
        strlcat(part_path, ".part", sizeof(part_path));
        f = fopen(part_path, "wb");
        if (!f) {
            esp_http_client_close(cli);
            esp_http_client_cleanup(cli);
            return ESP_FAIL;
        }
    }
    uint8_t *buf = (uint8_t *)heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t total = 0;
    int r = 0;
    bool ok = buf != NULL;
    while (ok && (r = esp_http_client_read(cli, (char *)buf, 4096)) > 0) {
        /* EPUB/CBZ are zip containers: an HTML error page served
         * with HTTP 200 must not be saved as a broken book. */
        if (total == 0 && (r < 2 || buf[0] != 'P' || buf[1] != 'K')) {
            ok = false;
            break;
        }
        if (fwrite(buf, 1, (size_t)r, f) != (size_t)r) { ok = false; break; }
        total += (size_t)r;
        if (total > cap) { ok = false; break; }
    }
    if (r < 0) ok = false;
    free(buf);
    if (fclose(f) != 0) ok = false;
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    if (total == 0 || (want >= 0 && total != (size_t)want)) ok = false;
    if (!ok) {
        remove(part_path);
        ESP_LOGW(TAG, "OPDS download failed (%u bytes): %s", (unsigned)total, path);
        return ESP_FAIL;
    }
    if (rename(part_path, path) != 0) {
        /* .bak swap: never delete the good same-title copy first. */
        char bak[208];
        snprintf(bak, sizeof(bak), "%s.bak", path);
        remove(bak);
        if (rename(path, bak) != 0 || rename(part_path, path) != 0) {
            rename(bak, path);
            remove(part_path);
            return ESP_FAIL;
        }
        remove(bak);
    }
    if (saved_path && path_cap) strlcpy(saved_path, path, path_cap);
    ESP_LOGI(TAG, "Downloaded OPDS item -> %s", path);
    return ESP_OK;
}
