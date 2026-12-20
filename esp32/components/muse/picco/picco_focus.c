/*
 * BOOX Picco — night schedule, Pomodoro, highlights, sync ETA.
 * Pure logic; see picco_focus.h.
 */

#include "picco_focus.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

bool picco_night_active(bool enabled, int start_min, int end_min,
                        int now_min)
{
    if (!enabled) return false;
    start_min %= 1440; if (start_min < 0) start_min += 1440;
    end_min %= 1440;   if (end_min < 0) end_min += 1440;
    now_min %= 1440;   if (now_min < 0) now_min += 1440;
    if (start_min == end_min) return false;      /* half-set: never */
    if (start_min < end_min)                     /* same-day window */
        return now_min >= start_min && now_min < end_min;
    return now_min >= start_min || now_min < end_min;   /* wraps */
}

int picco_night_brightness(int saved_pct)
{
    if (saved_pct <= 0) return 0;        /* light was off: stay off */
    if (saved_pct < 15) return saved_pct;
    return 15;                           /* dim, still readable */
}

void picco_pomo_init(picco_pomo_t *p)
{
    if (!p) return;
    p->phase = PICCO_POMO_IDLE;
    p->remaining_s = PICCO_POMO_FOCUS_S;
    p->cycles = 0;
    p->running = false;
}

/* Corrupt/legacy state must not run the clock backwards or past a
 * phase: invalid phase idles, remaining clamps into the phase, the
 * cycle count saturates instead of wrapping. */
static void pomo_sanitize(picco_pomo_t *p)
{
    if (p->cycles < 0) p->cycles = 0;
    if (p->cycles > 100000) p->cycles = 100000;
    if (p->phase != PICCO_POMO_FOCUS && p->phase != PICCO_POMO_BREAK) {
        p->phase = PICCO_POMO_IDLE;
        p->remaining_s = PICCO_POMO_FOCUS_S;
        p->running = false;
        return;
    }
    /* A break is long only after every 4th focus; clamping a short
     * break to the long total let corrupt state stretch 5 min to 15. */
    int total = p->phase == PICCO_POMO_BREAK
                    ? (p->cycles > 0 && p->cycles % 4 == 0 &&
                               p->cycles < 100000
                           ? PICCO_POMO_LONG_BREAK_S
                           : PICCO_POMO_BREAK_S)
                    : PICCO_POMO_FOCUS_S;
    if (p->remaining_s < 1) p->remaining_s = 1;
    if (p->remaining_s > total) p->remaining_s = total;
}

bool picco_pomo_toggle(picco_pomo_t *p)
{
    if (!p) return false;
    pomo_sanitize(p);
    if (p->phase == PICCO_POMO_IDLE) {
        p->phase = PICCO_POMO_FOCUS;
        p->remaining_s = PICCO_POMO_FOCUS_S;
        p->running = true;
    } else {
        p->running = !p->running;
    }
    return p->running;
}

void picco_pomo_reset(picco_pomo_t *p)
{
    if (!p) return;
    pomo_sanitize(p);
    int cycles = p->cycles;   /* the sitting's count survives a reset */
    picco_pomo_init(p);
    p->cycles = cycles;
}

int picco_pomo_tick(picco_pomo_t *p, int elapsed_s)
{
    if (!p) return 0;
    pomo_sanitize(p);
    if (!p->running || elapsed_s <= 0 || p->phase == PICCO_POMO_IDLE)
        return 0;
    if (elapsed_s < p->remaining_s) {
        p->remaining_s -= elapsed_s;
        return 0;
    }
    int leftover = elapsed_s - p->remaining_s;
    if (p->phase == PICCO_POMO_FOCUS) {
        if (p->cycles < 100000) p->cycles++;
        p->phase = PICCO_POMO_BREAK;
        /* At the cycle cap the count stops moving, so %4==0 would
         * pay the long break (and set-of-four XP) on every focus
         * forever — including from a corrupt cycles value clamped
         * to the cap. Saturated cycles earn the plain break. */
        p->remaining_s = (p->cycles % 4 == 0 && p->cycles < 100000)
                             ? PICCO_POMO_LONG_BREAK_S
                             : PICCO_POMO_BREAK_S;
        if (leftover < p->remaining_s) p->remaining_s -= leftover;
        else p->remaining_s = 1;   /* one transition per call */
        return 1;
    }
    p->phase = PICCO_POMO_FOCUS;
    p->remaining_s = PICCO_POMO_FOCUS_S;
    if (leftover < p->remaining_s) p->remaining_s -= leftover;
    else p->remaining_s = 1;
    return 2;
}

