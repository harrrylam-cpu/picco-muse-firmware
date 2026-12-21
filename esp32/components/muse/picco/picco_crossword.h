/* Crossword: daily + practice 5x5 mini crosswords, pure logic,
 * no platform deps. Host-tested in tests/test_picco_crossword.c.
 * Puzzles in picco_crossword_puzzles.h (grid + "ANSWER|clue"
 * lines in slot order). */
#ifndef PICCO_CROSSWORD_H
#define PICCO_CROSSWORD_H

#include <stdint.h>
#include <string.h>

#define PICCO_XW_MAX 7
#define PICCO_XW_SLOTS_MAX 24
#define PICCO_XW_SAVE_MAX 160

#define PICCO_XW_DAILY 0
#define PICCO_XW_PRACTICE 1
#define PICCO_XW_PLAYING 0
#define PICCO_XW_WON 1
#define PICCO_XW_ACROSS 0
#define PICCO_XW_DOWN 1

typedef struct {
    uint8_t w, h;
    const char *grid;    /* w*h chars, '#' = block */
    const char *clues;   /* "ANSWER|clue\n..." in slot order */
} picco_xw_puzzle_t;

#include "picco_crossword_puzzles.h"

typedef struct {
    int8_t x, y, len, dir, num;
} picco_xw_slot_t;

typedef struct {
    int32_t played, wins, streak, best_streak;
    int32_t last_counted_day, last_win_day;
} picco_xw_stats_t;

typedef struct {
    int8_t mode, status, dir;
    int8_t sel_x, sel_y;
    int16_t puzzle;
    int32_t day;
    int32_t elapsed_s;
    int32_t help;        /* reveals used */
    int32_t checks;      /* check presses */
    int32_t practice_wins, practice_played;
    char cells[PICCO_XW_MAX * PICCO_XW_MAX];
    uint8_t wrong[PICCO_XW_MAX * PICCO_XW_MAX];
    uint8_t revealed[PICCO_XW_MAX * PICCO_XW_MAX];
    picco_xw_stats_t stats;
} picco_xw_t;

static inline const picco_xw_puzzle_t *picco_xw_pz(const picco_xw_t *g)
{
    int i = g->puzzle;
    if (i < 0 || i >= PICCO_XW_COUNT) i = 0;
    return &PICCO_XW_PUZZLES[i];
}

static inline int picco_xw_open(const picco_xw_puzzle_t *pz, int x, int y)
{
    return x >= 0 && y >= 0 && x < pz->w && y < pz->h &&
           pz->grid[y * pz->w + x] != '#';
}

/* Run length starting at (x,y) in dir, 0 if not a start. */
static inline int picco_xw_run(const picco_xw_puzzle_t *pz, int x, int y,
                               int dir)
{
    if (!picco_xw_open(pz, x, y)) return 0;
    int px = dir == PICCO_XW_ACROSS ? x - 1 : x;
    int py = dir == PICCO_XW_ACROSS ? y : y - 1;
    if (picco_xw_open(pz, px, py)) return 0;   /* not a start */
    int len = 0;
    while (picco_xw_open(pz, dir == PICCO_XW_ACROSS ? x + len : x,
                         dir == PICCO_XW_ACROSS ? y : y + len))
        len++;
    return len >= 2 ? len : 0;
}

static inline int picco_xw_number_at(const picco_xw_puzzle_t *pz,
                                     int x, int y)
{
    if (!picco_xw_open(pz, x, y)) return 0;
    if (!picco_xw_run(pz, x, y, PICCO_XW_ACROSS) &&
        !picco_xw_run(pz, x, y, PICCO_XW_DOWN))
        return 0;
    int num = 0;
    for (int yy = 0; yy < pz->h; yy++)
        for (int xx = 0; xx < pz->w; xx++) {
            if (!picco_xw_open(pz, xx, yy)) continue;
            if (picco_xw_run(pz, xx, yy, PICCO_XW_ACROSS) ||
                picco_xw_run(pz, xx, yy, PICCO_XW_DOWN))
                num++;
            if (xx == x && yy == y) return num;
        }
    return 0;
}

/* Slots in numbering order (across before down at a shared start),
 * matching the clue lines in the puzzle data. */
