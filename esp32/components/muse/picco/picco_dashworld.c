/* Dash World pure logic — see picco_dashworld.h. */
#include "picco_dashworld.h"

static const char *const WORLD_NAMES[PICCO_WORLD_COUNT] = {
    "Garden", "Aquarium", "Stars", "Shelf", "Treehouse",
};

/* Cumulative XP per level, index = level - 1. Early levels come
 * fast (a day of reading + play), later ones are a real streak. */
static const int32_t XP_TABLE[PICCO_DASH_MAX_LEVEL] = {
    0, 50, 120, 220, 360, 550, 800, 1150, 1600, 2200,
};

static const char *const ACCESSORIES[PICCO_DASH_MAX_LEVEL] = {
    "", "scarf", "star pin", "cap", "cape",
    "rocket fins", "crown", "halo", "galaxy swirl", "legend aura",
};

int picco_world_clamp(int scene)
{
    if (scene < 0) return 0;
    if (scene >= PICCO_WORLD_COUNT) return PICCO_WORLD_COUNT - 1;
    return scene;
}

const char *picco_world_name(int scene)
{
    return WORLD_NAMES[picco_world_clamp(scene)];
}

int picco_dash_level(int32_t xp)
{
    int level = 1;
    for (int i = 1; i < PICCO_DASH_MAX_LEVEL; i++)
        if (xp >= XP_TABLE[i]) level = i + 1;
    return level;
}

int32_t picco_dash_xp_for_level(int level)
{
    if (level < 1) level = 1;
    if (level > PICCO_DASH_MAX_LEVEL) level = PICCO_DASH_MAX_LEVEL;
    return XP_TABLE[level - 1];
}

int32_t picco_dash_xp_to_next(int32_t xp)
{
    if (xp < 0) xp = 0;   /* junk never inflates the distance */
    int level = picco_dash_level(xp);
    if (level >= PICCO_DASH_MAX_LEVEL) return 0;
    int32_t need = XP_TABLE[level] - xp;
    return need > 0 ? need : 0;
}

int picco_dash_level_pct(int32_t xp)
{
    int level = picco_dash_level(xp);
    if (level >= PICCO_DASH_MAX_LEVEL) return 100;
    int32_t lo = XP_TABLE[level - 1], hi = XP_TABLE[level];
    if (xp <= lo) return 0;
    int pct = (int)((xp - lo) * 100 / (hi - lo));
    return pct > 100 ? 100 : pct;
}

int picco_dash_accessory_id(int level)
{
    if (level < 1) level = 1;
    if (level > PICCO_DASH_MAX_LEVEL) level = PICCO_DASH_MAX_LEVEL;
    return level - 1;
}

const char *picco_dash_accessory(int level)
{
    return ACCESSORIES[picco_dash_accessory_id(level)];
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

picco_world_growth_t picco_world_growth(int streak_days, int level)
{
    int s = clampi(streak_days, 0, 3650);
    int l = clampi(level, 1, PICCO_DASH_MAX_LEVEL);
    picco_world_growth_t g;
    g.plants = clampi(2 + s, 2, 12);
    g.fish = clampi(1 + s / 2 + l / 3, 1, 10);
    g.stars = clampi(6 + s * 2 + l, 6, 40);
    g.books = clampi(4 + s + l, 4, 24);
    g.floors = clampi(1 + l / 3, 1, 4);
    g.leaves = clampi(6 + s + l * 2, 6, 30);
    return g;
}

bool picco_pet_action_useful(int action, int hunger, int happy, int energy)
{
    hunger = clampi(hunger, 0, 100);
    happy = clampi(happy, 0, 100);
    energy = clampi(energy, 0, 100);
    switch (action) {
    case PICCO_PET_FEED: return hunger < 100;
    case PICCO_PET_PLAY: return happy < 100;
    case PICCO_PET_NAP:  return energy < 100;
    default: return false;
    }
}

const picco_pet_food_t *picco_pet_food(int index)
{
    static const picco_pet_food_t foods[PICCO_PET_FOOD_COUNT] = {
        { "Onigiri", "onigiri! my favourite, nom!", 18, 8, 2 },
        { "Orange", "orange! zingy and sweet!", 10, 10, 6 },
        { "Cake", "cake!! best day ever!", 12, 16, -2 },
        { "Soup", "warm soup... cozy tummy", 24, 5, 4 },
    };
    return &foods[clampi(index, 0, PICCO_PET_FOOD_COUNT - 1)];
}

void picco_pet_decay(int64_t hours, int *hunger, int *happy, int *energy)
{
    if (!hunger || !happy || !energy) return;
    int hu = clampi(*hunger, 0, 100);
    int ha = clampi(*happy, 0, 100);
    int en = clampi(*energy, 0, 100);
    if (hours > 0) {
        int64_t h = hours > 72 ? 72 : hours;
        int full = hu - (int)h * 4;
        int glad = ha - (int)h * 2;
        int rest = en + (int)h * 6;
        hu = full < 5 ? (hu < 5 ? hu : 5) : full;
        ha = glad < 10 ? (ha < 10 ? ha : 10) : glad;
        en = rest > 100 ? 100 : rest;
    }
    *hunger = hu;
    *happy = ha;
    *energy = en;
}

bool picco_pet_clock_sane(int64_t now)
{
    /* 2025-01-01 .. 2100-01-01 UTC. */
    return now >= 1735689600LL && now < 4102444800LL;
}

picco_pet_stamp_t picco_pet_stamp_action(int64_t now, int64_t last,
                                         int64_t *hours_out)
{
    if (hours_out) *hours_out = 0;
    if (!picco_pet_clock_sane(now)) return PICCO_PET_STAMP_WAIT;
    if (last <= 0 || last > now + 3600) return PICCO_PET_STAMP_RESET;
    if (now <= last) return PICCO_PET_STAMP_WAIT;
    /* A stamp from before the sane window was never written by a
     * sane clock: corrupt, not "away for years" — resetting loses
     * nothing, decaying would floor dash's stats on junk. */
    if (!picco_pet_clock_sane(last)) return PICCO_PET_STAMP_RESET;
    int64_t hours = (now - last) / 3600;
    if (hours <= 0) return PICCO_PET_STAMP_WAIT;
    if (hours_out) *hours_out = hours;
    return PICCO_PET_STAMP_DECAY;
}

int32_t picco_dash_xp_add(int32_t xp, int award)
{
    /* Clamp both ends even for a zero/negative award: a corrupt
     * over-cap total used to pass straight through and persist. */
    if (xp < 0) xp = 0;
    if (xp > PICCO_DASH_XP_MAX) xp = PICCO_DASH_XP_MAX;
    if (award <= 0) return xp;
    int64_t total = (int64_t)xp + award;
    if (total > PICCO_DASH_XP_MAX) total = PICCO_DASH_XP_MAX;
    return (int32_t)total;
}

bool picco_dash_levels_up(int32_t xp, int award)
{
    return picco_dash_level(picco_dash_xp_add(xp, award)) >
           picco_dash_level(xp);
}
