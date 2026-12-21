/* Sudoku: daily + practice, 3 difficulties, pure logic, no
 * platform deps. Host-tested in tests/test_picco_sudoku.c.
 * Generator fills a full grid (randomized backtracking), then digs
 * holes keeping the solution unique (MRV solution counter, limit
 * 2). Bounded work: one shuffled pass + one retry pass over the
 * cells that refused; on device that is well under a second. */
#ifndef PICCO_SUDOKU_H
#define PICCO_SUDOKU_H

#include <stdint.h>
#include <string.h>

#define PICCO_SUD_SAVE_MAX 512

#define PICCO_SUD_DAILY 0
#define PICCO_SUD_PRACTICE 1
#define PICCO_SUD_PLAYING 0
#define PICCO_SUD_WON 1
#define PICCO_SUD_EASY 0
#define PICCO_SUD_MED 1
#define PICCO_SUD_HARD 2

typedef struct {
    int32_t played, wins, streak, best_streak;
    int32_t last_counted_day, last_win_day;
} picco_sud_stats_t;

typedef struct {
    int8_t mode, status, difficulty;
    int8_t notes_mode, num_first, armed;   /* armed digit 0..9 */
    int16_t sel;                           /* 0..80 */
    int32_t day;
    int32_t elapsed_s;
    int32_t mistakes, hints;
    int32_t practice_wins, practice_played;
    uint8_t given[81];
    uint8_t cells[81];
    uint8_t solution[81];
    uint16_t notes[81];                    /* bit d = pencil d */
    picco_sud_stats_t stats;
} picco_sud_t;

