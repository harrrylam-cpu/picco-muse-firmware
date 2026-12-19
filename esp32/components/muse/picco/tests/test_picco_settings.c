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

    if (failures) printf("%d failures\n", failures);
    else printf("all settings tests passed\n");
    return failures != 0;
}
