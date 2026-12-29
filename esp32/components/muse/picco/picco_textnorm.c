/* See picco_textnorm.h. Pure C; host-tested. */
#include "picco_textnorm.h"

#include <string.h>

/* Windows-1252 0x80-0x9F as Unicode (0 = undefined slot). */
static const uint16_t k_cp1252[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
    0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178,
};

/* Codepoints the font chain can actually draw: the Montserrat
 * subset's real cmap (eink/fonts/montserrat.ttf — NOT the whole
 * 00A0-024F / 0400-04FF blocks the subsetter was asked for: it only
 * keeps glyphs the face has, so e.g. U+0180, U+0193 and U+0460 were
 * kept here and drew as tofu) plus the Unifont CJK ranges
 * (fonts/muse_font_cjk_16.c). Book punctuation the face now carries
 * (curly quotes, dashes, euro, arrows) is still normalized to ASCII
 * below; those glyphs serve titles/UI text that bypass this. */
static int renderable(uint32_t cp)
{
    static const uint16_t latin_cyrillic[][2] = {
        {0xA1, 0x17F}, {0x18F, 0x18F}, {0x192, 0x192}, {0x1A0, 0x1A1},
        {0x1AF, 0x1B0}, {0x1B7, 0x1B7}, {0x1C4, 0x1CE}, {0x1D3, 0x1D4},
        {0x1E4, 0x1EB}, {0x1EE, 0x1EF}, {0x1FA, 0x21B}, {0x21E, 0x21F},
        {0x22A, 0x22D}, {0x230, 0x233}, {0x237, 0x237},
        {0x400, 0x45F}, {0x462, 0x463}, {0x46A, 0x46B}, {0x472, 0x475},
        {0x48A, 0x4C4}, {0x4C6, 0x4FF},
    };
    if (cp >= 0x20 && cp < 0x7F) return 1;
    for (size_t i = 0; i < sizeof(latin_cyrillic) / sizeof(latin_cyrillic[0]); i++)
        if (cp >= latin_cyrillic[i][0] && cp <= latin_cyrillic[i][1]) return 1;
    if (cp == 0x2022) return 1;                                /* bullet */
    if (cp >= 0x1100 && cp <= 0x11FF) return 1;                /* Hangul Jamo */
    if (cp >= 0x3000 && cp <= 0x30FF) return 1;                /* CJK punct/kana (3000 mapped) */
    if (cp >= 0x3130 && cp <= 0x318F) return 1;                /* Hangul compat */
    if (cp >= 0x4E00 && cp <= 0x9FFF) return 1;                /* CJK unified */
    if (cp >= 0xAC00 && cp <= 0xD7AF) return 1;                /* Hangul syllables */
    if (cp >= 0xFF00 && cp <= 0xFFEF) return 1;                /* full/halfwidth */
    return 0;
}

static size_t put_cp(char *out, size_t cap, uint32_t cp)
{
    char buf[4];
    size_t n;
    if (cp < 0x80) {
        buf[0] = (char)cp; n = 1;
    } else if (cp < 0x800) {
        buf[0] = (char)(0xC0 | (cp >> 6)); buf[1] = (char)(0x80 | (cp & 0x3F)); n = 2;
    } else if (cp < 0x10000) {
        buf[0] = (char)(0xE0 | (cp >> 12)); buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (cp & 0x3F)); n = 3;
    } else {
        buf[0] = (char)(0xF0 | (cp >> 18)); buf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        buf[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); buf[3] = (char)(0x80 | (cp & 0x3F)); n = 4;
    }
    if (n > cap) return 0;
    memcpy(out, buf, n);
    return n;
}

static size_t put_str(char *out, size_t cap, const char *s)
{
    size_t n = strlen(s);
    if (n > cap) return 0;
    memcpy(out, s, n);
    return n;
}

