/*
 * BOOX Picco — pure format-parsing helpers (EPUB/PDF/PNG/ZIP edges).
 * Header only, host-testable (tests/test_picco_formats.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* A PNG chunk at pos (8-byte header + n data + 4-byte CRC) fits in len.
 * Written overflow-safe: a hostile n near 2^32 must not wrap the sum. */
static inline bool picco_fmt_chunk_fits(size_t len, size_t pos, uint32_t n)
{
    if (pos > len || len - pos < 12) return false;
    return (size_t)n <= len - pos - 12;
}

/* Strict numeric character reference body (between '&' and ';', starting
 * '#'): decimal or hex digits only, value a real scalar. The old strtoul
 * parse wrapped huge values into plausible characters and accepted
 * trailing junk ("&#12a;" -> form feed). */
static inline bool picco_fmt_numeric_entity(const char *body, size_t len, uint32_t *cp)
{
    if (!body || !cp || len < 2 || body[0] != '#') return false;
    size_t i = 1;
    unsigned base = 10;
    if (i < len && (body[i] == 'x' || body[i] == 'X')) {
        base = 16;
        i++;
    }
    if (i >= len) return false;
    uint32_t v = 0;
    for (; i < len; ++i) {
        char c = body[i];
        unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (base == 16 && c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (base == 16 && c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
        else return false;
        if (d >= base) return false;
        v = v * base + d;
        if (v > 0x10FFFFu) return false;   /* checked each step: never wraps */
    }
    if (!v || (v >= 0xD800u && v <= 0xDFFFu)) return false;
    *cp = v;
    return true;
}

static inline int picco_fmt_ci_prefix(const char *s, const char *word)
{
    size_t i = 0;
    while (word[i]) {
        char a = s[i], b = word[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return 0;
        i++;
    }
    return (int)i;
}

/* Decode the XML predefined entities (and numeric references) in an
 * attribute value, in place. EPUB hrefs like "ch&amp;1.xhtml" named a
 * file that never matched the archive entry. Unknown entities are left
 * exactly as written. Returns the new length. */
static inline size_t picco_fmt_attr_unescape(char *s)
{
    if (!s) return 0;
    size_t r = 0, w = 0;
    while (s[r]) {
        if (s[r] != '&') {
            s[w++] = s[r++];
            continue;
        }
        const char *semi = strchr(s + r, ';');
        size_t elen = semi ? (size_t)(semi - (s + r) - 1) : 0;
        char rep = 0;
        uint32_t cp = 0;
        bool numeric = false;
        if (semi && elen >= 1 && elen <= 10) {
            const char *b = s + r + 1;
            if (elen == 3 && !memcmp(b, "amp", 3)) rep = '&';
            else if (elen == 2 && !memcmp(b, "lt", 2)) rep = '<';
            else if (elen == 2 && !memcmp(b, "gt", 2)) rep = '>';
            else if (elen == 4 && !memcmp(b, "quot", 4)) rep = '"';
            else if (elen == 4 && !memcmp(b, "apos", 4)) rep = '\'';
            else if (b[0] == '#' && picco_fmt_numeric_entity(b, elen, &cp) && cp < 128) {
                rep = (char)cp;
                numeric = true;
            }
        }
        if (rep || numeric) {
            s[w++] = rep;
            r = (size_t)(semi - s) + 1;
        } else {
            s[w++] = s[r++];   /* not an entity we know: keep the '&' */
        }
    }
    s[w] = '\0';
    return w;
}

/* META-INF/encryption.xml exists for font obfuscation too, which leaves
 * the book text perfectly readable: rejecting every book that embeds an
 * obfuscated font turned readable EPUBs away as "DRM". True only when
 * every EncryptionMethod algorithm is a known font-embedding scheme. */
static inline bool picco_fmt_encryption_font_only(const char *xml)
{
    if (!xml) return false;
    bool any = false;
    for (const char *p = xml; *p; ++p) {
        int n = picco_fmt_ci_prefix(p, "algorithm");
        if (!n) continue;
        const char *q = p + n;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
        if (*q != '=') continue;
        q++;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n') q++;
        if (*q != '"' && *q != '\'') continue;
        char quote = *q++;
        const char *end = strchr(q, quote);
        if (!end) return false;
        size_t vl = (size_t)(end - q);
        char val[128];
        if (vl >= sizeof(val)) return false;
        memcpy(val, q, vl);
        val[vl] = '\0';
        bool font = strstr(val, "2008/embedding") != NULL ||
                    strstr(val, "ns.adobe.com/pdf/enc#RC") != NULL;
        if (!font) return false;   /* real content encryption */
        any = true;
        p = end;
    }
    return any;
}

/* Decode a PDF hex string body (between '<' and '>') to bytes: whitespace
 * ignored, a trailing odd nibble padded with 0 (per spec). Returns bytes
 * written, or -1 on a non-hex character / output overflow. */
static inline int picco_pdf_hex_decode(const char *s, size_t len, uint8_t *out, size_t cap)
{
    if (!s || !out) return -1;
    size_t o = 0;
    int hi = -1;
    for (size_t i = 0; i < len; ++i) {
        char c = s[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == 0) continue;
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return -1;
        if (hi < 0) {
            hi = d;
        } else {
            if (o >= cap) return -1;
            out[o++] = (uint8_t)(hi * 16 + d);
            hi = -1;
        }
    }
    if (hi >= 0) {
        if (o >= cap) return -1;
        out[o++] = (uint8_t)(hi * 16);
    }
    return (int)o;
}

/* Entries a central directory of cd_size bytes can possibly hold (each
 * record is at least 46 bytes): an EOCD claiming 65535 entries in a
 * small directory must not size an 11 MB allocation. */
static inline int picco_zip_cd_cap(int total, uint32_t cd_size)
{
    int possible = (int)(cd_size / 46u);
    if (possible < 1) possible = 1;
    return total < possible ? total : possible;
}
