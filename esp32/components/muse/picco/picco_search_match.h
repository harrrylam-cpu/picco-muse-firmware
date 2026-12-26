/* Library search matching: every space-separated query token must
 * appear in the name or path (AND, so "one piece" finds
 * "One_Piece/Vol.01"), case-insensitive for ASCII, and space / '_'
 * / '-' are interchangeable separators (filenames use underscores,
 * people type spaces). Accented Latin letters fold to their base
 * letter (the on-screen keyboard is ASCII, so "pokemon" must find
 * Pokémon and "montreal" Montréal); other non-ASCII compares
 * exactly. */
#pragma once

#include <stdbool.h>
#include <stddef.h>

static inline bool picco_search_is_sep(char c)
{
    /* Punctuation in filenames/titles is a word break too:
     * "vol.01", "Re:Zero" and "manga/one" must match the spaced
     * forms Harry types (and vice versa). */
    /* All ASCII punctuation: a typed "#1", "~" or "|" token must
     * not make the whole search return nothing. */
    return c == ' ' || c == '_' || c == '-' || c == '\t' ||
           c == '\n' || c == '\r' || c == '\v' || c == '\f' ||
           c == '.' || c == ':' || c == ';' || c == ',' ||
           c == '(' || c == ')' || c == '[' || c == ']' ||
           c == '/' || c == '\\' || c == '\'' || c == '&' ||
           c == '!' || c == '?' || c == '"' || c == '+' ||
           c == '{' || c == '}' || c == '<' || c == '>' || c == '=' ||
           c == '#' || c == '$' || c == '%' || c == '*' || c == '@' ||
           c == '^' || c == '`' || c == '|' || c == '~';
}

/* Separator length at s[0..avail): 1 for an ASCII separator, 2
 * for NBSP (U+00A0, C2 A0 — real metadata uses it as a blank, so
 * "One Piece" must match the spaced query), else 0. The hay side
 * passes avail 2 and relies on the NUL: s[1] is read only when
 * s[0] is 0xC2, so it is a real byte or the terminator. */
/* Third byte of a 3-byte Unicode separator (E2 80 xx): the
 * spaces U+2000-U+200A / U+202F narrow NBSP, the invisible
 * zero-width space/joiners U+200B-U+200D copied metadata carries,
 * the dashes U+2010-U+2014 (hyphen through em dash, ebook
 * metadata's separator), curly double quotes U+201C/U+201D,
 * bullet U+2022 and ellipsis U+2026 are word breaks like ASCII
 * space/'-'. (U+2018/U+2019 stay apostrophes, handled
 * separately.) */
static inline bool picco_search_unicode_sep_tail(unsigned char b)
{
    /* 0x8E/0x8F LRM/RLM and 0xAA-0xAE bidi embeddings/override
     * are invisible marks copied metadata carries; 0xA8/0xA9 are
     * the line/paragraph separators. */
    return (b >= 0x80 && b <= 0x8F) || b == 0xAF ||
           (b >= 0x90 && b <= 0x94) || b == 0x9C || b == 0x9D ||
           b == 0xA2 || b == 0xA6 || (b >= 0xA8 && b <= 0xAE);
}

/* Bidi/invisible mark length at s[0..avail): LRM/RLM
 * U+200E/U+200F, embeddings/override U+202A-U+202E, isolates
 * U+2066-U+2069, U+180E, invisible operators U+2061-U+2064,
 * deprecated format controls U+206A-U+206F, Arabic letter mark
 * U+061C, variation selectors U+FE00-U+FE0F and interlinear
 * anchors U+FFF9-U+FFFB (the set Reddit/MangaDex/lock cards/
 * Apps already drop). Unlike the zero-width space these carry
 * no word break, so matching skips them wherever they sit —
 * inside a word included — instead of splitting it. */
