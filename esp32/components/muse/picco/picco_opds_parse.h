/* Pure OPDS feed parsing helpers (host-testable, no ESP deps). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static inline void picco_opds_xml_decode(char *s)
{
    char *r = s, *w = s;
    while (*r) {
        if (*r != '&') { *w++ = *r++; continue; }
        const char *semi = strchr(r, ';');
        if (!semi || semi - r > 10) { *w++ = *r++; continue; }
        size_t n = (size_t)(semi - r - 1);
        char ent[12];
        memcpy(ent, r + 1, n); ent[n] = '\0';
        long cp = -1;
        if (!strcmp(ent, "amp")) cp = '&';
        else if (!strcmp(ent, "lt")) cp = '<';
        else if (!strcmp(ent, "gt")) cp = '>';
        else if (!strcmp(ent, "quot")) cp = '"';
        else if (!strcmp(ent, "apos")) cp = '\'';
        else if (!strcmp(ent, "nbsp")) cp = ' ';
        else if (!strcmp(ent, "mdash")) cp = 0x2014;
        else if (!strcmp(ent, "ndash")) cp = 0x2013;
        else if (!strcmp(ent, "hellip")) cp = 0x2026;
        else if (!strcmp(ent, "lsquo")) cp = 0x2018;
        else if (!strcmp(ent, "rsquo")) cp = 0x2019;
        else if (!strcmp(ent, "ldquo")) cp = 0x201C;
        else if (!strcmp(ent, "rdquo")) cp = 0x201D;
        else if (ent[0] == '#') {
            cp = 0;
            const char *p = ent + 1;
            int base = 10;
            if (*p == 'x' || *p == 'X') { base = 16; p++; }
            if (!*p) cp = -1;
            for (; cp >= 0 && *p; p++) {
                int d = (*p >= '0' && *p <= '9') ? *p - '0'
                      : (*p >= 'a' && *p <= 'f') ? *p - 'a' + 10
                      : (*p >= 'A' && *p <= 'F') ? *p - 'A' + 10 : -1;
                if (d < 0 || d >= base) { cp = -1; break; }
                cp = cp * base + d;
                if (cp > 0x10FFFF) { cp = -1; break; }
            }
        }
        /* Reject controls/surrogates/noncharacters: encoding them
         * would put invalid UTF-8 (or a NUL-adjacent control) into
         * titles and hrefs. Leave the entity literal instead. */
        if (cp <= 0 || (cp < 0x20 && cp != '\t' && cp != '\n' && cp != '\r') ||
            cp == 0x7f || (cp >= 0xD800 && cp <= 0xDFFF) ||
            cp == 0xFFFE || cp == 0xFFFF) { *w++ = *r++; continue; }
        if (cp < 0x80) *w++ = (char)cp;
        else if (cp < 0x800) {
            *w++ = (char)(0xC0 | (cp >> 6));
            *w++ = (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            *w++ = (char)(0xE0 | (cp >> 12));
            *w++ = (char)(0x80 | ((cp >> 6) & 0x3F));
            *w++ = (char)(0x80 | (cp & 0x3F));
        } else {
            *w++ = (char)(0xF0 | (cp >> 18));
            *w++ = (char)(0x80 | ((cp >> 12) & 0x3F));
            *w++ = (char)(0x80 | ((cp >> 6) & 0x3F));
            *w++ = (char)(0x80 | (cp & 0x3F));
        }
        r = (char *)semi + 1;
    }
    *w = '\0';
}

/* Trim a trailing partial UTF-8 sequence left by truncation. */
static inline void picco_opds_trim_utf8(char *s)
{
    /* Drop a trailing incomplete/invalid sequence left by truncation:
     * a lead byte whose continuations are missing, stray continuation
     * bytes after ASCII, or an invalid lead (0xC0/0xC1/0xF5+). A
     * complete character ending exactly at the end is kept. */
    size_t n = strlen(s);
    size_t i = n;
    while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80 && n - i < 3)
        i--;
    if (i == n) { /* ends in ASCII or a lone lead byte */
        if (n && (unsigned char)s[n - 1] >= 0x80) s[n - 1] = '\0';
        return;
    }
    if (i == 0) { s[0] = '\0'; return; }
    unsigned char lead = (unsigned char)s[i - 1];
    size_t want = (lead & 0xE0) == 0xC0 && lead >= 0xC2 ? 2
                : (lead & 0xF0) == 0xE0 ? 3
                : (lead & 0xF8) == 0xF0 && lead <= 0xF4 ? 4 : 0;
    if (lead < 0x80) s[i] = '\0'; /* stray continuations after ASCII */
    else if (!want || n - (i - 1) != want) s[i - 1] = '\0';
}

/* Collapse "." / ".." segments in the path part of an absolute URL
 * (in place; query/fragment preserved). */
