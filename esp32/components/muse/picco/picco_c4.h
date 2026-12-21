/* Connect 4 vs dash: pure rules + alpha-beta AI, no platform deps.
 * Board idx = row*7+col, row 0 = bottom. Pieces: +1 first player,
 * -1 second. Human picks a side; +1 always drops first.
 * Host-tested in tests/test_picco_c4.c. */
#ifndef PICCO_C4_H
#define PICCO_C4_H

#include <stdint.h>
#include <string.h>

#define PICCO_C4_PLAYING 0
#define PICCO_C4_WON 1
#define PICCO_C4_DRAW 2
#define PICCO_C4_SAVE_MAX 160

typedef struct {
    int8_t board[42];
    int8_t win[42];               /* 1 = part of the winning four */
    int8_t side;                  /* +1 / -1 to drop */
    int8_t human;                 /* +1 first, -1 second */
    int8_t difficulty;            /* 0 easy, 1 medium, 2 hard */
    int8_t winner;                /* 0 none/draw */
    int8_t moves;
    int8_t hist_n;
    int8_t hist[42];              /* columns dropped, for undo */
    int16_t wins, losses, draws;  /* human tally, persists */
    uint32_t rng;
} picco_c4_t;

static inline void picco_c4_init(picco_c4_t *g, int human, int difficulty)
{
    int16_t w = g->wins, l = g->losses, d = g->draws;
    uint32_t rng = g->rng ? g->rng : 0x9E3779B9u;
    memset(g, 0, sizeof(*g));
    g->wins = w; g->losses = l; g->draws = d; g->rng = rng;
    g->side = 1;
    g->human = (int8_t)(human < 0 ? -1 : 1);
    g->difficulty = (int8_t)(difficulty < 0 ? 0 : difficulty > 2 ? 2
                                                                  : difficulty);
}

static inline int picco_c4_landing(const picco_c4_t *g, int col)
{
    if (col < 0 || col > 6) return -1;
    for (int r = 0; r < 6; r++)
        if (!g->board[r * 7 + col]) return r;
    return -1;
}

/* Mark/check any four for `side`; returns 1 if found. */
static inline int picco_c4_find_win(picco_c4_t *g, int side, int mark)
{
    static const int dirs[4][2] = {{1,0},{0,1},{1,1},{1,-1}};
    for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++) {
            if (g->board[r * 7 + c] != side) continue;
            for (int d = 0; d < 4; d++) {
                int dc = dirs[d][0], dr = dirs[d][1];
                int c3 = c + 3 * dc, r3 = r + 3 * dr;
                if (c3 < 0 || c3 > 6 || r3 < 0 || r3 > 5) continue;
                int ok = 1;
                for (int k = 1; k < 4; k++)
                    if (g->board[(r + k * dr) * 7 + c + k * dc] != side)
                        ok = 0;
                if (!ok) continue;
                if (mark)
                    for (int k = 0; k < 4; k++)
                        g->win[(r + k * dr) * 7 + c + k * dc] = 1;
                return 1;
            }
        }
    return 0;
}

static inline int picco_c4_status(const picco_c4_t *g)
{
    if (g->winner) return PICCO_C4_WON;
    if (g->moves >= 42) return PICCO_C4_DRAW;
    return PICCO_C4_PLAYING;
}

/* Drop for side to move. Returns landing row or -1. */
static inline int picco_c4_drop(picco_c4_t *g, int col)
{
    if (picco_c4_status(g) != PICCO_C4_PLAYING) return -1;
    int row = picco_c4_landing(g, col);
    if (row < 0) return -1;
    g->board[row * 7 + col] = g->side;
    g->hist[g->hist_n++] = (int8_t)col;
    g->moves++;
    if (picco_c4_find_win(g, g->side, 1)) g->winner = g->side;
    else g->side = (int8_t)-g->side;
    return row;
}

static inline int picco_c4_undo(picco_c4_t *g)
{
    if (!g->hist_n) return 0;
    int col = g->hist[--g->hist_n];
    for (int r = 5; r >= 0; r--) {
        int8_t p = g->board[r * 7 + col];
        if (!p) continue;
        g->board[r * 7 + col] = 0;
        g->side = p;
        g->winner = 0;
        memset(g->win, 0, sizeof(g->win));
        g->moves--;
        return 1;
    }
    return 0;
}

/* ── AI: negamax alpha-beta over column drops ─────────────────────── */
static inline int picco_c4_window_score(int mine, int theirs, int empty)
{
    if (mine == 4) return 100000;
    if (mine == 3 && empty == 1) return 120;
    if (mine == 2 && empty == 2) return 12;
    if (theirs == 3 && empty == 1) return -140;
    if (theirs == 2 && empty == 2) return -12;
    return 0;
}

static inline int picco_c4_eval(const picco_c4_t *g, int side)
{
    static const int dirs[4][2] = {{1,0},{0,1},{1,1},{1,-1}};
    int score = 0;
    for (int r = 0; r < 6; r++)           /* centre preference */
        if (g->board[r * 7 + 3] == side) score += 6;
        else if (g->board[r * 7 + 3] == -side) score -= 6;
    for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++)
            for (int d = 0; d < 4; d++) {
                int dc = dirs[d][0], dr = dirs[d][1];
                int c3 = c + 3 * dc, r3 = r + 3 * dr;
                if (c3 < 0 || c3 > 6 || r3 < 0 || r3 > 5) continue;
                int mine = 0, theirs = 0, empty = 0;
                for (int k = 0; k < 4; k++) {
                    int p = g->board[(r + k * dr) * 7 + c + k * dc];
                    if (p == side) mine++;
                    else if (p == -side) theirs++;
                    else empty++;
                }
                if (mine && theirs) continue;
                score += picco_c4_window_score(mine, theirs, empty);
            }
    return score;
}

