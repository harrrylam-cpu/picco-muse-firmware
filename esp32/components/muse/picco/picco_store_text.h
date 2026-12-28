/* Store text (weather/dashboard) pure helpers, host-tested
 * (tests/test_picco_store_text.c). */
#pragma once
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

/* The Apps Script weather action answers HTTP 200 even when it
 * could not get a forecast ("Vancouver\n\nWeather unavailable:
 * ..." / "The weather service didn't answer (503)."), and a
 * wrong sync token gets a JSON error body, also 200. Caching
 * either replaced Harry's good saved weather with the error and
 * labelled it "Updated". A real reply (weatherText_ in Code.gs)
 * always carries the "Now:" line and a "Today:" forecast row. */
static inline bool picco_store_weather_text_ok(const char *text)
{
    if (!text || !text[0]) return false;
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')
        text++;
    if (*text == '{' || *text == '<') return false;   /* JSON/HTML error page */
    bool now_line = strncmp(text, "Now:", 4) == 0 ||
                    strstr(text, "\nNow:") != NULL;
    bool today_line = strncmp(text, "Today:", 6) == 0 ||
                      strstr(text, "\nToday:") != NULL;
    return now_line && today_line;
}

/* Dashboard text is the app author's own, so it is not
 * second-guessed - except an HTML page (sign-in wall, captive
 * portal, 200-error page) or a blank reply, either of which
 * replaced the saved dashboard and was labelled "Updated",
 * exactly the weather bug above. Plain text starting with
 * "<3" and friends still passes. */
static inline bool picco_store_dashboard_text_ok(const char *text)
{
    if (!text) return false;
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')
        text++;
    if (!*text) return false;
    static const char *const HTML[] = {
        "<!doctype", "<html", "<head", "<body",
    };
    for (size_t i = 0; i < sizeof(HTML) / sizeof(HTML[0]); i++) {
        size_t n = strlen(HTML[i]);
        size_t k = 0;
        while (k < n && text[k] &&
               (text[k] | 0x20) == HTML[i][k]) k++;
        /* The tag name must end there: "<headache..." and
         * "<bodywork..." are the author's words, not an HTML wall. */
        if (k == n && (text[k] == '\0' || text[k] == ' ' ||
                       text[k] == '\t' || text[k] == '\r' ||
                       text[k] == '\n' || text[k] == '>' ||
                       text[k] == '/'))
            return false;
    }
    return true;
}

/* Claim for the shared weather/dashboard text buffer + its saved
 * file, separate from the catalog/install job gate: opening
 * Weather while a catalog refresh ran used to refuse the saved
 * copy outright ("No saved weather yet") even though that job
 * never touches weather.txt. Only a running text fetch (the
 * file's writer) or a cached load in progress holds this. */
static inline bool picco_store_text_claim(bool *busy)
{
    return !__atomic_exchange_n(busy, true, __ATOMIC_ACQ_REL);
}
static inline void picco_store_text_release(bool *busy)
{
    __atomic_store_n(busy, false, __ATOMIC_RELEASE);
}

/* Swap a downloaded .part over its saved copy. FAT rename onto
 * an existing file can fail, so park the old copy as .bak first
 * and restore it if the swap fails. But when the canonical is
 * missing (a crash mid-swap parked the only saved copy in .bak),
 * deleting that .bak before a swap that then fails loses the
 * saved weather/dashboard/catalog whole — the apicards cache
 * swap already guards this; the store fetch did not. Keep the
 * .bak until the new copy is actually in place. */
static inline bool picco_store_swap_in(const char *tmp, const char *path,
                                       const char *bak)
{
    FILE *probe = fopen(path, "rb");
    bool have_canonical = probe != NULL;
    if (probe) fclose(probe);
    if (!have_canonical) {
        if (rename(tmp, path) != 0) return false;   /* .bak survives */
        remove(bak);   /* stale now the new copy landed */
        return true;
    }
    remove(bak);
    bool parked = rename(path, bak) == 0;
    if (rename(tmp, path) != 0) {
        if (parked) rename(bak, path);   /* previous good copy back */
        return false;
    }
    remove(bak);
    return true;
}