static inline int picco_xw_slots(const picco_xw_puzzle_t *pz,
                                 picco_xw_slot_t *out, int max)
{
    int n = 0;
    for (int y = 0; y < pz->h; y++)
        for (int x = 0; x < pz->w; x++) {
            if (!picco_xw_open(pz, x, y)) continue;
            for (int dir = 0; dir < 2; dir++) {
                int len = picco_xw_run(pz, x, y, dir);
                if (!len) continue;
                if (n < max) {
                    out[n].x = (int8_t)x;
                    out[n].y = (int8_t)y;
                    out[n].len = (int8_t)len;
                    out[n].dir = (int8_t)dir;
                    out[n].num = (int8_t)picco_xw_number_at(pz, x, y);
                }
                n++;
            }
        }
    return n;
}

static inline int picco_xw_clue_count(const picco_xw_puzzle_t *pz)
{
    if (!pz->clues || !pz->clues[0]) return 0;
    int n = 1;
    for (const char *p = pz->clues; *p; p++)
        if (*p == '\n') n++;
    return n;
}

static inline int picco_xw_clue(const picco_xw_puzzle_t *pz, int idx,
                                char *ans, int ans_cap,
                                char *clue, int clue_cap)
{
    const char *p = pz->clues;
    for (int i = 0; i < idx; i++) {
        p = strchr(p, '\n');
        if (!p) return 0;
        p++;
    }
    const char *bar = strchr(p, '|');
    if (!bar) return 0;
    int alen = (int)(bar - p);
    if (alen >= ans_cap) alen = ans_cap - 1;
    memcpy(ans, p, (size_t)alen);
    ans[alen] = 0;
    const char *end = strchr(bar + 1, '\n');
    int clen = end ? (int)(end - (bar + 1)) : (int)strlen(bar + 1);
    if (clen >= clue_cap) clen = clue_cap - 1;
    memcpy(clue, bar + 1, (size_t)clen);
    clue[clen] = 0;
    return 1;
}

/* Slot index containing (x,y) in dir, or -1. */
static inline int picco_xw_slot_at(const picco_xw_puzzle_t *pz,
                                   int x, int y, int dir)
{
    picco_xw_slot_t slots[PICCO_XW_SLOTS_MAX];
    int n = picco_xw_slots(pz, slots, PICCO_XW_SLOTS_MAX);
    for (int i = 0; i < n && i < PICCO_XW_SLOTS_MAX; i++) {
        const picco_xw_slot_t *s = &slots[i];
        if (s->dir != dir) continue;
        if (dir == PICCO_XW_ACROSS && s->y == y &&
            x >= s->x && x < s->x + s->len)
            return i;
        if (dir == PICCO_XW_DOWN && s->x == x &&
            y >= s->y && y < s->y + s->len)
            return i;
    }
    return -1;
}

static inline int picco_xw_current_slot(const picco_xw_t *g)
{
    return picco_xw_slot_at(picco_xw_pz(g), g->sel_x, g->sel_y, g->dir);
}

static inline int picco_xw_daily_index(int32_t day)
{
    uint32_t h = (uint32_t)day * 2654435761u;
    h ^= h >> 13;
    h *= 2246822519u;
    h ^= h >> 16;
    return (int)(h % (uint32_t)PICCO_XW_COUNT);
}

static inline void picco_xw_new(picco_xw_t *g, int mode, int32_t day,
                                uint32_t seed)
{
    picco_xw_stats_t stats = g->stats;
    int32_t pw = g->practice_wins, pp = g->practice_played;
    memset(g, 0, sizeof(*g));
    g->stats = stats;
    g->practice_wins = pw;
    g->practice_played = pp;
    g->mode = (int8_t)mode;
    g->day = day;
    if (mode == PICCO_XW_DAILY) {
        g->puzzle = (int16_t)picco_xw_daily_index(day);
    } else if (seed < (uint32_t)PICCO_XW_COUNT && seed != 0xFFFFFFFFu) {
        /* Practice caller passes an explicit puzzle index when it
         * wants a specific one (tests use 0 via seed 0); the UI
         * passes a hashed seed with the high bit set. */
        g->puzzle = (int16_t)seed;
    } else {
        uint32_t h = seed * 2654435761u + 1013904223u;
        h ^= h >> 13;
        g->puzzle = (int16_t)(h % (uint32_t)PICCO_XW_COUNT);
    }
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    g->dir = PICCO_XW_ACROSS;
    for (int y = 0; y < pz->h; y++)
        for (int x = 0; x < pz->w; x++)
            if (picco_xw_open(pz, x, y)) {
                g->sel_x = (int8_t)x;
                g->sel_y = (int8_t)y;
                if (picco_xw_slot_at(pz, x, y, PICCO_XW_ACROSS) < 0)
                    g->dir = PICCO_XW_DOWN;
                return;
            }
}