static inline size_t picco_search_bidi_len(const char *s, size_t avail)
{
    unsigned char a = (unsigned char)s[0];
    /* !a first: the hay side passes a nominal avail past the
     * terminator, so s[1] is readable only when s[0] is a real
     * byte (then s[1] is a byte or the terminator). */
    if (!a || avail < 2 || !s[1]) return 0;
    unsigned char b = (unsigned char)s[1];
    if (a == 0xD8 && b == 0x9C) return 2;   /* U+061C */
    if (avail < 3) return 0;
    /* s[2] read only past a real second byte, so on the hay side
     * it is a real byte or the terminator, never past. */
    unsigned char c = (unsigned char)s[2];
    if (a == 0xE2 && b == 0x80 &&
        (c == 0x8E || c == 0x8F || (c >= 0xAA && c <= 0xAE)))
        return 3;
    if (a == 0xE2 && b == 0x81 &&
        ((c >= 0xA1 && c <= 0xA4) || (c >= 0xA6 && c <= 0xAF)))
        return 3;   /* U+2061-2064, U+2066-2069, U+206A-206F */
    if (a == 0xE1 && b == 0xA0 && c == 0x8E) return 3;
    if (a == 0xEF && b == 0xB8 && c >= 0x80 && c <= 0x8F)
        return 3;   /* U+FE00-FE0F variation selectors */
    if (a == 0xEF && b == 0xBF && c >= 0xB9 && c <= 0xBB)
        return 3;   /* U+FFF9-FFFB interlinear anchors */
    return 0;
}

/* Invisible control length at s[0..avail): non-whitespace C0,
 * DEL, and C1 (U+0080-U+009F, C2 80-9F) except NEL U+0085,
 * which is a word break like \n. Copied metadata carries these;
 * like bidi marks they break nothing, so matching skips them
 * wherever they sit — inside a word included. */
static inline size_t picco_search_ctrl_len(const char *s, size_t avail)
{
    unsigned char a = (unsigned char)s[0];
    if (a == 0x7F || (a < 0x20 && a != '\t' && a != '\n' &&
                      a != '\r' && a != '\v' && a != '\f'))
        return a ? 1 : 0;
    if (avail >= 2 && a == 0xC2 && s[1]) {
        unsigned char b = (unsigned char)s[1];
        if (b >= 0x80 && b <= 0x9F && b != 0x85) return 2;
    }
    return 0;
}

static inline size_t picco_search_sep_len(const char *s, size_t avail)
{
    if (picco_search_is_sep(s[0])) return 1;
    /* Invisible controls are blanks at a word edge (trim /
     * word-start); match_at skips them inside a word first. */
    size_t cl = picco_search_ctrl_len(s, avail);
    if (cl) return cl;
    /* Bidi/invisible marks likewise at a word edge (trim /
     * word-start / series key); match_at skips them inside a
     * word first. */
    size_t bl = picco_search_bidi_len(s, avail);
    if (bl) return bl;
    /* NBSP U+00A0, NEL U+0085, guillemets U+00AB/U+00BB, soft
     * hyphen U+00AD, middle dot U+00B7. */
    if (avail >= 2 && (unsigned char)s[0] == 0xC2 &&
        ((unsigned char)s[1] == 0xA0 || (unsigned char)s[1] == 0x85 ||
         (unsigned char)s[1] == 0xAB || (unsigned char)s[1] == 0xBB ||
         (unsigned char)s[1] == 0xAD || (unsigned char)s[1] == 0xB7))
        return 2;
    if (avail >= 3 && (unsigned char)s[0] == 0xE2 &&
        (unsigned char)s[1] == 0x80 &&
        picco_search_unicode_sep_tail((unsigned char)s[2]))
        return 3;
    /* Word joiner U+2060 and BOM U+FEFF: invisible, never name
     * text, so they break words like the zero-width space. Bidi
     * isolates U+2066-U+2069 and U+180E likewise (the E2 80 marks
     * are in the tail table above). Ogham space U+1680 is a
     * blank copied metadata carries. */
    if (avail >= 3 &&
        (((unsigned char)s[0] == 0xE2 && (unsigned char)s[1] == 0x81 &&
          ((unsigned char)s[2] == 0xA0 ||
           ((unsigned char)s[2] >= 0xA6 &&
            (unsigned char)s[2] <= 0xA9))) ||
         ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB &&
          (unsigned char)s[2] == 0xBF) ||
         ((unsigned char)s[0] == 0xE1 && (unsigned char)s[1] == 0xA0 &&
          (unsigned char)s[2] == 0x8E) ||
         ((unsigned char)s[0] == 0xE1 && (unsigned char)s[1] == 0x9A &&
          (unsigned char)s[2] == 0x80)))
        return 3;
    /* Ideographic space U+3000 and katakana middle dot U+30FB,
     * Japanese metadata's word breaks. */
    if (avail >= 3 &&
        (((unsigned char)s[0] == 0xE3 && (unsigned char)s[1] == 0x80 &&
          (unsigned char)s[2] == 0x80) ||
         ((unsigned char)s[0] == 0xE3 && (unsigned char)s[1] == 0x83 &&
          (unsigned char)s[2] == 0xBB)))
        return 3;
    /* Fullwidth punctuation (U+FF01-U+FF0F, U+FF1A-U+FF20,
     * U+FF3B-U+FF40, U+FF5B-U+FF5E; Japanese-release folders'
     * Ｖｏｌ．０１) breaks words like its ASCII twin. U+FF07 ＇
     * stays out: it is the apostrophe, handled below like ’. */
    if (avail >= 3 && (unsigned char)s[0] == 0xEF &&
        ((unsigned char)s[1] == 0xBC || (unsigned char)s[1] == 0xBD)) {
        /* s[2] read only past a real second byte, so on the hay
         * side it is a real byte or the terminator, never past. */
        unsigned char b = (unsigned char)s[1];
        unsigned char c = (unsigned char)s[2];
        if (b == 0xBC &&
            ((c >= 0x81 && c <= 0x8F && c != 0x87) ||
             (c >= 0x9A && c <= 0xA0) || (c >= 0xBB && c <= 0xBF)))
            return 3;
        if (b == 0xBD && (c == 0x80 || (c >= 0x9B && c <= 0x9E)))
            return 3;
    }
    return 0;
}

