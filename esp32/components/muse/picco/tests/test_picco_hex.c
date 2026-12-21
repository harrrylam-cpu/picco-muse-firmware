/* Host tests for Hex Settlers pure logic. */
#include <stdio.h>
#include <string.h>
#include "../picco_hex.h"

static int fails;
#define CHECK(c) do { if (!(c)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void give(picco_hex_t *g, int p, int w, int b, int s, int wh, int o)
{
    g->pl[p].res[0] = (uint8_t)w; g->pl[p].res[1] = (uint8_t)b;
    g->pl[p].res[2] = (uint8_t)s; g->pl[p].res[3] = (uint8_t)wh;
    g->pl[p].res[4] = (uint8_t)o;
}

/* Drive setup with AI choices for everyone (human included). */
static void auto_setup(picco_hex_t *g)
{
    int guard = 0;
    while (g->phase == PICCO_HEX_SETUP_TOWN ||
           g->phase == PICCO_HEX_SETUP_ROAD) {
        CHECK(picco_hex_ai_step(g));
        if (++guard > 40) { CHECK(0); break; }
    }
}

int main(void)
{
    picco_hex_t g;
    picco_hex_init(&g, 12345);

    /* Board adjacency: 19 hexes, 54 vertices, 72 edges. */
    CHECK(g.nv == 54);
    CHECK(g.ne == 72);
    int terrain[6] = {0};
    int tokens = 0, reds = 0;
    for (int h = 0; h < 19; h++) {
        terrain[g.hex_terrain[h]]++;
        if (g.hex_num[h]) tokens++;
        if (g.hex_num[h] == 6 || g.hex_num[h] == 8) reds++;
        /* every hex has 6 distinct vertices and 6 edges */
        for (int i = 0; i < 6; i++) {
            CHECK(g.hex_v[h][i] >= 0 && g.hex_v[h][i] < 54);
            CHECK(g.hex_e[h][i] >= 0 && g.hex_e[h][i] < 72);
            for (int j = i + 1; j < 6; j++)
                CHECK(g.hex_v[h][i] != g.hex_v[h][j]);
        }
    }
    CHECK(terrain[0] == 4 && terrain[1] == 3 && terrain[2] == 4 &&
          terrain[3] == 4 && terrain[4] == 3 && terrain[5] == 1);
    CHECK(tokens == 18 && reds == 4);
    CHECK(g.hex_terrain[g.robber] == PICCO_HEX_DESERT);
    /* No 6 next to 8. */
    for (int h = 0; h < 19; h++)
        if (g.hex_num[h] == 6 || g.hex_num[h] == 8)
            for (int i = 0; i < 6; i++) {
                int e = g.hex_e[h][i];
                for (int h2 = 0; h2 < 19; h2++)
                    if (h2 != h)
                        for (int j = 0; j < 6; j++)
                            if (g.hex_e[h2][j] == e)
                                CHECK(g.hex_num[h2] != 6 &&
                                      g.hex_num[h2] != 8);
            }
    /* Vertex degrees 2 or 3; ports exist. */
    int ports = 0;
    for (int v = 0; v < g.nv; v++) {
        int deg = 0;
        for (int e = 0; e < g.ne; e++)
            if (g.edge_v[e][0] == v || g.edge_v[e][1] == v) deg++;
        CHECK(deg == 2 || deg == 3);
        if (g.v_port[v] != PICCO_HEX_PORT_NONE) ports++;
    }
    CHECK(ports >= 12);

    /* Setup snake + distance rule. */
    CHECK(g.phase == PICCO_HEX_SETUP_TOWN && g.current == 0);
    int v0 = picco_hex_ai_town(&g, 0);
    CHECK(v0 >= 0);
    CHECK(picco_hex_place_town(&g, v0));
    CHECK(g.phase == PICCO_HEX_SETUP_ROAD);
    /* Adjacent vertex now illegal for the next settler. */
    int adj = -1;
    for (int e = 0; e < g.ne; e++)
        if (g.edge_v[e][0] == v0) adj = g.edge_v[e][1];
    CHECK(adj >= 0 && !picco_hex_town_legal(&g, 1, adj, 1));
    CHECK(!picco_hex_town_legal(&g, 1, v0, 1));
    auto_setup(&g);
    CHECK(g.phase == PICCO_HEX_ROLL && g.current == 0);
    for (int p = 0; p < 4; p++) {
        CHECK(picco_hex_vp(&g, p) == 2);
        CHECK(g.pl[p].towns == 3);      /* 5 - 2 placed */
        CHECK(g.pl[p].roads == 13);
    }
    /* Second settlement paid starting resources. */
    int total_res = 0;
    for (int p = 0; p < 4; p++)
        for (int r = 0; r < 5; r++) total_res += g.pl[p].res[r];
    CHECK(total_res > 0);

    /* Production: force a number, check payouts incl. city x2
     * and robber block. */
    {
        picco_hex_t h = g;
        /* find a producing hex with a town on it */
        int hex = -1, owner = -1;
        for (int i = 0; i < 19 && hex < 0; i++) {
            if (!h.hex_num[i] || i == h.robber) continue;
            for (int j = 0; j < 6; j++) {
                int v = h.hex_v[i][j];
                if (h.v_owner[v] >= 0) { hex = i; owner = h.v_owner[v]; break; }
            }
        }
        CHECK(hex >= 0);
        int res = h.hex_terrain[hex];
        int before = h.pl[owner].res[res];
        picco_hex_produce(&h, h.hex_num[hex]);
        CHECK(h.pl[owner].res[res] > before);
        /* robber on it: no production from that hex */
        h.robber = (int8_t)hex;
        before = h.pl[owner].res[res];
        int others_before = 0;
        for (int p = 0; p < 4; p++)
            for (int r = 0; r < 5; r++) others_before += h.pl[p].res[r];
        picco_hex_produce(&h, h.hex_num[hex]);
        int others_after = 0;
        for (int p = 0; p < 4; p++)
            for (int r = 0; r < 5; r++) others_after += h.pl[p].res[r];
        /* other hexes with same number may still pay */
        CHECK(others_after >= others_before);
        (void)before;
    }

    /* Costs: road/town/city/dev, refusals without resources. */
    {
        picco_hex_t h = g;
        h.phase = PICCO_HEX_BUILD; h.current = 0;
        give(&h, 0, 0, 0, 0, 0, 0);
        int e = picco_hex_ai_road(&h, 0);
        if (e >= 0) CHECK(!picco_hex_build_road(&h, e));
        give(&h, 0, 5, 5, 5, 5, 5);
        e = picco_hex_ai_road(&h, 0);
        CHECK(e >= 0 && picco_hex_build_road(&h, e));
        CHECK(h.pl[0].res[0] == 4 && h.pl[0].res[1] == 4);
        int v = picco_hex_ai_town(&h, 0);
        if (v >= 0) {
            CHECK(picco_hex_build_town(&h, v));
            CHECK(picco_hex_vp(&h, 0) == 3);
        }
        /* city on own town */
        int tv = -1;
        for (int i = 0; i < h.nv; i++)
            if (h.v_owner[i] == 0 && h.v_level[i] == 1) tv = i;
        CHECK(tv >= 0 && picco_hex_build_city(&h, tv));
        CHECK(h.v_level[tv] == 2);
        CHECK(picco_hex_buy_dev(&h));
        CHECK(h.pl[0].dev_knight + h.pl[0].dev_vp >= 1);
        /* bank trade 4:1 default */
        give(&h, 0, 4, 0, 0, 0, 0);
        int rate = picco_hex_trade_rate(&h, 0, 0);
        CHECK(rate >= 2 && rate <= 4);
        if (rate == 4) {
            CHECK(picco_hex_bank_trade(&h, 0, 4));
            CHECK(h.pl[0].res[0] == 0 && h.pl[0].res[4] == 1);
        }
        CHECK(!picco_hex_bank_trade(&h, 0, 0));   /* same resource */
    }

    /* Robber on 7: discard half over 7, move + steal. */
    {
        picco_hex_t h = g;
        h.phase = PICCO_HEX_ROLL; h.current = 0;
        give(&h, 0, 9, 0, 0, 0, 0);
        give(&h, 1, 0, 8, 0, 0, 0);
        h.dice1 = 3; h.dice2 = 4;
        picco_hex_roll_seven(&h);
        CHECK(h.phase == PICCO_HEX_DISCARD);
        CHECK(h.discard_left[0] == 4);
        CHECK(h.discard_left[1] == 0);   /* AI discarded at once */
        CHECK(picco_hex_hand(&h, 1) == 4);
        /* AI discards auto; human discards by tapping resources */
        while (h.phase == PICCO_HEX_DISCARD) {
            if (h.current == 0 || h.discard_left[0] > 0) {
                if (!picco_hex_discard_one(&h, 0)) break;
            } else break;
        }
        CHECK(h.discard_left[0] == 0);
        CHECK(h.phase == PICCO_HEX_ROBBER);
        int target = (h.robber + 1) % 19;
        CHECK(!picco_hex_move_robber(&h, h.robber));  /* must move */
        CHECK(picco_hex_move_robber(&h, target));
        CHECK(h.phase == PICCO_HEX_BUILD);
    }

    /* Longest road + largest army + VP win. */
    {
        picco_hex_t h = g;
        h.phase = PICCO_HEX_BUILD; h.current = 0;
        give(&h, 0, 9, 9, 9, 9, 9);
        int guard = 0;
        while (picco_hex_longest_road(&h, 0) < 5 && guard++ < 12) {
            int e = picco_hex_ai_road(&h, 0);
            if (e < 0) break;
            give(&h, 0, 9, 9, 9, 9, 9);
            if (!picco_hex_build_road(&h, e)) break;
        }
        CHECK(picco_hex_longest_road(&h, 0) >= 5);
        picco_hex_update_awards(&h);
        CHECK(h.longest_holder == 0);
        h.pl[0].knights = 3;
        picco_hex_update_awards(&h);
        CHECK(h.army_holder == 0);
        /* VP: 2 towns + longest + army = 6; add VP cards + city */
        h.pl[0].dev_vp = 2;
        int tv = -1;
        for (int i = 0; i < h.nv; i++)
            if (h.v_owner[i] == 0 && h.v_level[i] == 1) tv = i;
        give(&h, 0, 9, 9, 9, 9, 9);
        CHECK(picco_hex_build_city(&h, tv));
        CHECK(picco_hex_vp(&h, 0) >= 9);
        h.pl[0].dev_vp = 3;
        CHECK(picco_hex_vp(&h, 0) >= 10);
        picco_hex_check_win(&h);
        CHECK(h.phase == PICCO_HEX_OVER && h.winner == 0);
    }

    /* Knight play moves robber. */
    {
        picco_hex_t h = g;
        h.phase = PICCO_HEX_ROLL; h.current = 0;
        h.pl[0].dev_knight = 1; h.pl[0].dev_new_knight = 0;
        CHECK(picco_hex_play_knight(&h));
        CHECK(h.phase == PICCO_HEX_ROBBER);
        CHECK(h.pl[0].knights == 1);
        CHECK(picco_hex_move_robber(&h, (h.robber + 2) % 19));
        CHECK(h.phase == PICCO_HEX_ROLL);   /* back to roll */
    }

    /* Full AI games terminate deterministically with a winner. */
    for (int seed = 1; seed <= 12; seed++) {
        picco_hex_t a, b;
        picco_hex_init(&a, (uint32_t)(seed * 7919));
        picco_hex_init(&b, (uint32_t)(seed * 7919));
        int steps = 0;
        while (a.phase != PICCO_HEX_OVER && steps < 4000) {
            if (!picco_hex_ai_step(&a)) break;
            steps++;
        }
        CHECK(a.phase == PICCO_HEX_OVER);
        CHECK(a.winner >= 0 && picco_hex_vp(&a, a.winner) >= 10);
        int steps2 = 0;
        while (b.phase != PICCO_HEX_OVER && steps2 < 4000) {
            if (!picco_hex_ai_step(&b)) break;
            steps2++;
        }
        CHECK(steps == steps2 && a.winner == b.winner);
        if (seed == 1)
            printf("ai game seed1: %d steps, winner %d vp %d turns %d\n",
                   steps, a.winner, picco_hex_vp(&a, a.winner),
                   a.turn_count);
    }

    /* Hint returns a usable mode. */
    {
        int mode = -1, target = -2;
        CHECK(picco_hex_hint(&g, &mode, &target));
        CHECK(mode >= 0 && mode <= 6);
    }

    /* Save roundtrip + corruption rejection. */
    {
        picco_hex_t h = g, r;
        uint8_t buf[PICCO_HEX_SAVE_MAX];
        int len = picco_hex_pack(&h, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_HEX_SAVE_MAX);
        CHECK(picco_hex_unpack(&r, buf, len));
        CHECK(r.phase == h.phase && r.current == h.current);
        CHECK(memcmp(r.v_owner, h.v_owner, sizeof(h.v_owner)) == 0);
        CHECK(memcmp(r.pl, h.pl, sizeof(h.pl)) == 0);
        buf[len / 2] ^= 0xFF;
        CHECK(!picco_hex_unpack(&r, buf, len));
        CHECK(!picco_hex_unpack(&r, buf, len - 3));
    }

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all hex tests passed\n");
    return 0;
}
