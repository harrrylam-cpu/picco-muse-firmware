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
            else if (b[0] == '#' && picco_fmt_numeric_entity(b, elen, &cp)) {
                numeric = true;
            }
        }
        if (rep || numeric) {
            if (numeric) {
                /* UTF-8 encode in place: the entity text is always
                 * longer than its UTF-8 form, so w never passes r.
                 * Non-ASCII refs (caf&#233;.xhtml) name UTF-8 archive
                 * entries; leaving them literal lost the chapter. */
                if (cp < 0x80) {
                    s[w++] = (char)cp;
                } else if (cp < 0x800) {
                    s[w++] = (char)(0xC0 | (cp >> 6));
                    s[w++] = (char)(0x80 | (cp & 0x3F));
                } else if (cp < 0x10000) {
                    s[w++] = (char)(0xE0 | (cp >> 12));
                    s[w++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                    s[w++] = (char)(0x80 | (cp & 0x3F));
                } else {
                    s[w++] = (char)(0xF0 | (cp >> 18));
                    s[w++] = (char)(0x80 | ((cp >> 12) & 0x3F));
                    s[w++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                    s[w++] = (char)(0x80 | (cp & 0x3F));
                }
            } else {
                s[w++] = rep;
            }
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

/* Length of the next segment when decoding a long hex string in
 * pieces: the largest prefix of at most `max` chars (extended past
 * `max` only through whitespace) holding an even number of hex
 * digits, so no segment ends mid-byte. Splitting at a fixed char
 * count instead padded a trailing nibble whenever whitespace made
 * the digit count odd, shifting every following byte pair and
 * garbling the rest of the string. A remainder with no even split
 * (the final odd digit) is returned whole for spec padding. */
static inline size_t picco_pdf_hex_segment_len(const char *s, size_t len,
                                               size_t max)
{
    if (!s || len <= max) return len;
    size_t digits = 0, best = 0;
    for (size_t i = 0; i < len; ++i) {
        char c = s[i];
        bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                   (c >= 'A' && c <= 'F');
        if (hex) {
            if (digits >= 2 * max) break;   /* byte cap for the piece */
            digits++;
        }
        if (digits > 0 && digits % 2 == 0) best = i + 1;
        if (i + 1 >= max && best) break;
    }
    return best ? best : len;
}

/* A well-formed entity body (between '&' and ';'): a name, or '#' plus
 * digits/hex. Plain text like "Tom & Jerry; ..." contains a ';' soon
 * after the '&', and treating "& Jerry;" as an entity ate the word. */
static inline bool picco_fmt_entity_body_ok(const char *body, size_t len)
{
    if (!body || len < 1 || len > 21) return false;   /* &NegativeVeryThinSpace; */
    if (body[0] == '#') {
        if (len < 2) return false;
        for (size_t i = 1; i < len; ++i) {
            char c = body[i];
            bool alnum = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                         (c >= 'A' && c <= 'Z');
            if (!alnum) return false;
        }
        return true;
    }
    for (size_t i = 0; i < len; ++i) {
        char c = body[i];
        bool alnum = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                     (c >= 'A' && c <= 'Z');
        if (!alnum) return false;
    }
    return true;
}

/* ZIP entry names use '/' by spec, but Windows-made CBZ/EPUB files
 * often carry '\' separators (and some tools prefix "./"): without
 * normalizing, chapter folders vanish and EPUB lookups miss. Also
 * collapses repeated separators. In place; returns the new length. */
static inline size_t picco_zip_name_normalize(char *name)
{
    if (!name) return 0;
    size_t r = 0, w = 0;
    while (name[r] == '/' || name[r] == '\\' ||
           (name[r] == '.' && (name[r + 1] == '/' || name[r + 1] == '\\')))
        r += name[r] == '.' ? 2 : 1;
    bool slash = false;
    while (name[r]) {
        if (slash && name[r] == '.' &&
            (name[r + 1] == '/' || name[r + 1] == '\\')) {
            r += 2;   /* "a/./b" is "a/b"; ".hidden" is a real name */
            continue;
        }
        char c = name[r] == '\\' ? '/' : name[r];
        r++;
        if (c == '/') {
            if (slash) continue;
            slash = true;
        } else {
            slash = false;
        }
        name[w++] = c;
    }
    name[w] = '\0';
    return w;
}

/* An image the on-device decoders can actually open: PNG, or baseline
 * JPEG only (tjpgd rejects SOF1 extended-sequential too, verified in
 * its jd_prepare: claiming SOF1 decodable made a cover scan stop at
 * an SOF1 first page and negative-cache the book instead of falling
 * back to a baseline page behind it). Progressive JPEG (SOF2) is common in
 * scanlations and tjpgd cannot decode it; a CBZ cover scan that stops
 * at a progressive first page shows no cover even when page 2 is fine.
 * Walks JPEG header segments properly (no false markers in payloads). */
static inline bool picco_fmt_image_decodable(const uint8_t *img, size_t len)
{
    static const uint8_t PNG_SIG[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (!img) return false;
    if (len >= 33 && !memcmp(img, PNG_SIG, 8)) {
        if (memcmp(img + 12, "IHDR", 4) ||
            img[8] != 0 || img[9] != 0 || img[10] != 0 || img[11] != 13)
            return false;
        /* Mirror the PNG decoder's IHDR gate (picco_formats.c): a
         * colour first page with an invalid depth/colour-type or
         * absurd dimensions passed this sniff, won duplicate-page
         * dedupe over a decodable copy, then failed at render. */
        uint32_t w = ((uint32_t)img[16] << 24) | ((uint32_t)img[17] << 16) |
                     ((uint32_t)img[18] << 8) | img[19];
        uint32_t h = ((uint32_t)img[20] << 24) | ((uint32_t)img[21] << 16) |
                     ((uint32_t)img[22] << 8) | img[23];
        int depth = img[24], ctype = img[25];
        bool depth_ok = depth == 1 || depth == 2 || depth == 4 ||
                        depth == 8 || depth == 16;
        bool ctype_ok = ctype == 0 || ctype == 2 || ctype == 3 ||
                        ctype == 4 || ctype == 6;
        if (ctype != 0 && ctype != 3 && depth < 8) depth_ok = false;
        if (ctype == 3 && depth > 8) depth_ok = false;
        return w > 0 && w <= 16384 && h > 0 && h <= 16384 &&
               depth_ok && ctype_ok && img[26] == 0 && img[27] == 0 &&
               img[28] <= 1;
    }
    if (len < 4 || img[0] != 0xFF || img[1] != 0xD8) return false;
    size_t i = 2;
    while (i + 3 < len) {
        if (img[i] != 0xFF) return false;   /* segments are marker-led */
        size_t j = i + 1;
        while (j < len && img[j] == 0xFF) j++;   /* fill bytes */
        if (j >= len) return false;
        uint8_t m = img[j];
        if (m == 0xDA || m == 0xD9) return false;   /* scan/end before any frame */
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) { i = j + 1; continue; }
        if (j + 2 >= len) return false;
        size_t seg = ((size_t)img[j + 1] << 8) | img[j + 2];
        if (seg < 2) return false;
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            if (m != 0xC0) return false;   /* progressive/extended/etc */
            /* SOF0 payload: precision, height, width, components.
             * tjpgd is 8-bit, 1 or 3 components: 12-bit and CMYK/
             * YCCK colour covers prepare-fail at render, so they
             * must not pass here either. Segment must hold them. */
            if (seg < 8 || j + 1 + seg > len) return false;
            int precision = img[j + 3];
            int comps = img[j + 8];
            return precision == 8 && (comps == 1 || comps == 3);
        }
        i = j + 1 + seg;
    }
    return false;
}

/* A manga page's bytes decode on device, whatever the name claims:
 * PNG/baseline JPEG above, GIF via the Comics decoder (whole-entry
 * 1792 KiB render cap, PICCO_MANGA_GIF_MAX_BYTES, so len is the
 * full page), or an uncompressed BMP whose
 * header the BMP decoder accepts (mirrors picco_bmp_header_ok,
 * incl. one whole pixel row present). Duplicate-page dedupe used
 * only the JPEG/PNG sniff plus an inline GIF check, so a valid
 * 01.bmp beside a progressive 01.jpg counted undecodable, the
 * progressive copy was kept, and Harry placeholdered on a page
 * whose twin would have rendered. */
static inline bool picco_manga_bytes_decodable(const uint8_t *img,
                                               size_t len)
{
    if (!img) return false;
    if (picco_fmt_image_decodable(img, len)) return true;
    if (len >= 13 && len <= 1792u * 1024u &&
        !memcmp(img, "GIF8", 4) &&
        (img[4] == '7' || img[4] == '9') && img[5] == 'a')
        return true;
    if (len < 54 || img[0] != 'B' || img[1] != 'M') return false;
    uint32_t data_off = (uint32_t)img[10] | ((uint32_t)img[11] << 8) |
                        ((uint32_t)img[12] << 16) |
                        ((uint32_t)img[13] << 24);
    uint32_t dib = (uint32_t)img[14] | ((uint32_t)img[15] << 8) |
                   ((uint32_t)img[16] << 16) | ((uint32_t)img[17] << 24);
    int32_t w = (int32_t)((uint32_t)img[18] | ((uint32_t)img[19] << 8) |
                          ((uint32_t)img[20] << 16) |
                          ((uint32_t)img[21] << 24));
    int32_t h = (int32_t)((uint32_t)img[22] | ((uint32_t)img[23] << 8) |
                          ((uint32_t)img[24] << 16) |
                          ((uint32_t)img[25] << 24));
    int planes = img[26] | (img[27] << 8);
    int bpp = img[28] | (img[29] << 8);
    uint32_t compression = (uint32_t)img[30] | ((uint32_t)img[31] << 8) |
                           ((uint32_t)img[32] << 16) |
                           ((uint32_t)img[33] << 24);
    int32_t ah = (h == INT32_MIN) ? 0 : (h < 0 ? -h : h);
    if (w <= 0 || w > 8192 || ah <= 0 || ah > 16384) return false;
    if (planes != 1) return false;
    /* Mirror picco_bmp_header_ok: 16bpp RGB555/BI_BITFIELDS and
     * 32bpp BI_BITFIELDS decode via generic masks. */
    bool direct = (bpp == 16 && (compression == 0 || compression == 3)) ||
                  (bpp == 32 && compression == 3);
    bool plain = compression == 0 &&
                 (bpp == 1 || bpp == 4 || bpp == 8 || bpp == 24 ||
                  bpp == 32);
    if (!direct && !plain) return false;
    if (dib < 40 || data_off < 14u || dib > data_off - 14u)
        return false;   /* 14 + dib wraps for dib near 2^32 */
    if (compression == 3) {
        if (data_off < 66 || len < 66) return false;
        uint32_t m[3];
        for (int i = 0; i < 3; i++)
            m[i] = (uint32_t)img[54 + i * 4] |
                   ((uint32_t)img[55 + i * 4] << 8) |
                   ((uint32_t)img[56 + i * 4] << 16) |
                   ((uint32_t)img[57 + i * 4] << 24);
        uint32_t limit = bpp == 16 ? 0xFFFFu : 0xFFFFFFFFu;
        if (!m[0] || !m[1] || !m[2] || (m[0] & m[1]) || (m[0] & m[2]) ||
            (m[1] & m[2]) || ((m[0] | m[1] | m[2]) & ~limit))
            return false;
    }
    int64_t stride = (((int64_t)w * bpp + 31) / 32) * 4;
    return (int64_t)data_off + stride <= (int64_t)len;
}

/* Same page twice under two extensions: sync conversion renames a
 * progressive 01.jpg to 01.png, but manga is never mirror-deleted,
 * so the stale original stays beside the converted copy and Harry
 * hit both placeholders back to back (pg 89 01.jpg, pg 90 01.png,
 * 2026-12-20). Same directory and stem, different extension. */
static inline bool picco_manga_same_stem(const char *a, const char *b)
{
    if (!a || !b) return false;
    const char *da = NULL, *db = NULL;
    for (const char *p = a; *p; p++)
        if (*p == '.') da = p;
    for (const char *p = b; *p; p++)
        if (*p == '.') db = p;
    if (!da || !db || da == a || db == b) return false;
    /* The dot must be in the basename, not a parent folder. */
    for (const char *p = da; *p; p++)
        if (*p == '/') return false;
    for (const char *p = db; *p; p++)
        if (*p == '/') return false;
    size_t la = (size_t)(da - a), lb = (size_t)(db - b);
    if (la != lb) return false;
    /* Directory prefix exact (ch1 vs CH1 are distinct chapters),
     * basename stem case-insensitive: Page01.jpg beside the
     * converted page01.png is still one page. */
    const char *ba = a, *bb = b;
    for (const char *p = a; p < da; p++)
        if (*p == '/') ba = p + 1;
    for (const char *p = b; p < db; p++)
        if (*p == '/') bb = p + 1;
    if ((size_t)(ba - a) != (size_t)(bb - b) ||
        memcmp(a, b, (size_t)(ba - a)) != 0)
        return false;
    for (size_t i = 0; i < (size_t)(da - ba); i++) {
        char ca = ba[i], cb = bb[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    /* Extensions must actually differ (case-insensitively). */
    const char *ea = da + 1, *eb = db + 1;
    while (*ea && *eb) {
        char ca = *ea, cb = *eb;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return true;
        ea++; eb++;
    }
    return *ea != *eb;
}

/* CBZ grouping for the same dedupe: an archive, unlike a folder,
 * can hold the exact same entry name twice (re-zipped chapter, a
 * fixed page appended without removing the corrupt original) or
 * case variants side by side (02.JPG beside 02.jpg). Same-stem
 * alone requires differing extensions, so both copies survived as
 * two pages back to back, inflating the count and shifting resume.
 * Exact name equality is the same page slot; case variants count
 * only within the same directory (exact), so chapters whose
 * folders differ only by case are not merged. */
static inline bool picco_cbz_same_page(const char *a, const char *b)
{
    if (!a || !b || !a[0] || !b[0]) return false;
    if (picco_manga_same_stem(a, b)) return true;
    const char *ba = a, *bb = b;
    for (const char *p = a; *p; p++)
        if (*p == '/') ba = p + 1;
    for (const char *p = b; *p; p++)
        if (*p == '/') bb = p + 1;
    if ((size_t)(ba - a) != (size_t)(bb - b) ||
        memcmp(a, b, (size_t)(ba - a)) != 0)
        return false;
    while (*ba && *bb) {
        char ca = *ba, cb = *bb;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
        ba++; bb++;
    }
    return *ba == *bb;
}

/* Shelf page counting must mirror the reader's same-stem dedupe or
 * the denominator lies: a stale 01.jpg beside converted 01.png is
 * one page in the reader, so counting both inflated in-progress
 * rows and flipped a finished chapter back to in-progress (actual
 * > .mread total) once its folder was touched. seen is a flat
 * cap x stride buffer of counted page paths; returns true when
 * path is a new page (and records it while room remains). Past
 * cap, pages count unrecorded -- the old overcount, bounded to
 * chapters larger than the seen set. */
static inline bool picco_manga_page_count_new(char *seen, size_t stride,
                                              int *n_seen, int cap,
                                              const char *path)
{
    if (!path || !path[0]) return false;
    if (seen && n_seen && stride > 0) {
        for (int i = 0; i < *n_seen; i++)
            if (picco_manga_same_stem(seen + (size_t)i * stride, path))
                return false;
        if (*n_seen >= 0 && *n_seen < cap && strlen(path) < stride) {
            /* Bounded memcpy, not strcpy: fortify's object-size check
             * on the offset slot aborted the host test even though
             * strlen < stride and n_seen < cap already bound it. */
            memcpy(seen + (size_t)(*n_seen) * stride, path,
                   strlen(path) + 1);
            (*n_seen)++;
        }
    }
    return true;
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

/* Multi-disk archives: every offset in the file is relative to its
 * own disk, so a split CBZ/EPUB parsed as one file extracts bytes
 * from the wrong places. Reject at the EOCD instead. */
static inline bool picco_zip_eocd_ok(unsigned disk, unsigned cd_disk,
                                     unsigned entries_disk, unsigned total)
{
    return disk == 0 && cd_disk == 0 && entries_disk == total && total > 0;
}

/* Prepended data (self-extracting stub, concatenated file): the EOCD
 * offsets still count from the original zip start, so everything is
 * shifted by eocd_abs - cd_size - cd_off. False when the directory
 * would overlap the EOCD itself (corrupt, not prepended). The caller
 * still verifies the central-directory signature at the shifted
 * offset before trusting the shift (a ZIP64 locator legitimately
 * sits between directory and EOCD and must not become a shift). */
static inline bool picco_zip_shift(uint64_t eocd_abs, uint32_t cd_off,
                                   uint32_t cd_size, uint64_t *shift)
{
    if (!shift || (uint64_t)cd_off + cd_size > eocd_abs) return false;
    *shift = eocd_abs - cd_size - cd_off;
    return true;
}

/* Entry names with embedded NUL/control bytes: the stored C string
 * truncates at the NUL, so "a\0b.jpg" would pose as "a" in lookups
 * and page lists. Such names are unmatchable, like over-long ones. */
static inline bool picco_zip_name_ok(const char *name, size_t len)
{
    if (!name) return false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7F) return false;
    }
    return true;
}

/* Pick one EPUB srcset candidate from v[0..len): the smallest
 * width descriptor covering target_w (the picture page width),
 * else the largest below it, else the first candidate.
 * First-candidate-only took the smallest of a conventional
 * ascending srcset (240w stretched over the 460px picture
 * width) and split comma-bearing filenames at the comma, losing
 * the picture to its alt text. Candidates are whitespace tokens,
 * never comma-split: commas inside a filename survive, only a
 * trailing separator comma is stripped. A candidate whose path
 * cannot fit cap whole is skipped. The caller unescapes the
 * copied path (the value range is not copied whole, so a long
 * multi-candidate srcset no longer fails a fixed copy buffer). */
static inline bool picco_fmt_srcset_pick(const char *v, size_t len,
                                         int target_w,
                                         char *out, size_t cap)
{
    if (!v || !out || cap == 0) return false;
    const char *e = v + len;
    const char *first_s = NULL, *first_e = NULL;
    const char *ge_s = NULL, *ge_e = NULL;   /* smallest >= target */
    const char *lt_s = NULL, *lt_e = NULL;   /* largest < target */
    long ge_w = 0, lt_w = 0;
    const char *p = v;
    while (p < e) {
        while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' ||
                         *p == '\r' || *p == '\f' || *p == ','))
            p++;
        if (p >= e) break;
        const char *us = p;
        while (p < e && *p != ' ' && *p != '\t' && *p != '\n' &&
               *p != '\r' && *p != '\f')
            p++;
        const char *ue = p;
        long width = 0;
        if (ue > us && ue[-1] == ',') {
            ue--;   /* separator comma, no descriptor */
            while (ue > us && ue[-1] == ',') ue--;
        } else {
            const char *q = p;
            while (q < e && (*q == ' ' || *q == '\t' || *q == '\n' ||
                             *q == '\r' || *q == '\f'))
                q++;
            const char *ts = q;
            while (q < e && *q != ' ' && *q != '\t' && *q != '\n' &&
                   *q != '\r' && *q != '\f')
                q++;
            const char *te = q;
            if (te > ts && te[-1] == ',') te--;
            /* Descriptor token: Nw (width), Nx / Nh accepted as a
             * descriptor with no width. Anything else is the next
             * candidate's path (missing comma), not consumed. */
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
            } else if (digits && d < te && d + 1 == te && *d == 'x') {
                desc = true;
            }
            if (desc) p = q;
        }
        if (ue == us || (size_t)(ue - us) >= cap) continue;
        if (!first_s) { first_s = us; first_e = ue; }
        if (width > 0 && width >= target_w &&
            (!ge_s || width < ge_w)) {
            ge_w = width; ge_s = us; ge_e = ue;
        } else if (width > 0 && width < target_w && width > lt_w) {
            lt_w = width; lt_s = us; lt_e = ue;
        }
    }
    const char *s = ge_s ? ge_s : lt_s ? lt_s : first_s;
    const char *se = ge_s ? ge_e : lt_s ? lt_e : first_e;
    if (!s) return false;
    memcpy(out, s, (size_t)(se - s));
    out[se - s] = '\0';
    return true;
}

