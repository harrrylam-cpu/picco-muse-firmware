/* Host tests for picco_sudoku.h: generator (valid + unique
 * solution at every difficulty), conflict detection, notes,
 * mistakes, hint, win/stats, daily seed, save roundtrip. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../picco_sudoku.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int valid_solution(const uint8_t s[81])
{
    for (int i = 0; i < 9; i++) {
        int rm = 0, cm = 0, bm = 0;
        for (int k = 0; k < 9; k++) {
            int r = s[i * 9 + k], c = s[k * 9 + i];
            int b = s[(i / 3 * 3 + k / 3) * 9 + i % 3 * 3 + k % 3];
            if (r < 1 || r > 9 || c < 1 || c > 9 || b < 1 || b > 9)
                return 0;
            rm |= 1 << r; cm |= 1 << c; bm |= 1 << b;
        }
        if (rm != 0x3FE || cm != 0x3FE || bm != 0x3FE) return 0;
    }
    return 1;
}

int main(void)
{
    /* Generator: unique solution, givens in range, fast enough. */
    static const int lo[3] = {36, 28, 22}, hi[3] = {46, 38, 34};
    for (int diff = 0; diff < 3; diff++) {
        for (int seed = 1; seed <= 6; seed++) {
            picco_sud_t g;
            memset(&g, 0, sizeof(g));
            clock_t t0 = clock();
            picco_sud_new(&g, PICCO_SUD_PRACTICE, 20000,
                          (uint32_t)(seed * 7919 + diff * 104729), diff);
            double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC;
            CHECK(ms < 3000.0);
            CHECK(valid_solution(g.solution));
            int givens = 0;
            uint8_t puzzle[81];
            for (int i = 0; i < 81; i++) {
                puzzle[i] = g.given[i] ? g.cells[i] : 0;
                if (g.given[i]) {
                    givens++;
                    CHECK(g.cells[i] == g.solution[i]);
                } else {
                    CHECK(g.cells[i] == 0);
                }
            }
            CHECK(givens >= lo[diff] && givens <= hi[diff]);
            CHECK(picco_sud_count_solutions(puzzle, 2) == 1);
            CHECK(g.difficulty == diff && g.status == PICCO_SUD_PLAYING);
        }
    }

    /* Daily seed: same day+difficulty = same puzzle, next day differs. */
    picco_sud_t a, b, c;
    memset(&a, 0, sizeof(a)); memset(&b, 0, sizeof(b));
    memset(&c, 0, sizeof(c));
    picco_sud_new(&a, PICCO_SUD_DAILY, 20454, 0, PICCO_SUD_MED);
    picco_sud_new(&b, PICCO_SUD_DAILY, 20454, 999, PICCO_SUD_MED);
    picco_sud_new(&c, PICCO_SUD_DAILY, 20455, 0, PICCO_SUD_MED);
    CHECK(memcmp(a.solution, b.solution, 81) == 0);
    CHECK(memcmp(a.given, b.given, 81) == 0);
    CHECK(memcmp(a.solution, c.solution, 81) != 0);

    /* Play: select empty cell, wrong digit = mistake + conflict-free,
     * notes toggle, erase, given cells are locked. */
    picco_sud_t g;
    memset(&g, 0, sizeof(g));
    picco_sud_new(&g, PICCO_SUD_PRACTICE, 20000, 424242, PICCO_SUD_EASY);
    int empty = -1, given = -1;
    for (int i = 0; i < 81; i++) {
        if (!g.given[i] && empty < 0) empty = i;
        if (g.given[i] && given < 0) given = i;
    }
    CHECK(empty >= 0 && given >= 0);
    int wrong = g.solution[empty] % 9 + 1;
    picco_sud_tap_cell(&g, empty % 9, empty / 9);
    CHECK(g.sel == empty);
    CHECK(picco_sud_tap_digit(&g, wrong) == 1);
    CHECK(g.cells[empty] == wrong && g.mistakes == 1);
    CHECK(picco_sud_tap_digit(&g, wrong) == 0);   /* no double count */
    CHECK(g.mistakes == 1);
    CHECK(picco_sud_erase(&g) == 1 && g.cells[empty] == 0);
    /* Notes mode: pencil marks toggle, no mistake. */
    g.notes_mode = 1;
    CHECK(picco_sud_tap_digit(&g, 3) == 1);
    CHECK(g.notes[empty] == (1u << 3) && g.cells[empty] == 0);
    CHECK(picco_sud_tap_digit(&g, 5) == 1);
    CHECK(g.notes[empty] == ((1u << 3) | (1u << 5)));
    CHECK(picco_sud_tap_digit(&g, 3) == 1);
    CHECK(g.notes[empty] == (1u << 5));
    CHECK(g.mistakes == 1);
    g.notes_mode = 0;
    /* Correct placement clears own notes + peer notes of that digit. */
    int peer = -1;
    for (int k = 0; k < 9; k++) {
        int i = (empty / 9) * 9 + k;
        if (i != empty && !g.given[i] && !g.cells[i]) { peer = i; break; }
    }
    if (peer >= 0) g.notes[peer] |= (uint16_t)(1u << g.solution[empty]);
    CHECK(picco_sud_tap_digit(&g, g.solution[empty]) == 1);
    CHECK(g.cells[empty] == g.solution[empty] && g.notes[empty] == 0);
    if (peer >= 0)
        CHECK(!(g.notes[peer] & (1u << g.solution[empty])));
    /* Given cell locked against digit + erase. */
    picco_sud_tap_cell(&g, given % 9, given / 9);
    CHECK(picco_sud_tap_digit(&g, wrong) == 0);
    CHECK(picco_sud_erase(&g) == 0);
    CHECK(g.cells[given] == g.solution[given]);

    /* Conflict detection: duplicate in row flags both cells. */
    picco_sud_t h;
    memset(&h, 0, sizeof(h));
    picco_sud_new(&h, PICCO_SUD_PRACTICE, 20000, 777, PICCO_SUD_EASY);
    int e1 = -1, e2 = -1;
    for (int i = 0; i < 81 && e2 < 0; i++) {
        if (h.given[i]) continue;
        if (e1 < 0) e1 = i;
        else if (i / 9 == e1 / 9) e2 = i;
    }
    if (e1 >= 0 && e2 >= 0) {
        h.cells[e1] = 4; h.cells[e2] = 4;
        uint8_t conf[81];
        picco_sud_conflicts(&h, conf);
        CHECK(conf[e1] && conf[e2]);
        h.cells[e2] = 0;
        picco_sud_conflicts(&h, conf);
        /* e1 may still clash with a given 4; only check e2 clear. */
        CHECK(!conf[e2]);
    }

    /* Number-first mode: arm digit, tap cells to place; re-tap digit
     * disarms. */
    picco_sud_t n;
    memset(&n, 0, sizeof(n));
    picco_sud_new(&n, PICCO_SUD_PRACTICE, 20000, 31337, PICCO_SUD_EASY);
    n.num_first = 1;
    int ne = -1;
    for (int i = 0; i < 81; i++) if (!n.given[i]) { ne = i; break; }
    CHECK(picco_sud_tap_digit(&n, n.solution[ne]) == 1);
    CHECK(n.armed == n.solution[ne]);
    picco_sud_tap_cell(&n, ne % 9, ne / 9);
    CHECK(n.cells[ne] == n.solution[ne]);
    CHECK(picco_sud_tap_digit(&n, n.armed) == 1);
    CHECK(n.armed == 0);

    /* Hint fills the selected empty cell correctly and counts. */
    picco_sud_t t;
    memset(&t, 0, sizeof(t));
    picco_sud_new(&t, PICCO_SUD_PRACTICE, 20000, 5150, PICCO_SUD_MED);
    int te = -1;
    for (int i = 0; i < 81; i++) if (!t.given[i]) { te = i; break; }
    picco_sud_tap_cell(&t, te % 9, te / 9);
    CHECK(picco_sud_hint(&t) == 1);
    CHECK(t.cells[te] == t.solution[te] && t.hints == 1);
    CHECK(picco_sud_hint(&t) == 0);   /* already correct */

    /* Remaining counts: 9 minus placed per digit. */
    int rem[10];
    picco_sud_remaining(&t, rem);
    int total = 0;
    for (int d = 1; d <= 9; d++) { CHECK(rem[d] >= 0 && rem[d] <= 9); total += rem[d]; }
    int filled = 0;
    for (int i = 0; i < 81; i++) if (t.cells[i]) filled++;
    CHECK(total == 81 - filled);

    /* Win + daily streak stats, counted once. */
    picco_sud_t w;
    memset(&w, 0, sizeof(w));
    picco_sud_new(&w, PICCO_SUD_DAILY, 20454, 0, PICCO_SUD_EASY);
    CHECK(!picco_sud_is_won(&w));
    memcpy(w.cells, w.solution, 81);
    CHECK(picco_sud_is_won(&w));
    CHECK(picco_sud_finish(&w) == 1);
    CHECK(w.status == PICCO_SUD_WON);
    CHECK(w.stats.wins == 1 && w.stats.streak == 1);
    CHECK(picco_sud_finish(&w) == 0);
    CHECK(w.stats.wins == 1);
    /* Next day win extends streak (stats carried into new game). */
    picco_sud_new(&w, PICCO_SUD_DAILY, 20455, 0, PICCO_SUD_EASY);
    CHECK(w.stats.wins == 1 && w.stats.streak == 1);
    memcpy(w.cells, w.solution, 81);
    CHECK(picco_sud_finish(&w) == 1);
    CHECK(w.stats.streak == 2 && w.stats.best_streak == 2);

    /* Save roundtrip + corruption rejection. */
    picco_sud_t s;
    memset(&s, 0, sizeof(s));
    picco_sud_new(&s, PICCO_SUD_PRACTICE, 20001, 60606, PICCO_SUD_HARD);
    s.elapsed_s = 321; s.mistakes = 2; s.hints = 1;
    int se = -1;
    for (int i = 0; i < 81; i++) if (!s.given[i]) { se = i; break; }
    picco_sud_tap_cell(&s, se % 9, se / 9);
    s.notes_mode = 1;
    picco_sud_tap_digit(&s, 7);
    s.notes_mode = 0;
    uint8_t buf[PICCO_SUD_SAVE_MAX];
    int len = picco_sud_pack(&s, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_SUD_SAVE_MAX);
    picco_sud_t back;
    memset(&back, 0, sizeof(back));
    CHECK(picco_sud_unpack(&back, buf, len) == 1);
    CHECK(back.mode == s.mode && back.difficulty == s.difficulty);
    CHECK(back.day == s.day && back.elapsed_s == 321);
    CHECK(back.mistakes == 2 && back.hints == 1 && back.sel == se);
    CHECK(memcmp(back.cells, s.cells, 81) == 0);
    CHECK(memcmp(back.solution, s.solution, 81) == 0);
    CHECK(memcmp(back.given, s.given, 81) == 0);
    CHECK(memcmp(back.notes, s.notes, sizeof(s.notes)) == 0);
    buf[20] ^= 0xFF;
    CHECK(picco_sud_unpack(&back, buf, len) == 0);
    CHECK(picco_sud_unpack(&back, buf, len - 1) == 0);
    CHECK(picco_sud_pack(&s, buf, 10) == 0);

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all sudoku tests passed\n");
    return 0;
}
