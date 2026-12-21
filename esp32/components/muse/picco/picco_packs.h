/* Card Pack Ripping (generic): rip packs of five dash/manga cards,
 * fill a 40-card album. Paper coins only, earned in-game: daily
 * claim, duplicate refunds. Duplicates also become dust, dust
 * crafts missing cards. Rarity per mille 700/220/65/15 with the
 * last slot rare-or-better; pity guarantees epic-or-better within
 * 10 packs and a legendary within 40. Pure logic; UI in
 * picco_ui.cpp. */
#ifndef PICCO_PACKS_H
#define PICCO_PACKS_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PICCO_PK_CARDS 40
#define PICCO_PK_COMMON_N 20
#define PICCO_PK_RARE_N 12
#define PICCO_PK_EPIC_N 6
#define PICCO_PK_LEG_N 2
#define PICCO_PK_PER_PACK 5
#define PICCO_PK_PACK_COST 100
#define PICCO_PK_START_COINS 300
#define PICCO_PK_DAILY_COINS 200
#define PICCO_PK_COMPLETE_COINS 1000
#define PICCO_PK_PITY_EPIC 10
#define PICCO_PK_PITY_LEG 40
#define PICCO_PK_SAVE_MAX 128

enum {
    PICCO_PK_COMMON = 0,
    PICCO_PK_RARE,
    PICCO_PK_EPIC,
    PICCO_PK_LEGENDARY,
};
enum {
    PICCO_PK_MENU = 0,
    PICCO_PK_PACK,      /* ripping: cards face down until tapped */
    PICCO_PK_ALBUM,
};
enum {
    PICCO_PK_NONE = 0,  /* reveal refused / already revealed */
    PICCO_PK_NEW,
    PICCO_PK_DUP,
};

static const char *const PICCO_PK_RARITY_NAMES[4] = {
    "COMMON", "RARE", "EPIC", "LEGENDARY",
};

/* Ordered by rarity: 20 common, 12 rare, 6 epic, 2 legendary. */
static const char *const PICCO_PK_NAMES[PICCO_PK_CARDS] = {
    "INK DROP", "PAGE TURN", "PENCIL DASH", "ERASER DASH",
    "BOOKMARK", "TEA CUP DASH", "RAIN BOOT", "BUS STOP DASH",
    "PAPER BOAT", "LANTERN DASH", "SNOW DAY", "CAT NAP DASH",
    "RAMEN BOWL", "TRAIN SEAT", "UMBRELLA", "STICKER DASH",
    "NOTEBOOK", "DUMPLING", "MOCHI DASH", "BUBBLE TEA",
    "MOON DASH", "STAR SAILOR", "WAVE RIDER", "FOX SPIRIT",
    "ROBOT BUDDY", "DRAGON PUP", "WIZARD DASH", "PIRATE DASH",
    "KNIGHT DASH", "NINJA DASH", "SAMURAI DASH", "MECHA DASH",
    "GOLDEN DASH", "COSMIC DASH", "PHOENIX DASH", "TIME KEEPER",
    "STORM DASH", "CRYSTAL DASH",
    "ETERNAL DASH", "FIRST INK",
};

typedef struct {
    uint32_t rng;
    int32_t coins;
    int32_t dust;
    uint8_t owned[PICCO_PK_CARDS];   /* 0/1; dupes convert at once */
    uint8_t phase;
    int8_t pack[PICCO_PK_PER_PACK];  /* card ids, -1 when no pack */
    uint8_t revealed_mask;
    uint8_t result[PICCO_PK_PER_PACK]; /* PICCO_PK_NONE/NEW/DUP */
    uint8_t selected;                /* album cursor, 255 = none */
    uint8_t pity_epic;               /* packs since epic-or-better */
    uint8_t pity_leg;                /* packs since legendary */
    uint8_t best_rarity;
    bool complete_bonus;
    uint32_t last_claim_ymd;
    int32_t packs;
    int32_t pulls;
    int32_t dupes;
    int32_t crafted;
    int32_t claims;
} picco_packs_t;

static inline int picco_packs_rarity(int id)
{
    if (id < 0 || id >= PICCO_PK_CARDS) return -1;
    if (id < PICCO_PK_COMMON_N) return PICCO_PK_COMMON;
    if (id < PICCO_PK_COMMON_N + PICCO_PK_RARE_N) return PICCO_PK_RARE;
    if (id < PICCO_PK_COMMON_N + PICCO_PK_RARE_N + PICCO_PK_EPIC_N)
        return PICCO_PK_EPIC;
    return PICCO_PK_LEGENDARY;
}

