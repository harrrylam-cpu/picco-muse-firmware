/* Host tests for picco_dashworld.c pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_dashworld.c \
 *      ../picco_dashworld.c -o /tmp/t && /tmp/t
 */
#include "picco_dashworld.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Scenes: five worlds, clamped lookup. */
    CHECK(PICCO_WORLD_COUNT == 5);
    for (int i = 0; i < PICCO_WORLD_COUNT; i++)
        CHECK(picco_world_name(i)[0]);
    CHECK(strcmp(picco_world_name(PICCO_WORLD_GARDEN), "Garden") == 0);
    CHECK(strcmp(picco_world_name(PICCO_WORLD_TREEHOUSE), "Treehouse") == 0);
    CHECK(picco_world_clamp(-3) == 0);
    CHECK(picco_world_clamp(99) == PICCO_WORLD_COUNT - 1);

    /* Levels: thresholds exact, junk clamps. */
    CHECK(picco_dash_level(0) == 1);
    CHECK(picco_dash_level(49) == 1);
    CHECK(picco_dash_level(50) == 2);
    CHECK(picco_dash_level(119) == 2);
    CHECK(picco_dash_level(120) == 3);
    CHECK(picco_dash_level(2200) == PICCO_DASH_MAX_LEVEL);
    CHECK(picco_dash_level(1000000) == PICCO_DASH_MAX_LEVEL);
    CHECK(picco_dash_level(-50) == 1);
    for (int l = 1; l <= PICCO_DASH_MAX_LEVEL; l++)
        CHECK(picco_dash_level(picco_dash_xp_for_level(l)) == l);
    CHECK(picco_dash_xp_for_level(0) == 0);
    CHECK(picco_dash_xp_for_level(99) ==
          picco_dash_xp_for_level(PICCO_DASH_MAX_LEVEL));

    /* Progress + to-next. */
    CHECK(picco_dash_xp_to_next(0) == 50);
    CHECK(picco_dash_xp_to_next(49) == 1);
    CHECK(picco_dash_xp_to_next(2200) == 0);
    CHECK(picco_dash_xp_to_next(-50) == 50);   /* junk clamps to 0 XP */
    CHECK(picco_dash_xp_to_next(PICCO_DASH_XP_MAX) == 0);
    CHECK(picco_dash_level_pct(0) == 0);
    CHECK(picco_dash_level_pct(25) == 50);
    CHECK(picco_dash_level_pct(50) == 0);
    CHECK(picco_dash_level_pct(2200) == 100);
    CHECK(picco_dash_level_pct(-10) == 0);

    /* Accessories: plain at 1, cooler every level, unique names. */
    CHECK(picco_dash_accessory(1)[0] == '\0');
    CHECK(picco_dash_accessory_id(1) == 0);
    for (int l = 2; l <= PICCO_DASH_MAX_LEVEL; l++) {
        CHECK(picco_dash_accessory(l)[0]);
        CHECK(picco_dash_accessory_id(l) == l - 1);
        for (int m = 2; m < l; m++)
            CHECK(strcmp(picco_dash_accessory(l),
                         picco_dash_accessory(m)) != 0);
    }
    CHECK(picco_dash_accessory(99)[0]);
    CHECK(picco_dash_accessory(-1)[0] == '\0');

    /* Growth: starts small, grows with streak, caps hard. */
    picco_world_growth_t g0 = picco_world_growth(0, 1);
    CHECK(g0.plants == 2 && g0.fish == 1 && g0.stars >= 6);
    CHECK(g0.books >= 4 && g0.floors == 1);
    picco_world_growth_t g7 = picco_world_growth(7, 3);
    CHECK(g7.plants > g0.plants && g7.fish > g0.fish);
    CHECK(g7.stars > g0.stars && g7.books > g0.books);
    picco_world_growth_t gmax = picco_world_growth(3650, 10);
    CHECK(gmax.plants == 12 && gmax.fish == 10 && gmax.stars == 40);
    CHECK(gmax.books == 24 && gmax.floors == 4 && gmax.leaves == 30);
    picco_world_growth_t gjunk = picco_world_growth(-100, -5);
    CHECK(gjunk.plants >= 2 && gjunk.fish >= 1 && gjunk.floors >= 1);
    /* Monotonic in streak. */
    int prev = 0;
    for (int s = 0; s <= 30; s++) {
        int total = picco_world_growth(s, 5).plants +
                    picco_world_growth(s, 5).stars;
        CHECK(total >= prev);
        prev = total;
    }

    /* XP add: saturates, never wraps or goes negative. */
    CHECK(picco_dash_xp_add(0, PICCO_XP_READ_DAY) == 25);
    CHECK(picco_dash_xp_add(999999, 100) == PICCO_DASH_XP_MAX);
    CHECK(picco_dash_xp_add(-5, 10) == 10);
    CHECK(picco_dash_xp_add(100, 0) == 100);
    CHECK(picco_dash_xp_add(100, -3) == 100);
    CHECK(picco_dash_levels_up(49, 1));
    CHECK(!picco_dash_levels_up(50, 1));
    CHECK(!picco_dash_levels_up(2200, 100));
    /* A reading day + play is meaningful early progress. */
    CHECK(picco_dash_xp_add(0, PICCO_XP_READ_DAY + PICCO_XP_PLAY) > 30);

    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("dashworld tests ok\n");
    return 0;
}
