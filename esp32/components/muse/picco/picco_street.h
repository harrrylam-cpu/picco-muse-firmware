/* Street RPG pure logic: a friendly tap-only text RPG. Dash the
 * hero roams six locations (alleys, train yard, market, clinic,
 * gym, library), trains/works/busks/studies, spars with rival
 * dash, buys gear, finishes quests, and sleeps to refill energy.
 * Turn combat with jab / big swing / guard / flee. Nobody dies:
 * losing wakes dash at the clinic. Deterministic from the seed.
 * Header-only, host-tested. Generic; no borrowed IP. */
#ifndef PICCO_STREET_LOGIC_H
#define PICCO_STREET_LOGIC_H

#include <stdint.h>
#include <string.h>

#define PICCO_ST_LOCS 6
#define PICCO_ST_GEAR 4        /* weapon, coat, shoes, charm */
#define PICCO_ST_GEAR_MAX 3    /* tiers per slot */
#define PICCO_ST_SAVE_MAX 256

enum {
    PICCO_ST_ALLEYS = 0,
    PICCO_ST_YARD,             /* train yard */
    PICCO_ST_MARKET,
    PICCO_ST_CLINIC,
    PICCO_ST_GYM,
    PICCO_ST_LIBRARY,
};
static const char *const PICCO_ST_LOC_NAMES[PICCO_ST_LOCS] = {
    "ALLEYS", "TRAIN YARD", "MARKET", "CLINIC", "GYM", "LIBRARY",
};
/* Four tap actions per location (slot 3 is sleep/shop). */
static const char *const PICCO_ST_ACT_NAMES[PICCO_ST_LOCS][4] = {
    {"EXPLORE", "FIGHT", "BENCH REST", "SLEEP"},
    {"WORK SHIFT", "FIGHT", "SEARCH CRATES", "SLEEP"},
    {"BUSK", "WORK STALL", "EXPLORE", "SHOP"},
    {"HEAL", "REST", "VOLUNTEER", "SLEEP"},
    {"TRAIN STR", "TRAIN DEF", "SPAR", "SLEEP"},
    {"STUDY", "SHELVE BOOKS", "EXPLORE", "SLEEP"},
};
static const char *const PICCO_ST_GEAR_NAMES[PICCO_ST_GEAR] = {
    "WEAPON", "COAT", "SHOES", "CHARM",
};
static const char *const PICCO_ST_GEAR_TIERS[PICCO_ST_GEAR][4] = {
    {"FISTS", "STICK", "BAT", "GOLD BAT"},
    {"HOODIE", "JACKET", "PARKA", "GOLD PARKA"},
    {"SNEAKERS", "RUNNERS", "SPRINTS", "GOLD SPRINTS"},
    {"LUCKY PENNY", "CLOVER", "HORSESHOE", "GOLD CLOVER"},
};
static const int16_t PICCO_ST_GEAR_COST[4] = {0, 40, 120, 300};

/* Quest kinds cycle; need/reward scale with quests done. */
enum {
    PICCO_ST_Q_EXPLORE = 0,
    PICCO_ST_Q_WIN,
    PICCO_ST_Q_WORK,
    PICCO_ST_Q_TRAIN,
};
static const char *const PICCO_ST_QUEST_NAMES[4] = {
    "EXPLORE THE CITY", "WIN SPARS", "DO HONEST WORK", "TRAIN AND STUDY",
};

/* Rival dash foes, weakest first; tier picked by place + level. */
#define PICCO_ST_FOES 8
static const char *const PICCO_ST_FOE_NAMES[PICCO_ST_FOES] = {
    "PIGEON DASH", "STRAY DASH", "BUSKER DASH", "PORTER DASH",
    "BOXER DASH", "COACH DASH", "CHAMP DASH", "LEGEND DASH",
};