static inline uint32_t sud_rng(uint32_t *s)
{
    uint32_t x = *s;
    if (!x) x = 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

static inline int sud_candidates(const uint8_t grid[81], int idx)
{
    int r = idx / 9, c = idx % 9, used = 0;
    for (int k = 0; k < 9; k++) {
        used |= 1 << grid[r * 9 + k];
        used |= 1 << grid[k * 9 + c];
        used |= 1 << grid[(r / 3 * 3 + k / 3) * 9 + c / 3 * 3 + k % 3];
    }
    return ~used & 0x3FE;
}

/* Count solutions up to `limit` (MRV backtracking). */
static inline int sud_count_rec(uint8_t grid[81], int limit, int *nodes)
{
    if (limit <= 0) return 0;
    if (++*nodes > 60000) return limit;   /* give up: treat as many */
    int best = -1, best_mask = 0, best_n = 10;
    for (int i = 0; i < 81; i++) {
        if (grid[i]) continue;
        int mask = sud_candidates(grid, i);
        int n = 0;
        for (int d = 1; d <= 9; d++) if (mask & (1 << d)) n++;
        if (n == 0) return 0;
        if (n < best_n) { best_n = n; best = i; best_mask = mask; }
        if (n == 1) break;
    }
    if (best < 0) return 1;               /* full grid */
    int total = 0;
    for (int d = 1; d <= 9 && total < limit; d++) {
        if (!(best_mask & (1 << d))) continue;
        grid[best] = (uint8_t)d;
        total += sud_count_rec(grid, limit - total, nodes);
        grid[best] = 0;
    }
    return total;
}

static inline int picco_sud_count_solutions(const uint8_t puzzle[81],
                                            int limit)
{
    uint8_t grid[81];
    memcpy(grid, puzzle, 81);
    /* Contradictory givens = no solutions. */
    for (int i = 0; i < 81; i++) {
        if (!grid[i]) continue;
        uint8_t v = grid[i];
        grid[i] = 0;
        int ok = sud_candidates(grid, i) & (1 << v);
        grid[i] = v;
        if (!ok) return 0;
    }
    int nodes = 0;
    return sud_count_rec(grid, limit, &nodes);
}

static inline int sud_fill_rec(uint8_t grid[81], uint32_t *rng)
{
    int best = -1, best_mask = 0, best_n = 10;
    for (int i = 0; i < 81; i++) {
        if (grid[i]) continue;
        int mask = sud_candidates(grid, i);
        int n = 0;
        for (int d = 1; d <= 9; d++) if (mask & (1 << d)) n++;
        if (n == 0) return 0;
        if (n < best_n) { best_n = n; best = i; best_mask = mask; }
    }
    if (best < 0) return 1;
    int digits[9], nd = 0;
    for (int d = 1; d <= 9; d++)
        if (best_mask & (1 << d)) digits[nd++] = d;
    for (int i = nd - 1; i > 0; i--) {    /* shuffle */
        int j = (int)(sud_rng(rng) % (uint32_t)(i + 1));
        int tmp = digits[i]; digits[i] = digits[j]; digits[j] = tmp;
    }
    for (int i = 0; i < nd; i++) {
        grid[best] = (uint8_t)digits[i];
        if (sud_fill_rec(grid, rng)) return 1;
        grid[best] = 0;
    }
    return 0;
}

/* Start a game. Stats + practice tally carry over from *g.
 * Daily ignores `seed`: puzzle is a function of day+difficulty. */
static inline void picco_sud_new(picco_sud_t *g, int mode, int32_t day,
                                 uint32_t seed, int difficulty)
{
    picco_sud_stats_t stats = g->stats;
    int32_t pw = g->practice_wins, pp = g->practice_played;
    int8_t notes_mode = g->notes_mode, num_first = g->num_first;
    memset(g, 0, sizeof(*g));
    g->stats = stats;
    g->practice_wins = pw;
    g->practice_played = pp;
    g->notes_mode = notes_mode;
    g->num_first = num_first;
    g->mode = (int8_t)mode;
    g->day = day;
    if (difficulty < 0) difficulty = 0;
    if (difficulty > 2) difficulty = 2;
    g->difficulty = (int8_t)difficulty;

    uint32_t rng = mode == PICCO_SUD_DAILY
        ? (uint32_t)day * 2654435761u ^ (uint32_t)(difficulty + 1) * 40503u
              ^ 0x5D0C0u
        : seed ^ (uint32_t)(difficulty + 1) * 0x85EBCA6Bu;
    if (!rng) rng = 0x1234567u;

    uint8_t grid[81];
    memset(grid, 0, sizeof(grid));
    sud_fill_rec(grid, &rng);
    memcpy(g->solution, grid, 81);

    static const int target_givens[3] = {40, 32, 26};
    int order[81];
    for (int i = 0; i < 81; i++) order[i] = i;
    for (int i = 80; i > 0; i--) {
        int j = (int)(sud_rng(&rng) % (uint32_t)(i + 1));
        int tmp = order[i]; order[i] = order[j]; order[j] = tmp;
    }
    int givens = 81;
    for (int pass = 0; pass < 2 && givens > target_givens[difficulty];
         pass++) {
        for (int k = 0; k < 81 && givens > target_givens[difficulty];
             k++) {
            int i = order[k];
            if (!grid[i]) continue;
            uint8_t keep = grid[i];
            grid[i] = 0;
            if (picco_sud_count_solutions(grid, 2) == 1) {
                givens--;
            } else {
                grid[i] = keep;
            }
        }
    }
    for (int i = 0; i < 81; i++) {
        g->given[i] = grid[i] != 0;
        g->cells[i] = grid[i];
    }
    g->sel = 0;
    while (g->sel < 80 && g->given[g->sel]) g->sel++;
}

static inline int picco_sud_is_won(const picco_sud_t *g)
{
    return memcmp(g->cells, g->solution, 81) == 0;
}

static inline int picco_sud_finish(picco_sud_t *g)
{
    if (g->status == PICCO_SUD_WON || !picco_sud_is_won(g)) return 0;
    g->status = PICCO_SUD_WON;
    if (g->mode == PICCO_SUD_DAILY) {
        if (g->stats.last_counted_day != g->day) {
            g->stats.last_counted_day = g->day;
            g->stats.played++;
            g->stats.wins++;
            g->stats.streak =
                g->stats.last_win_day == g->day - 1
                    ? g->stats.streak + 1 : 1;
            if (g->stats.streak > g->stats.best_streak)
                g->stats.best_streak = g->stats.streak;
            g->stats.last_win_day = g->day;
        }
    } else {
        g->practice_played++;
        g->practice_wins++;
    }
    return 1;
}

/* Place digit d at idx (not given). Returns 1 if anything changed. */
static inline int sud_place(picco_sud_t *g, int idx, int d)
{
    if (g->given[idx] || g->status != PICCO_SUD_PLAYING) return 0;
    if (g->notes_mode) {
        if (g->cells[idx]) return 0;
        g->notes[idx] ^= (uint16_t)(1u << d);
        return 1;
    }
    if (g->cells[idx] == d) return 0;
    g->cells[idx] = (uint8_t)d;
    g->notes[idx] = 0;
    if (d != g->solution[idx]) g->mistakes++;
    /* Pencil marks of d in peers are now impossible. */
    int r = idx / 9, c = idx % 9;
    for (int k = 0; k < 9; k++) {
        g->notes[r * 9 + k] &= (uint16_t)~(1u << d);
        g->notes[k * 9 + c] &= (uint16_t)~(1u << d);
        g->notes[(r / 3 * 3 + k / 3) * 9 + c / 3 * 3 + k % 3] &=
            (uint16_t)~(1u << d);
    }
    return 1;
}

static inline void picco_sud_tap_cell(picco_sud_t *g, int x, int y)
{
    if (x < 0 || x > 8 || y < 0 || y > 8) return;
    int idx = y * 9 + x;
    g->sel = (int16_t)idx;
    if (g->num_first && g->armed)
        sud_place(g, idx, g->armed);
}

/* Digit pad tap. Cell-first: place at selection. Number-first:
 * arm/disarm the digit (cells then place it). Returns changed. */
static inline int picco_sud_tap_digit(picco_sud_t *g, int d)
{
    if (d < 1 || d > 9 || g->status != PICCO_SUD_PLAYING) return 0;
    if (g->num_first) {
        g->armed = g->armed == d ? 0 : (int8_t)d;
        return 1;
    }
    return sud_place(g, g->sel, d);
}

static inline int picco_sud_erase(picco_sud_t *g)
{
    int idx = g->sel;
    if (g->given[idx] || g->status != PICCO_SUD_PLAYING) return 0;
    if (!g->cells[idx] && !g->notes[idx]) return 0;
    g->cells[idx] = 0;
    g->notes[idx] = 0;
    return 1;
}

/* Reveal the selected cell (counts as a hint). */
static inline int picco_sud_hint(picco_sud_t *g)
{
    int idx = g->sel;
    if (g->given[idx] || g->status != PICCO_SUD_PLAYING) return 0;
    if (g->cells[idx] == g->solution[idx]) return 0;
    int8_t was_notes = g->notes_mode;
    g->notes_mode = 0;
    /* sud_place counts a mistake for a wrong digit; a hint is the
     * solution, so it never does. */
    int changed = sud_place(g, idx, g->solution[idx]);
    g->notes_mode = was_notes;
    if (changed) g->hints++;
    return changed;
}

/* conf[i] = 1 when cells[i] duplicates a peer. */
static inline void picco_sud_conflicts(const picco_sud_t *g,
                                       uint8_t conf[81])
{
    memset(conf, 0, 81);
    for (int i = 0; i < 81; i++) {
        int d = g->cells[i];
        if (!d) continue;
        int r = i / 9, c = i % 9;
        for (int k = 0; k < 9; k++) {
            int peers[3] = {r * 9 + k, k * 9 + c,
                            (r / 3 * 3 + k / 3) * 9 + c / 3 * 3 + k % 3};
            for (int p = 0; p < 3; p++)
                if (peers[p] != i && g->cells[peers[p]] == d) {
                    conf[i] = 1;
                    conf[peers[p]] = 1;
                }
        }
    }
}

/* rem[d] = copies of d still to place (9 - placed). */
static inline void picco_sud_remaining(const picco_sud_t *g, int rem[10])
{
    for (int d = 0; d < 10; d++) rem[d] = 9;
    for (int i = 0; i < 81; i++)
        if (g->cells[i] >= 1 && g->cells[i] <= 9) rem[g->cells[i]]--;
}

/* ─── save pack/unpack (FNV checksum, validated) ─────────────────── */
static inline void sud_put32(uint8_t *buf, int *o, int32_t v)
{
    memcpy(buf + *o, &v, 4);
    *o += 4;
}
static inline int32_t sud_get32(const uint8_t *buf, int *o)
{
    int32_t v;
    memcpy(&v, buf + *o, 4);
    *o += 4;
    return v;
}

static inline int picco_sud_pack(const picco_sud_t *g, uint8_t *buf,
                                 int cap)
{
    int need = 4 + 4 * 14 + 81 * 3 + 81 * 2 + 4 * 6 + 4;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'S'; buf[o++] = 'U'; buf[o++] = 1; buf[o++] = 0;
    sud_put32(buf, &o, g->mode);
    sud_put32(buf, &o, g->status);
    sud_put32(buf, &o, g->difficulty);
    sud_put32(buf, &o, g->day);
    sud_put32(buf, &o, g->elapsed_s);
    sud_put32(buf, &o, g->mistakes);
    sud_put32(buf, &o, g->hints);
    sud_put32(buf, &o, g->practice_wins);
    sud_put32(buf, &o, g->practice_played);
    sud_put32(buf, &o, g->sel);
    sud_put32(buf, &o, g->notes_mode);
    sud_put32(buf, &o, g->num_first);
    sud_put32(buf, &o, g->armed);
    sud_put32(buf, &o, 0);
    memcpy(buf + o, g->given, 81); o += 81;
    memcpy(buf + o, g->cells, 81); o += 81;
    memcpy(buf + o, g->solution, 81); o += 81;
    memcpy(buf + o, g->notes, 81 * 2); o += 81 * 2;
    sud_put32(buf, &o, g->stats.played);
    sud_put32(buf, &o, g->stats.wins);
    sud_put32(buf, &o, g->stats.streak);
    sud_put32(buf, &o, g->stats.best_streak);
    sud_put32(buf, &o, g->stats.last_counted_day);
    sud_put32(buf, &o, g->stats.last_win_day);
    uint32_t h = 2166136261u;
    for (int i = 0; i < o; i++) { h ^= buf[i]; h *= 16777619u; }
    memcpy(buf + o, &h, 4);
    o += 4;
    return o;
}

static inline int picco_sud_unpack(picco_sud_t *g, const uint8_t *buf,
                                   int len)
{
    int need = 4 + 4 * 14 + 81 * 3 + 81 * 2 + 4 * 6 + 4;
    if (len != need) return 0;
    if (buf[0] != 'S' || buf[1] != 'U' || buf[2] != 1) return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; i < len - 4; i++) { h ^= buf[i]; h *= 16777619u; }
    uint32_t stored;
    memcpy(&stored, buf + len - 4, 4);
    if (h != stored) return 0;
    picco_sud_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    int o = 4;
    tmp.mode = (int8_t)sud_get32(buf, &o);
    tmp.status = (int8_t)sud_get32(buf, &o);
    tmp.difficulty = (int8_t)sud_get32(buf, &o);
    tmp.day = sud_get32(buf, &o);
    tmp.elapsed_s = sud_get32(buf, &o);
    tmp.mistakes = sud_get32(buf, &o);
    tmp.hints = sud_get32(buf, &o);
    tmp.practice_wins = sud_get32(buf, &o);
    tmp.practice_played = sud_get32(buf, &o);
    tmp.sel = (int16_t)sud_get32(buf, &o);
    tmp.notes_mode = (int8_t)sud_get32(buf, &o);
    tmp.num_first = (int8_t)sud_get32(buf, &o);
    tmp.armed = (int8_t)sud_get32(buf, &o);
    (void)sud_get32(buf, &o);
    memcpy(tmp.given, buf + o, 81); o += 81;
    memcpy(tmp.cells, buf + o, 81); o += 81;
    memcpy(tmp.solution, buf + o, 81); o += 81;
    memcpy(tmp.notes, buf + o, 81 * 2); o += 81 * 2;
    tmp.stats.played = sud_get32(buf, &o);
    tmp.stats.wins = sud_get32(buf, &o);
    tmp.stats.streak = sud_get32(buf, &o);
    tmp.stats.best_streak = sud_get32(buf, &o);
    tmp.stats.last_counted_day = sud_get32(buf, &o);
    tmp.stats.last_win_day = sud_get32(buf, &o);
    if (tmp.mode < 0 || tmp.mode > 1 || tmp.status < 0 ||
        tmp.status > 1 || tmp.difficulty < 0 || tmp.difficulty > 2 ||
        tmp.sel < 0 || tmp.sel > 80 || tmp.armed < 0 || tmp.armed > 9 ||
        tmp.elapsed_s < 0 || tmp.mistakes < 0 || tmp.hints < 0)
        return 0;
    for (int i = 0; i < 81; i++) {
        if (tmp.solution[i] < 1 || tmp.solution[i] > 9) return 0;
        if (tmp.cells[i] > 9 || tmp.given[i] > 1) return 0;
        if (tmp.given[i] && tmp.cells[i] != tmp.solution[i]) return 0;
        if (tmp.notes[i] & ~0x3FEu) return 0;
    }
    *g = tmp;
    return 1;
}

#endif /* PICCO_SUDOKU_H */
