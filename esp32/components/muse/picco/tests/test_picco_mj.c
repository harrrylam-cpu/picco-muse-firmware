/* Host tests for picco_mj.h (Cantonese mahjong pure logic). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../picco_mj.h"

static int fails = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); \
                   fails++; } \
} while (0)

#define D(n) PICCO_MJ_TILE(0, (n))
#define B(n) PICCO_MJ_TILE(1, (n))
#define C(n) PICCO_MJ_TILE(2, (n))
#define W(n) (27 + (n))            /* winds E S W N = 0..3 */
#define DR(n) (31 + (n))           /* dragons R G W = 0..2 */

static void set_hand(picco_mj_t *g, int p, const int *tiles, int n)
{
    g->n[p] = n;
    for (int i = 0; i < n; i++) g->hand[p][i] = tiles[i];
    picco_mj_sort_hand(g, p);
}

/* Harmless hand: no pair, no win on a suited discard. */
static void set_junk(picco_mj_t *g, int p)
{
    const int junk[] = {W(0),W(1),W(2),W(3),DR(0),DR(1),DR(2),
                        D(1),D(9),B(1),B(9),C(1),C(9)};
    set_hand(g, p, junk, 13);
    g->meld_n[p] = 0;
}

static int counts_of(const int *tiles, int n, int counts[34])
{
    memset(counts, 0, 34 * sizeof(int));
    for (int i = 0; i < n; i++) counts[tiles[i]]++;
    return n;
}

