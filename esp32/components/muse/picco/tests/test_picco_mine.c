/* Minesweeper logic tests: safe first tap, flood, flag, chord, win/lose. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_mine.h"

static int count_mines(const picco_mine_t *g)
{
    int n = 0;
    for (int i = 0; i < g->cols * g->rows; i++) n += g->mine[i] ? 1 : 0;
    return n;
}

int main(void)
{
    picco_mine_t g;

    /* Difficulty table: cells stay big, mine counts as promised. */
    assert(picco_mine_diff(0)->cols == 9 && picco_mine_diff(0)->rows == 9);
    assert(picco_mine_diff(0)->mines == 10);
    assert(picco_mine_diff(1)->cols == 12 && picco_mine_diff(1)->rows == 10);
    assert(picco_mine_diff(1)->mines == 20);
    assert(picco_mine_diff(2)->cols == 15 && picco_mine_diff(2)->rows == 12);
    assert(picco_mine_diff(2)->mines == 35);
    assert(picco_mine_diff(9) == picco_mine_diff(0));   /* clamped */

    /* First tap always safe with a clear opening, every seed/diff. */
    for (int d = 0; d < 3; d++)
        for (uint32_t seed = 1; seed < 60; seed++) {
            picco_mine_init(&g, d, seed * 7919u);
            int cx = g.cols / 2, cy = g.rows / 2;
            int ev = picco_mine_reveal(&g, cx, cy);
            assert(!(ev & PICCO_MINE_EV_BOOM));
            assert(!g.over && g.started);
            assert(count_mines(&g) == g.mines);
            assert(picco_mine_count(&g, cx, cy) == 0);  /* opening */
            assert(g.revealed > 1);                      /* flood ran */
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                    assert(!g.mine[(cy + dy) * g.cols + cx + dx]);
        }

    /* Corner first tap also safe (clipped exclusion zone). */
    picco_mine_init(&g, 0, 42);
    assert(!(picco_mine_reveal(&g, 0, 0) & PICCO_MINE_EV_BOOM));
    assert(count_mines(&g) == 10);

    /* Counts: hand-built board, one mine centre. */
    picco_mine_init(&g, 0, 7);
    picco_mine_reveal(&g, 0, 0);          /* generate, then rebuild */
    for (int i = 0; i < g.cols * g.rows; i++) {
        g.mine[i] = 0; g.open[i] = 0; g.flag[i] = 0;
    }
    g.mines = 1; g.revealed = 0; g.flags = 0; g.over = 0; g.won = 0;
    g.mine[4 * g.cols + 4] = 1;
    assert(picco_mine_count(&g, 3, 3) == 1);
    assert(picco_mine_count(&g, 4, 3) == 1);
    assert(picco_mine_count(&g, 0, 0) == 0);
    assert(picco_mine_count(&g, -1, 0) == -1);

    /* Flood fill opens the whole empty field but not the mine;
     * revealing every safe cell wins. */
    int ev = picco_mine_reveal(&g, 0, 0);
    assert(ev & PICCO_MINE_EV_OPEN);
    assert(g.revealed == g.cols * g.rows - 1);
    assert(g.won && g.over);
    assert(ev & PICCO_MINE_EV_WIN);
    assert(picco_mine_reveal(&g, 4, 4) == 0);   /* inert after win */

    /* Flags: toggle, block reveal, count, unflag. */
    picco_mine_init(&g, 0, 99);
    picco_mine_reveal(&g, 0, 0);
    int mx = -1, my = -1;
    for (int y = 0; y < g.rows && mx < 0; y++)
        for (int x = 0; x < g.cols; x++)
            if (g.mine[y * g.cols + x]) { mx = x; my = y; break; }
    assert(mx >= 0);
    assert(picco_mine_flag(&g, mx, my) & PICCO_MINE_EV_FLAG);
    assert(g.flags == 1);
    assert(picco_mine_reveal(&g, mx, my) == 0);  /* flagged: safe */
    assert(!g.over);
    assert(picco_mine_flag(&g, mx, my) & PICCO_MINE_EV_FLAG);
    assert(g.flags == 0);
    /* Flagging an open cell does nothing. */
    assert(picco_mine_flag(&g, 0, 0) == 0);

    /* Stepping on a mine loses and exposes the board. */
    ev = picco_mine_reveal(&g, mx, my);
    assert(ev & PICCO_MINE_EV_BOOM);
    assert(g.over && !g.won);
    assert(g.boom_x == mx && g.boom_y == my);
    assert(picco_mine_flag(&g, 1, 1) == 0);       /* inert after loss */

    /* Chord: number with matching flags opens its neighbours;
     * wrong flag count does nothing. */
    picco_mine_init(&g, 0, 7);
    picco_mine_reveal(&g, 0, 0);
    for (int i = 0; i < g.cols * g.rows; i++) {
        g.mine[i] = 0; g.open[i] = 0; g.flag[i] = 0;
    }
    g.mines = 1; g.revealed = 0; g.flags = 0; g.over = 0; g.won = 0;
    g.mine[0] = 1;                                /* mine at (0,0) */
    picco_mine_reveal(&g, 1, 1);                  /* number 1, no flood */
    assert(g.open[1 * g.cols + 1] && g.revealed == 1);
    assert(picco_mine_chord(&g, 1, 1) == 0);      /* 0 flags != 1 */
    picco_mine_flag(&g, 0, 0);
    ev = picco_mine_chord(&g, 1, 1);
    assert(ev & PICCO_MINE_EV_OPEN);
    assert(g.revealed > 1);
    assert(!g.over || g.won);

    /* Out-of-bounds taps are inert. */
    picco_mine_init(&g, 1, 5);
    assert(picco_mine_reveal(&g, -1, 0) == 0);
    assert(picco_mine_reveal(&g, g.cols, 0) == 0);
    assert(picco_mine_flag(&g, 0, g.rows) == 0);
    assert(!g.started);


    /* Save roundtrip: board/diff/elapsed/flag mode resume, on
     * every difficulty, and play continues from the same board. */
    for (int d = 0; d < 3; d++) {
        picco_mine_init(&g, d, 31337u + (uint32_t)d);
        picco_mine_reveal(&g, g.cols / 2, g.rows / 2);
        /* Flag a real mine so flags/flag-mode both carry. */
        for (int i = 0; i < g.cols * g.rows; i++)
            if (g.mine[i] && !g.open[i]) {
                picco_mine_flag(&g, i % g.cols, i / g.cols);
                break;
            }
        uint8_t buf[PICCO_MINE_SAVE_LEN];
        int len = picco_mine_pack(&g, 123, 1, buf, sizeof(buf));
        assert(len == PICCO_MINE_SAVE_LEN);
        assert(buf[0] == PICCO_MINE_SAVE_VER);
        assert(picco_mine_pack(&g, 0, 0, buf, len - 1) == -1);
        picco_mine_t h;
        memset(&h, 0xA5, sizeof(h));
        int elapsed = -1, flag_mode = -1;
        assert(picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
        assert(elapsed == 123 && flag_mode == 1);
        assert(h.diff == d && h.cols == g.cols && h.rows == g.rows);
        assert(h.mines == g.mines && h.started == g.started);
        assert(h.revealed == g.revealed && h.flags == g.flags);
        assert(memcmp(h.mine, g.mine, sizeof(g.mine)) == 0);
        assert(memcmp(h.open, g.open, sizeof(g.open)) == 0);
        assert(memcmp(h.flag, g.flag, sizeof(g.flag)) == 0);
        assert(count_mines(&h) == h.mines);
    }
    /* Unstarted board (flags placed, no reveal yet) roundtrips. */
    picco_mine_init(&g, 1, 42);
    picco_mine_flag(&g, 0, 0);
    {
        uint8_t buf[PICCO_MINE_SAVE_LEN];
        int len = picco_mine_pack(&g, 0, 1, buf, sizeof(buf));
        picco_mine_t h;
        int elapsed = -1, flag_mode = -1;
        assert(picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
        assert(!h.started && h.flags == 1 && h.flag[0]);
        assert(elapsed == 0 && flag_mode == 1);
        /* First reveal after resume still places mines safely. */
        assert(!(picco_mine_reveal(&h, 5, 5) & PICCO_MINE_EV_BOOM));
        assert(count_mines(&h) == h.mines);
    }
    /* Boom state roundtrips with its final elapsed. */
    picco_mine_init(&g, 0, 99);
    picco_mine_reveal(&g, 0, 0);
    for (int i = 0; i < g.cols * g.rows; i++)
        if (g.mine[i]) {
            picco_mine_reveal(&g, i % g.cols, i / g.cols);
            break;
        }
    assert(g.over && !g.won);
    {
        uint8_t buf[PICCO_MINE_SAVE_LEN];
        int len = picco_mine_pack(&g, 55, 0, buf, sizeof(buf));
        picco_mine_t h;
        int elapsed = -1, flag_mode = -1;
        assert(picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
        assert(h.over && !h.won && elapsed == 55 && !flag_mode);
        assert(h.boom_x == g.boom_x && h.boom_y == g.boom_y);
        /* Corruption refuses, destination + out params untouched. */
        picco_mine_t keep;
        picco_mine_init(&keep, 2, 7);
        h = keep;
        elapsed = 777; flag_mode = 1;
        buf[20] ^= 0xFF;
        assert(!picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
        assert(h.diff == keep.diff && elapsed == 777 && flag_mode == 1);
        buf[20] ^= 0xFF;
        buf[0] = 99;
        assert(!picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
        buf[0] = PICCO_MINE_SAVE_VER;
        assert(!picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len - 1));
        assert(!picco_mine_unpack(NULL, &elapsed, &flag_mode, buf, len));
        assert(!picco_mine_unpack(&h, NULL, &flag_mode, buf, len));
    }
    /* Forged-but-checksummed nonsense refuses: count lies, an
     * open mine, and a diff/board-size disagreement. */
    picco_mine_init(&g, 0, 99);
    picco_mine_reveal(&g, 0, 0);
    {
        uint8_t buf[PICCO_MINE_SAVE_LEN];
        picco_mine_t h;
        int elapsed, flag_mode;
        g.revealed++;                        /* count lie */
        int len = picco_mine_pack(&g, 0, 0, buf, sizeof(buf));
        assert(!picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
        g.revealed--;
        for (int i = 0; i < g.cols * g.rows; i++)
            if (g.mine[i]) { g.open[i] = 1; g.revealed++; break; }
        len = picco_mine_pack(&g, 0, 0, buf, sizeof(buf));
        assert(!picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
        picco_mine_init(&g, 0, 99);
        g.diff = 2;                          /* board says easy */
        len = picco_mine_pack(&g, 0, 0, buf, sizeof(buf));
        assert(!picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
        picco_mine_init(&g, 0, 99);
        len = picco_mine_pack(&g, 10000, 0, buf, sizeof(buf));
        assert(!picco_mine_unpack(&h, &elapsed, &flag_mode, buf, len));
    }

    printf("all mine tests passed\n");
    return 0;
}
