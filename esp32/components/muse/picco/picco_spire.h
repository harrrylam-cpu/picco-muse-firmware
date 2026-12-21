/* Ink Spire: deckbuilder roguelike, pure logic (host-testable).
 * Harry's pick (generic, no copied IP): dash climbs a 3-act spire.
 * Each floor offers 3 nodes (fight/elite/rest/shop/event, boss on
 * the last floor of an act); combat is energy + hand of cards vs
 * one enemy whose intent is always shown. Draft a card after
 * fights, collect relics, spend gold, rest to heal or upgrade.
 * Deterministic from the run seed. No I/O, no allocation. */
#ifndef PICCO_SPIRE_H
#define PICCO_SPIRE_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define PICCO_SPIRE_FLOORS   6     /* per act, last is boss */
#define PICCO_SPIRE_ACTS     3
#define PICCO_SPIRE_DECK_MAX 40
#define PICCO_SPIRE_HAND_MAX 7
#define PICCO_SPIRE_UPGRADED 64    /* deck entry flag bit */
#define PICCO_SPIRE_SAVE_MAX 512

enum {
    PICCO_SPIRE_MENU = 0,
    PICCO_SPIRE_MAP,
    PICCO_SPIRE_COMBAT,
    PICCO_SPIRE_DRAFT,
    PICCO_SPIRE_SHOP,
    PICCO_SPIRE_REST,
    PICCO_SPIRE_EVENT,
    PICCO_SPIRE_LIST,     /* deck view / upgrade / remove picker */
    PICCO_SPIRE_OVER
};

enum {
    PICCO_SPIRE_NODE_FIGHT = 0,
    PICCO_SPIRE_NODE_ELITE,
    PICCO_SPIRE_NODE_REST,
    PICCO_SPIRE_NODE_SHOP,
    PICCO_SPIRE_NODE_EVENT,
    PICCO_SPIRE_NODE_BOSS
};

enum {
    PICCO_SPIRE_INTENT_ATTACK = 0,
    PICCO_SPIRE_INTENT_ATTACK_VULN,  /* hit + make dash vulnerable */
    PICCO_SPIRE_INTENT_BLOCK,
    PICCO_SPIRE_INTENT_BUFF,         /* +strength */
    PICCO_SPIRE_INTENT_POISON        /* poison dash */
};

enum {
    PICCO_SPIRE_CARD_STRIKE = 0,
    PICCO_SPIRE_CARD_GUARD,
    PICCO_SPIRE_CARD_HEAVY,
    PICCO_SPIRE_CARD_JAB,
    PICCO_SPIRE_CARD_FLURRY,
    PICCO_SPIRE_CARD_WALL,
    PICCO_SPIRE_CARD_POISON,
    PICCO_SPIRE_CARD_WEAKEN,
    PICCO_SPIRE_CARD_MEND,
    PICCO_SPIRE_CARD_INSIGHT,
    PICCO_SPIRE_CARD_RAGE,
    PICCO_SPIRE_CARD_BASH,
    PICCO_SPIRE_CARD_LEECH,
    PICCO_SPIRE_CARD_FORTIFY,
    PICCO_SPIRE_CARD_FINISHER,
    PICCO_SPIRE_CARD_DODGE,
    PICCO_SPIRE_CARD_VENOM,
    PICCO_SPIRE_CARD_FOCUS,
    PICCO_SPIRE_CARD_BULWARK,
    PICCO_SPIRE_CARD_STORM,
    PICCO_SPIRE_CARD_COUNT
};

/* Relic bits (bit i = relic i owned; 0 unused). */
#define PICCO_SPIRE_RELIC_COUNT 9
/* 1 Inkstone: draw +1 first turn. 2 Paper Armor: +4 block at
 * combat start. 3 Red Pen: +1 strength. 4 Gold Nib: +25% gold.
 * 5 Bookmark: heal 6 after elite/boss. 6 Thick Cover: +10 max
 * HP. 7 Sharp Nib: first attack each combat +6. 8 Lucky Coin:
 * shop prices -20%. */

typedef struct {
    const char *name;
    int8_t cost;
    int8_t damage;     /* per hit */
    int8_t hits;
    int8_t block;
    int8_t poison;
    int8_t vuln;
    int8_t draw;
    int8_t heal;
    int8_t strength;
    int8_t energy;     /* energy gained */
    bool exhaust;      /* leaves combat after play */
    int8_t rarity;     /* 0 starter 1 common 2 uncommon 3 rare */
    int8_t up_damage, up_block, up_extra; /* upgrade bonuses:
        up_extra adds to poison/vuln/draw/heal/strength as present */
} picco_spire_card_t;

static const picco_spire_card_t PICCO_SPIRE_CARDS[PICCO_SPIRE_CARD_COUNT] = {
    /* name       cost dmg hits blk poi vul drw heal str nrg exh rar upd upb upe */
    {"STRIKE",     1,  6, 1,  0, 0, 0, 0, 0, 0, 0, false, 0, 3, 0, 0},
    {"GUARD",      1,  0, 0,  5, 0, 0, 0, 0, 0, 0, false, 0, 0, 3, 0},
    {"HEAVY",      2, 14, 1,  0, 0, 0, 0, 0, 0, 0, false, 1, 5, 0, 0},
    {"JAB",        0,  3, 1,  0, 0, 0, 1, 0, 0, 0, false, 1, 2, 0, 0},
    {"FLURRY",     1,  4, 2,  0, 0, 0, 0, 0, 0, 0, false, 1, 2, 0, 0},
    {"WALL",       2,  0, 0, 12, 0, 0, 0, 0, 0, 0, false, 1, 0, 5, 0},
    {"POISON",     1,  0, 0,  0, 4, 0, 0, 0, 0, 0, false, 1, 0, 0, 3},
    {"WEAKEN",     1,  0, 0,  0, 0, 2, 0, 0, 0, 0, false, 1, 0, 0, 1},
    {"MEND",       1,  0, 0,  0, 0, 0, 0, 6, 0, 0, true,  2, 0, 0, 4},
    {"INSIGHT",    1,  0, 0,  0, 0, 0, 2, 0, 0, 0, false, 1, 0, 0, 1},
    {"RAGE",       1,  0, 0,  0, 0, 0, 0, 0, 2, 0, true,  2, 0, 0, 1},
    {"BASH",       2,  8, 1,  0, 0, 2, 0, 0, 0, 0, false, 2, 3, 0, 1},
    {"LEECH",      1,  5, 1,  0, 0, 0, 0, 3, 0, 0, false, 2, 2, 0, 2},
    {"FORTIFY",    2,  0, 0,  8, 0, 0, 1, 0, 0, 0, false, 2, 0, 4, 0},
    {"FINISHER",   3, 24, 1,  0, 0, 0, 0, 0, 0, 0, false, 3, 8, 0, 0},
    {"DODGE",      0,  0, 0,  4, 0, 0, 0, 0, 0, 0, true,  1, 0, 3, 0},
    {"VENOM",      1,  5, 1,  0, 3, 0, 0, 0, 0, 0, false, 2, 2, 0, 2},
    {"FOCUS",      0,  0, 0,  0, 0, 0, 0, 0, 0, 1, true,  2, 0, 0, 0},
    {"BULWARK",    3,  0, 0, 20, 0, 0, 0, 0, 0, 0, false, 3, 0, 8, 0},
    {"STORM",      2,  7, 1,  0, 0, 0, 2, 0, 0, 0, false, 3, 3, 0, 0},
};