/* Tags whose boundaries separate text when an EPUB chapter is
 * converted. Minified chapters put no whitespace between tags, so
 * a missing entry runs words together ("AlphaEndsBetaStarts" from
 * <article>/<aside>, "TermOneDefinitionOne" from <dt>/<dd>).
 * Inline tags stay out: <em>word</em>s must not split. */
static inline bool picco_fmt_is_block_tag(const char *name)
{
    static const char *blocks[] = {
        "p", "div", "br", "hr", "h1", "h2", "h3", "h4", "h5", "h6",
        "li", "ul", "ol", "tr", "td", "th", "table", "blockquote",
        "section", "header", "footer", "figure", "figcaption", "title",
        "article", "aside", "main", "nav", "address", "dl", "dt", "dd",
        "details", "summary", "caption", "menu", "fieldset", "legend",
        "form", "hgroup", "search", "dialog", "thead", "tbody", "tfoot",
        /* Legacy block elements older EPUBs still carry: a minified
         * "...ends<center>* * *</center>Next..." scene break, a
         * <dir> list, or <listing>/<xmp> verse glued to its
         * neighbours without these. */
        "center", "dir", "listing", "xmp",
        /* Inline SVG: <title> above already separated, but <desc>
         * and chart-label <text> elements glued together in
         * minified chapters ("Sales20242025"), and the <svg>
         * container glued to the paragraphs around it. <tspan>
         * stays inline: it styles runs inside one <text> label. */
        "svg", "desc", "text",
        /* Replaced/media containers and form controls in EPUB3
         * interactive chapters: their fallback or option text is
         * book text, but minified markup glued it to neighbours
         * ("AlphaBeta" from two <option>s, audio/video/canvas/
         * object/iframe fallback run into the next paragraph).
         * <math> stays inline on purpose: inline formulae must
         * not break the sentence around them. */
        "audio", "video", "canvas", "object", "iframe", "picture",
        "select", "option", "optgroup", "textarea",
        /* The rest of the interactive controls, plus <noscript>
         * fallback (this reader runs no script, so it is the book
         * text): minified quiz chapters glued choices together
         * ("Choice AChoice B" from two <label>s, button/output/
         * progress/meter text run into the next paragraph). */
        "button", "label", "output", "progress", "meter", "noscript",
    };
    if (!name || !name[0]) return false;
    for (size_t i = 0; i < sizeof(blocks) / sizeof(blocks[0]); i++) {
        const char *a = name, *b = blocks[i];
        while (*a && *b) {
            char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a - 'A' + 'a') : *a;
            if (ca != *b) break;
            a++;
            b++;
        }
        if (!*a && !*b) return true;
    }
    return false;
}

