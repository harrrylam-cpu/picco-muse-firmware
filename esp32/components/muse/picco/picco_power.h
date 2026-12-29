/* Pure Picco battery/charger helpers (host-tested, tests/test_picco_power.c).
 *
 * Two charger variants ship in Picco units:
 *   - SGM41562 at 0x03: register writes are ours to make (charge enable,
 *     watchdog off, BATFET on).
 *   - AW32001 at 0x49 (chip ID 0x49 in REG0A): REG08 status layout matches
 *     the SGM's, but its control registers are NOT the SGM's. Stock/FreeInk
 *     never writes it; neither do we. Writing SGM values into it could
 *     disable charging on exactly the units that carry it.
 *
 * Percentage uses the stock firmware's voltage tables for the Picco's
 * high-voltage (4.35 V) cell, separate charging/discharging curves. The
 * old linear 3300-4180 mV map read 100% at 4180 mV (~91% discharging,
 * ~75% charging) and 55% at a true 50%, so the 50% sleep-preservation
 * threshold only bit near a true 35%. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PICCO_CHARGER_NONE = 0,
    PICCO_CHARGER_SGM41562,
    PICCO_CHARGER_AW32001,
} picco_charger_kind_t;

/* Classify a probed candidate. SGM: REG08 readable at 0x03. AW32001:
 * REG0A chip ID must read 0x49 at 0x49. Anything else (incl. 0x6B BQ
 * parts, whose status register differs) is not a Picco charger. */
static inline picco_charger_kind_t picco_charger_classify(uint8_t addr,
                                                          bool reg08_ok,
                                                          bool id_ok,
                                                          uint8_t id)
{
    if (addr == 0x03 && reg08_ok) return PICCO_CHARGER_SGM41562;
    if (addr == 0x49 && id_ok && id == 0x49) return PICCO_CHARGER_AW32001;
    return PICCO_CHARGER_NONE;
}

static inline bool picco_charger_writable(picco_charger_kind_t kind)
{
    return kind == PICCO_CHARGER_SGM41562;
}

typedef struct {
    bool usb;
    bool charging;
    bool charge_done;
} picco_charger_status_t;

/* REG08 (both variants): PG_STAT bit1, CHRG_STAT bits[4:3]
 * (1 pre-charge, 2 fast, 3 done). No PG = no input, whatever CHRG says. */
static inline picco_charger_status_t picco_charger_decode(uint8_t reg08)
{
    picco_charger_status_t s = {false, false, false};
    s.usb = (reg08 & (1u << 1)) != 0;
    uint8_t chg = (uint8_t)((reg08 >> 3) & 0x03);
    s.charging = s.usb && (chg == 1 || chg == 2);
    s.charge_done = s.usb && chg == 3;
    return s;
}

/* A failed REG08 read may reuse the last good status only
 * briefly (transient I2C noise must not flap usb/charging or the
 * pct curve). Never forever: a stale PG bit after Harry unplugs
 * would keep reporting USB, which disables the low-battery
 * shutdown and bypasses the 50% sleep-preservation gate while
 * the cell drains. Past the window the caller reports unplugged
 * on the discharge curve - the safe side, like the I2C-busy path.
 * 60 s is ~30 awake power polls (2 s) of consecutive failures. */
static inline bool picco_charger_status_reusable(bool have_last,
                                                 int64_t last_good_us,
                                                 int64_t now_us)
{
    return have_last && now_us >= last_good_us &&
           now_us - last_good_us <= 60LL * 1000000LL;
}

/* Status to report when REG08 could not be read this poll —
 * read error OR I2C lock busy. Both paths share the 60 s
 * last-good window: the busy path used to fabricate unplugged
 * immediately, so a wedged lock holder while plugged into a
 * near-empty cell fed usb=false to the low-battery policy and
 * shut the device down on the charger. Past the window (or no
 * last good) unknown = all false, the safe side. */
static inline picco_charger_status_t picco_charger_status_fallback(
    bool have_last, uint8_t last_reg08, int64_t last_good_us,
    int64_t now_us)
{
    picco_charger_status_t s = {false, false, false};
    if (picco_charger_status_reusable(have_last, last_good_us, now_us))
        s = picco_charger_decode(last_reg08);
    return s;
}