static inline int picco_packs_dup_dust(int rarity)
{
    static const int v[4] = {5, 20, 80, 300};
    return (rarity >= 0 && rarity < 4) ? v[rarity] : 0;
}
static inline int picco_packs_dup_coins(int rarity)
{
    static const int v[4] = {10, 25, 60, 200};
    return (rarity >= 0 && rarity < 4) ? v[rarity] : 0;
}
static inline int picco_packs_craft_cost(int rarity)
{
    static const int v[4] = {20, 80, 300, 1000};
    return (rarity >= 0 && rarity < 4) ? v[rarity] : 0;
}

/* Exact rarity table. Normal slot per mille; guaranteed slot
 * (last card) is rare-or-better over a 300 roll. */
static inline int picco_packs_roll_rarity(int roll, bool guaranteed)
{
    if (guaranteed) {
        if (roll < 220) return PICCO_PK_RARE;
        if (roll < 285) return PICCO_PK_EPIC;
        return PICCO_PK_LEGENDARY;
    }
    if (roll < 700) return PICCO_PK_COMMON;
    if (roll < 920) return PICCO_PK_RARE;
    if (roll < 985) return PICCO_PK_EPIC;
    return PICCO_PK_LEGENDARY;
}

static inline uint32_t picco_packs_rand(picco_packs_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static inline void picco_packs_init(picco_packs_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x9E3779B9u;
    g->coins = PICCO_PK_START_COINS;
    g->phase = PICCO_PK_MENU;
    g->selected = 255;
    for (int i = 0; i < PICCO_PK_PER_PACK; i++) g->pack[i] = -1;
}

static inline int picco_packs_owned(const picco_packs_t *g)
{
    int n = 0;
    for (int i = 0; i < PICCO_PK_CARDS; i++)
        if (g->owned[i]) n++;
    return n;
}

static inline bool picco_packs_claim_daily(picco_packs_t *g, uint32_t ymd)
{
    if (!ymd || g->last_claim_ymd == ymd) return false;
    g->last_claim_ymd = ymd;
    g->coins += PICCO_PK_DAILY_COINS;
    g->claims++;
    return true;
}

static inline int picco_packs_draw_card(picco_packs_t *g, int rarity)
{
    static const int base[4] = {
        0, PICCO_PK_COMMON_N,
        PICCO_PK_COMMON_N + PICCO_PK_RARE_N,
        PICCO_PK_COMMON_N + PICCO_PK_RARE_N + PICCO_PK_EPIC_N,
    };
    static const int span[4] = {
        PICCO_PK_COMMON_N, PICCO_PK_RARE_N,
        PICCO_PK_EPIC_N, PICCO_PK_LEG_N,
    };
    return base[rarity] +
           (int)(picco_packs_rand(g) % (uint32_t)span[rarity]);
}

static inline bool picco_packs_buy(picco_packs_t *g)
{
    if (g->phase == PICCO_PK_PACK) return false;
    if (g->coins < PICCO_PK_PACK_COST) return false;
    g->coins -= PICCO_PK_PACK_COST;
    g->packs++;
    int best = PICCO_PK_COMMON;
    for (int i = 0; i < PICCO_PK_PER_PACK; i++) {
        bool guaranteed = i == PICCO_PK_PER_PACK - 1;
        int roll = (int)(picco_packs_rand(g) %
                         (guaranteed ? 300u : 1000u));
        int rarity = picco_packs_roll_rarity(roll, guaranteed);
        /* Pity overrides the last slot. */
        if (guaranteed && g->pity_leg >= PICCO_PK_PITY_LEG - 1)
            rarity = PICCO_PK_LEGENDARY;
        else if (guaranteed && g->pity_epic >= PICCO_PK_PITY_EPIC - 1 &&
                 rarity < PICCO_PK_EPIC)
            rarity = (picco_packs_rand(g) % 5u == 0)
                         ? PICCO_PK_LEGENDARY : PICCO_PK_EPIC;
        g->pack[i] = (int8_t)picco_packs_draw_card(g, rarity);
        g->result[i] = PICCO_PK_NONE;
        if (rarity > best) best = rarity;
    }
    g->revealed_mask = 0;
    g->pity_epic = best >= PICCO_PK_EPIC ? 0 : g->pity_epic + 1;
    g->pity_leg = best >= PICCO_PK_LEGENDARY ? 0 : g->pity_leg + 1;
    if (best > g->best_rarity) g->best_rarity = (uint8_t)best;
    g->phase = PICCO_PK_PACK;
    return true;
}

static inline void picco_packs_check_complete(picco_packs_t *g)
{
    if (!g->complete_bonus &&
        picco_packs_owned(g) == PICCO_PK_CARDS) {
        g->complete_bonus = true;
        g->coins += PICCO_PK_COMPLETE_COINS;
    }
}

static inline int picco_packs_reveal(picco_packs_t *g, int slot)
{
    if (g->phase != PICCO_PK_PACK) return PICCO_PK_NONE;
    if (slot < 0 || slot >= PICCO_PK_PER_PACK) return PICCO_PK_NONE;
    if (g->revealed_mask & (1u << slot)) return PICCO_PK_NONE;
    int id = g->pack[slot];
    if (id < 0 || id >= PICCO_PK_CARDS) return PICCO_PK_NONE;
    g->revealed_mask |= (uint8_t)(1u << slot);
    g->pulls++;
    int res;
    if (g->owned[id]) {
        int rarity = picco_packs_rarity(id);
        g->dust += picco_packs_dup_dust(rarity);
        g->coins += picco_packs_dup_coins(rarity);
        g->dupes++;
        res = PICCO_PK_DUP;
    } else {
        g->owned[id] = 1;
        res = PICCO_PK_NEW;
        picco_packs_check_complete(g);
    }
    g->result[slot] = (uint8_t)res;
    return res;
}

static inline int picco_packs_reveal_all(picco_packs_t *g)
{
    int n = 0;
    for (int i = 0; i < PICCO_PK_PER_PACK; i++)
        if (picco_packs_reveal(g, i) != PICCO_PK_NONE) n++;
    return n;
}

static inline bool picco_packs_finish(picco_packs_t *g)
{
    if (g->phase != PICCO_PK_PACK) return false;
    if (g->revealed_mask != (1u << PICCO_PK_PER_PACK) - 1) return false;
    g->phase = PICCO_PK_MENU;
    for (int i = 0; i < PICCO_PK_PER_PACK; i++) {
        g->pack[i] = -1;
        g->result[i] = PICCO_PK_NONE;
    }
    g->revealed_mask = 0;
    return true;
}

static inline bool picco_packs_set_phase(picco_packs_t *g, int phase)
{
    if (phase != PICCO_PK_MENU && phase != PICCO_PK_ALBUM) return false;
    if (g->phase == PICCO_PK_PACK) return false;
    g->phase = (uint8_t)phase;
    return true;
}

static inline bool picco_packs_craft(picco_packs_t *g, int id)
{
    if (id < 0 || id >= PICCO_PK_CARDS) return false;
    if (g->phase == PICCO_PK_PACK) return false;
    if (g->owned[id]) return false;
    int cost = picco_packs_craft_cost(picco_packs_rarity(id));
    if (g->dust < cost) return false;
    g->dust -= cost;
    g->owned[id] = 1;
    g->crafted++;
    picco_packs_check_complete(g);
    return true;
}

/* ── Save: fixed layout + FNV-1a checksum, range validated ── */
#define PICCO_PK_SAVE_LEN (4 + 4 + 4 + PICCO_PK_CARDS + 1 + \
                           PICCO_PK_PER_PACK + 1 + PICCO_PK_PER_PACK + \
                           1 + 1 + 1 + 1 + 1 + 4 + 4 * 5 + 4)

