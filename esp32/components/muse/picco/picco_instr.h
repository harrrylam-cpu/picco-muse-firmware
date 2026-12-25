/*
 * BOOX Picco instrumentation (boss pass bar 2026-12-25): sleep/wake
 * drain log + heap watermarks + retained-cache budgets. Pure logic
 * here (host-tested); SD persistence in picco_instr.c.
 *
 * Drain honesty rules: a %/day verdict only from a >=6h interval
 * with a trusted clock at both ends. Shorter or untrusted intervals
 * are raw numbers only -- the instrument refuses to lie.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Retained-cache budgets (PSRAM). Every retained cache gets a hard
 * byte cap + eviction; the total stays under the 512K ceiling so a
 * page render (<=128K transient incl. the 48K bw1 bitmap) always
 * has headroom. */
#define PICCO_CACHE_TOTAL_CAP   (512u * 1024u)
/* Margin policy (boss 2026-12-25): retained peak target <=500,000,
 * hard ceiling 524,288. Census peak was 520,224; extras bear cuts
 * first (flow undo 24->8, apps 128->80), basics (manga prefetch
 * 96K, cover thumbs 48K) untouched. */
#define PICCO_RETAINED_PEAK_TARGET 500000u
#define PICCO_RETAINED_PEAK_HARD   524288u
#define PICCO_CACHE_COVER_CAP   (48u * 1024u)  /* cover thumbs, LRU;
    named trim 128K->48K (boss census 2026-12-25) funds the
    Reddit detail arena inside the 512K retained ceiling.
    Trade-off: ~17 thumbs retained vs ~47, LRU re-decode. */
#define PICCO_RENDER_BUDGET     (128u * 1024u)  /* transient, incl bitmap */
#define PICCO_RENDER_BITMAP     (480u * 800u / 8u) /* 48K bw1 page */

static inline int picco_thumb_max_count(size_t thumb_bytes)
{
    if (!thumb_bytes) return 0;
    return (int)(PICCO_CACHE_COVER_CAP / thumb_bytes);
}

#define PICCO_INSTR_EVENTS 64
#define PICCO_INSTR_DRAIN_MIN_S (6LL * 3600LL)

enum { PICCO_INSTR_SLEEP = 0, PICCO_INSTR_WAKE = 1 };

typedef struct {
    int64_t ts;        /* epoch seconds (may be untrusted) */
    int16_t pct;       /* battery % at the event, -1 unknown */
    uint8_t kind;      /* PICCO_INSTR_SLEEP / WAKE */
    uint8_t trusted;   /* clock trusted at the event */
    uint8_t bad_boots;
    uint8_t wake;      /* wake-cause code (wake events) */
    uint32_t uptime_s; /* seconds since boot at the event */
} picco_instr_event_t;

/* Aggregates live outside the ring: short cycles evicting ring
 * entries can never erase the drain history. */
typedef struct {
    int64_t longest_s;       /* longest trusted sleep interval */
    int16_t longest_from;    /* its start/end battery % */
    int16_t longest_to;
    int64_t total_sleep_s;   /* trusted intervals only */
    int32_t worst_drain_x10; /* worst >=6h drain, %/day x10; -1 none */
    int32_t last_drain_x10;  /* most recent >=6h drain x10; -1 none */
    int64_t last_interval_s; /* most recent interval (raw, any length) */
    int16_t last_from, last_to;
    uint32_t intervals;      /* trusted intervals counted */
} picco_instr_agg_t;

typedef struct {
    picco_instr_event_t ev[PICCO_INSTR_EVENTS];
    int head; /* next write slot */
    int count;
    picco_instr_agg_t agg;
} picco_instr_t;

static inline void picco_instr_init(picco_instr_t *st)
{
    memset(st, 0, sizeof(*st));
    st->agg.worst_drain_x10 = -1;
    st->agg.last_drain_x10 = -1;
    st->agg.longest_from = st->agg.longest_to = -1;
    st->agg.last_from = st->agg.last_to = -1;
}

/* Drain %/day x10 for an interval, or -1 when no verdict is honest:
 * under 6h, untrusted clock either end, unknown pct, or time ran
 * backwards. Charging (pct rose) reports 0, never negative drain. */
static inline int32_t picco_instr_drain_x10(int64_t secs, int from_pct,
                                            int to_pct, bool trusted)
{
    if (!trusted || secs < PICCO_INSTR_DRAIN_MIN_S) return -1;
    if (from_pct < 0 || to_pct < 0) return -1;
    int drop = from_pct - to_pct;
    if (drop <= 0) return 0;
    /* drop% over secs -> %/day x10, rounded */
    return (int32_t)(((int64_t)drop * 864000LL + secs / 2) / secs);
}

