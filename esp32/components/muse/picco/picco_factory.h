/* Factory builder automation pure logic: 12x8 grid, miners on
 * ore patches, directional belts, smelters (ore -> plate),
 * assemblers (gear/circuit/widget recipes), solar power,
 * hub deliveries, sequential contracts, research unlocks.
 * Deterministic stepped tick: machines progress, then items
 * transfer simultaneously (one belt cell per tick).
 * Header-only, host-tested. */
#ifndef PICCO_FACTORY_LOGIC_H
#define PICCO_FACTORY_LOGIC_H

#include <stdint.h>
#include <string.h>

#define PICCO_FAC_W 12
#define PICCO_FAC_H 8
#define PICCO_FAC_CELLS (PICCO_FAC_W * PICCO_FAC_H)
#define PICCO_FAC_ITEMS 8      /* item ids 0..7 (0 = none) */
#define PICCO_FAC_BUF_MAX 8
#define PICCO_FAC_SAVE_MAX 2600

/* Items (also terrain ids for the two ores). */
enum {
    PICCO_FAC_NONE = 0,
    PICCO_FAC_IRON_ORE,
    PICCO_FAC_COPPER_ORE,
    PICCO_FAC_IRON_PLATE,
    PICCO_FAC_COPPER_PLATE,
    PICCO_FAC_GEAR,
    PICCO_FAC_CIRCUIT,
    PICCO_FAC_WIDGET,
};
static const char *const PICCO_FAC_ITEM_NAMES[PICCO_FAC_ITEMS] = {
    "-", "IRON ORE", "COPPER ORE", "IRON PLATE",
    "COPPER PLATE", "GEAR", "CIRCUIT", "WIDGET",
};

/* Buildings / build tools. */
enum {
    PICCO_FAC_EMPTY = 0,
    PICCO_FAC_MINER,
    PICCO_FAC_BELT,
    PICCO_FAC_SMELTER,
    PICCO_FAC_ASSEMBLER,
    PICCO_FAC_SOLAR,
    PICCO_FAC_HUB,
};
static const char *const PICCO_FAC_BLD_NAMES[7] = {
    "-", "MINER", "BELT", "SMELTER", "ASSEMBLER", "SOLAR", "HUB",
};
static const int16_t PICCO_FAC_COST[7] = {0, 10, 1, 15, 20, 15, 25};

/* Directions clockwise from north. */
enum { PICCO_FAC_N = 0, PICCO_FAC_E, PICCO_FAC_S, PICCO_FAC_WD };
static const int8_t PICCO_FAC_DR[4] = {-1, 0, 1, 0};
static const int8_t PICCO_FAC_DC[4] = {0, 1, 0, -1};

/* Research levels: 1 assembler, 2 circuits, 3 widgets, 4 turbo. */
#define PICCO_FAC_RESEARCH_MAX 4
static const char *const PICCO_FAC_RESEARCH_NAMES[5] = {
    "-", "ASSEMBLER", "CIRCUITS", "WIDGETS", "TURBO",
};
static const int16_t PICCO_FAC_RESEARCH_COST[5] = {0, 1, 2, 3, 4};

/* Contracts: sequential delivery goals, then endless scaling. */
#define PICCO_FAC_CONTRACTS 6
static const uint8_t PICCO_FAC_CONTRACT_ITEM[PICCO_FAC_CONTRACTS] = {
    PICCO_FAC_IRON_PLATE, PICCO_FAC_COPPER_PLATE, PICCO_FAC_GEAR,
    PICCO_FAC_CIRCUIT, PICCO_FAC_WIDGET, PICCO_FAC_WIDGET,
};
static const uint16_t PICCO_FAC_CONTRACT_NEED[PICCO_FAC_CONTRACTS] = {
    10, 10, 8, 6, 4, 10,
};

