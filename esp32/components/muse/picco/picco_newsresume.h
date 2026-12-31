/* Dash News resume/history/prefetch decisions (pure, host-tested).
 * The UI owns the archive text + SD files; this header owns the
 * arithmetic: batch identity (hash), saved-page validation, and
 * when to prefetch the next doomscroll batch. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* FNV-1a over the batch/archive text: identifies which batch a
 * saved page belongs to. 0 means "no batch". */
static inline uint32_t picco_news_hash(const char *s)
{
    if (!s || !s[0]) return 0;
    uint32_t h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h ^= *p;
        h *= 16777619u;
    }
    return h ? h : 1;
}

/* Did load-time date stamping change the text? A batch adopted
 * with the clock unset is saved undated; the next boot stamps it
 * in memory only, and a pos-only flush then writes the stamped
 * archive's hash over the unstamped on-card archive -- next boot
 * the hash mismatches and salvage resets resume to page 1 and
 * epoch 0. Changed text must mark the full state dirty so the
 * stamped archive lands beside its pos hash. */
static inline bool picco_news_text_changed(const char *before,
                                           const char *after)
{
    if (!before) before = "";
    if (!after) after = "";
    return strcmp(before, after) != 0;
}

/* What a state flush may do with one stored file (archive or a
 * history slot). Only loaded state may write or remove: the
 * sleep flush also runs on battery-preservation quiet wakes, in
 * safe mode, and after a failed first load, where RAM content
 * (empty, or a seed/adopt that landed before the stored file
 * was probed) is a stand-in, and writing/removing then wipes
 * Harry's offline news cache. */
enum picco_news_flush_action {
    PICCO_NEWS_FLUSH_SKIP = 0,
    PICCO_NEWS_FLUSH_WRITE,
    PICCO_NEWS_FLUSH_REMOVE,
};
static inline enum picco_news_flush_action
picco_news_flush_action(bool nonempty, bool loaded)
{
    if (!loaded) return PICCO_NEWS_FLUSH_SKIP;
    return nonempty ? PICCO_NEWS_FLUSH_WRITE
                    : PICCO_NEWS_FLUSH_REMOVE;
}

/* Archive and history load separately: a live batch already in
 * RAM latches the archive loaded without ever reading the hist
 * files (first load could not read SD, then a briefing seed or
 * sleep-preload adopt landed first). Empty history slots may
 * remove stored Back batches only when history itself was
 * loaded this boot; the archive flag says nothing about them. */
static inline enum picco_news_flush_action
picco_news_hist_flush_action(bool nonempty, bool archive_loaded,
                             bool hist_loaded)
{
    (void)archive_loaded;
    return picco_news_flush_action(nonempty, hist_loaded);
}

/* The pos file carries hist_count: rewriting it before history
 * was loaded writes 0 (or a partial count) and orphans the
 * stored hist files even if they are never removed. Skip the
 * pos write then; the stale pos hash-mismatches the archive on
 * next boot and the salvage path probes the hist files. */
static inline bool picco_news_pos_flush_ok(bool hist_loaded)
{
    return hist_loaded;
}

/* The briefing-seed once-only mark validates the seeded archive:
 * persist it only once that archive is actually on the card.
 * Writing the mark while the archive save was still deferred
 * let a crash/reboot (or a failed SD write) in the window
 * consume the seed with nothing saved, leaving offline Dash
 * News empty until a newer briefing arrived. */
static inline bool picco_news_seed_mark_ok(bool archive_persisted,
                                           bool archive_nonempty)
{
    return archive_persisted && archive_nonempty;
}

/* History adoption during load: adopt stored Back batches only
 * on a pass that starts with none in RAM, and never past the
 * array bound. Load re-enters while one hist slot stays
 * unreadable (hist_loaded never latches); with an empty/absent
 * archive the re-entry reaches the adoption loop again, and
 * re-adopting the readable slots appended past the fixed
 * history array — static-buffer corruption. A re-entry pass
 * probes only (all_probed), it does not adopt twice. */
static inline bool picco_news_hist_adopt_ok(int count_before_pass,
                                            int count_now, int max)
{
    return count_before_pass == 0 && count_now >= 0 &&
           count_now < max;
}

/* Latching hist_loaded authorizes the flush to compact RAM hist
 * over the stored slots and remove the rest. A probe-only pass
 * that discarded a now-readable stored slot it never adopted
 * must never latch: the flush would delete that Back batch.
 * Stay unloaded (flush skips hist/pos, slots preserved); next
 * boot adopts in slot order. */
static inline bool picco_news_hist_latch_ok(bool all_probed,
                                            bool discarded_readable)
{
    return all_probed && !discarded_readable;
}

/* One blank/invisible sequence at p[i..len): byte length, 0 if
 * real text. *space_like (when given) distinguishes a Unicode
 * space (renders as a gap, copies out as ' ') from a pure
 * invisible (ZWSP/BOM/bidi/C1, copies out as nothing). The
 * generator varies its blanks: NBSP was handled, but an
 * en-space/ideographic-space separator line merged articles,
 * "-\u2002" bullets were not bullets (article count 0), and a
 * Date:/SUGGESTIONS line spaced with them went unrecognized.
 * FF/VT separators merged articles the same way, and the
 * invisible operators / Arabic mark / interlinear anchors
 * textnorm drops counted as article text here. */
size_t picco_news__blank_len(const char *p, size_t i,
                                           size_t len, bool *space_like);  /* out-of-line: one copy, see .c (step 2b) */

/* End of p[a..b) with trailing blanks/invisibles (and CR/LF)
 * trimmed: the reverse of skipping blanks at a line start. */
static inline size_t picco_news__trim_blank_end(const char *p,
                                                size_t a, size_t b)
{
    while (b > a) {
        if (p[b - 1] == '\r' || p[b - 1] == '\n' || p[b - 1] == '\0') {
            b--;
            continue;
        }
        bool trimmed = false;
        for (size_t back = 1; back <= 3 && back <= b - a; back++) {
            if (picco_news__blank_len(p, b - back, b, NULL) == back) {
                b -= back;
                trimmed = true;
                break;
            }
        }
        if (!trimmed) break;
    }
    return b;
}

/* Page to reopen at: the saved page only if it was saved for this
 * exact batch/archive; a new batch always starts at article 1. */
static inline int picco_news_resume_page(uint32_t saved_hash, int saved_page,
                                         uint32_t batch_hash, int total)
{
    if (!batch_hash || saved_hash != batch_hash) return 0;
    if (saved_page < 0) return 0;
    if (total > 0 && saved_page >= total) return total - 1;
    return saved_page;
}

/* A saved position's theme token describes the archive only
 * when the position parsed and its hash is this archive's: a
 * crash between the archive and pos writes left the previous
 * batch's theme on the new archive (Fresh news reloaded as
 * Trivia: badge/read lane gone, top-ups on the wrong prompt). */
static inline bool picco_news_saved_theme_ok(bool parsed,
                                             uint32_t saved_hash,
                                             uint32_t archive_hash)
{
    return parsed && archive_hash && saved_hash == archive_hash;
}

/* Whether the archive being opened is a themed batch must be
 * sampled AFTER loading saved state: a first load that failed
 * (SD not yet mounted) leaves the theme prompt empty, and the
 * load inside open then restores a persisted Trivia/Adventure/
 * History archive -- sampling before the load showed that batch
 * as Fresh news, read-purged it, and merged news into it. */
static inline bool picco_news_open_themed(bool themed_before_load,
                                          bool themed_after_load)
{
    return themed_before_load || themed_after_load;
}

/* Harry's preload target: ~200 articles ready, latest first, so a
 * 2-minute session never waits on a fetch. */
#define PICCO_NEWS_MAX_ARTICLES 200

/* Keep loading them (Harry): while the archive holds a real
 * doomscroll batch but fewer than the 200 target, top up in the
 * background (sleep wakes and while reading). At the target,
 * prefetch only near the end, where the roll-append drops the
 * oldest already-read articles to make room. The UI caps chain
 * attempts per open so a duplicate/short reply cannot loop. */
static inline bool picco_news_should_prefetch(int page, int total,
                                              bool pending, bool busy)
{
    if (pending || busy) return false;
    if (total < 10) return false;          /* follow-up batches: no */
    if (total < PICCO_NEWS_MAX_ARTICLES) return true;
    return total - (page + 1) <= 11;       /* ~10 left: fetch now */
}

/* Jump to the new articles (Harry) only on the first merge of
 * a batch that actually included new articles. Streaming
 * re-merges and the all-dupe settle merge must keep his page:
 * resetting to #1 on every growth yanked him back repeatedly
 * while he tapped Next through a landing batch. */
static inline bool picco_news_prepend_jump(bool jump_requested,
                                           int first_included,
                                           bool first_merge)
{
    return jump_requested && first_merge && first_included > 0;
}

/* Per-batch jumped latch: a dup/read-only first stream merge must
 * not consume the jump — later new articles still jump once. */
static inline bool picco_news_jump_next(bool jumped, bool jump_requested,
                                        int first_included)
{
    return jumped ||
           picco_news_prepend_jump(jump_requested, first_included, !jumped);
}

static inline bool picco_news_topup_needed(int total, bool pending,
                                           bool busy)
{
    return !pending && !busy && total >= 10 &&
           total < PICCO_NEWS_MAX_ARTICLES;
}

/* Is the preloaded archive stale enough to prompt dash for a
 * fresh batch on its own (sleep wake / open)? Unknown epoch is
 * stale; an unset clock cannot judge a stamped archive, so it
 * keeps what it has instead of churning fetches pre-NTP. */
/* A readable fresh-news batch exists only while the archive is
 * non-empty: recompute AFTER the read purge on open -- Harry
 * reading every cached article then reopening inside the
 * freshness window purged to zero, and the stale have_batch
 * skipped the fetch/offline-toast path, leaving empty Dash News. */
static inline bool picco_news_batch_ready(bool archive_nonempty,
                                          bool was_themed)
{
    return archive_nonempty && !was_themed;
}

/* Zero-added automatic fetch backoff (2026-12-29): a dup-only
 * batch lands nothing and must not stamp the archive fresh, but
 * without a backoff the stale check re-prompts dash every
 * 3-minute awake tick forever, burning battery and tokens.
 * Landed articles clear it; manual taps never consult it. */
static inline int64_t picco_news_zero_added_backoff_until(
    int64_t now_us, int landed)
{
    return landed <= 0 ? now_us + 1800000000LL /* 30 min */ : 0;
}
static inline bool picco_news_auto_fetch_blocked(int64_t now_us,
                                                 int64_t blocked_until_us)
{
    return now_us < blocked_until_us;
}
/* Automatic prepend gate: due AND outside the zero-added
 * backoff. Every automatic re-prompt path (awake tick, Dash News
 * open, quiet sleep preload) must go through this or the
 * blocked check; manual taps never consult it. */
static inline bool picco_news_auto_prepend_allowed(
    int64_t now_us, int64_t blocked_until_us, bool due)
{
    return due && !picco_news_auto_fetch_blocked(now_us,
                                                 blocked_until_us);
}

static inline bool picco_news_stale(int64_t now, int64_t epoch,
                                    int64_t max_age_s)
{
    if (epoch <= 0) return true;
    if (now <= 1700000000LL) return false;
    if (epoch > now + 300) return true;    /* future stamp: corrupt */
    return now - epoch > max_age_s;
}

/* Prefetched batch append: only if it fits whole (with the blank-line
 * joiner + NUL). Overflow must replace, never silently drop the new
 * batch (Harry 2026-12-18: fetched ~50 s, then nothing). */
static inline bool picco_news_append_fits(size_t used, size_t add, size_t cap)
{
    if (cap < 4 || used >= cap || add >= cap) return false;
    return used + add + 3 < cap;   /* no overflow: both < cap */
}

/* Largest cut <= max that does not split a UTF-8 sequence in s
 * (headline/option/suggestion copies: a split sequence renders as
 * tofu and poisons the follow-up prompt). Invalid bytes are left
 * alone; textnorm downstream handles them. */
