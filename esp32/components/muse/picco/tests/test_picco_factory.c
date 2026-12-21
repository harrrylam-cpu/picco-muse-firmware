/* Host tests for Factory pure logic (picco_factory.h).
 * Build: cc -std=c99 -Wall -Wextra -Werror test_picco_factory.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_factory.h"

static int find_terrain(picco_factory_t *g, int terrain, int *r, int *c)
{
    for (int i = 0; i < PICCO_FAC_W * PICCO_FAC_H; i++)
        if (g->terrain[i] == terrain) {
            *r = i / PICCO_FAC_W; *c = i % PICCO_FAC_W; return 1;
        }
    return 0;
}

static void clear_cells(picco_factory_t *g)
{
    memset(g->bld, 0, sizeof(g->bld));
    memset(g->item, 0, sizeof(g->item));
    memset(g->inbuf, 0, sizeof(g->inbuf));
    memset(g->outbuf, 0, sizeof(g->outbuf));
    memset(g->timer, 0, sizeof(g->timer));
    memset(g->ready, 0, sizeof(g->ready));
}

int main(void)
{
    picco_factory_t g;
    int r, c;

    /* New game: ore patches both kinds, coins, contract 1 iron plates. */
    picco_factory_init(&g, 12345);
    assert(find_terrain(&g, PICCO_FAC_IRON_ORE, &r, &c));
    assert(find_terrain(&g, PICCO_FAC_COPPER_ORE, &r, &c));
    assert(g.coins >= 100 && g.contract == 0);
    assert(picco_factory_contract_item(&g) == PICCO_FAC_IRON_PLATE);
    assert(picco_factory_contract_need(&g) > 0);
    /* Deterministic terrain. */
    picco_factory_t a, b;
    picco_factory_init(&a, 777); picco_factory_init(&b, 777);
    assert(memcmp(a.terrain, b.terrain, sizeof(a.terrain)) == 0);

    /* Placement rules: miner only on ore, belt not on ore,
     * occupied refused, assembler locked before research. */
    picco_factory_init(&g, 42);
    assert(find_terrain(&g, PICCO_FAC_IRON_ORE, &r, &c));
    assert(picco_factory_place(&g, PICCO_FAC_BELT, r, c, PICCO_FAC_E) == 0);
    assert(picco_factory_place(&g, PICCO_FAC_MINER, r, c, PICCO_FAC_E) == 1);
    assert(picco_factory_place(&g, PICCO_FAC_MINER, r, c, PICCO_FAC_E) == 0);
    int er = -1, ec = -1;
    for (int i = 0; i < PICCO_FAC_W * PICCO_FAC_H; i++)
        if (!g.terrain[i] && !g.bld[i]) {
            er = i / PICCO_FAC_W; ec = i % PICCO_FAC_W; break;
        }
    assert(er >= 0);
    assert(picco_factory_place(&g, PICCO_FAC_MINER, er, ec, 1) == 0);
    assert(picco_factory_place(&g, PICCO_FAC_ASSEMBLER, er, ec, 1) == 0);
    assert(picco_factory_place(&g, PICCO_FAC_BELT, er, ec, 1) == 1);
    /* Delete refunds something and frees the cell. */
    int coins = g.coins;
    assert(picco_factory_delete(&g, er, ec) == 1);
    assert(g.coins > coins && !g.bld[er * PICCO_FAC_W + ec]);
    assert(picco_factory_delete(&g, er, ec) == 0);
    /* Rotate existing building. */
    assert(find_terrain(&g, PICCO_FAC_IRON_ORE, &r, &c));
    assert(picco_factory_rotate(&g, r, c) == 1);
    assert(g.dir[r * PICCO_FAC_W + c] == PICCO_FAC_S);

    /* Belt transport + miner + hub: miner -> belt -> belt -> hub
     * delivers iron ore, one cell per tick at most. */
    picco_factory_init(&g, 9);
    clear_cells(&g);
    memset(g.terrain, 0, sizeof(g.terrain));
    g.terrain[3 * PICCO_FAC_W + 1] = PICCO_FAC_IRON_ORE;
    g.coins = 500;
    assert(picco_factory_place(&g, PICCO_FAC_SOLAR, 0, 0, 1));
    assert(picco_factory_place(&g, PICCO_FAC_MINER, 3, 1, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_BELT, 3, 2, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_BELT, 3, 3, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_HUB, 3, 4, PICCO_FAC_E));
    for (int t = 0; t < 30; t++) picco_factory_tick(&g);
    assert(g.delivered[PICCO_FAC_IRON_ORE] >= 2);
    assert(g.total_delivered >= 2);

    /* Belt alone moves an item exactly one cell per tick and
     * stops at a blocked end. */
    picco_factory_init(&g, 9);
    clear_cells(&g); memset(g.terrain, 0, sizeof(g.terrain));
    g.coins = 500;
    assert(picco_factory_place(&g, PICCO_FAC_BELT, 2, 2, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_BELT, 2, 3, PICCO_FAC_E));
    g.item[2 * PICCO_FAC_W + 2] = PICCO_FAC_GEAR;
    picco_factory_tick(&g);
    assert(g.item[2 * PICCO_FAC_W + 2] == PICCO_FAC_NONE);
    assert(g.item[2 * PICCO_FAC_W + 3] == PICCO_FAC_GEAR);
    picco_factory_tick(&g);   /* nowhere to go: stays */
    assert(g.item[2 * PICCO_FAC_W + 3] == PICCO_FAC_GEAR);

    /* Smelter recipe: iron ore -> iron plate, out to hub. */
    picco_factory_init(&g, 9);
    clear_cells(&g); memset(g.terrain, 0, sizeof(g.terrain));
    g.coins = 500;
    assert(picco_factory_place(&g, PICCO_FAC_SOLAR, 0, 0, 1));
    assert(picco_factory_place(&g, PICCO_FAC_SMELTER, 4, 2, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_HUB, 4, 3, PICCO_FAC_E));
    g.inbuf[(4 * PICCO_FAC_W + 2) * PICCO_FAC_ITEMS + PICCO_FAC_IRON_ORE] = 2;
    for (int t = 0; t < 20; t++) picco_factory_tick(&g);
    assert(g.delivered[PICCO_FAC_IRON_PLATE] == 2);

    /* Assembler recipe after research: 2 iron plate -> gear. */
    g.research = 1;   /* assembler unlocked */
    assert(picco_factory_place(&g, PICCO_FAC_ASSEMBLER, 5, 2, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_HUB, 5, 3, PICCO_FAC_E));
    g.inbuf[(5 * PICCO_FAC_W + 2) * PICCO_FAC_ITEMS + PICCO_FAC_IRON_PLATE] = 4;
    for (int t = 0; t < 30; t++) picco_factory_tick(&g);
    assert(g.delivered[PICCO_FAC_GEAR] == 2);
    /* Circuit recipe locked until its research. */
    assert(picco_factory_cycle_recipe(&g, 5, 2) == 0);

    /* Power: no solar = machines stall; solar runs them. */
    picco_factory_init(&g, 9);
    clear_cells(&g); memset(g.terrain, 0, sizeof(g.terrain));
    g.coins = 500;
    assert(picco_factory_place(&g, PICCO_FAC_SMELTER, 4, 2, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_HUB, 4, 3, PICCO_FAC_E));
    g.inbuf[(4 * PICCO_FAC_W + 2) * PICCO_FAC_ITEMS + PICCO_FAC_IRON_ORE] = 1;
    assert(picco_factory_power_supply(&g) == 0);
    assert(picco_factory_power_demand(&g) > 0);
    for (int t = 0; t < 20; t++) picco_factory_tick(&g);
    assert(g.delivered[PICCO_FAC_IRON_PLATE] == 0);
    assert(picco_factory_place(&g, PICCO_FAC_SOLAR, 0, 0, 1));
    assert(picco_factory_power_supply(&g) >= picco_factory_power_demand(&g));
    for (int t = 0; t < 20; t++) picco_factory_tick(&g);
    assert(g.delivered[PICCO_FAC_IRON_PLATE] == 1);

    /* Contract completes via hub deliveries, pays coins + research. */
    picco_factory_init(&g, 9);
    clear_cells(&g); memset(g.terrain, 0, sizeof(g.terrain));
    g.coins = 500;
    assert(picco_factory_place(&g, PICCO_FAC_HUB, 3, 4, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_BELT, 3, 3, PICCO_FAC_E));
    int need = picco_factory_contract_need(&g);
    int coins0 = g.coins, pts0 = g.research_pts;
    for (int i = 0; i < need; i++) {
        g.item[3 * PICCO_FAC_W + 3] = PICCO_FAC_IRON_PLATE;
        picco_factory_tick(&g);
    }
    assert(g.contract == 1 && g.contracts_done == 1);
    assert(g.coins > coins0 && g.research_pts > pts0);
    /* Research buy: assembler unlock spends points. */
    assert(picco_factory_research_cost(&g) > 0);
    g.research_pts = 99;
    assert(picco_factory_buy_research(&g) == 1);
    assert(g.research == 1);
    assert(picco_factory_buy_research(&g) == 1);   /* circuits */
    assert(g.research == 2);

    /* Save roundtrip mid-run + corruption rejection. */
    picco_factory_init(&g, 31337);
    assert(find_terrain(&g, PICCO_FAC_COPPER_ORE, &r, &c));
    assert(picco_factory_place(&g, PICCO_FAC_MINER, r, c, PICCO_FAC_S));
    for (int t = 0; t < 10; t++) picco_factory_tick(&g);
    uint8_t buf[PICCO_FAC_SAVE_MAX];
    int len = picco_factory_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_FAC_SAVE_MAX);
    picco_factory_t h;
    memset(&h, 0xAA, sizeof(h));
    assert(picco_factory_unpack(&h, buf, len) == 1);
    assert(h.coins == g.coins && h.ticks == g.ticks &&
           h.contract == g.contract);
    assert(memcmp(h.bld, g.bld, sizeof(g.bld)) == 0);
    assert(memcmp(h.terrain, g.terrain, sizeof(g.terrain)) == 0);
    buf[len / 2] ^= 0xFF;
    assert(picco_factory_unpack(&h, buf, len) == 0);
    assert(picco_factory_unpack(&h, buf, len - 3) == 0);

    /* Soak: a working line runs 2000 ticks, invariants hold:
     * buffers bounded, coins never negative, deliveries grow. */
    picco_factory_init(&g, 2026);
    clear_cells(&g); memset(g.terrain, 0, sizeof(g.terrain));
    g.terrain[3 * PICCO_FAC_W + 1] = PICCO_FAC_IRON_ORE;
    g.terrain[5 * PICCO_FAC_W + 1] = PICCO_FAC_COPPER_ORE;
    g.coins = 1000; g.research = 3;
    assert(picco_factory_place(&g, PICCO_FAC_SOLAR, 0, 0, 1));
    assert(picco_factory_place(&g, PICCO_FAC_SOLAR, 0, 1, 1));
    assert(picco_factory_place(&g, PICCO_FAC_MINER, 3, 1, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_SMELTER, 3, 2, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_BELT, 3, 3, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_HUB, 3, 4, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_MINER, 5, 1, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_SMELTER, 5, 2, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_BELT, 5, 3, PICCO_FAC_E));
    assert(picco_factory_place(&g, PICCO_FAC_HUB, 5, 4, PICCO_FAC_E));
    for (int t = 0; t < 2000; t++) {
        picco_factory_tick(&g);
        assert(g.coins >= 0);
        for (int i = 0; i < PICCO_FAC_W * PICCO_FAC_H * PICCO_FAC_ITEMS; i++)
            assert(g.inbuf[i] <= 8);
    }
    assert(g.delivered[PICCO_FAC_IRON_PLATE] > 20);
    assert(g.delivered[PICCO_FAC_COPPER_PLATE] > 20);
    assert(g.contracts_done >= 1);

    printf("all factory tests passed\n");
    return 0;
}