/* Greek letters (with tonos variants folded to the base letter). */
static const char *greek(uint32_t cp)
{
    switch (cp) {
    case 0x386: case 0x391: case 0x3AC: case 0x3B1: return "a";
    case 0x392: case 0x3B2: return "b";
    case 0x393: case 0x3B3: return "g";
    case 0x394: case 0x3B4: return "d";
    case 0x388: case 0x395: case 0x3AD: case 0x3B5: return "e";
    case 0x396: case 0x3B6: return "z";
    case 0x389: case 0x397: case 0x3AE: case 0x3B7: return "e";
    case 0x398: case 0x3B8: case 0x3D1: return "th";
    case 0x38A: case 0x399: case 0x3AF: case 0x3B9: case 0x390: return "i";
    case 0x39A: case 0x3BA: return "k";
    case 0x39B: case 0x3BB: return "l";
    case 0x39C: case 0x3BC: return "u";
    case 0x39D: case 0x3BD: return "n";
    case 0x39E: case 0x3BE: return "x";
    case 0x38C: case 0x39F: case 0x3CC: case 0x3BF: return "o";
    case 0x3A0: case 0x3C0: return "pi";
    case 0x3A1: case 0x3C1: return "r";
    case 0x3A3: case 0x3C2: case 0x3C3: return "s";
    case 0x3A4: case 0x3C4: return "t";
    case 0x38E: case 0x3A5: case 0x3CD: case 0x3C5: case 0x3B0: return "y";
    case 0x3A6: case 0x3C6: case 0x3D5: return "ph";
    case 0x3A7: case 0x3C7: return "ch";
    case 0x3A8: case 0x3C8: return "ps";
    case 0x38F: case 0x3A9: case 0x3CE: case 0x3C9: return "o";
    default: return NULL;
    }
}

/* Latin Extended Additional (1E00-1EFF): dotted/toned Latin the
 * Montserrat subset (to 024F) lacks — Vietnamese above all, which
 * otherwise collapsed to one '?' per word. Pairs are upper/lower;
 * the base letter per pair, verified against the Unicode names. */
static size_t latin_ext_additional(uint32_t cp, char *out, size_t cap)
{
    static const char base1[] =
        "ABBBCDDDDDEEEEEFGHHHHHIIKKKLLLLMMMNNNNOOOOPPRRRRSSSSSTTTTUUUUUVVWWWWWXXYZZZ";
    static const char base2[] =
        "AAAAAAAAAAAAEEEEEEEEIIOOOOOOOOOOOOUUUUUUUYYYY";
    char buf[3] = {0, 0, 0};
    if (cp >= 0x1E00 && cp <= 0x1E95) {
        buf[0] = base1[(cp - 0x1E00) / 2];
        if (cp & 1) buf[0] += 'a' - 'A';
    } else if (cp >= 0x1E96 && cp <= 0x1E9D) {
        buf[0] = "htwyasss"[cp - 0x1E96];       /* small-only letters */
    } else if (cp == 0x1E9E) {
        buf[0] = 'S'; buf[1] = 'S';             /* capital sharp s */
    } else if (cp == 0x1E9F) {
        buf[0] = 'd';                           /* small delta */
    } else if (cp >= 0x1EA0 && cp <= 0x1EF9) {
        buf[0] = base2[(cp - 0x1EA0) / 2];
        if (cp & 1) buf[0] += 'a' - 'A';
    } else if (cp == 0x1EFA || cp == 0x1EFB) {
        buf[0] = buf[1] = (cp & 1) ? 'l' : 'L'; /* Welsh ll */
    } else if (cp >= 0x1EFC && cp <= 0x1EFF) {
        buf[0] = cp < 0x1EFE ? 'V' : 'Y';
        if (cp & 1) buf[0] += 'a' - 'A';
    } else {
        return 0;
    }
    return put_str(out, cap, buf);
}