/* Stock tables: battery mV at 100%, 95%, ..., 0%. */
static inline int picco_battery_pct(int mv, bool charging)
{
    static const uint16_t charge_mv[21] = {
        4305, 4305, 4300, 4290, 4235, 4187, 4124, 4078, 4045, 4013, 3984,
        3961, 3941, 3923, 3906, 3894, 3876, 3840, 3805, 3760, 3500};
    static const uint16_t discharge_mv[21] = {
        4305, 4229, 4171, 4118, 4065, 4019, 3955, 3915, 3876, 3841, 3812,
        3786, 3764, 3745, 3730, 3717, 3697, 3667, 3636, 3565, 3300};
    const uint16_t *t = charging ? charge_mv : discharge_mv;
    if (mv <= t[20]) return 0;
    if (mv >= t[0]) return 100;
    for (int i = 1; i <= 20; i++) {
        if (mv < t[i]) continue;
        int hi = t[i - 1], lo = t[i];
        /* Charging table duplicates the top anchor (95/100%): span it. */
        int span = hi == t[0] ? 5 * i : 5;
        int pct = 100 - 5 * i + (hi > lo ? span * (mv - lo) / (hi - lo) : span);
        return pct < 0 ? 0 : pct > 100 ? 100 : pct;
    }
    return 0;
}

/* Median of up to 5 ADC raws: one Wi-Fi/frontlight sag spike must not
 * swing the gauge (a mean lets it). Sorts in place. n<=0 returns -1. */
static inline int picco_adc_median(int *raw, int n)
{
    if (!raw || n <= 0) return -1;
    if (n > 5) n = 5;
    for (int i = 1; i < n; i++) {
        int v = raw[i], j = i - 1;
        while (j >= 0 && raw[j] > v) { raw[j + 1] = raw[j]; j--; }
        raw[j + 1] = v;
    }
    return raw[n / 2];
}

/* Hold-Power -> deep sleep: POWER_LONG fires at 900 ms while the
 * button is still held, and ext0 wake is level-triggered on the
 * active-low Power GPIO, so sleeping with it held wakes/reboots
 * at once and LONG re-fires -- a loop while held, awake in a
 * pocket if released mid-reboot. Wait for release (GPIO high)
 * before arming ext0, bounded so a wedged button still sleeps. */
#define PICCO_POWER_RELEASE_WAIT_MS 10000
static inline bool picco_power_release_wait_done(bool released,
                                                 int waited_ms)
{
    return released || waited_ms >= PICCO_POWER_RELEASE_WAIT_MS;
}

/* Boot/wake Power swallow: the press that powered the device on
 * must not sleep the screen when let go. Arm ONLY if Power is
 * already down at the first poll (that is the wake press); never
 * re-arm. The old rule armed on any press starting before 3 s, so
 * a double-Power for Home at 1.0/1.5 s was swallowed whole, and a
 * wake press still held at a first poll after 3 s was not
 * swallowed at all, so its release acted as Select/sleep. A wake
 * press held on purpose hands over at 3.5 s (and at least 900 ms
 * after arming, so a late first poll cannot hand back a press
 * Harry is about to release) for hold-to-off. */
typedef struct {
    bool decided;
    bool armed;
    int64_t armed_us;
} picco_boot_swallow_t;

typedef enum {
    PICCO_BOOT_PASS = 0,   /* deliver this poll's Power events */
    PICCO_BOOT_SWALLOW,    /* drop them */
    PICCO_BOOT_HANDOVER,   /* synthesize a fresh PRESS now */
} picco_boot_swallow_action_t;

static inline picco_boot_swallow_action_t
picco_boot_swallow_step(picco_boot_swallow_t *s, bool raw_down,
                        bool press_event, bool release_event,
                        bool pressed, int64_t now_us)
{
    if (!s->decided) {
        s->decided = true;
        s->armed = raw_down;
        s->armed_us = now_us;
        return s->armed ? PICCO_BOOT_SWALLOW : PICCO_BOOT_PASS;
    }
    if (!s->armed) return PICCO_BOOT_PASS;
    if (release_event) {
        s->armed = false;
        return PICCO_BOOT_SWALLOW;
    }
    if (!raw_down && !pressed && !press_event) {
        /* Wake press too short to debounce: no release event is
         * coming, so disarm rather than eat the next press. */
        s->armed = false;
        return PICCO_BOOT_PASS;
    }
    if (pressed && now_us >= 3500000 &&
        now_us - s->armed_us >= 900000) {
        s->armed = false;
        return PICCO_BOOT_HANDOVER;
    }
    return PICCO_BOOT_SWALLOW;
}

/* Frontlight level safe mode must temp-apply at hub start, or 0
 * to leave the board-applied level alone. Board init applies 0
 * on a timer wake (quiet wakes stay dark) but the saved level
 * otherwise; safe mode always starts interactively, so a timer
 * wake into safe mode (a Timer/Focus expiry armed in safe mode,
 * or a crash-quarantined hourly wake) must re-light at Harry's
 * saved level. Checking only "saved too dim" left the escape
 * page dark whenever saved was >= 30, and the slide-switch tick
 * never re-applies (debounce primed at boot). A too-dim saved
 * level still gets the readable 50 floor on any start. */
static inline int picco_safe_frontlight_level(int saved_bri,
                                              bool timer_wake)
{
    if (saved_bri < 30) return 50;
    if (!timer_wake) return 0;
    return saved_bri > 100 ? 100 : saved_bri;
}