static inline size_t picco_news_utf8_fit(const char *s, size_t max)
{
    if (!s) return 0;
    size_t len = 0;
    while (len < max && s[len]) len++;
    /* Even a string that fits may already end mid-sequence (an
     * earlier snprintf/strlcpy cut it): walk back regardless. */
    /* Walk back over continuation bytes to the lead byte. */
    size_t i = len;
    int cont = 0;
    while (i > 0 && cont < 3 &&
           ((unsigned char)s[i - 1] & 0xC0) == 0x80) { i--; cont++; }
    if (i == 0) return len;
    unsigned char lead = (unsigned char)s[i - 1];
    size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    if (want == 1) return len;              /* ASCII / invalid lead */
    return (i - 1) + want > len ? i - 1 : len;
}

/* A tappable OPTIONS line: 2+ chars, or a single letter/digit
 * (quiz choices "A"/"B"/"C" were dropped, leaving default
 * follow-ups under a quiz). Punctuation-only lines stay dropped. */
static inline bool picco_news_option_ok(const char *t, size_t len)
{
    if (!t || len == 0) return false;
    /* Punctuation-only at any length ("---" divider, "**", "||"
     * under OPTIONS:/SUGGESTIONS:) is not a tappable choice: it
     * became a dead button and suppressed the default options.
     * A letter/digit, or a non-ASCII byte (accented/CJK/emoji
     * labels), must be present. */
    bool word = false;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)t[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9'))
            word = true;
        else if (c >= 0xC0) {
            size_t want = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
            uint32_t cp = c & (want == 4 ? 0x07 : want == 3 ? 0x0F : 0x1F);
            bool valid = i + want <= len;
            for (size_t k = 1; valid && k < want; k++) {
                unsigned char cc = (unsigned char)t[i + k];
                if ((cc & 0xC0) != 0x80) valid = false;
                else cp = (cp << 6) | (cc & 0x3F);
            }
            if (valid && !(cp >= 0xA0 && cp <= 0xBF) &&
                !(cp >= 0x2000 && cp <= 0x206F) &&
                !(cp >= 0x2E00 && cp <= 0x2E7F) &&
                !(cp >= 0x3000 && cp <= 0x303F) &&
                !(cp >= 0xFF01 && cp <= 0xFF65))
                word = true;
        }
    }
    if (!word) return false;
    if (len >= 2) return true;
    unsigned char c = (unsigned char)t[0];
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9');
}

/* SUGGESTIONS token separator for one line's value: '|' as
 * prompted, ';' or ',' when dash drops the pipes and separates
 * with those instead (the whole line became one truncated tile,
 * and the topic scan's first-4 rule never applied, so a related
 * 5th topic stole the lane). A pipe anywhere wins, so a topic
 * may still contain a comma or semicolon; a semicolon outranks
 * a comma, which a topic may contain ("Richmond, explained"). */
static inline char picco_news_sugg_separator(const char *s, size_t len)
{
    bool comma = false, semi = false;
    if (!s) return '|';
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '|') return '|';
        if (s[i] == ';') semi = true;
        if (s[i] == ',') comma = true;
    }
    return semi ? ';' : comma ? ',' : '|';
}

/* Finish line (every article read): Next celebrates and fetches
 * more, staying on the article only when that fetch really
 * started or there is no next article to page to. Offline (Harry
 * reads outside) the fetch cannot start, and staying trapped him
 * on the same read article with Next doing nothing. */
static inline bool picco_news_finish_stays(bool fetch_started,
                                           bool has_next)
{
    return fetch_started || !has_next;
}

/* Orphaned-reply rescue: a finished, successful live reply whose body
 * is neither the archive on screen nor a body already consumed must
 * be adopted, even if the expect/append flags were cleared by an
 * overlapping tap while the turn was in flight. The seen hash makes
 * it fire once per body, so Back to an old batch never re-adopts. */
static inline bool picco_news_orphan_rescue(bool busy, bool ok,
                                            uint32_t body_hash,
                                            uint32_t archive_hash,
                                            uint32_t seen_hash)
{
    if (busy || !ok || !body_hash) return false;
    return body_hash != archive_hash && body_hash != seen_hash;
}

/* Thumbs up/down topic preference, clamped so one topic can
 * never dominate every batch. */
static inline int picco_news_pref_apply(int score, int delta)
{
    if (delta > 5) delta = 5;
    if (delta < -5) delta = -5;
    if (score > 5) score = 5;
    if (score < -5) score = -5;
    score += delta;
    if (score > 5) return 5;
    if (score < -5) return -5;
    return score;
}

/* Thumb topic index: SUGGESTIONS[0] is always the literal
 * "Top story" marker by batch format, so thumbing sugg[0] taught
 * dash "more/less Top story" for every article and never the
 * category Harry meant. First non-marker suggestion wins; -1
 * when there is none (caller falls back to the headline). */
static inline int picco_news_thumb_topic_idx(const char *const *topics,
                                             int n)
{
    if (!topics) return -1;
    for (int i = 0; i < n; i++) {
        const char *t = topics[i];
        if (!t || !t[0]) continue;
        const char *marker = "top story";
        int j = 0;
        while (marker[j] && t[j]) {
            char c = t[j];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if (c != marker[j]) break;
            j++;
        }
        if (marker[j] == '\0' && t[j] == '\0') continue;
        return i;
    }
    return -1;
}

/* A reply/archive/briefing with only whitespace is no batch at
 * all: adopting it blocked the briefing fallback, and rendering
 * it computed zero articles and indexed starts[-1]. Unicode
 * blanks count too: an NBSP/BOM/ZWSP-only body (the generator
 * that emits NBSP bullets and separators) has zero articles
 * but its bytes are all > ' ', so it used to pass as text and
 * raw-adopt into an empty archive. */
static inline bool picco_news_has_text(const char *s)
{
    if (!s) return false;
    size_t len = strlen(s);
    for (size_t i = 0; i < len;) {
        if ((unsigned char)s[i] <= ' ') { i++; continue; }
        size_t bl = picco_news__blank_len(s, i, len, NULL);
        if (bl) { i += bl; continue; }
        return true;
    }
    return false;
}

/* Anchored date-shape check for the value after "Date:".
 * Merely containing a month word or digit-dash-digit ate real
 * headlines ("Date: May 2027 tour dates announced...",
 * "Date: 5-3 win seals series...", "Date: March 5 rally...")
 * as the date line: headline gone, lane row showed the first
 * bullet, stamp_dates never stamped it. The batch/stamp shapes
 * are '[Weekday[,]] Month Day[, Year]', 'Day Month [Year]' and
 * numeric dates with a year (or MM/DD), each optionally followed
 * by ' - source' or '(Source)'; anything else trailing is a
 * headline. */
static inline size_t picco_news_word_at(const char *s, size_t a,
                                        size_t b, const char *word)
{
    size_t wl = 0;
    while (word[wl]) wl++;
    if (a + wl > b) return 0;
    for (size_t k = 0; k < wl; k++) {
        char x = s[a + k];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (x != word[k]) return 0;
    }
    size_t e = a + wl;
    if (e < b && s[e] == '.') e++;   /* "Dec. 23" */
    if (e < b && ((s[e] >= 'a' && s[e] <= 'z') ||
                  (s[e] >= 'A' && s[e] <= 'Z')))
        return 0;                    /* "decade" is not December */
    return e - a;
}

/* Spaces in a date line, NBSP included: the generator that
 * emits "-\u00a0" bullets also puts NBSP inside Date: lines, and
 * an unrecognized date got a second, wrong stamp above it. */
static inline size_t picco_news_skip_sp(const char *s, size_t a,
                                        size_t b)
{
    size_t bl;
    while ((bl = picco_news__blank_len(s, a, b, NULL)) != 0)
        a += bl;
    return a;
}

/* Number at a: value in *out, digit count returned (0 = none). */
static inline size_t picco_news_num_at(const char *s, size_t a,
                                       size_t b, int *out)
{
    size_t i = a;
    int v = 0;
    while (i < b && s[i] >= '0' && s[i] <= '9') {
        if (v < 100000) v = v * 10 + (s[i] - '0');
        i++;
    }
    *out = v;
    return i - a;
}

static inline bool picco_news_date_shape(const char *s, size_t a,
                                         size_t b)
{
    static const char *const weekdays[] = {
        "monday", "tuesday", "wednesday", "thursday", "friday",
        "saturday", "sunday", "mon", "tue", "tues", "wed", "thu",
        "thur", "thurs", "fri", "sat", "sun",
    };
    static const char *const months[] = {
        "january", "february", "march", "april", "may", "june",
        "july", "august", "september", "october", "november",
        "december", "jan", "feb", "mar", "apr", "jun", "jul",
        "aug", "sep", "sept", "oct", "nov", "dec",
    };
    /* Parallel month numbers: the abbrev run omits "may"
     * (the full name doubles) and adds "sept", so deriving
     * the month from the index shifts Jun-Sep one early. */
    static const int month_nums[] = {
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
        1, 2, 3, 4, 6, 7, 8, 9, 9, 10, 11, 12,
    };
    a = picco_news_skip_sp(s, a, b);
    for (size_t i = 0; i < sizeof(weekdays) / sizeof(weekdays[0]);
         i++) {
        size_t w = picco_news_word_at(s, a, b, weekdays[i]);
        if (w) {
            a += w;
            a = picco_news_skip_sp(s, a, b);
            if (a < b && s[a] == ',') a++;
            a = picco_news_skip_sp(s, a, b);
            break;
        }
    }
    int month = 0, day = 0, year = 0;
    size_t mw = 0;
    for (size_t i = 0; i < sizeof(months) / sizeof(months[0]);
         i++) {
        size_t w = picco_news_word_at(s, a, b, months[i]);
        if (w > mw) { mw = w; month = month_nums[i]; }
    }
    if (mw) {                        /* Month Day[, Year] */
        a += mw;
        size_t sp = picco_news_skip_sp(s, a, b);
        if (sp == a) return false;
        a = sp;
        size_t nd = picco_news_num_at(s, a, b, &day);
        if (nd < 1 || nd > 2) return false;
        a += nd;
        static const char *const ord[] = {"st", "nd", "rd", "th"};
        for (size_t i = 0; i < 4; i++) {
            size_t w = picco_news_word_at(s, a, b, ord[i]);
            if (w) { a += w; break; }
        }
    } else if (a < b && s[a] >= '0' && s[a] <= '9') {
        int first = 0;
        size_t nd = picco_news_num_at(s, a, b, &first);
        size_t p = a + nd;
        if (p < b && (s[p] == '-' || s[p] == '/')) {
            /* Numeric date. A bare dash pair is a score
             * ("5-3 win..."), so dash forms need a year. */
            char sep = s[p];
            int second = 0, third = 0;
            size_t n2 = picco_news_num_at(s, p + 1, b, &second);
            if (n2 < 1 || n2 > 2) return false;
            p += 1 + n2;
            bool have_year = false;
            if (p < b && s[p] == sep) {
                size_t n3 = picco_news_num_at(s, p + 1, b, &third);
                if (n3 != 2 && n3 != 4) return false;
                have_year = true;
                p += 1 + n3;
            }
            if (nd == 4) {           /* YYYY-MM-DD */
                if (!have_year) return false;
                year = first; month = second; day = third;
            } else if (nd <= 2) {    /* MM/DD[/YYYY], MM-DD-YYYY */
                if (sep == '-' && !have_year) return false;
                month = first; day = second;
                year = have_year ? third : 0;
            } else return false;
            a = p;
        } else {                     /* Day Month [Year] */
            if (nd > 2) return false;
            day = first;
            size_t sp = picco_news_skip_sp(s, p, b);
            if (sp == p) return false;
            a = sp;
            for (size_t i = 0;
                 i < sizeof(months) / sizeof(months[0]); i++) {
                size_t w = picco_news_word_at(s, a, b, months[i]);
                if (w > mw) { mw = w; month = month_nums[i]; }
            }
            if (!mw) return false;
            a += mw;
        }
    } else return false;
    if (month < 1 || month > 12 || day < 1 || day > 31)
        return false;
    /* Optional year after a month-name date. */
    if (mw) {
        size_t p = picco_news_skip_sp(s, a, b);
        bool comma = p < b && s[p] == ',';
        if (comma) p = picco_news_skip_sp(s, p + 1, b);
        int y = 0;
        size_t ny = picco_news_num_at(s, p, b, &y);
        if (ny == 4) { year = y; a = p + ny; }
        else if (comma) return false;   /* "Dec 23, rally..." */
    }
    if (year && year < 100) year += 2000;
    if (year && (year < 1900 || year > 2100)) return false;
    static const int dim[12] = {31, 29, 31, 30, 31, 30,
                                31, 31, 30, 31, 30, 31};
    if (day > dim[month - 1]) return false;
    if (month == 2 && day == 29 && year &&
        !(year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)))
        return false;
    a = picco_news_skip_sp(s, a, b);
    if (a == b) return true;
    if (a + 1 == b && s[a] == '.') return true;
    /* Optional '(Source)' tail: dash sometimes parenthesizes
     * the source ("Date: Thu Dec 24 (CBC)") instead of the
     * prompted dash form. Unrecognized, stamp_dates inserted a
     * second date above it and a Date-first article's identity
     * hashed the date line, deduping same-date articles away.
     * Capitalized words only, short, closing paren at the end,
     * so "(rally draws thousands)" stays a headline. */
    if (s[a] == '(' && b - a >= 3 && b - a <= 34 &&
        s[b - 1] == ')') {
        int words = 0;
        size_t i = a + 1;
        while (i < b - 1) {
            unsigned char c = (unsigned char)s[i];
            if (!((c >= 'A' && c <= 'Z') || c >= 0x80))
                return false;
            words++;
            while (i < b - 1 && s[i] != ' ') {
                c = (unsigned char)s[i];
                if (c == '(' || c == ')' || c == '|')
                    return false;
                i++;
            }
            i = picco_news_skip_sp(s, i, b - 1);
        }
        return words >= 1 && words <= 4;
    }
    /* Optional ' - source' tail (hyphen or en/em dash). */
    if (s[a] == '-') a++;
    else if (a + 2 < b && (unsigned char)s[a] == 0xE2 &&
             (unsigned char)s[a + 1] == 0x80 &&
             ((unsigned char)s[a + 2] == 0x93 ||
              (unsigned char)s[a + 2] == 0x94))
        a += 3;
    else return false;
    a = picco_news_skip_sp(s, a, b);
    /* Source must be present and word-like: "June 12-14
     * festival..." is a date range in a headline, not a
     * date plus a source called "14 festival...". */
    return a < b && ((s[a] >= 'a' && s[a] <= 'z') ||
                     (s[a] >= 'A' && s[a] <= 'Z') ||
                     (unsigned char)s[a] >= 0x80);
}

