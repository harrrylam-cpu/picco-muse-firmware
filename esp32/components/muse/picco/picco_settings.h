#pragma once
/* Pure settings helpers shared by the Picco Settings page, the
 * device (e-ink) Settings pages and muse_settings storage.
 * Host-tested in tests/test_picco_settings.c. */
#include <stdbool.h>

/* Idle-sleep timeout: the setter clamps to 0..3600 s (0 = never),
 * but the NVS load trusted the stored u16 raw - a corrupt 65535
 * meant the panel stayed lit for 18 hours and no Sleep row showed
 * as chosen. Load and set through the same clamp. */
static inline int picco_settings_sleep_s_clamp(int secs)
{
    return secs < 0 ? 0 : secs > 3600 ? 3600 : secs;
}

/* Sound page volume slider: 21 stops (0..20), each worth 5%.
 * The handler used to store the stop itself, capping volume at
 * 20% while the label read the stored percent. */
static inline int picco_settings_volume_stop_pct(int stop)
{
    if (stop < 0) stop = 0;
    if (stop > 20) stop = 20;
    return stop * 5;
}

/* A choice-row action value must name a real row before it indexes
 * the choices table (stale hit geometry after a page change). */
static inline bool picco_settings_choice_ok(int value, int count)
{
    return value >= 0 && value < count;
}

/* Night schedule switched on with start == end never dims: the
 * Settings tap should say so instead of a plain "Saved". */
static inline bool picco_settings_night_never(bool on, int start_min, int end_min)
{
    return on && start_min == end_min;
}