/* What just happened, for the UI log line. */
enum {
    PICCO_ST_EV_NONE = 0,
    PICCO_ST_EV_EXPLORE, PICCO_ST_EV_WORK, PICCO_ST_EV_TRAIN,
    PICCO_ST_EV_HEAL, PICCO_ST_EV_REST, PICCO_ST_EV_FIGHT_START,
    PICCO_ST_EV_HIT, PICCO_ST_EV_MISS, PICCO_ST_EV_GUARD,
    PICCO_ST_EV_FLEE, PICCO_ST_EV_WIN, PICCO_ST_EV_LOSE,
    PICCO_ST_EV_SLEEP, PICCO_ST_EV_SHOP, PICCO_ST_EV_BUY,
    PICCO_ST_EV_QUEST, PICCO_ST_EV_LEVEL, PICCO_ST_EV_REFUSED,
};

typedef struct {
    uint32_t rng;
    int16_t day, level, xp;
    int16_t hp, maxhp, energy, maxenergy;
    int32_t cash;
    int16_t str, def, spd;
    uint8_t loc;
    uint8_t gear[PICCO_ST_GEAR];
    uint8_t quest_kind, quest_prog;
    int16_t quests_done, wins, losses, actions;
    uint8_t in_combat, in_shop, guarding;
    uint8_t foe;               /* index into foe table */
    int16_t foe_hp, foe_maxhp;
    /* Last-event report for the UI. */
    uint8_t last_event;
    int16_t last_cash, last_xp, last_hp, last_dmg, last_taken;
} picco_street_t;

static uint32_t picco_street_rand(picco_street_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}
static int picco_street_roll(picco_street_t *g, int n)
{
    return n > 0 ? (int)(picco_street_rand(g) % (uint32_t)n) : 0;
}

static void picco_street_clear_report(picco_street_t *g)
{
    g->last_cash = g->last_xp = g->last_hp = 0;
    g->last_dmg = g->last_taken = 0;
}

static int picco_street_xp_need(const picco_street_t *g)
{
    return 40 * g->level;
}

static void picco_street_gain_xp(picco_street_t *g, int amount)
{
    if (amount <= 0) return;
    amount += amount * g->gear[3] / 10;      /* charm bonus */
    g->xp = (int16_t)(g->xp + amount);
    g->last_xp = (int16_t)(g->last_xp + amount);
    while (g->xp >= picco_street_xp_need(g)) {
        g->xp = (int16_t)(g->xp - picco_street_xp_need(g));
        g->level++;
        g->maxhp = (int16_t)(30 + 6 * (g->level - 1));
        g->maxenergy = (int16_t)(20 + 2 * (g->level - 1));
        if (g->maxenergy > 40) g->maxenergy = 40;
        g->hp = g->maxhp;                    /* level-up refresh */
        g->energy = g->maxenergy;
        g->str++; g->def++;
        g->last_event = PICCO_ST_EV_LEVEL;
    }
}

static int picco_street_quest_need(const picco_street_t *g)
{
    return 3 + (g->quests_done % 4);
}

static void picco_street_quest_progress(picco_street_t *g, int kind)
{
    if (kind != g->quest_kind) return;
    g->quest_prog++;
    if (g->quest_prog >= picco_street_quest_need(g)) {
        int reward = 25 + 15 * g->quests_done;
        g->quests_done++;
        g->quest_kind = (uint8_t)(g->quests_done % 4);
        g->quest_prog = 0;
        g->cash += reward;
        g->last_cash = (int16_t)(g->last_cash + reward);
        g->last_event = PICCO_ST_EV_QUEST;
        picco_street_gain_xp(g, 15);
    }
}

static void picco_street_init(picco_street_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x57EE7u;
    g->day = 1; g->level = 1;
    g->maxhp = g->hp = 30;
    g->maxenergy = g->energy = 20;
    g->cash = 25;
    g->str = 5; g->def = 2; g->spd = 3;
    g->loc = PICCO_ST_ALLEYS;
    g->quest_kind = PICCO_ST_Q_EXPLORE;
    g->last_event = PICCO_ST_EV_NONE;
}