/* Tap a cell: select it (keeping direction if that word exists
 * there), tap the selected cell again to toggle across/down. */
static inline void picco_xw_tap(picco_xw_t *g, int x, int y)
{
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    if (!picco_xw_open(pz, x, y)) return;
    if (x == g->sel_x && y == g->sel_y) {
        int other = g->dir == PICCO_XW_ACROSS ? PICCO_XW_DOWN
                                              : PICCO_XW_ACROSS;
        if (picco_xw_slot_at(pz, x, y, other) >= 0)
            g->dir = (int8_t)other;
        return;
    }
    g->sel_x = (int8_t)x;
    g->sel_y = (int8_t)y;
    if (picco_xw_slot_at(pz, x, y, g->dir) < 0)
        g->dir = (int8_t)(g->dir == PICCO_XW_ACROSS ? PICCO_XW_DOWN
                                                    : PICCO_XW_ACROSS);
}

static inline void picco_xw_advance(picco_xw_t *g, int step)
{
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    int si = picco_xw_current_slot(g);
    if (si < 0) return;
    picco_xw_slot_t slots[PICCO_XW_SLOTS_MAX];
    picco_xw_slots(pz, slots, PICCO_XW_SLOTS_MAX);
    const picco_xw_slot_t *s = &slots[si];
    int pos = g->dir == PICCO_XW_ACROSS ? g->sel_x - s->x
                                        : g->sel_y - s->y;
    pos += step;
    if (pos < 0) pos = 0;
    if (pos >= s->len) pos = s->len - 1;
    if (g->dir == PICCO_XW_ACROSS) g->sel_x = (int8_t)(s->x + pos);
    else g->sel_y = (int8_t)(s->y + pos);
}

static inline int picco_xw_type(picco_xw_t *g, char ch)
{
    if (g->status != PICCO_XW_PLAYING) return 0;
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch < 'A' || ch > 'Z') return 0;
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    int i = g->sel_y * pz->w + g->sel_x;
    if (g->revealed[i]) { picco_xw_advance(g, 1); return 1; }
    g->cells[i] = ch;
    g->wrong[i] = 0;
    picco_xw_advance(g, 1);
    return 1;
}

static inline int picco_xw_back(picco_xw_t *g)
{
    if (g->status != PICCO_XW_PLAYING) return 0;
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    int i = g->sel_y * pz->w + g->sel_x;
    if (g->cells[i] && !g->revealed[i]) {
        g->cells[i] = 0;
        g->wrong[i] = 0;
        return 1;
    }
    /* Step back and clear that cell (standard crossword delete). */
    int ox = g->sel_x, oy = g->sel_y;
    picco_xw_advance(g, -1);
    if (g->sel_x == ox && g->sel_y == oy) return 0;
    i = g->sel_y * pz->w + g->sel_x;
    if (!g->revealed[i]) {
        g->cells[i] = 0;
        g->wrong[i] = 0;
    }
    return 1;
}

static inline int picco_xw_check_cells(picco_xw_t *g, int slot_idx)
{
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    picco_xw_slot_t slots[PICCO_XW_SLOTS_MAX];
    int n = picco_xw_slots(pz, slots, PICCO_XW_SLOTS_MAX);
    int wrong = 0;
    for (int i = 0; i < n && i < PICCO_XW_SLOTS_MAX; i++) {
        if (slot_idx >= 0 && i != slot_idx) continue;
        const picco_xw_slot_t *s = &slots[i];
        for (int k = 0; k < s->len; k++) {
            int cx = s->dir == PICCO_XW_ACROSS ? s->x + k : s->x;
            int cy = s->dir == PICCO_XW_ACROSS ? s->y : s->y + k;
            int ci = cy * pz->w + cx;
            if (g->cells[ci] && g->cells[ci] != pz->grid[ci]) {
                if (!g->wrong[ci]) wrong++;
                g->wrong[ci] = 1;
            }
        }
    }
    return wrong;
}

static inline int picco_xw_check_word(picco_xw_t *g)
{
    if (g->status != PICCO_XW_PLAYING) return 0;
    g->checks++;
    return picco_xw_check_cells(g, picco_xw_current_slot(g));
}