int picco_pomo_xp(int cycles_done)
{
    if (cycles_done <= 0) return 0;
    /* Saturated count (see tick): no set-of-four bonus on repeat. */
    if (cycles_done >= 100000) return 10;
    return cycles_done % 4 == 0 ? 25 : 10;   /* set of four pays more */
}

/* Length minus a trailing partial UTF-8 sequence (cap cut into it). */
static size_t utf8_trim_partial(const char *s, size_t o)
{
    size_t back = o;
    while (back > 0 && o - back < 3 &&
           ((unsigned char)s[back - 1] & 0xC0) == 0x80)
        back--;
    if (back == 0) return 0;   /* nothing but continuation bytes */
    unsigned char lead = (unsigned char)s[back - 1];
    if (lead >= 0x80 && lead < 0xC2) return back - 1;  /* invalid lead */
    if (lead > 0xF4) return back - 1;
    size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                  : lead >= 0xC0 ? 2 : 1;
    return o - (back - 1) < need ? back - 1 : o;
}

size_t picco_highlight_clean(const char *in, char *out, size_t cap)
{
    if (!in || !out || cap < 8) return 0;
    size_t o = 0;
    bool pending_space = false;
    bool cut = false;   /* quotable text remained past the cap */
    for (const char *p = in; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == 0x01) {   /* \x01IMG <path>: skip to end of line */
            while (*p && *p != '\n') p++;
            if (!*p) break;
            pending_space = o > 0;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            pending_space = o > 0;
            continue;
        }
        if (c < 0x20 || c == 0x7F) continue;   /* other control bytes */
        /* Copy whole valid UTF-8 sequences; a torn/invalid byte
         * becomes one '?' (a run collapses) instead of tofu bytes
         * landing in highlights.txt and the Drive export. */
        size_t seq = 1;
        bool valid = true;
        if (c >= 0xC2 && c <= 0xDF) seq = 2;
        else if (c >= 0xE0 && c <= 0xEF) seq = 3;
        else if (c >= 0xF0 && c <= 0xF4) seq = 4;
        else if (c >= 0x80) valid = false;
        if (valid && seq > 1) {
            for (size_t k = 1; k < seq; k++) {
                unsigned char cc = (unsigned char)p[k];
                if ((cc & 0xC0) != 0x80) { valid = false; break; }
            }
            unsigned char c1 = (unsigned char)p[1];
            if (valid && ((c == 0xE0 && c1 < 0xA0) ||   /* overlong */
                          (c == 0xED && c1 > 0x9F) ||   /* surrogate */
                          (c == 0xF0 && c1 < 0x90) ||   /* overlong */
                          (c == 0xF4 && c1 > 0x8F)))    /* > U+10FFFF */
                valid = false;
        }
        if (pending_space) {
            if (o + 1 >= cap - 4) { cut = true; break; }
            out[o++] = ' ';
            pending_space = false;
        }
        if (!valid) {
            if (o == 0 || out[o - 1] != '?') {
                if (o + 1 >= cap - 4) { cut = true; break; }
                out[o++] = '?';
            }
            continue;
        }
        if (o + seq >= cap - 4) { cut = true; break; }
        memcpy(out + o, p, seq);
        o += seq;
        p += seq - 1;
    }
    /* Truncated mid-text: back off to a word boundary, add "...".
     * The old length-guess missed cuts at small caps, serving a
     * mid-word clip (or trailing space) as if it were the whole
     * quote; the loop now records the cut itself. */
    if (!cut) while (o > 0 && out[o - 1] == ' ') o--;
    if (cut) {
        size_t kept = o;
        while (o > 0 && out[o - 1] != ' ') o--;
        if (o > 0) o--;   /* the space itself */
        else o = kept;    /* spaceless (CJK/URL): keep the prefix */
        o = utf8_trim_partial(out, o);
        if (o + 4 < cap) {
            memcpy(out + o, "...", 3);
            o += 3;
        }
    }
    if (!cut) o = utf8_trim_partial(out, o);
    out[o] = '\0';
    return o;
}

/* One record field: '|' (the separator), newlines and controls
 * become spaces, runs collapse, ends trim, UTF-8 tail stays whole.
 * A title like "A | B\nC" used to break the record's own format. */
