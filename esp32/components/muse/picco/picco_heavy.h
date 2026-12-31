/*
 * BOOX Picco — heavy network job arbiter.
 *
 * Harry's f601ee1 log: cards, then sync, then a live dash turn all
 * overlapped in effect (internal min 3K, DMA 5-6K, link.register
 * held 55 s+). The UI heavy_gate only checked at user-triggered
 * starts; auto-sync, briefing, cards and dash taps each had their
 * own idea. This is the one owner slot for the TLS jobs that must
 * never run together: sync, live dash, API cards, briefing fetch.
 * Claim at start, release at end; dash may take the slot from a
 * paused sync (transfer) and hands it back when the turn ends.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PICCO_HEAVY_NONE = 0,
    PICCO_HEAVY_SYNC,
    PICCO_HEAVY_DASH,
    PICCO_HEAVY_CARDS,
    PICCO_HEAVY_BRIEFING,
    PICCO_HEAVY_REDDIT,
    PICCO_HEAVY_COMICS,
    PICCO_HEAVY_SOURCES,
    PICCO_HEAVY_OTA,
    PICCO_HEAVY_AI,      /* Ask dash / translate (Apps Script TLS) */
    PICCO_HEAVY_STORE,   /* store + weather/dashboard text fetch */
    PICCO_HEAVY_PAIR,    /* sign-in code poll */
    PICCO_HEAVY_LOGS,    /* async crash-log upload */
} picco_heavy_t;

/* Claim the slot. True only if it was free: re-claiming our own
 * owner used to succeed, so a starter that slipped past a busy
 * flag cleared just before release spawned a second job, and the
 * first worker's release then freed the slot under it. Every
 * starter already guards with its own busy flag; a claim that
 * fails because the previous job is still releasing is a busy
 * answer, not a second job. */
bool picco_heavy_claim(picco_heavy_t who);
/* Release only if we own it. */
void picco_heavy_release(picco_heavy_t who);
/* Hand the slot from one owner to another (paused sync -> dash and
 * back). True only if `from` currently owns it. */
bool picco_heavy_transfer(picco_heavy_t from, picco_heavy_t to);
picco_heavy_t picco_heavy_owner(void);
/* A claim older than 180 s is stale for every owner except the
 * legitimately long jobs, each bounded by its own cap: Sync,
 * Update, and a Comics load+prefetch pass 180 s healthy on slow
 * Wi-Fi; a live dash turn is capped at 600 s absolute with its
 * subscription open throughout, and sign-in pairing polls for
 * up to 600 s waiting for Harry's phone tap — expiring any of
 * them lets a second TLS job overlap the running one (the
 * internal-heap crash class this arbiter exists to prevent).
 * Every other owner now carries a whole-task budget (Wi-Fi wait
 * counted inside it, deadline-aware open_follow) sized so the
 * claim is released before 180 s even with one in-flight op's
 * overshoot: CARDS/STORE/LOGS 150 s, REDDIT 140 s, AI 90 s,
 * BRIEFING 45 s, SOURCES one call <=135 s (census 2026-12-29).
 * For those, a worker that hung in TLS must not block
 * Reddit/books-adjacent jobs forever (Harry 2026-12-22 basics
 * trio). picco_heavy_owner() expires stale claims on device;
 * pure helper so host tests pin the rule. */
static inline bool picco_heavy_stale(picco_heavy_t who,
                                     int64_t claimed_us, int64_t now_us)
{
    if (who == PICCO_HEAVY_NONE || who == PICCO_HEAVY_SYNC ||
        who == PICCO_HEAVY_OTA || who == PICCO_HEAVY_COMICS ||
        who == PICCO_HEAVY_DASH || who == PICCO_HEAVY_PAIR ||
        claimed_us <= 0)
        return false;
    return now_us - claimed_us > 180000000LL;
}

/* Hung-worker abandonment (Reddit bf15c83 pattern, store/cards/
 * briefing 2026-12-30): a non-exempt worker's whole-task budget
 * is at most 150 s,
 * so busy past 175 s is hung, not slow. The busy flag alone used
 * to wedge its surface (and heavy_busy_what / sleep_blocked)
 * until reboot even though the heavy claim expired at 180 s. */
static inline bool picco_worker_hung(bool busy, int64_t started_us,
                                     int64_t now_us)
{
    return busy && started_us > 0 &&
           now_us - started_us >= 175000000LL;
}

/* Whole-task budget arithmetic for non-exempt owners: deadline
 * from task start, and the earlier of two deadlines (0 = none).
 * Pure helpers so host tests pin the accounting. */
static inline int64_t picco_heavy_budget_deadline_us(int64_t start_us,
                                                     int64_t budget_ms)
{
    return start_us + budget_ms * 1000;
}
static inline int64_t picco_heavy_deadline_min(int64_t a, int64_t b)
{
    if (!a) return b;
    if (!b) return a;
    return a < b ? a : b;
}
/* Owners whose worker writes SD under the claim alone, with no
 * busy flag covering every phase: deep sleep must wait them out
 * or it tears the write. Comics clears its busy flag before the
 * prefetch download/prune/manifest swap, so the claim is the
 * only signal in that window. Sync/OTA/cards/briefing/reddit
 * are covered by their own busy/status checks at the sleep
 * sites. Pure helper so host tests pin the census. */
static inline bool picco_heavy_is_sd_writer(picco_heavy_t who)
{
    return who == PICCO_HEAVY_COMICS || who == PICCO_HEAVY_STORE ||
           who == PICCO_HEAVY_SOURCES || who == PICCO_HEAVY_DASH;
}
const char *picco_heavy_name(picco_heavy_t who);

#ifdef __cplusplus
}
#endif