static inline int picco_xw_check_all(picco_xw_t *g)
{
    if (g->status != PICCO_XW_PLAYING) return 0;
    g->checks++;
    return picco_xw_check_cells(g, -1);
}

static inline int picco_xw_reveal_letter(picco_xw_t *g)
{
    if (g->status != PICCO_XW_PLAYING) return 0;
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    int i = g->sel_y * pz->w + g->sel_x;
    if (g->revealed[i] && g->cells[i] == pz->grid[i]) return 0;
    g->cells[i] = pz->grid[i];
    g->wrong[i] = 0;
    g->revealed[i] = 1;
    g->help++;
    picco_xw_advance(g, 1);
    return 1;
}

/* Reveal the current word; returns letters newly revealed. */
static inline int picco_xw_reveal_word(picco_xw_t *g)
{
    if (g->status != PICCO_XW_PLAYING) return 0;
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    int si = picco_xw_current_slot(g);
    if (si < 0) return 0;
    picco_xw_slot_t slots[PICCO_XW_SLOTS_MAX];
    picco_xw_slots(pz, slots, PICCO_XW_SLOTS_MAX);
    const picco_xw_slot_t *s = &slots[si];
    int added = 0;
    for (int k = 0; k < s->len; k++) {
        int cx = s->dir == PICCO_XW_ACROSS ? s->x + k : s->x;
        int cy = s->dir == PICCO_XW_ACROSS ? s->y : s->y + k;
        int ci = cy * pz->w + cx;
        if (!g->revealed[ci] || g->cells[ci] != pz->grid[ci]) {
            g->cells[ci] = pz->grid[ci];
            g->wrong[ci] = 0;
            g->revealed[ci] = 1;
            added++;
        }
    }
    if (added) g->help += added;
    return added;
}

static inline int picco_xw_is_won(const picco_xw_t *g)
{
    const picco_xw_puzzle_t *pz = picco_xw_pz(g);
    for (int i = 0; i < pz->w * pz->h; i++) {
        if (pz->grid[i] == '#') continue;
        if (g->cells[i] != pz->grid[i]) return 0;
    }
    return 1;
}

