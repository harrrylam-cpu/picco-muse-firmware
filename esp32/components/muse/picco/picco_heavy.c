#include "picco_heavy.h"

#include <stdatomic.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#endif

/* Transition sentinel: claim/transfer used to publish the new
 * owner before its timestamp, so a concurrent picco_heavy_owner()
 * (the sync pause loop polls it during SYNC->DASH transfer) saw
 * the new owner with the previous claim's timestamp. After a
 * >180 s sync that read as stale, the slot was freed under the
 * running dash turn, and a second heavy TLS job could claim —
 * the overlap this arbiter exists to prevent. Owners now pass
 * through CLAIMING while the timestamp is stored; owner() and
 * release() spin over the two-store window, and claim/
 * transfer spin-retry over it instead of failing spuriously
 * (a failed DASH->SYNC hand-back would strand sync slotless). */
#define PICCO_HEAVY_CLAIMING (-1)

static _Atomic int s_owner;   /* picco_heavy_t or CLAIMING */
static _Atomic int64_t s_claimed_us;

static int64_t heavy_now_us(void)
{
#ifdef ESP_PLATFORM
    return esp_timer_get_time();
#else
    return 0;   /* host tests: never stale */
#endif
}

bool picco_heavy_claim(picco_heavy_t who)
{
    if (who == PICCO_HEAVY_NONE) return false;   /* NONE is not an owner */
    for (;;) {
        int cur = atomic_load(&s_owner);
        if (cur == PICCO_HEAVY_CLAIMING) continue;
        if (cur != PICCO_HEAVY_NONE) return false;
        int expected = PICCO_HEAVY_NONE;
        if (atomic_compare_exchange_strong(&s_owner, &expected,
                                           PICCO_HEAVY_CLAIMING))
            break;
    }
    atomic_store(&s_claimed_us, heavy_now_us());
    atomic_store(&s_owner, (int)who);
    return true;
}

void picco_heavy_release(picco_heavy_t who)
{
    if (who == PICCO_HEAVY_NONE) return;
    while (atomic_load(&s_owner) == PICCO_HEAVY_CLAIMING) {
        /* A claim/transfer/expiry transition is publishing; wait
         * it out so a release of the incoming owner is not lost
         * (a lost SYNC release would block every heavy job). */
    }
    int expected = (int)who;
    atomic_compare_exchange_strong(&s_owner, &expected, PICCO_HEAVY_NONE);
}

bool picco_heavy_transfer(picco_heavy_t from, picco_heavy_t to)
{
    if (from == PICCO_HEAVY_NONE || to == PICCO_HEAVY_NONE) return false;
    for (;;) {
        int cur = atomic_load(&s_owner);
        if (cur == PICCO_HEAVY_CLAIMING) continue;
        if (cur != (int)from) return false;
        int expected = (int)from;
        if (atomic_compare_exchange_strong(&s_owner, &expected,
                                           PICCO_HEAVY_CLAIMING))
            break;
    }
    atomic_store(&s_claimed_us, heavy_now_us());
    atomic_store(&s_owner, (int)to);
    return true;
}

picco_heavy_t picco_heavy_owner(void)
{
    for (;;) {
        int cur = atomic_load(&s_owner);
        if (cur == PICCO_HEAVY_CLAIMING) continue;
        picco_heavy_t who = (picco_heavy_t)cur;
        if (!picco_heavy_stale(who, atomic_load(&s_claimed_us),
                               heavy_now_us()))
            return who;
        /* Expire through CLAIMING and re-check the timestamp
         * while holding the transition: a release+reclaim of the
         * same owner after our stale read refreshed claimed_us,
         * and clearing on the old read would free the new job. */
        int expected = (int)who;
        if (!atomic_compare_exchange_strong(&s_owner, &expected,
                                            PICCO_HEAVY_CLAIMING))
            continue;
        bool still_stale = picco_heavy_stale(
            who, atomic_load(&s_claimed_us), heavy_now_us());
        atomic_store(&s_owner,
                     still_stale ? PICCO_HEAVY_NONE : (int)who);
        return still_stale ? PICCO_HEAVY_NONE : who;
    }
}

const char *picco_heavy_name(picco_heavy_t who)
{
    switch (who) {
    case PICCO_HEAVY_SYNC: return "Sync";
    case PICCO_HEAVY_DASH: return "dash";
    case PICCO_HEAVY_CARDS: return "Cards";
    case PICCO_HEAVY_BRIEFING: return "Briefing";
    case PICCO_HEAVY_REDDIT: return "Reddit";
    case PICCO_HEAVY_MANGADEX: return "MangaDex";
    case PICCO_HEAVY_CATALOG: return "Catalog";
    case PICCO_HEAVY_COMICS: return "Comics";
    case PICCO_HEAVY_SOURCES: return "Sources";
    case PICCO_HEAVY_OTA: return "Update";
    case PICCO_HEAVY_AI: return "Ask dash";
    case PICCO_HEAVY_STORE: return "Store";
    case PICCO_HEAVY_PAIR: return "Sign-in";
    case PICCO_HEAVY_LOGS: return "Log upload";
    default: return "none";
    }
}
