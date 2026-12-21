/* Host tests for Sliding Blocks pure logic (picco_slide.h).
 * Build: cc -std=c99 -Wall -Wextra -Werror test_picco_slide.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_slide.h"

static void set_board(picco_sld_t *g, int size, const uint8_t *tiles)
{
    picco_sld_init(g, size, PICCO_SLD_NUMBERS, 1);
    memcpy(g->board, tiles, (size_t)(size * size));
    g->moves = 0;
    g->won = 0;
    g->undo_len = 0;
}

int main(void)
{
    picco_sld_t g;

    /* Shuffle: every size solvable (parity), scrambled, a permutation. */
    for (int size = 3; size <= 5; size++) {
        for (uint32_t seed = 1; seed <= 200; seed++) {
            picco_sld_init(&g, size, PICCO_SLD_NUMBERS, seed * 7919u);
            assert(g.size == size);
            assert(picco_sld_solvable(&g));
            assert(!picco_sld_solved(&g));
            int seen[25] = {0};
            for (int i = 0; i < size * size; i++) {
                assert(g.board[i] < size * size);
                assert(!seen[g.board[i]]);
                seen[g.board[i]] = 1;
            }
            assert(g.moves == 0 && !g.won);
        }
    }
    /* Deterministic shuffle. */
    picco_sld_t a, b;
    picco_sld_init(&a, 4, PICCO_SLD_NUMBERS, 4242);
    picco_sld_init(&b, 4, PICCO_SLD_NUMBERS, 4242);
    assert(memcmp(a.board, b.board, 16) == 0);

    /* Parity: solved solvable, 14/15 swap not (even width),
     * single swap not on odd width. */
    static const uint8_t solved4[16] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,0};
    static const uint8_t swap4[16]   = {1,2,3,4,5,6,7,8,9,10,11,12,13,15,14,0};
    set_board(&g, 4, solved4);
    assert(picco_sld_solvable(&g) && picco_sld_solved(&g));
    set_board(&g, 4, swap4);
    assert(!picco_sld_solvable(&g));
    static const uint8_t swap3[9] = {2,1,3,4,5,6,7,8,0};
    set_board(&g, 3, swap3);
    assert(!picco_sld_solvable(&g));

    /* Single slide into the blank; illegal taps refused. */
    static const uint8_t near3[9] = {1,2,3,4,5,6,7,0,8};
    set_board(&g, 3, near3);
    assert(picco_sld_slide(&g, 0) == 0);        /* not in blank row/col */
    assert(picco_sld_slide(&g, 7) == 0);        /* the blank itself */
    assert(picco_sld_slide(&g, -1) == 0);
    assert(picco_sld_slide(&g, 9) == 0);
    assert(g.moves == 0);
    assert(picco_sld_slide(&g, 8) == 1);        /* 8 slides left, wins */
    assert(g.won && picco_sld_solved(&g));
    assert(g.moves == 1);
    assert(g.won_count[0] == 1);
    assert(g.best_moves[0] == 1);
    assert(picco_sld_slide(&g, 7) == 0);        /* no moves after win */

    /* Multi-tile slide: tap far end of blank row/col, all shift. */
    static const uint8_t row4[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
    set_board(&g, 4, row4);
    assert(picco_sld_slide(&g, 3) == 3);        /* 3 tiles slide left */
    assert(g.board[0] == 1 && g.board[1] == 2 && g.board[2] == 3);
    assert(g.board[3] == 0);
    assert(g.moves == 1);                      /* one tap = one move */
    /* Column multi-slide back. */
    assert(picco_sld_slide(&g, 15) == 3);
    assert(g.board[3] == 7 && g.board[7] == 11 && g.board[11] == 15);
    assert(g.board[15] == 0);
    assert(g.moves == 2);

    /* Undo reverses multi-slides exactly, step by step. */
    assert(picco_sld_undo(&g) == 1);
    assert(g.board[3] == 0 && g.board[15] == 15);
    assert(g.moves == 1);
    assert(picco_sld_undo(&g) == 1);
    assert(memcmp(g.board, row4, 16) == 0);
    assert(g.moves == 0);
    assert(picco_sld_undo(&g) == 0);            /* nothing left */

    /* Undo after a win un-wins and un-counts. */
    set_board(&g, 3, near3);
    assert(picco_sld_slide(&g, 8) == 1 && g.won);
    assert(picco_sld_undo(&g) == 1);
    assert(!g.won && memcmp(g.board, near3, 9) == 0);
    assert(g.won_count[0] == 0);
    assert(g.best_moves[0] == 0);

    /* Hint: a tile next to the blank; on near-solved it wins. */
    set_board(&g, 3, near3);
    int hint = picco_sld_hint(&g);
    assert(hint == 8);
    picco_sld_init(&g, 4, PICCO_SLD_NUMBERS, 99);
    hint = picco_sld_hint(&g);
    assert(hint >= 0 && hint < 16);
    int blank = picco_sld_blank(&g);
    int dr = hint / 4 - blank / 4, dc = hint % 4 - blank % 4;
    assert((dr == 0 && (dc == 1 || dc == -1)) ||
           (dc == 0 && (dr == 1 || dr == -1)));
    set_board(&g, 3, near3);
    picco_sld_slide(&g, 8);
    assert(picco_sld_hint(&g) == -1);           /* already won */

    /* New game keeps best/stats, resets moves; size/mode switch. */
    picco_sld_init(&g, 3, PICCO_SLD_NUMBERS, 7);
    set_board(&g, 3, near3);
    g.played[0] = 5;
    picco_sld_slide(&g, 8);
    picco_sld_new(&g, 5, PICCO_SLD_PICTURE, 12345);
    assert(g.size == 5 && g.mode == PICCO_SLD_PICTURE);
    assert(g.moves == 0 && !g.won && picco_sld_solvable(&g));
    assert(g.best_moves[0] == 1 && g.played[0] == 5);
    assert(g.played[2] == 1);

    /* Home count helper. */
    set_board(&g, 3, near3);
    assert(picco_sld_home_count(&g) == 7);

    /* Save roundtrip mid-game incl. undo history and stats. */
    picco_sld_init(&g, 4, PICCO_SLD_PICTURE, 31337);
    int h = picco_sld_hint(&g);
    assert(picco_sld_slide(&g, h) >= 1);
    g.seconds = 95;
    g.best_moves[1] = 40;
    g.best_secs[1] = 300;
    uint8_t buf[PICCO_SLD_SAVE_MAX];
    int len = picco_sld_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_SLD_SAVE_MAX);
    picco_sld_t r;
    memset(&r, 0, sizeof(r));
    assert(picco_sld_unpack(&r, buf, len));
    assert(r.size == 4 && r.mode == PICCO_SLD_PICTURE);
    assert(memcmp(r.board, g.board, 16) == 0);
    assert(r.moves == g.moves && r.seconds == 95);
    assert(r.best_moves[1] == 40 && r.best_secs[1] == 300);
    assert(r.undo_len == g.undo_len);
    assert(picco_sld_undo(&r) == 1);            /* history survived */

    /* Corrupt / truncated / forged saves rejected. */
    buf[len / 2] ^= 0xFF;
    assert(!picco_sld_unpack(&r, buf, len));
    len = picco_sld_pack(&g, buf, sizeof(buf));
    assert(!picco_sld_unpack(&r, buf, len - 1));
    assert(!picco_sld_unpack(&r, buf, 3));
    /* Forged: duplicate tile with a fresh checksum is still refused
     * by re-packing a doctored state through the pack path... pack
     * itself refuses an invalid board. */
    picco_sld_t bad = g;
    bad.board[0] = bad.board[1];
    assert(picco_sld_pack(&bad, buf, sizeof(buf)) == 0);
    bad = g;
    bad.size = 9;
    assert(picco_sld_pack(&bad, buf, sizeof(buf)) == 0);

    printf("all slide tests passed\n");
    return 0;
}