static inline void picco_opds_collapse_dots(char *url)
{
    char *scheme = strstr(url, "://");
    char *path = scheme ? strchr(scheme + 3, '/') : url;
    if (!path) return;
    char *q = path + strcspn(path, "?#");
    /* Count before detaching the query: an early return after
     * *q='\0' would silently drop a signed URL's token. */
    {
        int slashes = 0;
        for (const char *t = path; t < q; t++) if (*t == '/') slashes++;
        if (slashes > 64) return;
    }
    char query[256];
    size_t qlen = strlen(q);
    if (qlen >= sizeof(query)) return; /* leave as-is */
    memcpy(query, q, qlen + 1);
    *q = '\0';
    /* Segment stack over path (path starts with '/'). */
    char *segs[64];
    int nseg = 0;
    char *p = path;
    /* >64 segments handled above: leave URL (and query) untouched. */
    while (*p && nseg < 64) {
        char *slash = strchr(p + 1, '/');
        segs[nseg++] = p;
        if (!slash) break;
        p = slash;
    }
    bool trailing = path[0] && path[strlen(path) - 1] == '/';
    char out[512];
    size_t olen = 0;
    int kept[64], nkept = 0;
    for (int i = 0; i < nseg; i++) {
        const char *seg = segs[i] + 1;
        size_t slen = (i + 1 < nseg) ? (size_t)(segs[i + 1] - segs[i] - 1)
                                     : strlen(seg);
        if (slen == 0 || (slen == 1 && seg[0] == '.')) continue;
        if (slen == 2 && seg[0] == '.' && seg[1] == '.') {
            if (nkept > 0) nkept--;
            continue;
        }
        kept[nkept++] = i;
        (void)slen;
    }
    for (int k = 0; k < nkept; k++) {
        int i = kept[k];
        const char *seg = segs[i] + 1;
        size_t slen = (i + 1 < nseg) ? (size_t)(segs[i + 1] - segs[i] - 1)
                                     : strlen(seg);
        if (olen + 1 + slen >= sizeof(out)) return;
        out[olen++] = '/';
        memcpy(out + olen, seg, slen);
        olen += slen;
    }
    if (olen == 0 || trailing) {
        if (olen + 1 >= sizeof(out)) return;
        if (olen == 0 || out[olen - 1] != '/') out[olen++] = '/';
    }
    out[olen] = '\0';
    size_t prefix = (size_t)(path - url);
    if (prefix + olen + qlen >= 512) return;
    memmove(url + prefix, out, olen);
    memcpy(url + prefix + olen, query, qlen + 1);
}

/* Resolve href against base per RFC 3986 basics. Returns false (out="")
 * if the result would not fit cap — never silently truncate a URL. */
