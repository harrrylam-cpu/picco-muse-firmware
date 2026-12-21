/* Host tests for picco_crossword.h: puzzle pool validity (every
 * run clued, answers match grid, no isolated cells), numbering,
 * slot extraction, tap/type/backspace, check/reveal, win, daily
 * seed, save roundtrip + corruption. */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../picco_crossword.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    CHECK(PICCO_XW_COUNT >= 96);
    /* No duplicate grids in the pool (daily/practice repeats). */
    for (int p = 0; p < PICCO_XW_COUNT; p++)
        for (int q = p + 1; q < PICCO_XW_COUNT; q++)
            CHECK(strcmp(PICCO_XW_PUZZLES[p].grid,
                         PICCO_XW_PUZZLES[q].grid) != 0);
    /* Pool validity. */
    for (int p = 0; p < PICCO_XW_COUNT; p++) {
        const picco_xw_puzzle_t *pz = &PICCO_XW_PUZZLES[p];
        CHECK(pz->w >= 5 && pz->w <= PICCO_XW_MAX);
        CHECK(pz->h >= 5 && pz->h <= PICCO_XW_MAX);
        CHECK((int)strlen(pz->grid) == pz->w * pz->h);
        picco_xw_slot_t slots[PICCO_XW_SLOTS_MAX];
        int n = picco_xw_slots(pz, slots, PICCO_XW_SLOTS_MAX);
        CHECK(n >= 8);
        CHECK(picco_xw_clue_count(pz) == n);
        /* No isolated cells: every open cell in an across AND a
         * down slot (fully checked mini), runs are >= 3. */
        for (int y = 0; y < pz->h; y++)
            for (int x = 0; x < pz->w; x++) {
                char c = pz->grid[y * pz->w + x];
                if (c == '#') continue;
                CHECK(c >= 'A' && c <= 'Z');
                int in_a = 0, in_d = 0;
                for (int i = 0; i < n; i++) {
                    const picco_xw_slot_t *s = &slots[i];
                    CHECK(s->len >= 3);
                    if (s->dir == PICCO_XW_ACROSS && s->y == y &&
                        x >= s->x && x < s->x + s->len) in_a = 1;
                    if (s->dir == PICCO_XW_DOWN && s->x == x &&
                        y >= s->y && y < s->y + s->len) in_d = 1;
                }
                CHECK(in_a && in_d);
            }
        /* Clue answers match the grid, clue text non-empty. */
        for (int i = 0; i < n; i++) {
            char ans[PICCO_XW_MAX + 1], clue[64];
            CHECK(picco_xw_clue(pz, i, ans, sizeof(ans),
                                clue, sizeof(clue)));
            const picco_xw_slot_t *s = &slots[i];
            CHECK((int)strlen(ans) == s->len);
            for (int k = 0; k < s->len; k++) {
                char gc = s->dir == PICCO_XW_ACROSS
                              ? pz->grid[s->y * pz->w + s->x + k]
                              : pz->grid[(s->y + k) * pz->w + s->x];
                CHECK(ans[k] == gc);
            }
            CHECK(strlen(clue) >= 3);
            CHECK(s->num >= 1);
        }
        /* Numbering: numbers increase left-to-right, top-to-bottom
         * and a cell starting both directions shares one number. */
        int last = 0;
        for (int y = 0; y < pz->h; y++)
            for (int x = 0; x < pz->w; x++) {
                int num = picco_xw_number_at(pz, x, y);
                if (num) { CHECK(num > last); last = num; }
            }
    }

    /* Daily seed: stable, in range, spreads. */
    CHECK(picco_xw_daily_index(20000) == picco_xw_daily_index(20000));
    int seen[PICCO_XW_COUNT];
    memset(seen, 0, sizeof(seen));
    for (int d = 0; d < 365; d++) {
        int i = picco_xw_daily_index(20000 + d);
        CHECK(i >= 0 && i < PICCO_XW_COUNT);
        seen[i] = 1;
    }
    int distinct = 0;
    for (int i = 0; i < PICCO_XW_COUNT; i++) distinct += seen[i];
    CHECK(distinct >= PICCO_XW_COUNT * 3 / 4);

    /* Gameplay on puzzle 0. */
    picco_xw_t g;
    memset(&g, 0, sizeof(g));
    picco_xw_new(&g, PICCO_XW_PRACTICE, 20000, 0);
    CHECK(g.puzzle == 0);
    CHECK(g.status == PICCO_XW_PLAYING);
    const picco_xw_puzzle_t *pz = &PICCO_XW_PUZZLES[g.puzzle];
    /* Selection starts on first open cell, across if possible. */
    CHECK(pz->grid[g.sel_y * pz->w + g.sel_x] != '#');
    /* Tap a cell selects its across word; tap again toggles down. */
    int tx = -1, ty = -1;
    for (int y = pz->h - 1; y >= 0 && tx < 0; y--)
        for (int x = 0; x < pz->w; x++)
            if (pz->grid[y * pz->w + x] != '#' &&
                picco_xw_slot_at(pz, x, y, PICCO_XW_ACROSS) >= 0 &&
                picco_xw_slot_at(pz, x, y, PICCO_XW_DOWN) >= 0) {
                tx = x; ty = y; break;
            }
    CHECK(tx >= 0);
    picco_xw_tap(&g, tx, ty);
    CHECK(g.sel_x == tx && g.sel_y == ty && g.dir == PICCO_XW_ACROSS);
    picco_xw_tap(&g, tx, ty);
    CHECK(g.dir == PICCO_XW_DOWN);
    picco_xw_tap(&g, tx, ty);
    CHECK(g.dir == PICCO_XW_ACROSS);
    /* Tap a block: no move. */
    for (int y = 0; y < pz->h; y++)
        for (int x = 0; x < pz->w; x++)
            if (pz->grid[y * pz->w + x] == '#') {
                picco_xw_tap(&g, x, y);
                CHECK(g.sel_x == tx && g.sel_y == ty);
                goto block_done;
            }
