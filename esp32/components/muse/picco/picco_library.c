/*
 * BOOX Picco — library name parser (see picco_library.h). Parse, don't
 * rename: original paths stay untouched, this only derives display and
 * grouping metadata. Patterns in priority order, per the library design
 * (manga-organization.md section 3):
 *   trailing [group] / (en) / (Series #n) tags, Vol/Ch markers,
 *   Extra/Omake/Special bucket, #n, "Series - 001", "001 - Title",
 *   manga-shelf bare trailing number, book "Author - Title",
 *   else parent folder = series, own name = title.
 */
#include "picco_library.h"
#include "picco_search_match.h"

#include <ctype.h>
#include <string.h>

/* strlcpy is not portable to the host test build; keep a local copy.
 * Truncation never splits a UTF-8 sequence: a long non-Latin name cut
 * mid-character rendered as garbage and poisoned the series key. */
static void copy_span(char *dst, size_t cap, const char *src, size_t len)
{
    if (!cap) return;
    size_t n = len;
    if (n >= cap) {
        n = cap - 1;
        /* Back off a trailing partial sequence: find its lead byte in
         * the last 3 bytes and cut there if it needs more room. */
        for (size_t i = n; i > 0 && n - i < 3; i--) {
            unsigned char c = (unsigned char)src[i - 1];
            if ((c & 0xC0) == 0x80) continue;      /* continuation */
            size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            if (need > n - (i - 1)) n = i - 1;
            break;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void copy_str(char *dst, size_t cap, const char *src)
{
    copy_span(dst, cap, src, strlen(src));
}

static bool ci_equal_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return true;
}

static bool ci_equal(const char *a, const char *b)
{
    return strlen(a) == strlen(b) && ci_equal_n(a, b, strlen(a));
}

/* Collapse runs of whitespace to one space, trim ends and stray separator
 * punctuation left behind by removed markers ("Series - " -> "Series"). */
static void clean(char *s)
{
    char *r = s, *w = s;
    bool pending_space = false;
    while (*r) {
        if (isspace((unsigned char)*r)) {
            pending_space = (w != s);
            r++;
            continue;
        }
        if (pending_space) *w++ = ' ';
        pending_space = false;
        *w++ = *r++;
    }
    *w = '\0';
    /* Empty brackets left by a bracketed marker ("Series [Vol.01]"
     * -> "Series [ ]") are not name text. */
    for (char *q = s; q[0] && q[1]; q++) {
        if ((q[0] == '[' && q[1] == ']') ||
            (q[0] == '(' && q[1] == ')') ||
            (q[0] == '[' && q[1] == ' ' && q[2] == ']') ||
            (q[0] == '(' && q[1] == ' ' && q[2] == ')')) {
            size_t cut = q[1] == ' ' ? 3 : 2;
            memmove(q, q + cut, strlen(q + cut) + 1);
            q = s - 1; /* rescan; names are short */
        }
    }
    /* Trim leading/trailing separators left by removed markers. */
    while (s[0] && strchr("-:,| ", s[0])) memmove(s, s + 1, strlen(s));
    size_t n = strlen(s);
    while (n > 0 && strchr("-:,| ", s[n - 1])) s[--n] = '\0';
}

/* Replace s[start..end) with spaces so later scans keep their offsets. */
static void blank_span(char *s, size_t start, size_t end)
{
    for (size_t i = start; i < end && s[i]; i++) s[i] = ' ';
}

static bool is_word_char(char c)
{
    return isalnum((unsigned char)c) != 0;
}

/* Parse a decimal number at s (digits, optional ".digits"); returns chars
 * consumed, 0 when there is no number. Value is x100 (1.5 -> 150, extra
 * fraction digits truncated). */
static size_t parse_number_x100(const char *s, int32_t *out_x100)
{
    if (!isdigit((unsigned char)s[0])) return 0;
    int32_t whole = 0;
    size_t i = 0;
    /* Consume every digit (value saturates at 7 digits): stopping at
     * 7 left the rest in the series text ("Ch 12345678" -> ch 1234567
     * plus a stray "8"). */
    while (isdigit((unsigned char)s[i])) {
        if (whole < 1000000) whole = whole * 10 + (s[i] - '0');
        i++;
    }
    int32_t frac = 0;
    if (s[i] == '.' && isdigit((unsigned char)s[i + 1])) {
        i++; /* '.' */
        int digits = 0;
        while (isdigit((unsigned char)s[i])) {
            if (digits == 0) frac += (s[i] - '0') * 10;
            else if (digits == 1) frac += (s[i] - '0');
            digits++;
            i++;
        }
    }
    /* Split chapter "100a"/"100b": a single letter glued to the
     * number, ending the token, is part of the number. Leaving it
     * behind made series "One Piece a"/"One Piece b", splitting
     * each half into its own group. It orders in the hundredths
     * (100 < 100a < 100b < 101); a glued word ("2nd", "100Dawn")
     * or a revision tag ("100v2") is not a suffix. */
    if (isalpha((unsigned char)s[i]) &&
        !isalnum((unsigned char)s[i + 1])) {
        int32_t off = tolower((unsigned char)s[i]) - 'a' + 1;
        if (frac + off < 100) frac += off;
        i++;
    }
    *out_x100 = whole * 100 + frac;
    return i;
}

/* Find a marker word ("vol", "volume", "ch", "chapter", or single-letter
 * "v"/"c" glued to its number) followed by a number. On a hit, blanks the
 * whole span and returns the value x100, else -1. */
static int32_t extract_marker_span(char *s, const char *const *words,
                                   size_t nwords, size_t *span_start,
                                   size_t *span_end)
{
    size_t len = strlen(s);
    for (size_t i = 0; i < len; i++) {
        if (i > 0 && is_word_char(s[i - 1])) continue; /* mid-word */
        for (size_t w = 0; w < nwords; w++) {
            size_t wl = strlen(words[w]);
            if (i + wl > len || !ci_equal_n(s + i, words[w], wl)) continue;
            size_t j = i + wl;
            /* "v"/"c" must be glued to the number ("v01", "c.5" style
             * aside) so ordinary words starting with those letters and
             * stray initials never match. Longer words may be separated
             * by '.', space, or '-'. */
            if (wl == 1) {
                if (s[j] == '.') j++;
            } else {
                while (s[j] == '.' || s[j] == ' ' || s[j] == '-') j++;
                if (isalpha((unsigned char)s[i + wl])) continue; /* "volcano"; glued "Chapter12" ok */
            }
            int32_t val;
            size_t used = parse_number_x100(s + j, &val);
            if (!used) continue;
            size_t end = j + used;
            /* Range bundle "Ch 1-3" / "Vol.1-2": blank the tail too,
             * or "-3" stayed in the series text and the bundle
             * grouped apart from its own series. A dash followed by
             * a title ("Ch 1 - Dawn") is not a range. */
            size_t k = end;
            while (s[k] == ' ') k++;
            if (s[k] == '-') {
                size_t m = k + 1;
                while (s[m] == ' ') m++;
                int32_t tail;
                size_t tail_used = parse_number_x100(s + m, &tail);
                /* "Ch 1 - 2nd Part": ordinal title, not a range. */
                if (tail_used && !isalpha((unsigned char)s[m + tail_used]))
                    end = m + tail_used;
            }
            blank_span(s, i, end);
            if (span_start) *span_start = i;
            if (span_end) *span_end = end;
            return val;
        }
    }
    return -1;
}

static int32_t extract_marker(char *s, const char *const *words, size_t nwords)
{
    return extract_marker_span(s, words, nwords, NULL, NULL);
}

static bool is_lang_tag(const char *s)
{
    static const char *const langs[] = {
        "en", "eng", "english", "jp", "ja", "japanese", "kr", "ko",
        "korean", "zh", "cn", "chinese", "es", "fr", "de", "it", "pt",
        "ru", "id", "th", "vi", "ar", "tr", "pl",
    };
    for (size_t i = 0; i < sizeof(langs) / sizeof(langs[0]); i++)
        if (ci_equal(s, langs[i])) return true;
    return false;
}

static bool looks_like_source_tag(const char *s)
{
    /* "( WeLib.gl)", "[example.com]" and friends: a dot with no spaces. */
    return strchr(s, '.') && !strchr(s, ' ');
}

static bool is_year(const char *s)
{
    if (strlen(s) != 4) return false;
    for (int i = 0; i < 4; i++)
        if (!isdigit((unsigned char)s[i])) return false;
    return true;
}

/* "(Series, Book 2)" / "(Series Book 2.5)": on a hit, records the
 * series and book number in out and returns true. The number must
 * end the tag, so "(The Book 2 Club)"-style author/title text and
 * "(Book 2)" alone (no series) do not match. */
static bool book_tag_series(char *inner, picco_lib_parsed_t *out)
{
    size_t len = strlen(inner);
    for (size_t i = 1; i + 6 < len; i++) {
        if (!ci_equal_n(inner + i, " book ", 6)) continue;
        int32_t val;
        size_t used = parse_number_x100(inner + i + 6, &val);
        if (!used || inner[i + 6 + used] != '\0') continue;
        inner[i] = '\0';
        clean(inner);
        if (!inner[0]) return false;
        if (!out->series[0])
            copy_str(out->series, sizeof(out->series), inner);
        if (out->chapter_x100 < 0) out->chapter_x100 = val;
        return true;
    }
    return false;
}

/* Extract [..] and (..) tags. [..] is a scanlation group; (..) is a
 * language, a source tag, a year, "(Series #n)", or (when vol/chapter
 * markers are present elsewhere) a group — otherwise a book author. */
static void extract_tags(char *s, picco_lib_parsed_t *out, bool has_markers)
{
    for (size_t i = 0; s[i]; i++) {
        char open = s[i];
        if (open != '[' && open != '(') continue;
        char close = (open == '[') ? ']' : ')';
        char *end = strchr(s + i + 1, close);
        if (!end || end == s + i + 1) continue;
        char inner[96];
        size_t n = (size_t)(end - (s + i + 1));
        if (n >= sizeof(inner)) continue;
        memcpy(inner, s + i + 1, n);
        inner[n] = '\0';
        clean(inner);
        if (!inner[0]) continue;

        /* Bracketed markers/specials ("[Vol.01]", "(Extra)") are
         * metadata for the marker/special passes, not group/author
         * tags: leave them in place (unblanked) for those passes. */
        {
            char probe[96];
            copy_str(probe, sizeof(probe), inner);
            static const char *const vw[] = {"volume", "vol", "v"};
            static const char *const cw[] = {"chapter", "ch", "c"};
            bool bare_marker =
                extract_marker(probe, vw, 3) >= 0 ||
                extract_marker(probe, cw, 3) >= 0;
            if (bare_marker) {
                clean(probe);
                if (!probe[0]) continue;
            }
            if (ci_equal(inner, "extra") || ci_equal(inner, "omake") ||
                ci_equal(inner, "special"))
                continue;
        }
        bool consumed = true;
        if (is_lang_tag(inner)) {
            if (ci_equal(inner, "en") || ci_equal(inner, "eng") ||
                ci_equal(inner, "english"))
                out->flags |= PICCO_LIB_F_LANG_EN;
        } else if (open == '(' && strchr(inner, '#')) {
            /* "(Series #2)" / "(Series # 2)": series + chapter in one
             * tag; a space after '#' is common in book filenames and
             * used to leave the whole tag in the title, ungrouped. */
            char *hash = strchr(inner, '#');
            char *num = hash + 1;
            while (*num == ' ') num++;
            int32_t val;
            size_t used = parse_number_x100(num, &val);
            if (used && hash > inner) {
                *hash = '\0';
                clean(inner);
                /* "(Series, Book #2)": "Book" is the marker word,
                 * not part of the series name. */
                size_t il = strlen(inner);
                if (il > 5 && ci_equal_n(inner + il - 5, " book", 5)) {
                    inner[il - 5] = '\0';
                    clean(inner);
                }
                if (inner[0]) {
                    if (!out->series[0])
                        copy_str(out->series, sizeof(out->series), inner);
                    if (out->chapter_x100 < 0) out->chapter_x100 = val;
                } else {
                    consumed = false; /* "(#1 Bestseller)" is title text */
                }
            } else {
                consumed = false; /* "(C# Programming)" is title text */
            }
        } else if (open == '(' && book_tag_series(inner, out)) {
            /* "(Series, Book 2)" / "(Series Book 2)": series + book
             * number (Calibre/Amazon style), not the author. */
        } else if (looks_like_source_tag(inner) || is_year(inner) ||
                   ci_equal(inner, "deluxe edition") ||
                   ci_equal(inner, "unabridged") ||
                   ci_equal(inner, "illustrated") ||
                   ci_equal(inner, "color") || ci_equal(inner, "colour") ||
                   ci_equal(inner, "complete") ||
                   ci_equal(inner, "complete edition")) {
            /* drop */
        } else if (open == '[' || has_markers) {
            if (!out->group[0])
                copy_str(out->group, sizeof(out->group), inner);
        } else if (!out->author[0]) {
            copy_str(out->author, sizeof(out->author), inner);
        } else {
            consumed = false; /* leave it in the title */
        }
        if (consumed) blank_span(s, i, (size_t)(end - s) + 1);
    }
}

/* allow_anywhere=false (a chapter marker exists elsewhere) requires
 * the word to trail the name, so a series literally called "Special A"
 * ("Special A Ch 1") is not bucketed as an Extra. */
static bool extract_special(char *s, bool allow_anywhere)
{
    static const char *const words[] = {"extra", "omake", "special"};
    size_t len = strlen(s);
    for (size_t i = 0; i < len; i++) {
        if (i > 0 && is_word_char(s[i - 1])) continue;
        for (size_t w = 0; w < sizeof(words) / sizeof(words[0]); w++) {
            size_t wl = strlen(words[w]);
            if (i + wl > len || !ci_equal_n(s + i, words[w], wl)) continue;
            if (is_word_char(s[i + wl])) continue;
            /* "Special Chapter 5" / "Series - Extra Ch. 1": a special
             * word directly before a numbered chapter marker is a
             * special chapter, not series text — without this it
             * parsed as series "Special" (or "Series - Special"),
             * grouped/sorted away from its own series, and never
             * bucketed after the real chapters. A series literally
             * named "Special A" is safe: the next word is not a
             * chapter marker. */
            {
                size_t k = i + wl;
                while (s[k] == ' ' || s[k] == '-' || s[k] == ':' ||
                       s[k] == ',' || s[k] == '|')
                    k++;
                static const char *const cw[] = {"chapter", "ch"};
                bool before_chapter = false;
                for (size_t c = 0; c < 2 && !before_chapter; c++) {
                    size_t cl = strlen(cw[c]);
                    if (k + cl > len || !ci_equal_n(s + k, cw[c], cl))
                        continue;
                    size_t m = k + cl;
                    if (isalpha((unsigned char)s[m])) continue;
                    while (s[m] == '.' || s[m] == ' ' || s[m] == '-')
                        m++;
                    before_chapter = isdigit((unsigned char)s[m]) != 0;
                }
                if (before_chapter) {
                    blank_span(s, i, i + wl);
                    return true;
                }
            }
            if (allow_anywhere) {
                /* A series literally named "Special A" / "Extra
                 * Ordinary": leading special word followed by another
                 * word is the name, not a bucket. Trailing, whole-name,
                 * or numbered specials still bucket. */
                bool at_start = true;
                for (size_t k = 0; k < i; k++)
                    if (!isspace((unsigned char)s[k])) at_start = false;
                size_t k = i + wl;
                while (s[k] == ' ') k++;
                if (at_start && isalpha((unsigned char)s[k])) continue;
            }
            if (!allow_anywhere) {
                bool trailing = true;
                for (size_t k = i + wl; s[k]; k++)
                    if (!isspace((unsigned char)s[k]) &&
                        !strchr("-:,|", s[k]))
                        trailing = false;
                if (!trailing) continue;
            }
            blank_span(s, i, i + wl);
            return true;
        }
    }
    return false;
}

static bool is_generic_parent(const char *s)
{
    static const char *const generic[] = {
        "manga", "books", "book", "comics", "library", "sdcard",
        "downloads", "inbox", "news", "articles",
    };
    for (size_t i = 0; i < sizeof(generic) / sizeof(generic[0]); i++)
        if (ci_equal(s, generic[i])) return true;
    return false;
}

static size_t extension_len(const char *s, size_t len)
{
    static const char *const exts[] = {
        ".epub", ".cbz", ".cbr", ".pdf", ".txt", ".zip", ".mobi",
        ".azw3", ".azw", ".fb2", ".md",
    };
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++) {
        size_t el = strlen(exts[i]);
        if (len > el && ci_equal_n(s + len - el, exts[i], el)) return el;
    }
    return 0;
}

/* Copy a basename into work[256] with the extension already removed,
 * so a >255-byte name does not keep ".epub" in its title. */
static void copy_base(char *dst, size_t cap, const char *base)
{
    size_t len = strlen(base);
    copy_span(dst, cap, base, len - extension_len(base, len));
}

/* "1984" / "001.5": a purely numeric side is never an author/title
 * split point ("1984 - A Novel" is one title). */
static bool all_numeric(const char *s)
{
    bool digit = false;
    for (; *s; s++) {
        if (isdigit((unsigned char)*s)) digit = true;
        else if (*s != '.' && *s != ' ') return false;
    }
    return digit;
}

static bool numeric_prefix(const char *s, const char *end)
{
    bool digit = false;
    for (; s < end; s++) {
        if (isdigit((unsigned char)*s)) digit = true;
        else if (*s != '.' && *s != ' ') return false;
    }
    return digit;
}

void picco_lib_parse_name(const char *name, const char *parent_series,
                          picco_lib_kind_t kind, picco_lib_parsed_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->vol_x100 = -1;
    out->chapter_x100 = -1;
    if (!name) return;

    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    char work[256];
    copy_base(work, sizeof(work), base);
    /* '_' and NBSP (U+00A0, C2 A0 — real metadata's blank) are
     * spaces: "Author - Title" must split like the spaced form,
     * and the parsed series must not carry NBSP into grouping. */
    {
        char *w = work;
        for (char *p = work; *p; p++) {
            if ((unsigned char)p[0] == 0xC2 &&
                ((unsigned char)p[1] == 0xA0 ||
                 (unsigned char)p[1] == 0xAD)) {
                /* NBSP / soft hyphen U+00AD are blanks. */
                *w++ = ' ';
                p++;
            } else if ((unsigned char)p[0] == 0xE2 &&
                       (unsigned char)p[1] == 0x80 && p[2] == '\0') {
                break;      /* truncated sequence at the end: drop */
            } else if ((unsigned char)p[0] == 0xE2 &&
                       (unsigned char)p[1] == 0x80 &&
                       (((unsigned char)p[2] >= 0x80 &&
                         (unsigned char)p[2] <= 0x8D) ||
                        (unsigned char)p[2] == 0xA8 ||
                        (unsigned char)p[2] == 0xA9 ||
                        (unsigned char)p[2] == 0xAF)) {
                /* Unicode spaces (thin space, narrow NBSP U+202F:
                 * real metadata's blank), the invisible
                 * zero-width space/joiners U+200B-U+200D, and the
                 * line/paragraph separators U+2028/U+2029 are
                 * spaces, like NBSP. The 0x80 floor matters: a
                 * truncated E2 80 tail read past the name. */
                *w++ = ' ';
                p += 2;
            } else if ((unsigned char)p[0] == 0xE1 &&
                       (unsigned char)p[1] == 0x9A &&
                       (unsigned char)p[2] == 0x80) {
                /* Ogham space U+1680 copied metadata carries is
                 * a blank too (p[2] read only past a real second
                 * byte, so it is a byte or the terminator). */
                *w++ = ' ';
                p += 2;
            } else if (((unsigned char)p[0] == 0xE2 &&
                        (unsigned char)p[1] == 0x81 &&
                        (unsigned char)p[2] == 0xA0) ||
                       ((unsigned char)p[0] == 0xEF &&
                        (unsigned char)p[1] == 0xBB &&
                        (unsigned char)p[2] == 0xBF)) {
                /* Word joiner U+2060 / BOM U+FEFF: invisible. */
                *w++ = ' ';
                p += 2;
            } else if (picco_search_bidi_len(p, 3)) {
                /* Bidi/invisible marks (LRM/RLM, embeddings,
                 * isolates, U+180E, invisible operators
                 * U+2061-2064, deprecated U+206A-206F, Arabic
                 * mark U+061C, variation selectors U+FE00-FE0F,
                 * interlinear anchors U+FFF9-FFFB) copied
                 * metadata carries: invisible blanks, never
                 * series/title text. U+061C is 2 bytes, the
                 * rest 3, so advance by the matched length —
                 * measured before the write, which lands on p
                 * itself when nothing has shrunk yet. */
                size_t bl = picco_search_bidi_len(p, 3);
                *w++ = ' ';
                p += bl - 1;
            } else if (((unsigned char)p[0] == 0xE3 &&
                        (unsigned char)p[1] == 0x80 &&
                        (unsigned char)p[2] == 0x80) ||
                       ((unsigned char)p[0] == 0xE3 &&
                        (unsigned char)p[1] == 0x83 &&
                        (unsigned char)p[2] == 0xBB)) {
                /* Ideographic space U+3000 / katakana middle dot
                 * U+30FB (Japanese metadata) are blanks too:
                 * "Author　-　Title" splits like the spaced form. */
                *w++ = ' ';
                p += 2;
            } else if ((unsigned char)p[0] == 0xE2 &&
                       (unsigned char)p[1] == 0x80 &&
                       (unsigned char)p[2] >= 0x90 &&
                       (unsigned char)p[2] <= 0x94) {
                /* En/em dash (U+2013/U+2014, ebook metadata's
                 * separator) is '-': "Author – Title" splits like
                 * the hyphen form; "Series – Ch.1" keeps no
                 * trailing dash in the series/group. */
                *w++ = '-';
                p += 2;
            } else if (*p == '\n' || *p == '\r' || *p == '\v' ||
                       *p == '\f' ||
                       ((unsigned char)p[0] == 0xC2 &&
                        (unsigned char)p[1] == 0x85)) {
                /* Whitespace controls and NEL U+0085 copied
                 * metadata carries are blanks, like NBSP. */
                *w++ = ' ';
                if ((unsigned char)*p == 0xC2) p++;
            } else if (picco_search_ctrl_len(p, 2)) {
                /* Other C0/DEL/C1 controls are invisible junk:
                 * drop, so "One<DEL>Piece" groups as OnePiece
                 * and a leading control never reaches the title. */
                p += picco_search_ctrl_len(p, 2) - 1;
            } else {
                *w++ = *p == '_' ? ' ' : *p;
            }
        }
        *w = '\0';
    }

    /* A parent folder that itself parses ("Gantz Color Ban" is plain, but
     * "Series Vol.2" happens) contributes its series part only. */
    char parent[96] = "";
    if (parent_series && parent_series[0] && !is_generic_parent(parent_series)) {
        picco_lib_parsed_t pp;
        /* Avoid recursion depth surprises: parents are plain folder names,
         * parse them with no parent of their own. */
        picco_lib_parse_name(parent_series, NULL, kind, &pp);
        copy_str(parent, sizeof(parent), pp.series[0] ? pp.series : pp.title);
        if (is_generic_parent(parent)) parent[0] = '\0';
    }

    /* Markers first or tags first? "(Series #2)" sets chapter, and tag
     * handling wants to know whether markers exist, so peek cheaply. */
    char probe[256];
    copy_str(probe, sizeof(probe), work);
    static const char *const vol_words[] = {"volume", "vol", "v"};
    static const char *const ch_words[] = {"chapter", "ch", "c"};
    bool has_vol_marker = extract_marker(probe, vol_words, 3) >= 0;
    bool has_ch_marker = extract_marker(probe, ch_words, 3) >= 0;
    bool has_markers = has_vol_marker || has_ch_marker;

    extract_tags(work, out, has_markers);

    /* Extra/Omake/Special bucket is manga-only: a book titled
     * "A Special Day" is a title, not a special chapter. */
    bool special = kind != PICCO_LIB_KIND_BOOK &&
                   extract_special(work, !has_ch_marker);

    size_t marker_start = SIZE_MAX, marker_end = 0, sp_start, sp_end;
    int32_t vol = extract_marker_span(work, vol_words, 3, &sp_start, &sp_end);
    if (vol >= 0) {
        out->vol_x100 = vol;
        if (sp_start < marker_start) marker_start = sp_start;
        if (sp_end > marker_end) marker_end = sp_end;
    }
    int32_t ch = extract_marker_span(work, ch_words, 3, &sp_start, &sp_end);
    if (ch >= 0) {
        if (out->chapter_x100 < 0) out->chapter_x100 = ch;
        if (sp_start < marker_start) marker_start = sp_start;
        if (sp_end > marker_end) marker_end = sp_end;
    }
    /* Duplicate markers ("Ch 1 Ch 2"): blank the rest so the second
     * marker does not pollute the series; first value wins. */
    while (extract_marker_span(work, vol_words, 3, &sp_start, &sp_end) >= 0)
        if (sp_end > marker_end) marker_end = sp_end;
    while (extract_marker_span(work, ch_words, 3, &sp_start, &sp_end) >= 0)
        if (sp_end > marker_end) marker_end = sp_end;

    /* "#001" / "# 001" chapter. */
    if (out->chapter_x100 < 0) {
        char *hash = strchr(work, '#');
        if (hash) {
            char *num = hash + 1;
            while (*num == ' ') num++;
            int32_t val;
            size_t used = parse_number_x100(num, &val);
            if (used) {
                out->chapter_x100 = val;
                size_t end = (size_t)(num - work) + used;
                /* "#1-3" range bundle: same tail blanking as markers. */
                if (work[end] == '-') {
                    int32_t tail;
                    size_t tail_used =
                        parse_number_x100(work + end + 1, &tail);
                    if (tail_used &&
                        !isalpha((unsigned char)work[end + 1 + tail_used]))
                        end += 1 + tail_used;
                }
                if (marker_start == SIZE_MAX)
                    marker_start = (size_t)(hash - work);
                if (end > marker_end) marker_end = end;
                blank_span(work, (size_t)(hash - work), end);
            }
        }
    }

    /* "Series Ch.1 - Chapter Title": a dash AFTER the marker starts
     * the chapter title, not the series. Mark it with a sentinel
     * that survives clean() so the remainder split below can tell it
     * from a series-internal dash ("Series - Subtitle Ch.1"). */
    bool title_dash = false;
    if (marker_end > 0) {
        char *dash = strstr(work + marker_end, " - ");
        if (dash && dash[3]) {
            dash[1] = '\x01';
            title_dash = true;
        }
    }

    clean(work);

    /* Bare numeric chapter folder ("001", "010.5") inside a series
     * folder: the number is the chapter, parent names the series.
     * Without a parent it stays a title so the item is never nameless. */
    if (out->chapter_x100 < 0 && kind == PICCO_LIB_KIND_MANGA && parent[0]) {
        int32_t val;
        size_t used = parse_number_x100(work, &val);
        if (used && work[used] == '\0') {
            out->chapter_x100 = val;
            work[0] = '\0';
        }
    }

    /* "001 - Title": leading number is the chapter, rest is its title.
     * Not for books: "1984 - A Novel" is a title, not chapter 1984. */
    bool leading_chapter_title = false;
    if (out->chapter_x100 < 0 && kind != PICCO_LIB_KIND_BOOK &&
        isdigit((unsigned char)work[0])) {
        int32_t val;
        size_t used = parse_number_x100(work, &val);
        const char *rest = work + used;
        while (*rest == ' ') rest++;
        if (used && rest[0] == '-' && rest[1] == ' ' && rest[2]) {
            out->chapter_x100 = val;
            memmove(work, rest + 2, strlen(rest + 2) + 1);
            clean(work);
            leading_chapter_title = true;
        }
    }

    /* "Series - 001 - Chapter Title": dash-number-dash is a titled
     * chapter. Without this the whole name stayed one title with no
     * series/chapter, so titled chapters grouped apart and sorted
     * by name. Padded or small numbers only, like the bare trailing
     * number below, so a year between dashes stays title text. */
    if (out->chapter_x100 < 0 && kind != PICCO_LIB_KIND_BOOK &&
        !leading_chapter_title) {
        for (char *d = work + 1; *d; d++) {
            if (d[0] != ' ' || d[1] != '-' || d[2] != ' ') continue;
            int32_t val;
            size_t used = parse_number_x100(d + 3, &val);
            if (!used) continue;
            const char *rest = d + 3 + used;
            if (rest[0] != ' ' || rest[1] != '-' || rest[2] != ' ' ||
                !rest[3])
                continue;
            bool padded = d[3] == '0' && isdigit((unsigned char)d[4]);
            if (!padded && val >= 100000) continue; /* year-like */
            bool letters = false;
            for (char *q = work; q < d; q++)
                if (isalpha((unsigned char)*q) ||
                    (unsigned char)*q >= 0x80)
                    letters = true;
            if (!letters) continue;
            out->chapter_x100 = val;
            *d = '\0';
            clean(work);
            if (!out->series[0] && work[0])
                copy_str(out->series, sizeof(out->series), work);
            memmove(work, rest + 3, strlen(rest + 3) + 1);
            clean(work);
            leading_chapter_title = true;
            break;
        }
    }

    /* "Series - 001.5": trailing number after a dash (not books:
     * "Title - 1984" keeps its year). */
    if (out->chapter_x100 < 0 && kind != PICCO_LIB_KIND_BOOK &&
        !leading_chapter_title) {
        char *dash = NULL;
        for (char *d = work + 1; *d; d++) {
            if (*d != '-' || d[-1] != ' ') continue; /* bare range handled below */
            const char *n0 = d + 1;
            while (*n0 == ' ') n0++;
            int32_t v0;
            size_t u0 = parse_number_x100(n0, &v0);
            if (!u0) continue;
            if (n0[u0] == '\0') { dash = d; break; }
            if (n0[u0] == '-') {
                int32_t t0;
                size_t tu0 = parse_number_x100(n0 + u0 + 1, &t0);
                if (tu0 && n0[u0 + 1 + tu0] == '\0') { dash = d; break; }
            }
        }
        if (dash && dash > work) {
            const char *num = dash + 1;
            while (*num == ' ') num++;
            int32_t val;
            size_t used = parse_number_x100(num, &val);
            /* Range bundle "Series - 001-003": first number wins. */
            bool range = false;
            if (used && num[used] == '-') {
                int32_t tail;
                size_t tu = parse_number_x100(num + used + 1, &tail);
                range = tu && num[used + 1 + tu] == '\0';
            }
            if (used && (num[used] == '\0' || range)) {
                out->chapter_x100 = val;
                *dash = '\0';
                clean(work);
            }
        }
    }

    /* Manga shelf only: "Series 001" bare trailing number. Padded or
     * small numbers only, so a year-like tail stays in the title. */
    if (out->chapter_x100 < 0 && kind == PICCO_LIB_KIND_MANGA &&
        !leading_chapter_title) {
        size_t len = strlen(work);
        size_t start = len;
        /* Split chapter "Series 100a": step over the glued letter
         * so the scan reaches the digits. */
        if (len > 1 && isalpha((unsigned char)work[len - 1]) &&
            isdigit((unsigned char)work[len - 2]))
            start = len - 1;
        while (start > 0 && (isdigit((unsigned char)work[start - 1]) ||
                             work[start - 1] == '.'))
            start--;
        /* Range bundle "Series 001-003": step over "-003" to 001. */
        if (start > 1 && work[start - 1] == '-' &&
            isdigit((unsigned char)work[start - 2])) {
            size_t s2 = start - 1;
            while (s2 > 0 && (isdigit((unsigned char)work[s2 - 1]) ||
                              work[s2 - 1] == '.'))
                s2--;
            if (s2 > 0 && work[s2 - 1] == ' ') start = s2;
        }
        if (start > 0 && start < len && work[start - 1] == ' ') {
            int32_t val;
            size_t used = parse_number_x100(work + start, &val);
            bool padded = work[start] == '0' && isdigit((unsigned char)work[start + 1]);
            bool range_tail = used && work[start + used] == '-';
            if (used && (start + used == len || range_tail) &&
                (padded || val < 100000 || parent[0])) {
                /* Require some letters before it: a bare "001" folder is
                 * a chapter of the parent series, handled below. */
                bool letters = false;
                for (size_t i = 0; i < start; i++)
                    if (isalpha((unsigned char)work[i]) ||
                        (unsigned char)work[i] >= 0x80)
                        letters = true;
                if (letters) {
                    out->chapter_x100 = val;
                    work[start] = '\0';
                    clean(work);
                }
            }
        }
    }

    if (special) {
        out->flags |= PICCO_LIB_F_SPECIAL;
        int32_t base_ch = out->chapter_x100 >= 0 ? out->chapter_x100 : 0;
        out->chapter_x100 = PICCO_LIB_SPECIAL_BASE_X100 + base_ch;
    }

    bool have_chapter = out->chapter_x100 >= 0;
    bool have_vol = out->vol_x100 >= 0;

    if (leading_chapter_title) {
        copy_str(out->title, sizeof(out->title), work);
        if (!out->series[0] && parent[0])
            copy_str(out->series, sizeof(out->series), parent);
    } else if (have_chapter || have_vol) {
        char *sentinel = title_dash ? strchr(work, '\x01') : NULL;
        if (sentinel) {
            /* "Series Ch.1 - Chapter Title" / "Vol.01 Ch.1 - Title"
             * in a series folder: left of the post-marker dash is
             * the series (or empty), right is the chapter title.
             * Previously the whole remainder became the series, so
             * titled chapters sorted by title and each formed its
             * own index series group. */
            *sentinel = '\0';
            char *title = sentinel + 1;
            clean(work);
            clean(title);
            if (!out->series[0]) {
                if (parent[0])
                    copy_str(out->series, sizeof(out->series), parent);
                else if (work[0])
                    copy_str(out->series, sizeof(out->series), work);
            }
            if (title[0]) copy_str(out->title, sizeof(out->title), title);
            work[0] = '\0'; /* consumed; skip generic remainder below */
        } else if (parent[0] && work[0] && marker_start <= 2 &&
                   strcmp(work, parent) != 0 && !out->series[0]) {
            /* Marker led the name ("Ch.0001 Zebra Title" in the
             * series folder): remainder is the chapter title. */
            copy_str(out->series, sizeof(out->series), parent);
            copy_str(out->title, sizeof(out->title), work);
            work[0] = '\0';
        } else if (kind == PICCO_LIB_KIND_BOOK && !out->series[0] &&
                   !out->author[0] && strstr(work, " - ")) {
            /* "Author - Series Vol.1": dash before the marker splits
             * author from series (the tag path already did this). */
            char *dash = strstr(work, " - ");
            if (dash > work + 1 && dash[3] &&
                !numeric_prefix(work, dash) && !all_numeric(dash + 3)) {
                *dash = '\0';
                char *series = dash + 3;
                clean(work);
                clean(series);
                copy_str(out->author, sizeof(out->author), work);
                copy_str(out->series, sizeof(out->series), series);
                work[0] = '\0';
            }
        }
        /* Remainder names the series; a bare chapter takes the parent. */
        if (!out->series[0] && work[0])
            copy_str(out->series, sizeof(out->series), work);
        if (!out->series[0] && parent[0])
            copy_str(out->series, sizeof(out->series), parent);
        /* work was consumed as the series (or was empty): no title. But
         * if the series came from a "(Series #n)" tag, work is the book
         * title and must survive ("Author - Title (Series #2)"). */
        if (work[0] && strcmp(work, out->series) != 0) {
            char *dash = (kind == PICCO_LIB_KIND_BOOK && !out->author[0])
                             ? strstr(work, " - ")
                             : NULL;
            if (dash && dash > work + 1 && dash[3] &&
                !numeric_prefix(work, dash) &&
                !all_numeric(dash + 3)) {
                *dash = '\0';
                char *title = dash + 3;
                clean(work);
                clean(title);
                copy_str(out->author, sizeof(out->author), work);
                copy_str(out->title, sizeof(out->title), title);
            } else {
                copy_str(out->title, sizeof(out->title), work);
            }
        }
    } else if (kind == PICCO_LIB_KIND_BOOK && !out->author[0]) {
        /* "Author - Title". Only the first dash, and only when both
         * sides are non-trivial, so hyphenated titles survive. */
        char *dash = strstr(work, " - ");
        if (dash && dash > work + 1 && dash[3] &&
            !numeric_prefix(work, dash) && !all_numeric(dash + 3)) {
            *dash = '\0';
            char *title = dash + 3;
            clean(work);
            clean(title);
            copy_str(out->author, sizeof(out->author), work);
            copy_str(out->title, sizeof(out->title), title);
        } else {
            copy_str(out->title, sizeof(out->title), work);
        }
        if (!out->series[0] && parent[0])
            copy_str(out->series, sizeof(out->series), parent);
    } else {
        copy_str(out->title, sizeof(out->title), work);
        if (!out->series[0] && parent[0])
            copy_str(out->series, sizeof(out->series), parent);
    }

    if (!out->title[0] && !out->series[0]) {
        /* Nothing parsed at all (e.g. name was only a tag): fall back to
         * the cleaned basename so the item is never nameless. */
        char fb[256];
        copy_base(fb, sizeof(fb), base);
        clean(fb);
        copy_str(out->title, sizeof(out->title), fb);
    }

    if (out->series[0]) out->flags |= PICCO_LIB_F_HAS_SERIES;
    if (have_vol) out->flags |= PICCO_LIB_F_HAS_VOL;
    if (out->chapter_x100 >= 0) out->flags |= PICCO_LIB_F_HAS_CHAPTER;
}

size_t picco_lib_series_key(const char *series, char *out, size_t cap)
{
    if (!cap) return 0;
    out[0] = '\0';
    if (!series) return 0;
    size_t w = 0;
    bool pending_space = false;
    for (const char *p = series; *p; p++) {
        unsigned char c = (unsigned char)*p;
        /* Fold accented Latin to its base letter, drop combining
         * marks, and fold apostrophes the way search does — the
         * same folds search applies, so "Pokemon"/"Pok\xc3\xa9mon"
         * folders from different sources group as one series
         * instead of splitting in two. */
        if (c >= 0x80) {
            /* Every Unicode separator search knows (NBSP, en/em
             * dash, curly quotes, ideographic space, ...): a word
             * break like ASCII space/'-', so a raw folder name
             * keyed here groups with its hyphen/space spelling
             * instead of splitting. ASCII separators fall through
             * to the pending_space else below; the apostrophe
             * check after this must still see ASCII '\''. */
            size_t sl = picco_search_sep_len(p, 3);
            if (sl) {
                pending_space = true;
                p += sl - 1;
                continue;
            }
        }
        if (picco_search_combining(p, 2)) {
            p++;                    /* decomposed accent: no key byte */
            continue;
        }
        size_t alen = picco_search_apos_len(p, 3);
        if (alen) {
            /* Between letters the apostrophe joins, as in search
             * ("dont" finds Don't): "JoJo's"/"JoJos" and
             * "Don't"/"Dont" folders are one series, not two.
             * At a word edge it stays a separator. */
            bool between = p > series &&
                           picco_search_letterish(p[-1]) &&
                           picco_search_letterish(p[alen]);
            if (!between) pending_space = true;
            p += alen - 1;
            continue;
        }
        size_t used = 1;
        /* Accented Latin (2 bytes), fullwidth ASCII (3 bytes,
         * Ｏｎｅ Ｐｉｅｃｅ folders) and circled/superscript/
         * subscript digits (E2/C2 lead: "One Piece ①") fold to
         * the ASCII spelling, digits included, so the spellings
         * group as one. Other E2/C2 chars return used 1 and keep
         * their raw bytes below. */
        char base = ((c >= 0xC3 && c <= 0xC5) || c == 0xEF ||
                     c == 0xE2 || c == 0xC2)
                        ? picco_search_base(p, 3, &used) : 0;
        if (used > 1 && ((base >= 'a' && base <= 'z') ||
                         (base >= '0' && base <= '9'))) {
            if (pending_space && w > 0 && w + 1 < cap) out[w++] = ' ';
            pending_space = false;
            if (w + 1 < cap) out[w++] = base;
            p += used - 1;          /* consumed the extra bytes too */
        } else if (isalnum(c)) {
            if (pending_space && w > 0 && w + 1 < cap) out[w++] = ' ';
            pending_space = false;
            if (w + 1 < cap) out[w++] = (char)tolower(c);
        } else if (c >= 0x80) {
            /* Keep other UTF-8 bytes verbatim so non-Latin series
             * still group. */
            if (pending_space && w > 0 && w + 1 < cap) out[w++] = ' ';
            pending_space = false;
            if (w + 1 < cap) out[w++] = (char)c;
        } else {
            pending_space = true;
        }
    }
    out[w] = '\0';
    if (strncmp(out, "the ", 4) == 0) {
        memmove(out, out + 4, strlen(out + 4) + 1);
        w -= 4;
    }
    return w;
}

uint32_t picco_lib_series_id(const char *series)
{
    char key[96];
    size_t n = picco_lib_series_key(series, key, sizeof(key));
    if (!n) {
        /* Punctuation-only series ("!!!"): key is empty but it is
         * still a series; hash the raw name so it groups instead
         * of reading as standalone (id 0). */
        if (!series || !series[0]) return 0;
        copy_str(key, sizeof(key), series);
        n = strlen(key);
    }
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        h ^= (unsigned char)key[i];
        h *= 16777619u;
    }
    return h ? h : 1;
}