static inline bool picco_opds_resolve(const char *base, const char *href,
                                      char *out, size_t cap)
{
    out[0] = '\0';
    if (!base || !href || !href[0] || cap < 8) return false;
    for (const char *t = base; *t; t++)
        if ((unsigned char)*t <= ' ' || *t == 0x7f) return false;
    /* Self-hosted catalogs emit raw spaces/UTF-8 hrefs: percent-
     * encode instead of dropping the entry. Fragment is never sent
     * to a server, so strip it (a fragment-only href is this page). */
    char enc_buf[512];
    {
        size_t j = 0;
        for (const unsigned char *t = (const unsigned char *)href;
             *t && *t != '#'; t++) {
            if (*t < ' ' || *t == 0x7f) return false;
            if (*t == ' ' || *t == '"' || *t == '<' || *t == '>' ||
                *t >= 0x80) {
                if (j + 3 >= sizeof(enc_buf)) return false;
                static const char hexd[] = "0123456789ABCDEF";
                enc_buf[j++] = '%';
                enc_buf[j++] = hexd[*t >> 4];
                enc_buf[j++] = hexd[*t & 15];
            } else {
                if (j + 1 >= sizeof(enc_buf)) return false;
                enc_buf[j++] = (char)*t;
            }
        }
        enc_buf[j] = '\0';
        if (!j) return false;
        href = enc_buf;
    }
    /* Foreign scheme (ftp:, urn:, mailto:) is not a relative path. */
    {
        const char *colon = strchr(href, ':');
        const char *slash = strchr(href, '/');
        const char *ques = strchr(href, '?');
        if (colon && colon > href &&
            (!slash || colon < slash) && (!ques || colon < ques)) {
            bool scheme = (href[0] >= 'a' && href[0] <= 'z') ||
                          (href[0] >= 'A' && href[0] <= 'Z');
            for (const char *t = href + 1; scheme && t < colon; t++) {
                char c = *t;
                scheme = (c >= 'a' && c <= 'z') ||
                         (c >= 'A' && c <= 'Z') ||
                         (c >= '0' && c <= '9') ||
                         c == '+' || c == '-' || c == '.';
            }
            if (scheme) {
                size_t sl = (size_t)(colon - href);
                bool http = (sl == 4 || sl == 5);
                const char *want = sl == 5 ? "https" : "http";
                for (size_t i = 0; http && i < sl; i++)
                    if ((href[i] | 0x20) != want[i]) http = false;
                if (!http) return false;
            }
        }
    }
    char tmp[512];
    const char *scheme_end = strstr(base, "://");
    /* Scheme names are case-insensitive: "HTTPS://..." is absolute,
     * not a relative path to glue onto the base directory. */
    bool href_abs = false;
    {
        const char *h = href;
        const char *schemes[2] = {"http://", "https://"};
        for (int k = 0; k < 2 && !href_abs; k++) {
            size_t i = 0;
            while (schemes[k][i] && h[i] &&
                   (h[i] | 0x20) == schemes[k][i]) i++;
            if (schemes[k][i] != '\0') continue;
            if (h[i] == '\0' || h[i] == '/' || h[i] == '?' || h[i] == '#')
                return false; /* scheme but no host */
            href_abs = true;
        }
    }
    if (href_abs) {
        if (strlen(href) >= sizeof(tmp)) return false;
        strcpy(tmp, href);
    } else if (!scheme_end) {
        return false;
    } else if (href[0] == '/' && href[1] == '/') {
        /* "//" alone, "///path" and "//?q" have no host: they used
         * to resolve to "https://" / "https:///path", a dead entry
         * whose tap only failed later as a mystery network error. */
        if (href[2] == '\0' || href[2] == '/' || href[2] == '?' ||
            href[2] == '#')
            return false;
        size_t sl = (size_t)(scheme_end - base);
        if (sl + 1 + strlen(href) >= sizeof(tmp)) return false;
        memcpy(tmp, base, sl);
        tmp[sl] = ':';
        strcpy(tmp + sl + 1, href);
    } else {
        const char *host_end = strchr(scheme_end + 3, '/');
        size_t origin = host_end ? (size_t)(host_end - base) : strlen(base);
        if (href[0] == '/') {
            if (origin + strlen(href) >= sizeof(tmp)) return false;
            memcpy(tmp, base, origin);
            strcpy(tmp + origin, href);
        } else if (href[0] == '?' || href[0] == '#') {
            size_t bl = strcspn(base, "?#");
            if (bl + strlen(href) >= sizeof(tmp)) return false;
            memcpy(tmp, base, bl);
            strcpy(tmp + bl, href);
        } else {
            /* Base directory: base path up to its last '/'. */
            size_t bl = strcspn(base, "?#");
            size_t dir = origin;
            for (size_t i = origin; i < bl; i++)
                if (base[i] == '/') dir = i + 1;
            if (dir == origin) { /* no path: origin + "/" + href */
                if (origin + 1 + strlen(href) >= sizeof(tmp)) return false;
                memcpy(tmp, base, origin);
                tmp[origin] = '/';
                strcpy(tmp + origin + 1, href);
            } else {
                if (dir + strlen(href) >= sizeof(tmp)) return false;
                memcpy(tmp, base, dir);
                strcpy(tmp + dir, href);
            }
        }
    }
    picco_opds_collapse_dots(tmp);
    if (strlen(tmp) >= cap) return false;
    strcpy(out, tmp);
    return true;
}

/* Collapse whitespace/control runs to single spaces, trim ends.
 * Feed titles/authors often arrive indented across lines; a raw
 * newline in a row label breaks the one-line layout. */
static inline void picco_opds_clean_text(char *s)
{
    char *r = s, *w = s;
    bool space = false;
    while (*r) {
        unsigned char c = (unsigned char)*r++;
        if (c <= ' ' || c == 0x7f) { space = w > s; continue; }
        if (space) { *w++ = ' '; space = false; }
        *w++ = (char)c;
    }
    *w = '\0';
}

/* http(s) URL with a host and no spaces/controls (request-line
 * safe). Scheme is case-insensitive. */
static inline bool picco_opds_url_ok(const char *url)
{
    if (!url) return false;
    size_t sl = 0;
    const char *schemes[2] = {"https://", "http://"};
    for (int k = 0; k < 2 && !sl; k++) {
        size_t i = 0;
        while (schemes[k][i] && url[i] &&
               (url[i] | 0x20) == schemes[k][i]) i++;
        if (!schemes[k][i]) sl = i;
    }
    if (!sl || !url[sl] || url[sl] == '/' || url[sl] == '?' ||
        url[sl] == '#')
        return false;
    for (const char *t = url; *t; t++)
        if ((unsigned char)*t <= ' ' || *t == 0x7f) return false;
    return true;
}

/* Custom catalog policy (Harry): https anywhere; plain http only
 * on the LAN (Calibre/Komga at home). Parses the authority properly:
 * the old prefix/substring checks accepted http://evil.com/.local,
 * http://192.168.1.1@evil.com and all of 172.*. Userinfo is
 * rejected outright (credentials never ride a catalog URL). */
