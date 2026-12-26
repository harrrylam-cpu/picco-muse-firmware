/* Apps-grid pure helpers, host-tested (tests/test_picco_apps.c).
 * The scan reads only the head of each app JSON (no full parse on the
 * UI task), so these have to be right on partial, hand-edited files. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* A file in /sdcard/apps that should list as a tile: a real .json
 * name (any case - FAT is case-insensitive, so "Weather.JSON" copied
 * from a PC must not vanish), not a dotfile, with a stem. The three
 * timer files live in the Timer hub instead of the grid. */
static inline bool picco_app_file_name(const char *name)
{
    if (!name || name[0] == '.' || name[0] == '\0') return false;
    size_t l = strlen(name);
    if (l < 6) return false;                 /* at least "a.json" */
    const char *ext = name + l - 5;
    const char *want = ".json";
    for (int i = 0; i < 5; i++) {
        char a = ext[i], b = want[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (a != b) return false;
    }
    static const char *const HUB[] = {
        "timer.json", "stopwatch.json", "focus-timer.json",
    };
    for (size_t i = 0; i < sizeof(HUB) / sizeof(HUB[0]); i++) {
        const char *a = name, *b = HUB[i];
        while (*a && *b) {
            char ca = *a, cb = *b;
            if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
            if (ca != cb) break;
            a++; b++;
        }
        if (*a == '\0' && *b == '\0') return false;
    }
    return true;
}

/* Built-in JSON files seeded on the card: unused ones stay hidden
 * (Harry debloat), opened ones keep their tile. Weather is exempt
 * in the scan (Home tile). */
static inline bool picco_app_builtin_file(const char *name)
{
    if (!name) return false;
    static const char *const FILES[] = {
        "morning-routine.json", "spanish-verbs.json", "dash-notes.json",
        "french-basics.json", "reading-reset.json", "new-year.json",
        "weather.json",
    };
    for (size_t i = 0; i < sizeof(FILES) / sizeof(FILES[0]); i++) {
        const char *a = name, *b = FILES[i];
        while (*a && *b) {
            char ca = *a, cb = *b;
            if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
            if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
            if (ca != cb) break;
            a++; b++;
        }
        if (*a == '\0' && *b == '\0') return true;
    }
    return false;
}

/* Types merged into hubs, never their own tile: timer/stopwatch in
 * the Timer hub tabs, quotes/flashcards in Daily. */
static inline bool picco_app_hub_type(const char *type)
{
    if (!type) return false;
    return strcmp(type, "timer") == 0 || strcmp(type, "stopwatch") == 0 ||
           strcmp(type, "quotes") == 0 || strcmp(type, "flashcards") == 0;
}

/* Stable most-used order for hub rows (Play): indices sorted by
 * count descending, ties keep canonical order. n small. */
static inline void picco_hub_most_used_order(const uint16_t *counts, int n,
                                             int *order)
{
    if (!counts || !order || n <= 0) return;
    for (int i = 0; i < n; i++) order[i] = i;
    for (int i = 1; i < n; i++) {
        int tmp = order[i], j = i - 1;
        while (j >= 0 && counts[order[j]] < counts[tmp]) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = tmp;
    }
}

/* Case-insensitive tile order (then exact, so it is total): the grid
 * used raw readdir order, so tiles jumped around between scans and
 * the focus ring landed on a different app after Back. */
static inline int picco_app_name_cmp(const char *a, const char *b)
{
    if (!a) a = "";
    if (!b) b = "";
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    while (*x && *y) {
        int ca = *x, cb = *y;
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return ca - cb;
        x++; y++;
    }
    if (*x != *y) return (int)*x - (int)*y;
    return strcmp(a, b);
}

/* Case-insensitive identity (FAT names, tile names): picco_app_name_cmp
 * breaks fold-ties by exact spelling for a total order, so cmp == 0 is
 * NOT identity -- "Weather.JSON" missed the weather exemption and
 * vanished as an unused builtin, a JSON app named "briefing" dodged
 * the Briefing hide, and "Tetris"/"tetris" never numbered. */
static inline bool picco_app_name_eq(const char *a, const char *b)
{
    if (!a) a = "";
    if (!b) b = "";
    while (*a && *b) {
        int ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == *b;
}

static inline int picco_app_hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Decode one JSON string body starting just past the opening quote.
 * With out NULL it only measures. Returns bytes the decoded text
 * needs (excluding NUL), or -1 when the string is not valid JSON
 * (raw control, bad escape, unterminated in the head we read).
 * *end_out lands just past the closing quote. Whitespace escapes
 * become a space: tile names are one line. Edge spaces trim:
 * an NBSP-padded " Briefing " dodged the Briefing hide and a
 * "timer " type missed its hub, exactly the identity the
 * invisible-blank decoding above was meant to restore. */
static inline long picco_app_json_str(const char *p, char *out, size_t cap,
                                      const char **end_out)
{
    long n = 0;
    long pending_spaces = 0;   /* held until a non-space follows */
    bool any_nonspace = false;
    while (*p && *p != '"') {
        unsigned char ch = (unsigned char)*p;
        char buf[4];
        int blen = 0;
        if (ch < 0x20) return -1;
        if (ch != '\\') {
            /* Invisible blanks draw tofu on tiles (and a ZWSP-only
             * name bypassed the filename fallback, a padded type
             * missed its hub): DEL/C1 controls drop (NEL reads as
             * a space), NBSP/narrow NBSP and the
             * typographic/ideographic spaces (U+1680, U+2000-200A,
             * U+2028/U+2029, U+205F, U+3000) read as a space;
             * ZWSP/BOM/word-joiner/
             * soft-hyphen, bidi marks/controls (LRM/RLM,
             * U+202A-202E, U+2066-2069, U+180E), invisible
             * operators (U+2061-2064), deprecated format controls
             * (U+206A-206F), the Arabic letter mark (U+061C),
             * variation selectors (U+FE00-FE0F) and interlinear
             * anchors (U+FFF9-FFFB) drop. ZWNJ/ZWJ are
             * real joiners and stay. */
            const unsigned char *u = (const unsigned char *)p;
            if (u[0] == 0x7F) {
                p++;                 /* DEL: drop, draws tofu */
            } else if (u[0] == 0xC2 && u[1] >= 0x80 && u[1] <= 0x9F) {
                /* C1 controls: same class; NEL is a line break */
                if (u[1] == 0x85) buf[blen++] = ' ';
                p += 2;
            } else if (u[0] == 0xC2 && (u[1] == 0xA0 || u[1] == 0xAD)) {
                if (u[1] == 0xA0) buf[blen++] = ' ';
                p += 2;
            } else if (u[0] == 0xE1 && u[1] == 0x9A && u[2] == 0x80) {
                buf[blen++] = ' ';   /* U+1680 Ogham space */
                p += 3;
            } else if (u[0] == 0xE2 && u[1] == 0x80 &&
                       ((u[2] >= 0x80 && u[2] <= 0x8A) ||
                        u[2] == 0xA8 || u[2] == 0xA9 ||
                        u[2] == 0xAF)) {
                buf[blen++] = ' ';   /* U+2000-200A, U+2028/9, U+202F */
                p += 3;
            } else if (u[0] == 0xE2 && u[1] == 0x80 &&
                       (u[2] == 0x8B || u[2] == 0x8E || u[2] == 0x8F ||
                        (u[2] >= 0xAA && u[2] <= 0xAE))) {
                p += 3;              /* ZWSP, LRM/RLM, U+202A-202E */
            } else if (u[0] == 0xE2 && u[1] == 0x81 && u[2] == 0x9F) {
                buf[blen++] = ' ';   /* U+205F */
                p += 3;
            } else if (u[0] == 0xE2 && u[1] == 0x81 &&
                       (u[2] == 0xA0 ||
                        (u[2] >= 0xA1 && u[2] <= 0xA4) ||
                        (u[2] >= 0xA6 && u[2] <= 0xAF))) {
                /* word joiner, invisible operators U+2061-2064,
                 * isolates U+2066-2069, deprecated U+206A-206F */
                p += 3;
            } else if (u[0] == 0xE3 && u[1] == 0x80 && u[2] == 0x80) {
                buf[blen++] = ' ';   /* U+3000 ideographic space */
                p += 3;
            } else if (u[0] == 0xE1 && u[1] == 0xA0 && u[2] == 0x8E) {
                p += 3;              /* U+180E */
            } else if (u[0] == 0xD8 && u[1] == 0x9C) {
                p += 2;              /* U+061C Arabic letter mark */
            } else if (u[0] == 0xEF && u[1] == 0xB8 &&
                       u[2] >= 0x80 && u[2] <= 0x8F) {
                p += 3;              /* U+FE00-FE0F variation selectors */
            } else if (u[0] == 0xEF && u[1] == 0xBF &&
                       u[2] >= 0xB9 && u[2] <= 0xBB) {
                p += 3;              /* U+FFF9-FFFB interlinear anchors */
            } else if (u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) {
                p += 3;
            } else {
                buf[blen++] = (char)ch;
                p++;
            }
        } else {
            p++;
            switch (*p) {
            case '"': buf[blen++] = '"'; p++; break;
            case '\\': buf[blen++] = '\\'; p++; break;
            case '/': buf[blen++] = '/'; p++; break;
            case 'b': case 'f': case 'n': case 'r': case 't':
                buf[blen++] = ' '; p++; break;
            case 'u': {
                uint32_t cp = 0;
                for (int i = 1; i <= 4; i++) {
                    int h = picco_app_hex(p[i]);
                    if (h < 0) return -1;
                    cp = cp * 16u + (uint32_t)h;
                }
                p += 5;
                if (cp >= 0xD800 && cp <= 0xDBFF &&
                    p[0] == '\\' && p[1] == 'u') {
                    uint32_t lo = 0;
                    bool ok = true;
                    for (int i = 2; i <= 5; i++) {
                        int h = picco_app_hex(p[i]);
                        if (h < 0) { ok = false; break; }
                        lo = lo * 16u + (uint32_t)h;
                    }
                    if (ok && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000u + ((cp - 0xD800u) << 10) +
                             (lo - 0xDC00u);
                        p += 6;
                    } else {
                        cp = '?';   /* lone surrogate */
                    }
                } else if (cp >= 0xD800 && cp <= 0xDFFF) {
                    cp = '?';
                }
                if (cp == 0) return -1;      /* NUL in a name/type */
                if (cp == 0xA0 || cp == 0x1680 || cp == 0x202F ||
                    (cp >= 0x2000 && cp <= 0x200A) ||
                    cp == 0x2028 || cp == 0x2029 ||
                    cp == 0x205F || cp == 0x3000) {
                    buf[blen++] = ' ';       /* NBSP / typographic */
                } else if (cp == 0xAD || cp == 0x200B ||
                           cp == 0x200E || cp == 0x200F ||
                           (cp >= 0x202A && cp <= 0x202E) ||
                           (cp >= 0x2066 && cp <= 0x2069) ||
                           cp == 0x180E ||
                           cp == 0x2060 || cp == 0xFEFF ||
                           (cp >= 0x2061 && cp <= 0x2064) ||
                           (cp >= 0x206A && cp <= 0x206F) ||
                           cp == 0x061C ||
                           (cp >= 0xFE00 && cp <= 0xFE0F) ||
                           (cp >= 0xFFF9 && cp <= 0xFFFB)) {
                    /* soft hyphen / ZWSP / bidi / word joiner /
                     * BOM / invisible operators / deprecated
                     * format controls / Arabic mark / variation
                     * selectors / interlinear anchors: drop */
                } else if (cp < 0x20 || cp == 0x85) {
                    buf[blen++] = ' ';   /* whitespace ctrl / NEL */
                } else if (cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) {
                    /* DEL / C1 controls: drop, they draw as tofu
                     * and a control-only name shadowed the
                     * filename fallback with a blank tile */
                } else if (cp < 0x80) {
                    buf[blen++] = (char)cp;
                } else if (cp < 0x800) {
                    buf[blen++] = (char)(0xC0 | (cp >> 6));
                    buf[blen++] = (char)(0x80 | (cp & 0x3F));
                } else if (cp < 0x10000) {
                    buf[blen++] = (char)(0xE0 | (cp >> 12));
                    buf[blen++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                    buf[blen++] = (char)(0x80 | (cp & 0x3F));
                } else {
                    buf[blen++] = (char)(0xF0 | (cp >> 18));
                    buf[blen++] = (char)(0x80 | ((cp >> 12) & 0x3F));
                    buf[blen++] = (char)(0x80 | ((cp >> 6) & 0x3F));
                    buf[blen++] = (char)(0x80 | (cp & 0x3F));
                }
                break;
            }
            default:
                return -1;                    /* not a JSON escape */
            }
        }
        for (int i = 0; i < blen; i++) {
            if (buf[i] == ' ') {
                if (any_nonspace) pending_spaces++;
                continue;               /* leading edge: drop */
            }
            any_nonspace = true;
            while (pending_spaces > 0) {
                if (out && (size_t)n + 1 < cap) out[n] = ' ';
                n++;
                pending_spaces--;
            }
            if (out && (size_t)n + 1 < cap) out[n] = buf[i];
            n++;
        }
    }
    if (*p != '"') return -1;
    if (end_out) *end_out = p + 1;
    if (!any_nonspace) return -1;   /* "" or "   ": filename wins */
    if (out) {
        if ((size_t)n + 1 > cap) return -1;   /* whole or nothing */
        out[n] = '\0';
    }
    return n;
}

/* Extract a top-level string field ("name"/"type"/"title") from a
 * JSON head. Only depth-1 keys count, and strings are skipped
 * properly, so a "name" inside a description or a nested object
 * can't impersonate the app's name (the old strstr search could).
 * On false, out is untouched. */
static inline bool picco_app_json_string(const char *js, const char *key,
                                         char *out, size_t cap)
{
    if (!js || !key || !out || cap < 2) return false;
    size_t klen = strlen(key);
    int depth = 0;
    const char *p = js;
    while (*p) {
        if (*p == '{' || *p == '[') { depth++; p++; continue; }
        if (*p == '}' || *p == ']') { if (depth > 0) depth--; p++; continue; }
        if (*p != '"') { p++; continue; }
        /* A string token: is it our key, at the top level? */
        char kbuf[24];
        const char *end = NULL;
        long kn = picco_app_json_str(p + 1, kbuf, sizeof(kbuf), &end);
        if (!end) return false;       /* torn head: stop, don't guess */
        bool is_key = depth == 1 && kn == (long)klen &&
                      memcmp(kbuf, key, klen) == 0;
        p = end;
        if (!is_key) continue;
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        if (*p != ':') continue;
        p++;
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        if (*p != '"') return false;  /* name/type must be a string */
        long vn = picco_app_json_str(p + 1, NULL, 0, NULL);
        if (vn < 0 || (size_t)vn + 1 > cap) return false;
        return picco_app_json_str(p + 1, out, cap, NULL) >= 0;
    }
    return false;
}

/* Side-key Down in the 4-wide grid: one row down, or the last
 * tile when the row below is partial (focus 14/15 of 18 apps
 * used to stick with apps 16/17 unreachable by key). Stays put
 * on the last row; -1 when there is nothing to focus. */
static inline int picco_app_grid_down(int focus, int count, int cols)
{
    if (count <= 0 || cols <= 0 || focus < 0) return -1;
    if (focus >= count) focus = count - 1;
    if (focus + cols < count) return focus + cols;
    if (focus / cols < (count - 1) / cols) return count - 1;
    return focus;
}

/* Checklist marks: one bit per item, 64 items (was 32, so item 33+
 * could never be checked and "all done" never fired). */
#define PICCO_APP_CHECK_MAX 64
static inline int picco_app_checks_done(uint64_t checks, int n)
{
    if (n > PICCO_APP_CHECK_MAX) n = PICCO_APP_CHECK_MAX;
    int done = 0;
    for (int i = 0; i < n; i++)
        if (checks & (1ull << i)) done++;
    return done;
}

/* Quote of the day from the local day number; n<=0 has no quote. */
static inline int picco_app_quote_idx(uint32_t local_day, int n)
{
    if (n <= 0) return 0;
    return (int)(local_day % (uint32_t)n);
}

/* App state file "<checks> <idx>": strict, so a torn write
 * ("123abc", a wrapped negative, an overflowing mark word) falls
 * back to the .bak instead of inventing checklist marks. The index
 * clamps to the range the UI has always allowed. */
static inline bool picco_app_state_parse(const char *line,
                                         uint64_t *checks_out,
                                         int *idx_out)
{
    if (!line || !checks_out || !idx_out) return false;
    const char *p = line;
    if (*p < '0' || *p > '9') return false;
    uint64_t checks = 0;
    while (*p >= '0' && *p <= '9') {
        unsigned d = (unsigned)(*p - '0');
        if (checks > (UINT64_MAX - d) / 10u) return false;
        checks = checks * 10u + d;
        p++;
    }
    if (*p != ' ' && *p != '\t') return false;
    while (*p == ' ' || *p == '\t') p++;
    bool neg = false;
    if (*p == '-') { neg = true; p++; }
    if (*p < '0' || *p > '9') return false;
    long idx = 0;
    while (*p >= '0' && *p <= '9') {
        if (idx < 1000000L) idx = idx * 10L + (*p - '0');
        p++;
    }
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '\0') return false;
    if (neg) idx = -idx;
    *checks_out = checks;
    *idx_out = idx < 0 ? 0 : (idx > 100000 ? 100000 : (int)idx);
    return true;
}