/* Article date line (Harry: Dash News needs a date): "Date: Sat
 * Dec 19" right after the headline, stamped device-side on
 * arrival (batch/fetched date) or supplied by dash in the batch.
 * It lives inside the article text, so the persisted archive
 * keeps each article's own date as newer batches prepend.
 * Extracts the value; false for any other line. A digit is
 * required so a headline like "Date: the movie" is not a date. */
bool picco_news_date_value(const char *line, size_t len,
                                         char *out, size_t cap);  /* out-of-line: one copy, see .c (step 2b) */

/* Blank-ish bytes in generated batches: space, tab, CR and NBSP
 * (U+00A0, C2 A0). A separator line holding only NBSP/spaces, or
 * a "-\u00a0" bullet, used to merge/drop whole articles. */
static inline size_t picco_news__skip_blank(const char *p, size_t i,
                                            size_t len)
{
    size_t bl;
    while ((bl = picco_news__blank_len(p, i, len, NULL)) != 0)
        i += bl;
    return i;
}

static inline bool picco_news_blank_line(const char *p, size_t len)
{
    if (!p) return false;
    size_t i = picco_news__skip_blank(p, 0, len);
    while (i < len && p[i] == '\r')
        i = picco_news__skip_blank(p, i + 1, len);
    return i >= len;
}

/* Bytes from r (at a '\n') through a following blank separator
 * line, 0 if the next line has text. "\n\n", "\n\r\n",
 * "\n   \n" and "\n\u00a0\n" all separate articles; the UI
 * pager and the span counter must agree on this. */
static inline size_t picco_news_blank_sep(const char *r)
{
    if (!r || r[0] != '\n') return 0;
    const char *p = r + 1;
    const char *q = p;
    while (*q && *q != '\n') q++;
    if (*q != '\n') return 0;
    if (!picco_news_blank_line(p, (size_t)(q - p))) return 0;
    return (size_t)(q + 1 - r);
}

/* A bullet line, any glyph the generator might emit: "- ", "-\t",
 * "* ", "+ " (the third markdown bullet), "• " (U+2022),
 * "‣ " (U+2023), an en/em dash ("– "/"— ", U+2013/U+2014) or
 * "· " (U+00B7), NBSP after the marker included. The tap prompt
 * asks for bullets without naming a glyph, and a batch bulleted
 * with "+" or "–" counted zero articles: the whole batch was
 * dropped as intro text and Dash News stayed empty/stale.
 * "*italic*" and "+5 degrees" are not bullets: the marker must
 * be followed by a blank. Leading indent allowed. Returns bytes
 * to skip to reach the bullet text, 0 if not one. */
static inline size_t picco_news_bullet_prefix(const char *p, size_t len)
{
    if (!p) return 0;
    size_t i = picco_news__skip_blank(p, 0, len);
    size_t m = 0;
    if (i < len && (p[i] == '-' || p[i] == '*' || p[i] == '+') &&
        picco_news__skip_blank(p, i + 1, len) > i + 1)
        m = i + 1;
    else if (len - i >= 3 && (unsigned char)p[i] == 0xE2 &&
             (unsigned char)p[i + 1] == 0x80 &&
             ((unsigned char)p[i + 2] == 0xA2 ||
              (unsigned char)p[i + 2] == 0xA3 ||
              (unsigned char)p[i + 2] == 0x93 ||
              (unsigned char)p[i + 2] == 0x94) &&
             picco_news__skip_blank(p, i + 3, len) > i + 3)
        m = i + 3;
    else if (len - i >= 2 && (unsigned char)p[i] == 0xC2 &&
             (unsigned char)p[i + 1] == 0xB7 &&
             picco_news__skip_blank(p, i + 2, len) > i + 2)
        m = i + 2;
    if (!m) return 0;
    return picco_news__skip_blank(p, m, len);
}

static inline bool picco_news_bullet_line(const char *p, size_t len)
{
    return picco_news_bullet_prefix(p, len) != 0;
}

/* Leading enumeration of a numbered batch: "1. Foo" / "2) Foo"
 * (1-2 digits, marker, blank, real text). Returns bytes to skip
 * to reach the headline, 0 if not one. A decimal ("3.5 quake")
 * has no blank after the dot and is headline text, not a list
 * number; a 3+ digit year-like start is left alone too. */
static inline size_t picco_news__enum_prefix(const char *p, size_t len)
{
    if (!p) return 0;
    size_t i = 0;
    while (i < len && i < 2 && p[i] >= '0' && p[i] <= '9') i++;
    if (!i || i >= len || (p[i] != '.' && p[i] != ')')) return 0;
    if (i + 1 < len && p[i + 1] >= '0' && p[i + 1] <= '9')
        return 0;   /* decimal, or a longer number than a batch */
    size_t j = picco_news__skip_blank(p, i + 1, len);
    if (j == i + 1 || j >= len) return 0;
    return j;
}

/* "**Foo** :" / "**Foo**:" bold-colon headline in p[a..b):
 * true with [*lo,*hi) the closing "**" plus any blanks before
 * the colon, which identity/lane copies skip so the headline
 * cleans to the plain "Foo:" form. */
static inline bool picco_news__bold_colon_skip(const char *p, size_t a,
                                               size_t b, size_t *lo,
                                               size_t *hi)
{
    if (b - a < 6 || p[a] != '*' || p[a + 1] != '*' ||
        p[b - 1] != ':')
        return false;
    size_t j = picco_news__trim_blank_end(p, a, b - 1);
    if (j - a < 5 || p[j - 2] != '*' || p[j - 1] != '*')
        return false;
    *lo = j - 2;
    *hi = b - 1;
    return true;
}

/* Text after an "OPTIONS:" colon that is really the choices
 * starting on the same line ("Options: 1. New items",
 * "OPTIONS: - More local"), not a headline ("Options: three
 * paths for the BC budget:"). */
static inline bool picco_news__options_inline_list(const char *line,
                                                   size_t a, size_t b)
{
    a = picco_news__skip_blank(line, a, b);
    if (a >= b) return false;
    if ((line[a] == '-' || line[a] == '*') &&
        picco_news__skip_blank(line, a + 1, b) > a + 1)
        return true;
    size_t i = a;
    while (i < b && line[i] >= '0' && line[i] <= '9') i++;
    return i > a && i < b && (line[i] == '.' || line[i] == ')') &&
           picco_news__skip_blank(line, i + 1, b) > i + 1;
}

/* Seen-headline extraction from one reply line: cleaned headline
 * in out (markdown/bold stripped, CRLF/space trimmed, whole UTF-8
 * at the cap), false for bullets, OPTIONS/SUGGESTIONS markers and
 * fragments. Long headlines truncate instead of being skipped
 * (a skipped headline could repeat next batch). */
static inline bool picco_news_seen_headline(const char *line, size_t len,
                                            char *out, size_t cap)
{
    if (!line || !out || cap < 16) return false;
    out[0] = '\0';
    size_t a = picco_news__skip_blank(line, 0, len), b = len;
    b = picco_news__trim_blank_end(line, a, b);
    while (a < b && line[a] == '#') a++;            /* markdown heading */
    a = picco_news__skip_blank(line, a, b);
    a += picco_news__enum_prefix(line + a, b - a);  /* "1. Foo" batch */
    /* "**Foo:**" strips both ends to "Foo:". "**Foo**:" and
     * "**Foo** :" keep the colon after the closing **, which
     * the copy below skips so all clean to the plain "Foo:"
     * identity. */
    size_t skip_lo = (size_t)-1, skip_hi = 0;
    if (b - a >= 4 && line[a] == '*' && line[a + 1] == '*' &&
        line[b - 2] == '*' && line[b - 1] == '*') { a += 2; b -= 2; }
    else if (picco_news__bold_colon_skip(line, a, b,
                                         &skip_lo, &skip_hi))
        a += 2;
    while (a < b && (line[a] == ' ' || line[a] == '\t')) a++;
    while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t')) b--;
    if (b - a < 8) return false;
    if (line[a] == '-' || line[a] == '*' ||
        picco_news_bullet_line(line + a, b - a)) return false;
    {   /* a Date: line is not a headline to exclude next batch */
        char dv[32];
        if (picco_news_date_value(line, len, dv, sizeof(dv)))
            return false;
    }
    static const char *const markers[2] = {"OPTIONS", "SUGGESTIONS"};
    for (int m = 0; m < 2; m++) {
        size_t wl = m == 0 ? 7 : 11;
        if (b - a < wl) continue;
        bool same = true;
        for (size_t i = 0; i < wl; i++) {
            char c = line[a + i];
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            if (c != markers[m][i]) same = false;
        }
        /* Colon/end/bold-close only, blanks before the colon
         * included ("OPTIONS :", "SUGGESTIONS\u00a0:" recorded
         * as seen headlines): "Options trading..." is a
         * headline, not the marker. */
        size_t j = picco_news__skip_blank(line, a + wl, b);
        if (!same) continue;
        if (j >= b) return false;
        if (line[j] == '*') {
            /* "**OPTIONS**" / "**OPTIONS**:" alone is the
             * marker; "**Options** for savers" is a headline. */
            if (m == 0) {
                size_t e = j;
                while (e < b && line[e] == '*')
                    e = picco_news__skip_blank(line, e + 1, b);
                if (e < b &&
                    !(line[e] == ':' &&
                      picco_news__skip_blank(line, e + 1, b) >= b))
                    continue;
            }
            return false;
        }
        if (line[j] == ':') {
            /* SUGGESTIONS carries topics after the colon;
             * OPTIONS is a lone header, so "Options: three
             * paths..." is a headline to record. */
            if (m == 0 &&
                picco_news__skip_blank(line, j + 1, b) < b &&
                !picco_news__options_inline_list(line, j + 1, b))
                continue;
            return false;
        }
    }
    size_t n = b - a;
    if (n >= cap) n = cap - 1;
    {   /* also when it fits: the slice may end mid-sequence */
        /* utf8_fit needs a NUL-terminated view of the slice: the
         * byte at a+cap-1 may be mid-sequence, walk back here. */
        size_t i = n;
        int cont = 0;
        while (i > 0 && cont < 3 &&
               ((unsigned char)line[a + i - 1] & 0xC0) == 0x80) {
            i--; cont++;
        }
        if (i > 0) {
            unsigned char lead = (unsigned char)line[a + i - 1];
            size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                        : lead >= 0xC0 ? 2 : 1;
            if (want > 1 && (i - 1) + want > n) n = i - 1;
        }
    }
    if (n < 8) return false;
    size_t w = 0;
    for (size_t i = 0; i < n;) {
        /* The ** (and blanks) before the trailing colon (may
         * straddle the cap): positions are in the original
         * slice. */
        if (a + i >= skip_lo && a + i < skip_hi) { i++; continue; }
        bool space = false;
        size_t bl = picco_news__blank_len(line, a + i, a + n, &space);
        if (bl) {
            /* Unicode space reads as a space; a pure invisible
             * drops, so identity matches the plain spelling. */
            if (space && w && out[w - 1] != ' ') out[w++] = ' ';
            i += bl;
            continue;
        }
        unsigned char c = (unsigned char)line[a + i++];
        out[w++] = c < ' ' ? ' ' : (char)c;   /* tab/control: one line */
    }
    while (w && out[w - 1] == ' ') w--;
    if (w < 8) { out[0] = '\0'; return false; }
    out[w] = '\0';
    return true;
}