/* Leading/trailing separators are not part of the word:
 * "-piece-" and "_dune" still find Piece / Dune. */
static inline void picco_search_token_trim(const char **tok, size_t *tlen)
{
    size_t n;
    while (*tlen > 0 && (n = picco_search_sep_len(*tok, *tlen)) > 0) {
        *tok += n;
        *tlen -= n;
    }
    while (*tlen > 0) {
        /* Longest separator ending the token, if any. The byte
         * patterns are exact UTF-8 sequences, so a match at the
         * tail is that separator, never part of a longer char. */
        size_t cut = 0;
        for (size_t len = 3; len >= 1; len--) {
            if (*tlen >= len &&
                picco_search_sep_len(*tok + *tlen - len, len) == len) {
                cut = len;
                break;
            }
            if (len == 1) break;
        }
        if (!cut) break;
        *tlen -= cut;
    }
}

static inline char picco_search_fold(char c)
{
    if (picco_search_is_sep(c)) return ' ';
    if (c >= 'A' && c <= 'Z') return (char)(c - 'A' + 'a');
    return c;
}

/* One match unit at s[0..avail): an accented Latin-1 letter in
 * UTF-8 (C3 xx: À-ÿ) or Latin Extended-A letter (C4/C5 xx:
 * Ā-ſ, the macrons/carons in Shōnen, Tōkyō, Šaman) folds to its
 * base letter, consuming 2 bytes; anything else folds as one
 * byte. Æ/ß/Œ-class letters fold to their first base letter only
 * (no two-letter expansion), which still beats not matching at
 * all. avail bounds the token side, which is not NUL-terminated;
 * the hay side passes its remaining length as a large avail and
 * relies on the NUL. */
