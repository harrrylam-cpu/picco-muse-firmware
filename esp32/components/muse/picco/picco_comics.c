/* Comics (xkcd) — see picco_comics.h. */
#include "picco_comics.h"

#include <stdio.h>
#include <string.h>

bool picco_comics_img_ext(const char *url, char *out, size_t cap)
{
    if (!url || !out || cap < 5) return false;
    out[0] = '\0';
    /* Scheme is case-insensitive: an "HTTPS://" img URL must not
     * negative-cache the comic as an unshowable format. */
    static const char scheme[] = "https://";
    for (int i = 0; i < 8; i++) {
        char c = url[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != scheme[i]) return false;
    }
    if (url[8] == '\0' || url[8] == '/' || url[8] == '?' || url[8] == '#')
        return false;   /* no host */
    /* No userinfo: "https://imgs.xkcd.com@evil.example/a.png"
     * reads as xkcd but downloads from the other host. */
    for (const char *p = url + 8; *p && *p != '/' && *p != '?' && *p != '#'; p++)
        if (*p == '@') return false;
    for (const char *p = url; *p; p++)
        if ((unsigned char)*p <= ' ' || *p == '"' || *p == '\\' ||
            *p == '<' || *p == '>')
            return false;   /* would break / smuggle the request line */
    const char *end = url + strlen(url);
    const char *q = strchr(url, '?');
    if (q) end = q;
    const char *frag = strchr(url, '#');
    if (frag && frag < end) end = frag;
    const char *dot = NULL;
    for (const char *p = url + 8; p < end; p++)
        if (*p == '.') dot = p;
        else if (*p == '/') dot = NULL; /* dot must be in the last component */
    if (!dot || dot + 1 >= end) return false;
    size_t n = (size_t)(end - (dot + 1));
    if (n >= cap) return false;
    for (size_t i = 0; i < n; i++) {
        char c = dot[1 + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        out[i] = c;
    }
    out[n] = '\0';
    if (strcmp(out, "jpg") == 0 || strcmp(out, "jpeg") == 0 ||
        strcmp(out, "png") == 0)
        return true;
    out[0] = '\0';
    return false;
}

void picco_comics_copy_utf8(char *out, size_t cap, const char *src)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!src) return;
    /* A BOM (Windows-written SMBC sidecar) is not title text. */
    if ((unsigned char)src[0] == 0xEF && (unsigned char)src[1] == 0xBB &&
        (unsigned char)src[2] == 0xBF)
        src += 3;
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    /* Back off a split multi-byte tail: count trailing continuations,
     * keep the sequence only when its lead byte is present whole. */
    size_t i = n;
    while (i > 0 && ((unsigned char)src[i - 1] & 0xC0) == 0x80) i--;
    if (i > 0 && (unsigned char)src[i - 1] >= 0xC0) {
        unsigned char lead = (unsigned char)src[i - 1];
        size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
        if (n - (i - 1) < need) n = i - 1;
    } else if (i < n) {
        n = i;   /* stray continuations with no lead */
    }
    memcpy(out, src, n);
    out[n] = '\0';
    /* Control bytes from a hostile/torn title or sidecar would
     * tofu or break the one-line title: CRs drop, the rest space.
     * (Newlines stay: alt text wraps.) */
    size_t w = 0;
    for (size_t r = 0; r < n;) {
        unsigned char c = (unsigned char)out[r];
        if (c == '\r' || c == 0x7f) { r++; continue; }
        if (c < 0x80) {
            out[w++] = (c < 0x20 && c != '\n') ? ' ' : (char)c;
            r++;
            continue;
        }
        /* Torn sidecar bytes: an invalid sequence becomes one '?'
         * instead of tofu per byte. Overlong forms, surrogates
         * and values past U+10FFFF are invalid too. */
        size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 ? 2 : 0;
        uint32_t cp = need == 2 ? (c & 0x1F) : need == 3 ? (c & 0x0F)
                        : need == 4 ? (c & 0x07) : 0;
        bool valid = need && r + need <= n;
        for (size_t k = 1; valid && k < need; k++) {
            unsigned char cc = (unsigned char)out[r + k];
            if ((cc & 0xC0) != 0x80) valid = false;
            else cp = (cp << 6) | (cc & 0x3F);
        }
        if (valid && ((need == 3 && cp < 0x800) ||
                      (need == 4 && (cp < 0x10000 || cp > 0x10FFFF)) ||
                      (cp >= 0xD800 && cp <= 0xDFFF)))
            valid = false;
        if (!valid) { out[w++] = '?'; r++; continue; }
        memmove(out + w, out + r, need);
        w += need;
        r += need;
    }
    out[w] = '\0';
}

bool picco_comics_cache_name(const char *name, int *num, bool *is_image)
{
    if (!name || !num || !is_image) return false;
    long v = 0;
    const char *p = name;
    /* No leading zeros: "03338.png" counted in the prune scan but
     * every probe/delete uses the canonical name, so it could
     * never be shown or pruned. */
    if (*p < '1' || *p > '9') return false;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        if (v > 1000000) return false;
        p++;
    }
    if (v <= 0 || *p != '.') return false;
    const char *ext = p + 1;
    if (strcmp(ext, "jpg") == 0 || strcmp(ext, "jpeg") == 0 ||
        strcmp(ext, "png") == 0) {
        *num = (int)v;
        *is_image = true;
        return true;
    }
    if (strcmp(ext, "json") == 0 || strcmp(ext, "bad") == 0) {
        *num = (int)v;
        *is_image = false;
        return true;
    }
    return false;
}