/* Is headline already a whole line in the seen-headlines text?
 * Cancel/partial saves record seen headlines, then the retry of
 * the same batch saved them again: duplicates burned the tail
 * exclusion budget (~25 headlines) with repeats. Case-insensitive,
 * CRLF-tolerant; a headline that is only a substring of a longer
 * line does not count. */
static inline bool picco_news_seen_contains(const char *text,
                                            const char *headline)
{
    if (!text || !headline || !headline[0]) return false;
    size_t hl = 0;
    while (headline[hl]) hl++;
    for (const char *line = text; *line;) {
        const char *nl = line;
        while (*nl && *nl != '\n') nl++;
        size_t len = (size_t)(nl - line);
        if (len && line[len - 1] == '\r') len--;
        if (len == hl) {
            bool same = true;
            for (size_t i = 0; i < hl; i++) {
                char a = line[i], b = headline[i];
                if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
                if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
                if (a != b) { same = false; break; }
            }
            if (same) return true;
        }
        line = *nl ? nl + 1 : nl;
    }
    return false;
}

/* Offset of the newest whole headlines that fit in room bytes.
 * The seen list is oldest-first, so when the prompt room is
 * smaller than the tail read from SD (topic prefs eat into it),
 * truncating the END drops the newest headlines -- the batch
 * Harry just read is the one dash then repeats. Drop the oldest
 * whole lines instead. Returns len when no whole line fits. */
static inline size_t picco_news_seen_tail_offset(const char *text,
                                                 size_t room)
{
    if (!text) return 0;
    size_t len = 0;
    while (text[len]) len++;
    if (len <= room) return 0;
    size_t off = len - room;
    while (off < len && text[off - 1] != '\n') off++;
    return off;
}

/* ---- Article merge: latest-first preload, cap 100 ----
 * An article is a blank-line-separated block with at least one
 * "- " bullet (intro/title-only blocks and the OPTIONS tail are
 * not articles). A SUGGESTIONS line ends its article even when
 * dash forgets the blank line after it. Merges dedupe by cleaned
 * headline, so a batch dash repeats (seen exclusion is a prompt,
 * not a guarantee) never doubles an article in the archive. */
typedef struct {
    const char *start;
    size_t len;
    uint32_t head_hash;
} picco_news_span_t;

/* Bytes consumed by a protocol marker at a line start
 * ("OPTIONS:", "Options", "**SUGGESTIONS:**", "OPTIONS :",
 * "SUGGESTIONS\u00a0:"), through the colon when present, else 0.
 * One parser for the span counter and the UI scan: the UI's own
 * copy rejected blank-before-colon, so a marker the archive
 * recognized still rendered as article text on screen. */
static inline size_t picco_news__marker_len(const char *line, size_t len,
                                            const char *word, size_t wl,
                                            bool value_inline)
{
    if (!line || !word) return 0;
    size_t i = picco_news__skip_blank(line, 0, len);
    if (i + 1 < len && line[i] == '*' && line[i + 1] == '*') i += 2;
    if (len - i < wl) return 0;
    for (size_t k = 0; k < wl; k++) {
        char c = line[i + k];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c != word[k]) return 0;
    }
    i += wl;
    bool bold_close = false;
    if (i + 1 < len && line[i] == '*' && line[i + 1] == '*') {
        i += 2;
        bold_close = true;
    }
    /* Colon/end/bold-close only: "Options trading surges" is a
     * headline, not the OPTIONS marker (space after the bare
     * word ate whole batches). Blanks (space/tab/NBSP) may sit
     * before the colon or trail the bare word, though: an
     * unrecognized "OPTIONS " / "OPTIONS\u00a0:" tail counted as
     * a fake article, and "SUGGESTIONS\u00a0:" glued the next
     * article onto this one. */
    size_t j = picco_news__skip_blank(line, i, len);
    if (j < len && line[j] == ':') {
        if (value_inline) return j + 1;
        /* OPTIONS is prompted as a line that is exactly
         * "OPTIONS:" with the choices below; text after the
         * colon is a headline ("Options: three paths for the
         * BC budget:"), and matching it truncated the body and
         * dropped every later article in the batch. */
        size_t e = picco_news__skip_blank(line, j + 1, len);
        if (e >= len || line[e] == '\r' || line[e] == '\n' ||
            picco_news__options_inline_list(line, j + 1, len))
            return j + 1;
        return 0;
    }
    if (bold_close && j > i && value_inline) return j;
    if (j >= len || line[j] == '\r' || line[j] == '\n') return j;
    return 0;
}

static inline bool picco_news__marker_line(const char *line, size_t len,
                                           const char *word, size_t wl,
                                           bool value_inline)
{
    return picco_news__marker_len(line, len, word, wl,
                                  value_inline) != 0;
}

/* Marker at a NUL-terminated line start (UI scan); consumed
 * bytes including an optional colon, else 0. */
static inline size_t picco_news_marker_len(const char *p, const char *word)
{
    if (!p || !word) return 0;
    size_t len = 0;
    while (p[len] && p[len] != '\n') len++;
    size_t wl = 0;
    while (word[wl]) wl++;
    /* SUGGESTIONS carries its topics on the same line; OPTIONS
     * is a lone header line (see above). */
    return picco_news__marker_len(p, len, word, wl, wl != 7);
}

static inline uint32_t picco_news__head_hash(const char *line, size_t len)
{
    char head[96];
    const char *src = line;
    size_t n = len;
    size_t skip_lo = (size_t)-1, skip_hi = 0;  /* ** before colon */
    /* Bullet-form headline ("- Foo", "+ Foo", "– Foo"): identity
     * is the headline text, matching the plain form, or dedupe
     * splits one article by bullet glyph. */
    {
        size_t bp = picco_news_bullet_prefix(src, n);
        if (bp) { src += bp; n -= bp; }
    }
    if (picco_news_seen_headline(src, n, head, sizeof(head))) {
        src = head;
        n = 0;
        while (head[n]) n++;
    } else {
        /* Short headline (<8 cleaned chars) or fragment: seen_
         * headline rejects it, but identity must still match the
         * same headline written plain vs **bold** vs ## heading,
         * or dedupe/read-lane tracking splits one article in two. */
        while (n && (*src == ' ' || *src == '\t')) { src++; n--; }
        while (n && src[n - 1] == '\r') n--;
        while (n && *src == '#') { src++; n--; }
        while (n && (*src == ' ' || *src == '\t')) { src++; n--; }
        size_t e = picco_news__enum_prefix(src, n);
        src += e; n -= e;
        while (n && (src[n - 1] == ' ' || src[n - 1] == '\t')) n--;
        while (n >= 4 && src[0] == '*' && src[1] == '*' &&
               src[n - 2] == '*' && src[n - 1] == '*') {
            src += 2; n -= 4;
        }
        /* Short "**Hi**:" / "**Hi** :" form: same identity. */
        if (picco_news__bold_colon_skip(src, 0, n,
                                        &skip_lo, &skip_hi)) {
            src += 2; n -= 2; skip_lo -= 2; skip_hi -= 2;
        }
        while (n && (*src == ' ' || *src == '\t')) { src++; n--; }
        while (n && (src[n - 1] == ' ' || src[n - 1] == '\t')) n--;
        if (n >= sizeof(head)) n = sizeof(head) - 1;
    }
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        if (i >= skip_lo && i < skip_hi) continue;
        unsigned char c = (unsigned char)src[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        if (c == '\r') continue;
        size_t bl = picco_news__blank_len(src, i, n, NULL);
        if (bl) { i += bl - 1; continue; }
        h ^= c;
        h *= 16777619u;
    }
    return h ? h : 1;
}

/* Markdown thematic break: 3+ of '-', '*' or '_' (spaces may
 * sit between, "- - -"), nothing else on the line. Dash
 * separates articles with "---" instead of a blank line in
 * some batches; unrecognized, the divider glued the next
 * article onto this one (count halved, second headline never
 * its own page) and a leading divider became the headline
 * identity, so merge dedupe duplicated the article. */
static inline bool picco_news__divider_line(const char *p, size_t len)
{
    size_t i = picco_news__skip_blank(p, 0, len);
    if (i >= len || (p[i] != '-' && p[i] != '*' && p[i] != '_'))
        return false;
    char mark = p[i];
    int n = 0;
    while (i < len) {
        if (p[i] == mark) { n++; i++; continue; }
        if (p[i] == '\r') { i++; continue; } /* CRLF divider */
        size_t j = picco_news__skip_blank(p, i, len);
        if (j == i) return false;   /* other text on the line */
        i = j;
    }
    return n >= 3;
}

/* A line after which a headline may follow, for seen-headline
 * recording: every separator shape the archive/pager accept —
 * blank-ish (empty, CR, whitespace/NBSP-only) or a divider.
 * The recorder used to accept only empty/bare-CR, so in a
 * divider- or NBSP-separated batch every headline after the
 * first went unrecorded and could be served again. Date:,
 * bullet and OPTIONS lines after a separator are still
 * rejected by picco_news_seen_headline itself. */
static inline bool picco_news_seen_separator(const char *p, size_t len)
{
    return picco_news_blank_line(p, len) ||
           picco_news__divider_line(p, len);
}

/* Loose-list continuation: dash sometimes emits markdown with a
 * blank line between bullets, after the headline, or after the
 * Date: line. That blank is inside the article, not a separator:
 * splitting there made per-bullet fragments with bullet-text
 * headlines, no date and no SUGGESTIONS, burning the preload
 * cap 3x faster. True when the article text in [art, next) is
 * headline-led (not briefing bullet-first) and the next
 * non-blank line continues it: a bullet once bullets or a Date:
 * line have started, the Date: line itself before any bullet,
 * or SUGGESTIONS after bullets. An intro block (no bullet, no
 * date) before a bullet-first article still splits, so the
 * intro drops instead of becoming the headline. A blank before
 * a tight run of 2+ bullets also splits when this article
 * already has bullets and they were tight (or already 3, the
 * full short format): that run is the next bullet-first
 * article, not a loose continuation -- counting it as one hid
 * the whole article inside its predecessor when the predecessor
 * had no SUGGESTIONS line to end it (Boss census variant
 * 2026-12-26, generated shape). A single bullet after the blank
 * still continues, as loose lists emit. Shared by the span
 * counter and the UI pager so pages == archive count. */