static void fmt_x100(char *dst, size_t cap, int32_t v)
{
    int32_t whole = v / 100, frac = v % 100;
    if (frac == 0) {
        /* small local itoa; avoids printf format-truncation warnings */
        char tmp[16];
        int i = 0;
        if (whole == 0) tmp[i++] = '0';
        char rev[16];
        int r = 0;
        while (whole > 0) {
            rev[r++] = (char)('0' + whole % 10);
            whole /= 10;
        }
        while (r > 0) tmp[i++] = rev[--r];
        tmp[i] = '\0';
        copy_str(dst, cap, tmp);
        return;
    }
    char whole_s[16];
    fmt_x100(whole_s, sizeof(whole_s), whole * 100);
    char tmp[24];
    size_t w = strlen(whole_s);
    copy_str(tmp, sizeof(tmp), whole_s);
    if (w + 1 < sizeof(tmp)) {
        tmp[w++] = '.';
        tmp[w++] = (char)('0' + frac / 10);
        if (frac % 10) tmp[w++] = (char)('0' + frac % 10);
        tmp[w] = '\0';
    }
    copy_str(dst, cap, tmp);
}

bool picco_lib_chapter_label(const picco_lib_parsed_t *p, char *out, size_t cap)
{
    if (!cap) return false;
    out[0] = '\0';
    if (!p) return false;
    char buf[48] = "";
    size_t w = 0;
    if (p->vol_x100 >= 0) {
        char num[16];
        fmt_x100(num, sizeof(num), p->vol_x100);
        copy_str(buf + w, sizeof(buf) - w, "Vol. ");
        w = strlen(buf);
        copy_str(buf + w, sizeof(buf) - w, num);
        w = strlen(buf);
    }
    if (p->flags & PICCO_LIB_F_SPECIAL) {
        if (w) {
            copy_str(buf + w, sizeof(buf) - w, " ");
            w = strlen(buf);
        }
        copy_str(buf + w, sizeof(buf) - w, "Extra");
        w = strlen(buf);
        int32_t extra = p->chapter_x100 - PICCO_LIB_SPECIAL_BASE_X100;
        if (extra > 0) {
            char num[16];
            fmt_x100(num, sizeof(num), extra);
            copy_str(buf + w, sizeof(buf) - w, " ");
            w = strlen(buf);
            copy_str(buf + w, sizeof(buf) - w, num);
        }
    } else if (p->chapter_x100 >= 0) {
        char num[16];
        fmt_x100(num, sizeof(num), p->chapter_x100);
        if (w) {
            copy_str(buf + w, sizeof(buf) - w, " ");
            w = strlen(buf);
        }
        copy_str(buf + w, sizeof(buf) - w, "Ch. ");
        w = strlen(buf);
        copy_str(buf + w, sizeof(buf) - w, num);
    }
    if (!buf[0] || cap <= strlen(buf)) {
        out[0] = '\0';
        return false;
    }
    copy_str(out, cap, buf);
    return true;
}