/* .bak restore verdict for append stores (highlights/journal/
 * favorites): a crash mid-swap parks history in .bak; appending
 * a fresh canonical strands it and the next swap deletes it.
 * Only both-ENOENT proves a fresh store. Empty canonical +
 * nonempty .bak restores (crash after append-create). */
typedef enum {
    PICCO_BAK_PRESENT = 0,   /* canonical usable */
    PICCO_BAK_ABSENT_OK,     /* both absent: fresh store */
    PICCO_BAK_RESTORE,       /* promote .bak */
    PICCO_BAK_BLOCK,         /* unprobed: caller must not append */
} picco_bak_t;

static inline picco_bak_t picco_bak_decide(bool main_ok, long main_size,
                                           bool main_absent,
                                           bool bak_ok, long bak_size,
                                           bool bak_absent)
{
    if (bak_ok && bak_size == 0) bak_absent = true;   /* holds nothing */
    if (main_ok && main_size > 0) return PICCO_BAK_PRESENT;
    if (bak_ok && bak_size > 0 &&
        (main_absent || (main_ok && main_size == 0)))
        return PICCO_BAK_RESTORE;
    if (main_absent && bak_absent) return PICCO_BAK_ABSENT_OK;
    if (main_ok && main_size == 0 && bak_absent)
        return PICCO_BAK_PRESENT;   /* legit empty store */
    return PICCO_BAK_BLOCK;
}

/* Restore path.bak when needed. False = BLOCK: do not append,
 * rewrite, or export over the stranded history. */
static inline bool picco_bak_restore(const char *path)
{
    char bak[224];
    if (!path || snprintf(bak, sizeof(bak), "%s.bak", path) >=
                     (int)sizeof(bak))
        return false;
    struct stat st, bst;
    errno = 0;
    bool main_ok = stat(path, &st) == 0 && S_ISREG(st.st_mode);
    bool main_absent = errno == ENOENT;
    errno = 0;
    bool bak_ok = stat(bak, &bst) == 0 && S_ISREG(bst.st_mode);
    bool bak_absent = errno == ENOENT;
    picco_bak_t v = picco_bak_decide(
        main_ok, main_ok ? (long)st.st_size : 0, main_absent,
        bak_ok, bak_ok ? (long)bst.st_size : 0, bak_absent);
    if (v == PICCO_BAK_RESTORE) {
        if (main_ok) remove(path);   /* empty canonical */
        return rename(bak, path) == 0;
    }
    return v != PICCO_BAK_BLOCK;
}

/* ENOENT-vs-unknown probe (census bundle A): a transient SD error
 * must never read as "absent/empty", or the next rewrite replaces
 * Harry's data with defaults and the swap deletes the .bak holding
 * the only copy (fontmap, app .st state, builtin JSON reinstall
 * all did this). Only ENOENT proves absence; a non-regular file
 * (directory in the way) is unknown, never overwritten/removed. */
typedef enum {
    PICCO_PROBE_ABSENT = 0,   /* proven ENOENT: fresh store */
    PICCO_PROBE_PRESENT,      /* regular file, size known */
    PICCO_PROBE_UNKNOWN,      /* unprobed: caller must not rewrite */
} picco_probe_t;

static inline picco_probe_t picco_probe_classify(bool stat_ok, bool is_reg,
                                                 int err)
{
    if (stat_ok) return is_reg ? PICCO_PROBE_PRESENT : PICCO_PROBE_UNKNOWN;
    return err == ENOENT ? PICCO_PROBE_ABSENT : PICCO_PROBE_UNKNOWN;
}

