/* MangaDex slice 1a pure core — see picco_mangadex.h. */
#include "picco_mangadex.h"

#include <stdio.h>
#include <string.h>

static int32_t chapter_x100(const char *s);

/* Is candidate a better release of the same chapter than current? */
static bool better(const picco_md_chapter_t *cand,
                   const picco_md_chapter_t *cur)
{
    bool cand_dl = !cand->external && cand->pages > 0;
    bool cur_dl = !cur->external && cur->pages > 0;
    if (cand_dl != cur_dl) return cand_dl;
    return cand->pages > cur->pages;
}

/* Volumes match when both are present and equal (numeric normalized,
 * so "01" == "1"); a missing volume on either side also matches,
 * because releases often omit it. Vol.1 Ch.1 vs Vol.2 Ch.1 do NOT
 * match: volume-restarted numbering makes them different chapters. */
static bool volume_matches(const char *a, const char *b, bool exact_only)
{
    if (!a[0] || !b[0]) return !exact_only;
    int32_t ax = chapter_x100(a);
    int32_t bx = chapter_x100(b);
    if (ax >= 0 && bx >= 0) return ax == bx;
    return strcmp(a, b) == 0;
}

size_t picco_md_dedupe_chapters(picco_md_chapter_t *ch, size_t count)
{
    if (!ch) return 0;
    size_t out = 0;
    for (size_t i = 0; i < count; i++) {
        if (ch[i].chapter[0] == '\0') { /* oneshot: never collapsed */
            ch[out++] = ch[i];
            continue;
        }
        size_t slot = out;
        int32_t ix = chapter_x100(ch[i].chapter);
        /* Prefer an exact-volume slot; only fall back to a slot (or a
         * candidate) with no volume, so an unlabelled release cannot
         * swallow two different volumes' chapters. */
        for (int pass = 0; pass < 2 && slot == out; pass++) {
            for (size_t j = 0; j < out; j++) {
                int32_t jx = chapter_x100(ch[j].chapter);
                bool same = (ix >= 0 && jx >= 0)
                                ? ix == jx
                                : strcmp(ch[j].chapter, ch[i].chapter) == 0;
                if (same &&
                    volume_matches(ch[j].volume, ch[i].volume, pass == 0)) {
                    slot = j;
                    break;
                }
            }
        }
        if (slot == out) {
            ch[out++] = ch[i];
        } else if (better(&ch[i], &ch[slot])) {
            ch[slot] = ch[i];
        } else if (!ch[slot].volume[0] && ch[i].volume[0]) {
            /* Adopt the volume even when this release loses, so the
             * slot stops matching other volumes' same-number chapter. */
            memcpy(ch[slot].volume, ch[i].volume,
                   sizeof(ch[slot].volume));
        }
    }
    return out;
}

/* Chapter number x100, or -1 when not numeric. "10.5" -> 1050. */
static int32_t chapter_x100(const char *s)
{
    if (!s || !*s) return -1;
    int32_t whole = 0;
    bool any = false;
    while (*s >= '0' && *s <= '9') {
        whole = whole * 10 + (*s - '0');
        if (whole > 100000) return -1;
        s++;
        any = true;
    }
    if (!any) return -1;
    int32_t frac = 0;
    if (*s == '.') {
        s++;
        int digits = 0;
        while (*s >= '0' && *s <= '9' && digits < 2) {
            frac = frac * 10 + (*s - '0');
            s++;
            digits++;
        }
        if (digits == 1) frac *= 10;
        while (*s >= '0' && *s <= '9') s++; /* extra precision ignored */
    }
    if (*s != '\0') return -1;
    return whole * 100 + frac;
}

/* Is a strictly before b? Numeric chapters first, ordered by volume
 * when both volumes are numeric (volume-restarted numbering), then by
 * chapter number; oneshots/non-numeric last, stable among themselves. */
static bool chapter_before(const picco_md_chapter_t *a,
                           const picco_md_chapter_t *b)
{
    int32_t ax = chapter_x100(a->chapter);
    int32_t bx = chapter_x100(b->chapter);
    if (ax < 0 || bx < 0) return ax >= 0 && bx < 0;
    int32_t av = chapter_x100(a->volume);
    int32_t bv = chapter_x100(b->volume);
    if (av >= 0 && bv >= 0 && av != bv) return av < bv;
    if (ax != bx) return ax < bx;
    /* Same chapter number: a labelled volume before an unlabelled one. */
    return av >= 0 && bv < 0;
}