/* Annotation tags whose content duplicates the rendered text:
 * ruby <rt>/<rtc> hold the reading rendered above the base, <rp>
 * the fallback parens for renderers without ruby, and MathML
 * <annotation>/<annotation-xml> carry a second copy of the formula
 * (usually TeX source) beside the <semantics> presentation markup.
 * Flattened into the text stream they interleave/duplicate, so the
 * converter skips their content like a hidden element and keeps
 * only the base/formula. */
static inline bool picco_fmt_is_annotation_tag(const char *name)
{
    if (!name) return false;
    static const char *tags[] = {
        "rt", "rp", "rtc", "annotation", "annotation-xml",
    };
    for (size_t t = 0; t < sizeof(tags) / sizeof(tags[0]); t++) {
        const char *a = name, *b = tags[t];
        while (*a && *b) {
            char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a - 'A' + 'a') : *a;
            if (ca != *b) break;
            a++;
            b++;
        }
        if (!*a && !*b) return true;
    }
    return false;
}

/* Newlines a block tag wants, given how many were just written.
 * Older/Gutenberg-style EPUBs break paragraphs and scenes with
 * <br><br> instead of <p>: each <br> adds one newline, capped at a
 * blank line, or the break collapses to a single line. <hr> is a
 * scene break outright; closing </p>/</hN> ends a paragraph. The
 * caller only tops up, so returning less than current is a no-op. */