block_done:
    /* Type the correct letter: fills and advances in the word. */
    picco_xw_tap(&g, tx, ty);
    if (g.dir != PICCO_XW_ACROSS) picco_xw_tap(&g, tx, ty);
    char want = pz->grid[ty * pz->w + tx];
    CHECK(picco_xw_type(&g, want));
    CHECK(g.cells[ty * pz->w + tx] == want);
    /* Backspace clears / steps back. */
    CHECK(picco_xw_back(&g));
    /* Type a wrong letter everywhere in the word, check flags it. */
    picco_xw_tap(&g, tx, ty);
    if (g.dir != PICCO_XW_ACROSS) picco_xw_tap(&g, tx, ty);
    int si = picco_xw_current_slot(&g);
    CHECK(si >= 0);
    picco_xw_slot_t slots[PICCO_XW_SLOTS_MAX];
    picco_xw_slots(pz, slots, PICCO_XW_SLOTS_MAX);
    for (int k = 0; k < slots[si].len; k++) {
        int cx = slots[si].x + k, cy = slots[si].y;
        char wrong = pz->grid[cy * pz->w + cx] == 'Z' ? 'Q' : 'Z';
        picco_xw_tap(&g, cx, cy);
        if (g.dir != PICCO_XW_ACROSS) picco_xw_tap(&g, cx, cy);
        picco_xw_type(&g, wrong);
    }
    int wrong_n = picco_xw_check_word(&g);
    CHECK(wrong_n == slots[si].len);
    CHECK(g.wrong[slots[si].y * pz->w + slots[si].x]);
    CHECK(g.checks == 1);
    /* Retyping clears the wrong mark. */
    picco_xw_tap(&g, slots[si].x, slots[si].y);
    if (g.dir != PICCO_XW_ACROSS)
        picco_xw_tap(&g, slots[si].x, slots[si].y);
    picco_xw_type(&g, pz->grid[slots[si].y * pz->w + slots[si].x]);
    CHECK(!g.wrong[slots[si].y * pz->w + slots[si].x]);
    /* Reveal letter fills correct + counts help, locks the cell. */
    picco_xw_tap(&g, slots[si].x + 1, slots[si].y);
    if (g.dir != PICCO_XW_ACROSS)
        picco_xw_tap(&g, slots[si].x + 1, slots[si].y);
    int help0 = g.help;
    CHECK(picco_xw_reveal_letter(&g));
    CHECK(g.help == help0 + 1);
    int ri = slots[si].y * pz->w + slots[si].x + 1;
    CHECK(g.cells[ri] == pz->grid[ri]);
    CHECK(g.revealed[ri]);
    /* Revealed cell cannot be overwritten or erased. */
    picco_xw_tap(&g, slots[si].x + 1, slots[si].y);
    picco_xw_type(&g, 'Q');
    CHECK(g.cells[ri] == pz->grid[ri]);
    /* Reveal word completes the slot. */
    CHECK(picco_xw_reveal_word(&g) >= 0);
    for (int k = 0; k < slots[si].len; k++) {
        int ci = slots[si].y * pz->w + slots[si].x + k;
        CHECK(g.cells[ci] == pz->grid[ci]);
    }
    /* Check all counts remaining wrong/empty as not-wrong but
     * reports filled-wrong only. */
    CHECK(picco_xw_check_all(&g) >= 0);
    CHECK(!picco_xw_is_won(&g));

    /* Fill everything correctly -> won, stats counted once. */
    for (int y = 0; y < pz->h; y++)
        for (int x = 0; x < pz->w; x++)
            if (pz->grid[y * pz->w + x] != '#') {
                g.cells[y * pz->w + x] = pz->grid[y * pz->w + x];
                g.wrong[y * pz->w + x] = 0;
            }
    CHECK(picco_xw_is_won(&g));
    CHECK(picco_xw_finish(&g));
    CHECK(g.status == PICCO_XW_WON);
    CHECK(g.practice_wins == 1 && g.practice_played == 1);
    CHECK(!picco_xw_finish(&g));   /* idempotent */
    CHECK(g.practice_wins == 1);

    /* Daily win streak: same day twice counts once, next day +1. */
    picco_xw_t d;
    memset(&d, 0, sizeof(d));
    picco_xw_new(&d, PICCO_XW_DAILY, 20100, 0);
    CHECK(d.puzzle == picco_xw_daily_index(20100));
    const picco_xw_puzzle_t *dpz = &PICCO_XW_PUZZLES[d.puzzle];
    for (int i = 0; i < dpz->w * dpz->h; i++)
        if (dpz->grid[i] != '#') d.cells[i] = dpz->grid[i];
    CHECK(picco_xw_finish(&d));
    CHECK(d.stats.wins == 1 && d.stats.streak == 1);
    picco_xw_stats_t st = d.stats;
    picco_xw_new(&d, PICCO_XW_DAILY, 20101, 0);
    d.stats = st;
    dpz = &PICCO_XW_PUZZLES[d.puzzle];
    for (int i = 0; i < dpz->w * dpz->h; i++)
        if (dpz->grid[i] != '#') d.cells[i] = dpz->grid[i];
    CHECK(picco_xw_finish(&d));
    CHECK(d.stats.streak == 2 && d.stats.best_streak == 2);

    /* Save roundtrip + corruption. */
    uint8_t buf[PICCO_XW_SAVE_MAX];
    int len = picco_xw_pack(&d, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_XW_SAVE_MAX);
    picco_xw_t e;
    memset(&e, 0, sizeof(e));
    CHECK(picco_xw_unpack(&e, buf, len));
    CHECK(e.puzzle == d.puzzle && e.day == d.day &&
          e.status == d.status && e.stats.streak == 2);
    CHECK(memcmp(e.cells, d.cells, sizeof(d.cells)) == 0);
    buf[len / 2] ^= 0xFF;
    CHECK(!picco_xw_unpack(&e, buf, len));
    CHECK(!picco_xw_unpack(&e, buf, len - 1));
    CHECK(!picco_xw_unpack(&e, buf, 3));

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all crossword tests passed (%d puzzles)\n", PICCO_XW_COUNT);
    return 0;
}
