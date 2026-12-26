/* MangaDex slice 1a pure core — see picco_mangadex.h. */
#include "picco_mangadex.h"
#include "picco_sd.h"

#include <stdio.h>
#include <string.h>

static int32_t chapter_x1000(const char *s);

/* Trim leading/trailing space/tab/CR/LF in place. */
static void md_trim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n-1]=='\n'||s[n-1]=='\r'||s[n-1]==' '||s[n-1]=='\t'))
        s[--n] = '\0';
    size_t i = 0;
    while (s[i]==' '||s[i]=='\t') i++;
    if (i) memmove(s, s+i, strlen(s+i)+1);
}

/* Is candidate a better release of the same chapter than current? */
static bool better(const picco_md_chapter_t *cand,
                   const picco_md_chapter_t *cur)
{
    bool cand_dl = !cand->external && cand->pages > 0;
    bool cur_dl = !cur->external && cur->pages > 0;
    if (cand_dl != cur_dl) return cand_dl;
    return cand->pages > cur->pages;
}

/* The volume label chapter_folder puts in the download folder:
 * pure-digit volumes zero-padded ("01" and "1" both "01"), decimal
 * spellings normalized the same way ("1.0" is "01", "01.50" is
 * "1.5" — the folder a plain "1.5" already uses), anything else
 * through safe_name. Shared so dedupe identity is exactly folder
 * identity: without the decimal case, Vol.1 and Vol.1.0 Ch.1 both
 * survived dedupe and downloaded as two chapters. */
static void volume_folder_label(const char *volume, char *out, size_t cap)
{
    const char *p = volume;
    int vol = 0;
    bool digits = false;
    while (*p >= '0' && *p <= '9') {
        digits = true;
        vol = vol * 10 + (*p - '0');
        if (vol > 99999) goto safe;
        p++;
    }
    if (!digits && *p) goto safe;
    if (*p == '\0') { /* pure digit (or empty, as before: "00") */
        snprintf(out, cap, "%02d", vol);
        return;
    }
    if (*p != '.') goto safe;
    const char *frac = ++p;
    while (*p >= '0' && *p <= '9') p++;
    if (*p) goto safe;
    while (p > frac && p[-1] == '0') p--; /* "50" -> "5", "0" -> "" */
    if (p == frac) { /* "1.0" / "1." is volume 1 */
        snprintf(out, cap, "%02d", vol);
        return;
    }
    if ((size_t)(p - frac) > 9) goto safe; /* label must fit cap */
    snprintf(out, cap, "%d.%.*s", vol, (int)(p - frac), frac);
    return;
safe:
    picco_md_safe_name(volume, out, cap);
}

/* Volumes match when both are present and map to the same download
 * folder label (case-insensitive: FAT is); a missing volume on
 * either side also matches, because releases often omit it.
 * Vol.1 Ch.1 vs Vol.2 Ch.1 do NOT match: volume-restarted numbering
 * makes them different chapters. Raw strcmp here let "Part 1" /
 * "Part  1" and "Unknown" / "?" survive dedupe as two chapters
 * sharing one folder, so the second download overwrote the first. */
static bool volume_matches(const char *a, const char *b, bool exact_only)
{
    if (!a[0] || !b[0]) return !exact_only;
    char la[16], lb[16];
    volume_folder_label(a, la, sizeof(la));
    volume_folder_label(b, lb, sizeof(lb));
    for (size_t i = 0;; i++) {
        unsigned char ca = (unsigned char)la[i];
        unsigned char cb = (unsigned char)lb[i];
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return false;
        if (!ca) return true;
    }
}

size_t picco_md_dedupe_chapters(picco_md_chapter_t *ch, size_t count)
{
    if (!ch) return 0;
    /* Chapter/volume arrive raw from the API: "1 " vs " 1" survived
     * dedupe as two chapters yet mapped to the same download folder
     * (second download overwrote/opened the first's pages), and
     * "10 " is non-numeric to chapter_x1000 so it sorted after 11
     * with the oneshots. Trim once here — dedupe always runs before
     * sort/folder naming, so this covers parse and cached lists. */
    for (size_t i = 0; i < count; i++) {
        /* Invisible blanks/controls ride chapter/volume too, not
         * just titles: "1<NBSP>" vs "<ZWSP>1" (volume) survived as
         * duplicate rows in Vol.1/Vol.01 folders, "<ZWSP>10" sorted
         * with the oneshots, and a ZWSP-only chapter became a
         * "Ch.Unknown" extra instead of a oneshot. clean_str reads
         * space-like blanks as a space and drops the rest; trim
         * then removes the padding. */
        picco_md_clean_str(ch[i].chapter);
        picco_md_clean_str(ch[i].volume);
        md_trim(ch[i].chapter);
        md_trim(ch[i].volume);
    }
    size_t out = 0;
    for (size_t i = 0; i < count; i++) {
        /* The exact same release listed twice (feed overlap) is one
         * chapter, oneshot or not: keep the better copy. */
        if (ch[i].id[0]) {
            size_t dup = out;
            for (size_t j = 0; j < out; j++)
                if (strcmp(ch[j].id, ch[i].id) == 0) { dup = j; break; }
            if (dup < out) {
                if (better(&ch[i], &ch[dup])) {
                    /* Same inherit rule as the slot path below: the
                     * slot may have adopted a volume from a labelled
                     * release, and the better copy of this release
                     * dropping it re-opens the slot to another
                     * volume's same-number chapter. */
                    char vol[sizeof(ch[dup].volume)];
                    memcpy(vol, ch[dup].volume, sizeof(vol));
                    ch[dup] = ch[i];
                    if (!ch[dup].volume[0])
                        memcpy(ch[dup].volume, vol, sizeof(vol));
                } else if (!ch[dup].volume[0] && ch[i].volume[0]) {
                    memcpy(ch[dup].volume, ch[i].volume,
                           sizeof(ch[dup].volume));
                }
                continue;
            }
        }
        if (ch[i].chapter[0] == '\0') { /* oneshot: never collapsed */
            ch[out++] = ch[i];
            continue;
        }
        size_t slot = out;
        int32_t ix = chapter_x1000(ch[i].chapter);
        /* Prefer an exact-volume slot; only fall back to a slot (or a
         * candidate) with no volume, so an unlabelled release cannot
         * swallow two different volumes' chapters. */
        for (int pass = 0; pass < 2 && slot == out; pass++) {
            for (size_t j = 0; j < out; j++) {
                int32_t jx = chapter_x1000(ch[j].chapter);
                bool same = (ix >= 0 && jx >= 0)
                                ? ix == jx
                                : strcmp(ch[j].chapter, ch[i].chapter) == 0 &&
                                  strcmp(ch[j].title, ch[i].title) == 0;
                /* Named extras: same label, different titles are
                 * different chapters, not releases. */
                if (same &&
                    volume_matches(ch[j].volume, ch[i].volume, pass == 0)) {
                    slot = j;
                    break;
                }
            }
        }
        if (slot == out) {
            ch[out++] = ch[i];
        } else if (better(&ch[i], &ch[slot])) {
            /* A winning unlabelled release inherits the slot's
             * volume: dropping it re-opens the slot to another
             * volume's same-number chapter (which then collapses
             * into this one and vanishes) and loses the folder's
             * Vol. prefix. Mirror of the adopt-on-lose below. */
            char vol[sizeof(ch[slot].volume)];
            memcpy(vol, ch[slot].volume, sizeof(vol));
            ch[slot] = ch[i];
            if (!ch[slot].volume[0])
                memcpy(ch[slot].volume, vol, sizeof(vol));
        } else if (!ch[slot].volume[0] && ch[i].volume[0]) {
            /* Adopt the volume even when this release loses, so the
             * slot stops matching other volumes' same-number chapter. */
            memcpy(ch[slot].volume, ch[i].volume,
                   sizeof(ch[slot].volume));
        }
    }
    return out;
}

/* Chapter number x1000, or -1 when not numeric. "10.5" -> 10500.
 * Three decimals kept: "10.005" is a different chapter from "10",
 * and collapsing them overwrote one folder with the other. A
 * trailing dot with no digits ("10.") is not numeric. */
static int32_t chapter_x1000(const char *s)
{
    if (!s || !*s) return -1;
    int32_t whole = 0;
    bool any = false;
    while (*s >= '0' && *s <= '9') {
        whole = whole * 10 + (*s - '0');
        if (whole > 100000) return -1;
        s++;
        any = true;
    }
    if (!any) return -1;
    int32_t frac = 0;
    if (*s == '.') {
        s++;
        int digits = 0;
        while (*s >= '0' && *s <= '9' && digits < 3) {
            frac = frac * 10 + (*s - '0');
            s++;
            digits++;
        }
        if (!digits) return -1; /* "10." keeps its own folder */
        while (digits++ < 3) frac *= 10;
        if (*s >= '0' && *s <= '9') return -1; /* >3 decimals: named */
    }
    if (*s != '\0') return -1;
    return whole * 1000 + frac;
}

/* Total order on volumes: numeric by value, then non-numeric
 * labels by name, then missing last. Comparing only when both
 * labelled was non-transitive; missing-as-0 put unlabelled
 * chapters before Vol.1. */
static int volume_cmp(const char *a, const char *b)
{
    int32_t ax = chapter_x1000(a);
    int32_t bx = chapter_x1000(b);
    int ac = ax >= 0 ? 0 : (a[0] ? 1 : 2);
    int bc = bx >= 0 ? 0 : (b[0] ? 1 : 2);
    if (ac != bc) return ac < bc ? -1 : 1;
    if (ac == 0) return ax < bx ? -1 : (ax > bx ? 1 : 0);
    if (ac == 1) return strcmp(a, b);
    return 0;
}

/* Volume-restarted numbering (Vol.1 Ch.1, Vol.2 Ch.1, ...) is the
 * only case where volume outranks chapter number. Detect it by a
 * numeric chapter repeating under two distinct non-empty volumes
 * ("01" and "1" are the same volume). Continuous numbering keeps
 * chapter order even when some releases omit the volume. */
static bool volume_restarted(const picco_md_chapter_t *ch, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        int32_t ix = chapter_x1000(ch[i].chapter);
        if (ix < 0 || !ch[i].volume[0]) continue;
        for (size_t j = i + 1; j < count; j++) {
            if (!ch[j].volume[0]) continue;
            if (chapter_x1000(ch[j].chapter) == ix &&
                !volume_matches(ch[i].volume, ch[j].volume, true))
                return true;
        }
    }
    return false;
}

/* Is a strictly before b? Numeric chapters first; volume-first only
 * for volume-restarted numbering, otherwise chapter number with
 * volume as tie-break; oneshots/non-numeric last, stable. */
static bool chapter_before(const picco_md_chapter_t *a,
                           const picco_md_chapter_t *b,
                           bool volume_first)
{
    int32_t ax = chapter_x1000(a->chapter);
    int32_t bx = chapter_x1000(b->chapter);
    if (ax < 0 || bx < 0) return ax >= 0 && bx < 0;
    int vc = volume_cmp(a->volume, b->volume);
    if (volume_first && vc != 0) return vc < 0;
    if (ax != bx) return ax < bx;
    return vc < 0;
}

void picco_md_sort_chapters(picco_md_chapter_t *ch, size_t count)
{
    if (!ch) return;
    bool volume_first = volume_restarted(ch, count);
    /* Insertion sort: chapter lists are small and stability matters. */
    for (size_t i = 1; i < count; i++) {
        picco_md_chapter_t key = ch[i];
        size_t j = i;
        while (j > 0 && chapter_before(&key, &ch[j - 1], volume_first)) {
            ch[j] = ch[j - 1];
            j--;
        }
        ch[j] = key;
    }
}

/* Invisible-blank sequence at p: length in bytes, or 0. *space is
 * set when it reads as a space (NBSP, narrow NBSP, Ogham space,
 * the U+2000-200A typographic spaces, line/paragraph separators,
 * medium math and ideographic space) rather
 * than dropping (ZWSP, BOM, word joiner, soft hyphen, bidi marks
 * and embedding/isolate controls, Mongolian vowel separator).
 * ZWNJ/ZWJ are not blanks. p[2] is read only when p[1] matched, so
 * a sequence cut off by the NUL is never read past. An ideographic-
 * space-only title counted as usable and shadowed the real
 * localized title with a blank series; an LRM-only group credit
 * invented an invisible "[‎]" folder differing from no-group. */
