/* Format-parse helpers: the one out-of-line copy each (reduction
 * step 2b; header inlines were compiled into picco_reader +
 * picco_formats, ext_folded_len into picco_archive too). Bodies
 * unchanged. Host test includes this file. */
#include "picco_formats_parse.h"

bool picco_fmt_image_decodable(const uint8_t *img, size_t len)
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
            int h = ((int)img[j + 4] << 8) | img[j + 5];
            int w = ((int)img[j + 6] << 8) | img[j + 7];
            /* Mirror the gray decoders' area cap at max downscale:
             * a plate too big to decode must not pass here, win
             * dedupe/cover scans, then OOM at render. */
            return precision == 8 && (comps == 1 || comps == 3) &&
                   w > 0 && h > 0 &&
                   picco_jpeg_gray_fits(w >> 3 ? w >> 3 : 1,
                                        h >> 3 ? h >> 3 : 1);
        }
        i = j + 1 + seg;
    }
    return false;
}

bool picco_ext_folded_len(const char *name, size_t len,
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