static inline uint32_t picco_packs_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}
static inline void picco_packs_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline uint32_t picco_packs_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline int picco_packs_pack(const picco_packs_t *g,
                                   uint8_t *buf, int cap)
{
    if (cap < PICCO_PK_SAVE_LEN) return 0;
    uint8_t *p = buf;
    picco_packs_put32(p, g->rng); p += 4;
    picco_packs_put32(p, (uint32_t)g->coins); p += 4;
    picco_packs_put32(p, (uint32_t)g->dust); p += 4;
    memcpy(p, g->owned, PICCO_PK_CARDS); p += PICCO_PK_CARDS;
    *p++ = g->phase;
    for (int i = 0; i < PICCO_PK_PER_PACK; i++)
        *p++ = (uint8_t)(g->pack[i] + 1);
    *p++ = g->revealed_mask;
    memcpy(p, g->result, PICCO_PK_PER_PACK); p += PICCO_PK_PER_PACK;
    *p++ = g->selected;
    *p++ = g->pity_epic;
    *p++ = g->pity_leg;
    *p++ = g->best_rarity;
    *p++ = g->complete_bonus ? 1 : 0;
    picco_packs_put32(p, g->last_claim_ymd); p += 4;
    picco_packs_put32(p, (uint32_t)g->packs); p += 4;
    picco_packs_put32(p, (uint32_t)g->pulls); p += 4;
    picco_packs_put32(p, (uint32_t)g->dupes); p += 4;
    picco_packs_put32(p, (uint32_t)g->crafted); p += 4;
    picco_packs_put32(p, (uint32_t)g->claims); p += 4;
    picco_packs_put32(p, picco_packs_fnv(buf, (int)(p - buf)));
    p += 4;
    return (int)(p - buf);
}