static inline bool picco_opds_url_allowed(const char *url)
{
    if (!picco_opds_url_ok(url)) return false;
    bool https = (url[4] | 0x20) == 's';
    const char *host = url + (https ? 8 : 7);
    const char *end = host;
    while (*end && *end != '/' && *end != '?' && *end != '#') end++;
    for (const char *t = host; t < end; t++)
        if (*t == '@') return false;   /* userinfo trick */
    if (https) return true;
    /* http: strip :port, then exact localhost / *.local / RFC1918 */
    const char *hend = end;
    if (host < end && *host == '[') return false;   /* no v6 literals */
    for (const char *t = host; t < end; t++)
        if (*t == ':') { hend = t; break; }
    size_t hl = (size_t)(hend - host);
    if (hl == 9) {
        bool m = true;
        const char *lh = "localhost";
        for (size_t i = 0; i < 9; i++)
            if ((host[i] | 0x20) != lh[i]) m = false;
        if (m) return true;
    }
    if (hl > 6) {
        bool m = true;
        const char *suf = ".local";
        for (size_t i = 0; i < 6; i++)
            if ((host[hl - 6 + i] | 0x20) != suf[i]) m = false;
        if (m) return true;
    }
    int oct[4], no = 0;
    const char *t = host;
    while (t < hend && no < 4) {
        if (*t < '0' || *t > '9') return false;
        int v = 0, digits = 0;
        while (t < hend && *t >= '0' && *t <= '9') {
            v = v * 10 + (*t++ - '0');
            if (++digits > 3 || v > 255) return false;
        }
        oct[no++] = v;
        if (no < 4) {
            if (t >= hend || *t != '.') return false;
            t++;
        }
    }
    if (no != 4 || t != hend) return false;
    return oct[0] == 10 || (oct[0] == 172 && oct[1] >= 16 && oct[1] <= 31) ||
           (oct[0] == 192 && oct[1] == 168);
}

/* Download file extension from the href path suffix (query/fragment
 * ignored): cbz/pdf keep their type, everything else is epub. A
 * PDF-only catalog saved as .epub failed the zip check and looked
 * like a network error. */
static inline const char *picco_opds_download_ext(const char *href)
{
    if (!href) return "epub";
    size_t hlen = 0;
    while (href[hlen] && href[hlen] != '?' && href[hlen] != '#') hlen++;
    const char *exts[3] = {"cbz", "pdf", "epub"};
    for (int k = 0; k < 3; k++) {
        if (hlen < 4) break;
        const char *tail = href + hlen - 4;
        if (tail[0] != '.') continue;
        bool m = true;
        for (int i = 0; i < 3; i++)
            if ((tail[1 + i] | 0x20) != exts[k][i]) m = false;
        if (m) return exts[k];
    }
    return "epub";
}

/* Case-insensitive substring (MIME types / rels arrive in any case). */
static inline bool picco_opds_contains_ci(const char *hay,
                                          const char *needle)
{
    if (!hay || !needle || !needle[0]) return false;
    size_t nl = strlen(needle);
    for (const char *h = hay; *h; h++) {
        size_t i = 0;
        while (i < nl && h[i] &&
               (h[i] | 0x20) == (needle[i] | 0x20)) i++;
        if (i == nl) return true;
    }
    return false;
}

/* Rank a download link: higher wins, 0 = not a readable download.
 * Open-access epub/cbz beats PDF beats a sample/borrow/buy link;
 * DRM (.acsm), mobi and audio never win (they only failed the
 * magic check as a mystery "Download failed"). */
static inline int picco_opds_link_score(const char *type,
                                        const char *rel,
                                        const char *href)
{
    if (picco_opds_contains_ci(type, "opds") ||
        picco_opds_contains_ci(type, "atom+xml") ||
        picco_opds_contains_ci(type, "json") ||
        picco_opds_contains_ci(type, "acsm") ||
        picco_opds_contains_ci(type, "adept") ||
        picco_opds_contains_ci(href, ".acsm") ||
        picco_opds_contains_ci(type, "mobi") ||
        picco_opds_contains_ci(type, "audio") ||
        picco_opds_contains_ci(type, "image/"))
        return 0;
    int score = 0;
    if (picco_opds_contains_ci(type, "kepub"))
        score = 35; /* Kobo variant: readable, but plain epub wins */
    else if (picco_opds_contains_ci(type, "epub") ||
        picco_opds_contains_ci(type, "cbz") ||
        picco_opds_contains_ci(type, "comicbook"))
        score = 40;
    else if (picco_opds_contains_ci(type, "pdf"))
        score = 30;
    else if (picco_opds_contains_ci(rel, "acquisition")) {
        const char *ext = picco_opds_download_ext(href);
        /* download_ext defaults epub, so only trust an explicit
         * suffix here. */
        size_t hl = href ? strcspn(href, "?#") : 0;
        if (hl >= 4 && href[hl - 4] == '.')
            score = strcmp(ext, "pdf") == 0 ? 25 : 35;
        else
            score = 10; /* extensionless acquisition: try it */
    }
    if (!score) return 0;
    if (picco_opds_contains_ci(rel, "open-access")) score += 5;
    if (picco_opds_contains_ci(rel, "sample")) score -= 25;
    if (picco_opds_contains_ci(rel, "borrow") ||
        picco_opds_contains_ci(rel, "buy")) score -= 20;
    return score > 0 ? score : 1;
}

