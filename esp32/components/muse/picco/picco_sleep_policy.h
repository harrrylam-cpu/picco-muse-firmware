/* Pure sleep wake-budget policy (host-tested, tests/test_picco_sleep_policy.c).
 *
 * Harry's standby target: a week in sleep, still >=50% at the end.
 * Above 50% the battery may be spent on sleep sync/briefing/OTA wakes;
 * at/below 50% preservation: no non-essential timer wakes unless
 * plugged in (Power button still wakes). Plugged in = full activity.
 * 51-55% is the hysteresis band: full quiet wakes stretch to 6 h so
 * the cadence eases off instead of flapping at the threshold, and
 * the last few percent above 50 are spent slowly. Exception (Harry
 * 2026-12-19, "articles update every hour"): Dash News preload wakes
 * hourly whenever plugged in or above 50% - in the band that wake
 * does news only, no sync/briefing/cards/OTA. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Minutes until the next timer wake, given the base cadence the
 * settings ask for (0 = no wake wanted). 0 = sleep until Power. */
static inline int picco_sleep_wake_minutes(bool plugged, int pct, int mv,
                                           int base_minutes)
{
    if (base_minutes <= 0) return 0;
    if (plugged) return base_minutes;
    /* A plausible mV far below the pct claim wins: gauges lie, and
     * 3.5 V under load is nearly empty whatever pct says. */
    if (mv >= 3000 && mv < 3500) return 0;
    if (pct >= 0) {
        if (pct <= 50) return 0;
        if (pct <= 55) return base_minutes < 360 ? 360 : base_minutes;
    } else if (mv >= 3000) {
        /* No pct: estimate from voltage (LiPo, light load). */
        if (mv <= 3780) return 0;
        if (mv <= 3850) return base_minutes < 360 ? 360 : base_minutes;
    } else {
        /* Gauge unknown: rare check-ins, never hourly. */
        return base_minutes < 360 ? 360 : base_minutes;
    }
    if (mv >= 3000 && mv < 3650)   /* pct high but voltage sagging */
        return base_minutes < 360 ? 360 : base_minutes;
    return base_minutes;
}

/* Minutes until the next timer wake when a Dash News hourly
 * refresh is among the candidates (base = soonest candidate).
 * Plugged or >50%: never longer than an hour, whatever the
 * auto-sync setting says. At/below 50%: preservation, no wake.
 * A sagging/unknown gauge keeps the rare 6 h check-in instead of
 * hourly wakes it cannot justify. */
static inline int picco_sleep_news_wake_minutes(bool plugged, int pct,
                                                int mv, int base_minutes)
{
    if (base_minutes <= 0) return 0;
    if (plugged) return base_minutes < 60 ? base_minutes : 60;
    if (mv >= 3000 && mv < 3500) return 0;
    if (pct >= 0 && pct <= 50) return 0;   /* preservation first */
    if (pct >= 0 && mv >= 3000 && mv < 3650)
        /* pct claims charge but voltage sags: rare check-in only.
         * No pct: fall through, the voltage estimate below decides
         * (<=3780 is preservation, not a check-in). */
        return base_minutes < 360 ? 360 : base_minutes;
    if (pct >= 0) return base_minutes < 60 ? base_minutes : 60;
    if (mv >= 3000) {              /* no pct: voltage estimate >50% */
        if (mv <= 3780) return 0;
        return base_minutes < 60 ? base_minutes : 60;
    }
    return base_minutes < 360 ? 360 : base_minutes;   /* unknown gauge */
}

/* May a timer wake do quiet work (sync/briefing/cards/comics/OTA)? */
static inline bool picco_sleep_quiet_work_ok(bool plugged, int pct, int mv)
{
    if (plugged) return true;
    if (mv >= 3000 && mv < 3650) return false;
    if (pct >= 0) return pct > 50;
    if (mv >= 3000) return mv > 3780;
    return true;   /* unknown gauge: the wake was already rare */
}