static inline int picco_fmt_block_newlines(const char *name, bool closing,
                                           int current)
{
    if (!name) return 1;
    char n[4];
    size_t i = 0;
    for (; name[i] && i < sizeof(n) - 1; i++) {
        char c = name[i];
        n[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    n[i] = '\0';
    if (name[i]) return 1;   /* longer than any tag handled here */
    if (!strcmp(n, "br")) return current >= 2 ? 2 : current + 1;
    if (!strcmp(n, "hr")) return 2;
    if (closing && (!strcmp(n, "p") ||
                    (n[0] == 'h' && n[1] >= '1' && n[1] <= '6' && !n[2])))
        return 2;
    return 1;
}

/* Folded extension of a basename (".jpg", lowercased) into ext[cap],
 * fullwidth ASCII folded like picco_natural.h folds page names:
 * Japanese-release packs name pages "００１．ｊｐｇ", and the
 * ASCII-only predicates dropped those pages from the scan/CBZ
 * entirely -- a chapter could mark itself finished with them never
 * seen, and an all-fullwidth chapter scanned to zero pages. Mixed
 * forms ("001．jpg", "001.ｊｐｇ") fold too. The dot must sit in
 * the basename with a stem before it; an extension longer than
 * cap-1 (or trailing junk after it) is no match, never truncated
 * into one. Trailing dots are ignored ("novel.epub." is still an
 * EPUB; Drive/Linux keep the dot Windows would strip, and without
 * this it raw-loaded as garbage). */
/* Length-bounded core: a raw central-directory name is not
 * NUL-terminated, and a blanked entry's page-ness must be judged
 * from its raw bytes before the name is dropped. */
static inline bool picco_ext_folded_len(const char *name, size_t len,
                                        char *ext, size_t cap)
{
    if (!name || !ext || cap < 3) return false;
    size_t base = 0;
    for (size_t i = 0; i < len; i++)
        if (name[i] == '/') base = i + 1;
    while (len > base) {
        const unsigned char *p = (const unsigned char *)name;
        if (p[len - 1] == '.') { len--; continue; }
        if (len - base >= 3 && p[len - 3] == 0xEF && p[len - 2] == 0xBC &&
            p[len - 1] == 0x8E) { len -= 3; continue; }   /* U+FF0E */
        break;
    }
    size_t stem = 0;      /* decoded chars before the current dot */
    size_t stem_at_dot = 0;
    size_t el = 0;        /* folded chars from the dot, 0 = no dot yet */
    bool overflow = false;
    for (size_t i = base; i < len; ) {
        const unsigned char *p = (const unsigned char *)name + i;
        int c = *p, w = 1;
        if (c == 0xEF && i + 2 < len && p[1] == 0xBC &&
            p[2] >= 0x81 && p[2] <= 0xBF) {
            c = 0x21 + (p[2] - 0x81);   /* U+FF01-FF3F */
            w = 3;
        } else if (c == 0xEF && i + 2 < len && p[1] == 0xBD &&
                   p[2] >= 0x80 && p[2] <= 0x9E) {
            c = 0x60 + (p[2] - 0x80);   /* U+FF40-FF5E */
            w = 3;
        }
        i += (size_t)w;
        if (c == '.') {
            stem += el;   /* chars before this dot, prior ext included */
            stem_at_dot = stem;
            el = 0;
            overflow = false;
        }
        if (el == 0 && c != '.') { stem++; continue; }
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (el + 1 < cap) ext[el] = (char)c;
        else overflow = true;
        el++;
    }
    if (overflow || el < 2 || el >= cap || stem_at_dot == 0)
        return false;   /* no dot, bare dot, or dotfile stem */
    ext[el] = '\0';
    return ext[0] == '.';
}

static inline bool picco_ext_folded(const char *name, char *ext,
                                    size_t cap)
{
    if (!name) return false;
    return picco_ext_folded_len(name, strlen(name), ext, cap);
}

/* The one manga page-extension set, shared by the folder scan,
 * the chapter page count behind read-state growth protection,
 * the subdir-mtime gate, and CBZ entries. The sites used to keep
 * their own lists and disagreed: the count knew only
 * jpg/jpeg/png/bmp/raw, so a finished chapter that gained
 * webp/gif/avif/tif/heic pages still counted unchanged, stayed
 * in the Read lane, and Delete-all-read could take pages never
 * seen. Unrenderable formats count as pages on purpose: counted
 * but unshowable sets truncated instead of marking finished. */
static inline bool picco_manga_page_ext_len(const char *name, size_t len)
{
    char ext[6];
    if (!picco_ext_folded_len(name, len, ext, sizeof(ext))) return false;
    static const char *exts[] = {".jpg", ".jpeg", ".jfif", ".jpe",
                                 ".png", ".bmp", ".raw",
                                 ".webp", ".avif", ".gif", ".tif", ".tiff",
                                 ".heic", ".heif", ".jxl"};
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++)
        if (!strcmp(ext, exts[i])) return true;
    return false;
}

static inline bool picco_manga_page_ext(const char *name)
{
    if (!name) return false;
    return picco_manga_page_ext_len(name, strlen(name));
}

/* A CBZ entry that is a page: the shared set above, plus CBZ
 * housekeeping (resource forks, hidden entries). Counting only
 * the renderable exts here silently dropped gif/avif/heic
 * pages, so the last kept page marked the chapter finished and
 * Delete-all-read could take pages never seen; counted but
 * unrenderable pages set truncated via picco_cbz_page_renderable. */
/* Length-bounded twin for raw central-directory names: an entry
 * blanked at zip-open (path >= 256 chars, control bytes, multi-disk,
 * unresolved ZIP64 sentinel) never reaches the CBZ page list, so
 * its page-ness is judged here, from the raw bytes, and reported
 * as truncated instead of silently finishing over an unseen page. */
static inline bool picco_cbz_is_image_name_len(const char *name,
                                               size_t len)
{
    if (!name || len == 0) return false;
    for (size_t i = 0; i + 8 <= len; i++)
        if (!memcmp(name + i, "__MACOSX", 8)) return false;
    size_t base = 0;
    for (size_t i = 0; i < len; i++)
        if (name[i] == '/') base = i + 1;
    if (base >= len || name[base] == '.') return false;   /* hidden */
    return picco_manga_page_ext_len(name + base, len - base);
}

static inline bool picco_cbz_is_image_name(const char *name)
{
    if (!name) return false;
    return picco_cbz_is_image_name_len(name, strlen(name));
}

/* CBZ pages kept, mirroring the manga-folder cap: the first 1024 in
 * natural order stay readable, the rest are reported truncated
 * instead of sizing unbounded page tables / counts. */
#define PICCO_CBZ_MAX_PAGES 1024
static inline int picco_cbz_cap_count(int count, bool *truncated)
{
    if (truncated) *truncated = count > PICCO_CBZ_MAX_PAGES;
    if (count < 0) return 0;
    return count > PICCO_CBZ_MAX_PAGES ? PICCO_CBZ_MAX_PAGES : count;
}


/* Whole-entry extract holds comp (+ out when deflating) at once in
 * PSRAM heap (~2.7 MB total, retained caches included): an entry
 * whose simultaneous buffers pass this can never extract, however
 * often the caller evicts and retries. Deterministic, not OOM. */
#define PICCO_ZIP_EXTRACT_FEASIBLE_BYTES (2u * 1024u * 1024u)
static inline bool picco_zip_extract_feasible(uint16_t method,
                                              uint32_t csize,
                                              uint32_t usize)
{
    uint64_t total = (uint64_t)csize + (method == 8 ? usize : 0);
    return total <= PICCO_ZIP_EXTRACT_FEASIBLE_BYTES;
}

/* Opening a zip holds the whole central directory plus the parsed
 * entry table at once (entry ~280 B): a directory whose pair passes
 * the same feasible cap can never open, however often the caller
 * evicts and retries or a cover scan re-probes it. Deterministic
 * refusal, not NO_MEM. The table alone also stays resident for the
 * session, so this bound is generous, not tight. */
static inline bool picco_zip_open_feasible(uint32_t cd_size, int total,
                                           uint32_t entry_bytes)
{
    if (total < 0) return false;
    uint64_t held = (uint64_t)cd_size + (uint64_t)(uint32_t)total * entry_bytes;
    return held <= PICCO_ZIP_EXTRACT_FEASIBLE_BYTES;
}

/* PDF conversion holds the whole file in PSRAM beside a growing
 * inflate buffer: a file past the same feasible cap can never
 * convert, however often the caller evicts and retries.
 * Deterministic refusal, not NO_MEM. */
static inline bool picco_pdf_feasible(uint32_t size)
{
    return size > 0 && size <= PICCO_ZIP_EXTRACT_FEASIBLE_BYTES;
}

/* Standalone/dir cover extraction holds the whole image file in
 * PSRAM before decode, same heap as EPUB/CBZ cover extract: a
 * cover past the feasible cap can never load, so it must refuse
 * deterministically (next candidate / negative cache), not OOM. */
#define PICCO_COVER_FILE_MAX_BYTES PICCO_ZIP_EXTRACT_FEASIBLE_BYTES
static inline bool picco_cover_file_feasible(uint32_t size)
{
    return size > 0 && size <= PICCO_COVER_FILE_MAX_BYTES;
}

/* A kept CBZ page can actually show: JPEG/PNG/GIF/BMP (GIF via the
 * Comics LZW decoder, capped at 1792 KiB whole-entry; BMP decoded from
 * the extracted entry like a folder BMP, 54-byte header minimum;
 * WebP entries are listed but refused at render)
 * in an entry picco_zip_extract will serve (stored/deflate, not
 * encrypted, sizes within PICCO_ZIP_MAX_ENTRY_BYTES, stored sizes
 * agreeing, non-empty). A chapter holding a page that fails this has
 * unseen pages, so it must report truncated like the folder path
 * does for unrenderable images — otherwise its last kept page marks
 * it finished and Delete-all-read takes pages never seen. */
static inline bool picco_cbz_page_renderable(const char *name, uint16_t method,
                                             uint16_t flags, uint32_t csize,
                                             uint32_t usize)
{
    char ext[6];
    if (!picco_ext_folded(name, ext, sizeof(ext))) return false;
    bool gif = !strcmp(ext, ".gif");
    bool bmp = !strcmp(ext, ".bmp");
    if (!gif && !bmp && strcmp(ext, ".jpg") && strcmp(ext, ".jpeg") &&
        strcmp(ext, ".jfif") && strcmp(ext, ".jpe") && strcmp(ext, ".png"))
        return false;
    if (bmp && usize < 54) return false;   /* header read whole */
    if (method != 0 && method != 8) return false;
    if (flags & 0x1) return false;   /* encrypted */
    if (usize == 0 || csize == 0) return false;
    if (usize > 8u * 1024u * 1024u || csize > 8u * 1024u * 1024u) return false;
    if (!picco_zip_extract_feasible(method, csize, usize)) return false;
    if (gif && usize > 1792u * 1024u) return false;   /* feasible GIF cap */
    if (method == 0 && csize != usize) return false;
    return true;
}

/* Folder twin of picco_cbz_page_renderable: a loose page file the
 * decoder deterministically refuses from name+size alone — empty or
 * sub-header files an interrupted sync leaves behind, JPEGs over the
 * 8 MiB whole-file cap, BMPs under the 54-byte header read whole,
 * PNGs under the 33-byte signature+IHDR (streamed, so no size cap),
 * raw pages under one 480-byte row. A chapter holding one has unseen
 * pages and must report truncated, or its last kept page marks it
 * finished and Delete-all-read takes pages never seen. */
static inline bool picco_folder_page_renderable(const char *name,
                                                uint64_t size)
{
    char ext[6];
    if (!picco_ext_folded(name, ext, sizeof(ext))) return false;
    if (!strcmp(ext, ".jpg") || !strcmp(ext, ".jpeg") ||
        !strcmp(ext, ".jfif") || !strcmp(ext, ".jpe"))
        return size >= 3 && size <= 8u * 1024u * 1024u;
    if (!strcmp(ext, ".png")) return size >= 33;
    if (!strcmp(ext, ".bmp")) return size >= 54;
    if (!strcmp(ext, ".gif"))
        return size >= 14 && size <= 1792u * 1024u;   /* header+LSD, feasible cap */
    if (!strcmp(ext, ".raw")) return size >= 480;
    return false;
}

/* Kept-page unseen check, run AFTER same-stem dedupe: a stale
 * unrenderable duplicate (0-byte 01.jpg beside the converted 01.png
 * sync left behind) is dropped by dedupe and must not leave the
 * chapter truncated forever — it would never mark itself finished.
 * Only pages still kept after dedupe count as unseen. The accessor
 * yields kept page i's name+size, so the reader's item array and a
 * host test's plain arrays share this loop. */
typedef void (*picco_manga_page_fn)(void *ctx, int i,
                                    const char **name, uint64_t *size);
static inline bool picco_manga_kept_unseen(void *ctx, int n,
                                           picco_manga_page_fn page)
{
    if (!page || n <= 0) return false;
    for (int i = 0; i < n; i++) {
        const char *name = NULL;
        uint64_t size = 0;
        page(ctx, i, &name, &size);
        if (!picco_folder_page_renderable(name, size)) return true;
    }
    return false;
}

/* A .cbz/.zip skipped by the folder scan holds pages the scan never
 * showed: a chapter folder with loose pages plus a nested archive
 * (the Gantz E shape) must report truncated, or its last loose page
 * marks it finished and Delete-all-read takes the archive unseen.
 * Exception: at a loose-pages unit's root the archive is a sibling
 * chapter with its own row (like the subfolders that scan skips
 * there), so it must not block the loose unit finishing. */
static inline bool picco_manga_archive_unseen(const char *name,
                                              bool sibling_chapter)
{
    if (sibling_chapter) return false;
    char ext[5];
    if (!picco_ext_folded(name, ext, sizeof(ext))) return false;
    return !strcmp(ext, ".cbz") || !strcmp(ext, ".zip");
}

/* A scan entry the folder scan had to skip (path too long to hold,
 * stat failed): unseen when it is a page image, a nested archive,
 * or a subfolder — a skipped subfolder's pages never listed, so
 * the chapter must not mark finished over them. Exception mirrors
 * the archive one: at a loose-pages unit's root a subfolder (or
 * archive) is a sibling chapter with its own row. Non-page files
 * (ComicInfo.xml etc.) never truncate. */
static inline bool picco_manga_skipped_unseen(const char *name, bool is_dir,
                                              bool sibling_chapter)
{
    if (is_dir) return !sibling_chapter;
    return picco_manga_page_ext(name) ||
           picco_manga_archive_unseen(name, sibling_chapter);
}

/* The shelf lists any non-junk extension (picco_lib_listable is a
 * deny-list), but the text reader only converts EPUB/PDF and
 * raw-loads plain text. Everything else with an extension --
 * MOBI/AZW/FB2/CBR, DOCX, RAR/7Z, audiobooks, HTML -- must refuse
 * instead of falling through to the raw-text load, which rendered
 * binary garbage and could page to its end and mark the book
 * finished for Delete-all-read. Allowlist, so the next unknown
 * binary format is refused too; files stay listed so Harry sees
 * them. Extensionless (and dotfile / all-digit suffix like
 * "Vol.01") names keep the raw load: no format signal to refuse
 * on. CBZ/ZIP refuse here too -- they open via the manga path,
 * never as text. Judge the folded extension only: an ASCII-dot
 * pre-check let "novel．mobi" (fullwidth dot, which the EPUB
 * detector folds) and "novel.mobi." (trailing dot) slip past
 * into the raw load. */
static inline bool picco_book_unsupported_ext(const char *name)
{
    if (!name) return false;
    char ext[16];
    if (picco_ext_folded(name, ext, sizeof(ext))) {
        bool digits = true;
        for (const char *p = ext + 1; *p; p++)
            if (*p < '0' || *p > '9') digits = false;
        if (digits) return false;
        return strcmp(ext, ".epub") && strcmp(ext, ".pdf") &&
               strcmp(ext, ".txt") && strcmp(ext, ".md") &&
               strcmp(ext, ".markdown") && strcmp(ext, ".text") &&
               strcmp(ext, ".log");
    }
    /* No folded extension: extensionless/dotfile/bare-dot names
     * keep the raw load, but a real suffix too long to fold is an
     * unknown format and refuses. A dot (ASCII or fullwidth) in
     * the basename with a stem before it and a non-dot suffix
     * after it is that case. */
    const unsigned char *base =
        (const unsigned char *)strrchr(name, '/');
    base = base ? base + 1 : (const unsigned char *)name;
    size_t len = strlen((const char *)base);
    while (len > 0) {
        if (base[len - 1] == '.') { len--; continue; }
        if (len >= 3 && base[len - 3] == 0xEF && base[len - 2] == 0xBC &&
            base[len - 1] == 0x8E) { len -= 3; continue; }
        break;
    }
    size_t dot_at = (size_t)-1, dot_end = 0;
    for (size_t i = 0; i < len; i++) {
        if (base[i] == '.') { dot_at = i; dot_end = i + 1; }
        else if (base[i] == 0xEF && i + 2 < len && base[i + 1] == 0xBC &&
                 base[i + 2] == 0x8E) { dot_at = i; dot_end = i + 3; i += 2; }
    }
    return dot_at != (size_t)-1 && dot_at > 0 && dot_end < len;
}

/* Cover negative cache (RAM, caller-owned slots): a book/chapter with
 * no decodable cover was rescanned on every grid revisit, sleep-cover
 * retry and chapter prefetch. Entries expire so a transient failure
 * (SD hiccup, pages synced into a subfolder whose parent stat did not
 * change) self-heals instead of hiding a cover forever. Key 0 is the
 * empty slot. All access is serialized by the cover mutex. */
typedef struct {
    uint32_t key;
    int64_t until_us;
} picco_cover_neg_t;

static inline uint32_t picco_cover_neg_key(uint32_t key)
{
    return key ? key : 1u;
}

static inline bool picco_cover_neg_hit(const picco_cover_neg_t *slots, int n,
                                       uint32_t key, int64_t now_us)
{
    if (!slots || n <= 0) return false;
    key = picco_cover_neg_key(key);
    for (int i = 0; i < n; i++)
        if (slots[i].key == key) return now_us < slots[i].until_us;
    return false;
}

static inline void picco_cover_neg_record(picco_cover_neg_t *slots, int n,
                                          uint32_t key, int64_t until_us)
{
    if (!slots || n <= 0) return;
    key = picco_cover_neg_key(key);
    int victim = -1;
    for (int i = 0; i < n; i++)
        if (slots[i].key == key) { victim = i; break; }
    if (victim < 0) {
        victim = 0;
        for (int i = 0; i < n; i++) {
            if (slots[i].key == 0) { victim = i; break; }
            if (slots[i].until_us < slots[victim].until_us) victim = i;
        }
    }
    slots[victim].key = key;
    slots[victim].until_us = until_us;
}

/* PDF text is partial when conversion aborted, any candidate
 * stream failed to inflate, or the file read came up short:
 * downstream must not present it as the whole book. */
static inline bool picco_pdf_text_partial(bool aborted,
                                          int failed_streams,
                                          bool short_read)
{
    return aborted || failed_streams > 0 || short_read;
}

/* Negative-cache only deterministic verdicts (no cover /
 * undecodable) from a source that stat'ed. OOM is transient:
 * recording it hid the cover for the whole TTL, and a blank
 * dither-OOM bitmap was cached persistently. */
static inline bool picco_cover_neg_should_record(bool oom, bool have_stat)
{
    return have_stat && !oom;
}

static inline void picco_cover_neg_clear(picco_cover_neg_t *slots, int n,
                                         uint32_t key)
{
    if (!slots || n <= 0) return;
    key = picco_cover_neg_key(key);
    for (int i = 0; i < n; i++)
        if (slots[i].key == key) slots[i].key = 0;
}

/* Local header vs central directory for one entry. Extract used the
 * central sizes/method at the local header's data offset without
 * checking they describe the same entry: a torn/tampered archive
 * served a different file's bytes under the requested name. With the
 * data-descriptor flag (bit 3) local crc/sizes may be zero; a
 * ZIP64 sentinel (0xFFFFFFFF) defers to the central values. A zero
 * crc on either side is "unknown" (some writers leave it), not a
 * mismatch. */
static inline bool picco_zip_local_ok(uint16_t c_method, uint32_t c_csize,
                                      uint32_t c_usize, uint32_t c_crc,
                                      uint16_t l_method, uint16_t l_flags,
                                      uint32_t l_csize, uint32_t l_usize,
                                      uint32_t l_crc)
{
    if (l_method != c_method) return false;
    if (l_flags & 0x1) return false;   /* encrypted local entry */
    bool descriptor = (l_flags & 0x8) != 0;
    if (!descriptor || l_csize) {
        if (l_csize != 0xFFFFFFFFu && l_csize != c_csize) return false;
    }
    if (!descriptor || l_usize) {
        if (l_usize != 0xFFFFFFFFu && l_usize != c_usize) return false;
    }
    if (l_crc && c_crc && l_crc != c_crc) return false;
    return true;
}

/* ZIP64 extra field (0x0001) in a central-directory record: the
 * 64-bit values appear, in order, only for fields whose 32/16-bit
 * central value is the sentinel (usize, csize, local-header offset,
 * disk). Writers that force ZIP64 (or stream entries past 2 GB)
 * leave sentinels in the central directory of an otherwise small
 * archive; ignoring the extra made every such entry look 4 GB and
 * unextractable. Values past 4 GB are returned as-is; the caller's
 * size caps reject them. False when a needed value is missing. */
static inline bool picco_zip64_extra(const uint8_t *extra, size_t elen,
                                     uint32_t *usize, uint32_t *csize,
                                     uint32_t *lh_off, uint16_t *disk)
{
    bool need_u = usize && *usize == 0xFFFFFFFFu;
    bool need_c = csize && *csize == 0xFFFFFFFFu;
    bool need_o = lh_off && *lh_off == 0xFFFFFFFFu;
    bool need_d = disk && *disk == 0xFFFFu;
    if (!need_u && !need_c && !need_o && !need_d) return true;
    if (!extra) return false;
    size_t pos = 0;
    while (pos + 4 <= elen) {
        unsigned tag = extra[pos] | (extra[pos + 1] << 8);
        size_t n = extra[pos + 2] | (extra[pos + 3] << 8);
        pos += 4;
        if (n > elen - pos) return false;
        if (tag == 0x0001) {
            size_t q = pos, end = pos + n;
            uint64_t v[3] = {0, 0, 0};
            bool *need[3] = {&need_u, &need_c, &need_o};
            for (int i = 0; i < 3; i++) {
                if (!*need[i]) continue;
                if (end - q < 8) return false;
                for (int k = 0; k < 8; k++)
                    v[i] |= (uint64_t)extra[q + k] << (8 * k);
                q += 8;
            }
            if (need_d && end - q < 4) return false;
            if (need_u) *usize = v[0] > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)v[0];
            if (need_c) *csize = v[1] > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)v[1];
            if (need_o) *lh_off = v[2] > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)v[2];
            if (need_d) {
                uint32_t dv = (uint32_t)extra[q] | ((uint32_t)extra[q + 1] << 8) |
                              ((uint32_t)extra[q + 2] << 16) |
                              ((uint32_t)extra[q + 3] << 24);
                *disk = dv > 0xFFFFu ? 0xFFFFu : (uint16_t)dv;
            }
            return true;
        }
        pos += n;
    }
    return false;
}