void picco_md_sort_chapters(picco_md_chapter_t *ch, size_t count)
{
    if (!ch) return;
    /* Insertion sort: chapter lists are small and stability matters. */
    for (size_t i = 1; i < count; i++) {
        picco_md_chapter_t key = ch[i];
        size_t j = i;
        while (j > 0 && chapter_before(&key, &ch[j - 1])) {
            ch[j] = ch[j - 1];
            j--;
        }
        ch[j] = key;
    }
}

size_t picco_md_safe_name(const char *in, char *out, size_t cap)
{
    if (!out || cap == 0) return 0;
    size_t n = 0;
    bool pending_space = false;
    if (in) {
        for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
            unsigned char c = *p;
            if (c < 0x20 || c == 0x7f) continue;
            if (strchr("/\\:*?\"<>|", c)) continue;
            if (c == ' ' || c == '\t') {
                pending_space = n > 0;
                continue;
            }
            if (pending_space && n + 1 < cap) out[n++] = ' ';
            pending_space = false;
            if (n + 1 >= cap) break;
            out[n++] = (char)c;
        }
    }
    /* Drop a trailing incomplete UTF-8 sequence (truncation edge). */
    if (n > 0) {
        size_t k = n;
        while (k > 0 && ((unsigned char)out[k - 1] & 0xC0) == 0x80 &&
               n - k < 3)
            k--;
        if (k > 0) {
            unsigned char lead = (unsigned char)out[k - 1];
            size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                          : lead >= 0xC0 ? 2 : 1;
            if (want > 1 && n - (k - 1) < want) n = k - 1;
        } else if (((unsigned char)out[0] & 0xC0) == 0x80) {
            n = 0; /* nothing but continuation bytes */
        }
    }
    while (n > 0 && (out[n - 1] == '.' || out[n - 1] == ' ')) n--;
    size_t start = 0;
    while (start < n && (out[start] == '.' || out[start] == ' ')) start++;
    if (start > 0) {
        memmove(out, out + start, n - start);
        n -= start;
    }
    if (n == 0) {
        const char *fallback = "Unknown";
        size_t fl = strlen(fallback);
        if (fl >= cap) fl = cap - 1;
        memcpy(out, fallback, fl);
        n = fl;
    }
    out[n] = '\0';
    return n;
}