static size_t highlight_field(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    bool pending_space = false;
    for (const char *p = in; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '|' || c < 0x20 || c == 0x7F) c = ' ';
        if (c == ' ') { pending_space = o > 0; continue; }
        /* Same UTF-8 rule as the quote cleaner: valid sequences
         * whole, invalid bytes one collapsed '?' -- a torn title
         * used to land raw in highlights.txt / the Drive export. */
        size_t seq = 1;
        bool valid = true;
        if (c >= 0xC2 && c <= 0xDF) seq = 2;
        else if (c >= 0xE0 && c <= 0xEF) seq = 3;
        else if (c >= 0xF0 && c <= 0xF4) seq = 4;
        else if (c >= 0x80) valid = false;
        if (valid && seq > 1) {
            for (size_t k = 1; k < seq; k++) {
                if (((unsigned char)p[k] & 0xC0) != 0x80) {
                    valid = false;
                    break;
                }
            }
            unsigned char c1 = (unsigned char)p[1];
            if (valid && ((c == 0xE0 && c1 < 0xA0) ||
                          (c == 0xED && c1 > 0x9F) ||
                          (c == 0xF0 && c1 < 0x90) ||
                          (c == 0xF4 && c1 > 0x8F)))
                valid = false;
        }
        size_t need = (pending_space ? 1 : 0) + (valid ? seq : 1);
        if (!valid && o > 0 && out[o - 1] == '?' && !pending_space)
            continue;   /* collapse a run of invalid bytes */
        if (o + need >= cap) break;   /* no trailing pending space */
        if (pending_space) out[o++] = ' ';
        pending_space = false;
        if (valid) {
            memcpy(out + o, p, seq);
            o += seq;
            p += seq - 1;
        } else {
            out[o++] = '?';
        }
    }
    o = utf8_trim_partial(out, o);
    out[o] = '\0';
    return o;
}

size_t picco_highlight_format(const char *book, int pct,
                              const char *quote, char *out, size_t cap)
{
    if (!book || !quote || !out || cap < 16) return 0;
    char b[96], q[320];
    if (!highlight_field(book, b, sizeof(b)) ||
        !highlight_field(quote, q, sizeof(q)))
        return 0;
    int n;
    if (pct >= 0 && pct <= 100)
        n = snprintf(out, cap, "%s | %d%% | %s", b, pct, q);
    else
        n = snprintf(out, cap, "%s | %s", b, q);
    /* Truncated record = a clipped quote saved as if whole: fail
     * instead, so the caller toasts honestly. */
    if (n < 0 || (size_t)n >= cap) return 0;
    return (size_t)n;
}

int picco_sync_eta(int done, int total, int elapsed_s, int *rate_x10)
{
    if (rate_x10) *rate_x10 = 0;
    if (done <= 0 || total <= 0 || elapsed_s <= 0) return -1;
    /* int64 throughout: done*10 and (total-done)*elapsed overflow
     * 32-bit long on a big library after a long stall. */
    int64_t rate = (int64_t)done * 10 / elapsed_s;
    if (rate_x10) *rate_x10 = rate > INT_MAX ? INT_MAX : (int)rate;
    if (done >= total) return 0;
    /* ETA from the average rate; downloads are bursty (skips fly,
     * pages crawl) so this is "about", and the text says so. */
    int64_t eta = (int64_t)(total - done) * elapsed_s / done;
    return eta > 86400 ? 86400 : (int)eta;
}

size_t picco_sync_progress_text(char *out, size_t cap, int done,
                                int total, int elapsed_s)
{
    if (!out || cap < 16) return 0;
    if (done < 0) done = 0;
    if (total < 0) total = 0;
    int rate_x10 = 0;
    int eta = picco_sync_eta(done, total, elapsed_s, &rate_x10);
    int n;
    if (eta < 0) {
        n = snprintf(out, cap, "%d of %d items...", done, total);
    } else if (eta == 0) {
        n = snprintf(out, cap, "%d of %d items - done", done, total);
    } else if (eta < 90) {
        n = snprintf(out, cap, "%d of %d - %d.%d/s, about %d s left",
                     done, total, rate_x10 / 10, rate_x10 % 10, eta);
    } else {
        n = snprintf(out, cap, "%d of %d - %d.%d/s, about %d min left",
                     done, total, rate_x10 / 10, rate_x10 % 10,
                     (eta + 30) / 60);
    }
    if (n < 0) return 0;
    return (size_t)n < cap ? (size_t)n : cap - 1;
}