static size_t md_invisible_len(const unsigned char *p, bool *space)
{
    *space = false;
    if (p[0] == 0xC2 && p[1] == 0xA0) { *space = true; return 2; }
    if (p[0] == 0xC2 && p[1] == 0xAD) return 2;
    /* C1 controls (U+0080-009F): invisible/tofu like the rest;
     * NEL (U+0085) is a line break, so it reads as a space. A
     * C1-only title counted usable and shadowed the real one. */
    if (p[0] == 0xC2 && p[1] >= 0x80 && p[1] <= 0x9F) {
        *space = p[1] == 0x85;
        return 2;
    }
    if (p[0] == 0xE1 && p[1] == 0xA0 && p[2] == 0x8E) return 3;
    /* Ogham space (U+1680) reads as a space like the rest; an
     * Ogham-only title counted usable and shadowed the real one,
     * and its folder differed from the plain-spaced twin. */
    if (p[0] == 0xE1 && p[1] == 0x9A && p[2] == 0x80) {
        *space = true;
        return 3;
    }
    if (p[0] == 0xE2 && p[1] == 0x80) {
        unsigned char b = p[2];
        /* LS/PS (U+2028/U+2029) are line breaks like NEL, so
         * they read as a space, not tofu mid-title. */
        if ((b >= 0x80 && b <= 0x8A) || b == 0xA8 || b == 0xA9 ||
            b == 0xAF) {
            *space = true;
            return 3;
        }
        if (b == 0x8B || b == 0x8E || b == 0x8F ||
            (b >= 0xAA && b <= 0xAE))
            return 3;
    }
    if (p[0] == 0xE2 && p[1] == 0x81) {
        unsigned char b = p[2];
        if (b == 0x9F) { *space = true; return 3; }
        /* Word joiner, invisible operators U+2061-2064, bidi
         * isolates and deprecated format controls U+206A-206F:
         * the Reddit/Dash News tables already drop these; here
         * they drew tofu and an operator-only title shadowed
         * the real localized one. */
        if ((b >= 0xA0 && b <= 0xA4) || (b >= 0xA6 && b <= 0xAF))
            return 3;
    }
    if (p[0] == 0xE3 && p[1] == 0x80 && p[2] == 0x80) {
        *space = true;
        return 3;
    }
    if (p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) return 3;
    /* Arabic letter mark U+061C, variation selectors
     * U+FE00-FE0F and interlinear anchors U+FFF9-FFFB: same
     * invisible class, same tofu/shadowing/folder-twin bug. */
    if (p[0] == 0xD8 && p[1] == 0x9C) return 2;
    if (p[0] == 0xEF && p[1] == 0xB8 && p[2] >= 0x80 && p[2] <= 0x8F)
        return 3;
    if (p[0] == 0xEF && p[1] == 0xBF && p[2] >= 0xB9 && p[2] <= 0xBB)
        return 3;
    return 0;
}

size_t picco_md_safe_name(const char *in, char *out, size_t cap)
{
    if (!out || cap == 0) return 0;
    size_t n = 0;
    bool pending_space = false;
    if (in) {
        for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
            unsigned char c = *p;
            /* Whitespace controls read as a space (clean_str does
             * the same for display) so the folder matches the
             * shown title instead of gluing "Foo\nBar" to FooBar. */
            if (c == '\n' || c == '\r' || c == '\v' || c == '\f') {
                pending_space = n > 0;
                continue;
            }
            if (c < 0x20 || c == 0x7f) continue;
            if (strchr("/\\:*?\"<>|", c)) continue;
            if (c == ' ' || c == '\t') {
                pending_space = n > 0;
                continue;
            }
            /* Invisible blanks API titles/groups carry: space-like
             * ones read as a space so the folder matches its
             * plain-spaced twin; the rest drop — a ZWSP-only name
             * must fall back to "Unknown", not an invisible folder.
             * ZWNJ/ZWJ keep their joining behaviour. */
            bool inv_space;
            size_t inv = md_invisible_len(p, &inv_space);
            if (inv) {
                if (inv_space) pending_space = n > 0;
                p += inv - 1; /* loop adds the last step */
                continue;
            }
            if (pending_space && n + 1 < cap) out[n++] = ' ';
            pending_space = false;
            if (n + 1 >= cap) break;
            out[n++] = (char)c;
        }
    }
    /* Drop a trailing incomplete UTF-8 sequence (truncation edge). */
    if (n > 0) {
        size_t k = n;
        while (k > 0 && ((unsigned char)out[k - 1] & 0xC0) == 0x80 &&
               n - k < 3)
            k--;
        if (k > 0) {
            unsigned char lead = (unsigned char)out[k - 1];
            size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                          : lead >= 0xC0 ? 2 : 1;
            if (want > 1 && n - (k - 1) < want) n = k - 1;
        } else if (((unsigned char)out[0] & 0xC0) == 0x80) {
            n = 0; /* nothing but continuation bytes */
        }
    }
    while (n > 0 && (out[n - 1] == '.' || out[n - 1] == ' ')) n--;
    size_t start = 0;
    while (start < n && (out[start] == '.' || out[start] == ' ')) start++;
    if (start > 0) {
        memmove(out, out + start, n - start);
        n -= start;
    }
    if (n == 0) {
        const char *fallback = "Unknown";
        size_t fl = strlen(fallback);
        if (fl >= cap) fl = cap - 1;
        memcpy(out, fallback, fl);
        n = fl;
    }
    /* A series literally called "Aux"/"CON" would make a folder
     * Windows can't create or show over USB drive mode. The '_'
     * must land on the base (before the first dot): appending it
     * to "con.txt" gives "con.txt_", whose base is still "con". */
    if (picco_fat_reserved_base(out, n)) {
        size_t base = 0;
        while (base < n && out[base] != '.') base++;
        while (base > 0 && out[base - 1] == ' ') base--;
        if (n + 1 < cap) {
            memmove(out + base + 1, out + base, n - base);
            out[base] = '_';
            n++;
        } else if (base < n) {
            out[base] = '_'; /* no room to insert: eat the dot */
        } else if (n > 0) {
            out[n - 1] = '_';
        }
    }
    out[n] = '\0';
    return n;
}