static int picco_street_travel(picco_street_t *g, int loc)
{
    if (loc < 0 || loc >= PICCO_ST_LOCS) return 0;
    if (g->in_combat || g->in_shop) return 0;
    g->loc = (uint8_t)loc;
    return 1;
}

static int picco_street_sleep(picco_street_t *g)
{
    if (g->in_combat) return 0;
    picco_street_clear_report(g);
    g->in_shop = 0;
    g->day++;
    g->energy = g->maxenergy;
    int heal = g->maxhp / 2;
    if (g->hp + heal > g->maxhp) heal = g->maxhp - g->hp;
    g->hp = (int16_t)(g->hp + heal);
    g->last_hp = (int16_t)heal;
    g->last_event = PICCO_ST_EV_SLEEP;
    return 1;
}

/* Foe stats scale with tier; tier from place + hero level. */
static int picco_street_foe_tier(const picco_street_t *g)
{
    int base = g->loc == PICCO_ST_GYM ? 3
             : g->loc == PICCO_ST_YARD ? 1 : 0;
    int tier = base + (g->level - 1) / 2;
    if (tier > PICCO_ST_FOES - 1) tier = PICCO_ST_FOES - 1;
    return tier;
}
static int picco_street_foe_atk(const picco_street_t *g)
{
    return 5 + g->foe * 2;
}

static int picco_street_start_fight(picco_street_t *g)
{
    if (g->energy < 4) return 0;
    g->energy = (int16_t)(g->energy - 4);
    g->foe = (uint8_t)picco_street_foe_tier(g);
    g->foe_maxhp = g->foe_hp =
        (int16_t)(18 + g->foe * 9 + picco_street_roll(g, 6));
    g->in_combat = 1;
    g->guarding = 0;
    g->last_event = PICCO_ST_EV_FIGHT_START;
    return 1;
}

/* Explore: a friendly random event. Always some reward. */
static void picco_street_explore(picco_street_t *g)
{
    int roll = picco_street_roll(g, 5);
    g->last_event = PICCO_ST_EV_EXPLORE;
    if (roll == 0) {                         /* found coins */
        int c = 4 + picco_street_roll(g, 10) + g->level;
        g->cash += c; g->last_cash = (int16_t)c;
    } else if (roll == 1) {                  /* kind stranger */
        picco_street_gain_xp(g, 6);
    } else if (roll == 2) {                  /* snack cart */
        int heal = 5 + picco_street_roll(g, 5);
        if (g->hp + heal > g->maxhp) heal = g->maxhp - g->hp;
        g->hp = (int16_t)(g->hp + heal);
        g->last_hp = (int16_t)heal;
    } else if (roll == 3) {                  /* shortcut lore */
        picco_street_gain_xp(g, 4);
        int c = 2 + picco_street_roll(g, 5);
        g->cash += c; g->last_cash = (int16_t)c;
    } else {                                 /* helped a neighbour */
        int c = 6 + picco_street_roll(g, 8);
        g->cash += c; g->last_cash = (int16_t)c;
        picco_street_gain_xp(g, 3);
    }
    picco_street_quest_progress(g, PICCO_ST_Q_EXPLORE);
}