static const picco_spire_card_t *picco_spire_card(int id)
{
    if (id < 0 || id >= PICCO_SPIRE_CARD_COUNT) return NULL;
    return &PICCO_SPIRE_CARDS[id];
}

static inline const char *picco_spire_relic_name(int i)
{
    static const char *names[PICCO_SPIRE_RELIC_COUNT] = {
        "-", "INKSTONE", "PAPER ARMOR", "RED PEN", "GOLD NIB",
        "BOOKMARK", "THICK COVER", "SHARP NIB", "LUCKY COIN"
    };
    if (i < 0 || i >= PICCO_SPIRE_RELIC_COUNT) return "-";
    return names[i];
}

static inline const char *picco_spire_node_name(int n)
{
    static const char *names[] = {
        "FIGHT", "ELITE", "REST", "SHOP", "EVENT", "BOSS"
    };
    if (n < 0 || n > PICCO_SPIRE_NODE_BOSS) return "?";
    return names[n];
}

/* Enemy templates per act: name, base HP, base attack. */
typedef struct {
    const char *name;
    int16_t hp;
    int8_t atk;
} picco_spire_enemy_t;

#define PICCO_SPIRE_ENEMIES_PER_ACT 4
static const picco_spire_enemy_t
PICCO_SPIRE_ENEMIES[PICCO_SPIRE_ACTS][PICCO_SPIRE_ENEMIES_PER_ACT] = {
    {{"INK SLIME", 28, 6}, {"PAPER BAT", 24, 7},
     {"SCRIBBLE", 34, 5}, {"BLOT HOUND", 38, 7}},
    {{"STAMP GOLEM", 50, 8}, {"RULER KNIGHT", 56, 9},
     {"INK WITCH", 46, 10}, {"FOLDER BEAST", 62, 8}},
    {{"ARCHIVIST", 74, 10}, {"VOID SCRIBE", 68, 12},
     {"PAPER DRAGON", 88, 11}, {"THE EDITOR", 80, 13}},
};
static const picco_spire_enemy_t
PICCO_SPIRE_ELITES[PICCO_SPIRE_ACTS] = {
    {"ELITE: GOBLIN CLERK", 56, 9},
    {"ELITE: REDACTOR", 84, 11},
    {"ELITE: CHIEF EDITOR", 112, 13},
};
static const picco_spire_enemy_t
PICCO_SPIRE_BOSSES[PICCO_SPIRE_ACTS] = {
    {"BOSS: THE BINDER", 80, 10},
    {"BOSS: INK LEVIATHAN", 118, 12},
    {"BOSS: THE FINAL DRAFT", 152, 14},
};

typedef struct {
    uint32_t rng;
    uint8_t phase;
    /* meta */
    uint16_t best_floor;   /* global floor reached (1..18) */
    uint16_t runs, wins;
    /* run */
    uint8_t act, floor;    /* 1-based */
    int16_t hp, max_hp;
    int16_t gold;
    uint16_t relics;       /* bitmask */
    uint8_t deck[PICCO_SPIRE_DECK_MAX];
    uint8_t deck_n;
    uint8_t nodes[3];
    bool won;
    /* combat */
    uint8_t draw_pile[PICCO_SPIRE_DECK_MAX];
    uint8_t draw_n;
    uint8_t discard[PICCO_SPIRE_DECK_MAX];
    uint8_t discard_n;
    uint8_t hand[PICCO_SPIRE_HAND_MAX];
    uint8_t hand_n;
    int8_t energy, block, strength, player_vuln, player_poison;
    uint8_t turn;
    bool is_elite, is_boss, first_attack_done;
    char enemy_name[24];
    int16_t enemy_hp, enemy_max_hp, enemy_block;
    int8_t enemy_atk, enemy_strength, enemy_vuln, enemy_poison;
    uint8_t intent_type;
    int8_t intent_value;
    /* draft / shop / event / list */
    uint8_t draft[3];
    uint8_t shop_cards[3];
    int16_t shop_prices[3];
    uint8_t shop_relic;
    int16_t shop_relic_price;
    bool shop_sold[6];     /* 3 cards, relic, remove, heal */
    uint8_t event_id;
    uint8_t list_mode;     /* 0 deck view 1 upgrade 2 remove */
    uint8_t list_page;
    uint8_t return_phase;
    int16_t last_gold;     /* reward of last fight, for UI */
    uint8_t last_relic;    /* relic just gained, 0 = none */
} picco_spire_t;