void picco_md_clean_str(char *s)
{
    if (!s) return;
    unsigned char *r = (unsigned char *)s, *w = r;
    while (*r) {
        bool space;
        size_t len = md_invisible_len(r, &space);
        if (len) {
            if (space) *w++ = ' ';
            r += len;
        } else if (*r == '\t' || *r == '\n' || *r == '\r' ||
                   *r == '\v' || *r == '\f') {
            /* A title's embedded newline/tab must not reach the
             * one-line display or glue the download folder. */
            *w++ = ' ';
            r++;
        } else if (*r < 0x20 || *r == 0x7f) {
            r++; /* other ASCII controls: drop, they draw as tofu */
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

bool picco_md_str_usable(const char *s)
{
    if (!s) return false;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        bool space;
        size_t len = md_invisible_len(p, &space);
        if (len) { p += len; continue; }
        /* Controls/DEL are not visible either: a control-only en
         * title must not shadow the real localized title. */
        if (*p > ' ' && *p != 0x7f)
            return true;
        p++;
    }
    return false;
}

/* True when safe_name would keep anything of s: not only stripped
 * punctuation, spaces, dots, controls or invisible blanks. A group
 * credit with nothing kept ("???", "   ") sanitizes to the
 * "Unknown" fallback, inventing a credit — and a folder that
 * differs from the same chapter's no-group folder, so a later
 * download duplicates the chapter instead of resuming it. */
static bool md_name_has_kept(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        bool space;
        size_t len = md_invisible_len(p, &space);
        if (len) { p += len; continue; }
        unsigned char c = *p++;
        if (c < 0x20 || c == 0x7f || c == ' ' || c == '\t' ||
            c == '.')
            continue;
        if (strchr("/\\:*?\"<>|", c)) continue;
        return true;
    }
    return false;
}

bool picco_md_chapter_folder(const picco_md_chapter_t *ch,
                             char *out, size_t cap)
{
    if (!ch || !out || cap == 0) return false;
    char group[48];
    picco_md_safe_name(ch->group, group, sizeof(group));
    bool has_group = md_name_has_kept(ch->group);
    int32_t cx = chapter_x1000(ch->chapter);

    /* "Vol.01 " prefix, or "" when the volume is unknown. Non-numeric
     * volumes pass through safe_name instead of atoi mangling. */
    char volpre[24] = "";
    if (ch->volume[0]) {
        char volbuf[16];
        volume_folder_label(ch->volume, volbuf, sizeof(volbuf));
        snprintf(volpre, sizeof(volpre), "Vol.%s ", volbuf);
    }

    /* Chapter part. Only an empty chapter is a oneshot: a named extra
     * ("extra", "10a") keeps its name so two extras from one group do
     * not download into the same folder and overwrite each other. */
    char chpart[80];
    if (cx >= 0 && cx % 1000 == 0)
        snprintf(chpart, sizeof(chpart), "Ch.%04d", (int)(cx / 1000));
    else if (cx >= 0 && cx % 10 == 0)
        /* Keep the established two-decimal folder ("Ch.0010.50")
         * so already-downloaded chapters keep their place. */
        snprintf(chpart, sizeof(chpart), "Ch.%04d.%02d",
                 (int)(cx / 1000), (int)((cx % 1000) / 10));
    else if (cx >= 0)
        snprintf(chpart, sizeof(chpart), "Ch.%04d.%03d",
                 (int)(cx / 1000), (int)(cx % 1000));
    else {
        /* Identity beyond the label: two oneshots from one group
         * shared a folder, second tap opened first one's pages.
         * Title alone is not identity — anthologies carry several
         * same-title oneshots from one group, and titles differing
         * only in stripped punctuation sanitize to the same name —
         * so carry the chapter id prefix too. The title part
         * shrinks to keep the folder no longer than before. */
        char ident[32] = "";
        if (ch->title[0] && ch->id[0]) {
            char tpart[21];
            picco_md_safe_name(ch->title, tpart, sizeof(tpart));
            snprintf(ident, sizeof(ident), "%s - %.8s", tpart, ch->id);
        } else if (ch->title[0])
            picco_md_safe_name(ch->title, ident, sizeof(ident));
        else if (ch->id[0])
            snprintf(ident, sizeof(ident), "%.8s", ch->id);
        if (ch->chapter[0]) {
            char safe[24];
            picco_md_safe_name(ch->chapter, safe, sizeof(safe));
            if (ident[0])
                snprintf(chpart, sizeof(chpart), "Ch.%s - %s", safe, ident);
            else
                snprintf(chpart, sizeof(chpart), "Ch.%s", safe);
        } else if (ident[0]) {
            snprintf(chpart, sizeof(chpart), "Oneshot - %s", ident);
        } else {
            snprintf(chpart, sizeof(chpart), "Oneshot");
        }
    }

    /* A long group credit on a oneshot/extra (volume + title/id
     * identity) can push the folder past the caller's 96-char
     * buffer and fail the download outright. The credit is not
     * identity — the id prefix is — so shrink only the credit to
     * fit. Folders that already fit stay byte-identical, so
     * downloaded chapters keep their place. */
    if (has_group) {
        size_t fixed = strlen(volpre) + strlen(chpart) +
                       strlen(" (en) []");
        if (fixed + strlen(group) >= cap) {
            if (fixed + 1 >= cap) {
                out[0] = '\0';
                return false;
            }
            size_t keep = cap - 1 - fixed;
            group[keep] = '\0';
            /* Back off a UTF-8 sequence the cut split, and any
             * trailing space/dot safe_name would have trimmed. */
            size_t k = keep;
            while (k > 0 && ((unsigned char)group[k - 1] & 0xC0) == 0x80 &&
                   keep - k < 3)
                k--;
            if (k > 0) {
                unsigned char lead = (unsigned char)group[k - 1];
                size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                              : lead >= 0xC0 ? 2 : 1;
                if (want > 1 && keep - (k - 1) < want) group[k - 1] = '\0';
            } else if (((unsigned char)group[0] & 0xC0) == 0x80) {
                group[0] = '\0';
            }
            size_t gl = strlen(group);
            while (gl > 0 && (group[gl - 1] == ' ' || group[gl - 1] == '.'))
                group[--gl] = '\0';
            if (!group[0]) has_group = false;
        }
    }
    int w = has_group
                ? snprintf(out, cap, "%s%s (en) [%s]", volpre, chpart, group)
                : snprintf(out, cap, "%s%s (en)", volpre, chpart);
    if (w < 0 || (size_t)w >= cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static bool single_component(const char *s)
{
    if (!s || !*s) return false;
    if (strcmp(s, ".") == 0 || strcmp(s, "..") == 0) return false;
    for (const char *p = s; *p; p++) {
        /* Quote/space/angle would break the @Home report JSON body
         * (url is interpolated unescaped) and the request line. */
        if (*p == '/' || *p == '\\' || *p == '?' || *p == '#' ||
            *p == '"' || *p == ' ' || *p == '<' || *p == '>') return false;
        if ((unsigned char)*p < 0x20) return false;
    }
    return true;
}

bool picco_md_page_url(const char *base, const char *hash,
                       const char *file, char *out, size_t cap)
{
    if (!base || !out || cap == 0) return false;
    if (strncmp(base, "https://", 8) != 0) return false;
    /* Host must be present and the base must be a plain path prefix:
     * a query/fragment/space/quote would corrupt the page URL and
     * the @Home report JSON it is interpolated into. */
    if (!base[8] || base[8] == '/' || base[8] == '?' || base[8] == '#')
        return false;
    for (const char *t = base; *t; t++)
        if ((unsigned char)*t <= ' ' || *t == 0x7f || *t == '"' ||
            *t == '\\' || *t == '?' || *t == '#')
            return false;
    if (!single_component(hash) || !single_component(file)) return false;
    size_t bl = strlen(base);
    while (bl > 8 && base[bl - 1] == '/') bl--;
    int w = snprintf(out, cap, "%.*s/data-saver/%s/%s",
                     (int)bl, base, hash, file);
    if (w < 0 || (size_t)w >= cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool picco_md_chapter_path(const char *series_title,
                           const picco_md_chapter_t *ch,
                           char *out, size_t cap)
{
    if (!ch || !out || cap == 0) return false;
    out[0] = '\0';
    /* Series component capped: a 96-char title must not push the page
     * paths past the reader's 192-char buffers. safe_name keeps the
     * cut UTF-8-clean and never returns ""/"."/"..". A title that
     * actually truncates carries a short hash of the full title:
     * two long series sharing the first 64 safe chars (sequels,
     * arc splits) otherwise shared one folder, so the second
     * series' download resumed/opened the first series' pages.
     * Titles that fit stay byte-identical to the old folder. */
    char series[PICCO_MD_SERIES_COMPONENT_MAX + 1];
    char full[128];
    size_t fl = picco_md_safe_name(series_title, full, sizeof(full));
    if (fl <= PICCO_MD_SERIES_COMPONENT_MAX) {
        memcpy(series, full, fl + 1);
    } else {
        uint32_t h = 2166136261u; /* FNV-1a over the raw title */
        for (const unsigned char *p =
                 (const unsigned char *)(series_title ? series_title : "");
             *p; p++)
            h = (h ^ *p) * 16777619u;
        size_t keep = PICCO_MD_SERIES_COMPONENT_MAX - 10; /* " ~xxxxxxxx" */
        memcpy(series, full, keep);
        series[keep] = '\0';
        /* Back off a UTF-8 sequence the cut split, and any trailing
         * space/dot safe_name would have trimmed. */
        size_t k = keep;
        while (k > 0 && ((unsigned char)series[k - 1] & 0xC0) == 0x80 &&
               keep - k < 3)
            k--;
        if (k > 0) {
            unsigned char lead = (unsigned char)series[k - 1];
            size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                          : lead >= 0xC0 ? 2 : 1;
            if (want > 1 && keep - (k - 1) < want) series[k - 1] = '\0';
        } else if (((unsigned char)series[0] & 0xC0) == 0x80) {
            series[0] = '\0';
        }
        size_t sl = strlen(series);
        while (sl > 0 && (series[sl - 1] == ' ' || series[sl - 1] == '.'))
            series[--sl] = '\0';
        snprintf(series + sl, sizeof(series) - sl, " ~%08x",
                 (unsigned)h);
    }
    char folder[96];
    if (!picco_md_chapter_folder(ch, folder, sizeof(folder))) return false;
    int w = snprintf(out, cap, "/sdcard/manga/%s/%s", series, folder);
    if (w < 0 || (size_t)w >= cap) { /* truncation is an error, not a path */
        out[0] = '\0';
        return false;
    }
    return true;
}

bool picco_md_page_ext(const char *file, char *out, size_t cap)
{
    if (!file || !out || cap < 5) return false;
    out[0] = '\0';
    if (!single_component(file)) return false;
    const char *dot = strrchr(file, '.');
    if (!dot || dot == file || !dot[1]) return false;
    char ext[8];
    size_t n = strlen(dot + 1);
    if (n >= sizeof(ext)) return false;
    for (size_t i = 0; i < n; i++) {
        char c = dot[1 + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        ext[i] = c;
    }
    ext[n] = '\0';
    /* Only what the manga reader actually decodes (jpg/jpeg/png/gif). */
    if (strcmp(ext, "jpg") != 0 && strcmp(ext, "jpeg") != 0 &&
        strcmp(ext, "png") != 0 && strcmp(ext, "gif") != 0)
        return false;
    if (n + 1 > cap) return false;
    memcpy(out, ext, n + 1);
    return true;
}

picco_md_img_t picco_md_sniff_image(const uint8_t *head, size_t len)
{
    if (!head) return PICCO_MD_IMG_UNKNOWN;
    static const uint8_t png_sig[8] = {0x89, 'P', 'N', 'G',
                                       0x0D, 0x0A, 0x1A, 0x0A};
    if (len >= 29 && memcmp(head, png_sig, 8) == 0 &&
        memcmp(head + 12, "IHDR", 4) == 0)
        return head[28] ? PICCO_MD_IMG_PNG_INTERLACED : PICCO_MD_IMG_PNG;
    /* Header + logical screen descriptor, as the reader requires. */
    if (len >= 13 && memcmp(head, "GIF8", 4) == 0 &&
        (head[4] == '7' || head[4] == '9') && head[5] == 'a')
        return PICCO_MD_IMG_GIF;
    if (len < 4 || head[0] != 0xFF || head[1] != 0xD8)
        return PICCO_MD_IMG_UNKNOWN;
    /* Walk JPEG segments to the first SOF: tjpgd decodes baseline
     * (SOF0) only, so progressive (SOF2) and friends are reported
     * instead of saved as pages that render blank. */
    size_t i = 2;
    while (i + 4 <= len) {
        if (head[i] != 0xFF) return PICCO_MD_IMG_UNKNOWN;
        uint8_t m = head[i + 1];
        while (m == 0xFF) { /* padding bytes before the marker */
            if (++i + 2 > len) return PICCO_MD_IMG_UNKNOWN;
            m = head[i + 1];
        }
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) {
            i += 2; /* standalone markers carry no segment */
            continue;
        }
        if (m == 0xDA || m == 0xD9) break; /* SOS/EOI before any SOF */
        size_t seg = ((size_t)head[i + 2] << 8) | head[i + 3];
        if (seg < 2) return PICCO_MD_IMG_UNKNOWN;
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC)
            return m == 0xC0 ? PICCO_MD_IMG_JPEG : PICCO_MD_IMG_JPEG_OTHER;
        i += 2 + seg;
    }
    return PICCO_MD_IMG_UNKNOWN;
}

/* The Bearer token may only ever go to this exact host. Redirects
 * are followed manually (below) and every hop must pass this:
 * esp_http_client_perform() would happily carry the Authorization
 * header to a redirected cross-host (or downgraded) URL. */
bool picco_md_api_url_ok(const char *url)
{
    static const char want[] = "https://api.mangadex.org";
    if (!url) return false;
    size_t i = 0;
    for (; want[i]; i++) {
        char c = url[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != want[i]) return false;
    }
    const char *rest = url + i;
    if (strncmp(rest, ":443", 4) == 0) rest += 4;
    if (*rest && *rest != '/' && *rest != '?' && *rest != '#')
        return false; /* api.mangadex.org.evil.com, @evil, :8443... */
    for (const char *t = url; *t; t++)
        if ((unsigned char)*t <= ' ' || *t == 0x7f || *t == '"' ||
            *t == '\\')
            return false;
    return true;
}

#ifdef ESP_PLATFORM
/* Slice 1b: HTTPS search + English chapter feed. MangaDex requires a
 * legitimate, non-spoofed User-Agent. Auth (when SD credentials exist)
 * is sent only to api.mangadex.org, never to @Home/report hosts. */
#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "muse_wifi.h"
#include "picco_http.h"

static const char *MD_TAG = "picco.mangadex";
#define MD_API "https://api.mangadex.org"
#define MD_UA "PiccoMuse/0.1 (BOOX Picco e-reader)"
#define MD_BODY_MAX (512 * 1024)

static void md_err(char *err, size_t cap, const char *msg)
{
    if (err && cap) snprintf(err, cap, "%s", msg);
}

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    bool too_big; /* body exceeded MD_BODY_MAX */
    bool oom;     /* PSRAM realloc failed */
    int64_t deadline_us; /* wall clock for perform() transfers */
    bool timed_out;      /* expiry: never retryable (budget spent) */
} md_body_t;

static bool md_body_append(md_body_t *b, const char *data, size_t len)
{
    if (b->len + len + 1 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 16384;
        while (nc < b->len + len + 1) nc *= 2;
        if (nc > MD_BODY_MAX) { b->too_big = true; return false; }
        char *nb = heap_caps_realloc(b->buf, nc,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!nb) { b->oom = true; return false; }
        b->buf = nb;
        b->cap = nc;
    }
    memcpy(b->buf + b->len, data, len);
    b->len += len;
    b->buf[b->len] = '\0';
    return true;
}

static esp_err_t md_http_ev(esp_http_client_event_t *evt)
{
    md_body_t *b = (md_body_t *)evt->user_data;
    if (!b) return ESP_OK;
    /* Every event: the per-op timeout resets on each trickled
     * chunk, so only the wall clock ends a drip-fed reply. */
    if (picco_http_deadline_expired(b->deadline_us)) {
        b->timed_out = true;
        return ESP_ERR_TIMEOUT;
    }
    if (evt->event_id != HTTP_EVENT_ON_DATA || evt->data_len <= 0)
        return ESP_OK;
    if (picco_http_is_redirect(evt->client)) return ESP_OK;
    return md_body_append(b, evt->data, (size_t)evt->data_len)
               ? ESP_OK : ESP_ERR_NO_MEM;
}


/* ─── Device-side auth (Apps Script egress is Cloudflare-challenged) ── */
#define MD_CREDS_PATH "/sdcard/.picco_state/mangadex.txt"
#define MD_AUTH_URL "https://auth.mangadex.org/realms/mangadex/protocol/openid-connect/token"
static EXT_RAM_BSS_ATTR char s_md_token[2048];
static int64_t s_md_token_exp_us;
static int64_t s_md_auth_retry_us;  /* login failed: guest until then */
static bool s_md_guest_note;        /* last fetch fell back to guest */

bool picco_md_has_creds(void)
{
    FILE *f = fopen(MD_CREDS_PATH, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

/* Read 4 credential lines. Returns 1 ok, 0 file absent (guest),
 * -1 present but malformed. Values are never logged. */
static int md_read_creds(char cid[160], char secret[160],
                         char user[96], char pass[160])
{
    FILE *f = fopen(MD_CREDS_PATH, "rb");
    if (!f) return 0;
    char *dst[4] = {cid, secret, user, pass};
    size_t cap[4] = {160, 160, 96, 160};
    static const char *keys[4] = {"client_id","client_secret","username","password"};
    char line[224];
    int got = 0;
    bool first = true;
    bool seen[4] = {0};
    while (fgets(line, sizeof(line), f)) {
        /* A line filling the buffer with no newline is over-long:
         * its tail would otherwise be read as the next credential. */
        size_t ll = strlen(line);
        if (ll == sizeof(line) - 1 && line[ll - 1] != '\n' && !feof(f)) {
            fclose(f);
            return -1;
        }
        md_trim(line);
        if (first) { /* Windows editors prepend a UTF-8 BOM */
            first = false;
            if ((unsigned char)line[0] == 0xEF &&
                (unsigned char)line[1] == 0xBB &&
                (unsigned char)line[2] == 0xBF)
                memmove(line, line + 3, strlen(line + 3) + 1);
        }
        if (!line[0] || line[0] == '#') continue;
        char *v = line;
        int slot = -1; /* plain lines fill in order below */
        char *eq = strchr(line, '=');
        if (eq && (size_t)(eq-line) < 20) {
            /* Only a known key makes this key=value. A plain
             * credential containing '=' (a password, say) must not
             * be mistaken for an unknown key and dropped. */
            char keybuf[20];
            size_t kl = (size_t)(eq - line);
            memcpy(keybuf, line, kl); keybuf[kl] = '\0';
            md_trim(keybuf);
            for (int k = 0; k < 4; k++)
                if (!strcmp(keybuf, keys[k])) slot = k;
            if (slot >= 0) { v = eq + 1; md_trim(v); }
        }
        if (slot < 0) {
            for (int k = 0; k < 4; k++) if (!seen[k]) { slot = k; break; }
        }
        if (slot < 0 || seen[slot] || !v[0] ||
            strlen(v) >= cap[slot]) { fclose(f); return -1; }
        strlcpy(dst[slot], v, cap[slot]);
        seen[slot] = true;
        got++;
    }
    fclose(f);
    return got == 4 ? 1 : -1;
}

static size_t md_form_enc(char *out, size_t cap, const char *in)
{
    size_t j = 0;
    for (size_t i = 0; in[i]; i++) {
        unsigned char ch = (unsigned char)in[i];
        bool plain = (ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||
                     (ch>='0'&&ch<='9')||ch=='-'||ch=='_'||ch=='.'||ch=='~';
        if (plain) { if (j+1 >= cap) return 0; out[j++] = (char)ch; }
        else {
            if (j+3 >= cap) return 0;
            j += (size_t)snprintf(out+j, cap-j, "%%%02X", ch);
        }
    }
    out[j] = '\0';
    return j;
}

/* Token or NULL. *guest=true when proceeding unauthenticated.
 * Public endpoints are guest-first (picco_md_login_needed): no
 * login POST in front of browsing, so a dead/slow auth host can
 * never blank the app as "unreachable" (Harry 2026-12-20). */
static const char *md_token(bool *guest, char *err, size_t err_cap,
                            bool user_endpoint)
{
    *guest = false;
    bool has_token = s_md_token[0] &&
                     esp_timer_get_time() < s_md_token_exp_us;
    if (has_token) {
        if (picco_md_has_creds()) return s_md_token;
        s_md_token[0] = '\0'; /* creds removed: stop using the token */
        s_md_token_exp_us = 0;
        has_token = false;
    }
    if (!picco_md_login_needed(user_endpoint, has_token)) {
        /* Guest-first by design is not a login failure: do not set
         * s_md_guest_note, or a credentialed user who has only
         * browsed public lists gets labelled "guest" in the UI
         * (picco_md_login_failed) though no login was attempted.
         * A note from an earlier real failure stays set. */
        *guest = true;
        return NULL;
    }
    char cid[160], secret[160], user[96], pass[160];
    int rc = md_read_creds(cid, secret, user, pass);
    if (rc == 0) { *guest = true; return NULL; }
    if (rc < 0) {
        /* Malformed creds must not blank public browsing either. */
        s_md_guest_note = true;
        *guest = true;
        return NULL;
    }
    if (esp_timer_get_time() < s_md_auth_retry_us) {
        *guest = true;   /* recent login failure: browse as guest */
        return NULL;
    }
    char e1[480], e2[480], e3[288], e4[480];
    bool enc_ok = md_form_enc(e1,sizeof(e1),cid) &&
                  md_form_enc(e2,sizeof(e2),secret) &&
                  md_form_enc(e3,sizeof(e3),user) &&
                  md_form_enc(e4,sizeof(e4),pass);
    char *form = enc_ok ? heap_caps_malloc(2048,
                                           MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)
                        : NULL;
    int w = form ? snprintf(form, 2048,
        "grant_type=password&username=%s&password=%s&client_id=%s&client_secret=%s",
        e3, e4, e1, e2) : -1;
    /* Credentials (raw and encoded) are wiped on every path. */
    memset(e1,0,sizeof(e1)); memset(e2,0,sizeof(e2));
    memset(e3,0,sizeof(e3)); memset(e4,0,sizeof(e4));
    memset(cid,0,sizeof(cid)); memset(secret,0,sizeof(secret));
    memset(user,0,sizeof(user)); memset(pass,0,sizeof(pass));
    if (!enc_ok || w >= 2048) {
        free(form);
        s_md_guest_note = true;
        *guest = true;
        return NULL;
    }
    if (!form) { s_md_guest_note = true; *guest = true; return NULL; }
    static const char *alpn[] = {"http/1.1", NULL};
    md_body_t body = {0};
    /* Small reply, 30 s per-op timeout: 45 s wall clock is generous
     * and ends a trickle the size cap alone never would. */
    body.deadline_us = picco_http_deadline_in_ms(45000);
    esp_http_client_config_t cfg = {
        .url = MD_AUTH_URL, .method = HTTP_METHOD_POST,
        .event_handler = md_http_ev, .user_data = &body,
        .user_agent = MD_UA, .crt_bundle_attach = esp_crt_bundle_attach,
        .alpn_protos = alpn, .buffer_size = 4096, .buffer_size_tx = 2048,
        .timeout_ms = 30000, .max_redirection_count = 0,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) {
        /* Like every other login failure: guest browsing continues. */
        free(form);
        s_md_guest_note = true;
        *guest = true;
        return NULL;
    }
    esp_http_client_set_header(cli, "Content-Type", "application/x-www-form-urlencoded");
    esp_http_client_set_header(cli, "Accept", "application/json");
    esp_http_client_set_post_field(cli, form, w);
    esp_err_t e = esp_http_client_perform(cli);
    int code = esp_http_client_get_status_code(cli);
    esp_http_client_cleanup(cli);
    memset(form, 0, 2048); free(form);
    if (e != ESP_OK || code != 200 || !body.buf) {
        ESP_LOGW(MD_TAG, "auth failed HTTP %d%s", code,
                 body.timed_out ? " (deadline)" : "");
        if (body.timed_out)
            md_err(err, err_cap, "MangaDex login timed out - tap again");
        else if (body.oom) md_err(err, err_cap, "Out of memory");
        else if (body.too_big) md_err(err, err_cap, "MangaDex login bad reply");
        else if (code == 0)
            md_err(err, err_cap,
                   "MangaDex login unreachable - check Wi-Fi, tap again");
        else if (err && err_cap)
            snprintf(err, err_cap, "MangaDex login failed HTTP %d - check mangadex.txt", code);
        free(body.buf);
        s_md_token[0] = '\0';
        s_md_auth_retry_us = esp_timer_get_time() + 300000000LL;
        s_md_guest_note = true;
        *guest = true;   /* public browsing continues as guest */
        return NULL;
    }
    cJSON *root = cJSON_Parse(body.buf);
    free(body.buf);
    const cJSON *tok = root ? cJSON_GetObjectItemCaseSensitive(root,"access_token") : NULL;
    const cJSON *exp = root ? cJSON_GetObjectItemCaseSensitive(root,"expires_in") : NULL;
    bool tok_ok = cJSON_IsString(tok) && tok->valuestring[0] &&
                  strlen(tok->valuestring) < sizeof(s_md_token);
    if (tok_ok) /* header value: no spaces/controls/quotes */
        for (const char *q = tok->valuestring; *q; q++)
            if ((unsigned char)*q <= ' ' || *q == '"' || *q == 0x7f)
                tok_ok = false;
    if (!tok_ok) {
        if (root) cJSON_Delete(root);
        md_err(err, err_cap, "MangaDex login bad reply");
        s_md_auth_retry_us = esp_timer_get_time() + 300000000LL;
        s_md_guest_note = true;
        *guest = true;
        return NULL;
    }
    strlcpy(s_md_token, tok->valuestring, sizeof(s_md_token));
    int secs = 900;
    if (cJSON_IsNumber(exp) && exp->valuedouble > 0 &&
        exp->valuedouble < 86400)
        secs = (int)exp->valuedouble;
    /* A short-lived token must not be cached past its real expiry
     * (the 401 refresh is the backstop, not the plan). */
    int cache_secs = secs > 70 ? secs - 60 : 10;
    s_md_token_exp_us = esp_timer_get_time() +
                        (int64_t)cache_secs * 1000000;
    cJSON_Delete(root);
    s_md_guest_note = false;
    ESP_LOGI(MD_TAG, "auth ok, token cached RAM");
    return s_md_token;
}

/* GET url, return the parsed JSON root (caller cJSON_Delete) or NULL.
 * Redirects are followed manually and every hop must stay on
 * https://api.mangadex.org: perform() would carry the Bearer token
 * to whatever host a redirect named. HTTP 0 = transport never got a
 * status (DNS/TLS/connect/timeout): retry those up to 3 tries with
 * backoff; a real HTTP status (429 included) is reported at once,
 * never hammered. One wall-clock budget covers the whole call —
 * attempts, redirect hops, body trickle and the 401 re-auth
 * recursion share it, and expiry is never retryable: a fresh
 * attempt against a drip-feeding server just spends it again. */
static cJSON *md_get_json_auth(const char *url, char *err, size_t err_cap,
                               bool retried, int64_t deadline_us)
{
    if (!picco_md_api_url_ok(url)) {
        md_err(err, err_cap, "Bad MangaDex address");
        return NULL;
    }
    bool guest = false;
    const char *tok = md_token(&guest, err, err_cap,
                               strstr(url, "/user/") != NULL);
    if (!tok && !guest) return NULL;
    if (!tok && strstr(url, "/user/")) {
        md_err(err, err_cap,
               "MangaDex login failed - Follows needs sign-in; "
               "browsing as guest, auth retries in a few minutes");
        return NULL;
    }
    if (picco_http_deadline_expired(deadline_us)) {
        md_err(err, err_cap, "MangaDex timed out - check Wi-Fi, tap again");
        return NULL;
    }
    static const char *alpn[] = {"http/1.1", NULL};
    for (int attempt = 0; attempt < 3; attempt++) {
    if (attempt) vTaskDelay(pdMS_TO_TICKS(attempt == 1 ? 800 : 2000));
    if (picco_http_deadline_expired(deadline_us)) {
        md_err(err, err_cap, "MangaDex timed out - check Wi-Fi, tap again");
        return NULL;
    }
    md_body_t body = {0};
    esp_http_client_config_t cfg = {
        .url = url,
        .user_agent = MD_UA,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .alpn_protos = alpn,
        /* Small TLS buffers like Weather's fix: 8K+4K internal
         * DMA starved open() into "unreachable" while Wi-Fi and
         * other apps worked (Harry 21:19, signed in, empty). */
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
        .timeout_ms = 30000,
        .max_redirection_count = 0, /* manual, host-pinned, below */
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) {
        md_err(err, err_cap, "Out of memory");
        return NULL;
    }
    esp_http_client_set_header(cli, "Accept", "application/json");
    static EXT_RAM_BSS_ATTR char auth_hdr[2100];
    if (tok) {
        snprintf(auth_hdr, sizeof(auth_hdr), "Bearer %s", tok);
        esp_http_client_set_header(cli, "Authorization", auth_hdr);
    }
    int code = 0;
    esp_err_t open_err = ESP_OK;
    bool bad_redirect = false;
    bool timed_out = false;
    for (int hop = 0; hop < 6; hop++) {
        if (picco_http_deadline_expired(deadline_us)) {
            timed_out = true;
            code = 0;
            break;
        }
        open_err = esp_http_client_open(cli, 0);
        if (open_err != ESP_OK) { code = 0; break; }
        esp_http_client_fetch_headers(cli);
        code = esp_http_client_get_status_code(cli);
        if (code == 0) break;
        if (!picco_http_is_redirect(cli)) break;
        if (picco_http_deadline_expired(deadline_us)) {
            timed_out = true;
            code = 0;
            break;
        }
        if (esp_http_client_set_redirection(cli) != ESP_OK) {
            bad_redirect = true;
            break;
        }
        char next[640];
        if (esp_http_client_get_url(cli, next, sizeof(next)) != ESP_OK ||
            !picco_md_api_url_ok(next)) {
            /* The token does not leave api.mangadex.org, ever. */
            ESP_LOGW(MD_TAG, "refused redirect off api.mangadex.org");
            bad_redirect = true;
            break;
        }
        /* Bounded drain: flush_response on a trickling redirect
         * body never returns. Slice is the earlier of the call
         * budget and 10 s; close() discards whatever remains. */
        int64_t flush_dl = picco_http_deadline_in_ms(10000);
        if (flush_dl > deadline_us) flush_dl = deadline_us;
        picco_http_flush_bounded(cli, flush_dl);
        esp_http_client_close(cli);
        code = 0; /* next hop reopens; a failure there is transport */
        if (hop == 5) bad_redirect = true; /* redirect loop */
    }
    bool truncated = false;
    if (code == 200 && !bad_redirect) {
        int64_t want = esp_http_client_get_content_length(cli);
        if (want > MD_BODY_MAX) body.too_big = true;
        char *chunk = body.too_big ? NULL
            : heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!body.too_big && !chunk) body.oom = true;
        int r = 0;
        while (chunk) {
            /* 512 KB cap bounds bytes, not time: without this a
             * byte-per-timeout drip holds the heavy slot for days. */
            if (picco_http_deadline_expired(deadline_us)) {
                timed_out = true;
                truncated = true;
                break;
            }
            r = esp_http_client_read(cli, chunk, 4096);
            if (r <= 0) break;
            if (!md_body_append(&body, chunk, (size_t)r)) break;
        }
        if (chunk && r < 0) truncated = true;
        if (want >= 0 && body.len != (size_t)want) truncated = true;
        /* Chunked (want < 0): a dropped connection ends the read
         * loop like a finished body; without this the partial JSON
         * skips the transport retry and reports a bad reply. */
        if (chunk && want < 0 &&
            !esp_http_client_is_complete_data_received(cli))
            truncated = true;
        free(chunk);
    }
    if (code == 401 && tok && !retried && !timed_out &&
        !picco_http_deadline_expired(deadline_us)) {
        esp_http_client_cleanup(cli); free(body.buf);
        s_md_token[0] = '\0'; s_md_token_exp_us = 0;
        return md_get_json_auth(url, err, err_cap, true, deadline_us);
    }
    if (timed_out || bad_redirect || code != 200 || !body.buf ||
        truncated || body.too_big || body.oom) {
        /* Expiry is not transport: retrying spends the spent
         * budget again against the same trickling server. */
        bool transport = (code == 0 || truncated) && !timed_out &&
                         !bad_redirect && !body.too_big && !body.oom;
        ESP_LOGW(MD_TAG, "GET try %d: HTTP %d%s%s dma=%u",
                 attempt + 1, code, bad_redirect ? " (bad redirect)" : "",
                 timed_out ? " (deadline)" : "",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA));
        if (transport && attempt < 2) {
            esp_http_client_cleanup(cli);
            free(body.buf);
            continue;
        }
        /* Stale cached token can poison every public GET (Harry
         * 2026-12-22 unreachable signed-in, Popular repeats it):
         * drop it and guest retry once. Public endpoints only;
         * /user/ still needs the login. */
        if (transport && tok && !retried &&
            strstr(url, "/user/") == NULL &&
            !picco_http_deadline_expired(deadline_us)) {
            esp_http_client_cleanup(cli);
            free(body.buf);
            s_md_token[0] = '\0'; s_md_token_exp_us = 0;
            return md_get_json_auth(url, err, err_cap, true,
                                    deadline_us);
        }
        if (timed_out) {
            md_err(err, err_cap,
                   "MangaDex timed out - check Wi-Fi, tap again");
        } else if (body.too_big) {
            md_err(err, err_cap, "MangaDex reply too large");
        } else if (body.oom) {
            md_err(err, err_cap, "Out of memory");
        } else if (bad_redirect) {
            md_err(err, err_cap, "MangaDex sent a bad redirect - tap again");
        } else if (code == 429) {
            char *retry = NULL;
            esp_http_client_get_header(cli, "X-RateLimit-Retry-After",
                                       &retry);
            bool digits = retry && retry[0];
            for (const char *t = retry; digits && *t; t++)
                if (*t < '0' || *t > '9') digits = false;
            if (err && err_cap)
                snprintf(err, err_cap, "MangaDex busy, retry after %s",
                         digits ? retry : "a bit");
        } else if (code == 200) {
            md_err(err, err_cap, "Bad MangaDex reply"); /* empty body */
        } else if (code == 0 || truncated) {
            if (err && err_cap)
                snprintf(err, err_cap,
                         "MangaDex unreachable (%s) - tap again",
                         truncated ? "dropped"
                                   : esp_err_to_name(open_err));
        } else if (err && err_cap) {
            snprintf(err, err_cap, "MangaDex HTTP %d", code);
        }
        esp_http_client_cleanup(cli);
        free(body.buf);
        return NULL;
    }
    esp_http_client_cleanup(cli);
    cJSON *root = cJSON_Parse(body.buf);
    free(body.buf);
    if (!root) {
        md_err(err, err_cap, "Bad MangaDex reply");
    } else if (err && err_cap) {
        /* Success: drop any login-failure message md_token left in
         * err before the guest fallback (the guest label already
         * carries that note; callers show err over good results). */
        err[0] = '\0';
    }
    return root;
    }
    md_err(err, err_cap, "MangaDex unreachable - check Wi-Fi, tap again");
    return NULL;
}

/* Wake Wi-Fi before fetching, like Weather/store (Harry
 * 2026-12-19/20): the radio may be napping after sleep, and every
 * MangaDex fetch then failed as "unreachable" while other apps
 * that un-nap worked. Bounded wait for association. */
static void md_wifi_wake(void)
{
    muse_wifi_nap(false);
    if (muse_wifi_connected()) return;
    muse_wifi_apply();
    for (int i = 0; i < 40 && !muse_wifi_connected(); i++)
        vTaskDelay(pdMS_TO_TICKS(500));
}

static cJSON *md_get_json(const char *url, char *err, size_t err_cap)
{
    md_wifi_wake();
    /* 90 s whole-call: a 512 KB reply at ~8 KB/s plus TLS, hops
     * and a re-auth fits; a trickle does not get to hold the slot. */
    return md_get_json_auth(url, err, err_cap, false,
                            picco_http_deadline_in_ms(90000));
}

static bool md_uuid_ok(const char *s)
{
    if (!s || strlen(s) != PICCO_MD_UUID_LEN) return false;
    for (size_t i = 0; i < PICCO_MD_UUID_LEN; i++) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
            continue;
        }
        bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                   (c >= 'A' && c <= 'F');
        if (!hex) return false;
    }
    return true;
}

static void md_copy_str(char *dst, size_t cap, const cJSON *v)
{
    dst[0] = '\0';
    if (!cJSON_IsString(v) || !v->valuestring || cap == 0) return;
    strlcpy(dst, v->valuestring, cap);
    /* Truncation must not split a UTF-8 sequence (CJK titles hit the
     * 96-char cap routinely; a split tail renders as tofu and also
     * becomes the download folder name). */
    size_t n = strlen(dst), i = n;
    while (i > 0 && ((unsigned char)dst[i - 1] & 0xC0) == 0x80 &&
           n - i < 3)
        i--;
    if (i == n) {
        if (n && (unsigned char)dst[n - 1] >= 0x80) dst[n - 1] = '\0';
    } else if (i == 0) {
        dst[0] = '\0';
    } else {
        unsigned char lead = (unsigned char)dst[i - 1];
        size_t want = (lead & 0xE0) == 0xC0 && lead >= 0xC2 ? 2
                    : (lead & 0xF0) == 0xE0 ? 3
                    : (lead & 0xF8) == 0xF0 && lead <= 0xF4 ? 4 : 0;
        if (lead < 0x80) dst[i] = '\0';
        else if (!want || n - (i - 1) != want) dst[i - 1] = '\0';
    }
    /* Invisible blanks in titles/groups draw as tofu; NBSP in a
     * chapter/volume string also breaks its numeric parse. */
    picco_md_clean_str(dst);
}

static bool md_usable_str(const cJSON *v)
{
    if (!cJSON_IsString(v) || !v->valuestring) return false;
    return picco_md_str_usable(v->valuestring);
}

/* Localized map: prefer en, then ja-ro, then first usable entry.
 * Returns true when the picked title is the English one. */
static bool md_localized(char *dst, size_t cap, const cJSON *map)
{
    dst[0] = '\0';
    if (!cJSON_IsObject(map)) return false;
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(map, "en");
    bool english = md_usable_str(v);
    if (!english) {
        v = cJSON_GetObjectItemCaseSensitive(map, "ja-ro");
        if (!md_usable_str(v)) {
            /* Empty/whitespace en must not shadow a real ja title
             * and drop the series from results. */
            v = NULL;
            for (const cJSON *c = map->child; c; c = c->next)
                if (md_usable_str(c)) { v = c; break; }
        }
    }
    md_copy_str(dst, cap, v);
    return english && dst[0];
}

/* Series title: English main title, else an English altTitle (it
 * often lives only there), else romaji/first. It also becomes the
 * library folder name at download time, so Follows must pick the
 * same title search does or one series lands in two folders. */
static void md_pick_title(char *dst, size_t cap, const cJSON *at)
{
    bool english = md_localized(
        dst, cap, cJSON_GetObjectItemCaseSensitive(at, "title"));
    if (english) return;
    const cJSON *alts = cJSON_GetObjectItemCaseSensitive(at, "altTitles");
    for (const cJSON *a = cJSON_IsArray(alts) ? alts->child : NULL;
         a; a = a->next) {
        char alt[96];
        if (cap <= sizeof(alt) && md_localized(alt, cap, a) && alt[0]) {
            strlcpy(dst, alt, cap);
            return;
        }
    }
}

static void md_pick_year(picco_md_series_t *s, const cJSON *at)
{
    const cJSON *year = cJSON_GetObjectItemCaseSensitive(at, "year");
    if (cJSON_IsNumber(year) && year->valuedouble > 0 &&
        year->valuedouble < 10000 &&
        year->valuedouble == (int)year->valuedouble)
        s->year = (uint16_t)year->valuedouble;
}

static int md_series_list(const char *url, picco_md_series_t *out,
                          size_t max_out, char *err, size_t err_cap)
{
    cJSON *root = md_get_json(url, err, err_cap);
    if (!root) return -1;
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(data)) { /* an error body is not "no series" */
        cJSON_Delete(root);
        md_err(err, err_cap, "Bad MangaDex reply");
        return -1;
    }
    size_t n = 0;
    for (const cJSON *it = data->child; it && n < max_out; it = it->next) {
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(it, "id");
        if (!cJSON_IsString(id) || !md_uuid_ok(id->valuestring)) continue;
        bool dup = false;
        for (size_t i = 0; i < n; i++)
            if (!strcmp(out[i].id, id->valuestring)) dup = true;
        if (dup) continue;
        const cJSON *at = cJSON_GetObjectItemCaseSensitive(it, "attributes");
        picco_md_series_t *s = &out[n];
        memset(s, 0, sizeof(*s));
        strlcpy(s->id, id->valuestring, sizeof(s->id));
        md_pick_title(s->title, sizeof(s->title), at);
        if (!s->title[0]) continue;
        md_copy_str(s->status, sizeof(s->status),
                    cJSON_GetObjectItemCaseSensitive(at, "status"));
        md_copy_str(s->last_chapter, sizeof(s->last_chapter),
                    cJSON_GetObjectItemCaseSensitive(at, "lastChapter"));
        md_pick_year(s, at);
        n++;
    }
    cJSON_Delete(root);
    ESP_LOGI(MD_TAG, "series list: %u", (unsigned)n);
    return (int)n;
}

/* No-typing browse (Harry): Popular/Latest/Top/New + genre chips.
 * order is whitelisted; tag is a MangaDex genre UUID or NULL. */
int picco_md_browse(const char *order, const char *tag, bool adult,
                    picco_md_series_t *out, size_t max_out,
                    char *err, size_t err_cap)
{
    if (err && err_cap) err[0] = '\0';
    static const char *const orders[] = {
        "followedCount", "latestUploadedChapter", "rating", "createdAt",
    };
    bool ok = false;
    for (size_t i = 0; i < sizeof(orders) / sizeof(orders[0]); i++)
        if (order && strcmp(order, orders[i]) == 0) ok = true;
    if (!ok || !out || max_out == 0 || (tag && !md_uuid_ok(tag))) {
        md_err(err, err_cap, "Bad browse preset");
        return -1;
    }
    char url[640];
    int w = snprintf(url, sizeof(url),
                     MD_API "/manga?limit=24&hasAvailableChapters=true"
                            "&availableTranslatedLanguage%%5B%%5D=en"
                            "%s"
                            "%s%s%s"
                            "&order%%5B%s%%5D=desc",
                     adult ? "&contentRating%5B%5D=erotica"
                             "&contentRating%5B%5D=pornographic"
                           : "&contentRating%5B%5D=safe"
                             "&contentRating%5B%5D=suggestive",
                     tag ? "&includedTags%5B%5D=" : "",
                     tag ? tag : "", tag ? "&includedTagsMode=AND" : "",
                     order);
    if (w < 0 || (size_t)w >= sizeof(url)) {
        md_err(err, err_cap, "Bad browse preset");
        return -1;
    }
    return md_series_list(url, out, max_out, err, err_cap);
}

int picco_md_search(const char *query, bool adult,
                    picco_md_series_t *out,
                    size_t max_out, char *err, size_t err_cap)
{
    if (err && err_cap) err[0] = '\0';
    bool any_text = false;
    if (query)
        for (const char *t = query; *t; t++)
            if (*t != ' ' && *t != '\t') any_text = true;
    if (!any_text || !out || max_out == 0) {
        md_err(err, err_cap, "Type a title first");
        return -1;
    }
    char enc[192];
    size_t j = 0;
    bool truncated = false;
    for (size_t i = 0; query[i]; i++) {
        unsigned char c = (unsigned char)query[i];
        bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                     c == '.' || c == '~';
        if (plain) {
            if (j + 1 >= sizeof(enc)) { truncated = true; break; }
            enc[j++] = (char)c;
        } else {
            if (j + 3 >= sizeof(enc)) { truncated = true; break; }
            j += (size_t)snprintf(enc + j, sizeof(enc) - j, "%%%02X", c);
        }
    }
    enc[j] = '\0';
    if (truncated) { /* never silently search a prefix */
        md_err(err, err_cap, "Search too long");
        return -1;
    }
    char url[512];
    int w = snprintf(url, sizeof(url),
                     MD_API "/manga?title=%s&limit=20"
                            "&availableTranslatedLanguage%%5B%%5D=en"
                            "%s"
                            "&order%%5Brelevance%%5D=desc",
                     enc,
                     adult ? "&contentRating%5B%5D=erotica"
                             "&contentRating%5B%5D=pornographic"
                           : "&contentRating%5B%5D=safe"
                             "&contentRating%5B%5D=suggestive");
    if (w < 0 || (size_t)w >= sizeof(url)) {
        md_err(err, err_cap, "Search too long");
        return -1;
    }
    return md_series_list(url, out, max_out, err, err_cap);
}

bool picco_md_login_failed(void)
{
    return picco_md_guest_label(
        s_md_guest_note, picco_md_has_creds(),
        s_md_token[0] && esp_timer_get_time() < s_md_token_exp_us);
}

int picco_md_follows(picco_md_series_t *out, size_t max_out,
                     char *err, size_t err_cap)
{
    if (err && err_cap) err[0] = '\0';
    if (!out || max_out == 0) { md_err(err,err_cap,"Bad follows"); return -1; }
    if (!picco_md_has_creds()) {
        md_err(err, err_cap, "Add .picco_state/mangadex.txt for Follows");
        return -1;
    }
    /* The feed lists chapters, not series: page through it (see
     * picco_md_follows_more) so one mass-uploaded series cannot
     * fill the first page and hide every other followed series. */
    size_t n = 0;
    size_t scanned = 0;
    int total = -1;
    for (;;) {
    char url[320];
    int w = snprintf(url, sizeof(url),
                     MD_API "/user/follows/manga/feed?limit=50&offset=%u"
                            "&translatedLanguage%%5B%%5D=en"
                            "&includes%%5B%%5D=manga"
                            /* Follows are Harry's own list: all
                             * ratings, adult follows included. */
                            "&contentRating%%5B%%5D=safe"
                            "&contentRating%%5B%%5D=suggestive"
                            "&contentRating%%5B%%5D=erotica"
                            "&contentRating%%5B%%5D=pornographic"
                            "&order%%5BreadableAt%%5D=desc",
                     (unsigned)scanned);
    if (w < 0 || (size_t)w >= sizeof(url)) {
        md_err(err, err_cap, "Bad follows");
        return -1;
    }
    cJSON *root = md_get_json(url, err, err_cap);
    if (!root) {
        if (!n) return -1;
        /* Partial list still beats none; say so (UI shows err). */
        md_err(err, err_cap,
               "Partial list - connection dropped, newest shown");
        break;
    }
    const cJSON *tot = cJSON_GetObjectItemCaseSensitive(root, "total");
    if (cJSON_IsNumber(tot) && tot->valuedouble >= 0 &&
        tot->valuedouble < 1000000 &&
        tot->valuedouble == (int)tot->valuedouble)
        total = (int)tot->valuedouble;
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(data)) {
        cJSON_Delete(root);
        if (!n) {
            md_err(err, err_cap, "Bad MangaDex reply");
            return -1;
        }
        md_err(err, err_cap, "Partial list - bad reply, newest shown");
        break;
    }
    size_t raw = 0;
    for (const cJSON *it = data->child; it; it = it->next) {
        raw++;
        if (n >= max_out) continue;
        const cJSON *rel = cJSON_GetObjectItemCaseSensitive(it,"relationships");
        const cJSON *manga = NULL;
        for (const cJSON *r = cJSON_IsArray(rel) ? rel->child : NULL; r; r = r->next) {
            const cJSON *t = cJSON_GetObjectItemCaseSensitive(r,"type");
            if (cJSON_IsString(t) && !strcmp(t->valuestring,"manga")) { manga = r; break; }
        }
        if (!manga) continue;
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(manga,"id");
        if (!cJSON_IsString(id) || !md_uuid_ok(id->valuestring)) continue;
        bool dup = false;
        for (size_t i = 0; i < n; i++) if (!strcmp(out[i].id,id->valuestring)) dup = true;
        if (dup) continue;
        picco_md_series_t *s = &out[n];
        memset(s, 0, sizeof(*s));
        strlcpy(s->id, id->valuestring, sizeof(s->id));
        const cJSON *at = cJSON_GetObjectItemCaseSensitive(manga,"attributes");
        md_pick_title(s->title, sizeof(s->title), at);
        if (!s->title[0]) continue;
        md_copy_str(s->status, sizeof(s->status),
                    cJSON_GetObjectItemCaseSensitive(at,"status"));
        md_pick_year(s, at);
        const cJSON *cat = cJSON_GetObjectItemCaseSensitive(it,"attributes");
        md_copy_str(s->last_chapter, sizeof(s->last_chapter),
                    cJSON_GetObjectItemCaseSensitive(cat,"chapter"));
        n++;
    }
    cJSON_Delete(root);
    scanned += raw;
    if (!picco_md_follows_more(n, max_out, raw, 50, scanned, total)) {
        /* Scan cap stopped us with feed remaining: say partial, not
         * complete (a mass-upload can hide followed series). */
        if (n < max_out && raw == 50 &&
            scanned >= PICCO_MD_FOLLOWS_SCAN_MAX &&
            (total < 0 || scanned < (size_t)total))
            md_err(err, err_cap, "Partial list - newest shown");
        break;
    }
    }
    ESP_LOGI(MD_TAG, "follows: %u series (%u chapters scanned)",
             (unsigned)n, (unsigned)scanned);
    return (int)n;
}

