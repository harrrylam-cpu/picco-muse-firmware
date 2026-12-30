/*
 * BOOX Picco — pure safe-mode bad-boot counter logic (host-testable).
 * picco_safemode.c owns NVS/GPIO; this header owns the decision of
 * what the counter becomes on each boot.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PICCO_SAFE_RESET_CLEAN = 0,   /* power-on, external, clean restart */
    PICCO_SAFE_RESET_CRASH,       /* panic / watchdog: counts */
    PICCO_SAFE_RESET_BROWNOUT,    /* power problem: neutral */
} picco_safe_reset_t;

/* Classify this boot. ui_wedge: the UI watchdog restarted a wedged
 * UI task -- esp_restart() reports ESP_RST_SW, indistinguishable
 * from a clean restart, so without the marker a wedge loop never
 * counted toward safe mode and its suspect was cleared instead of
 * quarantined. A wedge is a crash whatever the reset reason says. */
static inline picco_safe_reset_t picco_safemode_classify(
    bool crash_reason, bool brownout, bool ui_wedge)
{
    if (crash_reason || ui_wedge) return PICCO_SAFE_RESET_CRASH;
    if (brownout) return PICCO_SAFE_RESET_BROWNOUT;
    return PICCO_SAFE_RESET_CLEAN;
}

/* The boot check (counter increment + side-button force sample)
 * runs exactly once per boot, at the earliest NVS-up point before
 * board/settings init, so a blessed build crashing pre-hub still
 * moves the counter toward safe mode. The hub-setup call later in
 * the same boot must not increment or re-sample a second time. */
static inline bool picco_safemode_boot_check_should_run(bool already_ran)
{
    return !already_ran;
}

typedef enum {
    PICCO_SAFE_STORED_OK = 0,     /* counter read back fine */
    PICCO_SAFE_STORED_ABSENT,     /* first boot / cleared: counter is 0 */
    PICCO_SAFE_STORED_UNREADABLE, /* NVS error or wrong type stored */
} picco_safe_stored_t;

/* Next counter value; *store_needed says whether it differs from a
 * readable stored value and must be written back. An unreadable
 * counter must not read as 0: that silently disarmed safe mode, so a
 * boot loop with a corrupt/wrong-typed NVS entry never landed here.
 * Treat it as already at the limit (safe mode, explicit clear fixes
 * the entry) whatever the reset reason. */
static inline uint8_t picco_safemode_next_bad(picco_safe_stored_t stored,
                                              uint8_t stored_bad,
                                              picco_safe_reset_t reset,
                                              uint8_t limit,
                                              bool *store_needed)
{
    if (store_needed) *store_needed = false;
    if (stored == PICCO_SAFE_STORED_UNREADABLE) return limit;
    uint8_t bad = stored == PICCO_SAFE_STORED_ABSENT ? 0 : stored_bad;
    switch (reset) {
    case PICCO_SAFE_RESET_CRASH:
        if (bad < 250) {
            bad++;
            if (store_needed) *store_needed = true;
        }
        return bad;
    case PICCO_SAFE_RESET_BROWNOUT:
        return bad;
    case PICCO_SAFE_RESET_CLEAN:
    default:
        /* A clean reset proves nothing by itself: Harry's reader
         * rendered a page then panicked, 26 times (2026-12-23),
         * and first-render/clean clears kept the counter at zero
         * so safe mode never landed. Only 60 s of stable uptime
         * (picco_safemode_healthy_clears) clears the count. */
        return bad;
    }
}

/* An increment that could not be stored was never counted: with
 * NVS writes failing but reads working, every crash boot re-read
 * the old value and incremented in RAM only, so the counter never
 * reached the limit and safe mode never landed. Fail closed to
 * the limit this boot, like an unreadable counter; explicit clear
 * (which retries, and repairs a wrong-typed entry) is the way out. */
static inline uint8_t picco_safemode_bad_after_store(uint8_t bad,
                                                     uint8_t limit,
                                                     bool store_needed,
                                                     bool store_ok)
{
    return store_needed && !store_ok ? limit : bad;
}

/* Stable uptime proves the boot. First render does not: the
 * crashing reader rendered fine, then panicked on the next page
 * decode, every reboot. Safe mode never proves itself. */
#define PICCO_SAFEMODE_HEALTHY_MS 60000
static inline bool picco_safemode_healthy_clears(uint8_t bad,
                                                 uint8_t limit,
                                                 bool safe_active,
                                                 int64_t uptime_ms)
{
    return !safe_active && bad > 0 && bad < limit &&
           uptime_ms >= PICCO_SAFEMODE_HEALTHY_MS;
}
