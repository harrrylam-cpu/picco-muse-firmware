/* Host tests: Picco clock/NTP/RTC helpers.
 * cc -Wall -Wextra -Werror test_picco_clock.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_clock.h"

static void regs(uint8_t r[7], int sec, int min, int hour, int mday,
                 int wday, int mon, int yy)
{
    /* Plain BCD packer for building register images. */
    int v[7] = {sec, min, hour, mday, wday, mon, yy};
    for (int i = 0; i < 7; i++)
        r[i] = (uint8_t)(((v[i] / 10) << 4) | (v[i] % 10));
    r[4] = (uint8_t)wday;
}

int main(void)
{
    struct tm t;
    uint8_t r[7];

    /* A sane RTC image decodes exactly (2026-12-19 17:38:05 UTC, Sat). */
    regs(r, 5, 38, 17, 19, 6, 12, 26);
    memset(&t, 0, sizeof(t));
    assert(picco_rtc_decode(r, &t));
    assert(t.tm_sec == 5 && t.tm_min == 38 && t.tm_hour == 17);
    assert(t.tm_mday == 19 && t.tm_wday == 6 && t.tm_mon == 11);
    assert(t.tm_year == 126);

    /* VL bit (integrity lost) and century bit (19xx) reject. */
    regs(r, 5, 38, 17, 19, 6, 12, 26); r[0] |= 0x80;
    assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 17, 19, 6, 12, 26); r[5] |= 0x80;
    assert(!picco_rtc_decode(r, &t));

    /* Non-BCD nibbles reject instead of normalizing into a wrong clock. */
    regs(r, 5, 38, 17, 19, 6, 12, 26); r[0] = 0x5A;
    assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 17, 19, 6, 12, 26); r[6] = 0xA6;
    assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 17, 19, 6, 12, 26); r[1] = 0x7F;   /* minute 79 */
    assert(!picco_rtc_decode(r, &t));

    /* Out-of-range fields reject: the old decode fed all of these to
     * timegm(), which happily normalized them. */
    regs(r, 60, 38, 17, 19, 6, 12, 26); assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 60, 17, 19, 6, 12, 26);  assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 24, 19, 6, 12, 26);  assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 17, 0, 6, 12, 26);   assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 17, 32, 6, 12, 26);  assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 17, 19, 7, 12, 26);  assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 17, 19, 6, 0, 26);   assert(!picco_rtc_decode(r, &t));
    regs(r, 5, 38, 17, 19, 6, 13, 26);  assert(!picco_rtc_decode(r, &t));

    /* Real calendar: Feb 29 only in leap years, Apr has 30 days. */
    regs(r, 0, 0, 0, 29, 4, 2, 24); assert(picco_rtc_decode(r, &t));   /* 2024 leap */
    regs(r, 0, 0, 0, 29, 3, 2, 26); assert(!picco_rtc_decode(r, &t));  /* 2026 not */
    regs(r, 0, 0, 0, 29, 2, 2, 0);  assert(picco_rtc_decode(r, &t));   /* 2000 leap */
    regs(r, 0, 0, 0, 31, 2, 4, 26); assert(!picco_rtc_decode(r, &t));  /* Apr 31 */
    regs(r, 0, 0, 0, 31, 0, 1, 26); assert(picco_rtc_decode(r, &t));   /* Jan 31 */

    /* Failure leaves *out untouched. */
    regs(r, 5, 38, 17, 19, 6, 12, 26); r[0] |= 0x80;
    t.tm_year = 777;
    assert(!picco_rtc_decode(r, &t) && t.tm_year == 777);
    assert(!picco_rtc_decode(NULL, &t));
    assert(!picco_rtc_decode(r, NULL));

    /* Write-side validation: no wrap-around casts into the registers. */
    struct tm w = {0};
    w.tm_sec = 5; w.tm_min = 38; w.tm_hour = 17; w.tm_mday = 19;
    w.tm_wday = 6; w.tm_mon = 11; w.tm_year = 126;
    assert(picco_rtc_tm_valid(&w));
    struct tm bad = w; bad.tm_sec = 300;  assert(!picco_rtc_tm_valid(&bad));
    bad = w; bad.tm_year = 99;            assert(!picco_rtc_tm_valid(&bad));  /* 1999 */
    bad = w; bad.tm_year = 200;           assert(!picco_rtc_tm_valid(&bad));  /* 2100 wraps yy */
    bad = w; bad.tm_mon = 12;             assert(!picco_rtc_tm_valid(&bad));
    bad = w; bad.tm_mday = 31; bad.tm_mon = 3; assert(!picco_rtc_tm_valid(&bad));
    assert(!picco_rtc_tm_valid(NULL));

    /* Stale/due: future stamp (clock stepped back) is stale + due. */
    const int64_t now = 1797700000LL;
    assert(picco_clock_stale(now, 0));
    assert(!picco_clock_stale(now, now - 3600));
    assert(!picco_clock_stale(now, now - 48 * 3600));
    assert(picco_clock_stale(now, now - 48 * 3600 - 1));
    assert(picco_clock_stale(now, now + 86400));
    assert(!picco_clock_stale(now, now + 60));        /* slack */
    assert(picco_clock_sync_due(now, 0));
    assert(!picco_clock_sync_due(now, now - 3600));
    assert(picco_clock_sync_due(now, now - 24 * 3600 - 1));
    assert(picco_clock_sync_due(now, now + 86400));

    /* NTP plausibility window. */
    assert(!picco_clock_ntp_plausible(0));
    assert(!picco_clock_ntp_plausible(946684800LL));          /* 2000 */
    assert(picco_clock_ntp_plausible(1797700000LL));          /* 2026 */
    assert(!picco_clock_ntp_plausible(4102444800LL));         /* 2100 */
    assert(!picco_clock_ntp_plausible(-1));

    /* Countdown: unset clock is unknown, not ~20,000 days. */
    assert(picco_clock_countdown_days(now + 86400, 0) == -1);
    assert(picco_clock_countdown_days(now + 86400, 100000) == -1);
    assert(picco_clock_countdown_days(now - 3600, now) == 0);     /* today */
    assert(picco_clock_countdown_days(now - 90000, now) == 0);    /* past */
    assert(picco_clock_countdown_days(now + 3600, now) == 1);     /* tomorrow 00:00 */
    assert(picco_clock_countdown_days(now + 86400, now) == 1);
    assert(picco_clock_countdown_days(now + 86401, now) == 2);
    assert(picco_clock_countdown_days(now + 7 * 86400, now) == 7);

    /* POSIX TZ validation: IANA names and garbage must not silently
     * become a zero-offset zone. */
    assert(picco_tz_valid("PCT7"));
    assert(picco_tz_valid("PST8"));
    assert(picco_tz_valid("PST8PDT,M3.2.0,M11.1.0"));
    assert(picco_tz_valid("PST8PDT,M3.2.0/2,M11.1.0/2"));
    assert(picco_tz_valid("EST5EDT4,J96,J302"));
    assert(picco_tz_valid("CST6CDT,96,302"));
    assert(picco_tz_valid("<-07>7"));
    assert(picco_tz_valid("<+0530>-5:30"));
    assert(picco_tz_valid("NST3:30NDT,M3.2.0,M11.1.0"));
    assert(picco_tz_valid("UTC0"));
    assert(!picco_tz_valid("America/Vancouver"));
    assert(!picco_tz_valid("Vancouver"));
    assert(!picco_tz_valid("PCT"));
    assert(!picco_tz_valid("PC7"));
    assert(!picco_tz_valid("PCT25"));
    assert(!picco_tz_valid("PCT7:60"));
    assert(!picco_tz_valid("PCT7 "));
    assert(!picco_tz_valid(" PCT7"));
    assert(!picco_tz_valid("PST8PDT,M13.2.0,M11.1.0"));
    assert(!picco_tz_valid("PST8PDT,M3.6.0,M11.1.0"));
    assert(!picco_tz_valid("PST8PDT,M3.2.7,M11.1.0"));
    assert(!picco_tz_valid("PST8PDT,J0,J302"));
    assert(!picco_tz_valid("PST8PDT,J366,J302"));
    assert(!picco_tz_valid("PST8PDT,M3.2.0"));
    assert(!picco_tz_valid(""));
    assert(!picco_tz_valid(NULL));

    /* Sleep wake for Timer/Focus: nearest expiry wins; a running
     * clock already expired (it ran out during the sleep-screen
     * wait, whose tick never fires it) wakes in 1 s, not never --
     * 0 meant no wake at all in the <=50% preservation band. */
    assert(picco_clock_next_wake_s(false, 0, false, 0) == 0);
    assert(picco_clock_next_wake_s(true, 600, false, 0) == 600);
    assert(picco_clock_next_wake_s(false, 0, true, 300) == 300);
    assert(picco_clock_next_wake_s(true, 600, true, 300) == 300);
    assert(picco_clock_next_wake_s(true, 0, false, 0) == 1);
    assert(picco_clock_next_wake_s(true, 0, true, 300) == 1);
    assert(picco_clock_next_wake_s(false, 0, true, 0) == 1);
    assert(picco_clock_next_wake_s(true, -5, true, -5) == 1);

    /* Focus remaining is only advanced by pomo_tick, which does not
     * run on the sleep screen: a phase with 30 s left when sleep
     * began, then a 10 min writer/quiet wait, has long expired.
     * Arming/saving from the stale remaining woke Harry 30 s after
     * deep sleep instead of at once (and the tick that did run
     * toasted the transition unseen over the sleep screen, then
     * cycled phases). Effective left subtracts the unticked
     * elapsed; <=0 feeds next_wake's 1 s alarm. */
    assert(picco_clock_pomo_left_s(1500, 0) == 1500);
    assert(picco_clock_pomo_left_s(1500, 60) == 1440);
    assert(picco_clock_pomo_left_s(30, 600) == -570);
    assert(picco_clock_next_wake_s(false, 0, true,
                                   picco_clock_pomo_left_s(30, 600)) == 1);
    assert(picco_clock_pomo_left_s(300, -5) == 300);   /* clock stepped */
    assert(picco_clock_pomo_left_s(0, 10) == -10);

    /* Preserved Timer deadline (invalid-epoch boot): a live
     * replacement timer supersedes it -- keeping it resurrected
     * the old deadline into NVS when the replacement was stopped
     * (hub Timer start/stop never cleared it). Valid epoch +
     * future deadline converts back to live; no epoch or a past
     * deadline keeps it for the next valid boot's toast. */
    assert(picco_clock_preserved_action(0, false, false, 0) ==
           PICCO_CLOCK_PRESERVED_NONE);
    assert(picco_clock_preserved_action(2000000000LL, true, false, 0) ==
           PICCO_CLOCK_PRESERVED_DROP);
    assert(picco_clock_preserved_action(2000000000LL, true, true,
                                        1999999000LL) ==
           PICCO_CLOCK_PRESERVED_DROP);
    assert(picco_clock_preserved_action(2000000000LL, false, true,
                                        1999999000LL) ==
           PICCO_CLOCK_PRESERVED_CONVERT);
    assert(picco_clock_preserved_action(2000000000LL, false, false, 0) ==
           PICCO_CLOCK_PRESERVED_KEEP);
    assert(picco_clock_preserved_action(2000000000LL, false, true,
                                        2000000001LL) ==
           PICCO_CLOCK_PRESERVED_KEEP);

    /* Transient NVS open failure at restore: RAM clock state is a
     * stand-in, so the sleep save must not wipe the stored
     * Timer/Stopwatch/Focus. A missing namespace is a fresh
     * device and stays saveable. */
    assert(!picco_clock_restore_blocks_save(true, false));
    assert(!picco_clock_restore_blocks_save(false, true));
    assert(picco_clock_restore_blocks_save(false, false));

    /* Per-key restore reads: open succeeded but one key get
     * transient-fails -- that key's RAM default must block the
     * save just like an open failure. Stored/absent stay saveable. */
    assert(!picco_clock_key_blocks_save(true, false));
    assert(!picco_clock_key_blocks_save(false, true));
    assert(picco_clock_key_blocks_save(false, false));

    printf("all clock tests passed\n");
    return 0;
}