static inline picco_probe_t picco_file_probe(const char *path, long *size_out)
{
    struct stat st;
    errno = 0;
    bool ok = path && stat(path, &st) == 0;
    int err = errno;
    if (size_out) *size_out = ok ? (long)st.st_size : 0;
    return picco_probe_classify(ok, ok && S_ISREG(st.st_mode), err);
}

/* Rewrite-whole-file gate (fontmap): proven absent is a fresh
 * store; present may rewrite only after a complete read (no
 * fopen failure, no ferror/short scan); unknown never rewrites. */
static inline bool picco_rewrite_may_proceed(picco_probe_t probe,
                                            bool read_complete)
{
    return probe == PICCO_PROBE_ABSENT ||
           (probe == PICCO_PROBE_PRESENT && read_complete);
}

/* Seen-headlines gates (census bundle B). The exclusion read
 * compacts a >64K file back to its 2.5 KB tail via tmp+swap;
 * a short fread there returns the OLDER bytes (the seek lands
 * at sz-want), so compacting unchecked swapped that partial
 * tail over the history and dropped the newest exclusions —
 * dash then repeated the batch Harry just read. Compact only
 * on a complete tail read. The append side must bak-restore
 * first (a compaction-swap crash parks the only history in
 * .bak; appending a fresh canonical stranded it and the next
 * compaction swap deleted it) and, when a file is present,
 * only append after a complete dedupe-tail read: appending
 * blind duplicated the batch and glued the first headline
 * onto a torn last line, losing both exclusions. Proven
 * absent is a fresh store and may append. */
static inline bool picco_seen_compact_ok(long sz, long want, size_t rd,
                                         bool read_err)
{
    return sz > 65536 && want >= 0 && rd == (size_t)want && !read_err;
}
static inline bool picco_seen_append_ok(bool bak_ok, picco_probe_t probe,
                                        bool tail_complete)
{
    return bak_ok && (probe == PICCO_PROBE_ABSENT ||
                      (probe == PICCO_PROBE_PRESENT && tail_complete));
}

/* App .st state load outcome per copy (canonical/.bak). BAD =
 * exists nonempty but unreadable, short, or torn. When nothing
 * loaded and a BAD copy exists, saving defaults over it destroys
 * the only (maybe recoverable) state: latch no-save for the
 * session. Absent/empty is fresh and may save. */
typedef enum {
    PICCO_APPSTATE_ABSENT = 0,
    PICCO_APPSTATE_EMPTY,
    PICCO_APPSTATE_LOADED,
    PICCO_APPSTATE_BAD,
} picco_appstate_load_t;

static inline bool picco_appstate_no_save(picco_appstate_load_t main_copy,
                                       picco_appstate_load_t bak_copy)
{
    if (main_copy == PICCO_APPSTATE_LOADED || bak_copy == PICCO_APPSTATE_LOADED)
        return false;
    return main_copy == PICCO_APPSTATE_BAD || bak_copy == PICCO_APPSTATE_BAD;
}

/* First significant byte of a would-be JSON file: skips leading
 * whitespace and a UTF-8 BOM (a user-edited builtin pretty-printed
 * by an editor still starts with { after them). Returns the byte,
 * -1 on proven EOF (whitespace-only), -2 on a read error
 * (unknown: never grounds to overwrite). A stray 0xEF that is not
 * a BOM is proven non-JSON and returned as-is. */
static inline int picco_json_first_byte(FILE *f)
{
    for (;;) {
        int c = fgetc(f);
        if (c == EOF) return ferror(f) ? -2 : -1;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == 0xEF) {
            int c2 = fgetc(f);
            if (c2 == EOF && ferror(f)) return -2;
            if (c2 != 0xBB) return 0xEF;
            int c3 = fgetc(f);
            if (c3 == EOF && ferror(f)) return -2;
            if (c3 != 0xBF) return 0xEF;
            continue;   /* BOM skipped */
        }
        return c;
    }
}

/* Builtin JSON reinstall verdict: replace only proven absent,
 * 0-byte, or non-JSON (first significant byte known and not {,
 * whitespace-only included). Unknown probe/read skips the file
 * and the caller must not bump apps_v, so it retries next boot
 * instead of overwriting a user-edited builtin on an SD hiccup. */
