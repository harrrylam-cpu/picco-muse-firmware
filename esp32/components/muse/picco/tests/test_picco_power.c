/* Host tests: Picco battery/charger helpers.
 * cc -Wall -Wextra -Werror test_picco_power.c */
#include <assert.h>
#include <stdio.h>
#include "../picco_power.h"

int main(void)
{
    /* Charger variants: only the SGM is ever written. */
    assert(picco_charger_classify(0x03, true, false, 0) == PICCO_CHARGER_SGM41562);
    assert(picco_charger_classify(0x03, false, true, 0) == PICCO_CHARGER_NONE);
    assert(picco_charger_classify(0x49, true, true, 0x49) == PICCO_CHARGER_AW32001);
    assert(picco_charger_classify(0x49, true, true, 0x00) == PICCO_CHARGER_NONE);
    assert(picco_charger_classify(0x49, true, false, 0x49) == PICCO_CHARGER_NONE);
    assert(picco_charger_classify(0x6B, true, true, 0x49) == PICCO_CHARGER_NONE);
    assert(picco_charger_writable(PICCO_CHARGER_SGM41562));
    assert(!picco_charger_writable(PICCO_CHARGER_AW32001));
    assert(!picco_charger_writable(PICCO_CHARGER_NONE));

    /* REG08 decode: PG bit gates everything. */
    picco_charger_status_t s = picco_charger_decode(0x00);
    assert(!s.usb && !s.charging && !s.charge_done);
    s = picco_charger_decode(0x0A);   /* PG + pre-charge */
    assert(s.usb && s.charging && !s.charge_done);
    s = picco_charger_decode(0x12);   /* PG + fast */
    assert(s.usb && s.charging && !s.charge_done);
    s = picco_charger_decode(0x1A);   /* PG + done */
    assert(s.usb && !s.charging && s.charge_done);
    s = picco_charger_decode(0x18);   /* done bits, no PG: not plugged */
    assert(!s.usb && !s.charging && !s.charge_done);

    /* Last-good REG08 reuse expires: stale USB must not disable
     * low-battery shutdown / 50% preservation after unplug. */
    assert(!picco_charger_status_reusable(false, 0, 0));
    assert(picco_charger_status_reusable(true, 1000000, 1000000));
    assert(picco_charger_status_reusable(true, 1000000, 61000000));
    assert(!picco_charger_status_reusable(true, 1000000, 61000001));
    assert(!picco_charger_status_reusable(true, 61000000, 1000000));

    /* Fallback (read error AND I2C busy): last good inside the
     * window, unknown past it / with none. Busy fabricating
     * unplugged shut the device down on the charger. */
    s = picco_charger_status_fallback(true, 0x12, 1000000, 30000000);
    assert(s.usb && s.charging && !s.charge_done);
    s = picco_charger_status_fallback(true, 0x12, 1000000, 61000001);
    assert(!s.usb && !s.charging && !s.charge_done);
    s = picco_charger_status_fallback(false, 0x12, 0, 0);
    assert(!s.usb && !s.charging);

    /* Stock LiHV curves (the linear map read 100% at 4180 mV). */
    assert(picco_battery_pct(4305, false) == 100);
    /* Near-full charging curve pinned (known slight overread). */
    assert(picco_battery_pct(4300, true) == 90);
    assert(picco_battery_pct(4302, true) == 94);
    assert(picco_battery_pct(4304, true) == 98);
    assert(picco_battery_pct(4305, true) == 100);
    assert(picco_battery_pct(4348, false) == 100);
    assert(picco_battery_pct(4186, false) == 91);
    assert(picco_battery_pct(4186, true) == 74);
    assert(picco_battery_pct(3786, false) == 45);  /* 45% anchor */
    assert(picco_battery_pct(3812, false) == 50);  /* preservation line */
    assert(picco_battery_pct(3984, true) == 50);
    assert(picco_battery_pct(3500, true) == 0);
    assert(picco_battery_pct(3300, false) == 0);
    assert(picco_battery_pct(3100, false) == 0);
    /* Monotonic both curves. */
    for (int chg = 0; chg <= 1; chg++) {
        int prev = -1;
        for (int mv = 3000; mv <= 4500; mv += 7) {
            int pct = picco_battery_pct(mv, chg != 0);
            assert(pct >= prev && pct <= 100);
            prev = pct;
        }
        assert(prev == 100);
    }

    /* ADC median: a sag spike cannot drag the reading. */
    int a[5] = {2100, 1700, 2101, 2099, 2102};
    assert(picco_adc_median(a, 5) == 2100);
    int b[3] = {5, 1, 9};
    assert(picco_adc_median(b, 3) == 5);
    int c[1] = {42};
    assert(picco_adc_median(c, 1) == 42);
    assert(picco_adc_median(c, 0) == -1);
    assert(picco_adc_median(NULL, 3) == -1);

    /* Hold-Power release wait before ext0 deep sleep: released
     * (GPIO high) sleeps at once; still held waits until the cap,
     * then sleeps anyway (wedged button must not pin it awake). */
    assert(picco_power_release_wait_done(true, 0));
    assert(picco_power_release_wait_done(true, 5000));
    assert(!picco_power_release_wait_done(false, 0));
    assert(!picco_power_release_wait_done(false, 9999));
    assert(picco_power_release_wait_done(false, 10000));
    assert(picco_power_release_wait_done(false, 60000));
    assert(PICCO_POWER_RELEASE_WAIT_MS == 10000);

    /* Boot/wake Power swallow: only the press already down at the
     * first poll is swallowed, never re-armed. Wake press released
     * at 1.2 s, double-Power second press at 1.5 s must pass (the
     * old <3 s arming swallowed it, killing double-Power=Home). */
    {
        picco_boot_swallow_t s = {0};
        assert(picco_boot_swallow_step(&s, true, true, false, true, 800000)
               == PICCO_BOOT_SWALLOW);
        assert(picco_boot_swallow_step(&s, false, false, true, false, 1200000)
               == PICCO_BOOT_SWALLOW);
        assert(picco_boot_swallow_step(&s, true, true, false, true, 1500000)
               == PICCO_BOOT_PASS);
        assert(picco_boot_swallow_step(&s, false, false, true, false, 1700000)
               == PICCO_BOOT_PASS);
    }
    /* First poll up (timer wake): a press inside 3 s is Harry's. */
    {
        picco_boot_swallow_t s = {0};
        assert(picco_boot_swallow_step(&s, false, false, false, false, 500000)
               == PICCO_BOOT_PASS);
        assert(picco_boot_swallow_step(&s, true, true, false, true, 1000000)
               == PICCO_BOOT_PASS);
    }
    /* Held wake press hands over at 3.5 s for hold-to-off. */
    {
        picco_boot_swallow_t s = {0};
        assert(picco_boot_swallow_step(&s, true, true, false, true, 800000)
               == PICCO_BOOT_SWALLOW);
        assert(picco_boot_swallow_step(&s, true, false, false, true, 3400000)
               == PICCO_BOOT_SWALLOW);
        assert(picco_boot_swallow_step(&s, true, false, false, true, 3500000)
               == PICCO_BOOT_HANDOVER);
        assert(picco_boot_swallow_step(&s, false, false, true, false, 4400000)
               == PICCO_BOOT_PASS);
    }
    /* Late first poll (>3 s) with wake press still held: release
     * is swallowed, not handed back as Select/sleep. */
    {
        picco_boot_swallow_t s = {0};
        assert(picco_boot_swallow_step(&s, true, true, false, true, 4000000)
               == PICCO_BOOT_SWALLOW);
        assert(picco_boot_swallow_step(&s, false, false, true, false, 4200000)
               == PICCO_BOOT_SWALLOW);
        assert(picco_boot_swallow_step(&s, true, true, false, true, 4500000)
               == PICCO_BOOT_PASS);
    }
    /* Wake press too short to debounce: raw up, never pressed, no
     * release event -- disarm instead of eating the next press. */
    {
        picco_boot_swallow_t s = {0};
        assert(picco_boot_swallow_step(&s, true, false, false, false, 800000)
               == PICCO_BOOT_SWALLOW);
        assert(picco_boot_swallow_step(&s, false, false, false, false, 900000)
               == PICCO_BOOT_PASS);
        assert(picco_boot_swallow_step(&s, true, true, false, true, 1500000)
               == PICCO_BOOT_PASS);
    }

    /* Safe-mode frontlight: board init applies 0 on a timer wake
     * (quiet wakes stay dark), but safe mode starts interactively,
     * so the escape page must re-light at Harry's saved level --
     * checking only "saved too dim" left it dark whenever saved
     * was >= 30. 0 = leave the board-applied level alone. */
    assert(picco_safe_frontlight_level(80, true) == 80);
    assert(picco_safe_frontlight_level(30, true) == 30);
    assert(picco_safe_frontlight_level(100, true) == 100);
    assert(picco_safe_frontlight_level(80, false) == 0);
    assert(picco_safe_frontlight_level(29, true) == 50);
    assert(picco_safe_frontlight_level(0, false) == 50);
    assert(picco_safe_frontlight_level(255, true) == 100);

    puts("power ok");
    return 0;
}