int picco_md_chapters(const char *series_id, bool adult,
                      picco_md_chapter_t *out,
                      size_t max_out, char *err, size_t err_cap)
{
    (void)adult;   /* chapters: all ratings, see feed URL below */
    if (err && err_cap) err[0] = '\0';
    if (!md_uuid_ok(series_id) || !out || max_out == 0) {
        md_err(err, err_cap, "Bad series");
        return -1;
    }
    size_t n = 0;
    size_t offset = 0;
    size_t last_raw = 0;
    size_t dropped = 0; /* valid releases past the cap, mid-page */
    int total = -1;
    while (n < max_out) {
        char url[512];
        int w = snprintf(url, sizeof(url),
                         MD_API "/manga/%s/feed"
                                "?translatedLanguage%%5B%%5D=en"
                                "&includes%%5B%%5D=scanlation_group"
                                "%s"
                                /* Earliest first (Harry): if the raw cap
                                 * truncates a long series, Ch.1 is here
                                 * and the newest are the ones dropped.
                                 * Dedupe + sort below keep reading order. */
                                "&order%%5Bchapter%%5D=asc"
                                "&limit=100&offset=%u",
                         series_id,
                         /* Tapped series: all ratings. Entry mode
                          * (normal vs 18+ chip) filtered chapters
                          * to a partial list / "No English" for
                          * series whose chapters carry another
                          * rating. Browse/search keep separation. */
                         "&contentRating%5B%5D=safe"
                         "&contentRating%5B%5D=suggestive"
                         "&contentRating%5B%5D=erotica"
                         "&contentRating%5B%5D=pornographic",
                         (unsigned)offset);
        if (w < 0 || (size_t)w >= sizeof(url)) {
            md_err(err, err_cap, "Bad series");
            return -1;
        }
        cJSON *root = md_get_json(url, err, err_cap);
        if (!root) {
            if (!n) return -1;
            /* Partial feed is still a success, but say so in err: the
             * UI shows err whenever non-empty, count or not. */
            ESP_LOGW(MD_TAG, "feed partial at offset %u", (unsigned)offset);
            md_err(err, err_cap,
                   "Partial list - connection dropped, earliest shown");
            n = picco_md_dedupe_chapters(out, n);
            picco_md_sort_chapters(out, n);
            return (int)n;
        }
        const cJSON *tot = cJSON_GetObjectItemCaseSensitive(root, "total");
        if (cJSON_IsNumber(tot) && tot->valuedouble >= 0 &&
            tot->valuedouble < 1000000 &&
            tot->valuedouble == (int)tot->valuedouble)
            total = (int)tot->valuedouble;
        const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
        if (!cJSON_IsArray(data)) {
            cJSON_Delete(root);
            if (!n) {
                md_err(err, err_cap, "Bad MangaDex reply");
                return -1;
            }
            md_err(err, err_cap,
                   "Partial list - bad reply, earliest shown");
            n = picco_md_dedupe_chapters(out, n);
            picco_md_sort_chapters(out, n);
            return (int)n;
        }
        size_t raw = 0;
        for (const cJSON *it = data->child; it; it = it->next) {
            raw++;
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(it, "id");
            if (!cJSON_IsString(id) || !md_uuid_ok(id->valuestring))
                continue;
            if (n >= max_out) { dropped++; continue; }
            const cJSON *at =
                cJSON_GetObjectItemCaseSensitive(it, "attributes");
            picco_md_chapter_t *ch = &out[n];
            memset(ch, 0, sizeof(*ch));
            strlcpy(ch->id, id->valuestring, sizeof(ch->id));
            md_copy_str(ch->volume, sizeof(ch->volume),
                        cJSON_GetObjectItemCaseSensitive(at, "volume"));
            md_copy_str(ch->chapter, sizeof(ch->chapter),
                        cJSON_GetObjectItemCaseSensitive(at, "chapter"));
            md_copy_str(ch->title, sizeof(ch->title),
                        cJSON_GetObjectItemCaseSensitive(at, "title"));
            const cJSON *pages =
                cJSON_GetObjectItemCaseSensitive(at, "pages");
            if (cJSON_IsNumber(pages) && pages->valuedouble > 0 &&
                pages->valuedouble < 100000000 &&
                pages->valuedouble == (int)pages->valuedouble)
                ch->pages = pages->valuedouble > 65535
                                ? 65535
                                : (uint16_t)pages->valuedouble;
            const cJSON *ext =
                cJSON_GetObjectItemCaseSensitive(at, "externalUrl");
            ch->external = cJSON_IsString(ext) && ext->valuestring[0];
            const cJSON *rel =
                cJSON_GetObjectItemCaseSensitive(it, "relationships");
            for (const cJSON *r = cJSON_IsArray(rel) ? rel->child : NULL;
                 r; r = r->next) {
                const cJSON *type =
                    cJSON_GetObjectItemCaseSensitive(r, "type");
                if (cJSON_IsString(type) &&
                    strcmp(type->valuestring, "scanlation_group") == 0) {
                    md_copy_str(ch->group, sizeof(ch->group),
                                cJSON_GetObjectItemCaseSensitive(
                                    cJSON_GetObjectItemCaseSensitive(
                                        r, "attributes"),
                                    "name"));
                    break;
                }
            }
            n++;
        }
        cJSON_Delete(root);
        offset += raw;
        last_raw = raw;
        if (raw < 100) break;
        if (total >= 0 && offset >= (size_t)total) break;
    }
    if (picco_md_chapters_truncated(total, offset, n, max_out,
                                    last_raw, dropped)) {
        /* Raw cap hit before the feed ran out: earliest chapters are
         * here, the newest are not. Surface it instead of silently
         * presenting a truncated list as complete. */
        if (err && err_cap)
            snprintf(err, err_cap,
                     "Showing earliest chapters; newest omitted");
    }
    n = picco_md_dedupe_chapters(out, n);
    picco_md_sort_chapters(out, n);
    ESP_LOGI(MD_TAG, "feed: %u chapters (total %d)", (unsigned)n, total);
    return (int)n;
}