static inline char picco_search_base(const char *s, size_t avail,
                                     size_t *used)
{
    *used = 1;
    if (!s[0]) return 0;   /* never read past the terminator */
    unsigned char a = (unsigned char)s[0];
    /* Fullwidth ASCII (U+FF01-U+FF5E, EF BC/BD xx) folds to its
     * ASCII twin, consuming 3 bytes: Japanese-release folders
     * spell Ｏｎｅ Ｐｉｅｃｅ Ｖｏｌ．０１ and the keyboard is
     * ASCII. s[2] is read only past a real second byte, so on
     * the hay side it is a real byte or the terminator. */
    if (a == 0xEF && avail >= 3 &&
        ((unsigned char)s[1] == 0xBC || (unsigned char)s[1] == 0xBD)) {
        unsigned char b = (unsigned char)s[1];
        unsigned char c = (unsigned char)s[2];
        unsigned cp = 0;
        if (b == 0xBC && c >= 0x81 && c <= 0xBF)
            cp = 0xFF01u + (c - 0x81);
        else if (b == 0xBD && c >= 0x80 && c <= 0x9E)
            cp = 0xFF40u + (c - 0x80);
        if (cp) {
            *used = 3;
            return picco_search_fold((char)(cp - 0xFEE0u));
        }
    }
    /* Single-digit number forms Japanese-release folders and
     * ebook metadata use — circled ⓪/①-⑨ (U+24EA, U+2460-2468),
     * superscript ⁰-⁹ (U+2070, U+00B9/B2/B3, U+2074-2079) and
     * subscript ₀-₉ (U+2080-2089) — fold to the ASCII digit, so
     * "one piece 1" finds "One Piece ①" and exact-numeric ranking
     * treats it as volume 1, never 10. ⑩-⑳ stay unfolded: one
     * base char cannot carry two digits, and folding to the first
     * would rank volume 10 exact for "vol 1". s[2] is read only
     * past a real second byte, as above. */
    if (a == 0xE2 && avail >= 3 &&
        ((unsigned char)s[1] == 0x81 || (unsigned char)s[1] == 0x82 ||
         (unsigned char)s[1] == 0x91 || (unsigned char)s[1] == 0x92)) {
        unsigned char b = (unsigned char)s[1];
        unsigned char c = (unsigned char)s[2];
        int digit = -1;
        if (b == 0x91 && c >= 0xA0 && c <= 0xA8) digit = c - 0xA0 + 1;
        else if (b == 0x92 && c == 0xAA) digit = 0;      /* ⓪ */
        else if (b == 0x81 && c == 0xB0) digit = 0;      /* ⁰ */
        else if (b == 0x81 && c >= 0xB4 && c <= 0xB9)
            digit = c - 0xB4 + 4;                        /* ⁴-⁹ */
        else if (b == 0x82 && c >= 0x80 && c <= 0x89)
            digit = c - 0x80;                            /* ₀-₉ */
        if (digit >= 0) {
            *used = 3;
            return (char)('0' + digit);
        }
    }
    if (a == 0xC2 && avail >= 2 && s[1]) {
        unsigned char b = (unsigned char)s[1];
        if (b == 0xB9 || b == 0xB2 || b == 0xB3) {       /* ¹ ² ³ */
            *used = 2;
            return b == 0xB9 ? '1' : b == 0xB2 ? '2' : '3';
        }
    }
    if (avail < 2 || !s[1] || (a != 0xC3 && a != 0xC4 && a != 0xC5))
        return picco_search_fold(s[0]);
    unsigned char b = (unsigned char)s[1];
    if (b < 0x80 || b > 0xBF) return picco_search_fold(s[0]);
    char base = 0;
    if (a != 0xC3) {
        /* U+0100-U+017F in codepoint order, grouped by base. */
        unsigned cp = ((unsigned)(a & 0x1F) << 6) | (b & 0x3F);
        if (cp <= 0x105) base = 'a';
        else if (cp <= 0x10D) base = 'c';
        else if (cp <= 0x111) base = 'd';
        else if (cp <= 0x11B) base = 'e';
        else if (cp <= 0x123) base = 'g';
        else if (cp <= 0x127) base = 'h';
        else if (cp <= 0x133) base = 'i';   /* incl. Ĳ/ĳ */
        else if (cp <= 0x135) base = 'j';
        else if (cp <= 0x138) base = 'k';
        else if (cp <= 0x142) base = 'l';
        else if (cp <= 0x14B) base = 'n';
        else if (cp <= 0x153) base = 'o';   /* incl. Œ/œ */
        else if (cp <= 0x159) base = 'r';
        else if (cp <= 0x161) base = 's';
        else if (cp <= 0x167) base = 't';
        else if (cp <= 0x173) base = 'u';
        else if (cp <= 0x175) base = 'w';
        else if (cp <= 0x178) base = 'y';
        else if (cp <= 0x17E) base = 'z';
        else base = 's';                    /* ſ */
        *used = 2;
        return base;
    }
    if ((b >= 0x80 && b <= 0x86) || (b >= 0xA0 && b <= 0xA6)) base = 'a';
    else if (b == 0x87 || b == 0xA7) base = 'c';
    else if ((b >= 0x88 && b <= 0x8B) || (b >= 0xA8 && b <= 0xAB)) base = 'e';
    else if ((b >= 0x8C && b <= 0x8F) || (b >= 0xAC && b <= 0xAF)) base = 'i';
    else if (b == 0x90 || b == 0xB0) base = 'd';
    else if (b == 0x91 || b == 0xB1) base = 'n';
    else if ((b >= 0x92 && b <= 0x96) || b == 0x98 ||
             (b >= 0xB2 && b <= 0xB6) || b == 0xB8) base = 'o';
    else if ((b >= 0x99 && b <= 0x9C) || (b >= 0xB9 && b <= 0xBC)) base = 'u';
    else if (b == 0x9D || b == 0xBD || b == 0xBF) base = 'y';
    else if (b == 0x9E || b == 0xBE) base = 't';
    else if (b == 0x9F) base = 's';
    if (!base) return picco_search_fold(s[0]);  /* × ÷ and stray bytes */
    *used = 2;
    return base;
}

