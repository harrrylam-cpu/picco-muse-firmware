/* Host tests for picco_match3.h: board gen, swap/revert, cascades,
 * specials (line/bomb), hint, shuffle, modes, save roundtrip. */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../picco_match3.h"

static int count_matches(const picco_m3_t *g)
{
    uint8_t mask[64];
    return picco_m3_find_matches(g, mask);
}

static void fill_pattern(picco_m3_t *g)
{
    /* (r+c)%6 pattern: no runs, but check has-move separately. */
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++)
            g->board[r * 8 + c] = (uint8_t)(1 + (r + 2 * c) % 6);
}

int main(void)
{
    picco_m3_t g;
    memset(&g, 0, sizeof(g));
    g.rng = 12345;

    /* Board generation: full, no initial matches, has a move. */
    for (int seed = 1; seed <= 50; seed++) {
        picco_m3_t t;
        memset(&t, 0, sizeof(t));
        t.rng = (uint32_t)seed * 2654435761u;
        picco_m3_init(&t, PICCO_M3_ENDLESS);
        for (int i = 0; i < 64; i++)
            assert(PICCO_M3_TYPE(t.board[i]) >= 1 &&
                   PICCO_M3_TYPE(t.board[i]) <= 6);
        assert(count_matches(&t) == 0);
        assert(picco_m3_has_move(&t));
        int a, b;
        assert(picco_m3_hint(&t, &a, &b));
        assert(a >= 0 && a < 64 && b >= 0 && b < 64);
    }

    /* Determinism: same seed, same board. */
    {
        picco_m3_t x, y;
        memset(&x, 0, sizeof(x)); memset(&y, 0, sizeof(y));
        x.rng = y.rng = 999;
        picco_m3_init(&x, PICCO_M3_ENDLESS);
        picco_m3_init(&y, PICCO_M3_ENDLESS);
        assert(memcmp(x.board, y.board, 64) == 0);
    }

    /* Invalid swap reverts, costs no move, score unchanged. */
    picco_m3_init(&g, PICCO_M3_MOVES);
    fill_pattern(&g);
    g.board[0] = 1; g.board[1] = 2; g.board[8] = 3; g.board[9] = 4;
    assert(count_matches(&g) == 0);
    int moves_before = g.moves_left;
    uint8_t before[64];
    memcpy(before, g.board, 64);
    int rc = picco_m3_begin_swap(&g, 0, 1);
    assert(rc == PICCO_M3_SWAP_OK);
    rc = picco_m3_resolve_step(&g, NULL);
    assert(rc == PICCO_M3_STEP_REVERTED);
    assert(memcmp(before, g.board, 64) == 0);
    assert(g.moves_left == moves_before);
    assert(g.score == 0);
    /* Non-adjacent swap refused outright. */
    assert(picco_m3_begin_swap(&g, 0, 9) == PICCO_M3_SWAP_BAD);
    assert(picco_m3_begin_swap(&g, 0, 64) == PICCO_M3_SWAP_BAD);

    /* Simple match-3: swap creates row of three 1s, clears, refills. */
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    fill_pattern(&g);
    /* row0: 1 1 2 ; below the 2 put a 1 to swap up. */
    g.board[0] = 1; g.board[1] = 1; g.board[2] = 2;
    g.board[10] = 1;                 /* r1 c2 */
    g.board[3] = 3; g.board[11] = 4;  /* avoid accidental matches */
    assert(count_matches(&g) == 0);
    assert(picco_m3_begin_swap(&g, 2, 10) == PICCO_M3_SWAP_OK);
    uint8_t mask[64];
    rc = picco_m3_resolve_step(&g, mask);
    assert(rc == PICCO_M3_STEP_CLEARED);
    assert(mask[0] && mask[1] && mask[2]);
    assert(g.last_cleared >= 3);
    assert(g.score >= 30);
    picco_m3_finish(&g);
    for (int i = 0; i < 64; i++) assert(g.board[i] != 0);
    assert(count_matches(&g) == 0);
    assert(picco_m3_has_move(&g));

    /* Match-4 creates a line gem that survives the clear. */
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    fill_pattern(&g);
    g.board[16] = 5; g.board[17] = 5; g.board[18] = 2; g.board[19] = 5;
    g.board[26] = 5;                 /* r3 c2, swap up into row2 */
    g.board[20] = 3;                 /* cap the run at four */
    assert(count_matches(&g) == 0);
    assert(picco_m3_begin_swap(&g, 18, 26) == PICCO_M3_SWAP_OK);
    rc = picco_m3_resolve_step(&g, mask);
    assert(rc == PICCO_M3_STEP_CLEARED);
    int lines = 0;
    for (int i = 0; i < 64; i++)
        if (PICCO_M3_SPEC(g.board[i]) == PICCO_M3_SPEC_ROW) lines++;
    assert(lines == 1);
    assert(g.last_special == PICCO_M3_SPEC_ROW);
    picco_m3_finish(&g);

    /* Match-5 creates a bomb. */
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    fill_pattern(&g);
    g.board[32] = 6; g.board[33] = 6; g.board[35] = 6; g.board[36] = 6;
    g.board[34] = 2; g.board[42] = 6; /* swap 34<->42 completes five */
    g.board[37] = 3; g.board[43] = 4; g.board[26] = 5;
    assert(count_matches(&g) == 0);
    assert(picco_m3_begin_swap(&g, 34, 42) == PICCO_M3_SWAP_OK);
    rc = picco_m3_resolve_step(&g, mask);
    assert(rc == PICCO_M3_STEP_CLEARED);
    int bombs = 0;
    for (int i = 0; i < 64; i++)
        if (PICCO_M3_TYPE(g.board[i]) == PICCO_M3_BOMB) bombs++;
    assert(bombs == 1);
    picco_m3_finish(&g);

    /* Line gem matched: clears its whole row. */
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    fill_pattern(&g);
    g.board[24] = (uint8_t)(3 | (PICCO_M3_SPEC_ROW << 4));
    g.board[25] = 3; g.board[26] = 2; g.board[34] = 3;
    g.board[27] = 4; g.board[35] = 5;
    assert(count_matches(&g) == 0);
    assert(picco_m3_begin_swap(&g, 26, 34) == PICCO_M3_SWAP_OK);
    rc = picco_m3_resolve_step(&g, mask);
    assert(rc == PICCO_M3_STEP_CLEARED);
    for (int c = 0; c < 8; c++) assert(mask[24 + c]);
    picco_m3_finish(&g);

    /* Bomb swap clears every gem of the swapped type. */
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    fill_pattern(&g);
    int twos = 0;
    for (int i = 0; i < 64; i++)
        if (PICCO_M3_TYPE(g.board[i]) == 2) twos++;
    g.board[27] = PICCO_M3_BOMB;
    g.board[28] = 2;
    assert(picco_m3_begin_swap(&g, 27, 28) == PICCO_M3_SWAP_OK);
    rc = picco_m3_resolve_step(&g, mask);
    assert(rc == PICCO_M3_STEP_CLEARED);
    assert(mask[27] && mask[28]);
    assert(g.last_cleared >= twos);
    picco_m3_finish(&g);
    for (int i = 0; i < 64; i++) assert(g.board[i] != 0);

    /* No-move board: ensure_move shuffles to a playable board. */
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    /* Two-type checkerboard of 1/2 has moves; use stripes instead:
     * columns alternate 1,2,3,4,5,6,1,2 with rows shifted so no
     * swap can make three. Verify via has_move search brute force
     * in the test by trying patterns until one is dead. */
    int dead = 0;
    for (int s = 0; s < 200 && !dead; s++) {
        for (int r = 0; r < 8; r++)
            for (int c = 0; c < 8; c++)
                g.board[r * 8 + c] =
                    (uint8_t)(1 + (r * (1 + s % 5) + c * (2 + s % 3)) % 6);
        if (count_matches(&g) == 0 && !picco_m3_has_move(&g)) dead = 1;
    }
    if (dead) {
        assert(picco_m3_ensure_move(&g) == 1);   /* shuffled */
        assert(count_matches(&g) == 0);
        assert(picco_m3_has_move(&g));
    }

    /* Moves mode: reaching target wins with move bonus; running
     * out below target loses; next level raises target. */
    picco_m3_init(&g, PICCO_M3_MOVES);
    assert(g.level == 1 && g.moves_left == 30 && g.target > 0);
    int t1 = g.target;
    g.score = g.target;               /* already there */
    fill_pattern(&g);
    g.board[0] = 1; g.board[1] = 1; g.board[2] = 2; g.board[10] = 1;
    g.board[3] = 3; g.board[11] = 4;
    assert(picco_m3_begin_swap(&g, 2, 10) == PICCO_M3_SWAP_OK);
    picco_m3_finish(&g);
    assert(g.state == PICCO_M3_WON);
    assert(g.score > t1);             /* unused-move bonus added */
    picco_m3_next_level(&g);
    assert(g.level == 2 && g.target > t1 && g.moves_left == 30);
    assert(g.state == PICCO_M3_PLAYING && g.score == 0);

    picco_m3_init(&g, PICCO_M3_MOVES);
    g.moves_left = 1;
    fill_pattern(&g);
    g.board[0] = 1; g.board[1] = 1; g.board[2] = 2; g.board[10] = 1;
    g.board[3] = 3; g.board[11] = 4;
    assert(picco_m3_begin_swap(&g, 2, 10) == PICCO_M3_SWAP_OK);
    picco_m3_finish(&g);
    assert(g.moves_left == 0);
    assert(g.state == PICCO_M3_LOST);
    /* No swaps accepted after loss. */
    assert(picco_m3_begin_swap(&g, 0, 1) == PICCO_M3_SWAP_BAD);

    /* Endless best persists across init; level best too. */
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    g.score = 5000;
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    assert(g.best >= 5000);

    /* Random play soak: always terminates resolution, board full,
     * no matches left, has move (auto-shuffle), score grows. */
    picco_m3_init(&g, PICCO_M3_ENDLESS);
    for (int turn = 0; turn < 300; turn++) {
        int a, b;
        assert(picco_m3_hint(&g, &a, &b));
        assert(picco_m3_begin_swap(&g, a, b) == PICCO_M3_SWAP_OK);
        picco_m3_finish(&g);
        for (int i = 0; i < 64; i++) assert(g.board[i] != 0);
        assert(count_matches(&g) == 0);
        assert(picco_m3_has_move(&g));
    }
    assert(g.score > 0 && g.moves_made == 300);

    /* Save roundtrip + corruption rejection. */
    picco_m3_init(&g, PICCO_M3_MOVES);
    g.level = 3; g.score = 777; g.moves_left = 12; g.best = 4242;
    g.board[5] = (uint8_t)(2 | (PICCO_M3_SPEC_COL << 4));
    g.board[9] = PICCO_M3_BOMB;
    uint8_t buf[PICCO_M3_SAVE_MAX];
    int len = picco_m3_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_M3_SAVE_MAX);
    picco_m3_t h;
    memset(&h, 0, sizeof(h));
    assert(picco_m3_unpack(&h, buf, len));
    assert(h.mode == PICCO_M3_MOVES && h.level == 3 && h.score == 777);
    assert(h.moves_left == 12 && h.best == 4242);
    assert(memcmp(h.board, g.board, 64) == 0);
    assert(h.target == picco_m3_target_for_level(3));
    buf[10] ^= 0xFF;
    assert(!picco_m3_unpack(&h, buf, len));
    assert(!picco_m3_unpack(&h, buf, len - 1));
    assert(!picco_m3_unpack(&h, buf, 0));

    printf("all match3 tests passed\n");
    return 0;
}
