#pragma once
/* Pure settings helpers shared by the Picco Settings page, the
 * device (e-ink) Settings pages and muse_settings storage.
 * Host-tested in tests/test_picco_settings.c. */
#include <stdbool.h>
#include <stddef.h>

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

/* Settings load failed transiently at boot: RAM holds defaults (or a
 * partial read) and saving would overwrite Harry's stored settings.
 * The snapshot is what RAM held right after that failed load; on a
 * later successful read, bytes Harry hasn't touched since (ram ==
 * snap) take the stored value, bytes he changed keep his change. */
static inline void picco_settings_merge_bytes(unsigned char *ram,
                                              const unsigned char *snap,
                                              const unsigned char *stored,
                                              size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (ram[i] == snap[i]) ram[i] = stored[i];
}

/* Which day the current night window started, as an offset from
 * today: an overnight window (22:00-07:00) seen at 01:00 started
 * yesterday. Stamps a manual-brightness override so it expires with
 * its window even if the Picco sleeps through the window's end and
 * wakes inside the next night. Assumes the window is active. */
static inline int picco_settings_night_window_day_offset(int now_min,
                                                         int start_min,
                                                         int end_min)
{
    return (start_min > end_min && now_min < end_min) ? -1 : 0;
}

/* Days since 1970-01-01 for a civil date (Howard Hinnant's
 * algorithm), for comparing window-start days across month/year
 * boundaries without timezone maths. */
static inline long picco_settings_days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