typedef struct {
    uint8_t terrain[PICCO_FAC_CELLS];   /* 0, iron ore, copper ore */
    uint8_t bld[PICCO_FAC_CELLS];
    uint8_t dir[PICCO_FAC_CELLS];       /* output direction */
    uint8_t item[PICCO_FAC_CELLS];      /* item riding a belt */
    uint8_t recipe[PICCO_FAC_CELLS];    /* assembler output item */
    uint8_t ready[PICCO_FAC_CELLS];     /* miner finished item waiting */
    uint8_t inbuf[PICCO_FAC_CELLS * PICCO_FAC_ITEMS];
    uint8_t outbuf[PICCO_FAC_CELLS * PICCO_FAC_ITEMS];
    uint16_t timer[PICCO_FAC_CELLS];    /* machine progress x100 */
    int32_t coins;
    uint16_t research_pts;
    uint8_t research;                   /* highest unlock bought */
    uint8_t contract;                   /* current contract index */
    uint16_t contract_got;
    uint16_t contracts_done;
    uint16_t best_contracts;
    uint32_t delivered[PICCO_FAC_ITEMS];
    uint32_t total_delivered;
    uint32_t built;
    uint32_t ticks;
    uint32_t rng;
} picco_factory_t;

static uint32_t picco_factory_rand(picco_factory_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static void picco_factory_init(picco_factory_t *g, uint32_t seed)
{
    uint16_t best = g->best_contracts;
    memset(g, 0, sizeof(*g));
    g->best_contracts = best;
    g->rng = seed ? seed : 0xFAC70u;
    g->coins = 150;
    /* Two ore clusters: iron west, copper east-ish, jittered. */
    for (int k = 0; k < 2; k++) {
        int ore = k ? PICCO_FAC_COPPER_ORE : PICCO_FAC_IRON_ORE;
        int cr = 1 + (int)(picco_factory_rand(g) % (PICCO_FAC_H - 2));
        int cc = k ? 7 + (int)(picco_factory_rand(g) % 4)
                   : 1 + (int)(picco_factory_rand(g) % 3);
        for (int dr = -1; dr <= 1; dr++)
            for (int dc = -1; dc <= 1; dc++) {
                int r = cr + dr, c = cc + dc;
                if (r < 0 || c < 0 || r >= PICCO_FAC_H || c >= PICCO_FAC_W)
                    continue;
                if ((dr || dc) && (picco_factory_rand(g) % 3) == 0)
                    continue;           /* ragged patch edges */
                if (!g->terrain[r * PICCO_FAC_W + c])
                    g->terrain[r * PICCO_FAC_W + c] = (uint8_t)ore;
            }
        g->terrain[cr * PICCO_FAC_W + cc] = (uint8_t)ore;
    }
}

static int picco_factory_contract_item(const picco_factory_t *g)
{
    int i = g->contract < PICCO_FAC_CONTRACTS ? g->contract
                                              : PICCO_FAC_CONTRACTS - 1;
    return PICCO_FAC_CONTRACT_ITEM[i];
}

static int picco_factory_contract_need(const picco_factory_t *g)
{
    if (g->contract < PICCO_FAC_CONTRACTS)
        return PICCO_FAC_CONTRACT_NEED[g->contract];
    return 10 + (g->contract - PICCO_FAC_CONTRACTS + 1) * 5;
}

static int picco_factory_power_supply(const picco_factory_t *g)
{
    int n = 0;
    for (int i = 0; i < PICCO_FAC_CELLS; i++)
        if (g->bld[i] == PICCO_FAC_SOLAR) n++;
    return n * (g->research >= 4 ? 20 : 10);
}

static int picco_factory_power_demand(const picco_factory_t *g)
{
    int d = 0;
    for (int i = 0; i < PICCO_FAC_CELLS; i++) {
        if (g->bld[i] == PICCO_FAC_MINER) d += 2;
        else if (g->bld[i] == PICCO_FAC_SMELTER) d += 3;
        else if (g->bld[i] == PICCO_FAC_ASSEMBLER) d += 4;
    }
    return d;
}

/* Percent machine speed from the power balance (0..100). */
static int picco_factory_power_pct(const picco_factory_t *g)
{
    int demand = picco_factory_power_demand(g);
    if (!demand) return 100;
    int pct = picco_factory_power_supply(g) * 100 / demand;
    return pct > 100 ? 100 : pct;
}

static int picco_factory_place(picco_factory_t *g, int tool,
                               int r, int c, int dir)
{
    if (tool < PICCO_FAC_MINER || tool > PICCO_FAC_HUB) return 0;
    if (r < 0 || c < 0 || r >= PICCO_FAC_H || c >= PICCO_FAC_W) return 0;
    int i = r * PICCO_FAC_W + c;
    if (g->bld[i]) return 0;
    if (tool == PICCO_FAC_MINER) {
        if (!g->terrain[i]) return 0;   /* miners sit on ore */
    } else if (g->terrain[i]) {
        return 0;                       /* keep patches clear */
    }
    if (tool == PICCO_FAC_ASSEMBLER && g->research < 1) return 0;
    if (g->coins < PICCO_FAC_COST[tool]) return 0;
    g->coins -= PICCO_FAC_COST[tool];
    g->bld[i] = (uint8_t)tool;
    g->dir[i] = (uint8_t)(dir & 3);
    g->item[i] = PICCO_FAC_NONE;
    g->ready[i] = PICCO_FAC_NONE;
    g->timer[i] = 0;
    g->recipe[i] = PICCO_FAC_GEAR;
    memset(&g->inbuf[i * PICCO_FAC_ITEMS], 0, PICCO_FAC_ITEMS);
    memset(&g->outbuf[i * PICCO_FAC_ITEMS], 0, PICCO_FAC_ITEMS);
    g->built++;
    return 1;
}

static int picco_factory_delete(picco_factory_t *g, int r, int c)
{
    if (r < 0 || c < 0 || r >= PICCO_FAC_H || c >= PICCO_FAC_W) return 0;
    int i = r * PICCO_FAC_W + c;
    if (!g->bld[i]) return 0;
    int refund = PICCO_FAC_COST[g->bld[i]] / 2;
    g->coins += refund > 0 ? refund : 1;   /* half refund, min 1 */
    g->bld[i] = PICCO_FAC_EMPTY;
    g->item[i] = PICCO_FAC_NONE;
    g->ready[i] = PICCO_FAC_NONE;
    g->timer[i] = 0;
    memset(&g->inbuf[i * PICCO_FAC_ITEMS], 0, PICCO_FAC_ITEMS);
    memset(&g->outbuf[i * PICCO_FAC_ITEMS], 0, PICCO_FAC_ITEMS);
    return 1;
}

static int picco_factory_rotate(picco_factory_t *g, int r, int c)
{
    if (r < 0 || c < 0 || r >= PICCO_FAC_H || c >= PICCO_FAC_W) return 0;
    int i = r * PICCO_FAC_W + c;
    if (!g->bld[i] || g->bld[i] == PICCO_FAC_SOLAR ||
        g->bld[i] == PICCO_FAC_HUB)
        return 0;
    g->dir[i] = (uint8_t)((g->dir[i] + 1) & 3);
    return 1;
}

/* Assembler recipe cycle, gated by research. Returns 1 on change. */
static int picco_factory_cycle_recipe(picco_factory_t *g, int r, int c)
{
    if (r < 0 || c < 0 || r >= PICCO_FAC_H || c >= PICCO_FAC_W) return 0;
    int i = r * PICCO_FAC_W + c;
    if (g->bld[i] != PICCO_FAC_ASSEMBLER) return 0;
    int next = g->recipe[i] + 1;
    if (next > PICCO_FAC_WIDGET) next = PICCO_FAC_GEAR;
    if (next == PICCO_FAC_CIRCUIT && g->research < 2) return 0;
    if (next == PICCO_FAC_WIDGET && g->research < 3) return 0;
    g->recipe[i] = (uint8_t)next;
    g->timer[i] = 0;
    return 1;
}

static int picco_factory_research_cost(const picco_factory_t *g)
{
    if (g->research >= PICCO_FAC_RESEARCH_MAX) return 0;
    return PICCO_FAC_RESEARCH_COST[g->research + 1];
}

static int picco_factory_buy_research(picco_factory_t *g)
{
    int cost = picco_factory_research_cost(g);
    if (!cost || g->research_pts < cost) return 0;
    g->research_pts = (uint16_t)(g->research_pts - cost);
    g->research++;
    return 1;
}

/* Recipe inputs for an assembler output; returns input count. */
static int picco_factory_recipe_inputs(int out, int in_item[2],
                                       int in_n[2])
{
    if (out == PICCO_FAC_GEAR) {
        in_item[0] = PICCO_FAC_IRON_PLATE; in_n[0] = 2; return 1;
    }
    if (out == PICCO_FAC_CIRCUIT) {
        in_item[0] = PICCO_FAC_COPPER_PLATE; in_n[0] = 1;
        in_item[1] = PICCO_FAC_GEAR; in_n[1] = 1; return 2;
    }
    if (out == PICCO_FAC_WIDGET) {
        in_item[0] = PICCO_FAC_GEAR; in_n[0] = 1;
        in_item[1] = PICCO_FAC_CIRCUIT; in_n[1] = 1; return 2;
    }
    return 0;
}

/* Can cell i accept one `item` right now (snapshot occupancy)? */
static int picco_factory_accepts(const picco_factory_t *g, int i, int item,
                                 const uint8_t *belt_item)
{
    if (item <= PICCO_FAC_NONE || item >= PICCO_FAC_ITEMS) return 0;
    switch (g->bld[i]) {
    case PICCO_FAC_BELT:
        return belt_item[i] == PICCO_FAC_NONE;
    case PICCO_FAC_HUB:
        return 1;
    case PICCO_FAC_SMELTER:
        return (item == PICCO_FAC_IRON_ORE ||
                item == PICCO_FAC_COPPER_ORE) &&
               g->inbuf[i * PICCO_FAC_ITEMS + item] < PICCO_FAC_BUF_MAX;
    case PICCO_FAC_ASSEMBLER: {
        int in_item[2], in_n[2];
        int n = picco_factory_recipe_inputs(g->recipe[i], in_item, in_n);
        for (int k = 0; k < n; k++)
            if (in_item[k] == item)
                return g->inbuf[i * PICCO_FAC_ITEMS + item] <
                       PICCO_FAC_BUF_MAX;
        return 0;
    }
    default:
        return 0;
    }
}

static void picco_factory_deliver(picco_factory_t *g, int item)
{
    g->delivered[item]++;
    g->total_delivered++;
    g->coins += 1;                      /* hub pays per item */
    if (item == picco_factory_contract_item(g)) {
        g->contract_got++;
        if (g->contract_got >= picco_factory_contract_need(g)) {
            g->contract_got = 0;
            g->contract++;
            g->contracts_done++;
            if (g->contracts_done > g->best_contracts)
                g->best_contracts = g->contracts_done;
            g->coins += 40 + g->contracts_done * 10;
            g->research_pts = (uint16_t)(g->research_pts + 1 +
                                         (g->contracts_done > 2));
        }
    }
}

/* One simulation tick. */
static void picco_factory_tick(picco_factory_t *g)
{
    g->ticks++;
    int pct = picco_factory_power_pct(g);
    int turbo = g->research >= 4 ? 125 : 100;

    /* Phase 1: machines progress (scaled by power). */
    for (int i = 0; i < PICCO_FAC_CELLS; i++) {
        int b = g->bld[i];
        if (b == PICCO_FAC_MINER) {
            if (g->ready[i] || !g->terrain[i]) continue;
            g->timer[i] = (uint16_t)(g->timer[i] + pct * turbo / 100);
            if (g->timer[i] >= 300) {   /* ~3 ticks per ore */
                g->timer[i] = 0;
                g->ready[i] = g->terrain[i];
            }
        } else if (b == PICCO_FAC_SMELTER) {
            int ore = g->inbuf[i * PICCO_FAC_ITEMS + PICCO_FAC_IRON_ORE]
                          ? PICCO_FAC_IRON_ORE
                      : g->inbuf[i * PICCO_FAC_ITEMS + PICCO_FAC_COPPER_ORE]
                          ? PICCO_FAC_COPPER_ORE : 0;
            int plate = ore == PICCO_FAC_IRON_ORE ? PICCO_FAC_IRON_PLATE
                                                   : PICCO_FAC_COPPER_PLATE;
            if (!ore || g->outbuf[i * PICCO_FAC_ITEMS + plate] >=
                            PICCO_FAC_BUF_MAX) {
                g->timer[i] = 0;
                continue;
            }
            g->timer[i] = (uint16_t)(g->timer[i] + pct * turbo / 100);
            if (g->timer[i] >= 400) {
                g->timer[i] = 0;
                g->inbuf[i * PICCO_FAC_ITEMS + ore]--;
                g->outbuf[i * PICCO_FAC_ITEMS + plate]++;
            }
        } else if (b == PICCO_FAC_ASSEMBLER) {
            int in_item[2], in_n[2];
            int n = picco_factory_recipe_inputs(g->recipe[i],
                                                in_item, in_n);
            int ok = n > 0 &&
                     g->outbuf[i * PICCO_FAC_ITEMS + g->recipe[i]] <
                         PICCO_FAC_BUF_MAX;
            for (int k = 0; k < n && ok; k++)
                if (g->inbuf[i * PICCO_FAC_ITEMS + in_item[k]] < in_n[k])
                    ok = 0;
            if (!ok) { g->timer[i] = 0; continue; }
            g->timer[i] = (uint16_t)(g->timer[i] + pct * turbo / 100);
            if (g->timer[i] >= 500) {
                g->timer[i] = 0;
                for (int k = 0; k < n; k++)
                    g->inbuf[i * PICCO_FAC_ITEMS + in_item[k]] =
                        (uint8_t)(g->inbuf[i * PICCO_FAC_ITEMS + in_item[k]] -
                                  in_n[k]);
                g->outbuf[i * PICCO_FAC_ITEMS + g->recipe[i]]++;
            }
        }
    }

    /* Phase 2: simultaneous transfers. Sources: belts, miner ready,
     * machine out buffers. Snapshot belt occupancy so an item moves
     * at most one cell per tick. */
    uint8_t belt_snap[PICCO_FAC_CELLS];
    uint8_t claimed[PICCO_FAC_CELLS];
    memcpy(belt_snap, g->item, sizeof(belt_snap));
    memset(claimed, 0, sizeof(claimed));
    /* Deliveries into machine buffers/hub apply immediately, but
     * each target accepts one transfer per tick (claimed). */
    for (int i = 0; i < PICCO_FAC_CELLS; i++) {
        int item = PICCO_FAC_NONE, from = 0;  /* 1 belt 2 miner 3 out */
        if (g->bld[i] == PICCO_FAC_BELT && belt_snap[i]) {
            item = belt_snap[i]; from = 1;
        } else if (g->bld[i] == PICCO_FAC_MINER && g->ready[i]) {
            item = g->ready[i]; from = 2;
        } else if (g->bld[i] == PICCO_FAC_SMELTER ||
                   g->bld[i] == PICCO_FAC_ASSEMBLER) {
            for (int it = 1; it < PICCO_FAC_ITEMS; it++)
                if (g->outbuf[i * PICCO_FAC_ITEMS + it]) {
                    item = it; from = 3; break;
                }
        }
        if (!item) continue;
        int r = i / PICCO_FAC_W + PICCO_FAC_DR[g->dir[i] & 3];
        int c = i % PICCO_FAC_W + PICCO_FAC_DC[g->dir[i] & 3];
        if (r < 0 || c < 0 || r >= PICCO_FAC_H || c >= PICCO_FAC_W)
            continue;
        int j = r * PICCO_FAC_W + c;
        if (claimed[j]) continue;
        if (!picco_factory_accepts(g, j, item, belt_snap)) continue;
        claimed[j] = 1;
        if (from == 1) g->item[i] = PICCO_FAC_NONE;
        else if (from == 2) g->ready[i] = PICCO_FAC_NONE;
        else g->outbuf[i * PICCO_FAC_ITEMS + item]--;
        if (g->bld[j] == PICCO_FAC_BELT) g->item[j] = (uint8_t)item;
        else if (g->bld[j] == PICCO_FAC_HUB) picco_factory_deliver(g, item);
        else g->inbuf[j * PICCO_FAC_ITEMS + item]++;
    }
}

/* ── Save pack/unpack: versioned, FNV-checksummed, validated. ── */
static uint32_t picco_factory_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static void picco_factory_put16(uint8_t **p, uint16_t v)
{
    (*p)[0] = (uint8_t)v; (*p)[1] = (uint8_t)(v >> 8); *p += 2;
}
static void picco_factory_put32(uint8_t **p, uint32_t v)
{
    (*p)[0] = (uint8_t)v; (*p)[1] = (uint8_t)(v >> 8);
    (*p)[2] = (uint8_t)(v >> 16); (*p)[3] = (uint8_t)(v >> 24); *p += 4;
}
static uint16_t picco_factory_get16(const uint8_t **p)
{
    uint16_t v = (uint16_t)((*p)[0] | ((*p)[1] << 8)); *p += 2; return v;
}
static uint32_t picco_factory_get32(const uint8_t **p)
{
    uint32_t v = (uint32_t)(*p)[0] | ((uint32_t)(*p)[1] << 8) |
                 ((uint32_t)(*p)[2] << 16) | ((uint32_t)(*p)[3] << 24);
    *p += 4; return v;
}

static int picco_factory_pack(const picco_factory_t *g, uint8_t *buf, int cap)
{
    int need = 4 + PICCO_FAC_CELLS * 6 +
               PICCO_FAC_CELLS * PICCO_FAC_ITEMS * 2 +
               PICCO_FAC_CELLS * 2 + 64;
    if (cap < need) return 0;
    uint8_t *p = buf;
    *p++ = 'F'; *p++ = 'A'; *p++ = 'C'; *p++ = 1;
    memcpy(p, g->terrain, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(p, g->bld, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(p, g->dir, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(p, g->item, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(p, g->recipe, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(p, g->ready, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(p, g->inbuf, PICCO_FAC_CELLS * PICCO_FAC_ITEMS);
    p += PICCO_FAC_CELLS * PICCO_FAC_ITEMS;
    memcpy(p, g->outbuf, PICCO_FAC_CELLS * PICCO_FAC_ITEMS);
    p += PICCO_FAC_CELLS * PICCO_FAC_ITEMS;
    for (int i = 0; i < PICCO_FAC_CELLS; i++)
        picco_factory_put16(&p, g->timer[i]);
    picco_factory_put32(&p, (uint32_t)g->coins);
    picco_factory_put16(&p, g->research_pts);
    *p++ = g->research; *p++ = g->contract;
    picco_factory_put16(&p, g->contract_got);
    picco_factory_put16(&p, g->contracts_done);
    picco_factory_put16(&p, g->best_contracts);
    for (int i = 0; i < PICCO_FAC_ITEMS; i++)
        picco_factory_put32(&p, g->delivered[i]);
    picco_factory_put32(&p, g->total_delivered);
    picco_factory_put32(&p, g->built);
    picco_factory_put32(&p, g->ticks);
    picco_factory_put32(&p, g->rng);
    picco_factory_put32(&p, picco_factory_fnv(buf, (int)(p - buf)));
    return (int)(p - buf);
}

static int picco_factory_unpack(picco_factory_t *g, const uint8_t *buf,
                                int len)
{
    int need = 4 + PICCO_FAC_CELLS * 6 +
               PICCO_FAC_CELLS * PICCO_FAC_ITEMS * 2 +
               PICCO_FAC_CELLS * 2 + 4 + 2 + 2 + 2 + 2 + 2 +
               PICCO_FAC_ITEMS * 4 + 16 + 4;
    if (len != need) return 0;
    if (buf[0] != 'F' || buf[1] != 'A' || buf[2] != 'C' || buf[3] != 1)
        return 0;
    const uint8_t *tail = buf + len - 4;
    uint32_t want = (uint32_t)tail[0] | ((uint32_t)tail[1] << 8) |
                    ((uint32_t)tail[2] << 16) | ((uint32_t)tail[3] << 24);
    if (picco_factory_fnv(buf, len - 4) != want) return 0;
    picco_factory_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = buf + 4;
    memcpy(t.terrain, p, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(t.bld, p, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(t.dir, p, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(t.item, p, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(t.recipe, p, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(t.ready, p, PICCO_FAC_CELLS); p += PICCO_FAC_CELLS;
    memcpy(t.inbuf, p, PICCO_FAC_CELLS * PICCO_FAC_ITEMS);
    p += PICCO_FAC_CELLS * PICCO_FAC_ITEMS;
    memcpy(t.outbuf, p, PICCO_FAC_CELLS * PICCO_FAC_ITEMS);
    p += PICCO_FAC_CELLS * PICCO_FAC_ITEMS;
    for (int i = 0; i < PICCO_FAC_CELLS; i++)
        t.timer[i] = picco_factory_get16(&p);
    t.coins = (int32_t)picco_factory_get32(&p);
    t.research_pts = picco_factory_get16(&p);
    t.research = *p++; t.contract = *p++;
    t.contract_got = picco_factory_get16(&p);
    t.contracts_done = picco_factory_get16(&p);
    t.best_contracts = picco_factory_get16(&p);
    for (int i = 0; i < PICCO_FAC_ITEMS; i++)
        t.delivered[i] = picco_factory_get32(&p);
    t.total_delivered = picco_factory_get32(&p);
    t.built = picco_factory_get32(&p);
    t.ticks = picco_factory_get32(&p);
    t.rng = picco_factory_get32(&p);
    /* Validate ranges + placement consistency (forgery guard). */
    if (t.research > PICCO_FAC_RESEARCH_MAX || t.coins < 0 ||
        t.coins > 1000000 || t.contract_got > 10000)
        return 0;
    for (int i = 0; i < PICCO_FAC_CELLS; i++) {
        if (t.terrain[i] > PICCO_FAC_COPPER_ORE ||
            t.bld[i] > PICCO_FAC_HUB || t.dir[i] > 3 ||
            t.item[i] >= PICCO_FAC_ITEMS || t.ready[i] >= PICCO_FAC_ITEMS ||
            t.timer[i] > 1000)
            return 0;
        if (t.bld[i] == PICCO_FAC_MINER && !t.terrain[i]) return 0;
        if (t.bld[i] && t.bld[i] != PICCO_FAC_MINER && t.terrain[i])
            return 0;
        if (t.item[i] && t.bld[i] != PICCO_FAC_BELT) return 0;
        if (t.bld[i] == PICCO_FAC_ASSEMBLER &&
            (t.recipe[i] < PICCO_FAC_GEAR || t.recipe[i] > PICCO_FAC_WIDGET))
            return 0;
    }
    for (int i = 0; i < PICCO_FAC_CELLS * PICCO_FAC_ITEMS; i++)
        if (t.inbuf[i] > PICCO_FAC_BUF_MAX ||
            t.outbuf[i] > PICCO_FAC_BUF_MAX)
            return 0;
    *g = t;
    return 1;
}

#endif /* PICCO_FACTORY_LOGIC_H */