/* Atom sub-feed fallback: a section link, never self/search/paging
 * (tapping those reloaded the same list). No rel is accepted:
 * some catalogs omit it on navigation links. */
static inline bool picco_opds_atom_fallback_ok(const char *type,
                                               const char *rel)
{
    if (!picco_opds_contains_ci(type, "atom+xml")) return false;
    if (!rel || !rel[0]) return true;
    if (picco_opds_contains_ci(rel, "subsection") ||
        picco_opds_contains_ci(rel, "alternate") ||
        picco_opds_contains_ci(rel, "catalog"))
        return true;
    return false;
}

/* ---- OPDS 2.0 JSON (Open Library / Internet Archive) + Wikisource ----
 * Pure bounded scanning, no cJSON: feeds can be 256 KB and a full
 * parse tree would compete with the entry list for PSRAM. Only
 * open-access/free links become downloads; borrow/buy/sample
 * offers are dropped, never shown as free books. */
typedef struct {
    char title[80];
    char author[48];
    char href[224];
    bool is_download;
} picco_opds2_entry_t;

static inline const char *picco_js_ws(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
        p++;
    return p;
}

/* Parse a JSON string at p (must be '"'). Writes unescaped text
 * (truncated to cap, *trunc set) and returns just past the closing
 * quote, or NULL if malformed. */