static uint32_t picco_spire_rand(picco_spire_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static int picco_spire_below(picco_spire_t *g, int n)
{
    return n <= 1 ? 0 : (int)(picco_spire_rand(g) % (uint32_t)n);
}

static int picco_spire_global_floor(const picco_spire_t *g)
{
    return (g->act - 1) * PICCO_SPIRE_FLOORS + g->floor;
}

static void picco_spire_init(picco_spire_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x51F15EEDu;
    g->phase = PICCO_SPIRE_MENU;
    g->act = 1; g->floor = 1;
    g->max_hp = 80; g->hp = 80;
}

static void picco_spire_roll_nodes(picco_spire_t *g)
{
    if (g->floor >= PICCO_SPIRE_FLOORS) {
        g->nodes[0] = g->nodes[1] = g->nodes[2] = PICCO_SPIRE_NODE_BOSS;
        return;
    }
    if (g->floor == 1) {
        g->nodes[0] = g->nodes[1] = g->nodes[2] = PICCO_SPIRE_NODE_FIGHT;
        return;
    }
    for (int i = 0; i < 3; i++) {
        int r = picco_spire_below(g, 100);
        g->nodes[i] = r < 45 ? PICCO_SPIRE_NODE_FIGHT
                    : r < 58 ? PICCO_SPIRE_NODE_ELITE
                    : r < 73 ? PICCO_SPIRE_NODE_REST
                    : r < 86 ? PICCO_SPIRE_NODE_SHOP
                             : PICCO_SPIRE_NODE_EVENT;
    }
    /* Always at least one fight on offer. */
    bool any_fight = false;
    for (int i = 0; i < 3; i++)
        if (g->nodes[i] == PICCO_SPIRE_NODE_FIGHT) any_fight = true;
    if (!any_fight) g->nodes[picco_spire_below(g, 3)] =
                        PICCO_SPIRE_NODE_FIGHT;
}

static void picco_spire_new_run(picco_spire_t *g)
{
    uint16_t best = g->best_floor, runs = g->runs, wins = g->wins;
    uint32_t rng = g->rng;
    memset(g, 0, sizeof(*g));
    g->rng = rng; g->best_floor = best; g->runs = runs + 1;
    g->wins = wins;
    g->act = 1; g->floor = 1;
    g->max_hp = 80; g->hp = 80; g->gold = 99;
    static const uint8_t starter[10] = {
        PICCO_SPIRE_CARD_STRIKE, PICCO_SPIRE_CARD_STRIKE,
        PICCO_SPIRE_CARD_STRIKE, PICCO_SPIRE_CARD_STRIKE,
        PICCO_SPIRE_CARD_STRIKE,
        PICCO_SPIRE_CARD_GUARD, PICCO_SPIRE_CARD_GUARD,
        PICCO_SPIRE_CARD_GUARD, PICCO_SPIRE_CARD_GUARD,
        PICCO_SPIRE_CARD_BASH
    };
    memcpy(g->deck, starter, 10);
    g->deck_n = 10;
    if (picco_spire_global_floor(g) > g->best_floor)
        g->best_floor = (uint16_t)picco_spire_global_floor(g);
    picco_spire_roll_nodes(g);
    g->phase = PICCO_SPIRE_MAP;
}

static void picco_spire_shuffle(picco_spire_t *g, uint8_t *a, int n)
{
    for (int i = n - 1; i > 0; i--) {
        int j = picco_spire_below(g, i + 1);
        uint8_t t = a[i]; a[i] = a[j]; a[j] = t;
    }
}

static void picco_spire_draw_cards(picco_spire_t *g, int n)
{
    for (int i = 0; i < n; i++) {
        if (g->hand_n >= PICCO_SPIRE_HAND_MAX) return;
        if (g->draw_n == 0) {
            if (g->discard_n == 0) return;
            memcpy(g->draw_pile, g->discard, g->discard_n);
            g->draw_n = g->discard_n;
            g->discard_n = 0;
            picco_spire_shuffle(g, g->draw_pile, g->draw_n);
        }
        g->hand[g->hand_n++] = g->draw_pile[--g->draw_n];
    }
}

static void picco_spire_roll_intent(picco_spire_t *g)
{
    int r = picco_spire_below(g, 100);
    if (r < 55) {
        g->intent_type = PICCO_SPIRE_INTENT_ATTACK;
        g->intent_value = g->enemy_atk;
    } else if (r < 68) {
        g->intent_type = PICCO_SPIRE_INTENT_ATTACK_VULN;
        g->intent_value = (int8_t)(g->enemy_atk * 2 / 3 + 1);
    } else if (r < 80) {
        g->intent_type = PICCO_SPIRE_INTENT_BLOCK;
        g->intent_value = (int8_t)(6 + g->act * 3);
    } else if (r < 90) {
        g->intent_type = PICCO_SPIRE_INTENT_BUFF;
        g->intent_value = 2;
    } else {
        g->intent_type = PICCO_SPIRE_INTENT_POISON;
        g->intent_value = (int8_t)(2 + g->act);
    }
    /* Never open with a buff/poison on turn 1: dash reads a hit. */
    if (g->turn <= 1 && g->intent_type != PICCO_SPIRE_INTENT_ATTACK &&
        g->intent_type != PICCO_SPIRE_INTENT_ATTACK_VULN) {
        g->intent_type = PICCO_SPIRE_INTENT_ATTACK;
        g->intent_value = g->enemy_atk;
    }
}

/* kind: 0 normal (enemy index), 1 elite, 2 boss. */
static void picco_spire_start_combat(picco_spire_t *g, int enemy_idx,
                                     int kind)
{
    const picco_spire_enemy_t *e;
    g->is_elite = kind == 1;
    g->is_boss = kind == 2;
    if (kind == 2) e = &PICCO_SPIRE_BOSSES[g->act - 1];
    else if (kind == 1) e = &PICCO_SPIRE_ELITES[g->act - 1];
    else e = &PICCO_SPIRE_ENEMIES[g->act - 1]
                 [enemy_idx % PICCO_SPIRE_ENEMIES_PER_ACT];
    /* Small HP variance so rematches differ. */
    int hp = e->hp + picco_spire_below(g, e->hp / 6 + 1) - e->hp / 12;
    if (hp < 10) hp = 10;
    g->enemy_max_hp = (int16_t)hp;
    g->enemy_hp = (int16_t)hp;
    g->enemy_atk = e->atk;
    g->enemy_block = 0; g->enemy_strength = 0;
    g->enemy_vuln = 0; g->enemy_poison = 0;
    {
        size_t n = strlen(e->name);
        if (n >= sizeof(g->enemy_name)) n = sizeof(g->enemy_name) - 1;
        memcpy(g->enemy_name, e->name, n);
        g->enemy_name[n] = 0;
    }
    memcpy(g->draw_pile, g->deck, g->deck_n);
    g->draw_n = g->deck_n;
    g->discard_n = 0; g->hand_n = 0;
    picco_spire_shuffle(g, g->draw_pile, g->draw_n);
    g->block = (g->relics & (1u << 2)) ? 4 : 0;
    g->strength = (g->relics & (1u << 3)) ? 1 : 0;
    g->player_vuln = 0; g->player_poison = 0;
    g->energy = 3;
    g->turn = 1;
    g->first_attack_done = false;
    g->last_relic = 0;
    picco_spire_draw_cards(g, 5 + ((g->relics & (1u << 1)) ? 1 : 0));
    picco_spire_roll_intent(g);
    g->phase = PICCO_SPIRE_COMBAT;
}

static int picco_spire_random_card(picco_spire_t *g, bool rare_ok)
{
    int r = picco_spire_below(g, 100);
    int want = r < 62 ? 1 : r < 92 ? 2 : 3;
    if (!rare_ok && want == 3) want = 2;
    int pool[PICCO_SPIRE_CARD_COUNT], n = 0;
    for (int i = 0; i < PICCO_SPIRE_CARD_COUNT; i++)
        if (PICCO_SPIRE_CARDS[i].rarity == want) pool[n++] = i;
    return pool[picco_spire_below(g, n)];
}

static uint8_t picco_spire_gain_relic(picco_spire_t *g)
{
    int pool[PICCO_SPIRE_RELIC_COUNT], n = 0;
    for (int i = 1; i < PICCO_SPIRE_RELIC_COUNT; i++)
        if (!(g->relics & (1u << i))) pool[n++] = i;
    if (n == 0) return 0;
    int r = pool[picco_spire_below(g, n)];
    g->relics |= (uint16_t)(1u << r);
    if (r == 6) { g->max_hp += 10; g->hp += 10; }
    return (uint8_t)r;
}

static void picco_spire_advance(picco_spire_t *g)
{
    g->floor++;
    if (g->floor > PICCO_SPIRE_FLOORS) {
        g->act++;
        g->floor = 1;
        /* Act clear breather: heal a quarter. */
        g->hp = (int16_t)(g->hp + g->max_hp / 4);
        if (g->hp > g->max_hp) g->hp = g->max_hp;
    }
    if (picco_spire_global_floor(g) > g->best_floor)
        g->best_floor = (uint16_t)picco_spire_global_floor(g);
    picco_spire_roll_nodes(g);
    g->phase = PICCO_SPIRE_MAP;
}

static void picco_spire_combat_won(picco_spire_t *g)
{
    int gold = g->is_boss ? 90 + picco_spire_below(g, 40)
             : g->is_elite ? 45 + picco_spire_below(g, 30)
                           : 14 + picco_spire_below(g, 14) + g->act * 4;
    if (g->relics & (1u << 4)) gold = gold * 5 / 4;
    g->gold += (int16_t)gold;
    g->last_gold = (int16_t)gold;
    g->last_relic = 0;
    if (g->is_elite || g->is_boss) {
        g->last_relic = picco_spire_gain_relic(g);
        if (g->relics & (1u << 5)) {
            g->hp += 6;
            if (g->hp > g->max_hp) g->hp = g->max_hp;
        }
    }
    if (g->is_boss && g->act >= PICCO_SPIRE_ACTS) {
        g->won = true;
        g->wins++;
        g->best_floor = PICCO_SPIRE_ACTS * PICCO_SPIRE_FLOORS;
        g->phase = PICCO_SPIRE_OVER;
        return;
    }
    for (int i = 0; i < 3; i++)
        g->draft[i] = (uint8_t)picco_spire_random_card(
            g, g->is_elite || g->is_boss);
    g->phase = PICCO_SPIRE_DRAFT;
}

static void picco_spire_damage_enemy(picco_spire_t *g, int dmg)
{
    if (dmg <= 0) return;
    if (g->enemy_block >= dmg) {
        g->enemy_block = (int16_t)(g->enemy_block - dmg);
        return;
    }
    dmg -= g->enemy_block;
    g->enemy_block = 0;
    g->enemy_hp = (int16_t)(g->enemy_hp - dmg);
}

static bool picco_spire_play_card(picco_spire_t *g, int hand_idx)
{
    if (g->phase != PICCO_SPIRE_COMBAT) return false;
    if (hand_idx < 0 || hand_idx >= g->hand_n) return false;
    uint8_t entry = g->hand[hand_idx];
    bool up = (entry & PICCO_SPIRE_UPGRADED) != 0;
    const picco_spire_card_t *c =
        picco_spire_card(entry & ~PICCO_SPIRE_UPGRADED);
    if (!c || c->cost > g->energy) return false;
    g->energy = (int8_t)(g->energy - c->cost);
    /* Remove from hand first so draw effects see the freed slot. */
    for (int i = hand_idx; i + 1 < g->hand_n; i++)
        g->hand[i] = g->hand[i + 1];
    g->hand_n--;
    if (!c->exhaust && g->discard_n < PICCO_SPIRE_DECK_MAX)
        g->discard[g->discard_n++] = entry;

    if (c->damage > 0) {
        int per = c->damage + (up ? c->up_damage : 0) + g->strength;
        if (!g->first_attack_done && (g->relics & (1u << 7)))
            per += 6;
        g->first_attack_done = true;
        for (int h = 0; h < c->hits; h++) {
            int dmg = per;
            if (g->enemy_vuln > 0) dmg = dmg * 3 / 2;
            picco_spire_damage_enemy(g, dmg);
        }
    }
    if (c->block > 0)
        g->block = (int8_t)(g->block + c->block +
                            (up ? c->up_block : 0));
    if (c->poison > 0)
        g->enemy_poison = (int8_t)(g->enemy_poison + c->poison +
                                   (up ? c->up_extra : 0));
    if (c->vuln > 0)
        g->enemy_vuln = (int8_t)(g->enemy_vuln + c->vuln +
                                 (up ? c->up_extra : 0));
    if (c->strength > 0)
        g->strength = (int8_t)(g->strength + c->strength +
                               (up ? c->up_extra : 0));
    if (c->heal > 0) {
        g->hp = (int16_t)(g->hp + c->heal + (up ? c->up_extra : 0));
        if (g->hp > g->max_hp) g->hp = g->max_hp;
    }
    if (c->energy > 0) g->energy = (int8_t)(g->energy + c->energy);
    if (c->draw > 0)
        picco_spire_draw_cards(g, c->draw + (up ? c->up_extra : 0));

    if (g->enemy_hp <= 0) picco_spire_combat_won(g);
    return true;
}

static void picco_spire_end_turn(picco_spire_t *g)
{
    if (g->phase != PICCO_SPIRE_COMBAT) return;
    /* Discard hand. */
    for (int i = 0; i < g->hand_n; i++)
        if (g->discard_n < PICCO_SPIRE_DECK_MAX)
            g->discard[g->discard_n++] = g->hand[i];
    g->hand_n = 0;

    /* Enemy poison ticks first; it can finish the fight. */
    if (g->enemy_poison > 0) {
        g->enemy_hp = (int16_t)(g->enemy_hp - g->enemy_poison);
        g->enemy_poison--;
        if (g->enemy_hp <= 0) {
            picco_spire_combat_won(g);
            return;
        }
    }
    /* Enemy acts on its shown intent. */
    switch (g->intent_type) {
    case PICCO_SPIRE_INTENT_ATTACK:
    case PICCO_SPIRE_INTENT_ATTACK_VULN: {
        int dmg = g->intent_value + g->enemy_strength;
        if (g->player_vuln > 0) dmg = dmg * 3 / 2;
        if (g->block >= dmg) {
            g->block = (int8_t)(g->block - dmg);
        } else {
            g->hp = (int16_t)(g->hp - (dmg - g->block));
            g->block = 0;
        }
        if (g->intent_type == PICCO_SPIRE_INTENT_ATTACK_VULN)
            g->player_vuln = (int8_t)(g->player_vuln + 2);
        break;
    }
    case PICCO_SPIRE_INTENT_BLOCK:
        g->enemy_block = (int16_t)(g->enemy_block + g->intent_value);
        break;
    case PICCO_SPIRE_INTENT_BUFF:
        g->enemy_strength = (int8_t)(g->enemy_strength +
                                     g->intent_value);
        break;
    case PICCO_SPIRE_INTENT_POISON:
        g->player_poison = (int8_t)(g->player_poison +
                                    g->intent_value);
        break;
    }
    if (g->hp <= 0) {
        g->hp = 0;
        g->won = false;
        g->phase = PICCO_SPIRE_OVER;
        return;
    }
    /* New player turn. */
    g->turn++;
    g->block = 0;
    g->energy = 3;
    if (g->player_poison > 0) {
        g->hp = (int16_t)(g->hp - g->player_poison);
        g->player_poison--;
        if (g->hp <= 0) {
            g->hp = 0;
            g->won = false;
            g->phase = PICCO_SPIRE_OVER;
            return;
        }
    }
    if (g->player_vuln > 0) g->player_vuln--;
    if (g->enemy_vuln > 0) g->enemy_vuln--;
    picco_spire_draw_cards(g, 5);
    picco_spire_roll_intent(g);
}

static bool picco_spire_draft_pick(picco_spire_t *g, int i)
{
    if (g->phase != PICCO_SPIRE_DRAFT) return false;
    if (i < 0 || i > 3) return false;
    if (i < 3 && g->deck_n < PICCO_SPIRE_DECK_MAX)
        g->deck[g->deck_n++] = g->draft[i];
    picco_spire_advance(g);
    return true;
}

static void picco_spire_enter_shop(picco_spire_t *g)
{
    for (int i = 0; i < 3; i++) {
        g->shop_cards[i] = (uint8_t)picco_spire_random_card(g, true);
        const picco_spire_card_t *c = picco_spire_card(g->shop_cards[i]);
        int base = c->rarity == 3 ? 150 : c->rarity == 2 ? 85 : 50;
        g->shop_prices[i] = (int16_t)(base +
                                      picco_spire_below(g, 25));
    }
    /* A relic for sale if any are unowned. */
    int pool[PICCO_SPIRE_RELIC_COUNT], n = 0;
    for (int i = 1; i < PICCO_SPIRE_RELIC_COUNT; i++)
        if (!(g->relics & (1u << i))) pool[n++] = i;
    g->shop_relic = n ? (uint8_t)pool[picco_spire_below(g, n)] : 0;
    g->shop_relic_price = 160;
    if (g->relics & (1u << 8)) {
        for (int i = 0; i < 3; i++)
            g->shop_prices[i] = (int16_t)(g->shop_prices[i] * 4 / 5);
        g->shop_relic_price = (int16_t)(g->shop_relic_price * 4 / 5);
    }
    memset(g->shop_sold, 0, sizeof(g->shop_sold));
    g->last_relic = 0;
    g->phase = PICCO_SPIRE_SHOP;
}

/* Shop slots: 0-2 cards, 3 relic, 4 remove a card, 5 heal 20. */
static int picco_spire_shop_price(const picco_spire_t *g, int slot)
{
    if (slot < 0 || slot > 5 || g->shop_sold[slot]) return 0;
    if (slot < 3) return g->shop_prices[slot];
    if (slot == 3) return g->shop_relic ? g->shop_relic_price : 0;
    if (slot == 4) return 75;
    return 50;
}

static bool picco_spire_shop_buy(picco_spire_t *g, int slot)
{
    if (g->phase != PICCO_SPIRE_SHOP) return false;
    int price = picco_spire_shop_price(g, slot);
    if (price <= 0 || g->gold < price) return false;
    if (slot < 3) {
        if (g->deck_n >= PICCO_SPIRE_DECK_MAX) return false;
        g->deck[g->deck_n++] = g->shop_cards[slot];
    } else if (slot == 3) {
        g->relics |= (uint16_t)(1u << g->shop_relic);
        if (g->shop_relic == 6) { g->max_hp += 10; g->hp += 10; }
        g->last_relic = g->shop_relic;
    } else if (slot == 4) {
        if (g->deck_n <= 5) return false;
        g->gold = (int16_t)(g->gold - price);
        g->shop_sold[slot] = true;
        g->list_mode = 2;
        g->list_page = 0;
        g->return_phase = PICCO_SPIRE_SHOP;
        g->phase = PICCO_SPIRE_LIST;
        return true;
    } else {
        if (g->hp >= g->max_hp) return false;
        g->hp = (int16_t)(g->hp + 20);
        if (g->hp > g->max_hp) g->hp = g->max_hp;
    }
    g->gold = (int16_t)(g->gold - price);
    g->shop_sold[slot] = true;
    return true;
}

static bool picco_spire_shop_leave(picco_spire_t *g)
{
    if (g->phase != PICCO_SPIRE_SHOP) return false;
    picco_spire_advance(g);
    return true;
}

static bool picco_spire_rest_heal(picco_spire_t *g)
{
    if (g->phase != PICCO_SPIRE_REST) return false;
    g->hp = (int16_t)(g->hp + g->max_hp * 3 / 10);
    if (g->hp > g->max_hp) g->hp = g->max_hp;
    picco_spire_advance(g);
    return true;
}

static bool picco_spire_rest_upgrade(picco_spire_t *g)
{
    if (g->phase != PICCO_SPIRE_REST) return false;
    g->list_mode = 1;
    g->list_page = 0;
    g->return_phase = PICCO_SPIRE_REST;
    g->phase = PICCO_SPIRE_LIST;
    return true;
}

#define PICCO_SPIRE_EVENTS 6
static void picco_spire_enter_event(picco_spire_t *g)
{
    g->event_id = (uint8_t)picco_spire_below(g, PICCO_SPIRE_EVENTS);
    g->last_relic = 0;
    g->phase = PICCO_SPIRE_EVENT;
}

/* Events (choice 0 / choice 1):
 * 0 Ink Fountain: heal 15 / gain 60 gold
 * 1 Cursed Tome: gain a rare card, lose 8 HP / leave
 * 2 Wandering Trader: pay 40 gold for a relic / gain 30 gold
 * 3 Paper Shrine: upgrade a random card / heal 10
 * 4 Blot Trap: lose 10 HP, gain 90 gold / slip past (nothing)
 * 5 Old Desk: remove a random starter / gain a common card */
static bool picco_spire_event_pick(picco_spire_t *g, int i)
{
    if (g->phase != PICCO_SPIRE_EVENT || i < 0 || i > 1) return false;
    switch (g->event_id) {
    case 0:
        if (i == 0) {
            g->hp = (int16_t)(g->hp + 15);
            if (g->hp > g->max_hp) g->hp = g->max_hp;
        } else g->gold = (int16_t)(g->gold + 60);
        break;
    case 1:
        if (i == 0) {
            if (g->deck_n < PICCO_SPIRE_DECK_MAX) {
                int c;
                do { c = picco_spire_random_card(g, true); }
                while (picco_spire_card(c)->rarity < 2);
                g->deck[g->deck_n++] = (uint8_t)c;
            }
            g->hp = (int16_t)(g->hp - 8);
        }
        break;
    case 2:
        if (i == 0) {
            if (g->gold < 40) return false;
            g->gold = (int16_t)(g->gold - 40);
            g->last_relic = picco_spire_gain_relic(g);
            if (!g->last_relic) g->gold = (int16_t)(g->gold + 40);
        } else g->gold = (int16_t)(g->gold + 30);
        break;
    case 3:
        if (i == 0) {
            int pool[PICCO_SPIRE_DECK_MAX], n = 0;
            for (int k = 0; k < g->deck_n; k++)
                if (!(g->deck[k] & PICCO_SPIRE_UPGRADED)) pool[n++] = k;
            if (n) g->deck[pool[picco_spire_below(g, n)]] |=
                       PICCO_SPIRE_UPGRADED;
        } else {
            g->hp = (int16_t)(g->hp + 10);
            if (g->hp > g->max_hp) g->hp = g->max_hp;
        }
        break;
    case 4:
        if (i == 0) {
            g->hp = (int16_t)(g->hp - 10);
            g->gold = (int16_t)(g->gold + 90);
        }
        break;
    default:
        if (i == 0) {
            for (int k = 0; k < g->deck_n; k++) {
                int id = g->deck[k] & ~PICCO_SPIRE_UPGRADED;
                if (id == PICCO_SPIRE_CARD_STRIKE ||
                    id == PICCO_SPIRE_CARD_GUARD) {
                    for (int m = k; m + 1 < g->deck_n; m++)
                        g->deck[m] = g->deck[m + 1];
                    g->deck_n--;
                    break;
                }
            }
        } else if (g->deck_n < PICCO_SPIRE_DECK_MAX) {
            g->deck[g->deck_n++] =
                (uint8_t)picco_spire_random_card(g, false);
        }
        break;
    }
    if (g->hp <= 0) {
        g->hp = 0;
        g->won = false;
        g->phase = PICCO_SPIRE_OVER;
        return true;
    }
    picco_spire_advance(g);
    return true;
}

static bool picco_spire_choose_node(picco_spire_t *g, int i)
{
    if (g->phase != PICCO_SPIRE_MAP || i < 0 || i > 2) return false;
    switch (g->nodes[i]) {
    case PICCO_SPIRE_NODE_FIGHT:
        picco_spire_start_combat(
            g, picco_spire_below(g, PICCO_SPIRE_ENEMIES_PER_ACT), 0);
        break;
    case PICCO_SPIRE_NODE_ELITE:
        picco_spire_start_combat(g, 0, 1);
        break;
    case PICCO_SPIRE_NODE_BOSS:
        picco_spire_start_combat(g, 0, 2);
        break;
    case PICCO_SPIRE_NODE_REST:
        g->phase = PICCO_SPIRE_REST;
        break;
    case PICCO_SPIRE_NODE_SHOP:
        picco_spire_enter_shop(g);
        break;
    default:
        picco_spire_enter_event(g);
        break;
    }
    return true;
}

/* Deck list (view / upgrade / remove), 7 per page. */
static inline void picco_spire_open_deck(picco_spire_t *g)
{
    g->list_mode = 0;
    g->list_page = 0;
    g->return_phase = g->phase;
    g->phase = PICCO_SPIRE_LIST;
}

static void picco_spire_list_page(picco_spire_t *g, int dir)
{
    if (g->phase != PICCO_SPIRE_LIST) return;
    int pages = (g->deck_n + 6) / 7;
    int p = g->list_page + dir;
    if (p < 0) p = 0;
    if (p >= pages) p = pages - 1;
    if (p < 0) p = 0;
    g->list_page = (uint8_t)p;
}

static void picco_spire_list_back(picco_spire_t *g)
{
    if (g->phase != PICCO_SPIRE_LIST) return;
    g->phase = g->return_phase;
}

static bool picco_spire_list_pick(picco_spire_t *g, int row)
{
    if (g->phase != PICCO_SPIRE_LIST || row < 0 || row > 6)
        return false;
    int idx = g->list_page * 7 + row;
    if (idx >= g->deck_n) return false;
    if (g->list_mode == 1) {           /* upgrade at rest */
        if (g->deck[idx] & PICCO_SPIRE_UPGRADED) return false;
        g->deck[idx] |= PICCO_SPIRE_UPGRADED;
        picco_spire_advance(g);
        return true;
    }
    if (g->list_mode == 2) {           /* remove at shop */
        for (int m = idx; m + 1 < g->deck_n; m++)
            g->deck[m] = g->deck[m + 1];
        g->deck_n--;
        g->phase = PICCO_SPIRE_SHOP;
        return true;
    }
    return false;                      /* view only */
}

/* ── Save pack/unpack: fixed layout + FNV checksum ── */
static uint32_t picco_spire_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

#define SPIRE_PUT8(v)  do { if (o >= cap) return -1; \
                            buf[o++] = (uint8_t)(v); } while (0)