/* One of the four location actions. Returns 1 if it happened. */
static int picco_street_action(picco_street_t *g, int act)
{
    if (act < 0 || act > 3 || g->in_combat || g->in_shop) return 0;
    picco_street_clear_report(g);
    g->last_event = PICCO_ST_EV_NONE;

    if (act == 3 && g->loc == PICCO_ST_MARKET) {
        g->in_shop = 1;
        g->last_event = PICCO_ST_EV_SHOP;
        return 1;
    }
    if (act == 3) return picco_street_sleep(g);

    /* Energy costs per action slot; clinic heal is cash instead. */
    int cost = 3;
    if (g->loc == PICCO_ST_CLINIC && act == 0) cost = 0;
    if (act == 1 && (g->loc == PICCO_ST_ALLEYS ||
                     g->loc == PICCO_ST_YARD ||
                     g->loc == PICCO_ST_GYM)) cost = 4;   /* fight */
    if (act == 0 && g->loc == PICCO_ST_YARD) cost = 4;    /* work */
    if (act == 1 && g->loc == PICCO_ST_MARKET) cost = 4;  /* stall */
    if (act == 1 && g->loc == PICCO_ST_LIBRARY) cost = 4; /* shelve */
    if (act == 2 && g->loc == PICCO_ST_CLINIC) cost = 4;  /* volunteer */
    if (g->loc == PICCO_ST_GYM && act < 2) cost = 4;      /* train */
    if (act == 2 && g->loc == PICCO_ST_ALLEYS) cost = 2;  /* bench */
    if (act == 1 && g->loc == PICCO_ST_CLINIC) cost = 2;  /* rest */
    if (g->energy < cost) {
        g->last_event = PICCO_ST_EV_REFUSED;
        return 0;
    }

    switch (g->loc) {
    case PICCO_ST_ALLEYS:
        if (act == 1) { g->actions++; return picco_street_start_fight(g); }
        g->energy = (int16_t)(g->energy - cost);
        if (act == 0) picco_street_explore(g);
        else {                               /* bench rest */
            int heal = 6;
            if (g->hp + heal > g->maxhp) heal = g->maxhp - g->hp;
            g->hp = (int16_t)(g->hp + heal);
            g->last_hp = (int16_t)heal;
            g->last_event = PICCO_ST_EV_REST;
        }
        break;
    case PICCO_ST_YARD:
        if (act == 1) { g->actions++; return picco_street_start_fight(g); }
        g->energy = (int16_t)(g->energy - cost);
        if (act == 0) {                      /* work shift */
            int c = 14 + picco_street_roll(g, 8) + g->level * 2;
            g->cash += c; g->last_cash = (int16_t)c;
            g->last_event = PICCO_ST_EV_WORK;
            picco_street_quest_progress(g, PICCO_ST_Q_WORK);
            picco_street_gain_xp(g, 4);
        } else picco_street_explore(g);      /* search crates */
        break;
    case PICCO_ST_MARKET:
        g->energy = (int16_t)(g->energy - cost);
        if (act == 0) {                      /* busk */
            int c = 5 + picco_street_roll(g, 10);
            g->cash += c; g->last_cash = (int16_t)c;
            g->last_event = PICCO_ST_EV_WORK;
            picco_street_gain_xp(g, 3);
            picco_street_quest_progress(g, PICCO_ST_Q_WORK);
        } else if (act == 1) {               /* work stall */
            int c = 12 + picco_street_roll(g, 8) + g->level;
            g->cash += c; g->last_cash = (int16_t)c;
            g->last_event = PICCO_ST_EV_WORK;
            picco_street_quest_progress(g, PICCO_ST_Q_WORK);
            picco_street_gain_xp(g, 4);
        } else picco_street_explore(g);
        break;
    case PICCO_ST_CLINIC:
        if (act == 0) {                      /* heal for cash */
            int missing = g->maxhp - g->hp;
            if (missing <= 0) {
                g->last_event = PICCO_ST_EV_REFUSED;
                return 0;
            }
            int price = missing / 2;
            if (price < 5) price = 5;
            if (g->cash < price) {
                g->last_event = PICCO_ST_EV_REFUSED;
                return 0;
            }
            g->cash -= price;
            g->last_cash = (int16_t)(-price);
            g->hp = g->maxhp;
            g->last_hp = (int16_t)missing;
            g->last_event = PICCO_ST_EV_HEAL;
            break;
        }
        g->energy = (int16_t)(g->energy - cost);
        if (act == 1) {                      /* rest */
            int heal = 10;
            if (g->hp + heal > g->maxhp) heal = g->maxhp - g->hp;
            g->hp = (int16_t)(g->hp + heal);
            g->last_hp = (int16_t)heal;
            g->last_event = PICCO_ST_EV_REST;
        } else {                             /* volunteer */
            int c = 6 + picco_street_roll(g, 6);
            g->cash += c; g->last_cash = (int16_t)c;
            g->last_event = PICCO_ST_EV_WORK;
            picco_street_gain_xp(g, 7);
            picco_street_quest_progress(g, PICCO_ST_Q_WORK);
        }
        break;
    case PICCO_ST_GYM:
        if (act == 2) { g->actions++; return picco_street_start_fight(g); }
        g->energy = (int16_t)(g->energy - cost);
        if (act == 0) g->str++;
        else g->def++;
        g->last_event = PICCO_ST_EV_TRAIN;
        picco_street_gain_xp(g, 6);
        picco_street_quest_progress(g, PICCO_ST_Q_TRAIN);
        break;
    default:                                 /* library */
        g->energy = (int16_t)(g->energy - cost);
        if (act == 0) {                      /* study */
            g->last_event = PICCO_ST_EV_TRAIN;
            picco_street_gain_xp(g, 12);
            picco_street_quest_progress(g, PICCO_ST_Q_TRAIN);
        } else if (act == 1) {               /* shelve books */
            int c = 10 + picco_street_roll(g, 6);
            g->cash += c; g->last_cash = (int16_t)c;
            g->last_event = PICCO_ST_EV_WORK;
            picco_street_gain_xp(g, 6);
            picco_street_quest_progress(g, PICCO_ST_Q_WORK);
        } else picco_street_explore(g);
        break;
    }
    g->actions++;
    return 1;
}