/* Mark won + count stats once. Returns 1 if this call counted. */
static inline int picco_xw_finish(picco_xw_t *g)
{
    if (g->status == PICCO_XW_WON || !picco_xw_is_won(g)) return 0;
    g->status = PICCO_XW_WON;
    if (g->mode == PICCO_XW_DAILY) {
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

/* Save format: header fields + cells + bitmasks + stats, FNV-1a
 * checksum tail. Fixed layout, versioned. */
static inline void xw_put32(uint8_t *b, int *o, int32_t v)
{
    memcpy(b + *o, &v, 4);
    *o += 4;
}
static inline int32_t xw_get32(const uint8_t *b, int *o)
{
    int32_t v;
    memcpy(&v, b + *o, 4);
    *o += 4;
    return v;
}

static inline int picco_xw_pack(const picco_xw_t *g, uint8_t *buf, int cap)
{
    int need = 4 + 4 * 12 + PICCO_XW_MAX * PICCO_XW_MAX +
               2 * ((PICCO_XW_MAX * PICCO_XW_MAX + 7) / 8) + 4 * 6 + 4;
    if (cap < need) return 0;
    int o = 0;
    buf[o++] = 'X'; buf[o++] = 'W'; buf[o++] = 1; buf[o++] = 0;
    xw_put32(buf, &o, g->mode);
    xw_put32(buf, &o, g->status);
    xw_put32(buf, &o, g->puzzle);
    xw_put32(buf, &o, g->day);
    xw_put32(buf, &o, g->elapsed_s);
    xw_put32(buf, &o, g->help);
    xw_put32(buf, &o, g->checks);
    xw_put32(buf, &o, g->practice_wins);
    xw_put32(buf, &o, g->practice_played);
    xw_put32(buf, &o, g->sel_x);
    xw_put32(buf, &o, g->sel_y);
    xw_put32(buf, &o, g->dir);
    memcpy(buf + o, g->cells, PICCO_XW_MAX * PICCO_XW_MAX);
    o += PICCO_XW_MAX * PICCO_XW_MAX;
    for (int m = 0; m < 2; m++) {
        const uint8_t *src = m == 0 ? g->wrong : g->revealed;
        for (int i = 0; i < (PICCO_XW_MAX * PICCO_XW_MAX + 7) / 8; i++) {
            uint8_t v = 0;
            for (int k = 0; k < 8; k++) {
                int idx = i * 8 + k;
                if (idx < PICCO_XW_MAX * PICCO_XW_MAX && src[idx])
                    v |= (uint8_t)(1u << k);
            }
            buf[o++] = v;
        }
    }
    xw_put32(buf, &o, g->stats.played);
    xw_put32(buf, &o, g->stats.wins);
    xw_put32(buf, &o, g->stats.streak);
    xw_put32(buf, &o, g->stats.best_streak);
    xw_put32(buf, &o, g->stats.last_counted_day);
    xw_put32(buf, &o, g->stats.last_win_day);
    uint32_t h = 2166136261u;
    for (int i = 0; i < o; i++) { h ^= buf[i]; h *= 16777619u; }
    memcpy(buf + o, &h, 4);
    o += 4;
    return o;
}

static inline int picco_xw_unpack(picco_xw_t *g, const uint8_t *buf,
                                  int len)
{
    int need = 4 + 4 * 12 + PICCO_XW_MAX * PICCO_XW_MAX +
               2 * ((PICCO_XW_MAX * PICCO_XW_MAX + 7) / 8) + 4 * 6 + 4;
    if (!buf || len != need) return 0;
    if (buf[0] != 'X' || buf[1] != 'W' || buf[2] != 1) return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; i < len - 4; i++) { h ^= buf[i]; h *= 16777619u; }
    uint32_t stored;
    memcpy(&stored, buf + len - 4, 4);
    if (h != stored) return 0;
    picco_xw_t t;
    memset(&t, 0, sizeof(t));
    int o = 4;
    t.mode = (int8_t)xw_get32(buf, &o);
    t.status = (int8_t)xw_get32(buf, &o);
    t.puzzle = (int16_t)xw_get32(buf, &o);
    t.day = xw_get32(buf, &o);
    t.elapsed_s = xw_get32(buf, &o);
    t.help = xw_get32(buf, &o);
    t.checks = xw_get32(buf, &o);
    t.practice_wins = xw_get32(buf, &o);
    t.practice_played = xw_get32(buf, &o);
    t.sel_x = (int8_t)xw_get32(buf, &o);
    t.sel_y = (int8_t)xw_get32(buf, &o);
    t.dir = (int8_t)xw_get32(buf, &o);
    memcpy(t.cells, buf + o, PICCO_XW_MAX * PICCO_XW_MAX);
    o += PICCO_XW_MAX * PICCO_XW_MAX;
    for (int m = 0; m < 2; m++) {
        uint8_t *dst = m == 0 ? t.wrong : t.revealed;
        for (int i = 0; i < (PICCO_XW_MAX * PICCO_XW_MAX + 7) / 8; i++) {
            uint8_t v = buf[o++];
            for (int k = 0; k < 8; k++) {
                int idx = i * 8 + k;
                if (idx < PICCO_XW_MAX * PICCO_XW_MAX)
                    dst[idx] = (v >> k) & 1u;
            }
        }
    }
    t.stats.played = xw_get32(buf, &o);
    t.stats.wins = xw_get32(buf, &o);
    t.stats.streak = xw_get32(buf, &o);
    t.stats.best_streak = xw_get32(buf, &o);
    t.stats.last_counted_day = xw_get32(buf, &o);
    t.stats.last_win_day = xw_get32(buf, &o);
    if (t.puzzle < 0 || t.puzzle >= PICCO_XW_COUNT) return 0;
    if (t.mode < 0 || t.mode > 1 || t.status < 0 || t.status > 1)
        return 0;
    const picco_xw_puzzle_t *pz = picco_xw_pz(&t);
    if (!picco_xw_open(pz, t.sel_x, t.sel_y)) {
        t.sel_x = 0; t.sel_y = 0;
        while (t.sel_y < pz->h &&
               !picco_xw_open(pz, t.sel_x, t.sel_y)) {
            if (++t.sel_x >= pz->w) { t.sel_x = 0; t.sel_y++; }
        }
    }
    for (int i = 0; i < PICCO_XW_MAX * PICCO_XW_MAX; i++)
        if (t.cells[i] && (t.cells[i] < 'A' || t.cells[i] > 'Z'))
            t.cells[i] = 0;
    *g = t;
    return 1;
}

#endif
