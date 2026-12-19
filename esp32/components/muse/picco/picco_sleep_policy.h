/* Pure sleep wake-budget policy (host-tested, tests/test_picco_sleep_policy.c).
 *
 * Harry's standby target: a week in sleep, still >=50% at the end.
 * Above 50% the battery may be spent on sleep sync/briefing/OTA wakes;
 * at/below 50% preservation: no non-essential timer wakes unless
 * plugged in (Power button still wakes). Plugged in = full activity.
 * 51-55% is the hysteresis band: wakes stretch to 6 h so the cadence
 * eases off instead of flapping at the threshold, and the last few
 * percent above 50 are spent slowly. */
#pragma once

#include <stdbool.h>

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

/* May a timer wake do quiet work (sync/briefing/cards/comics/OTA)? */
static inline bool picco_sleep_quiet_work_ok(bool plugged, int pct, int mv)
{
    if (plugged) return true;
    if (mv >= 3000 && mv < 3650) return false;
    if (pct >= 0) return pct > 50;
    if (mv >= 3000) return mv > 3780;
    return true;   /* unknown gauge: the wake was already rare */
}

/* Hard cap on one quiet wake's work (OTA install excluded: it has
 * its own download deadline and must not be cut mid-flash). */
static inline int picco_sleep_quiet_cap_s(bool plugged)
{
    return plugged ? 20 * 60 : 10 * 60;
}