/* EXIF orientation (1-8) from a JPEG's APP1 segment, 1 when absent
 * or unparsable, 0 when the buffer ends before the walk settles it
 * (a segment reaching past the buffer, or no SOS seen yet): a head-
 * only caller must not read that 0 as "upright", because a camera
 * EXIF APP1 with thumbnail, or EXIF after a large ICC APP2, sits
 * past a 32 KB head and the page is stored sideways. Phone-photo
 * pages in a CBZ/folder carry orientation 6/8; tjpgd ignores EXIF,
 * so they showed rotated. Walks header segments like
 * picco_fmt_image_decodable. */
static inline int picco_jpeg_exif_orientation_head(const uint8_t *img,
                                                    size_t len)
{
    if (!img || len < 4 || img[0] != 0xFF || img[1] != 0xD8) return 1;
    size_t i = 2;
    while (i + 3 < len) {
        if (img[i] != 0xFF) return 1;
        size_t j = i + 1;
        while (j < len && img[j] == 0xFF) j++;
        if (j >= len) return 0;   /* marker cut off by the buffer */
        uint8_t m = img[j];
        if (m == 0xDA || m == 0xD9) return 1;   /* scan/end: no EXIF */
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) { i = j + 1; continue; }
        if (j + 2 >= len) return 0;   /* segment length cut off */
        size_t seg = ((size_t)img[j + 1] << 8) | img[j + 2];
        if (seg < 2) return 1;
        if (j + 1 + seg > len) return 0;   /* segment past the buffer */
        const uint8_t *d = img + j + 3;         /* segment payload */
        size_t dn = seg - 2;
        if (m == 0xE1 && dn >= 14 && !memcmp(d, "Exif\0\0", 6)) {
            const uint8_t *t = d + 6;
            size_t tn = dn - 6;
            bool le;
            if (tn >= 8 && t[0] == 'I' && t[1] == 'I') le = true;
            else if (tn >= 8 && t[0] == 'M' && t[1] == 'M') le = false;
            else return 1;
            #define EX16(p) (le ? ((unsigned)(p)[0] | ((unsigned)(p)[1] << 8)) \
                                : ((unsigned)(p)[1] | ((unsigned)(p)[0] << 8)))
            #define EX32(p) (le ? ((uint32_t)(p)[0] | ((uint32_t)(p)[1] << 8) | \
                                   ((uint32_t)(p)[2] << 16) | ((uint32_t)(p)[3] << 24)) \
                                : ((uint32_t)(p)[0] << 24 | ((uint32_t)(p)[1] << 16) | \
                                   ((uint32_t)(p)[2] << 8) | (uint32_t)(p)[3]))
            if (EX16(t + 2) != 42) return 1;
            size_t ifd = EX32(t + 4);
            /* Subtraction form: on the ESP32's 32-bit size_t an IFD
             * offset near 4 GB wrapped ifd + 2 past this guard and
             * the count read landed before the buffer. */
            if (ifd > tn || tn - ifd < 2) return 1;
            unsigned count = EX16(t + ifd);
            for (unsigned k = 0; k < count; k++) {
                size_t e = ifd + 2 + (size_t)k * 12;
                if (e + 12 > tn) return 1;
                if (EX16(t + e) != 0x0112) continue;   /* Orientation */
                if (EX16(t + e + 2) != 3 || EX32(t + e + 4) < 1) return 1;
                unsigned v = EX16(t + e + 8);
                return v >= 1 && v <= 8 ? (int)v : 1;
            }
            #undef EX16
            #undef EX32
            return 1;
        }
        i = j + 1 + seg;
    }
    return 0;   /* buffer ended before SOS: EXIF may still follow */
}

