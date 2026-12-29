/* Host tests: sleep wake-budget policy.
 * cc -Wall -Wextra -Werror test_picco_sleep_policy.c */
#include <assert.h>
#include <stdio.h>
#include "../picco_sleep_policy.h"

int main(void)
{
    /* Plugged in: full activity at any charge. */
    assert(picco_sleep_wake_minutes(true, 5, 3400, 60) == 60);
    assert(picco_sleep_wake_minutes(true, 100, 4200, 30) == 30);
    assert(picco_sleep_quiet_work_ok(true, 5, 3400));
    /* Above 55: settings cadence. */
    assert(picco_sleep_wake_minutes(false, 100, 4100, 60) == 60);
    assert(picco_sleep_wake_minutes(false, 56, 3850, 30) == 30);
    /* Hysteresis band 51-55: stretch to 6 h, never shorten. */
    assert(picco_sleep_wake_minutes(false, 55, 3800, 30) == 360);
    assert(picco_sleep_wake_minutes(false, 51, 3780, 60) == 360);
    assert(picco_sleep_wake_minutes(false, 53, 3800, 720) == 720);
    /* At/below 50: preservation, no timer wake. */
    assert(picco_sleep_wake_minutes(false, 50, 3760, 60) == 0);
    assert(picco_sleep_wake_minutes(false, 20, 3650, 30) == 0);
    assert(!picco_sleep_quiet_work_ok(false, 50, 3760));
    assert(picco_sleep_quiet_work_ok(false, 51, 3780));
    /* Voltage overrides a lying pct. */
    assert(picco_sleep_wake_minutes(false, 90, 3450, 60) == 0);
    assert(picco_sleep_wake_minutes(false, 90, 3600, 60) == 360);
    assert(!picco_sleep_quiet_work_ok(false, 90, 3600));
    /* No pct: voltage estimate; unknown gauge: rare only. */
    assert(picco_sleep_wake_minutes(false, -1, 4000, 60) == 60);
    assert(picco_sleep_wake_minutes(false, -1, 3820, 60) == 360);
    assert(picco_sleep_wake_minutes(false, -1, 3700, 60) == 0);
    assert(picco_sleep_wake_minutes(false, -1, 0, 60) == 360);
    assert(picco_sleep_wake_minutes(false, -1, 2222, 60) == 360); /* bogus mV */
    assert(picco_sleep_quiet_work_ok(false, -1, 0));
    assert(!picco_sleep_quiet_work_ok(false, -1, 3700));
    /* Hourly news (Harry): plugged or >50% wakes at least hourly,
     * whatever autosync says; band included; <=50% preservation. */
    assert(picco_sleep_news_wake_minutes(true, 5, 3400, 360) == 60);
    assert(picco_sleep_news_wake_minutes(true, 100, 4200, 30) == 30);
    assert(picco_sleep_news_wake_minutes(false, 100, 4100, 360) == 60);
    assert(picco_sleep_news_wake_minutes(false, 56, 3850, 180) == 60);
    assert(picco_sleep_news_wake_minutes(false, 55, 3800, 360) == 60);
    assert(picco_sleep_news_wake_minutes(false, 51, 3780, 60) == 60);
    assert(picco_sleep_news_wake_minutes(false, 51, 3780, 30) == 30);
    assert(picco_sleep_news_wake_minutes(false, 50, 3760, 60) == 0);
    assert(picco_sleep_news_wake_minutes(false, 20, 3650, 60) == 0);
    /* Preservation beats the sagging-voltage check-in. */
    assert(picco_sleep_news_wake_minutes(false, 20, 3600, 60) == 0);
    assert(picco_sleep_news_wake_minutes(false, 50, 3600, 60) == 0);
    /* Lying/sagging gauge: no hourly wakes it cannot justify. */
    assert(picco_sleep_news_wake_minutes(false, 90, 3450, 60) == 0);
    assert(picco_sleep_news_wake_minutes(false, 90, 3600, 60) == 360);
    /* No pct: voltage estimate above 50% is hourly, below is not. */
    assert(picco_sleep_news_wake_minutes(false, -1, 4000, 360) == 60);
    assert(picco_sleep_news_wake_minutes(false, -1, 3820, 360) == 60);
    assert(picco_sleep_news_wake_minutes(false, -1, 3700, 60) == 0);
    /* No pct + sagging voltage is preservation, not a 6 h check-in:
     * the voltage estimate (<=3780) must win over the sagging branch,
     * which only applies when a pct claim exists to distrust. */
    assert(picco_sleep_news_wake_minutes(false, -1, 3600, 60) == 0);
    assert(picco_sleep_news_wake_minutes(false, -1, 3500, 60) == 0);
    assert(picco_sleep_news_wake_minutes(false, -1, 0, 60) == 360);
    assert(picco_sleep_news_wake_minutes(false, 100, 4100, 0) == 0);
    /* No wake wanted stays no wake. */
    assert(picco_sleep_wake_minutes(false, 100, 4100, 0) == 0);
    assert(picco_sleep_wake_minutes(true, 100, 4100, 0) == 0);
    /* Quiet OTA decoupled from autosync: plugged (incl. night
     * charging, night_blocked false) or >55% may update on any
     * quiet wake; band/preservation/night-unplugged may not. */
    assert(picco_sleep_quiet_ota_ok(true, 5, 3400, false));
    assert(picco_sleep_quiet_ota_ok(true, 100, 4200, false));
    assert(picco_sleep_quiet_ota_ok(false, 56, 3900, false));
    assert(picco_sleep_quiet_ota_ok(false, 100, 4100, false));
    assert(!picco_sleep_quiet_ota_ok(false, 55, 3850, false));
    assert(!picco_sleep_quiet_ota_ok(false, 51, 3800, false));
    assert(!picco_sleep_quiet_ota_ok(false, 50, 3760, false));
    assert(!picco_sleep_quiet_ota_ok(false, 90, 3600, false)); /* sagging */
    assert(!picco_sleep_quiet_ota_ok(false, 90, 4000, true));  /* night */
    assert(!picco_sleep_quiet_ota_ok(true, 90, 4000, true));
    assert(picco_sleep_quiet_ota_ok(false, -1, 4000, false));
    assert(!picco_sleep_quiet_ota_ok(false, -1, 3820, false));
    assert(!picco_sleep_quiet_ota_ok(false, -1, 0, false));
    /* Full sequence: plugged or >55%; unknown pct needs mv>3850,
     * so a gauge-less band-voltage wake stays news-only. */
    assert(picco_sleep_quiet_full_ok(true, 5, 3400));
    assert(picco_sleep_quiet_full_ok(false, 56, 3900));
    assert(!picco_sleep_quiet_full_ok(false, 55, 3850));
    assert(!picco_sleep_quiet_full_ok(false, 51, 3800));
    assert(picco_sleep_quiet_full_ok(false, -1, 4000));
    assert(!picco_sleep_quiet_full_ok(false, -1, 3820));
    assert(!picco_sleep_quiet_full_ok(false, -1, 3850));
    assert(!picco_sleep_quiet_full_ok(false, -1, 0));
    /* Sagging voltage beats a high pct claim, same as quiet_work_ok:
     * full must never be true while work is false. */
    assert(!picco_sleep_quiet_full_ok(false, 90, 3600));
    assert(picco_sleep_quiet_full_ok(false, 90, 3900));
    /* Final wake merge: a Timer/Focus alarm beats a later policy
     * wake and stands alone in preservation; safe mode drops every
     * policy wake but keeps Harry's alarm (keep-page sleep already
     * armed it there, other styles slept through it). */
    assert(picco_sleep_final_wake_us(false, 3600000000ULL, 0) ==
           3600000000ULL);
    assert(picco_sleep_final_wake_us(false, 3600000000ULL, 600000000ULL) ==
           600000000ULL);
    assert(picco_sleep_final_wake_us(false, 600000000ULL, 3600000000ULL) ==
           600000000ULL);
    assert(picco_sleep_final_wake_us(false, 0, 600000000ULL) ==
           600000000ULL);
    assert(picco_sleep_final_wake_us(false, 0, 0) == 0);
    assert(picco_sleep_final_wake_us(true, 3600000000ULL, 600000000ULL) ==
           600000000ULL);
    assert(picco_sleep_final_wake_us(true, 3600000000ULL, 0) == 0);
    assert(picco_sleep_final_wake_us(true, 0, 600000000ULL) ==
           600000000ULL);
    /* Planned quiet work that cannot start (news preload start
     * keeps failing, sync already fresh, sync start refused)
     * falls back to an OTA-only check instead of sleeping, or a
     * persistent start failure starves updates every wake. Only
     * with Wi-Fi up (OTA needs it) and the quiet-OTA bar met. */
    assert(picco_sleep_quiet_ota_fallback(true, true, 5, 3400, false));
    assert(picco_sleep_quiet_ota_fallback(true, false, 90, 4000, false));
    assert(!picco_sleep_quiet_ota_fallback(false, true, 5, 3400, false));
    assert(!picco_sleep_quiet_ota_fallback(true, false, 55, 3850, false));
    assert(!picco_sleep_quiet_ota_fallback(true, false, 50, 3760, false));
    assert(!picco_sleep_quiet_ota_fallback(true, false, 90, 4000, true));
    assert(picco_sleep_quiet_cap_s(false) == 600);
    assert(picco_sleep_quiet_cap_s(true) == 1200);
    /* Quiet timer wake: timer must be the sole cause. A Power
     * (ext0) press coinciding with the timer sets both bits and
     * must start interactively, not swallow Harry's press. */
    assert(picco_sleep_quiet_timer_wake(1u << 3, 1u << 3));
    assert(!picco_sleep_quiet_timer_wake((1u << 3) | (1u << 2), 1u << 3));
    assert(!picco_sleep_quiet_timer_wake(1u << 2, 1u << 3));
    assert(!picco_sleep_quiet_timer_wake(0, 1u << 3));
    assert(!picco_sleep_quiet_timer_wake(0, 0));
    puts("sleep policy ok");
    return 0;
}