/* Combat move: 0 jab, 1 big swing, 2 guard, 3 flee. */
static int picco_street_combat(picco_street_t *g, int move)
{
    if (!g->in_combat || move < 0 || move > 3) return 0;
    picco_street_clear_report(g);
    g->actions++;

    if (move == 3) {                         /* flee */
        int chance = 55 + g->spd * 5 + g->gear[2] * 10;
        if (picco_street_roll(g, 100) < chance) {
            g->in_combat = 0;
            g->last_event = PICCO_ST_EV_FLEE;
            return 1;
        }
        g->last_event = PICCO_ST_EV_MISS;
    } else if (move == 2) {                  /* guard */
        g->guarding = 1;
        int heal = 2;
        if (g->hp + heal > g->maxhp) heal = g->maxhp - g->hp;
        g->hp = (int16_t)(g->hp + heal);
        g->last_hp = (int16_t)heal;
        g->last_event = PICCO_ST_EV_GUARD;
    } else {
        int dmg = g->str + picco_street_roll(g, 5);
        if (move == 1) {                     /* big swing: risky */
            if (picco_street_roll(g, 100) < 30) {
                dmg = 0;
                g->last_event = PICCO_ST_EV_MISS;
            } else {
                dmg = dmg * 9 / 5;
                g->last_event = PICCO_ST_EV_HIT;
            }
        } else g->last_event = PICCO_ST_EV_HIT;
        g->foe_hp = (int16_t)(g->foe_hp - dmg);
        g->last_dmg = (int16_t)dmg;
        if (g->foe_hp <= 0) {                /* win */
            g->in_combat = 0;
            g->wins++;
            int c = 8 + g->foe * 7 + picco_street_roll(g, 8);
            g->cash += c;
            g->last_cash = (int16_t)c;
            g->last_event = PICCO_ST_EV_WIN;
            picco_street_quest_progress(g, PICCO_ST_Q_WIN);
            picco_street_gain_xp(g, 12 + g->foe * 6);
            return 1;
        }
    }

    /* Foe answers. */
    int taken = picco_street_foe_atk(g) + picco_street_roll(g, 3)
                - g->def / 2;
    if (taken < 1) taken = 1;
    if (g->guarding) {
        taken = (taken + 1) / 2;
        g->guarding = 0;
    }
    g->hp = (int16_t)(g->hp - taken);
    g->last_taken = (int16_t)taken;
    if (g->hp <= 0) {                        /* wake at the clinic */
        g->in_combat = 0;
        g->losses++;
        g->loc = PICCO_ST_CLINIC;
        g->day++;
        g->hp = (int16_t)(g->maxhp / 2);
        g->energy = g->maxenergy;
        int fee = (int)(g->cash / 10);
        g->cash -= fee;
        g->last_cash = (int16_t)(-fee);
        g->last_event = PICCO_ST_EV_LOSE;
    }
    return 1;
}