/* Whole-file form: an unsettled walk is just "no EXIF found". */
static inline int picco_jpeg_exif_orientation(const uint8_t *img, size_t len)
{
    int ori = picco_jpeg_exif_orientation_head(img, len);
    return ori > 0 ? ori : 1;
}

/* <pre> handling for html_to_text: verse, plays, letters and code in
 * EPUBs (Gutenberg poetry especially) carry their meaning in line
 * breaks and indentation, which the flowing-text whitespace collapse
 * destroys. Feed every text codepoint through here; outside <pre>
 * everything is an ordinary char. */
typedef struct {
    int depth;      /* nested <pre> count */
    int spaces;     /* current consecutive-space run (capped) */
    bool skip_lf;   /* swallow the LF of a CRLF (only LF, never a CR) */
    bool fresh;     /* first char after <pre> open: one markup newline */
} picco_fmt_pre_t;

typedef enum {
    PICCO_PRE_NONE,     /* drop (markup newline / CRLF second half) */
    PICCO_PRE_CHAR,     /* emit via the normal text path */
    PICCO_PRE_SPACES,   /* emit *nspaces literal spaces */
    PICCO_PRE_NEWLINE,  /* emit one forced line break */
} picco_fmt_pre_action_t;

#define PICCO_PRE_SPACE_CAP 16