bool picco_md_chapter_folder(const picco_md_chapter_t *ch,
                             char *out, size_t cap)
{
    if (!ch || !out || cap == 0) return false;
    char group[48];
    picco_md_safe_name(ch->group, group, sizeof(group));
    bool has_group = ch->group[0] != '\0';
    int32_t cx = chapter_x100(ch->chapter);

    /* "Vol.01 " prefix, or "" when the volume is unknown. Non-numeric
     * volumes pass through safe_name instead of atoi mangling. */
    char volpre[24] = "";
    if (ch->volume[0]) {
        int vol = 0;
        bool numeric = true;
        for (const char *p = ch->volume; *p; p++) {
            if (*p < '0' || *p > '9') { numeric = false; break; }
            vol = vol * 10 + (*p - '0');
            if (vol > 99999) { numeric = false; break; }
        }
        char volbuf[16];
        if (numeric) snprintf(volbuf, sizeof(volbuf), "%02d", vol);
        else picco_md_safe_name(ch->volume, volbuf, sizeof(volbuf));
        snprintf(volpre, sizeof(volpre), "Vol.%s ", volbuf);
    }

    /* Chapter part. Only an empty chapter is a oneshot: a named extra
     * ("extra", "10a") keeps its name so two extras from one group do
     * not download into the same folder and overwrite each other. */
    char chpart[40];
    if (cx >= 0 && cx % 100 == 0)
        snprintf(chpart, sizeof(chpart), "Ch.%04d", (int)(cx / 100));
    else if (cx >= 0)
        snprintf(chpart, sizeof(chpart), "Ch.%04d.%02d",
                 (int)(cx / 100), (int)(cx % 100));
    else if (ch->chapter[0]) {
        char safe[24];
        picco_md_safe_name(ch->chapter, safe, sizeof(safe));
        snprintf(chpart, sizeof(chpart), "Ch.%s", safe);
    } else {
        snprintf(chpart, sizeof(chpart), "Oneshot");
    }

    int w = has_group
                ? snprintf(out, cap, "%s%s (en) [%s]", volpre, chpart, group)
                : snprintf(out, cap, "%s%s (en)", volpre, chpart);
    if (w < 0 || (size_t)w >= cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static bool single_component(const char *s)
{
    if (!s || !*s) return false;
    if (strcmp(s, ".") == 0 || strcmp(s, "..") == 0) return false;
    for (const char *p = s; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == '?' || *p == '#') return false;
        if ((unsigned char)*p < 0x20) return false;
    }
    return true;
}

bool picco_md_page_url(const char *base, const char *hash,
                       const char *file, char *out, size_t cap)
{
    if (!base || !out || cap == 0) return false;
    if (strncmp(base, "https://", 8) != 0) return false;
    if (!single_component(hash) || !single_component(file)) return false;
    size_t bl = strlen(base);
    while (bl > 8 && base[bl - 1] == '/') bl--;
    int w = snprintf(out, cap, "%.*s/data-saver/%s/%s",
                     (int)bl, base, hash, file);
    if (w < 0 || (size_t)w >= cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

#ifdef ESP_PLATFORM
/* Slice 1b: HTTPS search + English chapter feed. Ships dark until the
 * Catalog UI slice calls it. MangaDex requires a legitimate, non-spoofed
 * User-Agent; auth headers are never sent (guest access). */
#include <stdlib.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "picco_http.h"

static const char *MD_TAG = "picco.mangadex";
#define MD_API "https://api.mangadex.org"
#define MD_UA "PiccoMuse/0.1 (BOOX Picco e-reader)"
#define MD_BODY_MAX (512 * 1024)

static void md_err(char *err, size_t cap, const char *msg)
{
    if (err && cap) snprintf(err, cap, "%s", msg);
}

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    bool too_big; /* body exceeded MD_BODY_MAX */
    bool oom;     /* PSRAM realloc failed */
} md_body_t;

static esp_err_t md_http_ev(esp_http_client_event_t *evt)
{
    md_body_t *b = (md_body_t *)evt->user_data;
    if (!b || evt->event_id != HTTP_EVENT_ON_DATA || evt->data_len <= 0)
        return ESP_OK;
    if (picco_http_is_redirect(evt->client)) return ESP_OK;
    if (b->len + (size_t)evt->data_len + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 16384;
        while (nc < b->len + (size_t)evt->data_len + 1) nc *= 2;
        if (nc > MD_BODY_MAX) { b->too_big = true; return ESP_ERR_NO_MEM; }
        char *nb = heap_caps_realloc(b->buf, nc,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!nb) { b->oom = true; return ESP_ERR_NO_MEM; }
        b->buf = nb;
        b->cap = nc;
    }
    memcpy(b->buf + b->len, evt->data, (size_t)evt->data_len);
    b->len += (size_t)evt->data_len;
    b->buf[b->len] = '\0';
    return ESP_OK;
}

/* GET url, return the parsed JSON root (caller cJSON_Delete) or NULL. */
static cJSON *md_get_json(const char *url, char *err, size_t err_cap)
{
    md_body_t body = {0};
    esp_http_client_config_t cfg = {
        .url = url,
        .event_handler = md_http_ev,
        .user_data = &body,
        .user_agent = MD_UA,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
        .timeout_ms = 20000,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) {
        md_err(err, err_cap, "Out of memory");
        return NULL;
    }
    esp_err_t e = esp_http_client_perform(cli);
    int code = esp_http_client_get_status_code(cli);
    if (e != ESP_OK || code != 200 || !body.buf) {
        if (body.too_big) {
            md_err(err, err_cap, "MangaDex reply too large");
        } else if (body.oom) {
            md_err(err, err_cap, "Out of memory");
        } else if (code == 429) {
            char *retry = NULL;
            esp_http_client_get_header(cli, "X-RateLimit-Retry-After",
                                       &retry);
            if (err && err_cap)
                snprintf(err, err_cap, "MangaDex busy, retry after %s",
                         retry ? retry : "a bit");
        } else if (err && err_cap) {
            snprintf(err, err_cap, "MangaDex HTTP %d", code);
        }
        ESP_LOGW(MD_TAG, "GET failed: %s HTTP %d", esp_err_to_name(e), code);
        esp_http_client_cleanup(cli);
        free(body.buf);
        return NULL;
    }
    esp_http_client_cleanup(cli);
    cJSON *root = cJSON_Parse(body.buf);
    free(body.buf);
    if (!root) md_err(err, err_cap, "Bad MangaDex reply");
    return root;
}

static bool md_uuid_ok(const char *s)
{
    if (!s || strlen(s) != PICCO_MD_UUID_LEN) return false;
    for (size_t i = 0; i < PICCO_MD_UUID_LEN; i++) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
            continue;
        }
        bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                   (c >= 'A' && c <= 'F');
        if (!hex) return false;
    }
    return true;
}

static void md_copy_str(char *dst, size_t cap, const cJSON *v)
{
    dst[0] = '\0';
    if (cJSON_IsString(v) && v->valuestring)
        strlcpy(dst, v->valuestring, cap);
}

