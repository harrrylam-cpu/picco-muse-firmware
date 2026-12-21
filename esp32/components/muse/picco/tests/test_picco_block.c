/* Host tests for Block Puzzle pure logic (picco_block.h).
 * Build: cc -std=c99 -Wall -Wextra -Werror test_picco_block.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_block.h"

static int find_piece(int cells)
{
    for (int i = 0; i < PICCO_BLK_PIECES; i++)
        if (picco_blk_piece_cells(i) == cells) return i;
    return -1;
}

int main(void)
{
    picco_blk_t g;

    /* Piece set sanity: ids valid, sizes 1..9, shapes fit 5x5. */
    assert(PICCO_BLK_PIECES >= 20);
    for (int i = 0; i < PICCO_BLK_PIECES; i++) {
        int n = picco_blk_piece_cells(i);
        assert(n >= 1 && n <= 9);
        assert(picco_blk_piece_w(i) >= 1 && picco_blk_piece_w(i) <= 5);
        assert(picco_blk_piece_h(i) >= 1 && picco_blk_piece_h(i) <= 5);
        int seen = 0;
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 5; c++)
                if (picco_blk_piece_at(i, r, c)) seen++;
        assert(seen == n);
    }
    assert(find_piece(1) >= 0);          /* monomino exists */
    assert(find_piece(9) >= 0);          /* 3x3 square exists */
    assert(picco_blk_piece_cells(-1) == 0);
    assert(picco_blk_piece_cells(PICCO_BLK_PIECES) == 0);

    /* New game: empty board, tray of 3 valid pieces, score 0. */
    picco_blk_init(&g, 12345);
    assert(g.score == 0 && !g.over && g.placed == 0);
    for (int i = 0; i < 100; i++) assert(g.board[i] == 0);
    for (int i = 0; i < 3; i++) {
        assert(g.tray[i] >= 0 && g.tray[i] < PICCO_BLK_PIECES);
        assert(picco_blk_fits_anywhere(&g, i));
    }
    /* Deterministic deal. */
    picco_blk_t a, b;
    picco_blk_init(&a, 999);
    picco_blk_init(&b, 999);
    assert(memcmp(a.tray, b.tray, sizeof(a.tray)) == 0);

    /* Placement: monomino at a cell scores 1, tray slot empties,
     * other slots keep their pieces (no refill until all used). */
    int mono = find_piece(1);
    picco_blk_init(&g, 7);
    g.tray[0] = (int8_t)mono;
    int keep1 = g.tray[1], keep2 = g.tray[2];
    assert(picco_blk_can_place(&g, 0, 4, 4));
    assert(picco_blk_place(&g, 0, 4, 4) == 1);   /* points gained */
    assert(g.board[4 * 10 + 4] != 0);
    assert(g.score == 1 && g.placed == 1);
    assert(g.tray[0] == -1);
    assert(g.tray[1] == keep1 && g.tray[2] == keep2);
    /* Occupied / out-of-board / used slot refused, no score change. */
    g.tray[0] = (int8_t)mono;
    assert(!picco_blk_can_place(&g, 0, 4, 4));
    assert(picco_blk_place(&g, 0, 4, 4) == 0);
    assert(!picco_blk_can_place(&g, 0, -1, 0));
    assert(!picco_blk_can_place(&g, 0, 0, 10));
    assert(!picco_blk_can_place(&g, 3, 0, 0));
    g.tray[0] = -1;
    assert(!picco_blk_can_place(&g, 0, 0, 0));
    assert(g.score == 1);

    /* Tray refills with 3 fresh pieces only after the third use. */
    picco_blk_init(&g, 42);
    for (int i = 0; i < 3; i++) g.tray[i] = (int8_t)mono;
    assert(picco_blk_place(&g, 0, 0, 0) == 1);
    assert(picco_blk_place(&g, 1, 0, 2) == 1);
    assert(g.tray[2] == mono && g.tray[0] == -1);
    assert(picco_blk_place(&g, 2, 0, 4) == 1);
    for (int i = 0; i < 3; i++)
        assert(g.tray[i] >= 0 && g.tray[i] < PICCO_BLK_PIECES);

    /* Row clear: fill row 0 except last cell, drop monomino. */
    picco_blk_init(&g, 3);
    for (int c = 0; c < 9; c++) g.board[c] = 1;
    g.tray[0] = (int8_t)mono;
    int pts = picco_blk_place(&g, 0, 0, 9);
    assert(pts > 1);                              /* clear bonus */
    for (int c = 0; c < 10; c++) assert(g.board[c] == 0);
    assert(g.lines == 1 && g.streak == 1);
    assert(g.last_lines == 1);

    /* Column clear + row+column double clear in one placement. */
    picco_blk_init(&g, 3);
    for (int c = 0; c < 10; c++) if (c != 5) g.board[5 * 10 + c] = 1;
    for (int r = 0; r < 10; r++) if (r != 5) g.board[r * 10 + 5] = 1;
    g.tray[0] = (int8_t)mono;
    pts = picco_blk_place(&g, 0, 5, 5);
    assert(g.last_lines == 2 && g.lines == 2);
    for (int i = 0; i < 100; i++) assert(g.board[i] == 0);
    int double_pts = pts;

    /* Combo streak: a second consecutive clearing placement pays
     * more than the same clear with no streak; a non-clearing
     * placement resets the streak. */
    picco_blk_init(&g, 3);
    for (int c = 0; c < 9; c++) g.board[c] = 1;
    g.tray[0] = (int8_t)mono;
    int first = picco_blk_place(&g, 0, 0, 9);
    assert(g.streak == 1);
    for (int c = 0; c < 9; c++) g.board[10 + c] = 1;
    g.tray[1] = (int8_t)mono;
    int second = picco_blk_place(&g, 1, 1, 9);
    assert(g.streak == 2);
    assert(second > first);
    assert(double_pts > first);
    g.tray[2] = (int8_t)mono;
    assert(picco_blk_place(&g, 2, 5, 5) == 1);
    assert(g.streak == 0 && g.last_lines == 0);

    /* Game over: board with only isolated single holes, tray of
     * 3x3 squares -> nothing fits, over set on refresh check. */
    picco_blk_init(&g, 5);
    for (int i = 0; i < 100; i++) g.board[i] = 1;
    g.board[0] = 0; g.board[55] = 0; g.board[99] = 0;
    int sq = find_piece(9);
    for (int i = 0; i < 3; i++) g.tray[i] = (int8_t)sq;
    assert(!picco_blk_fits_anywhere(&g, 0));
    assert(picco_blk_check_over(&g) == 1);
    assert(g.over);
    /* A fitting piece means not over. */
    g.tray[1] = (int8_t)mono;
    g.over = 0;
    assert(picco_blk_fits_anywhere(&g, 1));
    assert(picco_blk_check_over(&g) == 0);
    assert(!g.over);
    /* Empty tray slots never count as fitting. */
    g.tray[1] = -1;
    assert(!picco_blk_fits_anywhere(&g, 1));
    assert(picco_blk_check_over(&g) == 1);

    /* Hint: returns a tray slot + position that is legal, and
     * prefers a line-clearing placement when one exists. */
    picco_blk_init(&g, 11);
    int slot = -1, hr = -1, hc = -1;
    assert(picco_blk_hint(&g, &slot, &hr, &hc));
    assert(picco_blk_can_place(&g, slot, hr, hc));
    for (int c = 0; c < 9; c++) g.board[c] = 1;
    g.tray[0] = (int8_t)sq;
    g.tray[1] = (int8_t)mono;
    g.tray[2] = (int8_t)sq;
    assert(picco_blk_hint(&g, &slot, &hr, &hc));
    assert(slot == 1 && hr == 0 && hc == 9);   /* the clear */
    /* No hint when nothing fits. */
    for (int i = 0; i < 100; i++) g.board[i] = 1;
    for (int i = 0; i < 3; i++) g.tray[i] = (int8_t)sq;
    assert(!picco_blk_hint(&g, &slot, &hr, &hc));

    /* Best score survives a new game; played counts games. */
    picco_blk_init(&g, 21);
    g.score = 500;
    picco_blk_new(&g, 22);
    assert(g.score == 0 && g.best == 500 && g.played == 2);
    assert(!g.over);
    for (int i = 0; i < 100; i++) assert(g.board[i] == 0);

    /* Soak: hint-driven play always terminates in game over with
     * a consistent board (no crash, score only grows). */
    for (uint32_t seed = 1; seed <= 20; seed++) {
        picco_blk_init(&g, seed * 2654435761u);
        int guard = 0; uint32_t last_score = 0;
        while (!g.over && guard++ < 10000) {
            int s2, r2, c2;
            if (!picco_blk_hint(&g, &s2, &r2, &c2)) {
                assert(picco_blk_check_over(&g));
                break;
            }
            assert(picco_blk_place(&g, s2, r2, c2) > 0);
            assert(g.score > last_score);
            last_score = g.score;
        }
        assert(g.over);
        assert(g.placed > 10);
    }

    /* Save roundtrip mid-game + corruption rejection. */
    picco_blk_init(&g, 77);
    g.tray[0] = (int8_t)mono;
    assert(picco_blk_place(&g, 0, 3, 3) == 1);
    g.best = 1234;
    uint8_t buf[PICCO_BLK_SAVE_MAX];
    int len = picco_blk_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_BLK_SAVE_MAX);
    picco_blk_t h;
    memset(&h, 0, sizeof(h));
    assert(picco_blk_unpack(&h, buf, len));
    assert(h.score == g.score && h.best == 1234);
    assert(h.placed == g.placed && h.streak == g.streak);
    assert(memcmp(h.board, g.board, sizeof(g.board)) == 0);
    assert(memcmp(h.tray, g.tray, sizeof(g.tray)) == 0);
    assert(h.rng == g.rng);
    buf[len / 2] ^= 0xFF;
    assert(!picco_blk_unpack(&h, buf, len));
    assert(!picco_blk_unpack(&h, buf, len - 1));
    assert(!picco_blk_unpack(&h, buf, 0));

    printf("all block tests passed\n");
    return 0;
}