static inline void picco_fmt_pre_open(picco_fmt_pre_t *s)
{
    s->depth++;
    s->spaces = 0;
    s->skip_lf = false;
    s->fresh = true;   /* "<pre>\n" is markup, not a leading blank line */
}

/* True when a <pre> was actually open (caller emits the block break). */
static inline bool picco_fmt_pre_close(picco_fmt_pre_t *s)
{
    if (s->depth <= 0) return false;
    s->depth--;
    s->spaces = 0;
    s->skip_lf = false;
    s->fresh = false;
    return true;
}

static inline picco_fmt_pre_action_t picco_fmt_pre_feed(picco_fmt_pre_t *s,
                                                        uint32_t cp, int *nspaces)
{
    *nspaces = 0;
    if (s->depth <= 0) return PICCO_PRE_CHAR;
    if (s->fresh) {
        s->fresh = false;
        if (cp == '\n') return PICCO_PRE_NONE;
        if (cp == '\r') { s->skip_lf = true; return PICCO_PRE_NONE; }
    } else if (s->skip_lf) {
        s->skip_lf = false;
        if (cp == '\n') return PICCO_PRE_NONE;
        /* A CR here is a new break (CR-only blank line), not the
         * second half of CRLF: fall through to the newline below. */
    }
    if (cp == '\r') {
        s->spaces = 0;
        s->skip_lf = true;   /* CRLF counts once */
        return PICCO_PRE_NEWLINE;
    }
    if (cp == '\n') {
        s->spaces = 0;
        return PICCO_PRE_NEWLINE;
    }
    if (cp == ' ' || cp == '\t' || cp == 0xA0) {
        int want = (cp == '\t') ? 4 : 1;
        int room = PICCO_PRE_SPACE_CAP - s->spaces;
        if (room < 0) room = 0;
        *nspaces = want < room ? want : room;
        s->spaces += *nspaces;
        return PICCO_PRE_SPACES;
    }
    s->spaces = 0;
    return PICCO_PRE_CHAR;
}