size_t picco_textnorm_cp(uint32_t cp, char *out, size_t cap)
{
    if (!out || cap == 0) return 0;
    /* C1 controls arrive from PDF WinAnsi / CP1252 text as punctuation. */
    if (cp >= 0x80 && cp <= 0x9F) {
        uint16_t mapped = k_cp1252[cp - 0x80];
        if (!mapped) return 0;
        cp = mapped;
    }
    if (cp == '\n' || cp == '\t' || cp == '\f') return put_cp(out, cap, cp);
    if (cp == 0x2028 || cp == 0x2029) return put_str(out, cap, "\n");
    if (cp == '\r') return 0;                    /* CRLF: the \n remains */
    if (cp < 0x20 || cp == 0x7F) return 0;       /* other controls */
    if (cp == 0xA0 || cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200A) ||
        cp == 0x202F || cp == 0x205F || cp == 0x3000)
        return put_str(out, cap, " ");   /* incl. Ogham space mark */
    if (cp == 0xAD) return 0;   /* soft hyphen: a break hint only,
                                 * invisible unless the line breaks
                                 * there; the reader reflows, so a
                                 * literal '-' would sit mid-word */
    if (cp >= 0x300 && cp <= 0x36F) return 0;                 /* combining accent: base stays */
    if (cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0xFEFF ||
        cp == 0x200E || cp == 0x200F ||
        (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069) ||
        cp == 0x061C || cp == 0x180E || (cp >= 0x2060 && cp <= 0x2064) ||
        (cp >= 0x206A && cp <= 0x206F) || (cp >= 0x20D0 && cp <= 0x20F0) ||
        (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xFFF9 && cp <= 0xFFFB) ||
        cp == 0xE0001 || (cp >= 0xE0020 && cp <= 0xE007F) ||
        (cp >= 0xE0100 && cp <= 0xE01EF))
        return 0;   /* ZWSP/ZWNJ/ZWJ/BOM/VS, bidi marks/embeddings/
                     * overrides/isolates (&lrm;/&rlm; in EPUBs became
                     * a literal '?' mid-sentence), word joiner, keycap and
                     * other enclosing marks, tag chars (flag emoji) */
    if (renderable(cp)) return put_cp(out, cap, cp);

    size_t lat = latin_ext_additional(cp, out, cap);
    if (lat) return lat;
    const char *g = greek(cp);
    if (g) return put_str(out, cap, g);

    switch (cp) {
    /* Smart punctuation -> ASCII (the common book boxes). */
    case 0x2018: case 0x2019: case 0x201A: case 0x201B:
    case 0x2032: case 0x2039: case 0x203A: case 0x02BC: case 0x02B9:
        return put_str(out, cap, "'");
    case 0x201C: case 0x201D: case 0x201E: case 0x201F:
    case 0x2033: case 0x2036:
        return put_str(out, cap, "\"");
    case 0x2014: case 0x2015: return put_str(out, cap, "--");   /* em dash / bar */
    case 0x2010: case 0x2011: case 0x2012: case 0x2013:
    case 0x2212: case 0x2043: case 0xFE58: case 0xFE63:
        return put_str(out, cap, "-");
    case 0x2027: return 0;                                      /* hyphenation point */
    case 0x2017: return put_str(out, cap, "=");                 /* double low line */
    case 0x2026: return put_str(out, cap, "...");
    case 0x2025: return put_str(out, cap, "..");
    case 0x2024: return put_str(out, cap, ".");
    case 0x2020: return put_str(out, cap, "+");                 /* dagger */
    case 0x2021: return put_str(out, cap, "++");
    case 0x2030: return put_str(out, cap, "/1000");             /* per mille */
    case 0x203B: return put_str(out, cap, "*");                 /* reference mark */
    case 0x2044: return put_str(out, cap, "/");                 /* fraction slash */
    case 0x2042: return put_str(out, cap, "*");                 /* asterism */
    case 0x2053: return put_str(out, cap, "~");                 /* swung dash */
    case 0x20AC: return put_str(out, cap, "EUR");
    case 0x20A9: return put_str(out, cap, "KRW");
    case 0x20B9: return put_str(out, cap, "Rs");
    case 0x2122: return put_str(out, cap, "(TM)");
    case 0x2103: return put_str(out, cap, "C");                 /* degree C (degree kept by caller text) */
    case 0x2109: return put_str(out, cap, "F");
    case 0x2116: return put_str(out, cap, "No.");
    case 0x2190: case 0x21D0: return put_str(out, cap, "<-");
    case 0x2192: case 0x21D2: return put_str(out, cap, "->");
    case 0x2194: case 0x21D4: return put_str(out, cap, "<->");
    case 0x2191: return put_str(out, cap, "^");
    case 0x2193: return put_str(out, cap, "v");
    case 0x2260: return put_str(out, cap, "!=");
    case 0x2264: return put_str(out, cap, "<=");
    case 0x2265: return put_str(out, cap, ">=");
    case 0x2248: return put_str(out, cap, "~=");
    case 0x221E: return put_str(out, cap, "inf");
    case 0x221A: return put_str(out, cap, "sqrt");
    case 0x2605: case 0x2606: case 0x2736: return put_str(out, cap, "*");
    case 0x2665: case 0x2764: return put_str(out, cap, "<3");
    case 0x2713: case 0x2714: return put_str(out, cap, "-");    /* check as list marker */
    case 0x2717: case 0x2718: return put_str(out, cap, "x");
    case 0x25CF: case 0x25CB: case 0x25A0: case 0x25A1: return put_str(out, cap, "*");
    case 0xFB00: return put_str(out, cap, "ff");
    case 0xFB01: return put_str(out, cap, "fi");
    case 0xFB02: return put_str(out, cap, "fl");
    case 0xFB03: return put_str(out, cap, "ffi");
    case 0xFB04: return put_str(out, cap, "ffl");
    case 0x2153: return put_str(out, cap, "1/3");
    case 0x2154: return put_str(out, cap, "2/3");
    case 0x215B: return put_str(out, cap, "1/8");
    case 0x215C: return put_str(out, cap, "3/8");
    case 0x215D: return put_str(out, cap, "5/8");
    case 0x215E: return put_str(out, cap, "7/8");
    default: break;
    }
    /* Emoji / pictographs / dingbats: drop, they carry no book text. */
    if ((cp >= 0x1F000 && cp <= 0x1FAFF) || (cp >= 0x2600 && cp <= 0x27BF) ||
        (cp >= 0x2B00 && cp <= 0x2BFF))
        return 0;
    /* Anything else (Hebrew, Arabic, Devanagari, CJK ext, ...): one
     * '?' per run, collapsed by the string walker. */
    return put_str(out, cap, "?");
}