/* Localized map: prefer en, then ja-ro, then the first entry.
 * Returns true when the picked title is the English one. */
static bool md_localized(char *dst, size_t cap, const cJSON *map)
{
    dst[0] = '\0';
    if (!cJSON_IsObject(map)) return false;
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(map, "en");
    bool english = cJSON_IsString(v) && v->valuestring[0];
    if (!english) v = cJSON_GetObjectItemCaseSensitive(map, "ja-ro");
    if (!cJSON_IsString(v)) v = map->child;
    md_copy_str(dst, cap, v);
    return english && dst[0];
}

int picco_md_search(const char *query, picco_md_series_t *out,
                    size_t max_out, char *err, size_t err_cap)
{
    if (err && err_cap) err[0] = '\0';
    if (!query || !query[0] || !out || max_out == 0) {
        md_err(err, err_cap, "Type a title first");
        return -1;
    }
    char enc[192];
    size_t j = 0;
    bool truncated = false;
    for (size_t i = 0; query[i]; i++) {
        unsigned char c = (unsigned char)query[i];
        bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                     c == '.' || c == '~';
        if (plain) {
            if (j + 1 >= sizeof(enc)) { truncated = true; break; }
            enc[j++] = (char)c;
        } else {
            if (j + 3 >= sizeof(enc)) { truncated = true; break; }
            j += (size_t)snprintf(enc + j, sizeof(enc) - j, "%%%02X", c);
        }
    }
    enc[j] = '\0';
    if (truncated) { /* never silently search a prefix */
        md_err(err, err_cap, "Search too long");
        return -1;
    }
    char url[512];
    int w = snprintf(url, sizeof(url),
                     MD_API "/manga?title=%s&limit=20"
                            "&availableTranslatedLanguage%%5B%%5D=en"
                            "&contentRating%%5B%%5D=safe"
                            "&contentRating%%5B%%5D=suggestive"
                            "&order%%5Brelevance%%5D=desc",
                     enc);
    if (w < 0 || (size_t)w >= sizeof(url)) {
        md_err(err, err_cap, "Search too long");
        return -1;
    }
    cJSON *root = md_get_json(url, err, err_cap);
    if (!root) return -1;
    size_t n = 0;
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
    for (const cJSON *it = cJSON_IsArray(data) ? data->child : NULL;
         it && n < max_out; it = it->next) {
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(it, "id");
        if (!cJSON_IsString(id) || !md_uuid_ok(id->valuestring)) continue;
        const cJSON *at = cJSON_GetObjectItemCaseSensitive(it, "attributes");
        picco_md_series_t *s = &out[n];
        memset(s, 0, sizeof(*s));
        strlcpy(s->id, id->valuestring, sizeof(s->id));
        bool english = md_localized(
            s->title, sizeof(s->title),
            cJSON_GetObjectItemCaseSensitive(at, "title"));
        if (!english) {
            /* The English title often lives only in altTitles; prefer
             * it over a romaji/Japanese main title (it also becomes
             * the library folder name at download time). */
            const cJSON *alts =
                cJSON_GetObjectItemCaseSensitive(at, "altTitles");
            for (const cJSON *a = cJSON_IsArray(alts) ? alts->child : NULL;
                 a; a = a->next) {
                char alt[sizeof(s->title)];
                if (md_localized(alt, sizeof(alt), a) && alt[0]) {
                    strlcpy(s->title, alt, sizeof(s->title));
                    break;
                }
            }
        }
        if (!s->title[0]) continue;
        md_copy_str(s->status, sizeof(s->status),
                    cJSON_GetObjectItemCaseSensitive(at, "status"));
        md_copy_str(s->last_chapter, sizeof(s->last_chapter),
                    cJSON_GetObjectItemCaseSensitive(at, "lastChapter"));
        const cJSON *year = cJSON_GetObjectItemCaseSensitive(at, "year");
        if (cJSON_IsNumber(year) && year->valueint > 0 &&
            year->valueint < 10000)
            s->year = (uint16_t)year->valueint;
        n++;
    }
    cJSON_Delete(root);
    ESP_LOGI(MD_TAG, "search: %u series", (unsigned)n);
    return (int)n;
}