/* Shop: buy next tier of gear slot 0..3, or 4 = leave. */
static int picco_street_buy(picco_street_t *g, int slot)
{
    if (!g->in_shop || slot < 0 || slot > 4) return 0;
    picco_street_clear_report(g);
    if (slot == 4) {
        g->in_shop = 0;
        g->last_event = PICCO_ST_EV_NONE;
        return 1;
    }
    int tier = g->gear[slot];
    if (tier >= PICCO_ST_GEAR_MAX) {
        g->last_event = PICCO_ST_EV_REFUSED;
        return 0;
    }
    int price = PICCO_ST_GEAR_COST[tier + 1];
    if (g->cash < price) {
        g->last_event = PICCO_ST_EV_REFUSED;
        return 0;
    }
    g->cash -= price;
    g->last_cash = (int16_t)(-price);
    g->gear[slot] = (uint8_t)(tier + 1);
    if (slot == 0) g->str = (int16_t)(g->str + 2);
    if (slot == 1) g->def = (int16_t)(g->def + 2);
    if (slot == 2) g->spd = (int16_t)(g->spd + 1);
    g->last_event = PICCO_ST_EV_BUY;
    g->actions++;
    return 1;
}

/* ── Save pack/unpack: fixed fields + FNV-1a checksum ────────── */
static void picco_street_put16(uint8_t *b, int *o, int v)
{
    b[(*o)++] = (uint8_t)(v & 0xFF);
    b[(*o)++] = (uint8_t)((v >> 8) & 0xFF);
}
static int picco_street_get16(const uint8_t *b, int *o)
{
    int v = b[*o] | (b[*o + 1] << 8);
    *o += 2;
    return v > 32767 ? v - 65536 : v;
}

static int picco_street_pack(const picco_street_t *g, uint8_t *buf, int cap)
{
    if (cap < PICCO_ST_SAVE_MAX) return 0;
    int o = 0;
    buf[o++] = 'S'; buf[o++] = 'T'; buf[o++] = 1;   /* magic + ver */
    for (int i = 0; i < 4; i++)
        buf[o++] = (uint8_t)(g->rng >> (8 * i));
    picco_street_put16(buf, &o, g->day);
    picco_street_put16(buf, &o, g->level);
    picco_street_put16(buf, &o, g->xp);
    picco_street_put16(buf, &o, g->hp);
    picco_street_put16(buf, &o, g->maxhp);
    picco_street_put16(buf, &o, g->energy);
    picco_street_put16(buf, &o, g->maxenergy);
    picco_street_put16(buf, &o, (int)(g->cash & 0xFFFF));
    picco_street_put16(buf, &o, (int)((g->cash >> 16) & 0xFFFF));
    picco_street_put16(buf, &o, g->str);
    picco_street_put16(buf, &o, g->def);
    picco_street_put16(buf, &o, g->spd);
    buf[o++] = g->loc;
    for (int i = 0; i < PICCO_ST_GEAR; i++) buf[o++] = g->gear[i];
    buf[o++] = g->quest_kind;
    buf[o++] = g->quest_prog;
    picco_street_put16(buf, &o, g->quests_done);
    picco_street_put16(buf, &o, g->wins);
    picco_street_put16(buf, &o, g->losses);
    picco_street_put16(buf, &o, g->actions);
    buf[o++] = g->in_combat;
    buf[o++] = g->in_shop;
    buf[o++] = g->guarding;
    buf[o++] = g->foe;
    picco_street_put16(buf, &o, g->foe_hp);
    picco_street_put16(buf, &o, g->foe_maxhp);
    uint32_t h = 2166136261u;
    for (int i = 0; i < o; i++) { h ^= buf[i]; h *= 16777619u; }
    for (int i = 0; i < 4; i++) buf[o++] = (uint8_t)(h >> (8 * i));
    return o;
}