size_t picco_textnorm_decode(const char *in, size_t len, uint32_t *cp)
{
    if (!in || len == 0) { if (cp) *cp = 0; return 0; }
    const unsigned char *p = (const unsigned char *)in;
    unsigned char c = p[0];
    if (c < 0x80) { if (cp) *cp = c; return 1; }
    int need = (c >= 0xF0 && c <= 0xF4) ? 4 : (c >= 0xE0 && c <= 0xEF) ? 3 :
               (c >= 0xC0 && c <= 0xDF) ? 2 : 0;
    if (need) {
        /* All available continuation bytes valid? Then this is UTF-8
         * (possibly corrupt/truncated), not CP1252: consume the whole
         * sequence as one '?' instead of expanding each byte into
         * garbage punctuation. A lone CP1252 byte followed by ASCII
         * has no valid continuation and keeps the 1-byte fallback. */
        size_t avail = len < (size_t)need ? len : (size_t)need;
        int cont_ok = avail > 1;
        for (size_t i = 1; i < avail; i++)
            if ((p[i] & 0xC0) != 0x80) cont_ok = 0;
        if (!cont_ok && len > 1 && (p[1] & 0xC0) == 0x80) {
            /* Lead + valid continuation(s), then junk: a corrupt
             * sequence, not CP1252 — consume lead + continuations
             * as one '?' (E4 B8 'A' was expanding to garbage). */
            size_t used = 1;
            while (used < len && used < (size_t)need &&
                   (p[used] & 0xC0) == 0x80)
                used++;
            if (cp) *cp = 0xFFFD;
            return used;
        }
        if (cont_ok && (size_t)need <= len) {
            uint32_t v = c & (need == 2 ? 0x1F : need == 3 ? 0x0F : 0x07);
            for (int i = 1; i < need; i++)
                v = (v << 6) | (p[i] & 0x3F);
            uint32_t min = need == 2 ? 0x80 : need == 3 ? 0x800 : 0x10000;
            if (v >= min && v <= 0x10FFFF && !(v >= 0xD800 && v <= 0xDFFF)) {
                if (cp) *cp = v;
                return (size_t)need;
            }
            if (cp) *cp = 0xFFFD;   /* overlong / surrogate / >U+10FFFF */
            return (size_t)need;
        }
        if (cont_ok) {              /* truncated valid prefix at end */
            if (cp) *cp = 0xFFFD;
            return len;
        }
    }
    /* Lone high byte: Windows-1252 / Latin-1 book text. */
    if (cp) *cp = (c >= 0x80 && c <= 0x9F && k_cp1252[c - 0x80]) ? k_cp1252[c - 0x80] : c;
    return 1;
}