int picco_md_chapters(const char *series_id, picco_md_chapter_t *out,
                      size_t max_out, char *err, size_t err_cap)
{
    if (err && err_cap) err[0] = '\0';
    if (!md_uuid_ok(series_id) || !out || max_out == 0) {
        md_err(err, err_cap, "Bad series");
        return -1;
    }
    size_t n = 0;
    size_t offset = 0;
    size_t last_raw = 0;
    int total = -1;
    while (n < max_out) {
        char url[512];
        int w = snprintf(url, sizeof(url),
                         MD_API "/manga/%s/feed"
                                "?translatedLanguage%%5B%%5D=en"
                                "&includes%%5B%%5D=scanlation_group"
                                "&contentRating%%5B%%5D=safe"
                                "&contentRating%%5B%%5D=suggestive"
                                /* Newest first: if the raw cap truncates
                                 * a long series, the oldest chapters are
                                 * the ones dropped, not the newest. The
                                 * dedupe + sort below restore reading
                                 * order for display. */
                                "&order%%5Bchapter%%5D=desc"
                                "&limit=100&offset=%u",
                         series_id, (unsigned)offset);
        if (w < 0 || (size_t)w >= sizeof(url)) {
            md_err(err, err_cap, "Bad series");
            return -1;
        }
        cJSON *root = md_get_json(url, err, err_cap);
        if (!root) {
            if (!n) return -1;
            /* Partial feed is still a success, but say so in err: the
             * UI shows err whenever non-empty, count or not. */
            ESP_LOGW(MD_TAG, "feed partial at offset %u", (unsigned)offset);
            md_err(err, err_cap,
                   "Partial list - connection dropped, newest shown");
            n = picco_md_dedupe_chapters(out, n);
            picco_md_sort_chapters(out, n);
            return (int)n;
        }
        const cJSON *tot = cJSON_GetObjectItemCaseSensitive(root, "total");
        if (cJSON_IsNumber(tot)) total = tot->valueint;
        size_t raw = 0;
        const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
        for (const cJSON *it = cJSON_IsArray(data) ? data->child : NULL;
             it; it = it->next) {
            raw++;
            if (n >= max_out) continue;
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(it, "id");
            if (!cJSON_IsString(id) || !md_uuid_ok(id->valuestring))
                continue;
            const cJSON *at =
                cJSON_GetObjectItemCaseSensitive(it, "attributes");
            picco_md_chapter_t *ch = &out[n];
            memset(ch, 0, sizeof(*ch));
            strlcpy(ch->id, id->valuestring, sizeof(ch->id));
            md_copy_str(ch->volume, sizeof(ch->volume),
                        cJSON_GetObjectItemCaseSensitive(at, "volume"));
            md_copy_str(ch->chapter, sizeof(ch->chapter),
                        cJSON_GetObjectItemCaseSensitive(at, "chapter"));
            md_copy_str(ch->title, sizeof(ch->title),
                        cJSON_GetObjectItemCaseSensitive(at, "title"));
            const cJSON *pages =
                cJSON_GetObjectItemCaseSensitive(at, "pages");
            if (cJSON_IsNumber(pages) && pages->valueint > 0)
                ch->pages = pages->valueint > 65535
                                ? 65535
                                : (uint16_t)pages->valueint;
            const cJSON *ext =
                cJSON_GetObjectItemCaseSensitive(at, "externalUrl");
            ch->external = cJSON_IsString(ext) && ext->valuestring[0];
            const cJSON *rel =
                cJSON_GetObjectItemCaseSensitive(it, "relationships");
            for (const cJSON *r = cJSON_IsArray(rel) ? rel->child : NULL;
                 r; r = r->next) {
                const cJSON *type =
                    cJSON_GetObjectItemCaseSensitive(r, "type");
                if (cJSON_IsString(type) &&
                    strcmp(type->valuestring, "scanlation_group") == 0) {
                    md_copy_str(ch->group, sizeof(ch->group),
                                cJSON_GetObjectItemCaseSensitive(
                                    cJSON_GetObjectItemCaseSensitive(
                                        r, "attributes"),
                                    "name"));
                    break;
                }
            }
            n++;
        }
        cJSON_Delete(root);
        offset += raw;
        last_raw = raw;
        if (raw < 100) break;
        if (total >= 0 && offset >= (size_t)total) break;
    }
    if ((total >= 0 && offset < (size_t)total) ||
        (total < 0 && n >= max_out && last_raw >= 100)) {
        /* Raw cap hit before the feed ran out: newest chapters are
         * here, the oldest are not. Surface it instead of silently
         * presenting a truncated list as complete. */
        if (err && err_cap)
            snprintf(err, err_cap,
                     "Showing newest chapters; older ones omitted");
    }
    n = picco_md_dedupe_chapters(out, n);
    picco_md_sort_chapters(out, n);
    ESP_LOGI(MD_TAG, "feed: %u chapters (total %d)", (unsigned)n, total);
    return (int)n;
}
#endif /* ESP_PLATFORM */
