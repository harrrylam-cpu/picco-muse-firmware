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
    /* Over-cap corrupt total clamps even with no award. */
    CHECK(picco_dash_xp_add(2000000000, 0) == PICCO_DASH_XP_MAX);
    CHECK(picco_dash_xp_add(2000000000, -5) == PICCO_DASH_XP_MAX);
    CHECK(picco_dash_levels_up(49, 1));
    CHECK(!picco_dash_levels_up(50, 1));
    CHECK(!picco_dash_levels_up(2200, 100));
    /* A reading day + play is meaningful early progress. */
    CHECK(picco_dash_xp_add(0, PICCO_XP_READ_DAY + PICCO_XP_PLAY) > 30);

    /* Care actions: maxed main stat = no XP spam. */
    CHECK(picco_pet_action_useful(PICCO_PET_FEED, 99, 0, 0));
    CHECK(!picco_pet_action_useful(PICCO_PET_FEED, 100, 0, 0));
    CHECK(picco_pet_action_useful(PICCO_PET_PLAY, 0, 99, 0));
    CHECK(!picco_pet_action_useful(PICCO_PET_PLAY, 0, 100, 0));
    CHECK(picco_pet_action_useful(PICCO_PET_NAP, 0, 0, 99));
    CHECK(!picco_pet_action_useful(PICCO_PET_NAP, 0, 0, 100));
    CHECK(!picco_pet_action_useful(99, 0, 0, 0));
    CHECK(!picco_pet_action_useful(PICCO_PET_FEED, 500, 0, 0));  /* junk clamps */

    /* Foods: four distinct tap-to-feed choices, junk clamps. */
    CHECK(PICCO_PET_FOOD_COUNT == 4);
    for (int i = 0; i < PICCO_PET_FOOD_COUNT; i++) {
        const picco_pet_food_t *f = picco_pet_food(i);
        CHECK(f->name[0] && f->say[0] && f->full > 0 && f->happy > 0);
    }
    CHECK(picco_pet_food(3)->full > picco_pet_food(1)->full);   /* soup fills most */
    CHECK(picco_pet_food(2)->happy > picco_pet_food(3)->happy); /* cake happiest */
    CHECK(picco_pet_food(-9) == picco_pet_food(0));
    CHECK(picco_pet_food(99) == picco_pet_food(3));

    /* Decay: hourly steps, floors, cap, never raises a low stat. */
    int hu = 70, ha = 70, en = 80;
    picco_pet_decay(1, &hu, &ha, &en);
    CHECK(hu == 66 && ha == 68 && en == 86);
    hu = 70; ha = 70; en = 80;
    picco_pet_decay(1000, &hu, &ha, &en);   /* capped at 72 h */
    CHECK(hu == 5 && ha == 10 && en == 100);
    hu = 3; ha = 4; en = 50;
    picco_pet_decay(10, &hu, &ha, &en);
    CHECK(hu == 3 && ha == 4 && en == 100); /* floors don't feed him */
    hu = 70; ha = 70; en = 80;
    picco_pet_decay(0, &hu, &ha, &en);
    CHECK(hu == 70 && ha == 70 && en == 80);
    picco_pet_decay(-5, &hu, &ha, &en);
    CHECK(hu == 70 && ha == 70 && en == 80);
    hu = 500; ha = -20; en = 999;
    picco_pet_decay(1, &hu, &ha, &en);
    CHECK(hu == 96 && ha == 0 && en == 100); /* junk clamps first */
    picco_pet_decay(1, NULL, &ha, &en);      /* no crash */

    /* Decay stamp: sane window, future-stamp reset, whole hours. */
    {
        int64_t now = 1797700000LL;   /* 2026-12-19-ish */
        int64_t hours = -1;
        CHECK(picco_pet_clock_sane(now));
        CHECK(!picco_pet_clock_sane(1700000000LL));   /* 2023: unsynced */
        CHECK(!picco_pet_clock_sane(4102444800LL));   /* 2100: bogus */
        CHECK(picco_pet_stamp_action(1700000000LL, now, &hours) ==
              PICCO_PET_STAMP_WAIT);
        CHECK(picco_pet_stamp_action(now, 0, &hours) ==
              PICCO_PET_STAMP_RESET);
        /* A stamp days in the future no longer freezes decay. */
        CHECK(picco_pet_stamp_action(now, now + 6 * 86400, &hours) ==
              PICCO_PET_STAMP_RESET);
        CHECK(picco_pet_stamp_action(now, now + 3601, &hours) ==
              PICCO_PET_STAMP_RESET);
        /* A mere clock step back waits, never decays backwards. */
        CHECK(picco_pet_stamp_action(now, now + 1800, &hours) ==
              PICCO_PET_STAMP_WAIT);
        CHECK(picco_pet_stamp_action(now, now - 1800, &hours) ==
              PICCO_PET_STAMP_WAIT);   /* sub-hour remainder kept */
        CHECK(picco_pet_stamp_action(now, now - 5 * 3600 - 60, &hours) ==
              PICCO_PET_STAMP_DECAY && hours == 5);
        CHECK(picco_pet_stamp_action(now, now - 3600, NULL) ==
              PICCO_PET_STAMP_DECAY);
        /* A pre-2025 stamp is corrupt, not years away: reset
         * instead of flooring dash's stats. */
        CHECK(picco_pet_stamp_action(now, 1000000000LL, &hours) ==
              PICCO_PET_STAMP_RESET);
        CHECK(picco_pet_stamp_action(now, 1735689600LL, &hours) ==
              PICCO_PET_STAMP_DECAY);   /* 2025-01-01: sane, decays */
    }

    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("dashworld tests ok\n");
    return 0;
}