/* ─── Slice 1d: chapter download via @Home (data-saver) ─────────────── */

#define MD_DL_PAGES_MAX 1024
#define MD_DL_PAGE_MAX (16u * 1024u * 1024u) /* data-saver is ~400 KB */
#define MD_REPORT_MAX 32

typedef struct {
    char url[384];
    bool success;
    bool cached;
    size_t bytes;
    int duration_ms;
} md_report_t;

/* @Home etiquette: report every image fetch to api.mangadex.network.
 * Queued in PSRAM and flushed off the page path (when the queue fills
 * and at the end of the download); best-effort — the first failed
 * report drops the rest rather than stalling the chapter. */
typedef struct {
    md_report_t *items; /* PSRAM, MD_REPORT_MAX */
    int count;
    bool broken;
} md_reports_t;

static bool md_report_flush(md_reports_t *q)
{
    if (!q->items || q->broken) { q->count = 0; return false; }
    /* Whole-flush budget: up to 32 handler-less POSTs in a row,
     * each with only a per-op timeout, let a trickling report
     * host stall the chapter (mid-download flushes included)
     * without limit. Reports are best-effort etiquette; past
     * 20 s the rest are dropped like a failed report. */
    int64_t flush_deadline_us = picco_http_deadline_in_ms(20000);
    for (int i = 0; i < q->count; i++) {
        if (picco_http_deadline_expired(flush_deadline_us)) {
            q->broken = true;
            q->count = 0;
            return false;
        }
        const md_report_t *r = &q->items[i];
        /* url is validated quote/backslash-free before queueing. */
        char body[512];
        int w = snprintf(body, sizeof(body),
                         "{\"url\":\"%s\",\"success\":%s,\"cached\":%s,"
                         "\"bytes\":%u,\"duration\":%d}",
                         r->url, r->success ? "true" : "false",
                         r->cached ? "true" : "false",
                         (unsigned)r->bytes, r->duration_ms);
        if (w < 0 || (size_t)w >= sizeof(body)) continue;
        /* No body handler on this POST: the deadline handler is
         * what ends a trickling reply. Slice is the earlier of
         * 10 s and the whole-flush budget. */
        picco_http_deadline_t dl = { picco_http_deadline_in_ms(10000),
                                     false };
        if (dl.deadline_us > flush_deadline_us)
            dl.deadline_us = flush_deadline_us;
        esp_http_client_config_t cfg = {
            .url = "https://api.mangadex.network/report",
            .method = HTTP_METHOD_POST,
            .event_handler = picco_http_deadline_ev,
            .user_data = &dl,
            .user_agent = MD_UA,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .buffer_size = 4096,
            .buffer_size_tx = 2048,
            .timeout_ms = 5000,
            .max_redirection_count = 0,
        };
        esp_http_client_handle_t cli = esp_http_client_init(&cfg);
        bool ok = false;
        if (cli) {
            esp_http_client_set_header(cli, "Content-Type",
                                       "application/json");
            esp_http_client_set_post_field(cli, body, w);
            int rc_code = 0;
            ok = esp_http_client_perform(cli) == ESP_OK &&
                 (rc_code = esp_http_client_get_status_code(cli)) >= 200 &&
                 rc_code < 400;
            esp_http_client_cleanup(cli);
        }
        if (!ok) { /* best-effort: never stall a chapter on reports */
            q->broken = true;
            q->count = 0;
            return false;
        }
    }
    q->count = 0;
    return true;
}