int main(void)
{
    /* ── Wall composition + deal ─────────────────────────────── */
    {
        picco_mj_t g;
        picco_mj_new_match(&g, 12345);
        int cnt[42] = {0};
        for (int p = 0; p < 4; p++) {
            CHECK(g.n[p] == 13, "13 tiles dealt");
            for (int i = 0; i < g.n[p]; i++) {
                CHECK(!picco_mj_is_bonus(g.hand[p][i]),
                      "no bonus tile left in hand");
                cnt[g.hand[p][i]]++;
            }
            for (int i = 0; i < g.bonus_n[p]; i++) {
                CHECK(picco_mj_is_bonus(g.bonus[p][i]), "bonus set aside");
                cnt[g.bonus[p][i]]++;
            }
        }
        for (int i = g.wall_lo; i <= g.wall_hi; i++) cnt[g.wall[i]]++;
        for (int k = 0; k < 34; k++) CHECK(cnt[k] == 4, "4 of each kind");
        for (int k = 34; k < 42; k++) CHECK(cnt[k] == 1, "1 bonus each");
        CHECK(g.turn == g.dealer && g.phase == PICCO_MJ_PH_DRAW,
              "dealer draws first");
        CHECK(g.score[0] == 500 && g.round_wind == 0, "match start");
    }

    /* ── Win detection ───────────────────────────────────────── */
    {
        int counts[34];
        const int std_win[] = {D(1),D(2),D(3), D(4),D(5),D(6),
                               B(7),B(8),B(9), C(2),C(2),C(2),
                               W(0),W(0)};
        counts_of(std_win, 14, counts);
        CHECK(picco_mj_is_winning(counts, 0), "standard win");
        const int not_win[] = {D(1),D(2),D(4), D(4),D(5),D(6),
                               B(7),B(8),B(9), C(2),C(2),C(2),
                               W(0),W(0)};
        counts_of(not_win, 14, counts);
        CHECK(!picco_mj_is_winning(counts, 0), "broken sequence no win");
        const int seven[] = {D(1),D(1), D(5),D(5), B(3),B(3), B(9),B(9),
                             C(2),C(2), W(1),W(1), DR(0),DR(0)};
        counts_of(seven, 14, counts);
        CHECK(picco_mj_is_winning(counts, 0), "seven pairs win");
        CHECK(!picco_mj_is_winning(counts, 1), "seven pairs needs closed");
        const int orphans[] = {D(1),D(9),B(1),B(9),C(1),C(9),
                               W(0),W(1),W(2),W(3),DR(0),DR(1),DR(2),DR(2)};
        counts_of(orphans, 14, counts);
        CHECK(picco_mj_is_winning(counts, 0), "thirteen orphans win");
        /* With 2 melds, 8 concealed tiles: 2 sets + pair. */
        const int melded[] = {D(1),D(2),D(3), B(5),B(5),B(5), DR(1),DR(1)};
        counts_of(melded, 8, counts);
        CHECK(picco_mj_is_winning(counts, 2), "win with melds");
    }

    /* ── Shanten ─────────────────────────────────────────────── */
    {
        int counts[34];
        const int win[] = {D(1),D(2),D(3), D(4),D(5),D(6),
                           B(7),B(8),B(9), C(2),C(2),C(2), W(0),W(0)};
        counts_of(win, 14, counts);
        CHECK(picco_mj_shanten(counts, 0) == -1, "winning shanten -1");
        const int tenpai[] = {D(1),D(2),D(3), D(4),D(5),D(6),
                              B(7),B(8),B(9), C(2),C(2),C(2), W(0)};
        counts_of(tenpai, 13, counts);
        CHECK(picco_mj_shanten(counts, 0) == 0, "tenpai shanten 0");
        const int one[] = {D(1),D(2),D(3), D(4),D(5),D(6),
                           B(7),B(8), C(2),C(2),C(2), W(0), W(1)};
        counts_of(one, 13, counts);
        CHECK(picco_mj_shanten(counts, 0) == 1, "1-shanten");
        const int seven_tenpai[] = {D(1),D(1), D(5),D(5), B(3),B(3),
                                    B(9),B(9), C(2),C(2), W(1),W(1), DR(0)};
        counts_of(seven_tenpai, 13, counts);
        CHECK(picco_mj_shanten(counts, 0) == 0, "seven pairs tenpai");
        const int orph_tenpai[] = {D(1),D(9),B(1),B(9),C(1),C(9),
                                   W(0),W(1),W(2),W(3),DR(0),DR(1),DR(2)};
        counts_of(orph_tenpai, 13, counts);
        CHECK(picco_mj_shanten(counts, 0) == 0, "orphans tenpai");
    }

    /* ── Fan scoring ─────────────────────────────────────────── */
    {
        picco_mj_t g;
        picco_mj_new_match(&g, 999);
        /* All pongs, closed, self-draw: 3 + concealed 1 + self 1. */
        const int pongs[] = {D(2),D(2),D(2), D(5),D(5),D(5),
                             B(3),B(3),B(3), C(7),C(7),C(7), W(1),W(1)};
        set_hand(&g, 0, pongs, 14);
        g.meld_n[0] = 0; g.bonus_n[0] = 0;
        CHECK(picco_mj_fan(&g, 0, W(1), 1, 0) == 5, "all pongs fan");
        /* Half flush + all chows pair honor: half 3 + concealed 1. */
        const int half[] = {D(1),D(2),D(3), D(4),D(5),D(6),
                            D(7),D(8),D(9), D(2),D(3),D(4), DR(0),DR(0)};
        set_hand(&g, 0, half, 13);   /* discard win adds the 14th */
        CHECK(picco_mj_fan(&g, 0, DR(0), 0, 0) == 4, "half flush fan");
        /* Ping hu closed discard win: ping 1 + concealed 1. */
        const int ping[] = {D(1),D(2),D(3), B(4),B(5),B(6),
                            C(7),C(8),C(9), D(2),D(3),D(4), B(5),B(5)};
        set_hand(&g, 0, ping, 13);
        CHECK(picco_mj_fan(&g, 0, B(5), 0, 0) == 2, "ping hu fan");
        /* Dragon pong melded, discard win, has a flower: dragon 1. */
        const int drag[] = {D(1),D(2),D(3), B(4),B(5),B(6),
                            C(7),C(8),C(9), W(2),W(2)};
        set_hand(&g, 0, drag, 10);
        g.meld_n[0] = 1;
        g.meld_type[0][0] = PICCO_MJ_MELD_PONG;
        g.meld_tile[0][0] = DR(0);
        g.bonus_n[0] = 1; g.bonus[0][0] = 35;   /* flower 2, seat E */
        CHECK(picco_mj_fan(&g, 0, W(2), 0, 0) == 1, "dragon pong fan");
        /* Chicken: melded, flower held, no pattern -> 0, cannot win. */
        g.meld_tile[0][0] = B(5);
        CHECK(picco_mj_fan(&g, 0, W(2), 0, 0) == 0, "chicken hand 0 fan");
        /* Seven pairs closed discard: 4 + concealed 1. */
        const int seven[] = {D(1),D(1), D(5),D(5), B(3),B(3), B(9),B(9),
                             C(2),C(2), W(1),W(1), DR(0),DR(0)};
        set_hand(&g, 0, seven, 13);
        g.meld_n[0] = 0; g.bonus_n[0] = 0;
        CHECK(picco_mj_fan(&g, 0, DR(0), 0, 0) == 5, "seven pairs fan");
    }

    /* ── Claim priority: AI win beats human pong ─────────────── */
    {
        picco_mj_t g;
        picco_mj_new_match(&g, 4242);
        /* P1 discards DR(0). Human (P0) has a pair (pong).
         * P2 is tenpai waiting DR(0) with dragon pong fan. */
        const int human[] = {DR(0),DR(0), D(1),D(2),D(3), B(4),B(5),B(6),
                             C(7),C(8),C(9), W(1),W(1)};
        set_hand(&g, 0, human, 13);
        const int p2[] = {D(1),D(2),D(3), B(4),B(5),B(6),
                          C(7),C(8),C(9), DR(0),DR(0), W(2),W(2)};
        /* p2 needs pair + set: DR pair waits DR triplet, W pair. */
        set_hand(&g, 2, p2, 13);
        set_junk(&g, 1); set_junk(&g, 3);
        g.hand[3][0] = D(2); picco_mj_sort_hand(&g, 3);
        g.meld_n[0] = g.meld_n[2] = 0;
        g.bonus_n[0] = g.bonus_n[2] = 1;   /* flowers: no free fan */
        g.bonus[0][0] = 35; g.bonus[2][0] = 36;
        g.phase = PICCO_MJ_PH_CLAIM;
        g.last_tile = DR(0); g.last_from = 1; g.turn = 1;
        g.human_declined = 0; g.waiting_human = 0;
        int rc = picco_mj_resolve_claim(&g);
        CHECK(rc == PICCO_MJ_CLAIM_DONE, "claim resolved without human");
        CHECK(g.phase == PICCO_MJ_PH_OVER && g.winner == 2,
              "AI win beats human pong");
        CHECK(g.win_fan >= 1 && g.score[2] > 500 && g.score[1] < 500,
              "discarder pays");
    }

    /* ── Human win prompt, then pass -> AI pong ──────────────── */
    {
        picco_mj_t g;
        picco_mj_new_match(&g, 777);
        /* P3 discards W(0). Human tenpai closed (concealed fan).
         * P1 has pair of W(0) and wants pong (seat wind S? P1 seat
         * is South; make it dragon instead for value). Use DR(1). */
        const int human[] = {D(1),D(2),D(3), B(4),B(5),B(6),
                             C(7),C(8),C(9), D(2),D(3),D(4), DR(1)};
        set_hand(&g, 0, human, 13);
        const int p1[] = {DR(1),DR(1), D(5),D(6),D(7), B(2),B(3),B(4),
                          C(3),C(4),C(5), W(3),W(2)};
        set_hand(&g, 1, p1, 13);
        set_junk(&g, 2); set_junk(&g, 3);
        for (int i = 0; i < 13; i++)
            if (g.hand[2][i] == DR(1)) g.hand[2][i] = D(2);
        picco_mj_sort_hand(&g, 2);
        g.meld_n[0] = g.meld_n[1] = 0;
        g.bonus_n[0] = 0;
        g.phase = PICCO_MJ_PH_CLAIM;
        g.last_tile = DR(1); g.last_from = 3; g.turn = 3;
        g.human_declined = 0; g.waiting_human = 0;
        int opts = picco_mj_claim_options(&g, 0);
        CHECK(opts & PICCO_MJ_CLAIM_WIN, "human can win on discard");
        int rc = picco_mj_resolve_claim(&g);
        CHECK(rc == PICCO_MJ_CLAIM_WAIT && g.waiting_human,
              "waits for human win decision");
        CHECK(picco_mj_human_pass(&g) == PICCO_MJ_OK, "human passes");
        rc = picco_mj_resolve_claim(&g);
        CHECK(rc == PICCO_MJ_CLAIM_DONE, "resolved after pass");
        CHECK(g.turn == 1 && g.phase == PICCO_MJ_PH_DISCARD &&
              g.meld_n[1] == 1 &&
              g.meld_type[1][0] == PICCO_MJ_MELD_PONG,
              "AI pongs after human passes win");
    }

    /* ── Chow only from the player before you ────────────────── */
    {
        picco_mj_t g;
        picco_mj_new_match(&g, 31337);
        const int human[] = {D(3),D(4), B(1),B(2),B(3), C(4),C(5),C(6),
                             D(7),D(8),D(9), W(0),W(0)};
        set_hand(&g, 0, human, 13);
        set_junk(&g, 1); set_junk(&g, 2); set_junk(&g, 3);
        g.meld_n[0] = 0;
        g.phase = PICCO_MJ_PH_CLAIM;
        g.last_tile = D(5); g.last_from = 3;   /* P3 -> P0 is next */
        CHECK(picco_mj_claim_options(&g, 0) & PICCO_MJ_CLAIM_CHOW,
              "chow from left player");
        g.last_from = 1;                       /* not before human */
        CHECK(!(picco_mj_claim_options(&g, 0) & PICCO_MJ_CLAIM_CHOW),
              "no chow from other players");
        /* Human takes the chow. */
        g.last_from = 3; g.turn = 3;
        g.human_declined = 0; g.waiting_human = 0;
        int rc = picco_mj_resolve_claim(&g);
        CHECK(rc == PICCO_MJ_CLAIM_WAIT, "human chow prompt");
        CHECK(picco_mj_human_claim(&g, PICCO_MJ_CLAIM_CHOW, D(3)) ==
              PICCO_MJ_OK, "human chows");
        CHECK(g.turn == 0 && g.phase == PICCO_MJ_PH_DISCARD &&
              g.meld_n[0] == 1 && g.n[0] == 11, "chow melded, discard next");
    }

    /* ── AI full rounds terminate, zero-sum, deterministic ───── */
    for (int seed = 1; seed <= 12; seed++) {
        picco_mj_t g, g2;
        picco_mj_new_match(&g, (uint32_t)(seed * 7919));
        int steps = 0;
        while (g.phase != PICCO_MJ_PH_OVER && steps < 4000) {
            CHECK(picco_mj_auto_step(&g) == 1, "auto step progresses");
            steps++;
            /* Tile-count invariant. */
            int cnt[42] = {0};
            for (int p = 0; p < 4; p++) {
                for (int i = 0; i < g.n[p]; i++) cnt[g.hand[p][i]]++;
                for (int m = 0; m < g.meld_n[p]; m++) {
                    int t = g.meld_tile[p][m];
                    if (g.meld_type[p][m] == PICCO_MJ_MELD_CHOW) {
                        cnt[t]++; cnt[t + 1]++; cnt[t + 2]++;
                    } else if (g.meld_type[p][m] ==
                               PICCO_MJ_MELD_KONG ||
                               g.meld_type[p][m] ==
                               PICCO_MJ_MELD_KONG_CONCEALED) {
                        cnt[t] += 4;
                    } else cnt[t] += 3;
                }
                for (int i = 0; i < g.bonus_n[p]; i++)
                    cnt[g.bonus[p][i]]++;
                for (int i = 0; i < g.disc_n[p]; i++)
                    cnt[g.disc[p][i]]++;
            }
            if (g.phase == PICCO_MJ_PH_CLAIM && g.last_tile >= 0)
                cnt[g.last_tile]++;   /* still in disc pool too: see below */
            for (int k = 0; k < 34; k++)
                CHECK(cnt[k] <= 5, "no tile duplicated beyond claim");
            if (fails > 20) break;
        }
        CHECK(g.phase == PICCO_MJ_PH_OVER, "round terminates");
        int total = g.score[0] + g.score[1] + g.score[2] + g.score[3];
        CHECK(total == 2000, "scores zero-sum");
        if (g.winner >= 0) CHECK(g.win_fan >= 1, "winner has fan");
        /* Determinism: same seed, same outcome. */
        picco_mj_new_match(&g2, (uint32_t)(seed * 7919));
        steps = 0;
        while (g2.phase != PICCO_MJ_PH_OVER && steps++ < 4000)
            picco_mj_auto_step(&g2);
        CHECK(g2.winner == g.winner && g2.score[0] == g.score[0] &&
              g2.win_fan == g.win_fan, "deterministic round");
        if (fails > 20) break;
    }

    /* ── Save roundtrip + corruption ─────────────────────────── */
    {
        picco_mj_t g, back;
        picco_mj_new_match(&g, 20261221);
        for (int i = 0; i < 40 && g.phase != PICCO_MJ_PH_OVER; i++)
            picco_mj_auto_step(&g);
        uint8_t buf[PICCO_MJ_SAVE_LEN];
        int len = picco_mj_pack(&g, buf, sizeof(buf));
        CHECK(len > 0 && len <= PICCO_MJ_SAVE_LEN, "pack length");
        CHECK(picco_mj_unpack(&back, buf, len) == 1, "unpack ok");
        CHECK(back.turn == g.turn && back.phase == g.phase &&
              back.dealer == g.dealer && back.score[0] == g.score[0] &&
              back.n[0] == g.n[0] && back.wall_lo == g.wall_lo &&
              back.rng == g.rng, "roundtrip fields");
        int hands_same = 1;
        for (int p = 0; p < 4; p++)
            if (memcmp(back.hand[p], g.hand[p],
                       (size_t)g.n[p] * sizeof(int)) != 0)
                hands_same = 0;
        CHECK(hands_same, "roundtrip hands");
        picco_mj_t keep = back;
        buf[len / 2] ^= 0xFF;
        CHECK(picco_mj_unpack(&back, buf, len) == 0, "corrupt rejected");
        CHECK(memcmp(&back, &keep, sizeof(back)) == 0,
              "corrupt unpack leaves game untouched");
        CHECK(picco_mj_unpack(&back, buf, len - 3) == 0,
              "truncated rejected");
        /* Checksum-valid but out-of-range field: still rejected,
         * destination still untouched (validate-then-fill). */
        buf[len / 2] ^= 0xFF;
        buf[1] = 9;                       /* turn > 3 */
        uint32_t h = 2166136261u;
        for (int i = 0; i < len - 4; i++) { h ^= buf[i]; h *= 16777619u; }
        memcpy(buf + len - 4, &h, 4);
        CHECK(picco_mj_unpack(&back, buf, len) == 0,
              "out-of-range rejected");
        CHECK(memcmp(&back, &keep, sizeof(back)) == 0,
              "out-of-range unpack leaves game untouched");
    }

    if (fails == 0) printf("all mahjong tests passed\n");
    else printf("%d FAILURES\n", fails);
    return fails ? 1 : 0;
}