typedef enum {
    PICCO_BUILTIN_KEEP = 0,
    PICCO_BUILTIN_REPLACE,
    PICCO_BUILTIN_SKIP,   /* unknown: leave it, retry next boot */
} picco_builtin_t;

static inline picco_builtin_t picco_builtin_decide(picco_probe_t probe,
                                                   long size,
                                                   int first_byte)
{
    if (probe == PICCO_PROBE_ABSENT) return PICCO_BUILTIN_REPLACE;
    if (probe == PICCO_PROBE_UNKNOWN) return PICCO_BUILTIN_SKIP;
    if (size == 0) return PICCO_BUILTIN_REPLACE;
    if (first_byte == '{') return PICCO_BUILTIN_KEEP;
    if (first_byte == -2) return PICCO_BUILTIN_SKIP;
    return PICCO_BUILTIN_REPLACE;
}

/* The UI copies the store status while the fetch task writes it:
 * a torn copy could carry no NUL inside the buffer (the page
 * then reads past it) or control bytes from a half-written
 * string. Force termination and blank controls, like the sync
 * status copy already does. */
static inline void picco_store_status_sane(char *status, size_t cap)
{
    if (!status || cap == 0) return;
    status[cap - 1] = '\0';
    for (size_t i = 0; status[i]; i++) {
        unsigned char c = (unsigned char)status[i];
        if (c < 0x20 || c == 0x7f) status[i] = ' ';
    }
}

/* Weather DATE anchor: Code.gs emits "DATE YYYY-MM-DD" (daily[0]).
 * Saved weather shown offline days later must not keep saying
 * Today/Tomorrow/Now. Parse first DATE line only; 0 = none/bad. */