bool picco_comics_smbc_name(const char *name, bool *is_image,
                            int *year, int *month, int *day)
{
    if (!name || !is_image || strlen(name) < 11) return false;
    /* yyyymmdd- (length checked: short names must not read past NUL) */
    for (int i = 0; i < 8; i++)
        if (name[i] < '0' || name[i] > '9') return false;
    if (name[8] != '-') return false;
    int y = (name[0]-'0')*1000 + (name[1]-'0')*100 + (name[2]-'0')*10 + (name[3]-'0');
    int mo = (name[4]-'0')*10 + (name[5]-'0');
    int d = (name[6]-'0')*10 + (name[7]-'0');
    static const int mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int dmax = (mo >= 1 && mo <= 12) ? mdays[mo - 1] : 0;
    if (mo == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) dmax = 29;
    if (y < 2000 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > dmax)
        return false;
    const char *slug = name + 9;
    const char *dot = NULL;
    for (const char *p = slug; *p; p++) {
        if (*p == '.') {
            /* Exactly one dot: "brain.v2.png" / "brain.png.txt"
             * are not synced names, and listing them double-counts
             * a strip under a stem its sidecar never matches. */
            if (dot) return false;
            dot = p;
            continue;
        }
        if (dot) continue;   /* extension checked below */
        bool ok = (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') ||
                  *p == '-' || *p == '_';
        if (!ok) return false;
    }
    if (!dot || dot == slug) return false;
    const char *ext = dot + 1;
    if (strcmp(ext, "png") == 0 || strcmp(ext, "jpg") == 0 ||
        strcmp(ext, "jpeg") == 0)
        *is_image = true;
    else if (strcmp(ext, "txt") == 0)
        *is_image = false;
    else
        return false;
    if (year) *year = y;
    if (month) *month = mo;
    if (day) *day = d;
    return true;
}

bool picco_comics_smbc_same_stem(const char *a, const char *b)
{
    bool ia = false, ib = false;
    if (!picco_comics_smbc_name(a, &ia, NULL, NULL, NULL) ||
        !picco_comics_smbc_name(b, &ib, NULL, NULL, NULL))
        return false;
    const char *da = strrchr(a, '.'), *db = strrchr(b, '.');
    return da && db && (da - a) == (db - b) &&
           strncmp(a, b, (size_t)(da - a)) == 0;
}

int picco_comics_neighbor_num(int num, int dir)
{
    if (num <= 0) return 0;
    int next = dir < 0 ? num + 1 : num - 1;
    if (next == 404) next += dir < 0 ? 1 : -1;   /* the missing one */
    return next < 1 ? 0 : next;
}

int picco_comics_prefetch_num(int num, int dir, int latest)
{
    int next = picco_comics_neighbor_num(num, dir);
    if (!next) return 0;
    /* Newer only when known to exist: prefetching past the latest
     * is a speculative 404 on every turn at the newest comic. */
    if (dir < 0 && latest <= num) return 0;
    return next;
}

#ifdef ESP_PLATFORM
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "picco_formats.h"
#include "picco_http.h"
#include "picco_mangadex.h" /* picco_md_sniff_image */

static const char *TAG = "picco.comics";
#define COMICS_UA "PiccoMuse/0.1 (BOOX Picco e-reader)"
#define COMICS_JSON_MAX (64 * 1024)
#define COMICS_IMG_MAX (6 * 1024 * 1024)

static SemaphoreHandle_t s_mu;

void picco_comics_init(void)
{
    if (!s_mu) s_mu = xSemaphoreCreateMutex();
}

static void comics_err(char *err, size_t cap, const char *msg)
{
    if (err && cap) snprintf(err, cap, "%s", msg);
}

static bool mkdir_p(const char *dir)
{
    char buf[96];
    if (strlcpy(buf, dir, sizeof(buf)) >= sizeof(buf)) return false;
    for (char *p = buf + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (mkdir(buf, 0777) != 0 && errno != EEXIST) return false;
        *p = '/';
    }
    if (mkdir(buf, 0777) != 0 && errno != EEXIST) return false;
    struct stat st;
    return stat(dir, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool file_size(const char *path, long *size)
{
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if (size) *size = (long)st.st_size;
    return true;
}

/* FAT rename doesn't overwrite, and remove-then-rename loses the
 * old copy if the second rename fails. Swap via .bak, restoring
 * on failure (same pattern as sync/reader). */
static bool rename_swap(const char *part, const char *dest)
{
    char bak[160];
    if (snprintf(bak, sizeof(bak), "%s.bak", dest) >= (int)sizeof(bak))
        return false;
    remove(bak);   /* stale .bak from a crashed swap */
    bool had = rename(dest, bak) == 0;
    if (rename(part, dest) == 0) {
        if (had) remove(bak);
        return true;
    }
    if (had) rename(bak, dest);
    return false;
}

/* Crash mid-swap parks the previous copy in .bak with the
 * canonical name missing: put it back before reading, or a torn
 * sidecar/image/.bad forces a re-download (and fails offline).
 * No-op when the canonical file exists (a stale .bak beside it is
 * prune's job). Caller holds the comics mutex where one applies. */
static void restore_bak(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0) return;
    char bak[160];
    if (snprintf(bak, sizeof(bak), "%s.bak", path) < (int)sizeof(bak))
        rename(bak, path);
}

/* --- HTTP ------------------------------------------------------------ */

/* GET a small JSON body. Returns the HTTP status (200 + *out set), or
 * <= 0 on a transport failure. Caller frees *out.
 * Via picco_http_open_follow, not perform(): perform() follows
 * redirects internally and would silently downgrade https -> http;
 * the follower rejects a downgrade before any body is read (the
 * rider download_image already had). */
static int get_json(const char *url, char **out, char *err, size_t err_cap)
{
    *out = NULL;
    esp_http_client_config_t cfg = {
        .url = url,
        .user_agent = COMICS_UA,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
        .timeout_ms = 20000,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) { comics_err(err, err_cap, "Out of memory"); return -1; }
    int64_t deadline_us = esp_timer_get_time() + 45000000LL;
    int code = picco_http_open_follow(cli); /* https stays https */
    char *buf = NULL;
    size_t len = 0, cap = 0;
    bool too_big = false, oom = false, read_ok = code == 200;
    if (read_ok) {
        int64_t want = esp_http_client_get_content_length(cli);
        if (want > COMICS_JSON_MAX) { too_big = true; read_ok = false; }
        uint8_t *io = heap_caps_malloc(4096,
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!io) { oom = true; read_ok = false; }
        int r = 0;
        while (read_ok && (r = esp_http_client_read(cli, (char *)io, 4096)) > 0) {
            if (esp_timer_get_time() > deadline_us) { read_ok = false; break; }
            if (len + (size_t)r + 1 > cap) {
                size_t nc = cap ? cap * 2 : 4096;
                while (nc < len + (size_t)r + 1) nc *= 2;
                if (nc > COMICS_JSON_MAX + 1) { too_big = true; break; }
                char *nb = heap_caps_realloc(buf, nc,
                                             MALLOC_CAP_SPIRAM |
                                                 MALLOC_CAP_8BIT);
                if (!nb) { oom = true; break; }
                buf = nb;
                cap = nc;
            }
            memcpy(buf + len, io, (size_t)r);
            len += (size_t)r;
        }
        if (r < 0) read_ok = false;
        if (want >= 0 && len != (size_t)want) read_ok = false;
        free(io);
        if (buf) buf[len] = '\0';
    }
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    if (!read_ok || !buf) {
        if (too_big) comics_err(err, err_cap, "xkcd reply too large");
        else if (oom) comics_err(err, err_cap, "Out of memory");
        else if (code == 429)
            comics_err(err, err_cap, "xkcd is busy (429) - wait a bit");
        else if (code > 0 && code != 404 && err && err_cap)
            snprintf(err, err_cap, "xkcd HTTP %d", code);
        else if (code <= 0)
            comics_err(err, err_cap, "Can't reach xkcd (check Wi-Fi)");
        else
            comics_err(err, err_cap, "xkcd reply interrupted");
        ESP_LOGW(TAG, "GET %s: HTTP %d len %u", url, code, (unsigned)len);
        free(buf);
        /* A 200 with no usable body is a failed reply, not a
         * success with a NULL out. */
        return code > 0 && code != 200 ? code : -1;
    }
    *out = buf;
    return 200;
}

/* Download url to dest via .part + rename, sniffing the result.
 * dest is rewritten to the sniffed extension (a .png URL serving a
 * JPEG lands as .jpg). 0 saved, 1 undecodable (not saved, err
 * explains), -1 failed. */
static int download_image(const char *url, char *dest, size_t dest_cap,
                          char *err, size_t err_cap)
{
    char part[128];
    if (snprintf(part, sizeof(part), "%s.part", dest) >= (int)sizeof(part)) {
        comics_err(err, err_cap, "Comic path too long");
        return -1;
    }
    esp_http_client_config_t cfg = {
        .url = url,
        .user_agent = COMICS_UA,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
        .timeout_ms = 30000,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) { comics_err(err, err_cap, "Out of memory"); return -1; }
    int64_t deadline_us = esp_timer_get_time() + 120000000LL;
    int code = picco_http_open_follow(cli); /* https stays https */
    if (code != 200) {
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        if (code == 429)
            comics_err(err, err_cap, "xkcd is busy (429) - wait a bit");
        else if (code > 0 && err && err_cap)
            snprintf(err, err_cap, "Comic image HTTP %d", code);
        else
            comics_err(err, err_cap, "Comic image failed (check Wi-Fi)");
        return -1;
    }
    int64_t want = esp_http_client_get_content_length(cli);
    if (want > COMICS_IMG_MAX) {
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        comics_err(err, err_cap, "Comic image too large");
        return -1;
    }
    uint8_t *io = heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    FILE *f = io ? fopen(part, "wb") : NULL;
    if (!f) {
        free(io);
        esp_http_client_close(cli);
        esp_http_client_cleanup(cli);
        comics_err(err, err_cap, io ? "Can't write to microSD"
                                    : "Out of memory");
        return -1;
    }
    size_t got = 0;
    int r = 0;
    bool ok = true;
    while ((r = esp_http_client_read(cli, (char *)io, 4096)) > 0) {
        if (esp_timer_get_time() > deadline_us) { ok = false; break; }
        if (fwrite(io, 1, (size_t)r, f) != (size_t)r) { ok = false; break; }
        got += (size_t)r;
        if (got > COMICS_IMG_MAX) { ok = false; break; }
    }
    if (r < 0) ok = false;
    if (fclose(f) != 0) ok = false;
    free(io);
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    if (!ok || got == 0 || (want >= 0 && got != (size_t)want)) {
        remove(part);
        comics_err(err, err_cap,
                   got > COMICS_IMG_MAX ? "Comic image too large"
                                        : "Comic download interrupted");
        return -1;
    }
    /* Sniff before saving: the decoder is baseline-JPEG /
     * non-interlaced-PNG only, so anything else is title + alt.
     * 256 KB of head puts the SOF within reach even past a fat EXIF
     * block; a JPEG still unproven after that is not kept. */
    uint8_t *head = heap_caps_malloc(262144, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    picco_md_img_t img = PICCO_MD_IMG_UNKNOWN;
    bool gif = false, webp = false;
    bool sniffed = false;
    if (head) {
        FILE *hf = fopen(part, "rb");
        if (hf) {
            size_t n = fread(head, 1, 262144, hf);
            sniffed = n > 0;
            fclose(hf);
            gif = n >= 4 && memcmp(head, "GIF8", 4) == 0;
            webp = n >= 12 && memcmp(head, "RIFF", 4) == 0 &&
                   memcmp(head + 8, "WEBP", 4) == 0;
            img = picco_md_sniff_image(head, n);
        }
        free(head);
    }
    if (!sniffed) {
        /* Sniff never ran (OOM / SD read error): transient, not a
         * format verdict — no permanent .bad entry. */
        remove(part);
        comics_err(err, err_cap,
                   head ? "Can't read comic from microSD"
                        : "Out of memory");
        return -1;
    }
    bool decodable = img == PICCO_MD_IMG_JPEG || img == PICCO_MD_IMG_PNG ||
                     img == PICCO_MD_IMG_PNG_INTERLACED; /* Adam7 ok */
    if (!decodable) {
        remove(part);
        comics_err(err, err_cap,
                   img == PICCO_MD_IMG_JPEG_OTHER
                       ? "Progressive JPEG - can't show this one"
                   : img == PICCO_MD_IMG_PNG_INTERLACED
                       ? "Interlaced PNG - can't show this one"
                   : gif ? "GIF - can't show this one"
                   : webp ? "WebP - can't show this one"
                       : "Image format the Picco can't show");
        return 1;
    }
    /* Name it for what it is, not what the URL claimed. */
    {
        char *dot = strrchr(dest, '.');
        const char *real_ext = (img == PICCO_MD_IMG_PNG ||
                                img == PICCO_MD_IMG_PNG_INTERLACED)
                                   ? ".png" : ".jpg";
        if (!dot || strlcpy(dot, real_ext, dest_cap - (size_t)(dot - dest)) >=
                        dest_cap - (size_t)(dot - dest)) {
            remove(part);
            comics_err(err, err_cap, "Comic path too long");
            return -1;
        }
    }
    if (!rename_swap(part, dest)) {
        remove(part);
        comics_err(err, err_cap, "Can't save comic to microSD");
        return -1;
    }
    return 0;
}

/* --- Cache ----------------------------------------------------------- */

static void sidecar_path(int num, char *out, size_t cap)
{
    snprintf(out, cap, PICCO_COMICS_DIR "/%d.json", num);
}

static bool parse_meta(const char *json, picco_comic_t *out)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    memset(out, 0, sizeof(*out));
    const cJSON *num = cJSON_GetObjectItemCaseSensitive(root, "num");
    const cJSON *img = cJSON_GetObjectItemCaseSensitive(root, "img");
    /* valuedouble, not valueint: a huge/hostile num must not rely
     * on cJSON's int cast. Comic numbers are small integers. */
    bool ok = cJSON_IsNumber(num) && num->valuedouble >= 1 &&
              num->valuedouble <= 1000000 &&
              num->valuedouble == (double)(int)num->valuedouble &&
              cJSON_IsString(img) && img->valuestring[0] &&
              strlen(img->valuestring) < sizeof(out->img); /* no truncated URL */
    if (ok) {
        out->num = (int)num->valuedouble;
        strlcpy(out->img, img->valuestring, sizeof(out->img));
        const cJSON *v;
        v = cJSON_GetObjectItemCaseSensitive(root, "safe_title");
        if (!cJSON_IsString(v) || !v->valuestring[0])
            v = cJSON_GetObjectItemCaseSensitive(root, "title");
        if (cJSON_IsString(v)) {
            picco_comics_copy_utf8(out->title, sizeof(out->title),
                                   v->valuestring);
            for (char *c = out->title; *c; c++)
                if (*c == '\n') *c = ' ';   /* title is one line */
        }
        v = cJSON_GetObjectItemCaseSensitive(root, "alt");
        if (cJSON_IsString(v)) picco_comics_copy_utf8(out->alt,
                                       sizeof(out->alt), v->valuestring);
        /* year/month/day arrive as strings. */
        struct { const char *key; int *dst; } dates[3] = {
            {"year", &out->year}, {"month", &out->month}, {"day", &out->day}};
        for (int i = 0; i < 3; i++) {
            v = cJSON_GetObjectItemCaseSensitive(root, dates[i].key);
            if (cJSON_IsString(v)) {
                /* Strict digits: atoi("99999999999") is UB and
                 * atoi("2026x") silently accepts junk. */
                int val = 0;
                bool good = v->valuestring[0] != '\0';
                for (const char *d = v->valuestring; good && *d; d++) {
                    if (*d < '0' || *d > '9') good = false;
                    else if (val < 100000) val = val * 10 + (*d - '0');
                }
                *dates[i].dst = good ? val : 0;
            } else if (cJSON_IsNumber(v) &&
                       v->valuedouble >= 0 && v->valuedouble <= 100000 &&
                       v->valuedouble == (double)(int)v->valuedouble)
                *dates[i].dst = (int)v->valuedouble;
        }
        static const int mdays[12] =
            {31,28,31,30,31,30,31,31,30,31,30,31};
        int dmax = (out->month >= 1 && out->month <= 12)
                       ? mdays[out->month - 1] : 0;
        if (out->month == 2 && out->year % 4 == 0 &&
            (out->year % 100 != 0 || out->year % 400 == 0))
            dmax = 29;
        if (out->year < 2000 || out->year > 2100 || dmax == 0 ||
            out->day < 1 || out->day > dmax)
            out->year = out->month = out->day = 0;   /* no bogus date line */
    }
    cJSON_Delete(root);
    return ok;
}

static bool read_sidecar(int num, picco_comic_t *out)
{
    char path[96];
    sidecar_path(num, path, sizeof(path));
    restore_bak(path);
    long size = 0;
    if (!file_size(path, &size) || size <= 0 || size > COMICS_JSON_MAX)
        return false;
    char *buf = heap_caps_malloc((size_t)size + 1,
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return false;
    bool ok = false;
    FILE *f = fopen(path, "rb");
    if (f) {
        ok = fread(buf, 1, (size_t)size, f) == (size_t)size;
        fclose(f);
    }
    if (ok) {
        buf[size] = '\0';
        ok = parse_meta(buf, out) && out->num == num;
    }
    free(buf);
    return ok;
}

static void write_sidecar(int num, const char *json)
{
    char path[96], part[112];
    sidecar_path(num, path, sizeof(path));
    if (snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
        return;
    FILE *f = fopen(part, "wb");
    if (!f) return;
    size_t n = strlen(json);
    bool ok = fwrite(json, 1, n, f) == n;
    if (fclose(f) != 0) ok = false;
    if (!ok || !rename_swap(part, path))
        remove(part);
}

/* Negative cache: <num>.bad holds the one-line reason the image
 * can't be shown, so revisits don't re-download it. */
static void write_bad(int num, const char *reason)
{
    char path[96], part[112];
    snprintf(path, sizeof(path), PICCO_COMICS_DIR "/%d.bad", num);
    if (snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
        return;
    FILE *f = fopen(part, "wb");
    if (!f) return;
    const char *r = reason && reason[0] ? reason
                                        : "Image format the Picco can't show";
    bool ok = fprintf(f, "%.90s\n", r) > 0;
    if (fclose(f) != 0) ok = false;
    if (!ok || !rename_swap(part, path))
        remove(part);
}

static bool read_bad(int num, char *err, size_t err_cap)
{
    char path[96];
    snprintf(path, sizeof(path), PICCO_COMICS_DIR "/%d.bad", num);
    restore_bak(path);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char line[96] = {0};
    size_t n = fread(line, 1, sizeof(line) - 1, f);
    fclose(f);
    line[n] = '\0';
    line[strcspn(line, "\r\n")] = '\0';
    /* A generic decode verdict from the broken-inflate build
     * (dd3922c) poisoned good strips forever: purge and retry.
     * Real format verdicts ("can't show") stay negative-cached. */
    if (strstr(line, "didn't decode") || strstr(line, "decode failed") ||
        strstr(line, "Couldn't show")) {
        remove(path);
        return false;
    }
    /* Torn .bad: controls/invalid UTF-8 must not tofu the status. */
    if (err && err_cap) {
        picco_comics_copy_utf8(err, err_cap, line);
        if (!err[0])
            comics_err(err, err_cap,
                       "Image format the Picco can't show");
    }
    return true;
}

void picco_comics_mark_bad(int num, const char *reason)
{
    if (num <= 0) return;
    picco_comics_init();
    if (s_mu) xSemaphoreTake(s_mu, portMAX_DELAY);
    if (mkdir_p(PICCO_COMICS_DIR)) {
        /* .bak/.part too: cached_image restores a parked .bak
         * when the canonical name is missing, which would
         * resurrect the undecodable image past the .bad check. */
        static const char *const exts[9] = {
            "png", "jpg", "jpeg", "png.bak", "jpg.bak", "jpeg.bak",
            "png.part", "jpg.part", "jpeg.part"};
        char path[96];
        for (int i = 0; i < 9; i++) {
            snprintf(path, sizeof(path), PICCO_COMICS_DIR "/%d.%s",
                     num, exts[i]);
            remove(path);
        }
        write_bad(num, reason);
    }
    if (s_mu) xSemaphoreGive(s_mu);
}

/* The cached image for num, whatever decodable extension it landed
 * as. Returns false when none is on the card.
 *
 * Same number under two extensions (URL ext changed, a USB copy, a
 * re-download that sniffed differently): the newest file wins and
 * the stale other-ext copies are deleted, so a fixed png-first
 * probe can't resurrect an old strip forever. Ties keep the
 * png > jpg > jpeg probe order. Caller holds the comics mutex. */
static bool cached_image(int num, char *out, size_t cap)
{
    static const char *const exts[3] = {"png", "jpg", "jpeg"};
    char paths[3][96];
    bool have[3] = {false, false, false};
    int best = -1;
    time_t best_mtime = 0;
    for (int i = 0; i < 3; i++) {
        snprintf(paths[i], sizeof(paths[i]),
                 PICCO_COMICS_DIR "/%d.%s", num, exts[i]);
        restore_bak(paths[i]);
        struct stat st;
        if (stat(paths[i], &st) != 0 || !S_ISREG(st.st_mode) ||
            st.st_size <= 0)
            continue;
        have[i] = true;
        if (best < 0 || st.st_mtime > best_mtime) {
            best = i;
            best_mtime = st.st_mtime;
        }
    }
    if (best < 0) return false;
    if (strlcpy(out, paths[best], cap) >= cap) return false;
    for (int i = 0; i < 3; i++)
        if (have[i] && i != best) remove(paths[i]);
    return true;
}

static int newest_cached_below(int limit)
{
    DIR *d = opendir(PICCO_COMICS_DIR);
    if (!d) return 0;
    int best = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        int num;
        bool is_image;
        if (picco_comics_cache_name(e->d_name, &num, &is_image) && is_image &&
            num < limit && num > best)
            best = num;
    }
    closedir(d);
    return best;
}

/* Newest saved comic that actually loads (sidecar + image),
 * stepping past a torn sidecar instead of failing the offline
 * open on the newest image alone. Bounded attempts. */
static bool load_newest_cached(picco_comic_t *out,
                               char *img_path, size_t img_cap)
{
    int limit = 1000001;
    for (int tries = 0; tries < 16; tries++) {
        int cached = newest_cached_below(limit);
        if (cached <= 0) return false;
        if (read_sidecar(cached, out) &&
            cached_image(cached, img_path, img_cap))
            return true;
        limit = cached;
    }
    return false;
}

/* Cache cap, counted over every cached comic (image and/or sidecar
 * — a sidecar-only comic still takes a slot). Only this folder.
 *
 * A latest fetch (page open) prunes to PICCO_COMICS_CACHE_KEEP,
 * which keeps the newest comics. While doomscrolling backwards the
 * cap is only a hard ceiling at twice that, and victims are the
 * comics farthest from keep_num (the one being viewed / just
 * fetched), so scrolling back never deletes the comic on screen,
 * the ones around it, or the newest saved comic. */
static int cmp_int(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static void prune_cache(int keep_num, bool latest_fetch)
{
    /* Stale .part/.bak from a crashed download/swap: the cache-name
     * scan below never counts them, so they'd sit forever. Loads
     * are mutex-serialized, so no live download owns one here.
     * One removal per scan (removing mid-readdir can skip entries
     * on FAT), bounded so a junk-filled folder can't stall a load. */
    for (int rounds = 0; rounds < 32; rounds++) {
        DIR *pd = opendir(PICCO_COMICS_DIR);
        if (!pd) break;
        char stale[128] = {0};
        struct dirent *pe;
        while ((pe = readdir(pd)) != NULL) {
            size_t ln = strlen(pe->d_name);
            const char *suffix = NULL;
            if (ln > 5 && strcmp(pe->d_name + ln - 5, ".part") == 0)
                suffix = pe->d_name + ln - 5;
            else if (ln > 4 && strcmp(pe->d_name + ln - 4, ".bak") == 0)
                suffix = pe->d_name + ln - 4;
            if (!suffix) continue;
            char stem[64];
            size_t sn = (size_t)(suffix - pe->d_name);
            if (sn >= sizeof(stem)) continue;
            memcpy(stem, pe->d_name, sn);
            stem[sn] = '\0';
            int n2;
            bool im2;
            if (!picco_comics_cache_name(stem, &n2, &im2)) continue;
            snprintf(stale, sizeof(stale), PICCO_COMICS_DIR "/%.100s",
                     pe->d_name);
            break;
        }
        closedir(pd);
        if (!stale[0] || remove(stale) != 0) break;
    }
    DIR *d = opendir(PICCO_COMICS_DIR);
    if (!d) return;
    /* PSRAM list, whole folder scanned: the old int[512] on the
     * stack both cost 2 KB and stopped the scan at 512 entries,
     * so newest could be missed and the tail never pruned. */
    int cap = 256, count = 0;
    int *nums = heap_caps_malloc((size_t)cap * sizeof(int),
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!nums) { closedir(d); return; }
    int newest = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        int num;
        bool is_image;
        if (!picco_comics_cache_name(e->d_name, &num, &is_image))
            continue;
        if (num > newest) newest = num;
        if (count == cap) {
            int *nb = heap_caps_realloc(nums,
                                        (size_t)cap * 2 * sizeof(int),
                                        MALLOC_CAP_SPIRAM |
                                            MALLOC_CAP_8BIT);
            if (!nb) { free(nums); closedir(d); return; }
            nums = nb;
            cap *= 2;
        }
        nums[count++] = num;
    }
    closedir(d);
    /* Sort + dedupe (image/sidecar/.bad share a number). */
    qsort(nums, (size_t)count, sizeof(int), cmp_int);
    int uniq = 0;
    for (int i = 0; i < count; i++)
        if (i == 0 || nums[i] != nums[i - 1]) nums[uniq++] = nums[i];
    count = uniq;
    int limit = latest_fetch ? PICCO_COMICS_CACHE_KEEP
                             : PICCO_COMICS_CACHE_KEEP * 2;
    while (count > limit) {
        /* Victim: farthest from keep_num, never keep_num or newest. */
        int victim = -1, victim_dist = -1;
        for (int i = 0; i < count; i++) {
            if (nums[i] == keep_num || nums[i] == newest) continue;
            int dist = nums[i] > keep_num ? nums[i] - keep_num
                                          : keep_num - nums[i];
            if (dist > victim_dist) {
                victim_dist = dist;
                victim = i;
            }
        }
        if (victim < 0) break;
        char path[96];
        /* Swap/download leftovers too, or a .bak resurrects the
         * pruned comic on its next probe. */
        static const char *const exts[15] = {
            "png", "jpg", "jpeg", "json", "bad",
            "png.bak", "jpg.bak", "jpeg.bak", "json.bak", "bad.bak",
            "png.part", "jpg.part", "jpeg.part", "json.part",
            "bad.part"};
        for (int k = 0; k < 15; k++) {
            snprintf(path, sizeof(path), PICCO_COMICS_DIR "/%d.%s",
                     nums[victim], exts[k]);
            remove(path);
        }
        nums[victim] = nums[--count];
    }
    free(nums);
}

/* --- Load ------------------------------------------------------------ */

/* Latest fetch failed: the newest saved comic beats an error
 * screen, with the reason kept in the status line. */
static bool latest_fallback(picco_comic_t *out,
                            char *img_path, size_t img_cap,
                            char *err, size_t err_cap, const char *why)
{
    if (!load_newest_cached(out, img_path, img_cap)) return false;
    if (err && err_cap)
        snprintf(err, err_cap, "%.70s - newest saved comic", why);
    prune_cache(out->num, true);
    return true;
}

static int load_locked(int num, picco_comic_t *out,
                       char *img_path, size_t img_cap,
                       char *err, size_t err_cap)
{
    if (err && err_cap) err[0] = '\0';
    if (img_path && img_cap) img_path[0] = '\0';
    if (!out || num < 0 || !img_path || img_cap < 64) {
        comics_err(err, err_cap, "Bad comic number");
        return -1;
    }
    if (!mkdir_p(PICCO_COMICS_DIR)) {
        comics_err(err, err_cap, "Can't use the microSD comics folder");
        return -1;
    }

    /* Cache hit: sidecar + image, no network at all. */
    if (num > 0 && read_sidecar(num, out) &&
        cached_image(num, img_path, img_cap)) {
        prune_cache(num, false);
        return 0;
    }

    /* Negative cache hit: known undecodable, no re-download. */
    if (num > 0 && read_sidecar(num, out) && read_bad(num, err, err_cap)) {
        prune_cache(num, false);
        return 1;
    }

    bool have_meta = num > 0 && read_sidecar(num, out);
    if (!have_meta) {
        char url[64];
        if (num > 0)
            snprintf(url, sizeof(url), "https://xkcd.com/%d/info.0.json", num);
        else
            strlcpy(url, "https://xkcd.com/info.0.json", sizeof(url));
        char *json = NULL;
        int code = get_json(url, &json, err, err_cap);
        if (code == 404 && num > 0) {
            if (err && err_cap)
                snprintf(err, err_cap, "xkcd #%d doesn't exist%s", num,
                         num == 404 ? " (that's the joke)" : "");
            return 2;
        }
        if (code != 200 || !json) {
            if (num == 0) {
                char why[96];
                snprintf(why, sizeof(why), "%s",
                         err && err[0] ? err : "Offline");
                if (latest_fallback(out, img_path, img_cap,
                                    err, err_cap, why))
                    return 0;
                comics_err(err, err_cap, why);
            }
            return -1;
        }
        bool ok = parse_meta(json, out) && (num == 0 || out->num == num);
        if (ok) write_sidecar(out->num, json);
        free(json);
        if (!ok) {
            if (num == 0 && latest_fallback(out, img_path, img_cap,
                                            err, err_cap,
                                            "Bad xkcd reply"))
                return 0;
            comics_err(err, err_cap, "Bad xkcd reply");
            return -1;
        }
    }

    if (cached_image(out->num, img_path, img_cap)) {
        prune_cache(out->num, num == 0);
        return 0;
    }
    if (read_bad(out->num, err, err_cap)) {
        prune_cache(out->num, num == 0);
        return 1;
    }
    char ext[8];
    if (!picco_comics_img_ext(out->img, ext, sizeof(ext))) {
        comics_err(err, err_cap, "Image format the Picco can't show");
        write_bad(out->num, err);
        prune_cache(out->num, num == 0); /* sidecar-only still counts */
        return 1;
    }
    char dest[96];
    snprintf(dest, sizeof(dest), PICCO_COMICS_DIR "/%d.%s", out->num, ext);
    int rc = download_image(out->img, dest, sizeof(dest), err, err_cap);
    if (rc == 0 && strlcpy(img_path, dest, img_cap) >= img_cap) rc = -1;
    if (rc == 1) write_bad(out->num, err);
    if (rc >= 0) prune_cache(out->num, num == 0);
    if (rc == -1 && num == 0) {
        /* Today's image failed transiently: newest saved beats an
         * error screen (its sidecar is already written for retry). */
        char why[96];
        snprintf(why, sizeof(why), "%s",
                 err && err[0] ? err : "Comic download failed");
        if (latest_fallback(out, img_path, img_cap, err, err_cap, why))
            return 0;
        comics_err(err, err_cap, why);
    }
    return rc;
}

int picco_comics_load(int num, picco_comic_t *out,
                      char *img_path, size_t img_cap,
                      char *err, size_t err_cap)
{
    picco_comics_init();
    if (s_mu) xSemaphoreTake(s_mu, portMAX_DELAY);
    int rc = load_locked(num, out, img_path, img_cap, err, err_cap);
    if (s_mu) xSemaphoreGive(s_mu);
    return rc;
}

void picco_comics_prefetch(int num)
{
    if (num <= 0) return;
    picco_comic_t meta;
    char path[96], err[64];
    picco_comics_load(num, &meta, path, sizeof(path), err, sizeof(err));
}

static picco_comic_render_t render_bw1_impl(const char *img_path,
                                            uint8_t *bw1, int w, int h,
                                            int cx, int cy)
{
    if (!img_path || !bw1 || w <= 0 || h <= 0 || w > 1024 || h > 1024)
        return PICCO_COMIC_RENDER_TRANSIENT;   /* caller bug, not the image */
    long size = 0;
    if (!file_size(img_path, &size) || size <= 0)
        return PICCO_COMIC_RENDER_TRANSIENT;   /* SD hiccup: keep the cache */
    if (size > COMICS_IMG_MAX)
        return PICCO_COMIC_RENDER_UNDECODABLE;   /* deterministically too big */
    /* A PNG streams from SD (picco_fmt_png_file_sized): loading a
     * multi-MB xkcd PNG whole beside the decode buffers OOM-failed
     * strips the folder-manga path shows fine. JPEGs still load. */
    bool is_png = false;
    {
        FILE *hf = fopen(img_path, "rb");
        uint8_t sig[8];
        if (hf) {
            is_png = fread(sig, 1, 8, hf) == 8 &&
                     memcmp(sig, "\x89PNG\r\n\x1a\n", 8) == 0;
            fclose(hf);
        }
    }
    uint8_t *img = is_png ? NULL
                          : heap_caps_malloc((size_t)size,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const bool zoom = cx >= 0 && cy >= 0;
    const int dw = zoom ? w * 2 : w, dh = zoom ? h * 2 : h;
    uint8_t *gray = heap_caps_malloc((size_t)dw * dh,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *e0 = heap_caps_calloc(w + 2, sizeof(int16_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *e1 = heap_caps_calloc(w + 2, sizeof(int16_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    picco_comic_render_t rc = PICCO_COMIC_RENDER_TRANSIENT;   /* OOM until proven otherwise */
    if ((img || is_png) && gray && e0 && e1) {
        bool read_ok = is_png;
        if (!is_png) {
            FILE *f = fopen(img_path, "rb");
            read_ok = f && fread(img, 1, (size_t)size, f) == (size_t)size;
            if (f) fclose(f);
        }
        if (read_ok) {
            esp_err_t derr = is_png
                                 ? picco_fmt_png_file_sized(img_path, gray, dw, dh)
                                 : picco_fmt_image_sized(img, (size_t)size, gray, dw, dh);
            if (derr != ESP_OK) {
                rc = PICCO_COMIC_RENDER_UNDECODABLE;
            } else { /* Floyd-Steinberg, same as the manga page dither */
                int bpr = (w + 7) / 8;
                memset(bw1, 0, (size_t)bpr * h);
                /* Zoom: crop the w x h window centred on the finger
                 * (permille of the fitted comic), clamped in-frame. */
                int ox = 0, oy = 0;
                if (zoom) {
                    ox = cx * dw / 1000 - w / 2;
                    oy = cy * dh / 1000 - h / 2;
                    if (ox < 0) ox = 0;
                    if (oy < 0) oy = 0;
                    if (ox > dw - w) ox = dw - w;
                    if (oy > dh - h) oy = dh - h;
                }
                for (int y = 0; y < h; y++) {
                    memset(e1, 0, (size_t)(w + 2) * sizeof(int16_t));
                    for (int x = 0; x < w; x++) {
                        int v = gray[(y + oy) * dw + (x + ox)] + e0[x + 1];
                        int out = v < 128 ? 0 : 255;
                        if (!out) bw1[y * bpr + (x >> 3)] |= (uint8_t)(0x80 >> (x & 7));
                        int q = v - out;
                        e0[x + 2] += (int16_t)(q * 7 / 16);
                        e1[x] += (int16_t)(q * 3 / 16);
                        e1[x + 1] += (int16_t)(q * 5 / 16);
                        e1[x + 2] += (int16_t)(q / 16);
                    }
                    int16_t *t = e0; e0 = e1; e1 = t;
                }
                rc = PICCO_COMIC_RENDER_OK;
            }
        }
        /* Short fread / fopen failure stays TRANSIENT: the cached
         * image is kept and a revisit retries instead of .bad. */
    }
    free(img);
    free(gray);
    free(e0);
    free(e1);
    return rc;
}

picco_comic_render_t picco_comics_render_bw1(const char *img_path,
                                             uint8_t *bw1, int w, int h)
{
    return render_bw1_impl(img_path, bw1, w, h, -1, -1);
}

picco_comic_render_t picco_comics_render_bw1_zoom(const char *img_path,
                                                  uint8_t *bw1, int w, int h,
                                                  int cx, int cy)
{
    if (cx < 0) cx = 0;
    if (cx > 1000) cx = 1000;
    if (cy < 0) cy = 0;
    if (cy > 1000) cy = 1000;
    return render_bw1_impl(img_path, bw1, w, h, cx, cy);
}

/* --- SMBC: synced folder listing (route B) ------------------------ */

#define SMBC_MAX_LIST 128
#define SMBC_NAME_MAX 128

/* Newest-first image names in PICCO_SMBC_DIR. PSRAM list, caller
 * frees. Returns count (<= SMBC_MAX_LIST), -1 when no folder. */
static int smbc_list(char (**names_out)[SMBC_NAME_MAX])
{
    *names_out = NULL;
    DIR *d = opendir(PICCO_SMBC_DIR);
    if (!d) return -1;
    char (*names)[SMBC_NAME_MAX] = heap_caps_malloc(
        SMBC_MAX_LIST * SMBC_NAME_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!names) { closedir(d); return -1; }
    int n = 0;
    struct dirent *e;
    /* Whole folder: stopping at 512 entries could miss the newest
     * strips entirely and leave the tail unpruned forever. */
    while ((e = readdir(d)) != NULL) {
        bool is_image = false;
        if (!picco_comics_smbc_name(e->d_name, &is_image, NULL, NULL, NULL) ||
            !is_image || strlen(e->d_name) >= SMBC_NAME_MAX)
            continue;
        if (n < SMBC_MAX_LIST) {
            strlcpy(names[n], e->d_name, SMBC_NAME_MAX);
            n++;
        } else {
            /* Keep the newest SMBC_MAX_LIST, not the first scanned:
             * prune must never delete a newer comic than one kept. */
            int oldest = 0;
            for (int i = 1; i < n; i++)
                if (strcmp(names[i], names[oldest]) < 0) oldest = i;
            if (strcmp(e->d_name, names[oldest]) > 0)
                strlcpy(names[oldest], e->d_name, SMBC_NAME_MAX);
        }
    }
    closedir(d);
    /* Date-prefixed names sort chronologically as strings. */
    for (int i = 1; i < n; i++) {
        char tmp[SMBC_NAME_MAX];
        strlcpy(tmp, names[i], sizeof(tmp));
        int j = i - 1;
        while (j >= 0 && strcmp(names[j], tmp) < 0) {
            memcpy(names[j + 1], names[j], SMBC_NAME_MAX);
            j--;
        }
        memcpy(names[j + 1], tmp, SMBC_NAME_MAX);
    }
    /* Same strip synced under two extensions lists once (the sort
     * puts .png ahead of .jpg/.jpeg for a stem, so the first of a
     * run is the keeper); counting both would double the strip in
     * the doomscroll and skew every index after it. The spare file
     * is sync-owned, so it is left on the card, just not listed. */
    int w = 0;
    for (int i = 0; i < n; i++) {
        if (w > 0 && picco_comics_smbc_same_stem(names[w - 1], names[i]))
            continue;
        if (w != i) memcpy(names[w], names[i], SMBC_NAME_MAX);
        w++;
    }
    *names_out = names;
    return w;
}

int picco_smbc_count(void)
{
    char (*names)[SMBC_NAME_MAX] = NULL;
    int n = smbc_list(&names);
    free(names);
    return n < 0 ? 0 : n;
}

int picco_smbc_index_of(const char *name)
{
    if (!name || !name[0]) return -1;
    char (*names)[SMBC_NAME_MAX] = NULL;
    int n = smbc_list(&names);
    int idx = -1;
    for (int i = 0; i < n; i++)
        if (strcmp(names[i], name) == 0) { idx = i; break; }
    free(names);
    return idx;
}

static void smbc_prune(char (*names)[SMBC_NAME_MAX], int n)
{
    for (int i = PICCO_COMICS_CACHE_KEEP; i < n; i++) {
        char path[160];
        snprintf(path, sizeof(path), PICCO_SMBC_DIR "/%.127s", names[i]);
        /* Every extension for the stem, sidecar included: removing
         * only the listed ext would resurrect the strip next list
         * via its same-stem spare. */
        char *dot = strrchr(path, '.');
        if (!dot) { remove(path); continue; }
        /* Swap leftovers too, or a .bak resurrects the pruned
         * strip's title/image on a later read. */
        static const char *const exts[10] = {
            ".png", ".jpg", ".jpeg", ".txt",
            ".png.bak", ".jpg.bak", ".jpeg.bak", ".txt.bak",
            ".png.part", ".txt.part"};
        for (int k = 0; k < 10; k++) {
            strlcpy(dot, exts[k], sizeof(path) - (size_t)(dot - path));
            remove(path);
        }
    }
}

int picco_smbc_load(int index, picco_comic_t *out,
                    char *img_path, size_t img_cap,
                    char *err, size_t err_cap)
{
    if (!out || !img_path || img_cap < 32) return -1;
    memset(out, 0, sizeof(*out));
    if (index < 0) index = 0;
    char (*names)[SMBC_NAME_MAX] = NULL;
    int n = smbc_list(&names);
    if (n < 0) {
        comics_err(err, err_cap,
                   "No SMBC yet - turn SMBC on in Sync & Sources, then Sync");
        return 1;
    }
    smbc_prune(names, n);
    if (n > PICCO_COMICS_CACHE_KEEP) n = PICCO_COMICS_CACHE_KEEP;
    out->total = n;
    if (index >= n) {
        free(names);
        comics_err(err, err_cap, n == 0
            ? "No SMBC yet - turn SMBC on in Sync & Sources, then Sync"
            : "That's the oldest SMBC on the card");
        return 1;
    }
    const char *name = names[index];
    bool is_image = false;
    picco_comics_smbc_name(name, &is_image, &out->year, &out->month, &out->day);
    out->num = index + 1;
    if (snprintf(img_path, img_cap, PICCO_SMBC_DIR "/%.127s", name) >=
            (int)img_cap) {
        free(names);
        comics_err(err, err_cap, "SMBC path too long");
        return -1;
    }
    /* Title/hover from the .txt sidecar; slug humanised as fallback. */
    char side[160];
    if (strlcpy(side, img_path, sizeof(side)) >= sizeof(side)) side[0] = '\0';
    char *dot = strrchr(side, '.');
    if (dot) strlcpy(dot, ".txt", sizeof(side) - (size_t)(dot - side));
    FILE *f = side[0] ? fopen(side, "rb") : NULL;
    if (!f && side[0]) {
        /* Crash mid-sync-swap parks the sidecar in .txt.bak. */
        char bak[168];
        if (snprintf(bak, sizeof(bak), "%s.bak", side) < (int)sizeof(bak))
            f = fopen(bak, "rb");
    }
    if (f) {
        char text[512];
        size_t got = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
        text[got] = '\0';
        char *nl = strchr(text, '\n');
        if (nl) {
            *nl = '\0';
            picco_comics_copy_utf8(out->alt, sizeof(out->alt), nl + 1);
            /* Blank separator lines / trailing whitespace would
             * waste the alt's four display lines. */
            char *start = out->alt;
            while (*start == '\n' || *start == '\r' || *start == ' ')
                start++;
            if (start != out->alt)
                memmove(out->alt, start, strlen(start) + 1);
            char *end = out->alt + strlen(out->alt);
            while (end > out->alt &&
                   (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' '))
                *--end = '\0';
        }
        size_t tl = strlen(text);
        while (tl > 0 && (text[tl - 1] == '\r' || text[tl - 1] == '\n' ||
                          text[tl - 1] == ' '))
            text[--tl] = '\0';   /* CRLF sidecar: no stray \r in title */
        const char *title = text;
        while (*title == ' ') title++;
        picco_comics_copy_utf8(out->title, sizeof(out->title), title);
    }
    if (!out->title[0]) {
        const char *slug = name + 9;
        size_t o = 0;
        for (const char *p = slug; *p && *p != '.' && o + 1 < sizeof(out->title); p++)
            out->title[o++] = (*p == '-' || *p == '_') ? ' ' : *p;
        out->title[o] = '\0';
        if (out->title[0] >= 'a' && out->title[0] <= 'z')
            out->title[0] = (char)(out->title[0] - 'a' + 'A');
    }
    free(names);
    return 0;
}

#endif /* ESP_PLATFORM */