#define SPIRE_PUT16(v) do { SPIRE_PUT8((v) & 0xFF); \
                            SPIRE_PUT8(((v) >> 8) & 0xFF); } while (0)
#define SPIRE_PUT32(v) do { SPIRE_PUT16((v) & 0xFFFF); \
                            SPIRE_PUT16(((v) >> 16) & 0xFFFF); } while (0)

static int picco_spire_pack(const picco_spire_t *g, uint8_t *buf, int cap)
{
    int o = 0;
    SPIRE_PUT8('I'); SPIRE_PUT8('S'); SPIRE_PUT8(1);  /* magic+ver */
    SPIRE_PUT32(g->rng);
    SPIRE_PUT8(g->phase);
    SPIRE_PUT16(g->best_floor); SPIRE_PUT16(g->runs);
    SPIRE_PUT16(g->wins);
    SPIRE_PUT8(g->act); SPIRE_PUT8(g->floor);
    SPIRE_PUT16(g->hp); SPIRE_PUT16(g->max_hp); SPIRE_PUT16(g->gold);
    SPIRE_PUT16(g->relics);
    SPIRE_PUT8(g->deck_n);
    for (int i = 0; i < g->deck_n; i++) SPIRE_PUT8(g->deck[i]);
    for (int i = 0; i < 3; i++) SPIRE_PUT8(g->nodes[i]);
    SPIRE_PUT8(g->won ? 1 : 0);
    SPIRE_PUT8(g->draw_n);
    for (int i = 0; i < g->draw_n; i++) SPIRE_PUT8(g->draw_pile[i]);
    SPIRE_PUT8(g->discard_n);
    for (int i = 0; i < g->discard_n; i++) SPIRE_PUT8(g->discard[i]);
    SPIRE_PUT8(g->hand_n);
    for (int i = 0; i < g->hand_n; i++) SPIRE_PUT8(g->hand[i]);
    SPIRE_PUT8(g->energy); SPIRE_PUT8(g->block);
    SPIRE_PUT8(g->strength); SPIRE_PUT8(g->player_vuln);
    SPIRE_PUT8(g->player_poison); SPIRE_PUT8(g->turn);
    SPIRE_PUT8((g->is_elite ? 1 : 0) | (g->is_boss ? 2 : 0) |
               (g->first_attack_done ? 4 : 0));
    for (int i = 0; i < 24; i++) SPIRE_PUT8(g->enemy_name[i]);
    SPIRE_PUT16(g->enemy_hp); SPIRE_PUT16(g->enemy_max_hp);
    SPIRE_PUT16(g->enemy_block);
    SPIRE_PUT8(g->enemy_atk); SPIRE_PUT8(g->enemy_strength);
    SPIRE_PUT8(g->enemy_vuln); SPIRE_PUT8(g->enemy_poison);
    SPIRE_PUT8(g->intent_type); SPIRE_PUT8(g->intent_value);
    for (int i = 0; i < 3; i++) SPIRE_PUT8(g->draft[i]);
    for (int i = 0; i < 3; i++) {
        SPIRE_PUT8(g->shop_cards[i]); SPIRE_PUT16(g->shop_prices[i]);
    }
    SPIRE_PUT8(g->shop_relic); SPIRE_PUT16(g->shop_relic_price);
    {
        int sold = 0;
        for (int i = 0; i < 6; i++) if (g->shop_sold[i]) sold |= 1 << i;
        SPIRE_PUT8(sold);
    }
    SPIRE_PUT8(g->event_id); SPIRE_PUT8(g->list_mode);
    SPIRE_PUT8(g->list_page); SPIRE_PUT8(g->return_phase);
    SPIRE_PUT16(g->last_gold); SPIRE_PUT8(g->last_relic);
    if (o + 4 > cap) return -1;
    uint32_t h = picco_spire_fnv(buf, o);
    SPIRE_PUT32(h);
    return o;
}