static inline int picco_weather_date_ymd(const char *text)
{
    if (!text) return 0;
    const char *p = text;
    while (*p) {
        if ((p == text || p[-1] == '\n') && strncmp(p, "DATE ", 5) == 0) {
            const char *q = p + 5; int v[3] = {0,0,0};
            for (int i = 0; i < 3; i++) {
                int n = i ? 2 : 4;
                for (int k = 0; k < n; k++) {
                    if (q[k] < '0' || q[k] > '9') return 0;
                    v[i] = v[i] * 10 + q[k] - '0';
                }
                q += n;
                if (i < 2) { if (*q++ != '-') return 0; }
            }
            /* End of line right after the day: trailing junk or an
             * extra digit is a corrupt line, not an anchor. */
            if (*q && *q != '\n' && !(*q == '\r' && (q[1] == '\n' || !q[1])))
                return 0;
            static const int dim[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
            if (v[0] < 2025 || v[0] > 2100 || v[1] < 1 || v[1] > 12) return 0;
            int maxd = dim[v[1]-1] + (v[1]==2 && ((v[0]%4==0 && v[0]%100) || v[0]%400==0));
            if (v[2] < 1 || v[2] > maxd) return 0;
            return v[0]*10000 + v[1]*100 + v[2];
        }
        const char *e = strchr(p, '\n'); if (!e) break; p = e + 1;
    }
    return 0;
}
static inline int picco_ymd_day_number(int ymd)
{
    int y = ymd/10000, m = (ymd/100)%100, d = ymd%100;
    y -= m <= 2;
    int era = (y >= 0 ? y : y-399)/400;
    unsigned yoe = (unsigned)(y - era*400);
    unsigned doy = (153u*(m + (m>2?-3:9)) + 2)/5 + d - 1;
    unsigned doe = yoe*365 + yoe/4 - yoe/100 + doy;
    return era*146097 + (int)doe - 719468;
}
/* Age in days of DATE vs today_ymd; -1 unknown/future/unset. */
static inline int picco_weather_age_days(const char *text, int today_ymd)
{
    int d = picco_weather_date_ymd(text);
    if (!d || today_ymd < 20250101) return -1;
    int age = picco_ymd_day_number(today_ymd) - picco_ymd_day_number(d);
    return age < 0 ? -1 : age;
}
/* Weekday name for ymd (1970-01-01 was Thursday). */
static inline const char *picco_ymd_weekday(int ymd)
{
    static const char *const W[7] = {"Thursday","Friday","Saturday","Sunday","Monday","Tuesday","Wednesday"};
    int n = picco_ymd_day_number(ymd) % 7; if (n < 0) n += 7;
    return W[n];
}
/* Actual forecast extremes, for printed range labels. The graph
 * ranges below widen a calm span to at least 4 so scaling has a
 * usable denominator; printing the widened bounds titled a flat
 * 7C day "5C .. 9C" — temps nobody forecast. Labels use these. */
static inline void picco_weather_series_actual(const int *v, int n,
                                               int *mn, int *mx)
{
    int a = n > 0 ? v[0] : 0, b = a;
    for (int i = 1; i < n; i++) {
        if (v[i] < a) a = v[i];
        if (v[i] > b) b = v[i];
    }
    *mn = a; *mx = b;
}
static inline void picco_weather_daily_actual(const int *hi, const int *lo,
                                              int n, int *mn, int *mx)
{
    int a = 0, b = 0;
    if (n > 0) {
        a = lo[0] < hi[0] ? lo[0] : hi[0];
        b = lo[0] > hi[0] ? lo[0] : hi[0];
        for (int i = 1; i < n; i++) {
            if (lo[i] < a) a = lo[i];
            if (hi[i] < a) a = hi[i];
            if (lo[i] > b) b = lo[i];
            if (hi[i] > b) b = hi[i];
        }
    }
    *mn = a; *mx = b;
}
/* Daily hi/lo graph range: min/max over BOTH arrays, widened to
 * at least 4. Taking dmin from lo and dmax from hi alone lets a
 * corrupt/inverted saved payload (DAILYHI 0 / DAILYLO 4) make
 * dmax-dmin == -4, which the widening turned into a zero graph
 * denominator (division by zero opening Weather). */
static inline void picco_weather_daily_range(const int *hi, const int *lo,
                                             int n, int *dmin, int *dmax)
{
    int mn, mx;
    picco_weather_daily_actual(hi, lo, n, &mn, &mx);
    if (mx - mn < 4) { mx += 2; mn -= 2; }
    *dmin = mn; *dmax = mx;
}
/* One day's hi/lo bar inside its row [top, top+gh]: at least 4px
 * tall, never past the baseline. The old inline min-height bump
 * (y2 = y1 + 4) pushed a coldest-day bar 4px below the baseline
 * into the selected-day marker; an inverted hi<lo payload drew
 * from the wrong end. Clamp values to the graph range first. */
static inline void picco_weather_daily_bar(int hi, int lo,
                                           int dmin, int dmax,
                                           int top, int gh,
                                           int *y1, int *y2)
{
    if (hi < lo) { int t = hi; hi = lo; lo = t; }
    if (hi > dmax) hi = dmax;
    if (lo < dmin) lo = dmin;
    int a = top + gh - (hi - dmin) * gh / (dmax - dmin);
    int b = top + gh - (lo - dmin) * gh / (dmax - dmin);
    if (b - a < 4) {
        b = a + 4;
        if (b > top + gh) { b = top + gh; a = b - 4; }
    }
    *y1 = a; *y2 = b;
}
/* Relative label for forecast row `row` (0=DATE day) at `age`:
 * writes Today/Tomorrow/Yesterday/weekday into buf. */
static inline void picco_weather_row_label(char *buf, size_t cap, int date_ymd, int age, int row)
{
    if (age < 0) age = 0;   /* DATE missing/unset clock: legacy labels */
    int rel = row - age;
    const char *s = rel == 0 ? "Today" : rel == 1 ? "Tomorrow" : rel == -1 ? "Yesterday" : NULL;
    if (s) { size_t n = strlen(s); if (n >= cap) n = cap-1; memcpy(buf,s,n); buf[n]=0; return; }
    if (!date_ymd) {   /* no DATE anchor: no weekday to name */
        s = rel > 1 ? "Later" : "Earlier";
        size_t n = strlen(s); if (n >= cap) n = cap-1;
        memcpy(buf,s,n); buf[n]=0; return;
    }
    /* weekday of date+row: shift ymd via day number inverse is
     * overkill; weekday only needs (date weekday + row). */
    static const char *const W[7] = {"Thursday","Friday","Saturday","Sunday","Monday","Tuesday","Wednesday"};
    int n = (picco_ymd_day_number(date_ymd) + row) % 7; if (n < 0) n += 7;
    s = W[n]; size_t len = strlen(s); if (len >= cap) len = cap-1;
    memcpy(buf,s,len); buf[len]=0;
}

/* Quiet-wake weather preload due? A future mtime (written under
 * a fast clock) made `now - mtime < 2h` negative-true, so preload
 * was suppressed until that future time + 2h and Weather opened
 * stale. Same guards as briefing/apicards: mtime > now+300 is
 * stale, clock unset does not churn an existing file. No file is
 * always due (nothing to churn). */
static inline bool picco_weather_preload_due(long long now,
                                             long long mtime,
                                             bool have_file)
{
    if (!have_file) return true;
    if (now < 1700000000LL) return false;   /* clock unset */
    if (mtime > now + 300) return true;     /* fast-clock write */
    return now - mtime >= 2 * 3600;
}

/* Did this wake's weather preload attempt settle it? The quiet
 * wake starts the briefing refresh first, which claims the heavy
 * slot, so the same-tick weather attempt is refused; comics got
 * a retry after the join for exactly this, weather did not, so
 * a wake that refreshed the briefing never preloaded weather
 * however stale it was. Only a heavy-blocked refusal earns the
 * post-join retry: not-due / no-credentials / bad URL must not
 * churn a second attempt in the same wake. */
static inline bool picco_weather_preload_done(bool started,
                                              bool heavy_blocked)
{
    return started || !heavy_blocked;
}

/* Dash snark line for the Weather page, from the Now:/Today:
 * condition words only. A saved copy a day or more old (age>=1,
 * same gate as the UV line and hourly title) must not present
 * its condition as today's: offline days later dash still said
 * "snow" / "Hood up" from the stale Now:/Today: rows under the
 * Saved banner. Age -1 (no DATE anchor / unset clock) keeps the
 * legacy reading, like the row labels. The old inline search scanned the whole
 * forecast text, and every day row carries a ", rain N%" segment,
 * so a clear day with rain 0% (and every snow/fog day) still got
 * "classic Vancouver. Hood up." Rain later in the week also
 * counted. Here "rain" followed by a number is the probability
 * segment, not a condition; drizzle/showers/thunderstorm are wet
 * too, and snow is checked before showers so "Snow showers"
 * reads as snow. */
static inline bool picco_weather_line_has(const char *p, size_t ln,
                                          const char *word)
{
    size_t wn = strlen(word);
    for (size_t i = 0; i + wn <= ln; i++) {
        size_t k = 0;
        while (k < wn && (p[i + k] | 0x20) == word[k]) k++;
        if (k != wn) continue;
        /* "rain 70%" is a probability, not falling rain. */
        if (strcmp(word, "rain") == 0 && i + wn + 1 < ln &&
            p[i + wn] == ' ' && p[i + wn + 1] >= '0' &&
            p[i + wn + 1] <= '9')
            continue;
        return true;
    }
    return false;
}
static inline const char *picco_weather_snark(const char *text, int age)
{
    if (age >= 1) return "dash says: saved forecast. Tap to refresh.";
    bool wet = false, snow = false, fog = false, clear = false;
    if (text) {
        const char *p = text;
        while (*p) {
            const char *eol = strchr(p, '\n');
            size_t ln = eol ? (size_t)(eol - p) : strlen(p);
            if ((ln >= 4 && strncmp(p, "Now:", 4) == 0) ||
                (ln >= 6 && strncmp(p, "Today:", 6) == 0)) {
                if (picco_weather_line_has(p, ln, "snow")) snow = true;
                if (picco_weather_line_has(p, ln, "rain") ||
                    picco_weather_line_has(p, ln, "drizzle") ||
                    picco_weather_line_has(p, ln, "showers") ||
                    picco_weather_line_has(p, ln, "thunderstorm"))
                    wet = true;
                if (picco_weather_line_has(p, ln, "fog")) fog = true;
                if (picco_weather_line_has(p, ln, "clear")) clear = true;
            }
            if (!eol) break;
            p = eol + 1;
        }
    }
    if (snow) return "dash says: snow. Manga under a blanket wins.";
    if (wet) return "dash says: classic Vancouver. Hood up.";
    if (fog) return "dash says: fog. Very moody, very BC.";
    if (clear) return "dash says: sun?! Take the Picco outside.";
    return "dash says: grey again. Perfect reading weather.";
}

/* Hourly graph title. Code.gs truncates the series at the first
 * null temperature, so nh can be well under 24; the old inline
 * title still said "Next 24h" while the curve stretched those
 * few hours across the full graph width. Name the hours actually
 * plotted (the daily title already names its day count). */
static inline void picco_weather_hourly_title(char *buf, size_t cap,
                                              int age, int nh,
                                              int lmin, int lmax)
{
    if (!buf || cap == 0) return;
    if (nh < 0) nh = 0;
    if (nh > 24) nh = 24;
    if (age >= 1)
        snprintf(buf, cap, "Saved hourly temp / rain %%  %dC .. %dC",
                 lmin, lmax);
    else
        snprintf(buf, cap, "Next %dh temp / rain %%  %dC .. %dC",
                 nh, lmin, lmax);
}

/* Today's UV max from the "UV n" machine line Code.gs emits
 * (uv_index_max[0]). The Weather page hid the line and never
 * showed the value. -1 = absent/corrupt; first line wins, and
 * the number must end the line like the DATE anchor. */
static inline int picco_weather_uv(const char *text)
{
    if (!text) return -1;
    const char *p = text;
    while (*p) {
        if ((p == text || p[-1] == '\n') && strncmp(p, "UV ", 3) == 0) {
            const char *q = p + 3;
            if (*q < '0' || *q > '9') return -1;
            int v = 0;
            while (*q >= '0' && *q <= '9') {
                v = v * 10 + (*q++ - '0');
                if (v > 20) return -1;   /* also bounds v */
            }
            if (*q && *q != '\n' && !(*q == '\r' && (q[1] == '\n' || !q[1])))
                return -1;
            return v <= 20 ? v : -1;
        }
        const char *e = strchr(p, '\n'); if (!e) break; p = e + 1;
    }
    return -1;
}

/* Weather graph stack offsets from the divider (wy). The hourly
 * range label used to sit under the graph at graph_bottom+6 =
 * wy+166 while the 14-day title drew at wy+172: 6px apart for a
 * 14px font, so the two lines garbled into each other whenever
 * both graphs showed (the normal case). The range now rides on
 * the hourly title line; these offsets keep every row clear of
 * the next (host-tested in test_picco_store_text.c). */
enum {
    PICCO_WX_HOURLY_TITLE_DY = 20,
    PICCO_WX_HOURLY_GRAPH_DY = 50,
    PICCO_WX_HOURLY_GRAPH_H = 110,
    PICCO_WX_DAILY_TITLE_DY = 172,
    PICCO_WX_DAILY_ROW1_DY = 192,
    PICCO_WX_DAILY_ROW2_DY = 232,
    PICCO_WX_DAILY_BAR_H = 30,
    PICCO_WX_DASHBOARD_DY = 292,
};