/* Combining diacritic (U+0300-U+036F, UTF-8 CC 80 - CD AF): the
 * decomposed form of café is e + combining acute, and the mark
 * must not break the match. */
static inline bool picco_search_combining(const char *s, size_t avail)
{
    unsigned char a = (unsigned char)s[0];
    if (avail < 2 || (a != 0xCC && a != 0xCD) || !s[1]) return false;
    unsigned char b = (unsigned char)s[1];
    return b >= 0x80 && b <= 0xBF && (a == 0xCC || b <= 0xAF);
}

/* Apostrophe length at s[0..avail): ASCII ' or the curly ’/‘
 * (E2 80 99/98) real book/manga metadata uses ("Don’t"), else 0.
 * The hay side passes avail 3 and relies on the NUL: s[1] is read
 * only as the terminator or a real byte, s[2] only when s[1] is
 * 0x80, so neither read passes the terminator. */
static inline size_t picco_search_apos_len(const char *s, size_t avail)
{
    if (s[0] == '\'') return 1;
    if (avail >= 3 && (unsigned char)s[0] == 0xE2 &&
        (unsigned char)s[1] == 0x80 &&
        ((unsigned char)s[2] == 0x99 || (unsigned char)s[2] == 0x98))
        return 3;
    /* Fullwidth ＇ U+FF07, the Ｄｏｎ＇ｔ spelling. */
    if (avail >= 3 && (unsigned char)s[0] == 0xEF &&
        (unsigned char)s[1] == 0xBC && (unsigned char)s[2] == 0x87)
        return 3;
    return 0;
}

/* Digit value at s[0..avail), ASCII or fullwidth, else -1. */
static inline int picco_search_digit(const char *s, size_t avail,
                                     size_t *used)
{
    size_t u;
    char base = picco_search_base(s, avail, &u);
    if (base < '0' || base > '9') return -1;
    *used = u;
    return base - '0';
}

/* Letter-ish neighbour for the apostrophe skip: ASCII letter, or
 * any high byte (the tail of an accented letter, "café's"). */
static inline bool picco_search_letterish(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (unsigned char)c >= 0x80;
}

/* Match tok at hay[0..], separator/case-insensitively, collapsing
 * separator RUNS on both sides ("piece-vol" finds "Piece - Vol").
 * With exact_numeric, digit runs compare by value ("01" == "1",
 * "1" != "10") so zero-padded volumes rank as exact; without it a
 * digit token is a plain substring (live typing still finds Vol.10
 * for "vol 1", it just scores lower). Returns hay bytes consumed,
 * or -1. */
