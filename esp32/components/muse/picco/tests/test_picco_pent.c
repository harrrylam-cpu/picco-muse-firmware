/* Host tests for Pentomino pure logic (picco_pent.h).
 * Build: cc -std=c99 -Wall -Wextra -Werror test_picco_pent.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_pent.h"

int main(void)
{
    picco_pent_t g;

    /* 12 pieces, 5 cells each, 60 total, letters F..Z set. */
    assert(PICCO_PENT_PIECES == 12);
    int total = 0;
    for (int p = 0; p < 12; p++) {
        assert(picco_pent_piece_cells(p) == 5);
        total += 5;
        char ch = picco_pent_piece_letter(p);
        assert(strchr("FILPNTUVWXYZ", ch) != NULL);
        for (int q = 0; q < p; q++)
            assert(picco_pent_piece_letter(q) != ch);
    }
    assert(total == 60);
    assert(picco_pent_piece_cells(-1) == 0);
    assert(picco_pent_piece_cells(12) == 0);

    /* Orientation counts: X 1, I 2, T/U/V/W/Z 4, rest 8; total 63.
     * Every orientation has 5 cells inside its w x h box. */
    int ori_total = 0;
    for (int p = 0; p < 12; p++) {
        int n = picco_pent_orient_count(p);
        assert(n == 1 || n == 2 || n == 4 || n == 8);
        ori_total += n;
        for (int o = 0; o < n; o++) {
            int seen = 0;
            for (int r = 0; r < 5; r++)
                for (int c = 0; c < 5; c++)
                    if (picco_pent_orient_at(p, o, r, c)) seen++;
            assert(seen == 5);
            assert(picco_pent_orient_w(p, o) >= 1 &&
                   picco_pent_orient_w(p, o) <= 5);
            assert(picco_pent_orient_h(p, o) >= 1 &&
                   picco_pent_orient_h(p, o) <= 5);
        }
    }
    assert(ori_total == 63);

    /* Rotate 4x and flip 2x return to the same orientation. */
    for (int p = 0; p < 12; p++) {
        int o = 0;
        for (int i = 0; i < 4; i++)
            o = picco_pent_orient_transform(p, o, 0);
        assert(o == 0);
        o = picco_pent_orient_transform(p, 0, 1);
        o = picco_pent_orient_transform(p, o, 1);
        assert(o == 0);
    }

    /* Boards: 6 puzzles, each exactly 60 playable cells. */
    assert(PICCO_PENT_BOARDS == 6);
    for (int b = 0; b < PICCO_PENT_BOARDS; b++) {
        picco_pent_init(&g, b);
        assert(g.board == b && g.placed == 0 && !g.solved);
        int playable = 0;
        for (int r = 0; r < g.rows; r++)
            for (int c = 0; c < g.cols; c++)
                if (picco_pent_cell(&g, r, c) != PICCO_PENT_HOLE)
                    playable++;
        assert(playable == 60);
    }
    /* First four are the classic rectangles. */
    picco_pent_init(&g, 0); assert(g.rows == 6 && g.cols == 10);
    picco_pent_init(&g, 1); assert(g.rows == 5 && g.cols == 12);
    picco_pent_init(&g, 2); assert(g.rows == 4 && g.cols == 15);
    picco_pent_init(&g, 3); assert(g.rows == 3 && g.cols == 20);

    /* Placement rules on 6x10: legal, overlap, out of board,
     * already placed, bad orientation. I piece is index 1. */
    picco_pent_init(&g, 0);
    assert(picco_pent_can_place(&g, 1, 0, 0, 0));
    assert(!picco_pent_can_place(&g, 1, 0, 0, 6));   /* spills right */
    assert(!picco_pent_can_place(&g, 1, 0, -1, 0));
    assert(!picco_pent_can_place(&g, 1, 99, 0, 0));
    assert(!picco_pent_can_place(&g, 12, 0, 0, 0));
    assert(picco_pent_place(&g, 1, 0, 0, 0));
    assert(g.placed == 1);
    assert(picco_pent_cell(&g, 0, 0) == 1);
    assert(picco_pent_cell(&g, 0, 4) == 1);
    assert(!picco_pent_can_place(&g, 1, 0, 2, 0));   /* already placed */
    assert(!picco_pent_place(&g, 1, 0, 2, 0));
    /* X (index 9) overlapping the I at (0,2) is refused. */
    assert(!picco_pent_can_place(&g, 9, 0, 0, 1));
    assert(picco_pent_can_place(&g, 9, 0, 2, 4));
    /* Lift frees the cells and the piece. */
    assert(picco_pent_lift(&g, 1));
    assert(g.placed == 0 && picco_pent_cell(&g, 0, 0) == -1);
    assert(!picco_pent_lift(&g, 1));                 /* not placed */
    assert(picco_pent_place(&g, 1, 0, 0, 0));

    /* Holes refuse placement (8x8 centre-hole board). */
    picco_pent_init(&g, 4);
    assert(g.rows == 8 && g.cols == 8);
    assert(picco_pent_cell(&g, 3, 3) == PICCO_PENT_HOLE);
    assert(!picco_pent_can_place(&g, 1, 0, 3, 2));   /* I over hole */
    assert(picco_pent_can_place(&g, 1, 0, 0, 0));

    /* Solver finds a full solution for every board from empty,
     * and applying its placements solves the puzzle. */
    for (int b = 0; b < PICCO_PENT_BOARDS; b++) {
        picco_pent_init(&g, b);
        int8_t sol_piece[12];
        int8_t sol_ori[12], sol_r[12], sol_c[12];
        int n = picco_pent_solve(&g, sol_piece, sol_ori, sol_r, sol_c);
        assert(n == 12);
        for (int i = 0; i < n; i++)
            assert(picco_pent_place(&g, sol_piece[i], sol_ori[i],
                                    sol_r[i], sol_c[i]));
        assert(g.placed == 12 && g.solved);
        assert(g.solved_mask & (1u << b));
        /* Lifting one un-solves; replacing re-solves. */
        assert(picco_pent_lift(&g, sol_piece[0]));
        assert(!g.solved);
        assert(picco_pent_place(&g, sol_piece[0], sol_ori[0],
                                sol_r[0], sol_c[0]));
        assert(g.solved);
    }

    /* Hint from a partial (solvable) position suggests a legal
     * placement of an unplaced piece; following hints solves. */
    picco_pent_init(&g, 0);
    for (int step = 0; step < 12; step++) {
        int p, o, r, c;
        assert(picco_pent_hint(&g, &p, &o, &r, &c));
        assert(picco_pent_can_place(&g, p, o, r, c));
        assert(picco_pent_place(&g, p, o, r, c));
    }
    assert(g.solved);
    int p, o, r, c;
    assert(!picco_pent_hint(&g, &p, &o, &r, &c));     /* nothing left */

    /* Hint respects a correctly placed piece (solution-consistent):
     * place piece from a known solution, hint must still exist. */
    picco_pent_init(&g, 4);
    int8_t sp[12], so[12], sr[12], sc[12];
    assert(picco_pent_solve(&g, sp, so, sr, sc) == 12);
    assert(picco_pent_place(&g, sp[0], so[0], sr[0], sc[0]));
    assert(picco_pent_hint(&g, &p, &o, &r, &c));
    assert(p != sp[0]);

    /* Clear keeps solved progress, empties the board. */
    uint32_t mask = g.solved_mask;
    picco_pent_clear(&g);
    assert(g.placed == 0 && !g.solved && g.solved_mask == mask);
    for (int i = 0; i < 12; i++) assert(!g.used[i]);

    /* Switching boards keeps progress; solved count adds up. */
    picco_pent_init(&g, 0);
    g.solved_mask = 0x5;
    picco_pent_set_board(&g, 2);
    assert(g.board == 2 && g.rows == 4 && g.solved_mask == 0x5);
    assert(picco_pent_solved_count(&g) == 2);
    picco_pent_set_board(&g, 99);                     /* clamped/ignored */
    assert(g.board >= 0 && g.board < PICCO_PENT_BOARDS);

    /* Save roundtrip mid-puzzle + corruption rejection. */
    picco_pent_init(&g, 1);
    g.solved_mask = 0x9;
    assert(picco_pent_hint(&g, &p, &o, &r, &c));
    assert(picco_pent_place(&g, p, o, r, c));
    assert(picco_pent_hint(&g, &p, &o, &r, &c));
    assert(picco_pent_place(&g, p, o, r, c));
    uint8_t buf[PICCO_PENT_SAVE_MAX];
    int len = picco_pent_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_PENT_SAVE_MAX);
    picco_pent_t h;
    memset(&h, 0, sizeof(h));
    assert(picco_pent_unpack(&h, buf, len));
    assert(h.board == g.board && h.placed == g.placed);
    assert(h.solved_mask == 0x9 && h.solved == g.solved);
    assert(memcmp(h.grid, g.grid, sizeof(g.grid)) == 0);
    assert(memcmp(h.used, g.used, sizeof(g.used)) == 0);
    /* Resumed game still solves via hints. */
    for (int step = 0; step < 10; step++) {
        assert(picco_pent_hint(&h, &p, &o, &r, &c));
        assert(picco_pent_place(&h, p, o, r, c));
    }
    assert(h.solved);
    buf[6] ^= 0xFF;                                   /* corrupt */
    assert(!picco_pent_unpack(&h, buf, len));
    assert(!picco_pent_unpack(&h, buf, len - 1));     /* truncated */
    assert(!picco_pent_unpack(&h, buf, 0));

    printf("all pentomino tests passed\n");
    return 0;
}