/* Shared walker: out == NULL just measures. Returns output length. */
static size_t walk(const char *in, size_t len, char *out, size_t cap)
{
    size_t i = 0, o = 0;
    int prev_question = 0;   /* 1 = generated '?', 2 = literal '?' */
    while (i < len) {
        uint32_t cp;
        size_t used = picco_textnorm_decode(in + i, len - i, &cp);
        if (!used) break;
        i += used;
        char rep[8];
        size_t n = picco_textnorm_cp(cp, rep, sizeof(rep));
        int is_question = (n == 1 && rep[0] == '?');
        /* Collapse a generated-'?' run, and don't double it against a
         * neighbouring literal '?'; literal "??" in the text stays. */
        if (is_question && prev_question &&
            (cp != '?' || prev_question == 1))
            continue;
        if (n > 0)   /* dropped chars keep the run */
            prev_question = is_question ? (cp == '?' ? 2 : 1) : 0;
        if (out) {
            if (o + n >= cap) break;      /* keep room for NUL, never split */
            memcpy(out + o, rep, n);
        }
        o += n;
    }
    if (out && cap > 0) out[o < cap ? o : cap - 1] = '\0';
    return o;
}

size_t picco_textnorm_len(const char *in, size_t len)
{
    return in ? walk(in, len, NULL, 0) : 0;
}

size_t picco_textnorm_utf8(const char *in, size_t len, char *out, size_t cap)
{
    if (!out || cap == 0) return 0;
    if (!in) { out[0] = '\0'; return 0; }
    return walk(in, len, out, cap);
}

int picco_textnorm_needed(const char *in, size_t len)
{
    if (!in) return 0;
    size_t i = 0;
    while (i < len) {
        uint32_t cp;
        size_t used = picco_textnorm_decode(in + i, len - i, &cp);
        if (!used) break;
        char rep[8];
        size_t n = picco_textnorm_cp(cp, rep, sizeof(rep));
        if (n != used || memcmp(rep, in + i, n) != 0) return 1;
        i += used;
    }
    return 0;
}

int picco_textnorm_utf16_bom(const char *in, size_t len)
{
    if (!in || len < 2) return 0;
    const unsigned char *b = (const unsigned char *)in;
    if (b[0] == 0xFF && b[1] == 0xFE) return 1;
    if (b[0] == 0xFE && b[1] == 0xFF) return -1;
    return 0;
}

/* Shared UTF-16 walker: out == NULL just measures. */
static size_t utf16_walk(const char *in, size_t len, char *out, size_t cap)
{
    int bom = picco_textnorm_utf16_bom(in, len);
    if (!bom) return 0;
    const unsigned char *b = (const unsigned char *)in;
    size_t o = 0;
    for (size_t i = 2; i + 1 < len; i += 2) {
        uint32_t cp = bom > 0 ? (uint32_t)(b[i] | (b[i + 1] << 8))
                              : (uint32_t)((b[i] << 8) | b[i + 1]);
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            uint32_t lo = 0;
            if (i + 3 < len)
                lo = bom > 0 ? (uint32_t)(b[i + 2] | (b[i + 3] << 8))
                             : (uint32_t)((b[i + 2] << 8) | b[i + 3]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            } else cp = '?';
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) cp = '?';
        if (cp == 0 || cp == 0xFEFF) continue;   /* NUL / stray BOM */
        char enc[4];
        size_t n = put_cp(enc, sizeof(enc), cp);
        if (out) {
            if (o + n >= cap) break;      /* keep room for NUL */
            memcpy(out + o, enc, n);
        }
        o += n;
    }
    if (out && cap > 0) out[o < cap ? o : cap - 1] = '\0';
    return o;
}

size_t picco_textnorm_utf16_len(const char *in, size_t len)
{
    return utf16_walk(in, len, NULL, 0);
}

size_t picco_textnorm_utf16_utf8(const char *in, size_t len,
                                 char *out, size_t cap)
{
    if (!out || cap == 0) return 0;
    if (!in) { out[0] = '\0'; return 0; }
    return utf16_walk(in, len, out, cap);
}