static void md_report_queue(md_reports_t *q, const char *url, bool success,
                            bool cached, size_t bytes, int duration_ms)
{
    if (q->broken || !url || strlen(url) >= sizeof(q->items[0].url)) return;
    if (!q->items) {
        q->items = heap_caps_calloc(MD_REPORT_MAX, sizeof(md_report_t),
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!q->items) { q->broken = true; return; }
    }
    if (q->count >= MD_REPORT_MAX) md_report_flush(q);
    if (q->broken || q->count >= MD_REPORT_MAX) return;
    md_report_t *r = &q->items[q->count++];
    strlcpy(r->url, url, sizeof(r->url));
    r->success = success;
    r->cached = cached;
    r->bytes = bytes;
    r->duration_ms = duration_ms;
}

/* mkdir every prefix of dir ("/sdcard/manga/<series>/<chapter>").
 * Existing directories are fine; a file in the way is not. */
static bool md_mkdir_p(const char *dir)
{
    char buf[192];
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

/* Sniff a saved/.part page file. A JPEG whose SOF sits past the head
 * buffer (huge EXIF) reports UNKNOWN with *jpeg_magic set, so the
 * caller can keep it rather than skip a probably-baseline page. */
static picco_md_img_t md_sniff_file(const char *path, uint8_t *head,
                                    bool *jpeg_magic)
{
    *jpeg_magic = false;
    FILE *f = fopen(path, "rb");
    if (!f) return PICCO_MD_IMG_UNKNOWN;
    size_t n = fread(head, 1, 65536, f);
    fclose(f);
    *jpeg_magic = n >= 2 && head[0] == 0xFF && head[1] == 0xD8;
    return picco_md_sniff_image(head, n);
}

static bool md_img_decodable(picco_md_img_t img, bool jpeg_magic,
                             size_t size)
{
    /* Reader decodes Adam7 PNG; skipping interlaced deleted and
     * refetched those pages on every resume, never saving. GIF
     * renders via the Comics decoder, whole-file capped at 4 MiB
     * (reader/folder renderable rule) — oversize GIFs skip instead
     * of saving a page that only placeholders. */
    if (img == PICCO_MD_IMG_GIF)
        return size >= 14 && size <= 4u * 1024u * 1024u;
    if (img == PICCO_MD_IMG_JPEG || img == PICCO_MD_IMG_PNG ||
        img == PICCO_MD_IMG_PNG_INTERLACED) return true;
    /* Unproven but plausibly baseline (SOF past the sniff head). */
    return img == PICCO_MD_IMG_UNKNOWN && jpeg_magic;
}

enum md_page_rc {
    MD_PAGE_OK,     /* saved (or skipped: see *skipped) */
    MD_PAGE_FAIL,   /* abort the chapter; tap again to resume */
    MD_PAGE_429,    /* abort now, clear status, no retry loop */
    MD_PAGE_CANCEL,
};

/* One keep-alive HTTP client reused for every page of a chapter:
 * pages share the @Home host, so TLS handshakes (the slow, heap-
 * hungry part) happen once instead of per page. Any transport
 * error drops the session; the next page recreates it. */
typedef struct {
    esp_http_client_handle_t cli;
} md_session_t;

static void md_session_drop(md_session_t *sess)
{
    if (sess->cli) {
        esp_http_client_close(sess->cli);
        esp_http_client_cleanup(sess->cli);
        sess->cli = NULL;
    }
}

/* Fetch one page to <dir>/NNN.<sniffed ext> via .part + rename. */
static enum md_page_rc md_download_page(md_session_t *sess,
                                        const char *url, const char *dir,
                                        int page_no, const char *feed_ext,
                                        uint8_t *io_buf, uint8_t *head_buf,
                                        picco_md_progress_cb progress,
                                        void *ctx, int done, int total,
                                        md_reports_t *reports, bool *skipped,
                                        char *err, size_t err_cap)
{
    *skipped = false;
    char part[208];
    int w = snprintf(part, sizeof(part), "%s/%03d.%s.part", dir, page_no,
                     feed_ext);
    if (w < 0 || (size_t)w >= sizeof(part)) {
        md_err(err, err_cap, "Chapter path too long");
        return MD_PAGE_FAIL;
    }
    if (!sess->cli) {
        esp_http_client_config_t cfg = {
            .url = url,
            .user_agent = MD_UA,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .buffer_size = 8192,
            .buffer_size_tx = 2048,
            .timeout_ms = 30000,
            .max_redirection_count = 5,
            .keep_alive_enable = true,
        };
        sess->cli = esp_http_client_init(&cfg);
        if (!sess->cli) {
            md_err(err, err_cap, "Out of memory");
            return MD_PAGE_FAIL;
        }
    } else if (esp_http_client_set_url(sess->cli, url) != ESP_OK) {
        md_session_drop(sess);
        md_err(err, err_cap, "Page fetch failed - tap to resume");
        return MD_PAGE_FAIL;
    }
    esp_http_client_handle_t cli = sess->cli;
    int64_t t0 = esp_timer_get_time();
    int code = picco_http_open_follow(cli); /* https stays https */
    char *xcache = NULL;
    bool cached = esp_http_client_get_header(cli, "X-Cache", &xcache) ==
                      ESP_OK &&
                  xcache && strstr(xcache, "HIT") != NULL;
    if (code != 200) {
        int dur = (int)((esp_timer_get_time() - t0) / 1000);
        md_report_queue(reports, url, false, cached, 0, dur);
        md_session_drop(sess);
        if (code == 429) {
            md_err(err, err_cap,
                   "MangaDex busy (429) - wait a bit, tap to resume");
            return MD_PAGE_429;
        }
        if (err && err_cap) {
            if (code <= 0)
                snprintf(err, err_cap,
                         "Page %d failed (check Wi-Fi) - tap to resume",
                         page_no);
            else
                snprintf(err, err_cap, "Page %d failed (HTTP %d)",
                         page_no, code);
        }
        return MD_PAGE_FAIL;
    }
    int64_t want = esp_http_client_get_content_length(cli);
    if (want > (int64_t)MD_DL_PAGE_MAX) {
        md_session_drop(sess);
        md_err(err, err_cap, "A page is implausibly large - stopped");
        return MD_PAGE_FAIL;
    }
    FILE *f = fopen(part, "wb");
    if (!f) {
        md_session_drop(sess);
        md_err(err, err_cap, "Can't write to microSD");
        return MD_PAGE_FAIL;
    }
    size_t got = 0;
    int r = 0;
    bool ok = true, cancelled = false;
    while ((r = esp_http_client_read(cli, (char *)io_buf, 4096)) > 0) {
        /* Per-page wall clock: a trickling page held the heavy slot
         * (and a sleep wake) indefinitely; cancel only lands after a
         * chunk returns. 120 s is generous for a data-saver page. */
        if (esp_timer_get_time() - t0 > 120000000LL) { ok = false; break; }
        if (fwrite(io_buf, 1, (size_t)r, f) != (size_t)r) { ok = false; break; }
        got += (size_t)r;
        if (got > MD_DL_PAGE_MAX) { ok = false; break; }
        if (progress && !progress(ctx, done, total)) {
            cancelled = true;
            break;
        }
    }
    if (r < 0) ok = false;
    /* Chunked (want < 0): a connection dropped mid-page ends the
     * read loop like a finished page. Saving it would leave a
     * truncated image resume trusts forever; refuse so the .part
     * is removed and tap-to-resume refetches. */
    if (ok && !cancelled && want < 0 &&
        !esp_http_client_is_complete_data_received(cli))
        ok = false;
    if (fclose(f) != 0) ok = false;
    int dur = (int)((esp_timer_get_time() - t0) / 1000);
    md_report_queue(reports, url, ok && !cancelled, cached, got, dur);
    /* Full body read: close keeps the TLS session for the next page.
     * A short/failed read poisons it, so drop instead. */
    if (ok && !cancelled && (want < 0 || got == (size_t)want))
        esp_http_client_close(cli);
    else
        md_session_drop(sess);
    if (cancelled) {
        remove(part);
        return MD_PAGE_CANCEL;
    }
    if (!ok || got == 0 || (want >= 0 && got != (size_t)want)) {
        remove(part);
        if (err && err_cap)
            snprintf(err, err_cap, "Page %d interrupted - tap to resume",
                     page_no);
        return MD_PAGE_FAIL;
    }
    /* Skip what the reader cannot decode instead of saving it broken. */
    bool jpeg_magic = false;
    picco_md_img_t img = md_sniff_file(part, head_buf, &jpeg_magic);
    if (!md_img_decodable(img, jpeg_magic, got)) {
        remove(part);
        *skipped = true;
        ESP_LOGW(MD_TAG, "page %d skipped: undecodable format %d",
                 page_no, (int)img);
        return MD_PAGE_OK;
    }
    /* Name it for what it is, not what the feed claimed. */
    const char *ext = img == PICCO_MD_IMG_GIF ? "gif" :
                      (img == PICCO_MD_IMG_PNG ||
                       img == PICCO_MD_IMG_PNG_INTERLACED) ? "png" : "jpg";
    char dest[200];
    w = snprintf(dest, sizeof(dest), "%s/%03d.%s", dir, page_no, ext);
    if (w < 0 || (size_t)w >= sizeof(dest)) {
        remove(part);
        md_err(err, err_cap, "Can't save page to microSD");
        return MD_PAGE_FAIL;
    }
    if (rename(part, dest) != 0) {
        /* FAT rename-over-existing can fail: swap via .bak so a
         * failed second rename restores the old page, not deletes. */
        char bak[208];
        snprintf(bak, sizeof(bak), "%s.bak", dest);
        remove(bak);
        if (rename(dest, bak) != 0 || rename(part, dest) != 0) {
            rename(bak, dest);
            remove(part);
            md_err(err, err_cap, "Can't save page to microSD");
            return MD_PAGE_FAIL;
        }
        remove(bak);
    }
    return MD_PAGE_OK;
}

/* Skipped-page marker: a page the reader can't show (bad ext, bad
 * URL, undecodable after download) gets a .NNN.skip dotfile so a
 * resume counts it skipped without re-fetching the whole page only
 * to skip it again. The reader scan skips dotfiles and counts image
 * extensions only, so page count/resume are unaffected;
 * .picco-incomplete still stays while skipped>0. Markers carry a
 * version byte: legacy empty markers on a .gif page predate GIF
 * support (the ext alone skip-marked it, never downloaded), so
 * those retry once instead of skipping a now-renderable page
 * forever; a still-undecodable retry writes a versioned marker. */
static void md_skip_path(char *dst, size_t cap, const char *dir, int page)
{
    snprintf(dst, cap, "%s/.%03d.skip", dir, page);
}

static void md_skip_mark(const char *dir, int page)
{
    char mp[224];
    md_skip_path(mp, sizeof(mp), dir, page);
    FILE *mf = fopen(mp, "wb");
    if (mf) { fputs("2\n", mf); fclose(mf); }
}

static bool md_skip_marked(const char *dir, int page)
{
    char mp[224];
    struct stat st;
    md_skip_path(mp, sizeof(mp), dir, page);
    return stat(mp, &st) == 0 && !S_ISDIR(st.st_mode);
}

static bool md_skip_legacy(const char *dir, int page)
{
    char mp[224];
    struct stat st;
    md_skip_path(mp, sizeof(mp), dir, page);
    return stat(mp, &st) == 0 && !S_ISDIR(st.st_mode) && st.st_size == 0;
}

static void md_skip_clear(const char *dir, int page)
{
    char mp[224];
    md_skip_path(mp, sizeof(mp), dir, page);
    remove(mp);
}

int picco_md_download_chapter(const char *series_title,
                              const picco_md_chapter_t *ch,
                              picco_md_progress_cb progress, void *ctx,
                              picco_md_dl_result_t *result,
                              char *err, size_t err_cap)
{
    picco_md_dl_result_t res = {0};
    if (err && err_cap) err[0] = '\0';
    if (!ch || ch->external || ch->pages == 0 ||
        !md_uuid_ok(ch->id)) {
        md_err(err, err_cap, "External chapter - not downloadable");
        if (result) *result = res;
        return -1;
    }
    if (!picco_md_chapter_path(series_title, ch, res.dir, sizeof(res.dir))) {
        md_err(err, err_cap, "Chapter path too long");
        if (result) *result = res;
        return -1;
    }
    struct stat st;
    if (stat("/sdcard", &st) != 0 || !S_ISDIR(st.st_mode)) {
        md_err(err, err_cap, "Insert a microSD card first");
        if (result) *result = res;
        return -1;
    }

    /* @Home assignment: temporary baseUrl (~15 min), never cached. */
    char url[128];
    /* forcePort443: @Home nodes on odd ports are blocked by some
     * networks; 443-only nodes also make TLS session reuse reliable. */
    snprintf(url, sizeof(url), MD_API "/at-home/server/%s?forcePort443=true", ch->id);
    cJSON *root = md_get_json(url, err, err_cap); /* 429 reported as-is */
    if (!root) {
        if (err && err_cap && strstr(err, "unreachable") != NULL)
            md_err(err, err_cap, "Download failed (check Wi-Fi)");
        if (result) *result = res;
        return -1;
    }
    const cJSON *base_j = cJSON_GetObjectItemCaseSensitive(root, "baseUrl");
    const cJSON *chap_j = cJSON_GetObjectItemCaseSensitive(root, "chapter");
    const cJSON *hash_j =
        cJSON_GetObjectItemCaseSensitive(chap_j, "hash");
    const cJSON *saver_j =
        cJSON_GetObjectItemCaseSensitive(chap_j, "dataSaver");
    const char *base = cJSON_IsString(base_j) ? base_j->valuestring : NULL;
    const char *hash = cJSON_IsString(hash_j) ? hash_j->valuestring : NULL;
    bool base_ok = base && strncmp(base, "https://", 8) == 0 &&
                   strlen(base) < 256 && !strpbrk(base, " \"\\");
    if (!base_ok || !single_component(hash) || strlen(hash) > 128 ||
        !cJSON_IsArray(saver_j)) {
        md_err(err, err_cap, "Bad MangaDex @Home reply");
        cJSON_Delete(root);
        if (result) *result = res;
        return -1;
    }
    /* dataSaver length is authoritative (the feed's pages can lag),
     * capped so a bogus list cannot fill the card. */
    int listed = cJSON_GetArraySize(saver_j);
    bool truncated = listed > MD_DL_PAGES_MAX;
    res.total = truncated ? MD_DL_PAGES_MAX : listed;
    if (res.total <= 0) {
        md_err(err, err_cap, "MangaDex has no pages for this chapter");
        cJSON_Delete(root);
        if (result) *result = res;
        return -1;
    }
    /* Incomplete marker BEFORE downloading: a cancelled/failed/
     * skipped-pages chapter must never read as finished (Delete-
     * all-read safety). Removed only on a complete download. */
    {
        char mp[224];
        snprintf(mp, sizeof(mp), "%s/.picco-incomplete", res.dir);
        if (md_mkdir_p(res.dir)) {
            FILE *mf = fopen(mp, "wb");
            if (mf) fclose(mf);
        }
    }
    if (!md_mkdir_p(res.dir)) {
        md_err(err, err_cap, "Can't create chapter folder on microSD");
        cJSON_Delete(root);
        if (result) *result = res;
        return -1;
    }
    uint8_t *io_buf = heap_caps_malloc(4096, MALLOC_CAP_SPIRAM |
                                                 MALLOC_CAP_8BIT);
    uint8_t *head_buf = heap_caps_malloc(65536, MALLOC_CAP_SPIRAM |
                                                    MALLOC_CAP_8BIT);
    if (!io_buf || !head_buf) {
        free(io_buf);
        free(head_buf);
        md_err(err, err_cap, "Out of memory");
        cJSON_Delete(root);
        if (result) *result = res;
        return -1;
    }

    md_reports_t reports = {0};
    md_session_t sess = {0};
    int rc = 0;
    int done = 0;
    if (progress && !progress(ctx, 0, res.total)) {
        res.cancelled = true;
        rc = 1;
    }
    const cJSON *file_j = saver_j->child;
    for (int i = 0; rc == 0 && i < res.total && file_j;
         i++, file_j = file_j->next) {
        const char *file =
            cJSON_IsString(file_j) ? file_j->valuestring : NULL;
        char ext[8];
        if (!file || !picco_md_page_ext(file, ext, sizeof(ext))) {
            res.skipped++; /* webp/traversal: reader can't show it */
            md_skip_mark(res.dir, i + 1);
            done++;
            if (progress && !progress(ctx, done, res.total)) {
                res.cancelled = true;
                rc = 1;
            }
            continue;
        }
        /* Resume: a complete page from an earlier run (any decodable
         * extension — the sniffed name may differ from the feed's)
         * is kept, not re-fetched. Rename-only-on-complete makes an
         * existing non-empty page trustworthy; still sniff it so a
         * progressive page copied by sync counts as skipped, not read. */
        bool present = false;
        static const char *const exts[4] = {"jpg", "jpeg", "png", "gif"};
        for (int e = 0; e < 4 && !present; e++) {
            char dest[200];
            int w = snprintf(dest, sizeof(dest), "%s/%03d.%s", res.dir,
                             i + 1, exts[e]);
            if (w < 0 || (size_t)w >= sizeof(dest)) continue;
            if (stat(dest, &st) != 0 || st.st_size <= 0 ||
                S_ISDIR(st.st_mode))
                continue;
            bool jpeg_magic = false;
            picco_md_img_t img = md_sniff_file(dest, head_buf, &jpeg_magic);
            if (md_img_decodable(img, jpeg_magic, (size_t)st.st_size)) {
                present = true;
            } else {
                /* Undecodable copy (e.g. progressive page from sync):
                 * delete it and fetch fresh below instead of counting
                 * it skipped on every resume forever. */
                ESP_LOGW(MD_TAG, "page %d present but undecodable, refetch",
                         i + 1);
                remove(dest);
            }
        }
        if (present) {
            /* A decodable page on the card (e.g. copied by sync)
             * supersedes any earlier skip marker. */
            md_skip_clear(res.dir, i + 1);
            res.resumed++;
            done++;
            if (progress && !progress(ctx, done, res.total)) {
                res.cancelled = true;
                rc = 1;
            }
            continue;
        }
        if (md_skip_marked(res.dir, i + 1) &&
            !md_skip_legacy(res.dir, i + 1)) {
            /* Skipped on an earlier run: count it without
             * re-fetching a page the reader can't show. (Legacy
             * empty markers fall through once — GIF bytes may hide
             * under a .jpg name too; see md_skip_mark.) */
            res.skipped++;
            done++;
            if (progress && !progress(ctx, done, res.total)) {
                res.cancelled = true;
                rc = 1;
            }
            continue;
        }
        char page_url[448];
        if (!picco_md_page_url(base, hash, file, page_url,
                               sizeof(page_url))) {
            res.skipped++;
            md_skip_mark(res.dir, i + 1);
            done++;
            continue;
        }
        bool skipped = false;
        enum md_page_rc prc = md_download_page(
            &sess, page_url, res.dir, i + 1, ext, io_buf, head_buf, progress, ctx,
            done, res.total, &reports, &skipped, err, err_cap);
        if (prc == MD_PAGE_CANCEL) {
            res.cancelled = true;
            rc = 1;
            break;
        }
        if (prc != MD_PAGE_OK) { /* FAIL or 429: stop, resume later */
            rc = 1;
            break;
        }
        if (skipped) {
            res.skipped++;
            md_skip_mark(res.dir, i + 1);
        } else res.saved++;
        done++;
        if (progress && !progress(ctx, done, res.total)) {
            res.cancelled = true;
            rc = 1;
        }
    }
    /* Queued @Home reports, best-effort; a cancel stays prompt and
     * drops the remainder instead of POSTing through it. */
    md_session_drop(&sess);
    if (!res.cancelled) md_report_flush(&reports);
    free(reports.items);
    free(io_buf);
    free(head_buf);
    cJSON_Delete(root);
    if (rc == 0 && truncated) {
        if (err && err_cap)
            snprintf(err, err_cap,
                     "Chapter has over %d pages - first %d saved",
                     MD_DL_PAGES_MAX, MD_DL_PAGES_MAX);
        rc = 1;
    }
    if (rc == 0 && res.skipped == 0 && !truncated) {
        char mp[224];
        snprintf(mp, sizeof(mp), "%s/.picco-incomplete", res.dir);
        remove(mp);
    }
    ESP_LOGI(MD_TAG, "download %s: %d saved, %d resumed, %d skipped of %d%s",
             res.dir, res.saved, res.resumed, res.skipped, res.total,
             res.cancelled ? " (cancelled)" : "");
    if (result) *result = res;
    return rc;
}
#endif /* ESP_PLATFORM */