static inline long picco_search_match_at(const char *hay, const char *tok,
                                         size_t tlen, bool exact_numeric)
{
    size_t hi = 0, ti = 0;
    bool any = false;
    while (ti < tlen) {
        if (picco_search_combining(tok + ti, tlen - ti)) {
            ti += 2;
            continue;
        }
        if (picco_search_combining(hay + hi, 2)) {
            hi += 2;
            continue;
        }
        /* Bidi marks are invisible and break nothing: skip them
         * on either side, inside a word included. (At a word edge
         * sep_len also knows them, so trim/word-start treat a
         * leading mark as blank; here the skip must come first or
         * the separator branch would split "Du<LRM>ne".) */
        size_t tbl = picco_search_bidi_len(tok + ti, tlen - ti);
        if (tbl) {
            ti += tbl;
            continue;
        }
        /* ...but not when the token is at a separator: there the
         * mark itself is the word break the separator branch
         * below must consume ("one piece" vs "One<LRM>Piece"). */
        if (!picco_search_sep_len(tok + ti, tlen - ti)) {
            size_t hbl = picco_search_bidi_len(hay + hi, 3);
            if (hbl) {
                hi += hbl;
                continue;
            }
        }
        /* Invisible controls likewise: skip on either side,
         * inside a word included ("Du<DEL>ne" is Dune); at a
         * separator the separator branch consumes them. */
        size_t tcl = picco_search_ctrl_len(tok + ti, tlen - ti);
        if (tcl) {
            ti += tcl;
            continue;
        }
        if (!picco_search_sep_len(tok + ti, tlen - ti)) {
            size_t hcl = picco_search_ctrl_len(hay + hi, 2);
            if (hcl) {
                hi += hcl;
                continue;
            }
        }
        /* Apostrophe between letters is skippable on either side:
         * "dont" finds Don't and Don’t, "don't" finds Dont. (It
         * stays a separator at word edges, e.g. JoJo's -> jojo s.) */
        size_t talen = picco_search_apos_len(tok + ti, tlen - ti);
        if (talen && ti > 0 && ti + talen < tlen &&
            picco_search_letterish(tok[ti - 1]) &&
            picco_search_letterish(tok[ti + talen])) {
            ti += talen;
            continue;
        }
        size_t halen = picco_search_apos_len(hay + hi, 3);
        if (halen && hi > 0 &&
            picco_search_letterish(hay[hi - 1]) &&
            picco_search_letterish(hay[hi + halen])) {
            hi += halen;
            continue;
        }
        if (picco_search_sep_len(tok + ti, tlen - ti)) {
            size_t n;
            if (!picco_search_sep_len(hay + hi, 3)) return -1;
            while (ti < tlen &&
                   (n = picco_search_sep_len(tok + ti, tlen - ti)) > 0)
                ti += n;
            while ((n = picco_search_sep_len(hay + hi, 3)) > 0)
                hi += n;
            continue;
        }
        if (!hay[hi] || picco_search_sep_len(hay + hi, 3)) return -1;
        size_t tdused, hdused;
        if (exact_numeric &&
            picco_search_digit(tok + ti, tlen - ti, &tdused) >= 0 &&
            picco_search_digit(hay + hi, 3, &hdused) >= 0) {
            /* Digit runs compare by value, ASCII/fullwidth mixed:
             * skip leading zeros (keeping one digit), then the
             * runs must agree digit for digit and end together,
             * so "vol 1" is Ｖｏｌ．０１, never Ｖｏｌ．１０. */
            for (;;) {
                size_t u, nu;
                if (picco_search_digit(tok + ti, tlen - ti, &u) != 0)
                    break;
                if (ti + u >= tlen ||
                    picco_search_digit(tok + ti + u,
                                       tlen - ti - u, &nu) < 0)
                    break;
                ti += u;
            }
            for (;;) {
                size_t u, nu;
                if (picco_search_digit(hay + hi, 3, &u) != 0) break;
                if (picco_search_digit(hay + hi + u, 3, &nu) < 0)
                    break;
                hi += u;
            }
            for (;;) {
                size_t tu, hu;
                int td = ti < tlen
                             ? picco_search_digit(tok + ti,
                                                  tlen - ti, &tu)
                             : -1;
                int hd = picco_search_digit(hay + hi, 3, &hu);
                if (td < 0 && hd < 0) break;
                if (td != hd) return -1;
                ti += tu;
                hi += hu;
            }
            any = true;
            continue;
        }
        size_t hused, tused;
        if (picco_search_base(hay + hi, 3, &hused) !=
            picco_search_base(tok + ti, tlen - ti, &tused))
            return -1;
        hi += hused;
        ti += tused;
        any = true;
    }
    /* A token of only combining marks matched nothing real. */
    return any ? (long)hi : -1;
}