static inline void picco_instr_push(picco_instr_t *st,
                                    const picco_instr_event_t *e)
{
    if (e->kind == PICCO_INSTR_WAKE) {
        /* Pair with the most recent sleep event still in the ring,
         * but only if no wake already paired it: wake is recorded
         * every boot, so a crash/OTA/manual reboot without sleeping
         * would otherwise re-pair the same sleep, double-count the
         * interval, and stretch it over awake time into a fake
         * drain verdict. */
        for (int i = 1; i <= st->count; i++) {
            const picco_instr_event_t *s =
                &st->ev[(st->head - i + PICCO_INSTR_EVENTS * 2) %
                        PICCO_INSTR_EVENTS];
            if (s->kind == PICCO_INSTR_WAKE) break;  /* already paired */
            if (s->kind != PICCO_INSTR_SLEEP) continue;
            int64_t secs = e->ts - s->ts;
            bool trusted = s->trusted && e->trusted && secs > 0;
            st->agg.last_interval_s = secs > 0 ? secs : 0;
            st->agg.last_from = s->pct;
            st->agg.last_to = e->pct;
            if (trusted) {
                st->agg.intervals++;
                st->agg.total_sleep_s += secs;
                if (secs > st->agg.longest_s) {
                    st->agg.longest_s = secs;
                    st->agg.longest_from = s->pct;
                    st->agg.longest_to = e->pct;
                }
                int32_t d = picco_instr_drain_x10(secs, s->pct, e->pct, true);
                if (d >= 0) {
                    st->agg.last_drain_x10 = d;
                    if (d > st->agg.worst_drain_x10)
                        st->agg.worst_drain_x10 = d;
                }
            }
            break;
        }
    }
    st->ev[st->head] = *e;
    st->head = (st->head + 1) % PICCO_INSTR_EVENTS;
    if (st->count < PICCO_INSTR_EVENTS) st->count++;
}

/* Text persistence: one agg line + one line per event, oldest first.
 * Parse tolerates junk/truncation (a torn SD write loses at most the
 * tail, never the aggregates already read). */
static inline int picco_instr_serialize(const picco_instr_t *st, char *buf,
                                        size_t cap)
{
    int n = snprintf(buf, cap, "agg %lld %d %d %lld %d %d %lld %d %d %u\n",
                     (long long)st->agg.longest_s, st->agg.longest_from,
                     st->agg.longest_to, (long long)st->agg.total_sleep_s,
                     (int)st->agg.worst_drain_x10,
                     (int)st->agg.last_drain_x10,
                     (long long)st->agg.last_interval_s, st->agg.last_from,
                     st->agg.last_to, (unsigned)st->agg.intervals);
    if (n < 0 || (size_t)n >= cap) return -1;
    for (int i = 0; i < st->count; i++) {
        const picco_instr_event_t *e =
            &st->ev[(st->head - st->count + i + PICCO_INSTR_EVENTS * 2) %
                    PICCO_INSTR_EVENTS];
        int m = snprintf(buf + n, cap - n, "ev %lld %d %d %d %d %d %u\n",
                         (long long)e->ts, e->pct, e->kind, e->trusted,
                         e->bad_boots, e->wake, (unsigned)e->uptime_s);
        if (m < 0 || (size_t)(n + m) >= cap) return -1;
        n += m;
    }
    return n;
}

static inline void picco_instr_parse(picco_instr_t *st, const char *text)
{
    picco_instr_init(st);
    if (!text) return;
    const char *p = text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        char line[160];
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        long long a, b, c;
        int d, e2, f, g, h, i2;
        unsigned u;
        if (sscanf(line, "agg %lld %d %d %lld %d %d %lld %d %d %u", &a, &d,
                   &e2, &b, &f, &g, &c, &h, &i2, &u) == 10) {
            st->agg.longest_s = a;
            st->agg.longest_from = (int16_t)d;
            st->agg.longest_to = (int16_t)e2;
            st->agg.total_sleep_s = b;
            st->agg.worst_drain_x10 = f;
            st->agg.last_drain_x10 = g;
            st->agg.last_interval_s = c;
            st->agg.last_from = (int16_t)h;
            st->agg.last_to = (int16_t)i2;
            st->agg.intervals = u;
        } else if (sscanf(line, "ev %lld %d %d %d %d %d %u", &a, &d, &e2, &f,
                          &g, &h, &u) == 7 &&
                   (e2 == PICCO_INSTR_SLEEP || e2 == PICCO_INSTR_WAKE)) {
            /* Direct ring insert: aggregates already carry history,
             * re-pairing on load would double-count intervals. */
            picco_instr_event_t ev = {};
            ev.ts = a;
            ev.pct = (int16_t)d;
            ev.kind = (uint8_t)e2;
            ev.trusted = f ? 1 : 0;
            ev.bad_boots = (uint8_t)g;
            ev.wake = (uint8_t)h;
            ev.uptime_s = u;
            st->ev[st->head] = ev;
            st->head = (st->head + 1) % PICCO_INSTR_EVENTS;
            if (st->count < PICCO_INSTR_EVENTS) st->count++;
        }
        if (!nl) break;
        p = nl + 1;
    }
}

/* One-line drain summary for Stats/diagnostics. Short/untrusted
 * history says so instead of inventing a rate. */
static inline void picco_instr_drain_line(const picco_instr_agg_t *agg,
                                          char *buf, size_t cap)
{
    if (agg->last_drain_x10 >= 0)
        snprintf(buf, cap, "Sleep drain %d.%d%%/day (worst %d.%d, %uh longest)",
                 (int)(agg->last_drain_x10 / 10), (int)(agg->last_drain_x10 % 10),
                 (int)(agg->worst_drain_x10 / 10), (int)(agg->worst_drain_x10 % 10),
                 (unsigned)(agg->longest_s / 3600));
    else if (agg->last_interval_s > 0)
        snprintf(buf, cap,
                 "Last sleep %llum %d%%->%d%% (drain verdict needs 6h+)",
                 (long long)(agg->last_interval_s / 60), agg->last_from,
                 agg->last_to);
    else
        snprintf(buf, cap, "Sleep drain: no interval yet (needs 6h+)");
}

/* picco_instr.c: SD persistence + device hooks. */
void picco_instr_record_sleep(void);
void picco_instr_record_wake(void);
void picco_instr_heap_line(char *buf, size_t cap);
void picco_instr_drain_summary(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif
