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
    if (picco_opds_contains_ci(type, "acsm") ||
        picco_opds_contains_ci(type, "adept") ||
        picco_opds_contains_ci(href, ".acsm") ||
        picco_opds_contains_ci(type, "mobi") ||
        picco_opds_contains_ci(type, "audio") ||
        picco_opds_contains_ci(type, "image/"))
        return 0;
    int score = 0;
    if (picco_opds_contains_ci(type, "epub") ||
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