bool picco_lib_listable(const char *name, bool is_dir)
{
    if (!name || !name[0]) return false;
    if (name[0] == '.') return false;   /* hidden / AppleDouble "._x" */
    if (is_dir) return true;
    static const char *const junk_names[] = {
        "thumbs.db", "desktop.ini", ".ds_store", "ehthumbs.db",
    };
    for (size_t i = 0; i < sizeof(junk_names) / sizeof(junk_names[0]); i++)
        if (ci_equal(name, junk_names[i])) return false;
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name) return true;   /* extensionless: keep */
    static const char *const junk_exts[] = {
        /* art / pages (a chapter folder is the unit, not its pages) */
        ".jpg", ".jpeg", ".jfif", ".jpe", ".png", ".bmp", ".gif",
        ".webp", ".raw",
        ".tiff", ".tif", ".avif", ".heic", ".heif", ".svg", ".jxl",
        ".lnk", ".url",
        /* metadata sidecars */
        ".opf", ".nfo", ".srt", ".xml", ".json", ".ini", ".db",
        /* partial / temp / backup copies of a download or state file */
        ".part", ".tmp", ".bak", ".crdownload", ".download",
    };
    size_t len = strlen(name);
    for (size_t i = 0; i < sizeof(junk_exts) / sizeof(junk_exts[0]); i++) {
        size_t el = strlen(junk_exts[i]);
        if (len > el && ci_equal_n(name + len - el, junk_exts[i], el))
            return false;
    }
    return true;
}

bool picco_lib_cover_art(const char *name)
{
    if (!name || !name[0]) return false;
    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    size_t len = strlen(base);
    static const char *const stems[] = {
        "cover", "folder", "poster", "front", "back", "thumb",
        "thumbnail", "spine", "banner", "artwork",
    };
    for (size_t s = 0; s < sizeof(stems) / sizeof(stems[0]); s++) {
        size_t sl = strlen(stems[s]);
        if (len <= sl) continue;
        char next = base[sl];
        if (ci_equal_n(base, stems[s], sl) &&
            (next == '.' || next == '-' || next == '_' ||
             next == ' ' || (next >= '0' && next <= '9')))
            return true;
    }
    return false;
}

int picco_lib_page_first(int count, int per)
{
    (void)count; (void)per;
    return 0;
}

int picco_lib_page_latest(int count, int per)
{
    if (count <= 0 || per <= 0) return 0;
    return ((count - 1) / per) * per;
}