void picco_version_label(const char *version, char *name, size_t name_cap,
                         char *hash, size_t hash_cap)
{
    if (name && name_cap) name[0] = '\0';
    if (hash && hash_cap) hash[0] = '\0';
    if (!version || !version[0]) {
        if (name && name_cap) snprintf(name, name_cap, "?");
        return;
    }
    const char *plus = strchr(version, '+');
    if (plus && plus != version) {
        size_t n = (size_t)(plus - version);
        if (name && name_cap) {
            if (n >= name_cap) n = name_cap - 1;
            memcpy(name, version, n);
            name[n] = '\0';
        }
        if (hash && hash_cap) snprintf(hash, hash_cap, "%s", plus + 1);
        return;
    }
    /* Old CI: 0.0.0-dev.<sha7> — name stays, hash is the suffix. */
    const char *dot = strrchr(version, '.');
    if (name && name_cap) snprintf(name, name_cap, "%s", version);
    if (hash && hash_cap && dot && strlen(dot + 1) >= 7)
        snprintf(hash, hash_cap, "%s", dot + 1);
}

/* Find "vol"/"ch" style number in a name, x100, -1 if absent. */
static int order_num(const char *s, const char *kw1, const char *kw2)
{
    for (const char *p = s; *p; p++) {
        const char *kws[2] = {kw1, kw2};
        for (int k = 0; k < 2; k++) {
            const char *kw = kws[k];
            if (!kw) continue;
            size_t kl = strlen(kw);
            bool match = true;
            for (size_t i = 0; i < kl; i++) {
                char a = p[i], b = kw[i];
                if (!a) { match = false; break; }   /* never past NUL */
                if (a >= 'A' && a <= 'Z') a += 32;
                if (a != b) { match = false; break; }
            }
            if (!match) continue;
            /* word-ish boundary before, digit (after . / space) after */
            if (p != s) {
                char prev = p[-1];
                if ((prev >= 'a' && prev <= 'z') ||
                    (prev >= 'A' && prev <= 'Z'))
                    continue;
            }
            const char *q = p + kl;
            while (*q == '.' || *q == ' ' || *q == '_' || *q == '-') q++;
            if (*q < '0' || *q > '9') continue;
            int whole = 0;
            while (*q >= '0' && *q <= '9') {
                if (whole < 999999) whole = whole * 10 + (*q - '0');
                q++;   /* clamp: long digit runs (IDs) can't overflow */
            }
            int frac = 0;
            if (*q == '.' && q[1] >= '0' && q[1] <= '9') {
                q++;
                frac = (*q++ - '0') * 10;
                if (*q >= '0' && *q <= '9') frac += *q - '0';
            }
            return whole * 100 + frac;
        }
    }
    return -1;
}

static bool order_contains_ci(const char *s, const char *needle)
{
    size_t nl = strlen(needle);
    for (const char *p = s; *p; p++) {
        bool m = true;
        for (size_t i = 0; i < nl; i++) {
            char a = p[i];
            if (!a) { m = false; break; }   /* never past NUL */
            if (a >= 'A' && a <= 'Z') a += 32;
            if (a != needle[i]) { m = false; break; }
        }
        if (m) return true;
    }
    return false;
}

/* Chapter archive/book file (not a page image): a bare number in
 * its name is the chapter, never a page number. */
static bool order_is_archive(const char *comp)
{
    static const char *const EXTS[] = {
        ".cbz", ".zip", ".epub", ".pdf", ".mobi", ".azw3", ".azw",
        ".fb2", ".cbr",
    };
    size_t n = strlen(comp);
    for (size_t i = 0; i < sizeof(EXTS) / sizeof(EXTS[0]); i++) {
        size_t el = strlen(EXTS[i]);
        if (n <= el) continue;
        bool m = true;
        for (size_t k = 0; k < el; k++) {
            char a = comp[n - el + k];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (a != EXTS[i][k]) { m = false; break; }
        }
        if (m) return true;
    }
    return false;
}

/* Last bare number in a name, x100 ("Series 010" -> 1000, "1.5" ->
 * 150), -1 if none. Last, not first: "Kaiju No. 8 - 010" is
 * chapter 10. The extension is excluded so ".cbz" digits (none)
 * and a trailing ".5" of "1.5.cbz" parse as the fraction. */