/* Is token[0..tlen) a substring of hay, separator/case-insensitively? */
static inline bool picco_search_token_in(const char *hay, const char *tok, size_t tlen)
{
    if (!hay || !tok) return false;
    picco_search_token_trim(&tok, &tlen);
    if (tlen == 0) return false;
    for (const char *h = hay; *h; h++)
        if (picco_search_match_at(h, tok, tlen, false) >= 0 ||
            picco_search_match_at(h, tok, tlen, true) >= 0)
            return true;   /* "01" also finds "1" */
    return false;
}

static inline bool picco_search_match(const char *name, const char *path,
                                      const char *query)
{
    if (!query) return false;
    bool any = false;
    const char *p = query;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        const char *tok = start;
        size_t tlen = (size_t)(p - start);
        picco_search_token_trim(&tok, &tlen);
        if (tlen == 0) continue;   /* "---" alone is not a search */
        any = true;
        if (!picco_search_token_in(name, tok, tlen) &&
            !picco_search_token_in(path, tok, tlen))
            return false;
    }
    return any;
}

/* Relevance for ranking matches: 3 = name starts with the query,
 * 2 = every token starts a word in the name, 1 = tokens in the
 * name, 0 = path-only (or no match). Index order alone put the
 * exact title Harry typed below chapter 200 of the same series in
 * the keyboard top-4 and past the 384-row results cap. */
static inline bool picco_search_word_start(const char *hay,
                                           const char *tok, size_t tlen)
{
    if (!hay || !tok) return false;
    picco_search_token_trim(&tok, &tlen);
    if (tlen == 0) return false;
    for (const char *h = hay; *h; h++) {
        bool after_sep = false;
        for (size_t len = 1; len <= 3 && !after_sep; len++)
            after_sep = h - hay >= (long)len &&
                        picco_search_sep_len(h - len, len) == len;
        if (h != hay && !after_sep)
            continue;
        if (picco_search_match_at(h, tok, tlen, true) >= 0) return true;
    }
    return false;
}

static inline int picco_search_score(const char *name, const char *path,
                                     const char *query)
{
    if (!query) return -1;
    /* One pass over the tokens (this runs per index row per
     * keystroke): match, word-start and in-name flags together,
     * instead of rescanning name+path three times. */
    bool any = false, all_word = true, all_name = true;
    const char *p = query;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        const char *tok = start;
        size_t tlen = (size_t)(p - start);
        picco_search_token_trim(&tok, &tlen);
        if (tlen == 0) continue;
        any = true;
        bool in_name = picco_search_token_in(name, tok, tlen);
        if (!in_name && !picco_search_token_in(path, tok, tlen))
            return -1;
        if (!in_name) all_name = false;
        if (!picco_search_word_start(name, tok, tlen)) all_word = false;
    }
    if (!any) return -1;
    if (!name) return 0;
    /* Whole-query name prefix (separator runs collapsed, edges
     * trimmed, digit runs exact: "vol 1" is Vol.01, not Vol.10). */
    const char *q = query;
    size_t n;
    while (*q && (n = picco_search_sep_len(q, 3)) > 0) q += n;
    size_t qlen = 0;
    while (q[qlen]) qlen++;
    picco_search_token_trim(&q, &qlen);
    const char *nm = name;
    while (*nm && (n = picco_search_sep_len(nm, 3)) > 0)
        nm += n;   /* "[Dune]" */
    if (qlen > 0 && picco_search_match_at(nm, q, qlen, true) >= 0)
        return 3;
    return all_word ? 2 : all_name ? 1 : 0;
}

/* A local add (MangaDex/Catalog download) is not in the sync-built
 * index, so index-only search missed the new chapter until the next
 * sync. While the index stamp is the one from add time (or was
 * unknown then, stamp 0), search card-scans instead; once the stamp
 * moves a sync has rebuilt the index and it is authoritative again.
 * No index at all already card-scans, so this stays false there. */
static inline bool picco_search_use_card_scan(bool local_dirty,
                                              long long dirty_stamp,
                                              bool index_ok,
                                              long long index_stamp)
{
    if (!local_dirty || !index_ok) return false;
    return dirty_stamp == 0 || dirty_stamp == index_stamp;
}