static inline bool picco_news_loose_continues(const char *art,
                                              const char *next)
{
    if (!art || !next || next <= art) return false;
    bool head_set = false, head_bullet = false;
    bool has_bullet = false, has_date = false;
    bool blank_after_bullet = false;
    int bullets = 0;
    const char *p = art;
    while (p < next) {
        const char *nl = p;
        while (nl < next && *nl != '\n') nl++;
        size_t len = (size_t)(nl - p);
        while (len && p[len - 1] == '\r') len--;
        if (picco_news_blank_line(p, len)) {
            if (has_bullet) blank_after_bullet = true;
        } else if (!picco_news__divider_line(p, len)) {
            char dv[32];
            if (picco_news_date_value(p, len, dv, sizeof(dv)))
                has_date = true;
            else if (!head_set) {
                head_set = true;
                head_bullet = picco_news_bullet_line(p, len);
            }
            if (picco_news_bullet_line(p, len)) {
                has_bullet = true;
                bullets++;
            }
        }
        p = nl < next ? nl + 1 : nl;
    }
    if (!head_set || head_bullet) return false;
    const char *nl = next;
    while (*nl && *nl != '\n') nl++;
    size_t len = (size_t)(nl - next);
    while (len && next[len - 1] == '\r') len--;
    char dv[32];
    if (picco_news_date_value(next, len, dv, sizeof(dv)))
        return !has_bullet;
    if (picco_news_bullet_line(next, len)) {
        if (!has_bullet) return has_date;
        if (bullets >= 3 || !blank_after_bullet) {
            /* Tight run of bullets ahead = next bullet-first
             * article. Date:/SUGGESTIONS lines inside the run
             * do not break it; a blank/divider/OPTIONS does. */
            int run = 0;
            const char *q = next;
            while (*q) {
                const char *qn = q;
                while (*qn && *qn != '\n') qn++;
                size_t qlen = (size_t)(qn - q);
                while (qlen && q[qlen - 1] == '\r') qlen--;
                if (picco_news_blank_line(q, qlen) ||
                    picco_news__divider_line(q, qlen) ||
                    picco_news__marker_line(q, qlen, "OPTIONS", 7, false))
                    break;
                if (picco_news_bullet_line(q, qlen)) run++;
                if (run >= 2) return false;
                q = *qn ? qn + 1 : qn;
            }
        }
        return true;
    }
    if (picco_news__marker_line(next, len, "SUGGESTIONS", 11, true))
        return has_bullet;
    return false;
}

/* Next article span at/after *cursor; advances the cursor past
 * it. False at end of text / OPTIONS block. */
bool picco_news__next_span(const char **cursor,
                                         picco_news_span_t *span);  /* out-of-line: one copy, see .c (step 2b) */

static inline int picco_news_article_count(const char *text)
{
    if (!text) return 0;
    const char *cur = text;
    picco_news_span_t span;
    int n = 0;
    while (picco_news__next_span(&cur, &span)) {
        n++;
        if (n >= 999) break;
    }
    return n;
}

/* Bytes of a still-streaming batch that are safe to merge now,
 * and how many complete articles they hold. Only articles
 * FOLLOWED by another article are complete: the last span may
 * still be growing, and its terminating blank line can be a
 * loose-list blank between bullets (or sit before its
 * SUGGESTIONS line). Merging that truncated span into an
 * append top-up dedupe-blocked the finished article (merge
 * keeps the first copy), permanently losing bullets 2-3; the
 * last article simply lands with the settled batch instead. */
static inline size_t picco_news_stream_safe_len(const char *body,
                                                int *count_out)
{
    if (count_out) *count_out = 0;
    if (!body) return 0;
    const char *cur = body;
    picco_news_span_t span;
    size_t safe = 0, prev_end = 0;
    int n = 0;
    while (picco_news__next_span(&cur, &span)) {
        safe = prev_end;
        prev_end = (size_t)(span.start - body) + span.len;
        n++;
        if (n >= 999) break;
    }
    if (count_out) *count_out = n > 0 ? n - 1 : 0;
    return n > 1 ? safe : 0;
}

static inline bool picco_news__hash_in(const uint32_t *hashes, int n,
                                       uint32_t hash)
{
    for (int i = 0; i < n; i++)
        if (hashes[i] == hash) return true;
    return false;
}

/* Joiner before an article being written into an archive. A
 * bullet-first article (bullet-form headline, or headline lost;
 * dash separates such batches with "---") joined with a plain
 * blank line reads back as a loose-list continuation of the
 * previous article: the writer reported N articles, the archive
 * recounted N-1, and that article hid inside its predecessor.
 * A divider joiner keeps it its own article on recount. */
static inline const char *picco_news__joiner(
    const picco_news_span_t *span, size_t *joiner_len)
{
    size_t len = 0;
    while (len < span->len && span->start[len] != '\n') len++;
    while (len && span->start[len - 1] == '\r') len--;
    if (picco_news_bullet_line(span->start, len)) {
        *joiner_len = 6;
        return "\n\n---\n";
    }
    *joiner_len = 2;
    return "\n\n";
}

/* Append one article if it fits whole; false when it does not
 * (caller may still fit a smaller later article). */
static inline bool picco_news__write_one(char *out, size_t cap,
                                         size_t *used,
                                         const picco_news_span_t *span)
{
    size_t joiner_len = 0;
    const char *joiner = *used ? picco_news__joiner(span, &joiner_len)
                               : "";
    if (*used + joiner_len + span->len + 1 > cap) return false;
    for (size_t k = 0; k < joiner_len; k++) out[(*used)++] = joiner[k];
    for (size_t k = 0; k < span->len; k++)
        out[(*used)++] = span->start[k];
    out[*used] = '\0';
    return true;
}

/* Merge two batches, first batch's articles first (prepend the
 * newest batch over the cached archive, or append a top-up
 * behind it), deduped by headline, capped at max_articles and
 * at cap bytes (oldest tail drops first). *first_included, when
 * given, counts first-batch articles that landed - the UI shifts
 * the reading page by it on a background prepend so Harry's
 * article stays on screen. Returns total articles written.
 * out must not alias first/second. Hash-only bookkeeping: the
 * span-array version cost ~11 KB of UI stack. */
static inline int picco_news_merge(char *out, size_t cap,
                                   const char *first, const char *second,
                                   int max_articles, int *first_included)
{
    if (first_included) *first_included = 0;
    if (!out || cap < 2 || max_articles <= 0) return 0;
    out[0] = '\0';
    if (max_articles > PICCO_NEWS_MAX_ARTICLES)
        max_articles = PICCO_NEWS_MAX_ARTICLES;
    uint32_t included[PICCO_NEWS_MAX_ARTICLES];
    int ninc = 0, wrote = 0;
    size_t used = 0;
    const char *srcs[2] = {first, second};
    for (int s = 0; s < 2 && wrote < max_articles; s++) {
        if (!srcs[s]) continue;
        const char *cur = srcs[s];
        picco_news_span_t span;
        while (wrote < max_articles &&
               picco_news__next_span(&cur, &span)) {
            if (picco_news__hash_in(included, ninc, span.head_hash))
                continue;
            if (!picco_news__write_one(out, cap, &used, &span))
                continue;   /* too big for the room left: skip */
            included[ninc++] = span.head_hash;
            wrote++;
            if (s == 0 && first_included) (*first_included)++;
        }
    }
    return wrote;
}

/* Roll-append at the cap: new articles land after the cached
 * ones (reading flows straight into them), dropping the oldest
 * front articles to stay at max_articles / cap bytes.
 * *dropped_front lets the UI shift the page back by the same
 * count so the article on screen does not change. */
/* Transient bookkeeping for roll-append (~6.2 KB). Caller
 * allocates it off the UI task stack (PSRAM on device); keeping
 * these [200] arrays as locals made a 6336 B frame under hub
 * frames on a 16 KB (10 KB reduced fallback) UI stack. */
typedef struct {
    uint32_t old_hash[PICCO_NEWS_MAX_ARTICLES];
    uint32_t old_len[PICCO_NEWS_MAX_ARTICLES];
    uint8_t old_join[PICCO_NEWS_MAX_ARTICLES];
    uint32_t old_pos[PICCO_NEWS_MAX_ARTICLES];
    uint32_t cand_hash[PICCO_NEWS_MAX_ARTICLES];
    uint32_t cand_len[PICCO_NEWS_MAX_ARTICLES];
    uint8_t cand_join[PICCO_NEWS_MAX_ARTICLES];
    uint32_t new_len[PICCO_NEWS_MAX_ARTICLES];
    uint8_t new_join[PICCO_NEWS_MAX_ARTICLES];
    uint32_t done[PICCO_NEWS_MAX_ARTICLES];
} picco_news_roll_scratch_t;

