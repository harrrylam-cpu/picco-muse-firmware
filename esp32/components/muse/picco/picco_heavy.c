#include "picco_heavy.h"

#include <stdatomic.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#endif

static _Atomic int s_owner;   /* picco_heavy_t */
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
    int expected = PICCO_HEAVY_NONE;
    if (!atomic_compare_exchange_strong(&s_owner, &expected, (int)who))
        return false;
    atomic_store(&s_claimed_us, heavy_now_us());
    return true;
}

void picco_heavy_release(picco_heavy_t who)
{
    if (who == PICCO_HEAVY_NONE) return;
    int expected = (int)who;
    atomic_compare_exchange_strong(&s_owner, &expected, PICCO_HEAVY_NONE);
}

bool picco_heavy_transfer(picco_heavy_t from, picco_heavy_t to)
{
    if (from == PICCO_HEAVY_NONE || to == PICCO_HEAVY_NONE) return false;
    int expected = (int)from;
    if (!atomic_compare_exchange_strong(&s_owner, &expected, (int)to))
        return false;
    atomic_store(&s_claimed_us, heavy_now_us());
    return true;
}

picco_heavy_t picco_heavy_owner(void)
{
    picco_heavy_t who = (picco_heavy_t)atomic_load(&s_owner);
    if (picco_heavy_stale(who, atomic_load(&s_claimed_us),
                          heavy_now_us())) {
        int expected = (int)who;
        atomic_compare_exchange_strong(&s_owner, &expected,
                                       PICCO_HEAVY_NONE);
        return (picco_heavy_t)atomic_load(&s_owner);
    }
    return who;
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