static inline const char *picco_js_string(const char *p, const char *end,
                                          char *out, size_t cap,
                                          bool *trunc)
{
    if (trunc) *trunc = false;
    if (cap) out[0] = '\0';
    if (p >= end || *p != '"') return NULL;
    p++;
    size_t j = 0;
    while (p < end && *p != '"') {
        unsigned long cp;
        if (*p == '\\') {
            p++;
            if (p >= end) return NULL;
            char e = *p++;
            switch (e) {
            case '"': cp = '"'; break;
            case '\\': cp = '\\'; break;
            case '/': cp = '/'; break;
            case 'b': cp = '\b'; break;
            case 'f': cp = '\f'; break;
            case 'n': cp = '\n'; break;
            case 'r': cp = '\r'; break;
            case 't': cp = '\t'; break;
            case 'u': {
                if (end - p < 4) return NULL;
                cp = 0;
                for (int i = 0; i < 4; i++) {
                    char c = *p++;
                    int d = (c >= '0' && c <= '9') ? c - '0'
                          : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                          : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
                    if (d < 0) return NULL;
                    cp = cp * 16 + (unsigned long)d;
                }
                if (cp >= 0xD800 && cp <= 0xDBFF && end - p >= 6 &&
                    p[0] == '\\' && p[1] == 'u') {
                    unsigned long lo = 0;
                    bool ok = true;
                    for (int i = 0; i < 4; i++) {
                        char c = p[2 + i];
                        int d = (c >= '0' && c <= '9') ? c - '0'
                              : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                              : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
                        if (d < 0) ok = false;
                        else lo = lo * 16 + (unsigned long)d;
                    }
                    if (ok && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        p += 6;
                    }
                }
                if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
                break;
            }
            default: return NULL;
            }
        } else {
            cp = (unsigned char)*p++;
            /* Copy raw UTF-8 bytes through unchanged. */
            if (cp >= 0x80) {
                if (j + 1 < cap) out[j++] = (char)cp;
                else if (trunc) *trunc = true;
                continue;
            }
        }
        char enc[4];
        int elen;
        if (cp < 0x80) { enc[0] = (char)cp; elen = 1; }
        else if (cp < 0x800) {
            enc[0] = (char)(0xC0 | (cp >> 6));
            enc[1] = (char)(0x80 | (cp & 0x3F)); elen = 2;
        } else if (cp < 0x10000) {
            enc[0] = (char)(0xE0 | (cp >> 12));
            enc[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
            enc[2] = (char)(0x80 | (cp & 0x3F)); elen = 3;
        } else {
            enc[0] = (char)(0xF0 | (cp >> 18));
            enc[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
            enc[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
            enc[3] = (char)(0x80 | (cp & 0x3F)); elen = 4;
        }
        if (j + (size_t)elen < cap) {
            memcpy(out + j, enc, (size_t)elen);
            j += (size_t)elen;
        } else if (trunc) *trunc = true;
    }
    if (p >= end) return NULL;
    if (cap) out[j] = '\0';
    return p + 1;
}

/* Matching close brace/bracket for the opener at p, string-aware. */
static inline const char *picco_js_match(const char *p, const char *end)
{
    if (p >= end || (*p != '{' && *p != '[')) return NULL;
    int depth = 0;
    while (p < end) {
        char c = *p;
        if (c == '"') {
            p = picco_js_string(p, end, NULL, 0, NULL);
            if (!p) return NULL;
            continue;
        }
        if (c == '{' || c == '[') {
            if (++depth > 64) return NULL;
        } else if (c == '}' || c == ']') {
            if (--depth == 0) return p;
            if (depth < 0) return NULL;
        }
        p++;
    }
    return NULL;
}

/* End (exclusive) of the JSON value at p. */
static inline const char *picco_js_value_end(const char *p, const char *end)
{
    p = picco_js_ws(p, end);
    if (p >= end) return NULL;
    if (*p == '"') return picco_js_string(p, end, NULL, 0, NULL);
    if (*p == '{' || *p == '[') {
        const char *m = picco_js_match(p, end);
        return m ? m + 1 : NULL;
    }
    /* An empty value (stray '}' / ',' / ']' where a value belongs,
     * e.g. a truncated or hand-edited catalog feed) is malformed,
     * not a zero-length value: returning p here made every array
     * walker loop forever on the same byte, freezing the catalog
     * screen. NULL makes all of them stop. */
    if (*p == ',' || *p == '}' || *p == ']') return NULL;
    while (p < end && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}

/* Top-level member value of the object at p, or NULL. */
static inline const char *picco_js_key(const char *p, const char *end,
                                       const char *key)
{
    p = picco_js_ws(p, end);
    if (p >= end || *p != '{') return NULL;
    p++;
    while (1) {
        p = picco_js_ws(p, end);
        if (p >= end || *p == '}') return NULL;
        char k[40];
        bool trunc = false;
        p = picco_js_string(p, end, k, sizeof(k), &trunc);
        if (!p) return NULL;
        p = picco_js_ws(p, end);
        if (p >= end || *p != ':') return NULL;
        p = picco_js_ws(p + 1, end);
        if (!trunc && strcmp(k, key) == 0) return p;
        p = picco_js_value_end(p, end);
        if (!p) return NULL;
        p = picco_js_ws(p, end);
        if (p < end && *p == ',') { p++; continue; }
        return NULL;
    }
}

static inline bool picco_js_key_string(const char *obj, const char *end,
                                       const char *key, char *out,
                                       size_t cap, bool *trunc)
{
    const char *v = picco_js_key(obj, end, key);
    if (!v || v >= end || *v != '"') {
        if (cap) out[0] = '\0';
        if (trunc) *trunc = false;
        return false;
    }
    return picco_js_string(v, end, out, cap, trunc) != NULL;
}

static inline bool picco_opds2_add(picco_opds2_entry_t *out, int max_out,
                                   int *count, const char *title,
                                   const char *author, const char *href,
                                   bool is_download)
{
    if (*count >= max_out || !title[0] || !href[0]) return false;
    for (int i = 0; i < *count; i++)
        if (strcmp(out[i].href, href) == 0) return false; /* dedupe */
    picco_opds2_entry_t *e = &out[*count];
    memset(e, 0, sizeof(*e));
    size_t n = strlen(title);
    if (n >= sizeof(e->title)) n = sizeof(e->title) - 1;
    memcpy(e->title, title, n);
    picco_opds_trim_utf8(e->title);
    picco_opds_clean_text(e->title);
    n = strlen(author);
    if (n >= sizeof(e->author)) n = sizeof(e->author) - 1;
    memcpy(e->author, author, n);
    picco_opds_trim_utf8(e->author);
    picco_opds_clean_text(e->author);
    n = strlen(href);
    if (n >= sizeof(e->href)) return false; /* never clip a URL */
    memcpy(e->href, href, n + 1);
    e->is_download = is_download;
    if (!e->title[0]) return false;
    (*count)++;
    return true;
}

/* One OPDS2 publication object -> entry (direct free download
 * preferred, else an open-access edition sub-feed). Borrow-only
 * publications produce no entry at all. */
static inline void picco_opds2_publication(const char *obj, const char *end,
                                           const char *base,
                                           picco_opds2_entry_t *out,
                                           int max_out, int *count)
{
    const char *meta = picco_js_key(obj, end, "metadata");
    if (!meta) return;
    const char *meta_end = picco_js_value_end(meta, end);
    if (!meta_end) return;
    char title[128], author[64] = {0};
    if (!picco_js_key_string(meta, meta_end, "title", title,
                             sizeof(title), NULL) || !title[0])
        return;
    const char *au = picco_js_key(meta, meta_end, "author");
    if (au && au < meta_end && *au == '[') {
        const char *first = picco_js_ws(au + 1, meta_end);
        if (first < meta_end && *first == '{') {
            const char *fe = picco_js_value_end(first, meta_end);
            if (fe)
                picco_js_key_string(first, fe, "name", author,
                                    sizeof(author), NULL);
        } else if (first < meta_end && *first == '"') {
            picco_js_string(first, meta_end, author, sizeof(author), NULL);
        }
    } else if (au && au < meta_end && *au == '"') {
        picco_js_string(au, meta_end, author, sizeof(author), NULL);
    }
    const char *links = picco_js_key(obj, end, "links");
    if (!links || links >= end || *links != '[') return;
    const char *links_end = picco_js_value_end(links, end);
    if (!links_end) return;
    char direct[224] = {0}, subfeed[224] = {0};
    int best = 0;
    const char *p = links + 1;
    while (p < links_end) {
        p = picco_js_ws(p, links_end);
        if (p >= links_end || *p == ']') break;
        if (*p == ',') { p++; continue; }
        const char *ve = picco_js_value_end(p, links_end);
        if (!ve) break;
        if (*p == '{') {
            char href[224], type[128] = {0}, rel[160] = {0};
            bool href_trunc = false;
            bool have = picco_js_key_string(p, ve, "href", href,
                                            sizeof(href), &href_trunc);
            picco_js_key_string(p, ve, "type", type, sizeof(type), NULL);
            picco_js_key_string(p, ve, "rel", rel, sizeof(rel), NULL);
            char offer[160] = {0};
            bool has_auth = false;
            const char *props = picco_js_key(p, ve, "properties");
            if (props) {
                const char *pe = picco_js_value_end(props, ve);
                if (pe) {
                    has_auth = picco_js_key(props, pe, "authenticate") != NULL;
                    const char *off = picco_js_key(props, pe, "offer");
                    if (off) {
                        const char *oe = picco_js_value_end(off, pe);
                        if (oe)
                            picco_js_key_string(off, oe, "rel", offer,
                                                sizeof(offer), NULL);
                    }
                }
            }
            const char *eff_rel = offer[0] ? offer : rel;
            bool gated = picco_opds_contains_ci(eff_rel, "borrow") ||
                         picco_opds_contains_ci(eff_rel, "buy") ||
                         picco_opds_contains_ci(eff_rel, "sample");
            if (have && !href_trunc && href[0] && !strchr(href, '{') &&
                !gated) {
                char resolved[224];
                int score = picco_opds_link_score(type, eff_rel, href);
                if (score > best &&
                    picco_opds_resolve(base, href, resolved,
                                       sizeof(resolved))) {
                    best = score;
                    memcpy(direct, resolved, strlen(resolved) + 1);
                } else if (!subfeed[0] &&
                           picco_opds_contains_ci(type, "opds-publication") &&
                           !has_auth &&
                           (picco_opds_contains_ci(offer, "open-access") ||
                            !offer[0])) {
                    picco_opds_resolve(base, href, subfeed,
                                       sizeof(subfeed));
                }
            }
        }
        p = ve;
    }
    if (direct[0])
        picco_opds2_add(out, max_out, count, title, author, direct, true);
    else if (subfeed[0])
        picco_opds2_add(out, max_out, count, title, author, subfeed, false);
}

static inline void picco_opds2_array(const char *arr, const char *end,
                                     const char *base, bool publications,
                                     picco_opds2_entry_t *out, int max_out,
                                     int *count)
{
    if (!arr || arr >= end || *arr != '[') return;
    const char *arr_end = picco_js_value_end(arr, end);
    if (!arr_end) return;
    const char *p = arr + 1;
    while (p < arr_end && *count < max_out) {
        p = picco_js_ws(p, arr_end);
        if (p >= arr_end || *p == ']') break;
        if (*p == ',') { p++; continue; }
        const char *ve = picco_js_value_end(p, arr_end);
        if (!ve) break;
        if (*p == '{') {
            if (publications) {
                picco_opds2_publication(p, ve, base, out, max_out, count);
            } else { /* navigation link */
                char title[128], href[224];
                bool href_trunc = false;
                if (picco_js_key_string(p, ve, "title", title,
                                        sizeof(title), NULL) &&
                    picco_js_key_string(p, ve, "href", href,
                                        sizeof(href), &href_trunc) &&
                    !href_trunc && href[0] && !strchr(href, '{')) {
                    char resolved[224];
                    if (picco_opds_resolve(base, href, resolved,
                                           sizeof(resolved)))
                        picco_opds2_add(out, max_out, count, title, "",
                                        resolved, false);
                }
            }
        }
        p = ve;
    }
}

/* Parse an OPDS 2.0 feed or single publication. Returns entries. */
static inline int picco_opds2_parse(const char *json, const char *base,
                                    picco_opds2_entry_t *out, int max_out)
{
    if (!json || !base || !out || max_out <= 0) return 0;
    const char *end = json + strlen(json);
    const char *p = picco_js_ws(json, end);
    if (p >= end || *p != '{') return 0;
    const char *obj_end = picco_js_value_end(p, end);
    if (!obj_end) return 0;
    int count = 0;
    picco_opds2_array(picco_js_key(p, obj_end, "navigation"), obj_end,
                      base, false, out, max_out, &count);
    const char *groups = picco_js_key(p, obj_end, "groups");
    if (groups && groups < obj_end && *groups == '[') {
        const char *ge = picco_js_value_end(groups, obj_end);
        const char *g = ge ? groups + 1 : NULL;
        while (g && g < ge && count < max_out) {
            g = picco_js_ws(g, ge);
            if (g >= ge || *g == ']') break;
            if (*g == ',') { g++; continue; }
            const char *ve = picco_js_value_end(g, ge);
            if (!ve) break;
            if (*g == '{') {
                picco_opds2_array(picco_js_key(g, ve, "navigation"), ve,
                                  base, false, out, max_out, &count);
                picco_opds2_array(picco_js_key(g, ve, "publications"), ve,
                                  base, true, out, max_out, &count);
            }
            g = ve;
        }
    }
    picco_opds2_array(picco_js_key(p, obj_end, "publications"), obj_end,
                      base, true, out, max_out, &count);
    if (count == 0) /* single publication (edition page) */
        picco_opds2_publication(p, obj_end, base, out, max_out, &count);
    return count;
}

/* Wikisource (community proofread texts): MediaWiki categorymembers
 * browse or opensearch results -> WS Export epub downloads.
 * Subpages (Chapter 1 etc.) are skipped: export the whole work. */
static inline bool picco_wikisource_add(const char *title,
                                        picco_opds2_entry_t *out,
                                        int max_out, int *count)
{
    if (!title[0] || strchr(title, '/')) return false;
    static const char prefix[] =
        "https://ws-export.wmcloud.org/?format=epub-3&lang=en&page=";
    char href[224];
    size_t j = strlen(prefix);
    memcpy(href, prefix, j);
    static const char hexd[] = "0123456789ABCDEF";
    for (const unsigned char *t = (const unsigned char *)title; *t; t++) {
        unsigned char c = *t == ' ' ? '_' : *t;
        bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                    c == '.' || c == '~';
        if (keep) {
            if (j + 1 >= sizeof(href)) return false;
            href[j++] = (char)c;
        } else {
            if (j + 3 >= sizeof(href)) return false;
            href[j++] = '%';
            href[j++] = hexd[c >> 4];
            href[j++] = hexd[c & 15];
        }
    }
    href[j] = '\0';
    return picco_opds2_add(out, max_out, count, title, "", href, true);
}

static inline int picco_wikisource_parse(const char *json,
                                         picco_opds2_entry_t *out,
                                         int max_out)
{
    if (!json || !out || max_out <= 0) return 0;
    const char *end = json + strlen(json);
    const char *p = picco_js_ws(json, end);
    int count = 0;
    if (p < end && *p == '{') {
        const char *cm = strstr(p, "\"categorymembers\"");
        if (!cm) return 0;
        const char *arr = strchr(cm, '[');
        if (!arr) return 0;
        const char *arr_end = picco_js_value_end(arr, end);
        if (!arr_end) return 0;
        const char *q = arr + 1;
        while (q < arr_end && count < max_out) {
            q = picco_js_ws(q, arr_end);
            if (q >= arr_end || *q == ']') break;
            if (*q == ',') { q++; continue; }
            const char *ve = picco_js_value_end(q, arr_end);
            if (!ve) break;
            if (*q == '{') {
                const char *ns = picco_js_key(q, ve, "ns");
                char title[128];
                if (ns && ns < ve && *ns == '0' &&
                    picco_js_key_string(q, ve, "title", title,
                                        sizeof(title), NULL))
                    picco_wikisource_add(title, out, max_out, &count);
            }
            q = ve;
        }
        return count;
    }
    if (p < end && *p == '[') { /* opensearch: [q,[titles],...] */
        const char *q = picco_js_ws(p + 1, end);
        const char *first_end = picco_js_value_end(q, end);
        if (!first_end) return 0;
        q = picco_js_ws(first_end, end);
        if (q < end && *q == ',') q = picco_js_ws(q + 1, end);
        if (q >= end || *q != '[') return 0;
        const char *arr_end = picco_js_value_end(q, end);
        if (!arr_end) return 0;
        q++;
        while (q < arr_end && count < max_out) {
            q = picco_js_ws(q, arr_end);
            if (q >= arr_end || *q == ']') break;
            if (*q == ',') { q++; continue; }
            char title[128];
            const char *ve = picco_js_string(q, arr_end, title,
                                             sizeof(title), NULL);
            if (!ve) break;
            picco_wikisource_add(title, out, max_out, &count);
            q = ve;
        }
        return count;
    }
    return 0;
}

/* Is this HTTP-200 body actually a catalog feed? Error JSON, HTML
 * login pages and truncated feeds used to parse to 0 entries and
 * read as "No results". JSON: OPDS2 (navigation/publications/
 * groups/metadata+links) or Wikisource (categorymembers/opensearch
 * array). XML: an Atom <feed. A complete empty feed still passes. */
static inline bool picco_opds_body_is_feed(const char *body)
{
    if (!body) return false;
    const char *p = body;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (!*p) return false;
    if (*p == '{') {
        if (strstr(p, "\"error\"") && !strstr(p, "\"publications\"") &&
            !strstr(p, "\"navigation\""))
            return false;
        return strstr(p, "\"publications\"") ||
               strstr(p, "\"navigation\"") ||
               strstr(p, "\"groups\"") ||
               strstr(p, "\"categorymembers\"") ||
               (strstr(p, "\"metadata\"") && strstr(p, "\"links\""));
    }
    if (*p == '[') return true;  /* Wikisource opensearch */
    /* Atom: <feed ...> ... </feed> (truncated feed rejected). */
    const char *feed = strstr(p, "<feed");
    return feed && strstr(feed, "</feed>") != NULL;
}