typedef struct { const uint8_t *buf; int len; int o; bool ok; }
    picco_spire_reader_t;
static int picco_spire_get8(picco_spire_reader_t *r)
{
    if (r->o >= r->len) { r->ok = false; return 0; }
    return r->buf[r->o++];
}
static int picco_spire_get16(picco_spire_reader_t *r)
{
    int lo = picco_spire_get8(r);
    int hi = picco_spire_get8(r);
    return lo | (hi << 8);
}
static uint32_t picco_spire_get32(picco_spire_reader_t *r)
{
    uint32_t lo = (uint32_t)picco_spire_get16(r);
    uint32_t hi = (uint32_t)picco_spire_get16(r);
    return lo | (hi << 16);
}
#define SPIRE_GET8()  picco_spire_get8(&rd)
#define SPIRE_GET16() picco_spire_get16(&rd)
#define SPIRE_GET32() picco_spire_get32(&rd)

static bool picco_spire_unpack(picco_spire_t *g, const uint8_t *buf,
                               int len)
{
    if (!buf || len < 8) return false;
    uint32_t stored = (uint32_t)buf[len - 4] |
                      ((uint32_t)buf[len - 3] << 8) |
                      ((uint32_t)buf[len - 2] << 16) |
                      ((uint32_t)buf[len - 1] << 24);
    if (picco_spire_fnv(buf, len - 4) != stored) return false;
    picco_spire_t t;
    memset(&t, 0, sizeof(t));
    picco_spire_reader_t rd = {buf, len, 0, true};
    if (SPIRE_GET8() != 'I' || SPIRE_GET8() != 'S' ||
        SPIRE_GET8() != 1)
        return false;
    t.rng = SPIRE_GET32();
    t.phase = (uint8_t)SPIRE_GET8();
    t.best_floor = (uint16_t)SPIRE_GET16();
    t.runs = (uint16_t)SPIRE_GET16();
    t.wins = (uint16_t)SPIRE_GET16();
    t.act = (uint8_t)SPIRE_GET8();
    t.floor = (uint8_t)SPIRE_GET8();
    t.hp = (int16_t)SPIRE_GET16();
    t.max_hp = (int16_t)SPIRE_GET16();
    t.gold = (int16_t)SPIRE_GET16();
    t.relics = (uint16_t)SPIRE_GET16();
    t.deck_n = (uint8_t)SPIRE_GET8();
    if (t.deck_n > PICCO_SPIRE_DECK_MAX) return false;
    for (int i = 0; i < t.deck_n; i++) t.deck[i] = (uint8_t)SPIRE_GET8();
    for (int i = 0; i < 3; i++) t.nodes[i] = (uint8_t)SPIRE_GET8();
    t.won = SPIRE_GET8() != 0;
    t.draw_n = (uint8_t)SPIRE_GET8();
    if (t.draw_n > PICCO_SPIRE_DECK_MAX) return false;
    for (int i = 0; i < t.draw_n; i++)
        t.draw_pile[i] = (uint8_t)SPIRE_GET8();
    t.discard_n = (uint8_t)SPIRE_GET8();
    if (t.discard_n > PICCO_SPIRE_DECK_MAX) return false;
    for (int i = 0; i < t.discard_n; i++)
        t.discard[i] = (uint8_t)SPIRE_GET8();
    t.hand_n = (uint8_t)SPIRE_GET8();
    if (t.hand_n > PICCO_SPIRE_HAND_MAX) return false;
    for (int i = 0; i < t.hand_n; i++) t.hand[i] = (uint8_t)SPIRE_GET8();
    t.energy = (int8_t)SPIRE_GET8();
    t.block = (int8_t)SPIRE_GET8();
    t.strength = (int8_t)SPIRE_GET8();
    t.player_vuln = (int8_t)SPIRE_GET8();
    t.player_poison = (int8_t)SPIRE_GET8();
    t.turn = (uint8_t)SPIRE_GET8();
    {
        int f = SPIRE_GET8();
        t.is_elite = (f & 1) != 0;
        t.is_boss = (f & 2) != 0;
        t.first_attack_done = (f & 4) != 0;
    }
    for (int i = 0; i < 24; i++) t.enemy_name[i] = (char)SPIRE_GET8();
    t.enemy_name[23] = 0;
    t.enemy_hp = (int16_t)SPIRE_GET16();
    t.enemy_max_hp = (int16_t)SPIRE_GET16();
    t.enemy_block = (int16_t)SPIRE_GET16();
    t.enemy_atk = (int8_t)SPIRE_GET8();
    t.enemy_strength = (int8_t)SPIRE_GET8();
    t.enemy_vuln = (int8_t)SPIRE_GET8();
    t.enemy_poison = (int8_t)SPIRE_GET8();
    t.intent_type = (uint8_t)SPIRE_GET8();
    t.intent_value = (int8_t)SPIRE_GET8();
    for (int i = 0; i < 3; i++) t.draft[i] = (uint8_t)SPIRE_GET8();
    for (int i = 0; i < 3; i++) {
        t.shop_cards[i] = (uint8_t)SPIRE_GET8();
        t.shop_prices[i] = (int16_t)SPIRE_GET16();
    }
    t.shop_relic = (uint8_t)SPIRE_GET8();
    t.shop_relic_price = (int16_t)SPIRE_GET16();
    {
        int sold = SPIRE_GET8();
        for (int i = 0; i < 6; i++) t.shop_sold[i] = (sold & (1 << i)) != 0;
    }
    t.event_id = (uint8_t)SPIRE_GET8();
    t.list_mode = (uint8_t)SPIRE_GET8();
    t.list_page = (uint8_t)SPIRE_GET8();
    t.return_phase = (uint8_t)SPIRE_GET8();
    t.last_gold = (int16_t)SPIRE_GET16();
    t.last_relic = (uint8_t)SPIRE_GET8();
    if (!rd.ok || rd.o != len - 4) return false;
    /* Range validation: forged saves rejected. */
    if (t.phase > PICCO_SPIRE_OVER) return false;
    if (t.act < 1 || t.act > PICCO_SPIRE_ACTS) return false;
    if (t.floor < 1 || t.floor > PICCO_SPIRE_FLOORS) return false;
    if (t.max_hp < 1 || t.max_hp > 300) return false;
    if (t.hp < 0 || t.hp > t.max_hp) return false;
    if (t.gold < 0 || t.gold > 9999) return false;
    if (t.intent_type > PICCO_SPIRE_INTENT_POISON) return false;
    for (int i = 0; i < 3; i++)
        if (t.nodes[i] > PICCO_SPIRE_NODE_BOSS) return false;
    const uint8_t *piles[4] = {t.deck, t.draw_pile, t.discard, t.hand};
    int counts[4] = {t.deck_n, t.draw_n, t.discard_n, t.hand_n};
    for (int p = 0; p < 4; p++)
        for (int i = 0; i < counts[p]; i++)
            if ((piles[p][i] & ~PICCO_SPIRE_UPGRADED) >=
                PICCO_SPIRE_CARD_COUNT)
                return false;
    *g = t;
    return true;
}

#undef SPIRE_PUT8
#undef SPIRE_PUT16
#undef SPIRE_PUT32
#undef SPIRE_GET8
#undef SPIRE_GET16
#undef SPIRE_GET32

#endif /* PICCO_SPIRE_H */
