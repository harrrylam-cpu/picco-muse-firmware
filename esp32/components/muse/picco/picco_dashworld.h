/*
 * BOOX Picco — Dash World: dash's garden / aquarium / constellation /
 * library shelf / treehouse, and dash levelling up (Harry: "dash
 * garden... aquarium/constellation/library shelf/treehouse", "Level
 * up dash / He grows cooler").
 *
 * Pure logic only: no drawing, no NVS, no timers — the hub page in
 * picco_ui.cpp owns those, so this host-tests as-is
 * (tests/test_picco_dashworld.c). XP comes from interacting with
 * dash (tap/feed/play/nap), from reading days (the streak), and the
 * worlds grow with streak days + level: more plants, fish, stars,
 * books, treehouse floors. Levels unlock cooler dash accessories.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PICCO_WORLD_GARDEN = 0,
    PICCO_WORLD_AQUARIUM = 1,
    PICCO_WORLD_STARS = 2,
    PICCO_WORLD_SHELF = 3,
    PICCO_WORLD_TREEHOUSE = 4,
    PICCO_WORLD_COUNT = 5,
};

enum { PICCO_DASH_MAX_LEVEL = 10 };

/* XP saturation cap: awards/loads clamp here, never wrap. */
enum { PICCO_DASH_XP_MAX = 1000000 };

/* XP awards. Reading a day is the big one: dash grows by reading. */
enum {
    PICCO_XP_TAP = 2,
    PICCO_XP_DOUBLE_TAP = 4,
    PICCO_XP_TRIPLE_TAP = 8,
    PICCO_XP_FEED = 5,
    PICCO_XP_PLAY = 8,
    PICCO_XP_NAP = 4,
    PICCO_XP_SCENE = 1,        /* visiting a world (first tap per visit) */
    PICCO_XP_READ_DAY = 25,    /* a new reading day (streak tick) */
};

/* Scene name, clamped: any index maps to a real scene. */
const char *picco_world_name(int scene);
int picco_world_clamp(int scene);

/* Level 1..PICCO_DASH_MAX_LEVEL from total XP. Junk (negative/huge)
 * clamps instead of wrapping. */
int picco_dash_level(int32_t xp);
/* Cumulative XP needed to reach `level` (clamped 1..max). */
int32_t picco_dash_xp_for_level(int level);
/* XP still needed for the next level; 0 at max level. */
int32_t picco_dash_xp_to_next(int32_t xp);
/* Progress through the current level, 0..100 (100 at max). */
int picco_dash_level_pct(int32_t xp);

/* The cooler thing dash wears at this level ("scarf", "crown"...).
 * Level 1 is plain dash: returns "" so the UI can skip the label. */
const char *picco_dash_accessory(int level);
/* Accessory id 0..9 for the renderer (0 = none). */
int picco_dash_accessory_id(int level);

/* World growth from streak days + level, all capped so the scene
 * stays drawable and a huge streak can't overflow the panel. */
typedef struct {
    int plants;    /* garden flowers/plants, 2..12 */
    int fish;      /* aquarium fish, 1..10 */
    int stars;     /* constellation stars, 6..40 */
    int books;     /* shelf books, 4..24 */
    int floors;    /* treehouse floors, 1..4 */
    int leaves;    /* treehouse leaves, 6..30 */
} picco_world_growth_t;
picco_world_growth_t picco_world_growth(int streak_days, int level);

/* Pet care actions (Feed/Play/Nap buttons + swipes). */
enum { PICCO_PET_FEED = 0, PICCO_PET_PLAY = 1, PICCO_PET_NAP = 2 };
/* False when the action's main stat is already maxed (full tummy,
 * happiest, wide awake): the UI says so instead of awarding XP for
 * spamming a button that changes nothing. Junk stats clamp. */
bool picco_pet_action_useful(int action, int hunger, int happy, int energy);
/* Tap-to-feed foods (Harry 2026-12-31: feed game, no news on the pet
 * page). Each food trades tummy/happy/energy differently so the choice
 * matters; junk index clamps to a real food. */
enum { PICCO_PET_FOOD_COUNT = 4 };
typedef struct { const char *name; const char *say; int full, happy, energy; } picco_pet_food_t;
const picco_pet_food_t *picco_pet_food(int index);
/* Away-decay for `hours` whole hours: tummy -4/h (floor 5), happy
 * -2/h (floor 10), energy +6/h resting (cap 100). Floors never
 * RAISE a stat that was already below them. Hours cap at 72 (stats
 * settle within ~2 days); negative hours/stats clamp. */
void picco_pet_decay(int64_t hours, int *hunger, int *happy, int *energy);

/* Decay-stamp sanity. The wall clock is only trusted inside
 * 2025..2099 (the same window NTP/RTC validation uses): a bogus
 * 2024 or 2099 answer must not stamp dash or floor his stats.
 * A stamp more than an hour in the future is corrupt / bad-NTP
 * (it used to freeze decay for up to a week); resetting it to now
 * loses at most the stepped-back span. A stamp up to an hour
 * ahead is a mere clock step: wait, never decay backwards. */
bool picco_pet_clock_sane(int64_t now);
typedef enum {
    PICCO_PET_STAMP_WAIT = 0,   /* clock insane, sub-hour, or stepped back */
    PICCO_PET_STAMP_RESET,      /* no/corrupt stamp: start from now */
    PICCO_PET_STAMP_DECAY,      /* *hours_out whole hours elapsed */
} picco_pet_stamp_t;
picco_pet_stamp_t picco_pet_stamp_action(int64_t now, int64_t last,
                                         int64_t *hours_out);

/* Add XP with saturation; returns the new total. */
int32_t picco_dash_xp_add(int32_t xp, int award);
/* True when adding `award` crosses into a higher level. */
bool picco_dash_levels_up(int32_t xp, int award);

#ifdef __cplusplus
}
#endif