static inline bool picco_packs_unpack(picco_packs_t *g,
                                      const uint8_t *buf, int len)
{
    if (len != PICCO_PK_SAVE_LEN) return false;
    if (picco_packs_get32(buf + len - 4) !=
        picco_packs_fnv(buf, len - 4))
        return false;
    picco_packs_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = buf;
    t.rng = picco_packs_get32(p); p += 4;
    t.coins = (int32_t)picco_packs_get32(p); p += 4;
    t.dust = (int32_t)picco_packs_get32(p); p += 4;
    if (t.coins < 0 || t.coins > 100000000) return false;
    if (t.dust < 0 || t.dust > 100000000) return false;
    memcpy(t.owned, p, PICCO_PK_CARDS); p += PICCO_PK_CARDS;
    for (int i = 0; i < PICCO_PK_CARDS; i++)
        if (t.owned[i] > 1) return false;
    t.phase = *p++;
    if (t.phase > PICCO_PK_ALBUM) return false;
    for (int i = 0; i < PICCO_PK_PER_PACK; i++) {
        int v = *p++;
        if (v > PICCO_PK_CARDS) return false;
        t.pack[i] = (int8_t)(v - 1);
    }
    t.revealed_mask = *p++;
    if (t.revealed_mask & ~((1u << PICCO_PK_PER_PACK) - 1))
        return false;
    memcpy(t.result, p, PICCO_PK_PER_PACK); p += PICCO_PK_PER_PACK;
    for (int i = 0; i < PICCO_PK_PER_PACK; i++) {
        if (t.result[i] > PICCO_PK_DUP) return false;
        bool revealed = (t.revealed_mask & (1u << i)) != 0;
        if (revealed != (t.result[i] != PICCO_PK_NONE)) return false;
        if (t.phase == PICCO_PK_PACK && t.pack[i] < 0) return false;
        if (revealed && !t.owned[t.pack[i]]) return false;
    }
    if (t.phase != PICCO_PK_PACK && t.revealed_mask) return false;
    t.selected = *p++;
    if (t.selected != 255 && t.selected >= PICCO_PK_CARDS) return false;
    t.pity_epic = *p++;
    t.pity_leg = *p++;
    if (t.pity_epic >= PICCO_PK_PITY_EPIC) return false;
    if (t.pity_leg >= PICCO_PK_PITY_LEG) return false;
    t.best_rarity = *p++;
    if (t.best_rarity > PICCO_PK_LEGENDARY) return false;
    int bonus = *p++;
    if (bonus > 1) return false;
    t.complete_bonus = bonus != 0;
    t.last_claim_ymd = picco_packs_get32(p); p += 4;
    t.packs = (int32_t)picco_packs_get32(p); p += 4;
    t.pulls = (int32_t)picco_packs_get32(p); p += 4;
    t.dupes = (int32_t)picco_packs_get32(p); p += 4;
    t.crafted = (int32_t)picco_packs_get32(p); p += 4;
    t.claims = (int32_t)picco_packs_get32(p); p += 4;
    if (t.packs < 0 || t.pulls < 0 || t.dupes < 0 ||
        t.crafted < 0 || t.claims < 0)
        return false;
    *g = t;
    return true;
}

#endif