static int order_bare_last_num(const char *comp)
{
    size_t end = strlen(comp);
    if (order_is_archive(comp)) {
        const char *dot = strrchr(comp, '.');
        if (dot) end = (size_t)(dot - comp);
    }
    /* A date name ("2024-01-15.cbz") is not chapter 15: leave it
     * unknown so the caller's path tiebreak sorts dates in order. */
    for (size_t i = 0; i + 10 <= end; i++) {
        if ((comp[i] == '1' && comp[i + 1] == '9') ||
            (comp[i] == '2' && comp[i + 1] == '0')) {
            bool date = true;
            for (size_t k = 0; k < 10; k++) {
                char c = comp[i + k];
                if (k == 4 || k == 7) { if (c != '-') date = false; }
                else if (c < '0' || c > '9') date = false;
            }
            if (date) return -1;
        }
    }
    int found = -1;
    for (size_t i = 0; i < end; i++) {
        if (comp[i] < '0' || comp[i] > '9') continue;
        int whole = 0;
        while (i < end && comp[i] >= '0' && comp[i] <= '9') {
            if (whole < 999999) whole = whole * 10 + (comp[i] - '0');
            i++;
        }
        int frac = 0;
        if (i + 1 < end && comp[i] == '.' &&
            comp[i + 1] >= '0' && comp[i + 1] <= '9') {
            i++;
            frac = (comp[i++] - '0') * 10;
            if (i < end && comp[i] >= '0' && comp[i] <= '9')
                frac += comp[i++] - '0';
        }
        found = whole * 100 + frac;
        if (i >= end) break;
        i--;   /* outer loop advances past the separator */
    }
    return found;
}