static inline int picco_c4_search(picco_c4_t *g, int depth, int alpha,
                                  int beta, int side)
{
    static const int order[7] = {3, 2, 4, 1, 5, 0, 6};
    if (g->winner) return g->winner == side ? 100000 + depth
                                             : -100000 - depth;
    if (g->moves >= 42) return 0;
    if (depth == 0) return picco_c4_eval(g, side);
    int best = -2000000;
    for (int i = 0; i < 7; i++) {
        int col = order[i];
        if (picco_c4_landing(g, col) < 0) continue;
        int8_t save_side = g->side;
        g->side = (int8_t)side;
        picco_c4_drop(g, col);
        int s = -picco_c4_search(g, depth - 1, -beta, -alpha, -side);
        picco_c4_undo(g);
        g->side = save_side;
        if (s > best) best = s;
        if (s > alpha) alpha = s;
        if (alpha >= beta) break;
    }
    return best;
}

/* Column for side to move, or -1 if none. Easy = depth 1 + big
 * jitter (misses blocks), medium depth 4, hard depth 7. */
static inline int picco_c4_ai_col(picco_c4_t *g)
{
    static const int order[7] = {3, 2, 4, 1, 5, 0, 6};
    static const int depths[3] = {1, 4, 7};
    static const int jitter[3] = {90, 8, 0};
    if (picco_c4_status(g) != PICCO_C4_PLAYING) return -1;
    int side = g->side, depth = depths[g->difficulty];
    int best_col = -1, best = -2000000;
    for (int i = 0; i < 7; i++) {
        int col = order[i];
        if (picco_c4_landing(g, col) < 0) continue;
        picco_c4_drop(g, col);
        int s = g->winner == side ? 100000
                : -picco_c4_search(g, depth - 1, -2000000, 2000000, -side);
        picco_c4_undo(g);
        g->rng = g->rng * 1664525u + 1013904223u;
        if (jitter[g->difficulty])
            s += (int)((g->rng >> 16) %
                       (uint32_t)(2 * jitter[g->difficulty] + 1)) -
                 jitter[g->difficulty];
        if (s > best) { best = s; best_col = col; }
    }
    return best_col;
}

/* ── Save blob: magic + fields + FNV checksum ─────────────────────── */
static inline int picco_c4_pack(const picco_c4_t *g, uint8_t *out, int cap)
{
    int len = 4 + 42 + 42 + 6 + 42 + 6 + 4;
    if (cap < len) return -1;
    uint8_t *p = out;
    memcpy(p, "C4G1", 4); p += 4;
    memcpy(p, g->board, 42); p += 42;
    memcpy(p, g->win, 42); p += 42;
    *p++ = (uint8_t)g->side; *p++ = (uint8_t)g->human;
    *p++ = (uint8_t)g->difficulty; *p++ = (uint8_t)g->winner;
    *p++ = (uint8_t)g->moves; *p++ = (uint8_t)g->hist_n;
    memcpy(p, g->hist, 42); p += 42;
    int16_t tally[3] = {g->wins, g->losses, g->draws};
    memcpy(p, tally, 6); p += 6;
    uint32_t h = 2166136261u;
    for (uint8_t *q = out; q < p; q++) { h ^= *q; h *= 16777619u; }
    memcpy(p, &h, 4); p += 4;
    return (int)(p - out);
}

static inline int picco_c4_unpack(picco_c4_t *g, const uint8_t *in, int len)
{
    int want = 4 + 42 + 42 + 6 + 42 + 6 + 4;
    if (len != want || memcmp(in, "C4G1", 4) != 0) return 0;
    uint32_t h = 2166136261u, stored;
    for (int i = 0; i < len - 4; i++) { h ^= in[i]; h *= 16777619u; }
    memcpy(&stored, in + len - 4, 4);
    if (h != stored) return 0;
    picco_c4_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = in + 4;
    memcpy(t.board, p, 42); p += 42;
    memcpy(t.win, p, 42); p += 42;
    t.side = (int8_t)*p++; t.human = (int8_t)*p++;
    t.difficulty = (int8_t)*p++; t.winner = (int8_t)*p++;
    t.moves = (int8_t)*p++; t.hist_n = (int8_t)*p++;
    memcpy(t.hist, p, 42); p += 42;
    int16_t tally[3];
    memcpy(tally, p, 6);
    t.wins = tally[0]; t.losses = tally[1]; t.draws = tally[2];
    if ((t.side != 1 && t.side != -1) ||
        (t.human != 1 && t.human != -1) ||
        t.difficulty < 0 || t.difficulty > 2 ||
        t.moves < 0 || t.moves > 42 || t.hist_n != t.moves)
        return 0;
    for (int i = 0; i < 42; i++)
        if (t.board[i] < -1 || t.board[i] > 1) return 0;
    t.rng = 0x9E3779B9u ^ h;
    *g = t;
    return 1;
}

#endif
