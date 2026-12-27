/* Host tests for picco_checkers.h (checkers vs dash AI logic).
 * Build: cc -Wall -Wextra -Werror -I.. test_picco_checkers.c -o /tmp/t && /tmp/t */
#include <stdio.h>
#include <string.h>
#include "picco_checkers.h"

static int fails = 0;
#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); \
                   fails++; } \
} while (0)

#define SQ(f, r) ((r) * 8 + (f))
static int move_count(const picco_checkers_t *g)
{
    picco_checkers_move_t mv[PICCO_CHECKERS_MAX_MOVES];
    return picco_checkers_legal_moves(g, mv, PICCO_CHECKERS_MAX_MOVES);
}
static int has_move(const picco_checkers_t *g, int from, int to)
{
    picco_checkers_move_t mv[PICCO_CHECKERS_MAX_MOVES];
    int n = picco_checkers_legal_moves(g, mv, PICCO_CHECKERS_MAX_MOVES);
    for (int i = 0; i < n; i++)
        if (mv[i].from == from && mv[i].to == to) return 1;
    return 0;
}
static void empty(picco_checkers_t *g, int side)
{
    memset(g, 0, sizeof(*g));
    g->side = (int8_t)side;
    g->human = 1;
    g->difficulty = 1;
    g->chain_from = -1;
    g->rng = 12345;
}
static void put(picco_checkers_t *g, int sq, int piece)
{
    g->board[sq] = (int8_t)piece;
}