static int picco_street_unpack(picco_street_t *g, const uint8_t *buf, int len)
{
    /* 3 magic + 4 rng + 12*2 stats + 1 loc + 4 gear + 2 quest
     * + 4*2 counters + 4 flags + 2*2 foe + 4 checksum = 58. */
    if (len != 58) return 0;
    if (buf[0] != 'S' || buf[1] != 'T' || buf[2] != 1) return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; i < len - 4; i++) { h ^= buf[i]; h *= 16777619u; }
    uint32_t stored = 0;
    for (int i = 0; i < 4; i++)
        stored |= (uint32_t)buf[len - 4 + i] << (8 * i);
    if (h != stored) return 0;

    picco_street_t t;
    memset(&t, 0, sizeof(t));
    int o = 3;
    for (int i = 0; i < 4; i++)
        t.rng |= (uint32_t)buf[o++] << (8 * i);
    t.day = (int16_t)picco_street_get16(buf, &o);
    t.level = (int16_t)picco_street_get16(buf, &o);
    t.xp = (int16_t)picco_street_get16(buf, &o);
    t.hp = (int16_t)picco_street_get16(buf, &o);
    t.maxhp = (int16_t)picco_street_get16(buf, &o);
    t.energy = (int16_t)picco_street_get16(buf, &o);
    t.maxenergy = (int16_t)picco_street_get16(buf, &o);
    int clo = picco_street_get16(buf, &o) & 0xFFFF;
    int chi = picco_street_get16(buf, &o) & 0xFFFF;
    t.cash = (int32_t)(clo | (chi << 16));
    t.str = (int16_t)picco_street_get16(buf, &o);
    t.def = (int16_t)picco_street_get16(buf, &o);
    t.spd = (int16_t)picco_street_get16(buf, &o);
    t.loc = buf[o++];
    for (int i = 0; i < PICCO_ST_GEAR; i++) t.gear[i] = buf[o++];
    t.quest_kind = buf[o++];
    t.quest_prog = buf[o++];
    t.quests_done = (int16_t)picco_street_get16(buf, &o);
    t.wins = (int16_t)picco_street_get16(buf, &o);
    t.losses = (int16_t)picco_street_get16(buf, &o);
    t.actions = (int16_t)picco_street_get16(buf, &o);
    t.in_combat = buf[o++];
    t.in_shop = buf[o++];
    t.guarding = buf[o++];
    t.foe = buf[o++];
    t.foe_hp = (int16_t)picco_street_get16(buf, &o);
    t.foe_maxhp = (int16_t)picco_street_get16(buf, &o);

    if (t.day < 1 || t.level < 1 || t.level > 99) return 0;
    if (t.maxhp < 10 || t.maxhp > 999 || t.hp < 1 || t.hp > t.maxhp)
        return 0;
    if (t.maxenergy < 1 || t.maxenergy > 99 ||
        t.energy < 0 || t.energy > t.maxenergy) return 0;
    if (t.cash < 0 || t.cash > 1000000) return 0;
    if (t.str < 0 || t.str > 999 || t.def < 0 || t.def > 999 ||
        t.spd < 0 || t.spd > 99) return 0;
    if (t.loc >= PICCO_ST_LOCS || t.quest_kind > 3) return 0;
    for (int i = 0; i < PICCO_ST_GEAR; i++)
        if (t.gear[i] > PICCO_ST_GEAR_MAX) return 0;
    if (t.in_combat > 1 || t.in_shop > 1 || t.guarding > 1) return 0;
    if (t.foe >= PICCO_ST_FOES) return 0;
    if (t.in_combat && (t.foe_hp < 1 || t.foe_maxhp < t.foe_hp))
        return 0;
    if (t.quests_done < 0 || t.wins < 0 || t.losses < 0) return 0;
    *g = t;
    return 1;
}

#endif /* PICCO_STREET_LOGIC_H */