static inline int picco_news_merge_roll_append_scratch(
    char *out, size_t cap, const char *old_text, const char *new_text,
    int max_articles, int *dropped_front, int *new_included,
    picco_news_roll_scratch_t *scratch)
{
    if (dropped_front) *dropped_front = 0;
    if (new_included) *new_included = 0;
    if (!out || cap < 2 || max_articles <= 0 || !scratch) return 0;
    out[0] = '\0';
    if (max_articles > PICCO_NEWS_MAX_ARTICLES)
        max_articles = PICCO_NEWS_MAX_ARTICLES;
    /* Old headline hashes + lengths, last PICCO_NEWS_MAX_ARTICLES
     * kept, deduped old-vs-old: a raw-adopted or SD-loaded archive
     * carrying repeats kept them through every roll top-up (only
     * new-vs-old was deduped), against the no-repeats rule. First
     * copy wins; old_pos records its raw index so the write phase
     * emits that copy, not an earlier repeat of a kept headline
     * whose first copy already fell out of the window. */
    uint32_t *old_hash = scratch->old_hash;
    uint32_t *old_len = scratch->old_len;
    uint8_t *old_join = scratch->old_join; /* joiner len 2 or 6 */
    uint32_t *old_pos = scratch->old_pos;
    int no = 0, old_total = 0;
    if (old_text) {
        const char *cur = old_text;
        picco_news_span_t span;
        while (picco_news__next_span(&cur, &span)) {
            int pos = old_total++;
            if (picco_news__hash_in(old_hash, no, span.head_hash))
                continue;
            if (no == PICCO_NEWS_MAX_ARTICLES) {
                /* Keep the LAST window of hashes/lengths whole: dropping
                 * in chunks left the window short of keep_old
                 * for oversized raw archives, so the byte-cap
                 * math undercounted and kept articles failed to
                 * write. Shift by one (n is small). */
                for (int i = 1; i < no; i++) {
                    old_hash[i - 1] = old_hash[i];
                    old_len[i - 1] = old_len[i];
                    old_join[i - 1] = old_join[i];
                    old_pos[i - 1] = old_pos[i];
                }
                no--;
            }
            old_hash[no] = span.head_hash;
            old_len[no] = span.len > 0xffffffffu ? 0xffffffffu
                                                 : (uint32_t)span.len;
            size_t jl = 0;
            picco_news__joiner(&span, &jl);
            old_join[no] = (uint8_t)jl;
            old_pos[no] = (uint32_t)pos;
            no++;
        }
    }
    /* New candidates (deduped vs themselves). Dedupe vs old must
     * only count old articles that will be KEPT: at the cap, a
     * repeat of a front article about to drop was deduped away
     * and the old copy dropped -- article lost entirely. Iterate
     * keep_old/nk (incl. byte cap) to a fixed point. */
    uint32_t *cand_hash = scratch->cand_hash;
    uint32_t *cand_len = scratch->cand_len;
    uint8_t *cand_join = scratch->cand_join; /* joiner len 2 or 6 */
    int nc = 0;
    if (new_text) {
        const char *cur = new_text;
        picco_news_span_t span;
        while (nc < max_articles && picco_news__next_span(&cur, &span)) {
            if (picco_news__hash_in(cand_hash, nc, span.head_hash))
                continue;
            cand_hash[nc] = span.head_hash;
            cand_len[nc] = span.len > 0xffffffffu ? 0xffffffffu
                                                  : (uint32_t)span.len;
            size_t jl = 0;
            picco_news__joiner(&span, &jl);
            cand_join[nc] = (uint8_t)jl;
            nc++;
        }
    }
    uint32_t *new_len = scratch->new_len;
    uint8_t *new_join = scratch->new_join; /* joiner len 2 or 6 */
    int nk = 0;
    int keep_old = no < max_articles ? no : max_articles;
    for (;;) {
        nk = 0;
        int from = no - keep_old;
        if (from < 0) from = 0;
        for (int i = 0; i < nc; i++) {
            if (picco_news__hash_in(old_hash + from, no - from,
                                    cand_hash[i]))
                continue;
            new_len[nk] = cand_len[i];
            new_join[nk] = cand_join[i];
            nk++;
        }
        int keep2 = max_articles - nk;
        if (keep2 > no) keep2 = no;
        if (keep2 < 0) keep2 = 0;
        if (keep2 > keep_old) keep2 = keep_old;
        /* Byte cap: drop more front articles before dropping new.
         * Joiner-aware: a bullet-first article joins with a 6-byte
         * divider, not the 2-byte blank line; assuming 2 kept one
         * front article too many, the write then ran out of room
         * mid-batch and a new article was silently skipped for a
         * smaller later one. */
        for (;;) {
            size_t bytes = 0;
            int count = 0;
            int f2 = no - keep2;
            if (f2 < 0) f2 = 0;
            for (int i = f2; i < no; i++) {
                bytes += old_len[i] + (count ? old_join[i] : 0);
                count++;
            }
            for (int i = 0; i < nk; i++) {
                bytes += new_len[i] + (count ? new_join[i] : 0);
                count++;
            }
            if (bytes + 1 <= cap || keep2 == 0) break;
            keep2--;
        }
        if (keep2 == keep_old) break;
        keep_old = keep2;
    }
    size_t used = 0;
    int wrote_old = 0;
    if (old_text && keep_old > 0) {
        const char *cur = old_text;
        picco_news_span_t span;
        int from = no - keep_old;
        if (from < 0) from = 0;
        int pos = 0;
        while (picco_news__next_span(&cur, &span)) {
            int at = pos++;
            if (wrote_old >= keep_old) break;
            /* Only the recorded first copy of a kept headline. */
            bool kept = false;
            for (int i = from; i < no; i++)
                if (old_pos[i] == (uint32_t)at) { kept = true; break; }
            if (!kept) continue;
            if (picco_news__write_one(out, cap, &used, &span))
                wrote_old++;
        }
    }
    int wrote_new = 0;
    if (new_text) {
        uint32_t *done = scratch->done;
        int ndone = 0;
        const char *cur = new_text;
        picco_news_span_t span;
        while (wrote_new < nk &&
               picco_news__next_span(&cur, &span)) {
            int from = no - keep_old;
            if (from < 0) from = 0;
            if (picco_news__hash_in(old_hash + from, no - from,
                                    span.head_hash))
                continue;
            if (picco_news__hash_in(done, ndone, span.head_hash))
                continue;
            if (!picco_news__write_one(out, cap, &used, &span))
                continue;
            done[ndone++] = span.head_hash;
            wrote_new++;
        }
    }
    if (dropped_front)
        *dropped_front = old_total - wrote_old > 0
                             ? old_total - wrote_old : 0;
    if (new_included) *new_included = wrote_new;
    return wrote_old + wrote_new;
}

/* Host-test convenience wrapper. Device code must call the
 * _scratch variant with PSRAM scratch, never this: the scratch
 * struct here is ~6.2 KB of caller stack. */
static inline int picco_news_merge_roll_append(
    char *out, size_t cap, const char *old_text, const char *new_text,
    int max_articles, int *dropped_front, int *new_included)
{
    picco_news_roll_scratch_t scratch;
    return picco_news_merge_roll_append_scratch(
        out, cap, old_text, new_text, max_articles, dropped_front,
        new_included, &scratch);
}



/* ---- Two-lane read state (Harry: RSS read/not-read format,
 * Dash News content) ---- Read articles are tracked by headline
 * hash (same identity merge dedupe uses), in read order. */
#define PICCO_NEWS_READ_KEEP 25   /* read lane auto-trim (Harry) */

static inline int picco_news_article_hashes(const char *text,
                                            uint32_t *hashes, int max)
{
    if (!text || !hashes || max <= 0) return 0;
    const char *cur = text;
    picco_news_span_t span;
    int n = 0;
    while (n < max && picco_news__next_span(&cur, &span))
        hashes[n++] = span.head_hash;
    return n;
}

static inline bool picco_news_hash_is_read(const uint32_t *read_hashes, int n,
                                      uint32_t hash)
{
    return picco_news__hash_in(read_hashes, n, hash);
}

/* Order-sensitive fingerprint of the read-hash list, for cache
 * keys: the list caps at 128 with shift+append, so its count
 * stops changing once Harry has read 128 articles and a
 * count-keyed unread badge went stale. FNV-1a over count+hashes. */
static inline uint32_t picco_news_read_fingerprint(
    const uint32_t *read_hashes, int n)
{
    uint32_t h = 2166136261u;
    uint32_t count = n > 0 ? (uint32_t)n : 0;
    for (int k = 0; k < 4; k++) {
        h ^= (count >> (k * 8)) & 0xFFu;
        h *= 16777619u;
    }
    if (!read_hashes) return h;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 4; k++) {
            h ^= (read_hashes[i] >> (k * 8)) & 0xFFu;
            h *= 16777619u;
        }
    return h;
}

/* Read articles actually present in the archive. Trim and
 * delete-all retain read hashes (so a repeated headline purges
 * on the next merge instead of landing unread again), so the
 * retained-hash count alone no longer says anything is
 * deletable; this present count does. */
static inline int picco_news_present_read_count(
    const uint32_t *archive_hashes, int narchive,
    const uint32_t *read_hashes, int nread)
{
    if (!archive_hashes || !read_hashes) return 0;
    int present = 0;
    for (int i = 0; i < narchive; i++)
        if (picco_news__hash_in(read_hashes, nread, archive_hashes[i]))
            present++;
    return present;
}

/* Unread articles in the archive (badge + finish line). */
static inline int picco_news_unread_count(const char *text,
                                          const uint32_t *read_hashes,
                                          int nread)
{
    if (!text) return 0;
    const char *cur = text;
    picco_news_span_t span;
    int unread = 0;
    while (picco_news__next_span(&cur, &span))
        if (!picco_news__hash_in(read_hashes, nread, span.head_hash))
            unread++;
    return unread;
}

/* First unread article index, or -1 when all read / none. */
static inline int picco_news_first_unread(const char *text,
                                          const uint32_t *read_hashes,
                                          int nread)
{
    if (!text) return -1;
    const char *cur = text;
    picco_news_span_t span;
    int idx = 0;
    while (picco_news__next_span(&cur, &span)) {
        if (!picco_news__hash_in(read_hashes, nread, span.head_hash))
            return idx;
        idx++;
    }
    return -1;
}

/* Headline hash of article idx / index of a headline hash, for
 * anchoring the reading page across a background prepend merge.
 * Shifting by first_included is wrong when the merge runs more
 * than once over the same batch (streaming prefix merges, then
 * the settled merge): already-merged articles count again and
 * the article on screen drifts down the archive each time. */
static inline bool picco_news_head_hash_at(const char *text, int idx,
                                           uint32_t *out)
{
    if (!text || !out || idx < 0) return false;
    const char *cur = text;
    picco_news_span_t span;
    int i = 0;
    while (picco_news__next_span(&cur, &span)) {
        if (i++ == idx) { *out = span.head_hash; return true; }
    }
    return false;
}

static inline int picco_news_index_of_head_hash(const char *text,
                                                uint32_t hash)
{
    if (!text || !hash) return -1;
    const char *cur = text;
    picco_news_span_t span;
    int idx = 0;
    while (picco_news__next_span(&cur, &span)) {
        if (span.head_hash == hash) return idx;
        idx++;
    }
    return -1;
}

/* Rewrite the archive without the dropped headline hashes
 * (Delete-all-read, read-lane trim). Order preserved; returns
 * articles kept. out must not alias text. */
static inline int picco_news_drop_articles(char *out, size_t cap,
                                           const char *text,
                                           const uint32_t *drop, int ndrop)
{
    if (!out || cap < 2) return 0;
    out[0] = '\0';
    if (!text) return 0;
    const char *cur = text;
    picco_news_span_t span;
    size_t used = 0;
    int kept = 0;
    while (picco_news__next_span(&cur, &span)) {
        if (picco_news__hash_in(drop, ndrop, span.head_hash)) continue;
        if (picco_news__write_one(out, cap, &used, &span)) kept++;
    }
    return kept;
}

/* Purge already-read articles from the archive (Harry
 * 2026-12-27: "Remove those i already read / Im not reading
 * something twice"). Applied on batch merge and on Dash News
 * open, fresh news only. The caller RETAINS the read hashes:
 * they are the dedupe protection that keeps a read headline a
 * later batch repeats from landing again (the merge adds it,
 * this purge drops it before it is shown). Unread articles,
 * including the one on screen not yet marked read, keep their
 * order. Returns articles kept; out must not alias text. */
static inline int picco_news_purge_read(char *out, size_t cap,
                                        const char *text,
                                        const uint32_t *read_hashes,
                                        int nread)
{
    return picco_news_drop_articles(out, cap, text, read_hashes,
                                    nread);
}

/* Incoming batch without already-read repeats, applied BEFORE
 * the merge (2026-12-29): merging first counted read repeats
 * in added/first_included, so a batch netting zero kept-new
 * cleared the zero-added backoff and stamped the archive
 * fresh -- automatic paths re-prompted dash every tick landing
 * nothing -- and the repeats evicted oldest unread tail
 * articles at the cap before the post-merge purge removed
 * them. Filtered first, merge counts are net kept-new.
 *
 * Output capacity for the filter: strlen(batch)+1 is NOT
 * enough. The rewrite joins bullet-first articles with the
 * 6-byte divider joiner ("\n\n---\n") where an unstamped
 * batch separated them with a 2-byte blank line, growing the
 * text by up to 4 bytes per article -- sized at strlen+1 the
 * last article silently dropped (10-article bullet-first
 * batch kept 9; reachable when the clock was unset at fetch
 * so no date stamp padded the batch). +4 per article covers
 * the worst joiner growth. */
static inline size_t picco_news_batch_filtered_cap(
    const char *batch)
{
    if (!batch) return 1;
    return strlen(batch) + 1 +
           4 * (size_t)picco_news_article_count(batch);
}

static inline int picco_news_batch_without_read(
    char *out, size_t cap, const char *batch,
    const uint32_t *read_hashes, int nread)
{
    return picco_news_drop_articles(out, cap, batch, read_hashes,
                                    nread);
}

/* Genuinely-new articles a merge landed: distinct incoming
 * headline hashes present in the final archive that were not
 * in the pre-merge archive. A dup-of-unread batch counts zero
 * here even though merge first_included/added counted the
 * repeats -- jump-to-#1, fresh epoch stamp, "Newest" toast and
 * backoff clearing must all key on this, not on repeats. */
