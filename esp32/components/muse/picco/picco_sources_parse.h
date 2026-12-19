/* Pure helpers for the sources list: validation and display hygiene.
 * Host-tested in tests/test_picco_sources.c. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

/* Ids go back to the script on every toggle; keep them to the shape
 * the script mints (suggestions and c<base64> customs). */
static inline bool picco_src_id_ok(const char *id)
{
    if (!id || !id[0]) return false;
    for (const char *p = id; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
    }
    return true;
}

/* "news"/"catalog", forgiving case; writes the canonical form. */
static inline bool picco_src_kind(const char *in, char *out, size_t cap)
{
    if (!in || !out || cap < 8) return false;
    const char *canon = NULL;
    if (strcasecmp(in, "news") == 0) canon = "news";
    else if (strcasecmp(in, "catalog") == 0) canon = "catalog";
    if (!canon) return false;
    size_t n = strlen(canon);
    memcpy(out, canon, n + 1);
    return true;
}

/* http(s) URL with a host and no spaces/controls (request-line safe).
 * A catalog search template must also carry its {q}. */
static inline bool picco_src_url_ok(const char *url, bool need_q)
{
    if (!url) return false;
    size_t sl = strncasecmp(url, "https://", 8) == 0 ? 8
              : strncasecmp(url, "http://", 7) == 0 ? 7 : 0;
    if (!sl || !url[sl] || url[sl] == '/' || url[sl] == '?' || url[sl] == '#')
        return false;
    for (const char *p = url; *p; p++)
        if ((unsigned char)*p <= ' ' || *p == 0x7f) return false;
    if (need_q && !strstr(url, "{q}")) return false;
    return true;
}

/* A link typed on the Picco for "+ Add": the script prepends https://
 * to a bare host, so accept that shape too, but no other scheme, no
 * spaces/controls, and a host that looks like one (a dot, or
 * localhost for a LAN catalog). */
static inline bool picco_src_add_url_ok(const char *url)
{
    if (!url || !url[0]) return false;
    for (const char *p = url; *p; p++)
        if ((unsigned char)*p <= ' ' || *p == 0x7f) return false;
    const char *host = url;
    if (strncasecmp(url, "https://", 8) == 0) host = url + 8;
    else if (strncasecmp(url, "http://", 7) == 0) host = url + 7;
    else if (strstr(url, "://")) return false;   /* some other scheme */
    if (!host[0] || host[0] == '/' || host[0] == '?' || host[0] == '#')
        return false;
    /* Host runs to the first / ? # or :port. */
    size_t hn = strcspn(host, "/?#:");
    if (hn == 0 || hn > 253) return false;
    if (hn == 9 && strncasecmp(host, "localhost", 9) == 0) return true;
    bool dot = false;
    for (size_t i = 0; i < hn; i++) {
        char c = host[i];
        if (c == '.') {
            if (i == 0 || i + 1 == hn || host[i - 1] == '.') return false;
            dot = true;
        } else if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return false;
        }
    }
    return dot;
}

/* Clean a display field in place: controls (incl. newlines from a
 * feed title) become spaces, runs collapse, ends trim. Invalid UTF-8
 * bytes become '?' so a torn title cannot tofu the row. Returns the
 * cleaned length. */
static inline size_t picco_src_clean(char *s)
{
    if (!s) return 0;
    size_t r = 0, w = 0;
    bool pending_space = false;
    while (s[r]) {
        unsigned char c = (unsigned char)s[r];
        if (c <= ' ' || c == 0x7f) {
            if (w) pending_space = true;
            r++;
            continue;
        }
        size_t seq = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2
                   : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        bool ok = seq > 0;
        for (size_t i = 1; ok && i < seq; i++)
            ok = ((unsigned char)s[r + i] & 0xC0) == 0x80;
        if (ok && seq > 1) {   /* overlong / surrogate / out of range */
            unsigned cp = seq == 2 ? (c & 0x1F) : seq == 3 ? (c & 0x0F) : (c & 0x07);
            for (size_t i = 1; i < seq; i++) cp = (cp << 6) | (s[r + i] & 0x3F);
            ok = (seq == 2 && cp >= 0x80) ||
                 (seq == 3 && cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) ||
                 (seq == 4 && cp >= 0x10000 && cp <= 0x10FFFF);
        }
        if (pending_space) { s[w++] = ' '; pending_space = false; }
        if (!ok) {
            s[w++] = '?';
            r++;
        } else {
            memmove(s + w, s + r, seq);
            w += seq;
            r += seq;
        }
    }
    s[w] = '\0';
    return w;
}

/* Copy at most cap-1 bytes, never splitting a UTF-8 sequence: a long
 * note ellipsizes on screen instead of vanishing or tofu-ing. */
static inline void picco_src_copy_trunc(char *out, size_t cap, const char *in)
{
    if (!out || cap == 0) return;
    if (!in) { out[0] = '\0'; return; }
    size_t n = strlen(in);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)in[n] & 0xC0) == 0x80) n--;
    }
    memcpy(out, in, n);
    out[n] = '\0';
}

/* Percent-encode for a query value; exact-fit buffers keep the last
 * character (the old o+4<cap guard dropped it). */
static inline void picco_src_url_encode(const char *in, char *out, size_t cap)
{
    static const char HEX[] = "0123456789ABCDEF";
    size_t o = 0;
    if (!out || cap == 0) return;
    if (in) {
        for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
            bool plain = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                         (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' ||
                         *p == '.' || *p == '~';
            if (plain) {
                if (o + 1 >= cap) break;
                out[o++] = (char)*p;
            } else {
                if (o + 3 >= cap) break;
                out[o++] = '%';
                out[o++] = HEX[*p >> 4];
                out[o++] = HEX[*p & 15];
            }
        }
    }
    out[o] = '\0';
}