int main(void)
{
    picco_checkers_t g;

    /* Start: 12 v 12, light to move, 7 opening moves. */
    picco_checkers_init(&g, 1, 1);
    CHECK(g.side == 1);
    CHECK(picco_checkers_count(&g, 1) == 12);
    CHECK(picco_checkers_count(&g, -1) == 12);
    CHECK(move_count(&g) == 7);
    CHECK(has_move(&g, SQ(1, 2), SQ(0, 3)));
    CHECK(has_move(&g, SQ(1, 2), SQ(2, 3)));
    CHECK(!has_move(&g, SQ(1, 2), SQ(1, 3)));   /* no straight */
    CHECK(!has_move(&g, SQ(0, 1), SQ(1, 2)));   /* occupied */
    CHECK(picco_checkers_status(&g) == PICCO_CHECKERS_PLAYING);

    /* Simple move flips side; undo restores. */
    CHECK(picco_checkers_apply(&g, SQ(1, 2), SQ(2, 3)));
    CHECK(g.side == -1 && g.board[SQ(2, 3)] == 1 && !g.board[SQ(1, 2)]);
    CHECK(picco_checkers_undo(&g));
    CHECK(g.side == 1 && g.board[SQ(1, 2)] == 1 && move_count(&g) == 7);
    CHECK(!picco_checkers_undo(&g));

    /* Forced jump: a capture exists, quiet moves are illegal. */
    empty(&g, 1);
    put(&g, SQ(2, 2), 1);
    put(&g, SQ(3, 3), -1);
    put(&g, SQ(6, 2), 1);                        /* could step, must not */
    put(&g, SQ(6, 5), -1);
    CHECK(move_count(&g) == 1);
    CHECK(has_move(&g, SQ(2, 2), SQ(4, 4)));
    CHECK(!picco_checkers_apply(&g, SQ(6, 2), SQ(5, 3)));
    CHECK(picco_checkers_apply(&g, SQ(2, 2), SQ(4, 4)));
    CHECK(!g.board[SQ(3, 3)]);                   /* captured removed */
    CHECK(g.side == -1 && g.chain_from == -1);

    /* Multi-jump: chain stays with same side and same piece only. */
    empty(&g, 1);
    put(&g, SQ(1, 1), 1);
    put(&g, SQ(2, 2), -1);
    put(&g, SQ(4, 4), -1);
    put(&g, SQ(6, 2), 1);
    put(&g, SQ(7, 7), -1);
    CHECK(picco_checkers_apply(&g, SQ(1, 1), SQ(3, 3)));
    CHECK(g.side == 1);                          /* still light */
    CHECK(g.chain_from == SQ(3, 3));
    CHECK(move_count(&g) == 1);
    CHECK(has_move(&g, SQ(3, 3), SQ(5, 5)));
    CHECK(!has_move(&g, SQ(6, 2), SQ(5, 3)));
    CHECK(picco_checkers_apply(&g, SQ(3, 3), SQ(5, 5)));
    CHECK(g.side == -1 && g.chain_from == -1);
    CHECK(picco_checkers_count(&g, -1) == 1);
    /* Undo both jumps restores everything. */
    CHECK(picco_checkers_undo(&g));
    CHECK(g.side == 1 && g.chain_from == SQ(3, 3));
    CHECK(picco_checkers_undo(&g));
    CHECK(g.side == 1 && g.chain_from == -1);
    CHECK(picco_checkers_count(&g, -1) == 3);

    /* Kinging ends the turn even if a backward jump exists. */
    empty(&g, 1);
    put(&g, SQ(2, 5), 1);
    put(&g, SQ(3, 6), -1);
    put(&g, SQ(5, 6), -1);                       /* would be jumpable back */
    CHECK(picco_checkers_apply(&g, SQ(2, 5), SQ(4, 7)));
    CHECK(g.board[SQ(4, 7)] == 2);               /* crowned */
    CHECK(g.side == -1 && g.chain_from == -1);   /* turn over */

    /* Quiet kinging on the far rank. */
    empty(&g, -1);
    put(&g, SQ(3, 1), -1);
    put(&g, SQ(6, 6), 1);
    CHECK(picco_checkers_apply(&g, SQ(3, 1), SQ(2, 0)));
    CHECK(g.board[SQ(2, 0)] == -2 && g.side == 1);

    /* Kings move and jump both directions; men cannot go backward. */
    empty(&g, 1);
    put(&g, SQ(3, 3), 2);
    put(&g, SQ(7, 7), -1);
    CHECK(move_count(&g) == 4);
    CHECK(has_move(&g, SQ(3, 3), SQ(2, 2)));
    CHECK(has_move(&g, SQ(3, 3), SQ(4, 4)));
    empty(&g, 1);
    put(&g, SQ(3, 3), 1);
    put(&g, SQ(7, 7), -1);
    CHECK(move_count(&g) == 2);
    CHECK(!has_move(&g, SQ(3, 3), SQ(2, 2)));
    /* King backward jump. */
    empty(&g, 1);
    put(&g, SQ(4, 4), 2);
    put(&g, SQ(3, 3), -1);
    put(&g, SQ(7, 7), -1);
    CHECK(has_move(&g, SQ(4, 4), SQ(2, 2)));
    CHECK(picco_checkers_apply(&g, SQ(4, 4), SQ(2, 2)));
    CHECK(g.board[SQ(2, 2)] == 2 && !g.board[SQ(3, 3)]);

    /* Blocked side with pieces but no moves loses. */
    empty(&g, 1);
    put(&g, SQ(0, 7), 1);                        /* man stuck on far rank
                                                    (unreachable in play,
                                                    still no moves) */
    put(&g, SQ(7, 0), -2);
    CHECK(move_count(&g) == 0);
    CHECK(picco_checkers_status(&g) == PICCO_CHECKERS_LOST);
    /* No pieces at all also loses. */
    empty(&g, -1);
    put(&g, SQ(3, 3), 1);
    CHECK(picco_checkers_status(&g) == PICCO_CHECKERS_LOST);

    /* AI takes the forced capture / free piece. */
    for (int diff = 0; diff < 3; diff++) {
        empty(&g, -1);
        g.difficulty = (int8_t)diff;
        put(&g, SQ(4, 4), -1);
        put(&g, SQ(3, 3), 1);                    /* free to take */
        put(&g, SQ(6, 6), -1);
        put(&g, SQ(0, 1), 1);
        picco_checkers_move_t m;
        CHECK(picco_checkers_ai_move(&g, &m));
        CHECK(m.from == SQ(4, 4) && m.to == SQ(2, 2));
        CHECK(m.captured == SQ(3, 3));
    }
    /* AI finds a double jump over a single. */
    empty(&g, -1);
    g.difficulty = 2;
    put(&g, SQ(5, 5), -1);
    put(&g, SQ(4, 4), 1);
    put(&g, SQ(2, 2), 1);
    put(&g, SQ(7, 1), 1);
    {
        picco_checkers_move_t m;
        CHECK(picco_checkers_ai_move(&g, &m));
        CHECK(m.from == SQ(5, 5) && m.to == SQ(3, 3));
    }

    /* Light head copy: search/ai restore head + live history exactly
     * (entries past hist_n are dead and may be overwritten). */
    CHECK(sizeof(picco_checkers_head_t) < sizeof(picco_checkers_t) / 8);
    picco_checkers_init(&g, 1, 2);
    CHECK(picco_checkers_apply(&g, SQ(1, 2), SQ(2, 3)));
    CHECK(picco_checkers_apply(&g, SQ(6, 5), SQ(5, 4)));
    {
        picco_checkers_t before = g;
        picco_checkers_move_t m;
        CHECK(picco_checkers_ai_move(&g, &m));
        CHECK(memcmp(g.board, before.board, 64) == 0);
        CHECK(g.side == before.side && g.chain_from == before.chain_from);
        CHECK(g.quiet == before.quiet && g.hist_n == before.hist_n);
        CHECK(memcmp(g.hist, before.hist,
                     sizeof(g.hist[0]) * (size_t)g.hist_n) == 0);
        /* Undo still works on the untouched live history. */
        CHECK(picco_checkers_undo(&g));
        CHECK(g.side == -1);
    }
    /* Hist-full: apply cannot append; ai still restores exactly. */
    picco_checkers_init(&g, 1, 2);
    g.hist_n = PICCO_CHECKERS_HIST_MAX;
    memset(g.hist, 0x5A, sizeof(g.hist));
    {
        picco_checkers_t before = g;
        picco_checkers_move_t m;
        CHECK(picco_checkers_ai_move(&g, &m));
        CHECK(memcmp(g.board, before.board, 64) == 0);
        CHECK(g.hist_n == PICCO_CHECKERS_HIST_MAX);
        CHECK(memcmp(g.hist, before.hist, sizeof(g.hist)) == 0);
    }

    /* Pack/unpack round-trip incl. chain + history; corruption fails. */
    picco_checkers_init(&g, -1, 2);
    CHECK(picco_checkers_apply(&g, SQ(1, 2), SQ(2, 3)));
    CHECK(picco_checkers_apply(&g, SQ(6, 5), SQ(5, 4)));
    uint8_t buf[PICCO_CHECKERS_SAVE_MAX];
    int len = picco_checkers_pack(&g, buf, sizeof(buf));
    CHECK(len > 0);
    picco_checkers_t h;
    memset(&h, 0, sizeof(h));
    CHECK(picco_checkers_unpack(&h, buf, len));
    CHECK(h.human == -1 && h.difficulty == 2 && h.side == g.side);
    CHECK(h.hist_n == g.hist_n);
    CHECK(memcmp(h.board, g.board, 64) == 0);
    CHECK(picco_checkers_undo(&h));
    buf[len / 2] ^= 0xFF;
    picco_checkers_t h_before = h;
    CHECK(!picco_checkers_unpack(&h, buf, len));
    CHECK(memcmp(&h, &h_before, sizeof(h)) == 0); /* untouched */
    CHECK(!picco_checkers_unpack(&h, buf, len - 1));

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all checkers tests passed\n");
    return 0;
}