static inline int picco_news_genuinely_new(
    const uint32_t *incoming, int nincoming,
    const uint32_t *final_hashes, int nfinal,
    const uint32_t *pre_hashes, int npre)
{
    if (!incoming || !final_hashes) return 0;
    int landed = 0;
    for (int i = 0; i < nincoming; i++) {
        if (picco_news__hash_in(incoming, i, incoming[i]))
            continue;   /* distinct incoming only */
        if (picco_news__hash_in(pre_hashes, npre, incoming[i]))
            continue;
        if (picco_news__hash_in(final_hashes, nfinal, incoming[i]))
            landed++;
    }
    return landed;
}

/* Zero-landed backoff arming after a merge: arm only when
 * nothing genuinely new landed AND this is not the settle
 * re-merge of a batch whose streaming prefix already landed
 * articles (stream_merged > 0) -- that prefix cleared the
 * backoff and the settle dup-count must not re-arm it. */
static inline bool picco_news_should_arm_zero_backoff(
    int genuinely_new, int stream_merged)
{
    return genuinely_new <= 0 && stream_merged <= 0;
}



/* ---- Topic filter chips (Harry): Canada / World / Manga on the
 * unread lane. Classification trusts the SUGGESTIONS categories
 * first (dash labels every article: first 4 are categories), then
 * keywords in headline+bullets. World is the rest (world, tech,
 * stocks, science...), so every article lands in exactly one
 * lane and no chip can hide an article from All. ---- */
#define PICCO_NEWS_TOPIC_ALL 0
#define PICCO_NEWS_TOPIC_CANADA 1
#define PICCO_NEWS_TOPIC_WORLD 2
#define PICCO_NEWS_TOPIC_MANGA 3