bool picco_manga_order_key(const char *path, picco_manga_order_t *out)
{
    if (!path || !out) return false;
    memset(out, 0, sizeof(*out));
    out->vol_x100 = -1;
    out->chap_x100 = -1;
    /* Manifest paths are "manga/..."; on-card scans hand over
     * "/sdcard/manga/..." -- the duplicate finder keyed those and
     * silently got chap=-1 for every file. Accept both. */
    const char *base = path;
    if (strncmp(base, "/sdcard/", 8) == 0) base += 8;
    else if (strncmp(base, "sdcard/", 7) == 0) base += 7;
    if (strncmp(base, "manga/", 6) != 0) return false;
    const char *rest = base + 6;
    /* Chapter component: parent folder of a page file, else the file. */
    const char *last = strrchr(base, '/');
    const char *comp = last ? last + 1 : base;
    char parent[128] = "";
    const char *parent_start = NULL;
    /* A file directly under manga/ has no parent folder: the old
     * walk named "manga" itself the parent, so loose chapter files
     * lost their number and series. */
    if (last && last >= rest) {
        const char *prev = last - 1;
        while (prev > base && *prev != '/') prev--;
        parent_start = (*prev == '/') ? prev + 1 : prev;
        size_t pl = (size_t)(last - parent_start);
        if (pl >= sizeof(parent)) pl = sizeof(parent) - 1;
        memcpy(parent, parent_start, pl);
        parent[pl] = '\0';
        parent[utf8_trim_partial(parent, pl)] = '\0';
    }
    /* Prefer the component that actually carries Vol/Ch. */
    const char *src = parent;
    if (order_num(parent, "ch", "chapter") < 0 &&
        order_num(comp, "ch", "chapter") >= 0)
        src = comp;
    if (!src[0]) src = comp;
    /* Vol/chap may split across components ("Vol.2/001.cbz",
     * "Series/Ch.5.cbz"): fall back src -> parent -> file. */
    out->vol_x100 = order_num(src, "vol", "volume");
    if (out->vol_x100 < 0) out->vol_x100 = order_num(parent, "vol", "volume");
    if (out->vol_x100 < 0) out->vol_x100 = order_num(comp, "vol", "volume");
    out->chap_x100 = order_num(src, "chapter", "ch");
    if (out->chap_x100 < 0) out->chap_x100 = order_num(parent, "chapter", "ch");
    if (out->chap_x100 < 0) out->chap_x100 = order_num(comp, "chapter", "ch");
    if (out->chap_x100 < 0 && order_is_archive(comp))
        /* Bare-number chapter file: "001.cbz", "Series 010.cbz",
         * "1.5.cbz" in a series (or volume) folder. These all
         * keyed chap=-1 before, so sync/shelf order was qsort's
         * arbitrary tie order -- Ch.10 could land before Ch.1. */
        out->chap_x100 = order_bare_last_num(comp);
    if (out->chap_x100 < 0 && parent_start && parent_start > rest)
        /* Bare-number chapter folder: "Series/010/001.jpg". Only
         * when a series folder sits above it, so a series named
         * with a number doesn't become its own chapter. */
        out->chap_x100 = order_bare_last_num(parent);
    if (out->chap_x100 < 0 && src == comp)
        out->chap_x100 = order_bare_last_num(comp);
    /* Series = every folder above the chapter component, so nested
     * categories (manga/Cat/Series/Ch/page) group by Cat/Series and
     * chapters of one series never interleave with another's. A
     * trailing volume folder is dropped (vol is its own key). */
    if (!parent[0]) {
        /* Loose file under manga/: series is the stem minus its
         * trailing chapter number ("Series 010.cbz" -> "Series",
         * "001.cbz" -> "" so the chapter number orders them). */
        size_t sl = strlen(comp);
        if (order_is_archive(comp)) {
            const char *dot = strrchr(comp, '.');
            if (dot) sl = (size_t)(dot - comp);
        }
        while (sl > 0 && comp[sl - 1] >= '0' && comp[sl - 1] <= '9') sl--;
        if (sl > 1 && comp[sl - 1] == '.' &&
            comp[sl - 2] >= '0' && comp[sl - 2] <= '9') {
            sl--;   /* "1.5" fraction dot */
            while (sl > 0 && comp[sl - 1] >= '0' && comp[sl - 1] <= '9')
                sl--;
        }
        while (sl > 0 && (comp[sl - 1] == ' ' || comp[sl - 1] == '-' ||
                          comp[sl - 1] == '_' || comp[sl - 1] == '.'))
            sl--;
        if (sl >= sizeof(out->series)) sl = sizeof(out->series) - 1;
        memcpy(out->series, comp, sl);
        out->series[utf8_trim_partial(out->series, sl)] = '\0';
    } else {
        const char *unit = (src == parent) ? NULL : comp;
        const char *end;
        if (unit) {
            end = unit > rest + 1 ? unit - 1 : rest;
        } else {
            /* parent folder start: walk back over comp and parent */
            const char *p = last;
            while (p > rest && p[-1] != '/') p--;
            end = p > rest + 1 ? p - 1 : rest;
        }
        if (end > rest) {
            const char *seg = end;
            while (seg > rest && seg[-1] != '/') seg--;
            if (end - seg >= 3 &&
                (memcmp(seg, "Vol", 3) == 0 || memcmp(seg, "vol", 3) == 0) &&
                (end - seg == 3 || seg[3] == '.' || seg[3] == ' ' ||
                 seg[3] == '-' || seg[3] == '_' ||
                 (seg[3] >= '0' && seg[3] <= '9')))
                end = seg > rest + 1 ? seg - 1 : rest;
        }
        size_t sl = end > rest ? (size_t)(end - rest) : 0;
        if (!sl) {
            const char *slash = strchr(rest, '/');
            sl = slash ? (size_t)(slash - rest) : strlen(rest);
        }
        if (sl >= sizeof(out->series)) sl = sizeof(out->series) - 1;
        memcpy(out->series, rest, sl);
        out->series[utf8_trim_partial(out->series, sl)] = '\0';
    }
    out->special = (order_contains_ci(parent, "extra") ||
                    order_contains_ci(parent, "omake") ||
                    order_contains_ci(parent, "special") ||
                    order_contains_ci(parent, "bonus") ||
                    order_contains_ci(comp, "extra") ||
                    order_contains_ci(comp, "omake") ||
                    order_contains_ci(comp, "special") ||
                    order_contains_ci(comp, "bonus")) ? 1 : 0;
    return true;
}

int picco_manga_order_cmp(const picco_manga_order_t *a,
                          const picco_manga_order_t *b)
{
    if (!a || !b) return a == b ? 0 : a ? 1 : -1;
    int c = 0;
    const unsigned char *x = (const unsigned char *)a->series;
    const unsigned char *y = (const unsigned char *)b->series;
    while (*x && *y && !c) {
        unsigned char ca = *x++, cb = *y++;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        c = (int)ca - (int)cb;
    }
    if (!c) c = (int)*x - (int)*y;
    if (c) return c;
    if (a->special != b->special) return a->special - b->special;
    int av = a->vol_x100 < 0 ? 100000000 : a->vol_x100;
    int bv = b->vol_x100 < 0 ? 100000000 : b->vol_x100;
    if (av != bv) return av < bv ? -1 : 1;
    int ac = a->chap_x100 < 0 ? 100000000 : a->chap_x100;
    int bc = b->chap_x100 < 0 ? 100000000 : b->chap_x100;
    if (ac != bc) return ac < bc ? -1 : 1;
    return 0;
}
