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

int32_t picco_dash_xp_add(int32_t xp, int award)
{
    if (award <= 0) return xp < 0 ? 0 : xp;
    int64_t total = (int64_t)(xp < 0 ? 0 : xp) + award;
    if (total > PICCO_DASH_XP_MAX) total = PICCO_DASH_XP_MAX;
    return (int32_t)total;
}

bool picco_dash_levels_up(int32_t xp, int award)
{
    return picco_dash_level(picco_dash_xp_add(xp, award)) >
           picco_dash_level(xp);
}
