/* Comics (xkcd) — see picco_comics.h. */
#include "picco_comics.h"

#include <stdio.h>
#include <stdlib.h>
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
        strcmp(out, "png") == 0 || strcmp(out, "gif") == 0)
        return true;
    out[0] = '\0';
    return false;
}

const char *picco_comics_bad_reason(const char *reason)
{
    /* Fresh generic verdicts carry "yet": the exact pre-GIF
     * wording is the stale marker picco_comics_bad_stale purges,
     * so a strip condemned before the GIF decoder existed
     * (Calvin/Garfield, Harry 2026-12-22) retries once, while a
     * strip that still fails today stays negative-cached. */
    if (!reason || !reason[0] || strstr(reason, "didn't decode") ||
        strstr(reason, "decode failed") ||
        strstr(reason, "Couldn't show") ||
        strcmp(reason, "Image format the Picco can't show") == 0)
        return "Image format the Picco can't show yet";
    return reason;
}

bool picco_comics_bad_stale(const char *line)
{
    if (!line || !line[0]) return false;
    return strstr(line, "didn't decode") ||
           strstr(line, "decode failed") ||
           strstr(line, "Couldn't show") ||
           strcmp(line, "Image format the Picco can't show") == 0;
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
        /* Invisible blanks feeds/editors insert (&#x200B; blank
         * paragraphs, raw NBSP) draw tofu in titles/alt: NBSP,
         * narrow NBSP, Unicode blanks, NEL and LS/PS read as a
         * space; ZWSP, BOM, word joiner, soft hyphen, bidi
         * marks/embeddings/overrides/isolates, U+180E and C1
         * controls drop. ZWNJ/ZWJ keep their joining behaviour. */
        if (cp == 0xA0 || cp == 0x85 || cp == 0x1680 ||
            (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 ||
            cp == 0x2029 || cp == 0x202F || cp == 0x205F ||
            cp == 0x3000) {
            out[w++] = ' ';
            r += need;
            continue;
        }
        if (cp == 0x200B || cp == 0xFEFF || cp == 0x2060 || cp == 0xAD ||
            cp == 0x180E || cp == 0x200E || cp == 0x200F ||
            (cp >= 0x202A && cp <= 0x202E) ||
            (cp >= 0x2066 && cp <= 0x2069) ||
            (cp >= 0x80 && cp <= 0x9F)) {
            r += need;
            continue;
        }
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
        strcmp(ext, "png") == 0 || strcmp(ext, "gif") == 0) {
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
        strcmp(ext, "jpeg") == 0 || strcmp(ext, "gif") == 0)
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

void picco_comics_feed_cache_date(const char *name,
                                  int *year, int *month, int *day)
{
    bool is_image = false;
    int y = 0, m = 0, d = 0;
    bool ok = picco_comics_smbc_name(name, &is_image, &y, &m, &d);
    if (!ok && name) {
        /* The unsaved-strip placeholder passes a bare manifest stem
         * (no extension), which smbc_name rejects, so its date
         * always showed as unknown. Retry with a dummy extension;
         * the same date/slug validation still applies. */
        char with_ext[64];
        int w = snprintf(with_ext, sizeof(with_ext), "%s.png", name);
        if (w > 0 && (size_t)w < sizeof(with_ext))
            ok = picco_comics_smbc_name(with_ext, &is_image, &y, &m, &d);
    }
    if (!ok || (y == 2100 && m == 1 && d == 1))   /* undated sentinel */
        y = m = d = 0;
    if (year) *year = y;
    if (month) *month = m;
    if (day) *day = d;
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

int picco_comics_feed_skip_target(int index, int dir, int total,
                                  int skips)
{
    if (skips >= 2) return -1;
    int next = index + (dir < 0 ? -1 : 1);
    if (next < 0) return -1;
    if (total > 0 && next >= total) return -1;
    return next;
}

int picco_comics_feed_display_total(int feed_n, int manifest_n)
{
    if (feed_n < 0) feed_n = 0;
    return manifest_n > feed_n ? manifest_n : feed_n;
}

/* --- Feed comic sources: table + pure parser (host-tested) --- */

static const struct { const char *name, *slug, *url; } FEED_SRC[] = {
    { "Cyanide",      "cyanide",       "https://explosm.net/rss.xml" },
    { "Calvin",       "calvin",        "https://comiccaster.xyz/rss/calvinandhobbes" },
    { "Garfield",     "garfield",      "https://comiccaster.xyz/rss/garfield" },
    { "Peanuts",      "peanuts",       "https://comiccaster.xyz/rss/peanuts" },
    { "Oatmeal",      "oatmeal",       "https://theoatmeal.com/feed/rss" },
    { "Poorly Drawn", "poorlydrawn",   "https://poorlydrawnlines.com/feed/" },
    { "Extra Fab",    "extrafabulous", "https://www.extrafabulouscomics.com/blog-feed.xml" },
};

const char *picco_comics_feed_name(int feed)
{
    return feed >= 0 && feed < PICCO_COMIC_FEED_COUNT ? FEED_SRC[feed].name : "?";
}
const char *picco_comics_feed_slug(int feed)
{
    return feed >= 0 && feed < PICCO_COMIC_FEED_COUNT ? FEED_SRC[feed].slug : "feed";
}
const char *picco_comics_feed_url(int feed)
{
    return feed >= 0 && feed < PICCO_COMIC_FEED_COUNT ? FEED_SRC[feed].url : "";
}
const char *picco_comics_source_name(int src)
{
    if (src == 0) return "xkcd";
    if (src == 1) return "SMBC";
    return picco_comics_feed_name(src - 2);
}

/* Cap one whole query param ("?width=2800" / "&quality=100") at
 * max, rewritten right-aligned in place so length never grows.
 * A name inside another param ("maxwidth=") or in the path
 * ("width=2800-strip.jpg") is not the optimizer param: rewriting
 * it mangled the URL while the real width stayed 2800. */
static void cap_query_param(char *url, const char *name, long max)
{
    size_t nlen = strlen(name);
    for (char *p = strstr(url, name); p; p = strstr(p + nlen, name)) {
        if (p == url || (p[-1] != '?' && p[-1] != '&')) continue;
        char *d = p + nlen;
        if (*d < '0' || *d > '9') continue;
        long v = 0;
        char *e = d;
        while (*e >= '0' && *e <= '9') {
            if (v < 100000) v = v * 10 + (*e - '0');   /* no overflow */
            e++;
        }
        if (v > max) {
            char digits[16];
            int nd = (int)(e - d);
            int md = snprintf(digits, sizeof(digits), "%ld", max);
            for (int i = 0; i < nd; i++)
                d[i] = i < nd - md ? '0' : digits[i - (nd - md)];
        }
        /* No break: a duplicated param ("width=100&width=2800")
         * is resolved last-wins by common CDNs, so capping only
         * the first still fetched the 2800px strip. */
    }
}

/* Wix path transform param ("/v1/fit/w_1000,h_1000,al_c,q_80/"):
 * name preceded by ',' or '/' and digits ended by ',', '/',
 * '?', '#' or NUL. A filename "w_1000.png" or slug
 * "w_1000-strip" is not a transform and must not rewrite.
 * Returns the digit run, or NULL. */
static char *wix_param(char *url, const char *name, int *len, long *val)
{
    size_t nlen = strlen(name);
    for (char *p = strstr(url, name); p; p = strstr(p + nlen, name)) {
        if (p == url || (p[-1] != ',' && p[-1] != '/')) continue;
        char *d = p + nlen;
        if (*d < '0' || *d > '9') continue;
        long v = 0;
        char *e = d;
        while (*e >= '0' && *e <= '9') {
            if (v < 100000) v = v * 10 + (*e - '0');
            e++;
        }
        if (*e && *e != ',' && *e != '/' && *e != '?' && *e != '#')
            continue;
        *len = (int)(e - d);
        *val = v;
        return d;
    }
    return NULL;
}

static void rewrite_digits(char *d, int nd, long v)
{
    char digits[16];
    int md = snprintf(digits, sizeof(digits), "%ld", v);
    if (md > nd) return;   /* never grow the URL */
    for (int i = 0; i < nd; i++)
        d[i] = i < nd - md ? '0' : digits[i - (nd - md)];
}

void picco_comics_img_url_fix(char *url, size_t cap)
{
    if (!url || !cap) return;
    /* Drop enc_avif first: it frees room, and a near-cap http://
     * (or protocol-relative) Wix URL otherwise had no space for
     * the scheme upgrade below and was rejected as not-https
     * even though the avif removal then left it short enough. */
    char *a;
    while ((a = strstr(url, "enc_avif,")) != NULL)   /* Wix: no AVIF */
        memmove(a, a + 9, strlen(a + 9) + 1);
    while ((a = strstr(url, ",enc_avif")) != NULL)
        memmove(a, a + 9, strlen(a + 9) + 1);
    /* Sole transform ("/v1/fill/enc_avif/x.png") has no comma:
     * it survived both loops above and Wix served AVIF the
     * Picco can't decode, negative-caching the strip. */
    while ((a = strstr(url, "/enc_avif/")) != NULL)
        memmove(a + 1, a + 10, strlen(a + 10) + 1);
    /* Scheme is case-insensitive: "HTTP://..." is the same strip,
     * and feed_img_ok would reject it as not-https. */
    bool http = true;
    for (int i = 0; i < 7; i++) {
        char c = url[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != "http://"[i]) { http = false; break; }
    }
    if (http && strlen(url) + 2 <= cap) {
        memmove(url + 8, url + 7, strlen(url + 7) + 1);
        memcpy(url, "https://", 8);
    }
    /* Protocol-relative "//cdn/..." inherits the page scheme;
     * og:image/main-comic on https pages means https. Without
     * this feed_img_ok rejects the strip outright. */
    if (url[0] == '/' && url[1] == '/' && url[2] && url[2] != '/' &&
        strlen(url) + 7 <= cap) {
        memmove(url + 6, url, strlen(url) + 1);
        memcpy(url, "https:", 6);
    }
    /* Optimizer params (GoComics/Wix): Picco is 480 wide, zoom 2x.
     * width=2800&quality=85 strips (Garfield) wasted bandwidth and
     * decode RAM; cap at 720 / q70 in place, same length.
     * quality=100 is three digits and slipped the old cap. */
    cap_query_param(url, "width=", 720);
    cap_query_param(url, "quality=", 70);
    /* Wix transforms carry size in the path, not the query
     * (Extra Fab: w_1000,h_1000,q_80 = 536KB vs 356KB capped).
     * Scale w_/h_ together so a fill crop keeps its aspect. */
    {
        int wl = 0, hl = 0, ql = 0;
        long wv = 0, hv = 0, qv = 0;
        char *wd = wix_param(url, "w_", &wl, &wv);
        char *hd = wix_param(url, "h_", &hl, &hv);
        long big = wv > hv ? wv : hv;
        if (big > 720) {
            if (wd) rewrite_digits(wd, wl, wv * 720 / big < 1 ? 1
                                            : wv * 720 / big);
            if (hd) rewrite_digits(hd, hl, hv * 720 / big < 1 ? 1
                                            : hv * 720 / big);
        }
        char *qd = wix_param(url, "q_", &ql, &qv);
        if (qd && qv > 70) rewrite_digits(qd, ql, 70);
    }
}

static char lower_c(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}
/* Tag whitespace: XML allows space/tab/CR/LF, HTML adds FF.
 * A CRLF feed that wraps a long tag ("<enclosure url=\r\n
 * \"...\">", "<item\r\n>") is the same strip; knowing only
 * space/tab/LF dropped its image, title or whole item. */
static bool tag_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}
static bool ci_starts(const char *p, const char *word)
{
    while (*word) {
        if (lower_c(*p) != lower_c(*word)) return false;
        p++; word++;
    }
    return true;
}
/* First case-insensitive needle in [s,e), or NULL. */
static const char *find_ci(const char *s, const char *e, const char *needle)
{
    size_t n = strlen(needle);
    if (!n || (size_t)(e - s) < n) return NULL;
    for (const char *p = s; p + n <= e; p++)
        if (ci_starts(p, needle)) return p;
    return NULL;
}

/* Tag-closing '>' in [s,e), or NULL: a '>' inside a quoted
 * attribute value (alt="a>b" before src=) is not the tag end —
 * the naive memchr truncated the tag there and the strip's
 * src/url/href after it was never seen. A quote only opens a
 * value right after '=' (spaces aside), so an apostrophe in an
 * unquoted value cannot swallow the real tag end. */
static const char *tag_end(const char *s, const char *e)
{
    char quote = 0;
    for (const char *p = s; p < e; p++) {
        if (quote) {
            if (*p == quote) quote = 0;
        } else if (*p == '>') {
            return p;
        } else if (*p == '"' || *p == '\'') {
            const char *q = p;
            while (q > s && tag_ws(q[-1])) q--;
            if (q > s && q[-1] == '=') quote = *p;
        }
    }
    return NULL;
}

/* Decode [s,e) into out: CDATA unwrapped, entities decoded, tags
 * optionally stripped, whitespace collapsed. UTF-8 safe via
 * picco_comics_copy_utf8 on the result. Returns false when the
 * decoded text did not fit whole (tmp or out): a truncated URL
 * cuts extensionless and passes feed_img_ok/feed_link_ok, so URL
 * callers must reject it and try the next candidate; title/date
 * callers ignore the result and keep the truncated text. */
static bool decode_range(const char *s, const char *e, bool strip_tags,
                         char *out, size_t cap)
{
    char tmp[640];
    size_t o = 0;
    bool truncated = false;
    if (!cap) return false;
    out[0] = '\0';
    while (s < e && o + 8 < sizeof(tmp)) {
        if (e - s >= 9 && strncmp(s, "<![CDATA[", 9) == 0) {
            const char *end = find_ci(s + 9, e, "]]>");
            if (!end) end = e;
            const char *p = s + 9;
            for (; p < end && o + 1 < sizeof(tmp); p++) {
                char c = *p;
                if (c == '\r' || c == '\n' || c == '\t' || c == '\f') c = ' ';
                if (c == ' ' && (!o || tmp[o - 1] == ' ')) continue;
                tmp[o++] = c;
            }
            for (; p < end; p++)
                if (*p != ' ' && *p != '\r' && *p != '\n' && *p != '\t' &&
                    *p != '\f')
                    truncated = true;
            s = end < e ? end + 3 : e;
            continue;
        }
        if (strip_tags && *s == '<') {
            const char *gt = tag_end(s, e);
            if (!gt) break;
            s = gt + 1;
            if (o && tmp[o - 1] != ' ') tmp[o++] = ' ';
            continue;
        }
        if (*s == '&') {
            const char *semi = memchr(s, ';', (size_t)(e - s) < 12 ?
                                      (size_t)(e - s) : 12);
            if (semi) {
                char ent[16];
                size_t n = (size_t)(semi - s - 1);
                if (n < sizeof(ent)) {
                    memcpy(ent, s + 1, n); ent[n] = '\0';
                    long cp = -1;
                    if (!strcmp(ent, "amp")) cp = '&';
                    else if (!strcmp(ent, "lt")) cp = '<';
                    else if (!strcmp(ent, "gt")) cp = '>';
                    else if (!strcmp(ent, "quot")) cp = '"';
                    else if (!strcmp(ent, "apos") || !strcmp(ent, "#39")) cp = '\'';
                    else if (!strcmp(ent, "nbsp")) cp = ' ';
                    /* Common named punctuation in feed titles
                     * (same set Reddit/EPUB decode): literal
                     * "&rsquo;" on screen is a title Harry
                     * cannot read as written. */
                    else if (!strcmp(ent, "hellip")) cp = 0x2026;
                    else if (!strcmp(ent, "mdash")) cp = 0x2014;
                    else if (!strcmp(ent, "ndash")) cp = 0x2013;
                    else if (!strcmp(ent, "lsquo")) cp = 0x2018;
                    else if (!strcmp(ent, "rsquo")) cp = 0x2019;
                    else if (!strcmp(ent, "ldquo")) cp = 0x201C;
                    else if (!strcmp(ent, "rdquo")) cp = 0x201D;
                    else if (!strcmp(ent, "copy")) cp = 0xA9;
                    else if (!strcmp(ent, "reg")) cp = 0xAE;
                    else if (!strcmp(ent, "trade")) cp = 0x2122;
                    else if (!strcmp(ent, "deg")) cp = 0xB0;
                    else if (!strcmp(ent, "middot")) cp = 0xB7;
                    else if (!strcmp(ent, "laquo")) cp = 0xAB;
                    else if (!strcmp(ent, "raquo")) cp = 0xBB;
                    else if (ent[0] == '#' &&
                             (ent[1] == 'x' || ent[1] == 'X')) {
                        char *endp = NULL;
                        long v = strtol(ent + 2, &endp, 16);
                        if (endp && *endp == '\0' && endp != ent + 2)
                            cp = v;
                    } else if (ent[0] == '#') {
                        char *endp = NULL;
                        long v = strtol(ent + 1, &endp, 10);
                        if (endp && *endp == '\0' && endp != ent + 1)
                            cp = v;
                    }
                    /* cp 0 / surrogates / out of range stay literal:
                     * an embedded NUL would truncate the title. */
                    if (cp >= 1 && cp < 0x110000 &&
                        !(cp >= 0xD800 && cp <= 0xDFFF)) {
                        if (cp == ' ' || cp == '\t' || cp == '\n' ||
                            cp == '\r' || cp == '\f') {
                            if (o && tmp[o - 1] != ' ') tmp[o++] = ' ';
                            s = semi + 1;
                            continue;
                        }
                        if (cp < 0x80) tmp[o++] = (char)cp;
                        else if (cp < 0x800) {
                            tmp[o++] = (char)(0xC0 | (cp >> 6));
                            tmp[o++] = (char)(0x80 | (cp & 0x3F));
                        } else if (cp < 0x10000) {
                            tmp[o++] = (char)(0xE0 | (cp >> 12));
                            tmp[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                            tmp[o++] = (char)(0x80 | (cp & 0x3F));
                        } else {
                            tmp[o++] = (char)(0xF0 | (cp >> 18));
                            tmp[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
                            tmp[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                            tmp[o++] = (char)(0x80 | (cp & 0x3F));
                        }
                        s = semi + 1;
                        continue;
                    }
                }
            }
        }
        char c = *s++;
        if (c == '\r' || c == '\n' || c == '\t' || c == '\f') c = ' ';
        if (c == ' ' && (!o || tmp[o - 1] == ' ')) continue;
        tmp[o++] = c;
    }
    /* Loop stopped on tmp full with input left: truncated unless
     * only collapsible whitespace remained. */
    for (; s < e; s++)
        if (*s != ' ' && *s != '\r' && *s != '\n' && *s != '\t' &&
            *s != '\f')
            truncated = true;
    while (o && tmp[o - 1] == ' ') o--;
    tmp[o] = '\0';
    if (o >= cap) truncated = true;
    picco_comics_copy_utf8(out, cap, tmp);
    return !truncated;
}

/* Text of <tag>...</tag> inside [s,e); false when absent.
 * *trunc (when non-NULL) reports decode_range truncation. */
static bool tag_text(const char *s, const char *e, const char *tag,
                     char *out, size_t cap, bool *trunc)
{
    char open[40], close[40];
    snprintf(open, sizeof(open), "<%s", tag);
    snprintf(close, sizeof(close), "</%s>", tag);
    const char *p = s;
    while ((p = find_ci(p, e, open)) != NULL) {
        char after = p[strlen(open)];
        if (after == '>' || tag_ws(after) || after == '/') break;
        p++;
    }
    if (trunc) *trunc = false;
    if (!p) return false;
    const char *gt = tag_end(p, e);
    if (!gt) return false;
    if (gt > p && gt[-1] == '/') { if (cap) out[0] = '\0'; return true; }
    const char *end = find_ci(gt + 1, e, close);
    if (!end) end = e;
    bool whole = decode_range(gt + 1, end, true, out, cap);
    if (trunc) *trunc = !whole;
    return true;
}

/* Attribute name="value" (either quote, entity-decoded) in [s,e).
 * *trunc (when non-NULL) reports decode_range truncation. */
static bool attr_value(const char *s, const char *e, const char *name,
                       char *out, size_t cap, bool *trunc)
{
    if (trunc) *trunc = false;
    const char *p = s;
    size_t n = strlen(name);
    /* Quote-aware scan (mirroring tag_end): a name inside an
     * earlier attribute's quoted value is that value's text,
     * not an attribute — title="see url=https://…/wrong.png"
     * shadowed the real enclosure url=, and a " type=" inside
     * the url value overrode the declared type. A quote opens
     * only after '=', so an apostrophe in an unquoted value
     * (title=don't) cannot swallow the rest of the tag. */
    char quote = 0;
    for (; p < e; p++) {
        if (quote) {
            if (*p == quote) quote = 0;
            continue;
        }
        if (*p == '"' || *p == '\'') {
            const char *b = p;
            while (b > s && tag_ws(b[-1])) b--;
            if (b > s && b[-1] == '=') quote = *p;
            continue;
        }
        if ((size_t)(e - p) < n || !ci_starts(p, name)) continue;
        /* Attribute name must stand alone (not data-src, srcset). */
        bool before_ok = p == s || tag_ws(p[-1]) || p[-1] == '<';
        const char *q = p + n;
        while (q < e && tag_ws(*q)) q++;
        if (before_ok && q < e && *q == '=') {
            q++;
            while (q < e && tag_ws(*q)) q++;
            if (q < e && (*q == '"' || *q == '\'')) {
                char quote = *q++;
                const char *end = memchr(q, quote, (size_t)(e - q));
                if (!end) end = e;
                bool whole = decode_range(q, end, false, out, cap);
                if (trunc) *trunc = !whole;
                return out[0] != '\0';
            }
            const char *end = q;
            while (end < e && !tag_ws(*end) && *end != '>')
                end++;
            bool whole = decode_range(q, end, false, out, cap);
            if (trunc) *trunc = !whole;
            return out[0] != '\0';
        }
        p += n;
    }
    if (cap) out[0] = '\0';
    return false;
}

static bool feed_date_valid(int y, int m, int d)
{
    static const int mdays[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (y < 1991 || m < 1 || m > 12 || d < 1) return false;
    int maxd = mdays[m - 1];
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        maxd = 29;
    return d <= maxd;
}

static void parse_feed_date(const char *text, int *y, int *m, int *d)
{
    static const char *months[] = { "Jan","Feb","Mar","Apr","May","Jun",
                                    "Jul","Aug","Sep","Oct","Nov","Dec" };
    *y = *m = *d = 0;
    int a, b, c;
    if (sscanf(text, "%4d-%2d-%2d", &a, &b, &c) == 3 &&
        feed_date_valid(a, b, c)) {
        *y = a; *m = b; *d = c;   /* ISO: 2026-09-24T... */
        return;
    }
    static const char *full[] = { "January","February","March","April",
                                  "May","June","July","August",
                                  "September","October","November",
                                  "December" };
    for (int i = 0; i < 12; i++) {
        const char *p = text;
        while ((p = strstr(p, months[i])) != NULL) {
            /* Abbrev ("Dec") or full name ("December") only, at a
             * word boundary — not "Decade" or a slug fragment. */
            const char *after = p + 3;
            bool boundary = p == text ||
                !((p[-1] >= 'a' && p[-1] <= 'z') ||
                  (p[-1] >= 'A' && p[-1] <= 'Z'));
            if (boundary && strncmp(p, full[i], strlen(full[i])) == 0)
                after = p + strlen(full[i]);
            else if (!boundary ||
                     (*after >= 'a' && *after <= 'z') ||
                     (*after >= 'A' && *after <= 'Z')) {
                p += 3;
                continue;
            }
            /* Integers after the month, skipping separators:
             * "Dec 2026" (day before), "December 20, 2026". */
            int nums[2] = {0, 0}, nn = 0;
            for (const char *q = after; *q && nn < 2; q++) {
                if (*q >= '0' && *q <= '9') {
                    int v = 0;
                    while (*q >= '0' && *q <= '9') {
                        /* Saturate: a hostile feed date with a
                         * 20-digit number must not overflow. */
                        if (v < 100000) v = v * 10 + (*q - '0');
                        q++;
                    }
                    nums[nn++] = v;
                    q--;
                } else if (*q != ' ' && *q != ',' && *q != '\t')
                    break;
            }
            if (nn == 2 && nums[0] <= 31 && nums[1] > 1990) {
                if (feed_date_valid(nums[1], i + 1, nums[0])) {
                    *y = nums[1]; *m = i + 1; *d = nums[0];
                }   /* else Feb 30: undated */
                return;
            }
            /* RFC 822: "Sun, 20 Dec 2026 ..." / "20 December 2026" */
            if (nn >= 1 && nums[0] > 1990) {
                a = nums[0];
                const char *q = p;
                while (q > text && q[-1] == ' ') q--;
                const char *day_end = q;
                while (q > text && q[-1] >= '0' && q[-1] <= '9') q--;
                if (q < day_end && day_end - q <= 2 &&
                    sscanf(q, "%2d", &b) == 1 &&
                    feed_date_valid(a, i + 1, b)) {
                    *y = a; *m = i + 1; *d = b;
                }   /* else Feb 30: undated */
                return;
            }
            p += 3;
        }
    }
}

/* Site-furniture image (logo/avatar/spacer/...), matched as a
 * filename token, not a substring: a strip whose slug merely
 * contains the word ("the-logo-strip.png", "banner-day.png",
 * a host or query mentioning it) is the comic Harry asked for,
 * and substring matching rejected it as unshowable. Furniture
 * shapes kept: a path component or basename stem that is the
 * word (logo.png, /avatar/x), word+digits (favicon32), or the
 * word paired with a furniture qualifier (site-logo, logo-dark,
 * banner-ad, sprite-sheet, avatar-default). */
static bool ci_range_eq(const char *s, const char *e, const char *word)
{
    size_t n = strlen(word);
    return (size_t)(e - s) == n && ci_starts(s, word);
}
static bool junk_token(const char *s, const char *e)
{
    static const char *junk[] = { "favicon", "logo", "avatar",
                                  "spacer", "sprite", "banner" };
    for (size_t i = 0; i < sizeof(junk) / sizeof(junk[0]); i++) {
        if (ci_range_eq(s, e, junk[i])) return true;
        size_t n = strlen(junk[i]);
        if ((size_t)(e - s) > n && ci_starts(s, junk[i])) {
            bool digits = true;
            for (const char *p = s + n; p < e; p++)
                if (*p < '0' || *p > '9') digits = false;
            if (digits) return true;   /* favicon32, logo2 */
        }
    }
    return false;
}
static bool junk_qualifier(const char *s, const char *e)
{
    static const char *qual[] = {
        "ad", "ads", "dark", "light", "white", "black", "default",
        "sheet", "icon", "small", "large", "main", "site", "header",
        "footer", "img", "image", "photo", "pic", "transparent",
        "full", "wide", "round", "square", "profile", "user",
        "blank", "clear", "empty", "placeholder", "brand", "nav",
        "top", "v1", "v2",
    };
    if (s < e && *s >= '0' && *s <= '9') return true;  /* 32x32 */
    for (size_t i = 0; i < sizeof(qual) / sizeof(qual[0]); i++)
        if (ci_range_eq(s, e, qual[i])) return true;
    return false;
}
static bool junk_img_url(const char *url)
{
    const char *end = url + strlen(url);
    const char *q = strchr(url, '?');
    if (q) end = q;
    const char *frag = strchr(url, '#');
    if (frag && frag < end) end = frag;
    const char *path = strchr(url + 8, '/');
    if (!path || path >= end) return false;
    /* A furniture directory component (/logo/, /avatar/). */
    const char *base = path + 1;
    for (const char *comp = path + 1; comp < end;) {
        const char *slash = memchr(comp, '/', (size_t)(end - comp));
        const char *cend = slash ? slash : end;
        if (slash && junk_token(comp, cend)) return true;
        base = comp;
        if (!slash) break;
        comp = slash + 1;
    }
    /* Basename stem tokens split on '-'/'_'. */
    const char *stem_end = end;
    for (const char *p = base; p < end; p++)
        if (*p == '.') stem_end = p;
    if (stem_end == base) stem_end = end;
    const char *tok[16];
    const char *toke[16];
    int nt = 0;
    for (const char *p = base; p < stem_end && nt < 16;) {
        const char *t = p;
        while (t < stem_end && *t != '-' && *t != '_' && *t != '.') t++;
        if (t > p) { tok[nt] = p; toke[nt] = t; nt++; }
        p = t + 1;
    }
    for (int i = 0; i < nt; i++) {
        if (!junk_token(tok[i], toke[i])) continue;
        if (nt == 1) return true;
        if (i == 0 && junk_qualifier(tok[1], toke[1])) return true;
        if (i == nt - 1 &&
            junk_qualifier(tok[nt - 2], toke[nt - 2])) return true;
    }
    return false;
}

/* A comic-page link the Picco can actually fetch for og:image:
 * https with a real host, no userinfo, no spaces/quotes. A
 * relative or non-https link kept by the parser is a strip that
 * errors on every visit (the fetch failure is not negative-
 * cached), so the parser clears it and the item stands or falls
 * on its image alone. */
static bool feed_link_ok(const char *url)
{
    if (!ci_starts(url, "https://") || !url[8] || url[8] == '/')
        return false;
    for (const char *p = url + 8; *p && *p != '/' && *p != '?' &&
         *p != '#'; p++)
        if (*p == '@') return false;
    for (const char *p = url; *p; p++)
        if ((unsigned char)*p <= ' ' || *p == '"' || *p == '\\' ||
            *p == '<' || *p == '>')
            return false;
    return true;
}

/* A strip image the Picco can plausibly show: https, no userinfo,
 * jpg/png/gif or extensionless (GoComics/Wix asset URLs); never
 * webp/svg/avif/tiff/audio, never site furniture. */
static bool feed_img_ok(const char *url)
{
    if (!ci_starts(url, "https://") || !url[8] || url[8] == '/')
        return false;
    for (const char *p = url + 8; *p && *p != '/' && *p != '?' && *p != '#'; p++)
        if (*p == '@') return false;
    for (const char *p = url; *p; p++)
        if ((unsigned char)*p <= ' ' || *p == '"' || *p == '\\' ||
            *p == '<' || *p == '>')
            return false;
    if (junk_img_url(url)) return false;
    char ext[8];
    if (picco_comics_img_ext(url, ext, sizeof(ext))) return true;
    /* Extensionless (GoComics assets) or Wix-style .png/v1/...:
     * reject a known-unshowable extension on ANY path component,
     * not just the URL tail. A .tiff/.mp3 enclosure or a Wix
     * .webp/v1/fill/.../quality_auto og:image used to pass, get
     * downloaded, fail the sniff and negative-cache the strip
     * without ever trying the thumbnail/twitter fallback. */
    static const char *bad[] = {
        "webp", "avif", "svg", "tif", "tiff", "bmp", "ico",
        "heic", "heif", "jxl", "mp3", "m4a", "mp4", "mov",
        "wav", "ogg", "pdf", "zip", "gz", "txt", "html",
        "htm", "xml", "json", "js", "mjs", "css", "map",
        "woff", "woff2", "ttf", "otf", "eot",
    };
    const char *end = url + strlen(url);
    const char *q = strchr(url, '?');
    if (q) end = q;
    const char *frag = strchr(url, '#');
    if (frag && frag < end) end = frag;
    const char *path = strchr(url + 8, '/');
    if (!path || path >= end) return true;   /* host only */
    for (const char *comp = path + 1; comp < end;) {
        const char *slash = memchr(comp, '/', (size_t)(end - comp));
        const char *cend = slash ? slash : end;
        const char *dot = NULL;
        for (const char *p = comp; p < cend; p++)
            if (*p == '.') dot = p;
        if (dot && dot > comp) {
            size_t n = (size_t)(cend - (dot + 1));
            bool alpha = n >= 2 && n <= 5;
            for (size_t i = 0; alpha && i < n; i++) {
                char c = dot[1 + i];
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9')))
                    alpha = false;
            }
            if (alpha)
                for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
                    if (strlen(bad[i]) == n &&
                        ci_starts(dot + 1, bad[i]))
                        return false;
        }
        if (!slash) break;
        comp = slash + 1;
    }
    return true;
}

/* Declared type/medium of an enclosure/media candidate in
 * [s,e): extensionless URLs pass feed_img_ok (GoComics assets),
 * so type="audio/mpeg" / type="image/webp" / medium="video"
 * is the only signal the candidate is not a showable strip —
 * taking it downloads, fails the sniff and negative-caches the
 * strip without trying the thumbnail/img fallback. No type (or
 * an ambiguous octet-stream) leaves the URL to decide. */
static bool feed_media_type_ok(const char *s, const char *e)
{
    char v[64];
    bool trunc;
    if (attr_value(s, e, "medium", v, sizeof(v), &trunc)) {
        if (trunc) return false;
        if (!ci_range_eq(v, v + strlen(v), "image")) return false;
    }
    if (!attr_value(s, e, "type", v, sizeof(v), &trunc))
        return true;
    if (trunc) return false;
    /* Parameters ("image/jpeg; charset=binary") don't change
     * the media type; surrounding spaces neither. */
    char *semi = strchr(v, ';');
    if (semi) *semi = '\0';
    size_t n = strlen(v);
    while (n && v[n - 1] == ' ') v[--n] = '\0';
    const char *t = v;
    while (*t == ' ') t++;
    if (!*t || !strchr(t, '/')) return true;   /* malformed: URL decides */
    static const char *ok[] = {
        "image/jpeg", "image/jpg", "image/pjpeg", "image/png",
        "image/x-png", "image/gif", "application/octet-stream",
    };
    for (size_t i = 0; i < sizeof(ok) / sizeof(ok[0]); i++)
        if (ci_range_eq(t, t + strlen(t), ok[i])) return true;
    return false;
}

/* End of the img tag starting near p: the first unquoted '>'
 * (or &gt; in entity-escaped description HTML), capped at
 * 8 KB. The old fixed 600-char scan missed src= behind a long
 * alt/class/transcript, while still letting a src-less img
 * borrow a following <script src="...png">; bounding by the
 * tag itself fixes both. A quote opens only after '=' (raw
 * or &quot;), mirroring tag_end, so '>' inside alt text and
 * apostrophes in unquoted values do not end the tag early. */
static const char *img_tag_limit(const char *p, const char *e)
{
    const char *cap = p + 8192 < e ? p + 8192 : e;
    char quote = 0; /* '"' / '\'' / 'Q' for &quot; */
    for (const char *q = p; q < cap; q++) {
        if (quote == 'Q') {
            if (ci_starts(q, "&quot;")) { quote = 0; q += 5; }
            continue;
        }
        if (quote) {
            if (*q == quote) quote = 0;
            continue;
        }
        if (*q == '>') return q;
        if (ci_starts(q, "&gt;")) return q;
        if (*q == '"' || *q == '\'' || ci_starts(q, "&quot;")) {
            const char *b = q;
            while (b > p && tag_ws(b[-1])) b--;
            if (b > p && b[-1] == '=') {
                if (*q == '"' || *q == '\'') quote = *q;
                else { quote = 'Q'; q += 5; }
            }
        }
    }
    return cap;
}

/* Pick one srcset candidate from [v,e): the largest width
 * descriptor up to 1000w, else the smallest above it, else
 * the first candidate. Conventional srcsets ascend (480w
 * before 980w), so first-candidate-only fetched the smallest
 * strip, blurry on zoom. Candidates are whitespace tokens,
 * never comma-split: commas inside a URL (Wix transforms)
 * survive, only a trailing separator comma is stripped. A
 * candidate whose URL cannot fit cap whole is skipped. When
 * truncated_end, a final URL token running into e may be cut
 * mid-URL and is excluded; earlier complete candidates stay
 * usable. Candidates in ban_s/ban_e[0..nban) are excluded:
 * the caller retries after its chosen candidate fails
 * feed_img_ok (a 980w WebP/AVIF/logo candidate must not hide
 * the usable 480w PNG in the same srcset). */
static bool srcset_pick(const char *v, const char *e, size_t cap,
                        bool truncated_end,
                        const char **ban_s, const char **ban_e,
                        int nban,
                        const char **out_s, const char **out_e)
{
    const char *first_s = NULL, *first_e = NULL;
    const char *le_s = NULL, *le_e = NULL;
    const char *gt_s = NULL, *gt_e = NULL;
    long le_w = 0, gt_w = 0;
    const char *p = v;
    while (p < e) {
        while (p < e && (tag_ws(*p) || *p == ',')) p++;
        if (p >= e) break;
        const char *us = p;
        while (p < e && !tag_ws(*p)) p++;
        const char *ue = p;
        if (ue == e && truncated_end) break; /* URL may be cut */
        long width = 0;
        if (ue > us && ue[-1] == ',') {
            ue--; /* separator comma, no descriptor */
        } else {
            const char *q = p;
            while (q < e && tag_ws(*q)) q++;
            const char *ts = q;
            while (q < e && !tag_ws(*q)) q++;
            const char *te = q;
            if (te > ts && te[-1] == ',') te--;
            /* Descriptor token: Nw (width), Nx / Nh accepted
             * as a descriptor with no width. Anything else is
             * the next candidate's URL (missing comma) and is
             * not consumed. */
            const char *d = ts;
            long num = 0;
            bool digits = false;
            while (d < te && *d >= '0' && *d <= '9') {
                if (num < 100000) num = num * 10 + (*d - '0');
                digits = true;
                d++;
            }
            bool desc = false;
            if (digits && d < te && d + 1 == te &&
                (*d == 'w' || *d == 'h')) {
                desc = true;
                if (*d == 'w') width = num;
            } else if (digits && d < te && *d == '.') {
                d++;
                bool frac = false;
                while (d < te && *d >= '0' && *d <= '9') {
                    frac = true;
                    d++;
                }
                if (frac && d < te && d + 1 == te && *d == 'x')
                    desc = true;
            } else if (digits && d < te && d + 1 == te &&
                       *d == 'x') {
                desc = true;
            }
            if (desc) p = q;
        }
        if (ue == us || (size_t)(ue - us) >= cap) continue;
        bool banned = false;
        for (int i = 0; i < nban; i++)
            if (ban_s[i] == us && ban_e[i] == ue) banned = true;
        if (banned) continue;
        if (!first_s) { first_s = us; first_e = ue; }
        if (width > 0 && width <= 1000 && width > le_w) {
            le_w = width; le_s = us; le_e = ue;
        } else if (width > 1000 && (!gt_s || width < gt_w)) {
            gt_w = width; gt_s = us; gt_e = ue;
        }
    }
    if (le_s) { *out_s = le_s; *out_e = le_e; return true; }
    if (gt_s) { *out_s = gt_s; *out_e = gt_e; return true; }
    if (first_s) { *out_s = first_s; *out_e = first_e; return true; }
    return false;
}

static bool feed_img_from(const char *s, const char *e,
                          char *out, size_t cap)
{
    /* enclosure / media:content / media:thumbnail url= first. */
    static const char *tags[] = { "<enclosure", "<media:content",
                                  "<media:thumbnail" };
    for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++) {
        const char *p = s;
        while ((p = find_ci(p, e, tags[i])) != NULL) {
            const char *gt = tag_end(p, e);
            if (!gt) break;
            bool trunc;
            if (feed_media_type_ok(p, gt) &&
                attr_value(p, gt, "url", out, cap, &trunc) && !trunc) {
                picco_comics_img_url_fix(out, cap);
                if (feed_img_ok(out)) return true;
            }
            p = gt + 1;
        }
    }
    /* Atom spells the enclosure as a link:
     * <link rel="enclosure" type="image/png" href="..."/>.
     * Missing it left img="" and forced the og:image page
     * fetch (erroring the strip when that failed) even though
     * the feed carried the strip image. Same guards as the
     * RSS enclosure: declared audio/webp type rejects. */
    {
        const char *p = s;
        while ((p = find_ci(p, e, "<link")) != NULL) {
            const char *gt = tag_end(p, e);
            if (!gt) break;
            char rel[24];
            bool trunc;
            if (attr_value(p, gt, "rel", rel, sizeof(rel), NULL) &&
                ci_range_eq(rel, rel + strlen(rel), "enclosure") &&
                feed_media_type_ok(p, gt) &&
                attr_value(p, gt, "href", out, cap, &trunc) &&
                !trunc) {
                picco_comics_img_url_fix(out, cap);
                if (feed_img_ok(out)) return true;
            }
            p = gt + 1;
        }
    }
    /* Then <img src= (raw in CDATA or entity-escaped in
     * description). Try every src=/data-src= candidate in the
     * tag ("src=" matches inside "data-src=" too): a lazy-load
     * tag's first src= is a spacer/data: placeholder with the
     * real strip in data-src=, and alt text can contain "src="
     * before the real attribute — first-candidate-only left
     * img="" and forced the og:image fallback fetch. */
    const char *p = s;
    while ((p = find_ci(p, e, "img")) != NULL) {
        const char *limit = img_tag_limit(p, e);
        const char *scan = p;
        for (int cand = 0; cand < 8; cand++) {
            const char *src = find_ci(scan, limit, "src");
            if (!src) break;
            scan = src + 3;
            /* Spaces/newline may surround '=' (srcset= is not src:
             * the char after "src" there is neither space nor '='). */
            const char *v = src + 3;
            while (v < limit && tag_ws(*v))
                v++;
            if (v >= limit || *v != '=') continue;
            v++;
            while (v < limit && tag_ws(*v))
                v++;
            if (v >= e) break;
            /* Quote-aware value scan, mirroring attr_value: only
             * the opening quote ends a quoted value, so an
             * apostrophe in a double-quoted URL cannot truncate
             * it to an extensionless URL feed_img_ok accepts;
             * an unquoted value ends at '>'/space. Entity-escaped
             * &quot; quoting (description HTML) ends at &quot;. */
            const char *end;
            if (ci_starts(v, "&quot;")) {
                v += 6;
                end = v;
                while (end < e && !ci_starts(end, "&quot;") &&
                       !ci_starts(end, "&lt;"))
                    end++;
            } else if (*v == '"' || *v == '\'') {
                char quote = *v++;
                end = memchr(v, quote, (size_t)(e - v));
                if (!end) end = e;
            } else {
                end = v;
                while (end < e && !tag_ws(*end) &&
                       *end != '>' && *end != '<' &&
                       !ci_starts(end, "&quot;") &&
                       !ci_starts(end, "&lt;"))
                    end++;
            }
            if (!decode_range(v, end, false, out, cap)) continue;
            picco_comics_img_url_fix(out, cap);
            if (feed_img_ok(out)) return true;
        }
        p += 3;
    }
    /* Second pass: srcset= (data-srcset= matches too), only
     * after every src/data-src candidate failed, so a real src
     * beats it and a spacer src + real srcset still lands.
     * srcset_pick chooses by width descriptor (ascending
     * srcsets would otherwise yield the smallest strip). */
    p = s;
    while ((p = find_ci(p, e, "img")) != NULL) {
        const char *limit = img_tag_limit(p, e);
        const char *scan = p;
        for (int cand = 0; cand < 4; cand++) {
            const char *src = find_ci(scan, limit, "srcset");
            if (!src) break;
            scan = src + 6;
            const char *v = src + 6;
            while (v < limit && tag_ws(*v))
                v++;
            if (v >= limit || *v != '=') continue;
            v++;
            while (v < limit && tag_ws(*v))
                v++;
            if (v >= e) break;
            const char *end;
            if (ci_starts(v, "&quot;")) {
                v += 6;
                end = v;
                while (end < e && !ci_starts(end, "&quot;") &&
                       !ci_starts(end, "&lt;"))
                    end++;
            } else if (*v == '"' || *v == '\'') {
                char quote = *v++;
                end = memchr(v, quote, (size_t)(e - v));
                if (!end) end = e;
            } else {
                end = v;
                while (end < e && !tag_ws(*end) &&
                       *end != '>' && *end != '<' &&
                       !ci_starts(end, "&quot;") &&
                       !ci_starts(end, "&lt;"))
                    end++;
            }
            /* Retry past a rejected candidate (WebP/AVIF/logo
             * at the preferred width) instead of abandoning
             * the whole srcset for the og:image fallback. */
            const char *ban_s[4], *ban_e[4];
            for (int attempt = 0; attempt < 4; attempt++) {
                const char *tok_s, *tok_e;
                if (!srcset_pick(v, end, cap, false, ban_s, ban_e,
                                 attempt, &tok_s, &tok_e))
                    break;
                if (decode_range(tok_s, tok_e, false, out, cap)) {
                    picco_comics_img_url_fix(out, cap);
                    if (feed_img_ok(out)) return true;
                }
                ban_s[attempt] = tok_s;
                ban_e[attempt] = tok_e;
            }
        }
        p += 3;
    }
    if (cap) out[0] = '\0';
    return false;
}

int picco_comics_feed_parse(const char *xml,
                            picco_comic_feed_item_t *items, int max)
{
    if (!xml || !items || max <= 0) return 0;
    const char *e = xml + strlen(xml);
    const char *p = xml;
    int count = 0;
    while (count < max) {
        /* Next real <item>/<entry> start: the after-char guard
         * keeps <items>/<entrypoint> from swallowing a strip. */
        const char *item = NULL, *entry = NULL;
        for (const char *q = p; (q = find_ci(q, e, "<item")) != NULL; q += 5) {
            char after = q[5];
            if (after == '>' || tag_ws(after) || after == '/') {
                item = q; break;
            }
        }
        for (const char *q = p; (q = find_ci(q, e, "<entry")) != NULL; q += 6) {
            char after = q[6];
            if (after == '>' || tag_ws(after) || after == '/') {
                entry = q; break;
            }
        }
        const char *start;
        const char *close_tag;
        if (entry && (!item || entry < item)) {
            start = entry; close_tag = "</entry>";
        } else if (item) {
            start = item; close_tag = "</item>";
        } else break;
        const char *gt = tag_end(start, e);
        if (!gt) break;
        const char *end = find_ci(gt + 1, e, close_tag);
        if (!end) end = e;
        picco_comic_feed_item_t *it = &items[count];
        memset(it, 0, sizeof(*it));
        tag_text(gt + 1, end, "title", it->title, sizeof(it->title),
                 NULL);
        /* Explosm: "Comic for 2026.12.18 - Wise Men 2" -> "Wise Men 2". */
        if (strncmp(it->title, "Comic for ", 10) == 0) {
            char *dash = strstr(it->title, " - ");
            if (dash && dash < it->title + 24)
                memmove(it->title, dash + 3, strlen(dash + 3) + 1);
        }
        bool link_trunc;
        if (!tag_text(gt + 1, end, "link", it->link, sizeof(it->link),
                      &link_trunc) ||
            !it->link[0] || link_trunc) {
            /* Atom: <link href="..."/> (skip rel="self"). A
             * truncated href is rejected whole, next alternate
             * tried, like the RSS link above. */
            const char *lp = gt + 1;
            it->link[0] = '\0';
            while ((lp = find_ci(lp, end, "<link")) != NULL) {
                const char *lgt = tag_end(lp, end);
                if (!lgt) break;
                char rel[24];
                if (!attr_value(lp, lgt, "rel", rel, sizeof(rel),
                                NULL) ||
                    ci_range_eq(rel, rel + strlen(rel),
                                "alternate")) {
                    bool href_trunc;
                    if (attr_value(lp, lgt, "href", it->link,
                                   sizeof(it->link), &href_trunc) &&
                        !href_trunc)
                        break;
                    it->link[0] = '\0';
                }
                lp = lgt + 1;
            }
        }
        picco_comics_img_url_fix(it->link, sizeof(it->link));
        if (it->link[0] && !feed_link_ok(it->link))
            it->link[0] = '\0';
        char date[64] = {0};
        if (!tag_text(gt + 1, end, "pubDate", date, sizeof(date),
                      NULL) ||
            !date[0])
            if (!tag_text(gt + 1, end, "dc:date", date, sizeof(date),
                          NULL) ||
                !date[0])
                if (!tag_text(gt + 1, end, "published", date,
                              sizeof(date), NULL) || !date[0])
                    tag_text(gt + 1, end, "updated", date,
                             sizeof(date), NULL);
        parse_feed_date(date, &it->year, &it->month, &it->day);
        feed_img_from(gt + 1, end, it->img, sizeof(it->img));
        p = end < e ? end + strlen(close_tag) : e;
        if (!it->link[0] && !it->img[0]) continue;
        bool dup = false;
        for (int i = 0; i < count; i++)
            if ((it->link[0] && strcmp(items[i].link, it->link) == 0) ||
                /* Img-only items have no link to key on: same
                 * image is the same strip shown twice. */
                (it->img[0] && strcmp(items[i].img, it->img) == 0 &&
                 (!it->link[0] || !items[i].link[0])))
                dup = true;
        if (!dup) count++;
    }
    return count;
}

bool picco_comics_og_image(const char *html, char *out, size_t cap)
{
    if (!html || !out || !cap) return false;
    out[0] = '\0';
    const char *e = html + strlen(html);
    static const char *props[] = { "og:image", "twitter:image" };
    for (size_t i = 0; i < sizeof(props) / sizeof(props[0]); i++) {
        const char *p = html;
        while ((p = find_ci(p, e, props[i])) != NULL) {
            /* content= may sit before or after the property attr:
             * search the whole enclosing tag. */
            const char *ts = p;
            while (ts > html && p - ts < 400 && ts[-1] != '<') ts--;
            const char *te = tag_end(p, e);
            if (!te) break;
            /* og:image:alt / twitter:image:alt (and :width,
             * :height, :type) describe the image; a URL-like
             * alt content must not win over the real image
             * meta. :secure_url / :url are the image itself. */
            const char *suf = p + strlen(props[i]);
            bool img_suf =
                (ci_starts(suf, ":secure_url") &&
                 (suf[11] == '"' || suf[11] == '\'' ||
                  tag_ws(suf[11]))) ||
                (ci_starts(suf, ":url") &&
                 (suf[4] == '"' || suf[4] == '\'' ||
                  tag_ws(suf[4])));
            if (suf < te && *suf == ':' && !img_suf) {
                p = te + 1;
                continue;
            }
            bool trunc;
            if (attr_value(ts, te, "content", out, cap, &trunc) &&
                !trunc) {
                picco_comics_img_url_fix(out, cap);
                if (feed_img_ok(out)) return true;
            }
            p = te + 1;
        }
    }
    /* Every "main-comic" occurrence, like og:image above: a CSS
     * or JS mention before the real <img> must not kill the
     * fallback, and a lazy-loaded tag carries the strip in
     * data-src behind a spacer src. */
    const char *mc = html;
    while ((mc = find_ci(mc, e, "main-comic")) != NULL) {
        const char *ts = mc;
        while (ts > html && mc - ts < 400 && ts[-1] != '<') ts--;
        const char *te = tag_end(mc, e);
        if (!te) break;
        static const char *attrs[] = { "src", "data-src" };
        for (size_t i = 0; i < sizeof(attrs) / sizeof(attrs[0]); i++) {
            bool trunc;
            if (attr_value(ts, te, attrs[i], out, cap, &trunc) &&
                !trunc) {
                picco_comics_img_url_fix(out, cap);
                if (feed_img_ok(out)) return true;
            }
        }
        /* Srcset-only strip (or spacer src + real srcset), the
         * page-path twin of feed_img_from's second pass:
         * srcset_pick chooses by width descriptor, commas
         * inside the URL kept. Decoded into a larger temp than
         * out: a multi-candidate value can exceed the img
         * buffer while a candidate fits. A candidate cut off
         * by that temp or one that cannot fit out whole is
         * skipped, never truncated into an extensionless URL
         * feed_img_ok accepts. */
        static const char *ss_attrs[] = { "srcset", "data-srcset" };
        for (size_t i = 0; i < sizeof(ss_attrs) / sizeof(ss_attrs[0]);
             i++) {
            char ss[640];
            bool trunc;
            if (!attr_value(ts, te, ss_attrs[i], ss, sizeof(ss),
                            &trunc))
                continue;
            const char *ban_s[4], *ban_e[4];
            for (int attempt = 0; attempt < 4; attempt++) {
                const char *tok_s, *tok_e;
                if (!srcset_pick(ss, ss + strlen(ss), cap, trunc,
                                 ban_s, ban_e, attempt,
                                 &tok_s, &tok_e))
                    break;
                size_t n = (size_t)(tok_e - tok_s);
                memcpy(out, tok_s, n);
                out[n] = '\0';
                picco_comics_img_url_fix(out, cap);
                if (feed_img_ok(out)) return true;
                ban_s[attempt] = tok_s;
                ban_e[attempt] = tok_e;
            }
        }
        mc = te + 1;
    }
    /* Last resort: the hero image the page preloads. Explosm's
     * comic page (live 2026-12-25) declares no og:image and no
     * main-comic id — the strip is only
     * <link rel="preload" as="image" href=".../hello.png">, so
     * the link-only fallback errored on every Cyanide strip
     * whose feed item lacked an enclosure. og/twitter/
     * main-comic above still win; furniture preloads are
     * rejected by feed_img_ok like any other candidate. */
    const char *lp = html;
    while ((lp = find_ci(lp, e, "<link")) != NULL) {
        const char *te = tag_end(lp, e);
        if (!te) break;
        char rel[24], as[16];
        bool trunc;
        if (attr_value(lp, te, "rel", rel, sizeof(rel), NULL) &&
            ci_range_eq(rel, rel + strlen(rel), "preload") &&
            attr_value(lp, te, "as", as, sizeof(as), NULL) &&
            ci_range_eq(as, as + strlen(as), "image") &&
            feed_media_type_ok(lp, te) &&
            attr_value(lp, te, "href", out, cap, &trunc) && !trunc) {
            picco_comics_img_url_fix(out, cap);
            if (feed_img_ok(out)) return true;
        }
        lp = te + 1;
    }
    out[0] = '\0';
    return false;
}


void picco_comics_feed_stem(const picco_comic_feed_item_t *it,
                            char *out, size_t cap)
{
    int y = it->year, m = it->month, d = it->day;
    if (y > 2100 || !feed_date_valid(y, m, d) || y < 2000) {
        y = 2100; m = 1; d = 1;
    }
    const char *id = it->link[0] ? it->link : it->img[0] ? it->img : it->title;
    uint32_t h = 2166136261u;
    for (const char *p = id; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    snprintf(out, cap, "%04d%02d%02d-%08x", y, m, d, (unsigned)h);
}

int picco_comics_manifest_merge(char (*out)[32], int cap,
                                char (*fresh)[32], int nfresh,
                                char (*old)[32], int nold)
{
    int n = 0;
    for (int i = 0; i < nfresh && n < cap; i++) {
        bool seen = false;
        for (int j = 0; j < n; j++) if (strcmp(out[j], fresh[i]) == 0) seen = true;
        if (!seen) { memcpy(out[n], fresh[i], 32); n++; }
    }
    for (int i = 0; i < nold && n < cap; i++) {
        bool seen = false;
        for (int j = 0; j < n; j++) if (strcmp(out[j], old[i]) == 0) seen = true;
        if (!seen) { memcpy(out[n], old[i], 32); n++; }
    }
    return n;
}

bool picco_comics_manifest_read_known(bool bak_ok, bool absent,
                                      bool opened, bool read_err,
                                      bool torn_tail, bool over_cap)
{
    if (!bak_ok) return false;   /* .bak unprobed: archive may sit there */
    if (absent) return true;     /* proven ENOENT: fresh manifest */
    return opened && !read_err && !torn_tail && !over_cap;
}

bool picco_comics_manifest_merge_may(bool read_known, bool alloc_ok)
{
    return read_known && alloc_ok;
}

bool picco_comics_feed_prune_may(bool read_known, bool stems_ok,
                                 bool scratch_ok, int ns)
{
    if (!read_known || !stems_ok) return false;
    return scratch_ok || ns == 0;
}

bool picco_comics_feed_try_cache_first(bool ram_fresh,
                                       bool force_online)
{
    return !ram_fresh && !force_online;
}

int picco_comics_stem_index(char (*stems)[32], int n, const char *stem)
{
    if (!stems || !stem || !stem[0]) return -1;
    for (int i = 0; i < n; i++)
        if (strcmp(stems[i], stem) == 0) return i;
    return -1;
}

int picco_comics_feed_cached_pick(char (*stems)[32], int ns,
                                  char (*img_stems)[32], int nimg,
                                  int index, int *total_out)
{
    if (ns < 0 || !stems) ns = 0;
    if (nimg < 0 || !img_stems) nimg = 0;
    /* Unlisted images (no manifest stem) trail the manifest. */
    int unlisted = 0;
    for (int j = 0; j < nimg; j++)
        if (picco_comics_stem_index(stems, ns, img_stems[j]) < 0)
            unlisted++;
    int total = ns + unlisted;
    if (total_out) *total_out = total;
    if (index < 0 || index >= total) return -2;
    if (index < ns) {
        if (picco_comics_stem_index(stems, index, stems[index]) >= 0)
            return -1;   /* torn duplicate stem: strip shown once */
        for (int j = 0; j < nimg; j++)
            if (strcmp(img_stems[j], stems[index]) == 0) return j;
        return -1;   /* bad/undownloaded: slot kept, no image */
    }
    int want = index - ns;
    for (int j = 0; j < nimg; j++) {
        if (picco_comics_stem_index(stems, ns, img_stems[j]) >= 0)
            continue;
        if (want-- == 0) return j;
    }
    return -2;
}

bool picco_comics_cache_prune_victim(char (*stems)[32], int ns,
                                     char (*img_stems)[32], int nimg,
                                     int idx, int keep_cap,
                                     const char *keep_stem)
{
    if (!img_stems || idx < 0 || idx >= nimg) return false;
    if (keep_stem && keep_stem[0] &&
        strcmp(img_stems[idx], keep_stem) == 0)
        return false;
    if (ns < 0 || !stems) ns = 0;
    /* Display-order rank among images actually on the card:
     * manifest position for listed strips, filename order after
     * every listed strip for unlisted ones. */
    int my_pos = picco_comics_stem_index(stems, ns, img_stems[idx]);
    int rank = 0;
    for (int j = 0; j < nimg; j++) {
        if (j == idx) continue;
        int pos = picco_comics_stem_index(stems, ns, img_stems[j]);
        bool before;
        if (my_pos >= 0)
            before = pos >= 0 && pos < my_pos;
        else
            before = pos >= 0 || j < idx;
        if (before) rank++;
    }
    return rank >= keep_cap;
}

picco_img_t picco_img_sniff(const uint8_t *head, size_t len)
{
    if (!head) return PICCO_IMG_UNKNOWN;
    static const uint8_t png_sig[8] = {0x89, 'P', 'N', 'G',
                                       0x0D, 0x0A, 0x1A, 0x0A};
    if (len >= 29 && memcmp(head, png_sig, 8) == 0 &&
        memcmp(head + 12, "IHDR", 4) == 0)
        return head[28] ? PICCO_IMG_PNG_INTERLACED : PICCO_IMG_PNG;
    /* Header + logical screen descriptor, as the reader requires. */
    if (len >= 13 && memcmp(head, "GIF8", 4) == 0 &&
        (head[4] == '7' || head[4] == '9') && head[5] == 'a')
        return PICCO_IMG_GIF;
    if (len < 4 || head[0] != 0xFF || head[1] != 0xD8)
        return PICCO_IMG_UNKNOWN;
    /* Walk JPEG segments to the first SOF: tjpgd decodes baseline
     * (SOF0) only, so progressive (SOF2) and friends are reported
     * instead of saved as pages that render blank. */
    size_t i = 2;
    while (i + 4 <= len) {
        if (head[i] != 0xFF) return PICCO_IMG_UNKNOWN;
        uint8_t m = head[i + 1];
        while (m == 0xFF) { /* padding bytes before the marker */
            if (++i + 2 > len) return PICCO_IMG_UNKNOWN;
            m = head[i + 1];
        }
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) {
            i += 2; /* standalone markers carry no segment */
            continue;
        }
        if (m == 0xDA || m == 0xD9) break; /* SOS/EOI before any SOF */
        /* Fill bytes can walk i to the head's last byte; the
         * segment length then sits past the sniff head (or past
         * a short file), and reading it ran off the caller's
         * 64 KB buffer. SOF unproven: UNKNOWN, kept on SOI. */
        if (i + 4 > len) return PICCO_IMG_UNKNOWN;
        size_t seg = ((size_t)head[i + 2] << 8) | head[i + 3];
        if (seg < 2) return PICCO_IMG_UNKNOWN;
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC)
            return m == 0xC0 ? PICCO_IMG_JPEG : PICCO_IMG_JPEG_OTHER;
        i += 2 + seg;
    }
    return PICCO_IMG_UNKNOWN;
}

bool picco_comics_sniff_decodable(picco_img_t kind, bool gif,
                                  const uint8_t *head, size_t len)
{
    if (gif || kind == PICCO_IMG_JPEG || kind == PICCO_IMG_PNG ||
        kind == PICCO_IMG_PNG_INTERLACED)
        return true;
    /* Unproven but plausibly baseline: SOF past the sniff head
     * (fat EXIF). Render failure still negative-caches it. */
    return kind == PICCO_IMG_UNKNOWN && head && len >= 2 &&
           head[0] == 0xFF && head[1] == 0xD8;
}

/* --- GIF first frame -> fitted gray (Garfield/GoComics strips) ---
 * Harry 2026-12-22: Garfield showed "No comic to show yet / Out of
 * memory" — GoComics serves GIF (900x258, width=2800 in the feed),
 * which the JPEG/PNG-only path rejected. Decode LZW streaming into
 * box-averaged fitted gray: no full-size frame buffer, scratch is
 * caller-owned (sums/counts W*H each, lzw tables). Same landscape rotation as
 * fit_to_size so strips match the JPEG/PNG render. Pure. */
bool picco_comics_gif_gray(const uint8_t *data, size_t len,
                           uint8_t *gray, int W, int H,
                           uint32_t *sums, uint16_t *counts,
                           uint8_t *lzw)
{
    if (!data || !gray || !sums || !counts || !lzw || W <= 0 || H <= 0 ||
        len < 13 || memcmp(data, "GIF8", 4) != 0 ||
        (data[4] != '7' && data[4] != '9') || data[5] != 'a')
        return false;
    int sw = data[6] | (data[7] << 8);
    int sh = data[8] | (data[9] << 8);
    if (sw <= 0 || sh <= 0 || sw > 8192 || sh > 8192) return false;
    size_t pos = 13;
    const uint8_t *gct = NULL;
    int gct_n = 0;
    if (data[10] & 0x80) {
        gct_n = 1 << ((data[10] & 7) + 1);
        if (pos + (size_t)gct_n * 3 > len) return false;
        gct = data + pos;
        pos += (size_t)gct_n * 3;
    }
    int trans = -1;
    while (pos < len) {
        uint8_t b = data[pos++];
        if (b == 0x3B) return false;              /* trailer, no image */
        if (b == 0x21) {                          /* extension */
            if (pos >= len) return false;
            uint8_t label = data[pos++];
            bool first = true;
            while (pos < len) {
                int n = data[pos++];
                if (n == 0) break;
                if (pos + (size_t)n > len) return false;
                if (label == 0xF9 && first && n >= 4 &&
                    (data[pos] & 1))
                    trans = data[pos + 3];
                first = false;
                pos += (size_t)n;
            }
            continue;
        }
        if (b != 0x2C || pos + 9 > len) return false;
        int iw = data[pos + 4] | (data[pos + 5] << 8);
        int ih = data[pos + 6] | (data[pos + 7] << 8);
        uint8_t packed = data[pos + 8];
        pos += 9;
        const uint8_t *pal = gct;
        int pal_n = gct_n;
        if (packed & 0x80) {
            pal_n = 1 << ((packed & 7) + 1);
            if (pos + (size_t)pal_n * 3 > len) return false;
            pal = data + pos;
            pos += (size_t)pal_n * 3;
        }
        if (!pal || iw <= 0 || ih <= 0 || iw > 8192 || ih > 8192 ||
            pos >= len)
            return false;
        int min_code = data[pos++];
        if (min_code < 2 || min_code > 8) return false;
        /* Fitted geometry, fit_to_size rotation included. */
        bool rot = iw > ih * 12 / 10;
        int rw = rot ? ih : iw, rh = rot ? iw : ih;
        int dw = W, dh = rh * W / rw;
        if (dh > H) { dh = H; dw = rw * H / rh; }
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
        int ox = (W - dw) / 2, oy = (H - dh) / 2;
        memset(gray, 0xFF, (size_t)W * H);
        memset(sums, 0, (size_t)W * H * sizeof(uint32_t));
        memset(counts, 0, (size_t)W * H * sizeof(uint16_t));
        /* LZW: prefix/suffix tables, stack for string emit, in
         * caller scratch — as locals they were a 16,576 B frame on
         * 10-16 KB worker stacks (stack overflow on any GIF). */
        static const int interlace_start[4] = {0, 4, 2, 1};
        static const int interlace_step[4] = {8, 8, 4, 2};
        int16_t *prefix = (int16_t *)lzw;
        uint8_t *suffix = lzw + 4096 * sizeof(int16_t);
        uint8_t *stack = suffix + 4096;
        int clear = 1 << min_code, eoi = clear + 1;
        int code_size = min_code + 1, next_code = eoi + 1;
        int prev = -1;
        uint8_t prev_first = 0;
        long px = 0, total = (long)iw * ih;
        int row = 0, pass = 0;
        bool interlaced = (packed & 0x40) != 0;
        size_t bitpos = 0;
        /* Sub-block reader state. */
        size_t sub_left = 0;
        bool done = false, bad = false;
        while (!done && !bad && px < total) {
            /* Read one code, LSB-first across sub-blocks. */
            int code = 0, bits = 0;
            while (bits < code_size) {
                if (sub_left == 0) {
                    if (pos >= len) { bad = true; break; }
                    sub_left = data[pos++];
                    if (sub_left == 0) { done = true; break; }
                    if (pos + sub_left > len) { bad = true; break; }
                }
                size_t byte_i = pos + (bitpos >> 3);
                if (byte_i >= pos + sub_left) {
                    pos += sub_left;
                    sub_left = 0;
                    bitpos = 0;
                    continue;
                }
                int bit = (data[byte_i] >> (bitpos & 7)) & 1;
                code |= bit << bits++;
                bitpos++;
                if ((bitpos >> 3) >= sub_left) {
                    pos += sub_left;
                    sub_left = 0;
                    bitpos = 0;
                }
            }
            if (done || bad) break;
            if (code == clear) {
                code_size = min_code + 1;
                next_code = eoi + 1;
                prev = -1;
                continue;
            }
            if (code == eoi) break;
            int sp = 0, cur = code;
            if (cur > next_code || (cur == next_code && prev < 0)) {
                bad = true;
                break;
            }
            if (cur == next_code) {
                if (sp >= 4096) { bad = true; break; }
                stack[sp++] = prev_first;
                cur = prev;
            }
            while (cur >= clear) {
                if (sp >= 4096 || cur >= 4096) { bad = true; break; }
                stack[sp++] = suffix[cur];
                cur = prefix[cur];
            }
            if (bad || cur < 0 || cur >= 256) { bad = true; break; }
            stack[sp++] = (uint8_t)cur;
            prev_first = (uint8_t)cur;
            if (prev >= 0 && next_code < 4096) {
                prefix[next_code] = (int16_t)prev;
                suffix[next_code] = prev_first;
                next_code++;
                if (next_code >= (1 << code_size) && code_size < 12)
                    code_size++;
            }
            prev = code;
            while (sp > 0 && px < total) {
                uint8_t idx = stack[--sp];
                int x = (int)(px % iw);
                int y = interlaced ? row : (int)(px / iw);
                if (idx == trans || idx < pal_n) {
                    /* Transparent composites on white and counts as
                     * covered: leaving it uncounted let the upscale
                     * hole-fill below smear the left/top neighbour
                     * across transparent areas (black right half). */
                    int v = 255;
                    if (idx != trans) {
                        const uint8_t *rgb = pal + idx * 3;
                        v = (rgb[0] * 77 + rgb[1] * 150 + rgb[2] * 29) >> 8;
                    }
                    /* Inverse of fit_to_size rotation (sx=ry,
                     * sy=ih-1-rx): rx=ih-1-y, ry=x. The old
                     * ry=ih-1-x dropped every column past ih —
                     * a 900x258 strip rendered only its left
                     * 258 columns squished at the top. */
                    int rx = rot ? (ih - 1 - y) : x;
                    int ry = rot ? x : y;
                    int dx = ox + rx * dw / rw;
                    int dy = oy + ry * dh / rh;
                    if (dx >= 0 && dx < W && dy >= 0 && dy < H) {
                        sums[dy * W + dx] += (uint32_t)v;
                        if (counts[dy * W + dx] < 65535)
                            counts[dy * W + dx]++;
                    }
                }
                px++;
                if (interlaced && px % iw == 0 && px < total) {
                    row += interlace_step[pass];
                    /* While, not if: on a short image (ih <= 4)
                     * a pass start (4, then 2) can itself fall
                     * past the last row, so whole passes must
                     * be skipped or rows land out of bounds /
                     * hole-filled from a neighbour. */
                    while (row >= ih && pass < 3) {
                        pass++;
                        row = interlace_start[pass];
                    }
                }
            }
        }
        if (bad || px < total) return false;
        for (int i = 0; i < W * H; i++)
            if (counts[i]) gray[i] = (uint8_t)(sums[i] / counts[i]);
        /* Scatter leaves white holes when upscaling (small GIF);
         * fill uncounted fitted cells from left/top neighbours. */
        for (int y = oy; y < oy + dh; y++)
            for (int x = ox; x < ox + dw; x++) {
                int i = y * W + x;
                if (counts[i]) continue;
                if (x > ox && counts[i - 1]) {
                    gray[i] = gray[i - 1];
                    counts[i] = 1;
                } else if (y > oy && counts[i - W]) {
                    gray[i] = gray[i - W];
                    counts[i] = 1;
                }
            }
        return true;
    }
    return false;
}

#ifdef ESP_PLATFORM
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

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
#include "picco_store_text.h" /* picco_store_swap_in */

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
    /* Shared swap: never deletes a .bak that is the only copy
     * left (crash mid-swap) before the new copy lands. */
    return picco_store_swap_in(part, dest, bak);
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
/* label names the source in errors ("xkcd", "Calvin", ...).
 * partial_ok: a body past max still succeeds with its first max
 * bytes (comic pages: og:image lives in the head, Wix pages are
 * megabytes of JS after it). */
static int get_text(const char *url, size_t max, const char *label,
                    bool partial_ok, char **out, char *err, size_t err_cap)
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
        if (want > (int64_t)max && !partial_ok) { too_big = true; read_ok = false; }
        uint8_t *io = heap_caps_malloc(4096,
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!io) { oom = true; read_ok = false; }
        int r = 0;
        while (read_ok && (r = esp_http_client_read(cli, (char *)io, 4096)) > 0) {
            if (esp_timer_get_time() > deadline_us) { read_ok = false; break; }
            if (len + (size_t)r + 1 > cap) {
                size_t nc = cap ? cap * 2 : 4096;
                while (nc < len + (size_t)r + 1) nc *= 2;
                if (nc > max + 1) {
                    if (!partial_ok) { too_big = true; break; }
                    nc = max + 1;
                    if (nc <= cap) { /* already full: stop, keep head */ }
                    else {
                        char *nb = heap_caps_realloc(buf, nc,
                                                     MALLOC_CAP_SPIRAM |
                                                         MALLOC_CAP_8BIT);
                        if (!nb) { oom = true; break; }
                        buf = nb;
                        cap = nc;
                    }
                    size_t take = cap - 1 - len;
                    if (take > (size_t)r) take = (size_t)r;
                    memcpy(buf + len, io, take);
                    len += take;
                    break;
                }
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
        if (r < 0 && !partial_ok) read_ok = false;
        if (!partial_ok && want >= 0 && len != (size_t)want) read_ok = false;
        /* Chunked (want < 0) dropped mid-stream reads as clean
         * EOF; only the transport knows it was truncated. */
        bool complete = esp_http_client_is_complete_data_received(cli);
        if (!partial_ok && want < 0 && !complete) read_ok = false;
        free(io);
        if (buf) buf[len] = '\0';
    }
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    if (!read_ok || !buf) {
        if (too_big && err && err_cap)
            snprintf(err, err_cap, "%s reply too large", label);
        else if (oom) comics_err(err, err_cap, "Out of memory");
        else if (code == 429 && err && err_cap)
            snprintf(err, err_cap, "%s is busy (429) - wait a bit", label);
        else if (code > 0 && code != 404 && err && err_cap)
            snprintf(err, err_cap, "%s HTTP %d", label, code);
        else if (code <= 0 && err && err_cap)
            snprintf(err, err_cap, "Can't reach %s (check Wi-Fi)", label);
        else if (err && err_cap)
            snprintf(err, err_cap, "%s reply interrupted", label);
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
static int download_image(const char *url, const char *label,
                          char *dest, size_t dest_cap,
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
        if (code == 429 && err && err_cap)
            /* Feed strips share this path: blaming xkcd for a
             * Calvin/Garfield 429 sends Harry to the wrong source. */
            snprintf(err, err_cap, "%s is busy (429) - wait a bit", label);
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
    /* Chunked (want < 0) dropped mid-stream: head-sniff would
     * pass and cache a truncated comic as good (.bad risk). */
    bool complete = esp_http_client_is_complete_data_received(cli);
    if (fclose(f) != 0) ok = false;
    free(io);
    esp_http_client_close(cli);
    esp_http_client_cleanup(cli);
    if (!ok || got == 0 || (want >= 0 && got != (size_t)want) ||
        (want < 0 && !complete)) {
        remove(part);
        comics_err(err, err_cap,
                   got > COMICS_IMG_MAX ? "Comic image too large"
                                        : "Comic download interrupted");
        return -1;
    }
    /* Sniff before saving: the decoder is baseline-JPEG / PNG /
     * GIF only, so anything else is title + alt. The 64 KB head
     * can miss a JPEG SOF behind a fat EXIF block; that case
     * sniffs UNKNOWN and is kept on SOI magic (see
     * picco_comics_sniff_decodable), not negative-cached. */
    uint8_t *head = heap_caps_malloc(65536, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    picco_img_t img = PICCO_IMG_UNKNOWN;
    bool gif = false, webp = false;
    bool sniffed = false;
    uint8_t magic[2] = {0, 0};
    size_t magic_len = 0;
    if (head) {
        FILE *hf = fopen(part, "rb");
        if (hf) {
            size_t n = fread(head, 1, 65536, hf);
            sniffed = n > 0;
            fclose(hf);
            gif = n >= 4 && memcmp(head, "GIF8", 4) == 0;
            webp = n >= 12 && memcmp(head, "RIFF", 4) == 0 &&
                   memcmp(head + 8, "WEBP", 4) == 0;
            img = picco_img_sniff(head, n);
            magic_len = n < 2 ? n : 2;
            memcpy(magic, head, magic_len);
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
    bool decodable = picco_comics_sniff_decodable(img, gif, magic,
                                                  magic_len);
    if (!decodable) {
        remove(part);
        comics_err(err, err_cap,
                   img == PICCO_IMG_JPEG_OTHER
                       ? "Progressive JPEG - can't show this one"
                   : img == PICCO_IMG_PNG_INTERLACED
                       ? "Interlaced PNG - can't show this one"
                   : webp ? "WebP - can't show this one"
                       : "Image format the Picco can't show");
        return 1;
    }
    /* Name it for what it is, not what the URL claimed. */
    {
        char *dot = strrchr(dest, '.');
        const char *real_ext = gif ? ".gif"
                               : (img == PICCO_IMG_PNG ||
                                  img == PICCO_IMG_PNG_INTERLACED)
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
 * can't be shown, so revisits don't re-download it. Feed strips
 * use the same file shape under their cache stem. */
static void write_bad_path(const char *path, const char *reason)
{
    char part[176];
    if (snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
        return;
    FILE *f = fopen(part, "wb");
    if (!f) return;
    const char *r = picco_comics_bad_reason(reason);
    bool ok = fprintf(f, "%.90s\n", r) > 0;
    if (fclose(f) != 0) ok = false;
    if (!ok || !rename_swap(part, path))
        remove(part);
}

static void write_bad(int num, const char *reason)
{
    char path[96];
    snprintf(path, sizeof(path), PICCO_COMICS_DIR "/%d.bad", num);
    write_bad_path(path, reason);
}

static bool read_bad_path(const char *path, char *err, size_t err_cap)
{
    restore_bak(path);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char line[96] = {0};
    size_t n = fread(line, 1, sizeof(line) - 1, f);
    fclose(f);
    line[n] = '\0';
    line[strcspn(line, "\r\n")] = '\0';
    /* Stale verdicts poisoned good strips forever: the broken-
     * inflate build's generic decode verdict, and the exact
     * pre-GIF-decoder generic format verdict (Calvin/Garfield
     * GIFs condemned before they could decode). Purge and
     * retry; fresh/specific verdicts stay negative-cached. */
    if (picco_comics_bad_stale(line)) {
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

static bool read_bad(int num, char *err, size_t err_cap)
{
    char path[96];
    snprintf(path, sizeof(path), PICCO_COMICS_DIR "/%d.bad", num);
    return read_bad_path(path, err, err_cap);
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
        static const char *const exts[12] = {
            "png", "jpg", "jpeg", "gif", "png.bak", "jpg.bak",
            "jpeg.bak", "gif.bak", "png.part", "jpg.part",
            "jpeg.part", "gif.part"};
        char path[96];
        for (int i = 0; i < 12; i++) {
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
    static const char *const exts[4] = {"png", "jpg", "jpeg", "gif"};
    char paths[4][96];
    bool have[4] = {false, false, false, false};
    int best = -1;
    time_t best_mtime = 0;
    for (int i = 0; i < 4; i++) {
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
    for (int i = 0; i < 4; i++)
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
        char canon[128] = {0};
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
            /* A .bak whose canonical name is missing is the only
             * copy left (crash mid-swap), not stale: restore it
             * like restore_bak does on read, or this sweep deletes
             * a cached comic/sidecar before its next read can. */
            if (suffix[1] == 'b')
                snprintf(canon, sizeof(canon),
                         PICCO_COMICS_DIR "/%.100s", stem);
            break;
        }
        closedir(pd);
        if (!stale[0]) break;
        if (canon[0]) {
            struct stat cst;
            if (stat(canon, &cst) != 0) {
                if (rename(stale, canon) != 0) break;
                continue;
            }
        }
        if (remove(stale) != 0) break;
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
        static const char *const exts[18] = {
            "png", "jpg", "jpeg", "gif", "json", "bad",
            "png.bak", "jpg.bak", "jpeg.bak", "gif.bak", "json.bak",
            "bad.bak", "png.part", "jpg.part", "jpeg.part", "gif.part",
            "json.part", "bad.part"};
        for (int k = 0; k < 18; k++) {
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
        int code = get_text(url, COMICS_JSON_MAX, "xkcd", false,
                            &json, err, err_cap);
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
    int rc = download_image(out->img, "xkcd", dest, sizeof(dest), err, err_cap);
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
    /* PNG/JPEG stream from SD; GIF (GoComics) decodes LZW into
     * fitted gray. Nothing loads a multi-MB strip whole beside the
     * decode buffers — that OOMed Garfield (Harry 2026-12-22). */
    bool is_png = false, is_gif = false;
    {
        FILE *hf = fopen(img_path, "rb");
        uint8_t sig[8] = {0};
        if (hf) {
            size_t n = fread(sig, 1, 8, hf);
            is_png = n == 8 &&
                     memcmp(sig, "\x89PNG\r\n\x1a\n", 8) == 0;
            is_gif = n >= 4 && memcmp(sig, "GIF8", 4) == 0;
            fclose(hf);
        }
    }
    const bool zoom = cx >= 0 && cy >= 0;
    /* GIF box-average scratch is 6 B/px: at zoom 2x it alone can
     * pass feasible heap and fail NO_MEM deterministically.
     * Decode GIF at fit size; zoom crop then shows the full strip
     * instead of a blank retry. */
    const int dw = (zoom && !is_gif) ? w * 2 : w;
    const int dh = (zoom && !is_gif) ? h * 2 : h;
    uint8_t *gray = heap_caps_malloc((size_t)dw * dh,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *e0 = heap_caps_calloc(w + 2, sizeof(int16_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *e1 = heap_caps_calloc(w + 2, sizeof(int16_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    picco_comic_render_t rc = PICCO_COMIC_RENDER_TRANSIENT;
    if (gray && e0 && e1) {
        esp_err_t derr;
        if (is_png) {
            derr = picco_fmt_png_file_sized(img_path, gray, dw, dh);
        } else if (is_gif) {
            /* GIF bytes + box-average scratch, PSRAM. Decode
             * reduced so file+scratch fits heap (a big strip
             * alloc-failed NO_MEM and retried forever); past the
             * feasible cap is undecodable, not OOM-blank. */
            derr = ESP_FAIL;
            int rdw = 0, rdh = 0;
            if (picco_comics_gif_fit((size_t)size, dw, dh,
                                     &rdw, &rdh)) {
                uint8_t *img = heap_caps_malloc(
                    (size_t)size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                uint32_t *sums = heap_caps_malloc(
                    (size_t)rdw * rdh * sizeof(uint32_t),
                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                uint16_t *counts = heap_caps_malloc(
                    (size_t)rdw * rdh * sizeof(uint16_t),
                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                uint8_t *lzw = heap_caps_malloc(
                    PICCO_COMICS_GIF_LZW_BYTES,
                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (!img || !sums || !counts || !lzw)
                    derr = ESP_ERR_NO_MEM;
                else {
                    FILE *f = fopen(img_path, "rb");
                    bool read_ok = f &&
                        fread(img, 1, (size_t)size, f) == (size_t)size;
                    if (f) fclose(f);
                    if (!read_ok) derr = ESP_ERR_TIMEOUT;   /* SD hiccup: transient, not OOM/.bad */
                    else if (picco_comics_gif_gray(img, (size_t)size,
                                                   gray, rdw, rdh,
                                                   sums, counts, lzw)) {
                        /* Nearest-neighbour upscale in place,
                         * descending: src index <= dst index. */
                        if (rdw != dw || rdh != dh)
                            for (int y = dh - 1; y >= 0; y--)
                                for (int x = dw - 1; x >= 0; x--)
                                    gray[y * dw + x] =
                                        gray[(y * rdh / dh) * rdw +
                                             x * rdw / dw];
                        derr = ESP_OK;
                    }
                }
                free(img);
                free(sums);
                free(counts);
                free(lzw);
            }
        } else {
            derr = picco_fmt_jpeg_file_sized(img_path, gray, dw, dh);
        }
        if (derr == ESP_ERR_NO_MEM || derr == ESP_ERR_TIMEOUT) {
            rc = PICCO_COMIC_RENDER_TRANSIENT;   /* retry, never .bad */
        } else if (derr != ESP_OK) {
            rc = PICCO_COMIC_RENDER_UNDECODABLE;
        } else { /* Floyd-Steinberg, same as the manga page dither */
            int bpr = (w + 7) / 8;
            memset(bw1, 0, (size_t)bpr * h);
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
static int comic_dir_list(const char *dir, char (**names_out)[SMBC_NAME_MAX])
{
    *names_out = NULL;
    DIR *d = opendir(dir);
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

static int smbc_list(char (**names_out)[SMBC_NAME_MAX])
{
    return comic_dir_list(PICCO_SMBC_DIR, names_out);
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

/* Prune past the keep window in display order (manifest first
 * when stems given), never keep_stem: filename rank alone
 * deleted an old-dated in-manifest strip right after download
 * while undated sentinel stems sorted newest and survived. */
static void comic_dir_prune(const char *dir, char (*names)[SMBC_NAME_MAX],
                            int n, char (*stems)[32], int ns,
                            const char *keep_stem)
{
    if (n <= PICCO_COMICS_CACHE_KEEP) return;
    char (*img_stems)[32] = heap_caps_malloc(
        SMBC_MAX_LIST * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (img_stems) {
        for (int j = 0; j < n; j++) {
            size_t nl = strlen(names[j]);
            if (nl >= 18 && names[j][17] == '.') {
                memcpy(img_stems[j], names[j], 17);
                img_stems[j][17] = '\0';
            } else {
                img_stems[j][0] = '\0';   /* foreign name: unlisted */
            }
        }
    } else if (stems &&
               !picco_comics_feed_prune_may(true, true, false, ns)) {
        /* Scratch OOM with a manifest in hand: filename rank
         * deletes manifest-protected strips. Skip this prune;
         * the next download retries with memory back. */
        return;
    }
    for (int i = 0; i < n; i++) {
        bool victim;
        if (img_stems) {
            victim = picco_comics_cache_prune_victim(
                stems, ns, img_stems, n, i, PICCO_COMICS_CACHE_KEEP,
                keep_stem);
        } else {
            /* No scratch: filename rank, shown strip still safe. */
            victim = i >= PICCO_COMICS_CACHE_KEEP &&
                     !(keep_stem && keep_stem[0] &&
                       strncmp(names[i], keep_stem, 17) == 0 &&
                       names[i][17] == '.');
        }
        if (!victim) continue;
        char path[160];
        snprintf(path, sizeof(path), "%s/%.127s", dir, names[i]);
        /* Every extension for the stem, sidecar included: removing
         * only the listed ext would resurrect the strip next list
         * via its same-stem spare. */
        char *dot = strrchr(path, '.');
        if (!dot) { remove(path); continue; }
        /* Swap leftovers too, or a .bak resurrects the pruned
         * strip's title/image on a later read. */
        static const char *const exts[18] = {
            ".png", ".jpg", ".jpeg", ".gif", ".txt",
            ".png.bak", ".jpg.bak", ".jpeg.bak", ".gif.bak", ".txt.bak",
            ".png.part", ".jpg.part", ".jpeg.part", ".gif.part",
            ".txt.part", ".bad", ".bad.bak", ".bad.part"};
        for (int k = 0; k < 18; k++) {
            strlcpy(dot, exts[k], sizeof(path) - (size_t)(dot - path));
            remove(path);
        }
    }
    free(img_stems);
}

static void smbc_prune(char (*names)[SMBC_NAME_MAX], int n)
{
    comic_dir_prune(PICCO_SMBC_DIR, names, n, NULL, 0, NULL);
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

/* --- Feed comic sources (Cyanide/Calvin/Garfield/Peanuts/
 * Oatmeal/Poorly Drawn/Extra Fab): public RSS, strip cached on
 * SD like SMBC so doomscroll works offline after first fetch. --- */

#define FEED_MAX_ITEMS PICCO_COMICS_CACHE_KEEP
#define FEED_TEXT_MAX (512 * 1024)

static picco_comic_feed_item_t *s_feed_items;
static int s_feed_cached = -1;
static int s_feed_count;
static int64_t s_feed_at_us;

/* Parsed feed for `feed`, RAM-cached 1 h (turns/prefetch don't
 * refetch). Caller holds the comics mutex. -1 + err on failure. */
static int feed_items(int feed, char *err, size_t err_cap)
{
    int64_t now = esp_timer_get_time();
    if (s_feed_cached == feed && s_feed_count > 0 &&
        now - s_feed_at_us < 3600000000LL)
        return s_feed_count;
    if (!s_feed_items) {
        s_feed_items = heap_caps_malloc(
            FEED_MAX_ITEMS * sizeof(*s_feed_items),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_feed_items) {
            comics_err(err, err_cap, "Out of memory");
            return -1;
        }
    }
    char *xml = NULL;
    if (get_text(picco_comics_feed_url(feed), FEED_TEXT_MAX,
                 picco_comics_feed_name(feed), false,
                 &xml, err, err_cap) != 200)
        return -1;
    /* Parsing overwrites the shared items buffer: drop the cached
     * feed identity first, or a parse that finds nothing leaves the
     * previous source marked cached over this feed's (partial)
     * items for up to an hour. */
    s_feed_cached = -1;
    s_feed_count = 0;
    int n = picco_comics_feed_parse(xml, s_feed_items, FEED_MAX_ITEMS);
    free(xml);
    if (n <= 0) {
        if (err && err_cap)
            snprintf(err, err_cap, "No %s strips in its feed",
                     picco_comics_feed_name(feed));
        return -1;
    }
    s_feed_cached = feed;
    s_feed_count = n;
    s_feed_at_us = now;
    return n;
}

/* Cache stem "<yyyymmdd>-<hash of link>": date-prefixed so the
 * folder lists newest-first offline, hash-stable across feeds. */
static void feed_stem(const picco_comic_feed_item_t *it,
                      char *out, size_t cap)
{
    picco_comics_feed_stem(it, out, cap);
}

static void feed_dir(int feed, char *out, size_t cap)
{
    snprintf(out, cap, "/sdcard/comics/%s", picco_comics_feed_slug(feed));
}

/* Manifest: stem-per-line in display order (feed order, then
 * archive). Online and offline share this ordering; filename
 * sort alone put undated strips first offline and shifted every
 * index after a missing strip.
 * Census C: bak-restore first (a merge-swap crash parks the
 * archive in manifest.txt.bak, which was never read back), and
 * report known only for proven-absent or a complete read. The
 * old read collapsed fopen failure to 0 and a partial read to
 * fewer stems, so the merge rewrote fresh-only and the swap
 * deleted the archive .bak; prune then ranked by filename.
 * Stems from a partial read still return for display ordering;
 * *known_out gates the merge-write and the feed prune. */
static int feed_manifest_read(const char *dir, char (*stems)[32], int cap,
                              bool *known_out)
{
    if (known_out) *known_out = false;
    char path[96];
    if (snprintf(path, sizeof(path), "%s/manifest.txt", dir) >=
            (int)sizeof(path))
        return 0;
    bool bak_ok = picco_bak_restore(path);
    if (!bak_ok) return 0;   /* unprobed: archive may sit in .bak */
    long size = 0;
    picco_probe_t probe = picco_file_probe(path, &size);
    if (probe == PICCO_PROBE_ABSENT) {
        if (known_out)
            *known_out = picco_comics_manifest_read_known(
                bak_ok, true, false, false, false, false);
        return 0;
    }
    if (probe != PICCO_PROBE_PRESENT) return 0;
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;   /* present but unreadable: unknown, not empty */
    char line[64];
    int n = 0, valid = 0;
    bool torn = false;
    while (fgets(line, sizeof(line), fp)) {
        size_t ln = strlen(line);
        /* Every stem we write ends in \n: a chunk without one is
         * a torn tail or an over-long foreign line, either way
         * the tail past it cannot be trusted complete. */
        if (ln == 0 || line[ln - 1] != '\n') torn = true;
        while (ln && (line[ln-1] == '\n' || line[ln-1] == '\r')) line[--ln] = '\0';
        if (ln != 17 || line[8] != '-') continue;   /* torn/foreign line */
        bool ok = true;
        for (int i = 0; i < 17; i++) {
            char c = line[i];
            if (i == 8) continue;
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) ok = false;
        }
        if (!ok) continue;
        valid++;
        if (n < cap) {
            memcpy(stems[n], line, 18);
            n++;
        }
    }
    bool read_err = ferror(fp) != 0;
    fclose(fp);
    if (known_out)
        *known_out = picco_comics_manifest_read_known(
            bak_ok, false, true, read_err, torn, valid > cap);
    return n;
}

static bool feed_manifest_write(const char *dir, char (*stems)[32], int n)
{
    char path[96], part[104];
    if (snprintf(path, sizeof(path), "%s/manifest.txt", dir) >=
            (int)sizeof(path) ||
        snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
        return false;
    FILE *fp = fopen(part, "wb");
    if (!fp) return false;
    /* Checked: an unchecked fprintf on a full/failing card
     * swapped a truncated manifest over the archive and the
     * swap deleted the .bak holding the rest. */
    bool ok = true;
    for (int i = 0; ok && i < n; i++)
        ok = fprintf(fp, "%s\n", stems[i]) > 0;
    if (ferror(fp)) ok = false;
    if (fclose(fp) != 0) ok = false;
    if (!ok || !rename_swap(part, path)) {
        remove(part);
        return false;
    }
    return true;
}

static int64_t s_feed_fail_at[PICCO_COMIC_FEED_COUNT];
static int s_feed_manifest_for = -1;
static int64_t s_feed_manifest_at;

/* Cached strip image for a stem, either extension. */
static bool feed_cached_image(const char *dir, const char *stem,
                              char *out, size_t cap)
{
    static const char *const exts[4] = {"png", "jpg", "jpeg", "gif"};
    for (int i = 0; i < 4; i++) {
        if (snprintf(out, cap, "%s/%s.%s", dir, stem, exts[i]) >=
                (int)cap)
            return false;
        restore_bak(out);
        long size = 0;
        if (file_size(out, &size) && size > 0) return true;
    }
    return false;
}

static void feed_write_sidecar(const char *dir, const char *stem,
                               const picco_comic_feed_item_t *it)
{
    char path[160], part[168];
    if (snprintf(path, sizeof(path), "%s/%s.txt", dir, stem) >=
            (int)sizeof(path) ||
        snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
        return;
    /* Settle a parked .bak first (crash mid-swap): writing over
     * an unprobed sidecar strands it and the swap deletes it.
     * Blocked restore = leave both copies alone this time. */
    if (!picco_bak_restore(path)) return;
    FILE *f = fopen(part, "wb");
    if (!f) return;
    /* Checked, like the manifest: a truncated sidecar must not
     * swap over the good copy and delete its .bak. */
    bool ok = fprintf(f, "%s\n%s\n", it->title, it->link) > 0 &&
              !ferror(f);
    if (fclose(f) != 0) ok = false;
    if (!ok || !rename_swap(part, path)) remove(part);
}

/* Offline/no-feed path: index into the cached folder, newest
 * first, title from the sidecar (same shape as SMBC). */
static int feed_load_cached(int feed, int index, picco_comic_t *out,
                            char *img_path, size_t img_cap,
                            char *err, size_t err_cap)
{
    char dir[64];
    feed_dir(feed, dir, sizeof(dir));
    char (*names)[SMBC_NAME_MAX] = NULL;
    int n = comic_dir_list(dir, &names);
    if (n <= 0) {
        free(names);
        return -1;   /* caller keeps the network error */
    }
    /* No prune/cap here at all: an in-manifest strip can rank
     * past the keep window by filename (old-dated throwback,
     * undated sentinels sorting newest), and pruning first
     * deleted it before it could be picked; pruning after the
     * pick still deleted tail strips the reported total counts,
     * so Older dead-ended into a missing strip. The download
     * path prunes in display order, which bounds the folder;
     * offline, everything saved stays pageable. */
    /* Index is a manifest position (same space as the online
     * feed index and picco_feed_index_of): a bad/undownloaded
     * strip keeps its slot instead of compacting the cached
     * list, which shifted every Older/Newer step after it and
     * dead-ended before the oldest saved strip. Unlisted
     * (pre-manifest) images trail the manifest. */
    int pick = index;
    {
        char (*stems)[32] = heap_caps_malloc(PICCO_COMICS_CACHE_KEEP * 32,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        char (*img_stems)[32] = heap_caps_malloc(
            SMBC_MAX_LIST * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        int ns = stems ? feed_manifest_read(dir, stems,
                                            PICCO_COMICS_CACHE_KEEP,
                                            NULL) : 0;
        if (img_stems) {
            for (int j = 0; j < n; j++) {
                size_t nl = strlen(names[j]);
                if (nl >= 18 && names[j][17] == '.') {
                    memcpy(img_stems[j], names[j], 17);
                    img_stems[j][17] = '\0';
                } else {
                    img_stems[j][0] = '\0';   /* foreign name: unlisted */
                }
            }
            int total = n;
            pick = picco_comics_feed_cached_pick(stems, ns, img_stems, n,
                                                 index, &total);
            out->total = total;
            if (pick == -1) {
                /* Manifest strip with no image (bad/never
                 * downloaded): rc 1 auto-skips offline, and the
                 * cached-first probe falls through to the feed
                 * fetch online, which can still download it. */
                out->num = index + 1;
                picco_comics_feed_cache_date(stems[index],
                                             &out->year, &out->month,
                                             &out->day);
                snprintf(out->title, sizeof(out->title), "%s",
                         picco_comics_feed_name(feed));
                if (err && err_cap)
                    snprintf(err, err_cap,
                             "That %s strip isn't saved on the card",
                             picco_comics_feed_name(feed));
                free(stems);
                free(img_stems);
                free(names);
                return 1;
            }
        } else {
            out->total = n;
            if (index >= n) pick = -2;
        }
        free(stems);
        free(img_stems);
    }
    if (pick < 0 || pick >= n) {
        free(names);
        if (err && err_cap)
            snprintf(err, err_cap, "That's the oldest %s on the card",
                     picco_comics_feed_name(feed));
        return -1;   /* keep previous strip; rc 1 means undecodable */
    }
    out->num = index + 1;   /* display position, not image ordinal */
    index = pick;
    picco_comics_feed_cache_date(names[index],
                                 &out->year, &out->month, &out->day);
    snprintf(img_path, img_cap, "%s/%.127s", dir, names[index]);
    char side[160];
    strlcpy(side, img_path, sizeof(side));
    char *dot = strrchr(side, '.');
    if (dot) strlcpy(dot, ".txt", sizeof(side) - (size_t)(dot - side));
    /* Crash mid-swap parks the title in .txt.bak: restore before
     * reading, or the strip shows the feed name offline. */
    picco_bak_restore(side);
    FILE *f = fopen(side, "rb");
    if (f) {
        char text[384];
        size_t got = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
        text[got] = '\0';
        char *nl = strchr(text, '\n');
        if (nl) *nl = '\0';
        picco_comics_copy_utf8(out->title, sizeof(out->title), text);
    }
    if (!out->title[0])
        snprintf(out->title, sizeof(out->title), "%s",
                 picco_comics_feed_name(feed));
    free(names);
    return 0;
}

static int feed_load_locked(int feed, int index, bool force_online,
                            picco_comic_t *out,
                            char *img_path, size_t img_cap,
                            char *err, size_t err_cap)
{
    if (feed < 0 || feed >= PICCO_COMIC_FEED_COUNT) return -1;
    if (index < 0) index = 0;
    char dir[64];
    feed_dir(feed, dir, sizeof(dir));
    if (!mkdir_p(dir)) {
        comics_err(err, err_cap, "No microSD for comic cache");
        return -1;
    }
    /* Cached-first when the RAM feed is stale: a strip already on
     * the card shows instantly (offline too); the prefetch phase
     * refreshes the feed/manifest behind it. Only a cache miss
     * (or no manifest yet) pays the network on the tap. The
     * prefetch refresh forces online past this, or it would serve
     * the cached newest strip and never refetch the feed. */
    bool ram_fresh = s_feed_cached == feed && s_feed_count > 0 &&
                     esp_timer_get_time() - s_feed_at_us < 3600000000LL;
    if (picco_comics_feed_try_cache_first(ram_fresh, force_online)) {
        char (*stems)[32] = heap_caps_malloc(
            PICCO_COMICS_CACHE_KEEP * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        int ns = stems ? feed_manifest_read(dir, stems,
                                            PICCO_COMICS_CACHE_KEEP,
                                            NULL) : 0;
        free(stems);
        if (ns > 0 && index < ns) {
            char cerr[64] = "";
            picco_comic_t probe = *out;
            char cpath[160];
            if (feed_load_cached(feed, index, &probe, cpath, sizeof(cpath),
                                 cerr, sizeof(cerr)) == 0) {
                *out = probe;
                strlcpy(img_path, cpath, img_cap);
                return 0;
            }
        }
        /* Recent feed failure: don't stall every turn on it. */
        if (s_feed_fail_at[feed] &&
            esp_timer_get_time() - s_feed_fail_at[feed] < 600000000LL) {
            return feed_load_cached(feed, index, out, img_path, img_cap,
                                    err, err_cap);
        }
    }
    int n = feed_items(feed, err, err_cap);
    if (n < 0) {
        s_feed_fail_at[feed] = esp_timer_get_time();
        /* No network/feed: cached strips still doomscroll. */
        char net_err[96];
        strlcpy(net_err, err && err[0] ? err : "", sizeof(net_err));
        if (err && err_cap) err[0] = '\0';
        int rc = feed_load_cached(feed, index, out, img_path, img_cap,
                                  err, err_cap);
        /* No cache at all: surface the network error. A cached-path
         * error (oldest on card) is the one Harry needs. */
        if (rc < 0 && !(err && err[0]))
            comics_err(err, err_cap, net_err);
        return rc;
    }
    int manifest_total = 0;
    if (s_feed_manifest_for != feed || s_feed_manifest_at != s_feed_at_us) {
        char (*fresh)[32] = heap_caps_malloc(FEED_MAX_ITEMS * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        char (*oldm)[32] = heap_caps_malloc(PICCO_COMICS_CACHE_KEEP * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        char (*merged)[32] = heap_caps_malloc(PICCO_COMICS_CACHE_KEEP * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        bool merged_ok = false;
        if (fresh && oldm && merged) {
            for (int i = 0; i < n; i++) feed_stem(&s_feed_items[i], fresh[i], 32);
            bool known = false;
            int no = feed_manifest_read(dir, oldm, PICCO_COMICS_CACHE_KEEP,
                                        &known);
            if (picco_comics_manifest_merge_may(known, true)) {
                int nm = picco_comics_manifest_merge(
                    merged, PICCO_COMICS_CACHE_KEEP, fresh, n, oldm, no);
                merged_ok = feed_manifest_write(dir, merged, nm);
                manifest_total = nm;
            } else {
                /* Unknown archive: never merge-write fresh-only
                 * over it (the swap would delete the .bak). The
                 * partial count still spans the display total,
                 * and not marking current retries next load. */
                manifest_total = no;
            }
        }
        free(fresh); free(oldm); free(merged);
        if (merged_ok) {
            s_feed_manifest_for = feed;
            s_feed_manifest_at = s_feed_at_us;
        }
    }
    if (manifest_total < n) {
        /* Manifest already current (or merge alloc failed): count
         * the archive on the card so the total below spans it. */
        char (*stems)[32] = heap_caps_malloc(
            PICCO_COMICS_CACHE_KEEP * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (stems) {
            manifest_total = feed_manifest_read(dir, stems,
                                                PICCO_COMICS_CACHE_KEEP,
                                                NULL);
            free(stems);
        }
    }
    out->total = picco_comics_feed_display_total(n, manifest_total);
    if (index >= n) {
        /* Past the live feed window the manifest archive on the
         * card still doomscrolls (same index space as offline);
         * only a genuine end-of-archive is the oldest strip. */
        int rc = feed_load_cached(feed, index, out, img_path, img_cap,
                                  err, err_cap);
        if (rc < 0 && err && err_cap && !err[0])
            snprintf(err, err_cap, "That's the oldest %s on the card",
                     picco_comics_feed_name(feed));
        return rc;
    }
    picco_comic_feed_item_t it = s_feed_items[index];
    out->num = index + 1;
    out->year = it.year; out->month = it.month; out->day = it.day;
    picco_comics_copy_utf8(out->title, sizeof(out->title),
                           it.title[0] ? it.title
                                       : picco_comics_feed_name(feed));
    char stem[32];
    feed_stem(&it, stem, sizeof(stem));
    if (feed_cached_image(dir, stem, img_path, img_cap))
        return 0;
    /* Negative cache, like xkcd: an unshowable strip (GIF/WebP/
     * progressive) must not re-download on every visit/prefetch. */
    char bad_path[160];
    bool bad_ok = snprintf(bad_path, sizeof(bad_path), "%s/%s.bad",
                           dir, stem) < (int)sizeof(bad_path);
    if (bad_ok && read_bad_path(bad_path, err, err_cap))
        return 1;
    if (!it.img[0]) {
        /* Link-only feeds (Cyanide, Extra Fab): strip image is
         * the comic page's og:image. */
        char *html = NULL;
        if (!it.link[0] ||
            get_text(it.link, FEED_TEXT_MAX,
                     picco_comics_feed_name(feed), true,
                     &html, err, err_cap) != 200 ||
            !picco_comics_og_image(html, it.img, sizeof(it.img))) {
            free(html);
            if (err && err_cap && (!err[0] || !it.link[0]))
                snprintf(err, err_cap, "Couldn't find the %s strip image",
                         picco_comics_feed_name(feed));
            return -1;
        }
        free(html);
        /* Remember it in the RAM feed so prefetch/retry is cheap. */
        strlcpy(s_feed_items[index].img, it.img,
                sizeof(s_feed_items[index].img));
    }
    char dest[160];
    char ext[8] = "jpg";   /* extensionless assets sniff-rewritten */
    picco_comics_img_ext(it.img, ext, sizeof(ext));
    if (snprintf(dest, sizeof(dest), "%s/%s.%s", dir, stem, ext) >=
            (int)sizeof(dest)) {
        comics_err(err, err_cap, "Comic path too long");
        return -1;
    }
    int rc = download_image(it.img, picco_comics_feed_name(feed),
                   dest, sizeof(dest), err, err_cap);
    if (rc == 1 && bad_ok) write_bad_path(bad_path, err);
    if (rc != 0) return rc;   /* 1 undecodable, -1 failed */
    feed_write_sidecar(dir, stem, &it);
    strlcpy(img_path, dest, img_cap);
    /* Prune past the keep window in manifest order, never the
     * just-downloaded strip: by filename rank an old-dated
     * in-feed strip ranked oldest and was deleted here, before
     * the worker rendered img_path, on every visit. */
    char (*names)[SMBC_NAME_MAX] = NULL;
    int listed = comic_dir_list(dir, &names);
    if (listed > 0) {
        char (*stems)[32] = heap_caps_malloc(
            PICCO_COMICS_CACHE_KEEP * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        bool known = false;
        int ns = stems ? feed_manifest_read(dir, stems,
                                            PICCO_COMICS_CACHE_KEEP,
                                            &known) : 0;
        /* Unknown/OOM manifest (ns collapsed to 0) must not
         * prune by filename rank: that deleted strips the real
         * manifest protects. Next download retries. */
        if (picco_comics_feed_prune_may(known, stems != NULL, true, ns))
            comic_dir_prune(dir, names, listed, stems, ns, stem);
        free(stems);
    }
    free(names);
    return 0;
}

static int feed_comic_load(int feed, int index, bool force_online,
                           picco_comic_t *out,
                           char *img_path, size_t img_path_cap,
                           char *err, size_t err_cap)
{
    if (!out || !img_path || img_path_cap < 32) return -1;
    memset(out, 0, sizeof(*out));
    picco_comics_init();
    if (s_mu) xSemaphoreTake(s_mu, portMAX_DELAY);
    int rc = feed_load_locked(feed, index, force_online, out, img_path,
                              img_path_cap, err, err_cap);
    if (s_mu) xSemaphoreGive(s_mu);
    return rc;
}

int picco_feed_comic_load(int feed, int index, picco_comic_t *out,
                          char *img_path, size_t img_path_cap,
                          char *err, size_t err_cap)
{
    return feed_comic_load(feed, index, false, out, img_path,
                           img_path_cap, err, err_cap);
}

void picco_feed_comic_prefetch(int feed, int index)
{
    /* Background refresh behind the cached strip: stale manifest
     * (>1 h) refetches the feed once (load writes the manifest),
     * with the same failure backoff as the tap path. */
    if (feed >= 0 && feed < PICCO_COMIC_FEED_COUNT) {
        char dir[64], mpath[96];
        feed_dir(feed, dir, sizeof(dir));
        snprintf(mpath, sizeof(mpath), "%s/manifest.txt", dir);
        struct stat st;
        bool stale = stat(mpath, &st) != 0 ||
                     (int64_t)time(NULL) - (int64_t)st.st_mtime > 3600;
        bool ram_fresh = s_feed_cached == feed && s_feed_count > 0 &&
                         esp_timer_get_time() - s_feed_at_us < 3600000000LL;
        if (stale && !ram_fresh &&
            !(s_feed_fail_at[feed] &&
              esp_timer_get_time() - s_feed_fail_at[feed] < 600000000LL)) {
            picco_comic_t meta;
            char path[160], err[64];
            /* Index 0 forced online: refreshes manifest + warms
             * newest. Cached-first here no-oped on the cached
             * newest strip and the feed never advanced. */
            feed_comic_load(feed, 0, true, &meta, path, sizeof(path),
                            err, sizeof(err));
        }
    }
    picco_comic_t meta;
    char path[160], err[64];
    picco_feed_comic_load(feed, index, &meta, path, sizeof(path),
                          err, sizeof(err));
}

int picco_feed_index_of(int feed, const char *stem)
{
    if (feed < 0 || feed >= PICCO_COMIC_FEED_COUNT ||
        !stem || strlen(stem) != 17)
        return -1;
    char dir[64];
    feed_dir(feed, dir, sizeof(dir));
    char (*stems)[32] = heap_caps_malloc(
        PICCO_COMICS_CACHE_KEEP * 32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int ns = stems ? feed_manifest_read(dir, stems,
                                        PICCO_COMICS_CACHE_KEEP,
                                        NULL) : 0;
    int idx = picco_comics_stem_index(stems, ns, stem);
    free(stems);
    if (ns > 0) return idx;   /* manifest order is canonical */
    /* Pre-manifest cache: cached-folder (filename) order, the
     * same order feed_load_cached serves without a manifest. */
    char (*names)[SMBC_NAME_MAX] = NULL;
    int n = comic_dir_list(dir, &names);
    if (n > PICCO_COMICS_CACHE_KEEP) n = PICCO_COMICS_CACHE_KEEP;
    idx = -1;
    for (int i = 0; i < n; i++)
        if (strncmp(names[i], stem, 17) == 0 && names[i][17] == '.') {
            idx = i;
            break;
        }
    free(names);
    return idx;
}

void picco_feed_comic_mark_bad(int feed, const char *img_path,
                               const char *reason)
{
    if (feed < 0 || feed >= PICCO_COMIC_FEED_COUNT || !img_path) return;
    const char *base = strrchr(img_path, '/');
    base = base ? base + 1 : img_path;
    if (strlen(base) < 18 || base[8] != '-' || base[17] != '.') return;
    char stem[18];
    memcpy(stem, base, 17);
    stem[17] = '\0';
    for (int i = 0; i < 17; i++) {
        char ch = stem[i];
        if (i == 8) continue;
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f')))
            return;
    }
    picco_comics_init();
    if (s_mu) xSemaphoreTake(s_mu, portMAX_DELAY);
    char dir[64];
    feed_dir(feed, dir, sizeof(dir));
    if (mkdir_p(dir)) {
        /* Image + .bak/.part too, or a parked copy resurrects
         * the undecodable strip past the .bad check. Sidecar
         * stays: harmless without an image, and the manifest
         * stem still resolves for Older/Newer stepping. */
        static const char *const exts[12] = {
            "png", "jpg", "jpeg", "gif", "png.bak", "jpg.bak",
            "jpeg.bak", "gif.bak", "png.part", "jpg.part",
            "jpeg.part", "gif.part"};
        char path[160];
        for (int i = 0; i < 12; i++) {
            snprintf(path, sizeof(path), "%s/%s.%s", dir, stem, exts[i]);
            remove(path);
        }
        snprintf(path, sizeof(path), "%s/%s.bad", dir, stem);
        write_bad_path(path, reason);
    }
    if (s_mu) xSemaphoreGive(s_mu);
}


#endif /* ESP_PLATFORM */
