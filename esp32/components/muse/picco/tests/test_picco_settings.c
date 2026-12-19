/* Host tests for picco_settings.h pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_settings.c -o /tmp/t && /tmp/t
 */
#include "picco_settings.h"

#include <stdio.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Sleep timeout clamp: choices pass, corrupt u16 caps at 1 h. */
    CHECK(picco_settings_sleep_s_clamp(0) == 0);
    CHECK(picco_settings_sleep_s_clamp(600) == 600);
    CHECK(picco_settings_sleep_s_clamp(3600) == 3600);
    CHECK(picco_settings_sleep_s_clamp(65535) == 3600);
    CHECK(picco_settings_sleep_s_clamp(-30) == 0);

    /* Volume slider stops are 5% each, clamped both ends. */
    CHECK(picco_settings_volume_stop_pct(0) == 0);
    CHECK(picco_settings_volume_stop_pct(1) == 5);
    CHECK(picco_settings_volume_stop_pct(10) == 50);
    CHECK(picco_settings_volume_stop_pct(20) == 100);
    CHECK(picco_settings_volume_stop_pct(21) == 100);
    CHECK(picco_settings_volume_stop_pct(-1) == 0);

    /* Choice rows: only real indices index the table. */
    CHECK(picco_settings_choice_ok(0, 6));
    CHECK(picco_settings_choice_ok(5, 6));
    CHECK(!picco_settings_choice_ok(6, 6));
    CHECK(!picco_settings_choice_ok(-1, 6));
    CHECK(!picco_settings_choice_ok(0, 0));

    /* Night start == end never dims, only when switched on. */
    CHECK(picco_settings_night_never(true, 22 * 60, 22 * 60));
    CHECK(!picco_settings_night_never(true, 22 * 60, 7 * 60));
    CHECK(!picco_settings_night_never(false, 22 * 60, 22 * 60));

    /* Merge after a transient load failure: untouched bytes take the
     * stored value, bytes changed since the snapshot keep the change
     * (even a change back to a stored-looking value is just equal). */
    {
        unsigned char ram[4]  = {0, 3, 1, 0};  /* defaults + size tapped */
        unsigned char snap[4] = {0, 3, 0, 0};  /* RAM after failed load */
        unsigned char stored[4] = {1, 5, 2, 1};
        /* ram[1] == snap[1] here; make the tap explicit below. */
        ram[1] = 4;
        picco_settings_merge_bytes(ram, snap, stored, 4);
        CHECK(ram[0] == 1 && ram[1] == 4 && ram[2] == 1 && ram[3] == 1);
    }

    /* Night window start day: overnight seen after midnight is
     * yesterday's window; same-day windows start today. */
    CHECK(picco_settings_night_window_day_offset(23 * 60, 22 * 60, 7 * 60) == 0);
    CHECK(picco_settings_night_window_day_offset(1 * 60, 22 * 60, 7 * 60) == -1);
    CHECK(picco_settings_night_window_day_offset(6 * 60 + 59, 22 * 60, 7 * 60) == -1);
    CHECK(picco_settings_night_window_day_offset(14 * 60, 13 * 60, 15 * 60) == 0);

    /* Civil days: epoch, leap day, year boundary steps by one. */
    CHECK(picco_settings_days_from_civil(1970, 1, 1) == 0);
    CHECK(picco_settings_days_from_civil(2026, 12, 31) + 1 ==
          picco_settings_days_from_civil(2027, 1, 1));
    CHECK(picco_settings_days_from_civil(2028, 2, 28) + 1 ==
          picco_settings_days_from_civil(2028, 2, 29));
    CHECK(picco_settings_days_from_civil(2028, 2, 29) + 1 ==
          picco_settings_days_from_civil(2028, 3, 1));

    if (failures) printf("%d failures\n", failures);
    else printf("all settings tests passed\n");
    return failures != 0;
}
