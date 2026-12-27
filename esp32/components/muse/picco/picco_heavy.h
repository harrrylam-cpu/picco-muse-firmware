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
    PICCO_HEAVY_MANGADEX,
    PICCO_HEAVY_CATALOG,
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
 * legitimately long jobs: Sync, Update, a MangaDex chapter
 * download (up to 1024 pages at 30 s/page), a Catalog book
 * download, and a Comics load+prefetch — all pass 180 s healthy
 * on slow Wi-Fi, and expiring them let a second TLS job overlap
 * the running download (the internal-heap crash class this
 * arbiter exists to prevent; each is bounded by per-request
 * timeouts and its own busy/cancel flags). For the rest, a worker
 * that hung in TLS must not block Reddit/books-adjacent jobs
 * forever (Harry 2026-12-22 basics trio). picco_heavy_owner()
 * expires stale claims on device; pure helper so host tests pin
 * the rule. */
static inline bool picco_heavy_stale(picco_heavy_t who,
                                     int64_t claimed_us, int64_t now_us)
{
    if (who == PICCO_HEAVY_NONE || who == PICCO_HEAVY_SYNC ||
        who == PICCO_HEAVY_OTA || who == PICCO_HEAVY_MANGADEX ||
        who == PICCO_HEAVY_CATALOG || who == PICCO_HEAVY_COMICS ||
        claimed_us <= 0)
        return false;
    return now_us - claimed_us > 180000000LL;
}
const char *picco_heavy_name(picco_heavy_t who);

#ifdef __cplusplus
}
#endif