/* May a quiet wake run OTA even when it is not a full autosync
 * wake (hourly-news / nothing-due)? OTA used to ride only the
 * full sequence, so autosync off/unconfigured, night quiet, or
 * a fresh news archive starved updates indefinitely (device sat
 * on 2311 while builds published). Plugged in (night exception
 * included: night_blocks is false while charging) or above the
 * 51-55% band; preservation and sagging-gauge rules still apply
 * via quiet_work_ok. The install itself re-checks battery/USB/
 * heavy-slot gates in picco_update.c. */
static inline bool picco_sleep_quiet_ota_ok(bool plugged, int pct, int mv,
                                            bool night_blocked)
{
    if (night_blocked) return false;
    if (!picco_sleep_quiet_work_ok(plugged, pct, mv)) return false;
    if (plugged) return true;
    if (pct >= 0) return pct > 55;
    return mv > 3850;   /* no pct: voltage clearly above the band */
}

/* Planned quiet work that cannot start this wake (Dash News
 * preload start keeps failing, sync already fresh with news
 * fresh, sync start refused) falls back to an OTA-only check
 * instead of sleeping: a persistent start failure otherwise
 * starves updates on every wake, the same trap quiet_ota_ok
 * was decoupled to close. Only with Wi-Fi up (OTA needs it)
 * and the quiet-OTA bar met. */
static inline bool picco_sleep_quiet_ota_fallback(bool wifi_up,
                                                  bool plugged,
                                                  int pct, int mv,
                                                  bool night_blocked)
{
    return wifi_up &&
           picco_sleep_quiet_ota_ok(plugged, pct, mv, night_blocked);
}

/* May a quiet wake run the FULL sequence (sync/briefing/cards/OTA)
 * rather than news-only? Plugged in, or charge clearly above the
 * 51-55% band. Unknown pct must prove it from voltage (mv > 3850,
 * same bar as quiet_ota_ok): a gauge-less 3820 mV wake is band-
 * equivalent and stays news-only, never full sync+OTA. */
static inline bool picco_sleep_quiet_full_ok(bool plugged, int pct, int mv)
{
    if (plugged) return true;
    if (mv >= 3000 && mv < 3650) return false;   /* sagging: as work_ok */
    if (pct >= 0) return pct > 55;
    return mv > 3850;
}

/* Final timer wake: the policy wake (sync/news/cards, already
 * battery-gated above) merged with a running Timer/Focus expiry.
 * The alarm is Harry's own: it beats a later policy wake, stands
 * alone in the preservation band, and survives safe mode -- safe
 * mode drops every policy wake (no sync/news/OTA timer wakes
 * while crash-quarantined) but must not sleep through his alarm;
 * keep-page sleep already armed the alarm there while the other
 * styles dropped it. 0 = sleep until Power. */
static inline uint64_t picco_sleep_final_wake_us(bool safe_mode,
                                                 uint64_t policy_us,
                                                 uint64_t clock_us)
{
    if (safe_mode) return clock_us;
    if (!policy_us) return clock_us;
    if (clock_us && clock_us < policy_us) return clock_us;
    return policy_us;
}

/* A quiet timer wake only when the timer is the SOLE wake cause.
 * The armed sources are the timer and Power (ext0): a Power press
 * landing as the timer fires sets both cause bits, and classifying
 * that as a quiet wake swallows Harry's waking press -- the device
 * stays dark on the sleep screen and he has to press again, the
 * "wake button randomly doesn't work" failure. Any extra cause
 * means someone/something woke it: start interactively. */
static inline bool picco_sleep_quiet_timer_wake(uint32_t causes,
                                                uint32_t timer_bit)
{
    return timer_bit != 0 && causes == timer_bit;
}

/* Hard cap on one quiet wake's work (OTA install excluded: it has
 * its own download deadline and must not be cut mid-flash). */
static inline int picco_sleep_quiet_cap_s(bool plugged)
{
    return plugged ? 20 * 60 : 10 * 60;
}