/* Keyword match at exactly offset i (boundaries + case fold). */
static inline bool picco_news__word_at(const char *text, size_t len,
                                       const char *word, size_t wl,
                                       size_t i)
{
    /* Word boundaries: "bc" must not match inside a word,
     * "canada" inside "Canadian" is fine (suffix letters). */
    if (i > 0) {
        unsigned char b = (unsigned char)text[i - 1];
        if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') ||
            (b >= '0' && b <= '9'))
            return false;
    }
    /* Short keywords also need a right boundary: "bc" must
     * not prefix-match BCE/bcd (longer keywords keep suffix
     * matching, e.g. "canada" in "Canadian"). */
    if (wl <= 2 && i + wl < len) {
        unsigned char b = (unsigned char)text[i + wl];
        if ((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') ||
            (b >= '0' && b <= '9'))
            return false;
    }
    for (size_t k = 0; k < wl; k++) {
        char a = text[i + k], b = word[k];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

static inline bool picco_news__word_in(const char *text, size_t len,
                                       const char *word)
{
    size_t wl = 0;
    while (word[wl]) wl++;
    if (!wl || wl > len) return false;
    for (size_t i = 0; i + wl <= len; i++)
        if (picco_news__word_at(text, len, word, wl, i)) return true;
    return false;
}

/* The alphabetic word ending just before offset i (spaces
 * skipped), case-folded compare with `word`. */
static inline bool picco_news__prev_word_is(const char *text, size_t i,
                                            const char *word)
{
    while (i > 0 && text[i - 1] == ' ') i--;
    size_t end = i;
    while (i > 0) {
        unsigned char b = (unsigned char)text[i - 1];
        if (!((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z')))
            break;
        i--;
    }
    size_t wl = 0;
    while (word[wl]) wl++;
    if (end - i != wl) return false;
    for (size_t k = 0; k < wl; k++) {
        char a = text[i + k];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (a != word[k]) return false;
    }
    return true;
}

/* Topic keyword match with phrase guards: plain word_in laned
 * "400 BC" (era) Canada, "goes berserk" and "one piece of
 * evidence" Manga, and "Victoria Beckham" Canada, hiding those
 * articles from the World chip. Each guarded keyword still
 * matches its real sense (BC ferry, Berserk chapter, One Piece
 * with capital P, Victoria council). */
static inline bool picco_news__kw_in(const char *text, size_t len,
                                     const char *word)
{
    size_t wl = 0;
    while (word[wl]) wl++;
    if (!wl || wl > len) return false;
    bool is_bc = (wl == 2 && word[0] == 'b' && word[1] == 'c') ||
                 (wl == 3 && word[0] == 'b' && word[1] == '.' &&
                  word[2] == 'c');
    bool is_berserk = wl == 7 && word[0] == 'b' && word[1] == 'e';
    bool is_one_piece = wl == 9 && word[0] == 'o' && word[3] == ' ';
    bool is_victoria = wl == 8 && word[0] == 'v' && word[1] == 'i';
    bool is_manga = wl == 5 && word[0] == 'm' && word[1] == 'a';
    bool is_yukon = wl == 5 && word[0] == 'y' && word[1] == 'u';
    /* Regina King/Hall are people, not the Saskatchewan
     * capital; a Newfoundland dog is the breed, not the
     * province (same trap "labrador" was omitted for). */
    bool is_regina = wl == 6 && word[0] == 'r' && word[1] == 'e';
    bool is_newfoundland = wl == 12 && word[0] == 'n' &&
                           word[1] == 'e';
    /* Same-name foreign places: Richmond VA, Surrey England,
     * Victoria Australia, Langley (CIA), Halifax England and
     * Ontario California laned Canada. */
    bool is_place = is_victoria ||
        (wl == 8 && word[0] == 'r' && word[1] == 'i') ||  /* richmond */
        (wl == 6 && word[0] == 's' && word[1] == 'u') ||  /* surrey */
        (wl == 7 && word[0] == 'l' && word[1] == 'a') ||  /* langley */
        (wl == 7 && word[0] == 'h' && word[1] == 'a') ||  /* halifax */
        (wl == 7 && word[0] == 'o' && word[1] == 'n');    /* ontario */
    if (!is_bc && !is_berserk && !is_one_piece && !is_place &&
        !is_manga && !is_yukon && !is_regina && !is_newfoundland)
        return picco_news__word_in(text, len, word);
    for (size_t i = 0; i + wl <= len; i++) {
        if (!picco_news__word_at(text, len, word, wl, i)) continue;
        if (is_one_piece && text[i + 4] != 'P')
            continue;   /* lowercase "piece" is the ordinary phrase */
        if (is_berserk &&
            (picco_news__prev_word_is(text, i, "go") ||
             picco_news__prev_word_is(text, i, "goes") ||
             picco_news__prev_word_is(text, i, "went") ||
             picco_news__prev_word_is(text, i, "gone") ||
             picco_news__prev_word_is(text, i, "going")))
            continue;   /* the verb, not the manga */
        /* Suffix lookalikes: "Victorian" is the era, not the
         * city; "Mangaluru" is a port city, not manga (mangas
         * and mangaka still match). */
        if ((is_victoria || is_manga) && i + wl < len &&
            (text[i + wl] == (is_victoria ? 'n' : 'l') ||
             text[i + wl] == (is_victoria ? 'N' : 'L')))
            continue;
        if (is_yukon && picco_news__prev_word_is(text, i, "gmc"))
            continue;   /* the SUV, not the territory */
        if (is_regina || is_newfoundland) {
            if (is_regina &&
                picco_news__prev_word_is(text, i, "queen"))
                continue;
            static const char *const regina_next[] = {
                "king", "hall", "spektor", "george",
            };
            static const char *const breed_next[] = {
                "dog", "puppy", "puppies",
            };
            const char *const *nexts = is_regina ? regina_next
                                                 : breed_next;
            size_t nnext = is_regina
                ? sizeof(regina_next) / sizeof(regina_next[0])
                : sizeof(breed_next) / sizeof(breed_next[0]);
            size_t j = i + wl;
            while (j < len && text[j] == ' ') j++;
            bool lookalike = false;
            for (size_t f = 0; f < nnext; f++) {
                size_t fl = 0;
                while (nexts[f][fl]) fl++;
                if (j + fl <= len &&
                    picco_news__word_at(text, len, nexts[f], fl, j))
                    lookalike = true;
            }
            if (lookalike) continue;
        }
        if (is_victoria) {
            if (picco_news__prev_word_is(text, i, "queen")) continue;
            size_t j = i + wl;
            while (j < len && text[j] == ' ') j++;
            if (j + 7 <= len &&
                picco_news__word_at(text, len, "beckham", 7, j))
                continue;
        }
        if (is_place) {
            /* Foreign qualifier right after the place, with an
             * optional comma / "in": "Richmond, Virginia",
             * "Surrey in England". A later local occurrence in
             * the same article still counts. */
            static const char *const foreign[] = {
                "virginia", "england", "australia", "texas",
                "california", "kentucky", "indiana", "london",
            };
            size_t j = i + wl;
            while (j < len && (text[j] == ' ' || text[j] == ',')) j++;
            if (j + 2 <= len &&
                picco_news__word_at(text, len, "in", 2, j)) {
                j += 2;
                while (j < len && text[j] == ' ') j++;
            }
            bool foreign_q = false;
            for (size_t f = 0; f < sizeof(foreign) / sizeof(foreign[0]); f++) {
                size_t fl = 0;
                while (foreign[f][fl]) fl++;
                if (j + fl <= len &&
                    picco_news__word_at(text, len, foreign[f], fl, j))
                    foreign_q = true;
            }
            if (foreign_q) continue;
            /* "CIA headquarters in Langley": agency named just
             * before the place. */
            if (wl == 7 && word[0] == 'l') {
                size_t lo = i > 48 ? i - 48 : 0;
                bool cia = false;
                for (size_t k = lo; k + 3 <= i; k++)
                    if (picco_news__word_at(text, len, "cia", 3, k))
                        cia = true;
                if (cia) continue;
            }
        }
        if (is_bc) {
            /* Era: a number right before BC ("400 BC", "44 B.C."),
             * unless it reads as a year + province noun ("2026 BC
             * budget": 4-digit year, word follows). */
            size_t j = i;
            while (j > 0 && text[j - 1] == ' ') j--;
            if (j > 0 && text[j - 1] >= '0' && text[j - 1] <= '9') {
                long num = 0;
                size_t s = j;
                while (s > 0 && text[s - 1] >= '0' &&
                       text[s - 1] <= '9')
                    s--;
                for (size_t k = s; k < j; k++)
                    num = num * 10 + (text[k] - '0');
                size_t a = i + wl;
                if (a < len && text[a] == '.') a++;   /* B.C. */
                while (a < len && text[a] == ' ') a++;
                bool word_follows = a < len &&
                    ((text[a] >= 'a' && text[a] <= 'z') ||
                     (text[a] >= 'A' && text[a] <= 'Z'));
                if (num < 1800 || !word_follows) continue;
            }
        }
        return true;
    }
    return false;
}

static inline int picco_news__topic_of_span(const picco_news_span_t *span)
{
    static const char *const manga_kw[] = {
        "manga", "anime", "shonen", "shueisha", "webtoon", "manhwa",
        "crunchyroll", "jump festa", "one piece", "naruto",
        "jujutsu kaisen", "kagurabachi", "sakamoto days",
        "dragon ball", "my hero academia", "demon slayer",
        "chainsaw man", "spy x family", "berserk",
        /* Bare "vinland" laned Norse/Newfoundland history
         * news Manga; the manga is Vinland Saga. */
        "vinland saga", "attack on titan",
    };
    static const char *const canada_kw[] = {
        "canada", "canadian", "vancouver", "richmond", "toronto",
        "ottawa", "alberta", "quebec", "ontario", "manitoba",
        "saskatchewan", "yukon", "nunavut", "nova scotia",
        "new brunswick", "carney", "loonie", "british columbia",
        "bc", "b.c", "calgary", "edmonton", "winnipeg", "montreal",
        /* Accented spellings (UTF-8 é/É): word_in folds ASCII
         * case only, so both accent cases are listed. */
        "montr\xc3\xa9" "al", "montr\xc3\x89" "al",
        "qu\xc3\xa9" "bec", "qu\xc3\x89" "bec",
        "halifax", "victoria", "kelowna", "surrey", "burnaby",
        "coquitlam", "langley", "abbotsford", "nanaimo", "kamloops",
        /* Atlantic/territory/prairie capitals were missing, so
         * their local news laned World whenever SUGGESTIONS
         * carried no Canada token. ("labrador"/"st. john"
         * omitted: dog breed / same-name foreign places.) */
        "newfoundland", "prince edward island", "charlottetown",
        "fredericton", "moncton", "saint john", "regina",
        "saskatoon", "yellowknife", "whitehorse", "iqaluit",
        "northwest territories",
    };
    /* SUGGESTIONS categories first: scan its first 4 tokens only,
     * the related topics after them would pollute the lane. */
    const char *body_end = span->start + span->len;
    const char *scan_end = body_end;
    for (const char *r = span->start; r < body_end; r++) {
        if (r != span->start && r[-1] != '\n') continue;
        const char *nl = r;
        while (nl < body_end && *nl != '\n') nl++;
        if (!picco_news__marker_line(r, (size_t)(nl - r),
                                     "SUGGESTIONS", 11, true))
            continue;
        scan_end = r;   /* keywords: headline+bullets only */
        const char *colon = r;
        while (colon < nl && *colon != ':') colon++;
        const char *tok = colon < nl ? colon + 1 : nl;
        char sep = picco_news_sugg_separator(tok, (size_t)(nl - tok));
        int seen = 0;
        bool canada = false, world = false;
        while (tok < nl && seen < 4) {
            const char *bar = tok;
            while (bar < nl && *bar != sep) bar++;
            size_t tl = (size_t)(bar - tok);
            /* Empty/blank tokens (leading or doubled separators)
             * are not topics: the UI tile split skips them, so
             * they must not eat a first-4 slot here either. */
            bool blank = true;
            for (size_t i = 0; i < tl; i++)
                if (tok[i] != ' ' && tok[i] != '\t' && tok[i] != '\r')
                    blank = false;
            if (blank) {
                tok = bar < nl ? bar + 1 : nl;
                continue;
            }
            for (size_t i = 0; i < sizeof(manga_kw) / sizeof(manga_kw[0]); i++)
                if (picco_news__kw_in(tok, tl, manga_kw[i]))
                    return PICCO_NEWS_TOPIC_MANGA;
            for (size_t i = 0; i < sizeof(canada_kw) / sizeof(canada_kw[0]); i++)
                if (picco_news__kw_in(tok, tl, canada_kw[i]))
                    canada = true;
            if (picco_news__word_in(tok, tl, "world")) world = true;
            seen++;
            tok = bar < nl ? bar + 1 : nl;
        }
        if (canada) return PICCO_NEWS_TOPIC_CANADA;
        if (world) return PICCO_NEWS_TOPIC_WORLD;
        break;
    }
    size_t blen = (size_t)(scan_end - span->start);
    for (size_t i = 0; i < sizeof(manga_kw) / sizeof(manga_kw[0]); i++)
        if (picco_news__kw_in(span->start, blen, manga_kw[i]))
            return PICCO_NEWS_TOPIC_MANGA;
    for (size_t i = 0; i < sizeof(canada_kw) / sizeof(canada_kw[0]); i++)
        if (picco_news__kw_in(span->start, blen, canada_kw[i]))
            return PICCO_NEWS_TOPIC_CANADA;
    return PICCO_NEWS_TOPIC_WORLD;
}

/* Topic of article idx (PICCO_NEWS_TOPIC_*), WORLD when absent. */
static inline int picco_news_topic_at(const char *text, int idx)
{
    if (!text || idx < 0) return PICCO_NEWS_TOPIC_WORLD;
    const char *cur = text;
    picco_news_span_t span;
    int i = 0;
    while (picco_news__next_span(&cur, &span)) {
        if (i++ == idx) return picco_news__topic_of_span(&span);
    }
    return PICCO_NEWS_TOPIC_WORLD;
}

/* First unread article after after_idx matching the topic filter
 * (ALL matches everything), or -1. Drives the 2-minute mode's
 * top-5-unread sequence without capturing indices that a
 * background prepend would shift. */
static inline int picco_news_next_unread_topic(
    const char *text, const uint32_t *read_hashes, int nread,
    int after_idx, int topic)
{
    if (!text) return -1;
    const char *cur = text;
    picco_news_span_t span;
    int idx = 0;
    while (picco_news__next_span(&cur, &span)) {
        if (idx > after_idx &&
            !picco_news__hash_in(read_hashes, nread, span.head_hash) &&
            (topic == PICCO_NEWS_TOPIC_ALL ||
             picco_news__topic_of_span(&span) == topic))
            return idx;
        idx++;
    }
    return -1;
}

/* Headline of article idx into out (lane rows). False if absent. */
static inline bool picco_news_headline_at(const char *text, int idx,
                                          char *out, size_t cap)
{
    if (!text || !out || cap < 2 || idx < 0) return false;
    out[0] = '\0';
    const char *cur = text;
    picco_news_span_t span;
    int i = 0;
    while (picco_news__next_span(&cur, &span)) {
        if (i++ != idx) continue;
        const char *src = span.start;
        const char *end = span.start + span.len;
        size_t len = 0;
        /* Skip a leading Date: line (not the headline), matching
         * the article render; lane rows showed the date instead. */
        for (;;) {
            len = 0;
            while (src + len < end && src[len] != '\n') len++;
            while (len && src[len - 1] == '\r') len--;
            char dv[32];
            if (!picco_news_date_value(src, len, dv, sizeof(dv)) ||
                src + len >= end)
                break;
            while (src < end && *src != '\n') src++;
            if (src < end) src++;   /* past the newline */
        }
        while (len && (src[0] == ' ' || src[0] == '\t' || src[0] == '#')) {
            src++; len--;
        }
        /* Bullet-form headline: lane row is the text, no glyph. */
        {
            size_t bp = picco_news_bullet_prefix(src, len);
            if (bp) { src += bp; len -= bp; }
        }
        size_t e = picco_news__enum_prefix(src, len);
        src += e; len -= e;
        while (len && (src[len - 1] == ' ' || src[len - 1] == '\t')) len--;
        /* "**Foo**:" / "**Foo** :" lane row: drop the ** (and
         * blanks), keep the colon, so the row matches the
         * "**Foo:**" / plain identity. */
        size_t skip_lo = (size_t)-1, skip_hi = 0;
        bool bold_colon = picco_news__bold_colon_skip(
            src, 0, len, &skip_lo, &skip_hi);
        if (len >= 2 && src[0] == '*' && src[1] == '*') {
            src += 2; len -= 2;
            if (bold_colon) { skip_lo -= 2; skip_hi -= 2; }
        }
        if (!bold_colon && len >= 2 && src[len - 2] == '*' &&
            src[len - 1] == '*')
            len -= 2;
        size_t full = len;
        if (len >= cap) len = cap - 1;
        /* Whole UTF-8 at the cap: a split sequence is a tofu row.
         * The slice is not NUL-terminated, so walk back here. */
        {
            size_t k = len;
            int cont = 0;
            while (k > 0 && cont < 3 &&
                   ((unsigned char)src[k - 1] & 0xC0) == 0x80) {
                k--; cont++;
            }
            if (k > 0) {
                unsigned char lead = (unsigned char)src[k - 1];
                size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                            : lead >= 0xC0 ? 2 : 1;
                if (want > 1 && (k - 1) + want > len) len = k - 1;
            }
        }
        size_t w = 0;
        for (size_t k = 0; k < len; k++) {
            if (k >= skip_lo && k < skip_hi && k < full) continue;
            out[w++] = src[k];
        }
        out[w] = '\0';
        return w > 0;
    }
    return false;
}

/* Date value of article idx ("Sat Dec 19"), from its Date: line
 * (first line, or the line right after the headline). */
static inline bool picco_news_date_at(const char *text, int idx,
                                      char *out, size_t cap)
{
    if (!text || !out || cap < 8 || idx < 0) return false;
    out[0] = '\0';
    const char *cur = text;
    picco_news_span_t span;
    int i = 0;
    while (picco_news__next_span(&cur, &span)) {
        if (i++ != idx) continue;
        const char *p = span.start;
        const char *end = span.start + span.len;
        for (int line_no = 0; line_no < 2 && p < end;) {
            const char *nl = p;
            while (nl < end && *nl != '\n') nl++;
            if (picco_news_date_value(p, (size_t)(nl - p), out, cap))
                return true;
            /* Loose list: a blank after the headline pushes the
             * Date: line to line 3; blanks don't count. */
            if (!picco_news_blank_line(p, (size_t)(nl - p))) line_no++;
            p = nl < end ? nl + 1 : nl;
        }
        return false;
    }
    return false;
}

/* Stamp every article that lacks a Date: line with `date`
 * (inserted right after its headline); articles dash already
 * dated keep theirs, so re-stamping an archive never re-dates
 * old articles. Intro blocks drop, the OPTIONS tail is kept.
 * Returns articles written, 0 when text holds no articles, -1
 * when cap cannot hold every article whole (out holds a valid
 * prefix; callers that must not lose articles fall back to the
 * unstamped text). out must not alias text. */
static inline int picco_news_stamp_dates(char *out, size_t cap,
                                         const char *text,
                                         const char *date)
{
    if (!out || cap < 2) return 0;
    out[0] = '\0';
    if (!text || !date || !date[0]) return 0;
    size_t dlen = 0;
    while (date[dlen]) dlen++;
    if (dlen > 24) return 0;
    size_t used = 0;
    int wrote = 0;
    bool overflow = false;
    const char *cur = text;
    picco_news_span_t span;
    while (picco_news__next_span(&cur, &span)) {
        /* Already dated? (Date: as line 1 or right after headline) */
        bool dated = false;
        const char *p = span.start;
        const char *end = span.start + span.len;
        size_t head_len = 0;
        for (int line_no = 0; line_no < 2 && p < end;) {
            const char *nl = p;
            while (nl < end && *nl != '\n') nl++;
            if (line_no == 0 && p == span.start)
                head_len = (size_t)(nl - span.start);
            char dv[32];
            if (picco_news_date_value(p, (size_t)(nl - p), dv,
                                      sizeof(dv)))
                dated = true;
            if (!picco_news_blank_line(p, (size_t)(nl - p))) line_no++;
            p = nl < end ? nl + 1 : nl;
        }
        size_t add = dated ? 0 : dlen + 7;   /* "\nDate: " + date */
        size_t joiner_len = 0;
        const char *joiner = used ? picco_news__joiner(&span, &joiner_len)
                                  : "";
        if (used + joiner_len + span.len + add + 1 > cap) {
            overflow = true;
            continue;   /* a smaller later article may still fit */
        }
        for (size_t k = 0; k < joiner_len; k++) out[used++] = joiner[k];
        if (dated) {
            for (size_t k = 0; k < span.len; k++)
                out[used++] = span.start[k];
        } else {
            for (size_t k = 0; k < head_len; k++)
                out[used++] = span.start[k];
            const char *tag = "\nDate: ";
            for (int k = 0; k < 7; k++) out[used++] = tag[k];
            for (size_t k = 0; k < dlen; k++) out[used++] = date[k];
            for (size_t k = head_len; k < span.len; k++)
                out[used++] = span.start[k];
        }
        out[used] = '\0';
        wrote++;
    }
    if (!wrote) return 0;
    /* Keep the OPTIONS tail (raw-adopted batches carry it). */
    for (const char *r = text; *r; r++) {
        if (r != text && r[-1] != '\n') continue;
        const char *nl = r;
        while (*nl && *nl != '\n') nl++;
        if (!picco_news__marker_line(r, (size_t)(nl - r), "OPTIONS", 7, false))
            continue;
        size_t tlen = strlen(r);
        while (tlen && (r[tlen - 1] == '\n' || r[tlen - 1] == '\r' ||
                        r[tlen - 1] == ' '))
            tlen--;
        if (used + 2 + tlen + 1 <= cap) {
            out[used++] = '\n';
            out[used++] = '\n';
            for (size_t k = 0; k < tlen; k++) out[used++] = r[k];
            out[used] = '\0';
        } else {
            overflow = true;
        }
        break;
    }
    return overflow ? -1 : wrote;
}

#ifdef __cplusplus
}
#endif
