/* Reversi vs dash: pure rules + positional minimax AI, no platform
 * deps. Board idx = row*8+col, row 0 = top. Discs: +1 black (first),
 * -1 white. Human picks a side; black always moves first. A move
 * must bracket opponent discs in at least one of 8 directions; all
 * bracketed discs flip. No legal move = pass; neither side can move
 * (or a colour is wiped out) = game over, most discs wins.
 * Host-tested in tests/test_picco_reversi.c. */
#ifndef PICCO_REVERSI_H
#define PICCO_REVERSI_H

#include <stdint.h>
#include <string.h>

#define PICCO_REV_PLAYING 0
#define PICCO_REV_OVER 1
#define PICCO_REV_SAVE_MAX 220

typedef struct {
    int8_t board[64];
    int8_t side;                  /* +1 / -1 to move */
    int8_t human;                 /* +1 black, -1 white */
    int8_t difficulty;            /* 0 easy, 1 medium, 2 hard */
    int8_t last;                  /* last placed idx, -1 none */
    int8_t passed;                /* side that just passed, 0 none */
    int8_t moves;
    int8_t hist_n;
    int8_t hist[60];              /* placed idx, -1 = pass (undo) */
    int16_t wins, losses, draws;  /* human tally, persists */
    uint32_t rng;
    int32_t nodes;                /* AI search budget, not saved */
} picco_rev_t;

static inline void picco_rev_init(picco_rev_t *g, int human, int difficulty)
{
    int16_t w = g->wins, l = g->losses, d = g->draws;
    uint32_t rng = g->rng ? g->rng : 0x9E3779B9u;
    memset(g, 0, sizeof(*g));
    g->wins = w; g->losses = l; g->draws = d; g->rng = rng;
    g->board[3 * 8 + 3] = -1; g->board[4 * 8 + 4] = -1;
    g->board[3 * 8 + 4] = 1;  g->board[4 * 8 + 3] = 1;
    g->side = 1;
    g->last = -1;
    g->human = (int8_t)(human < 0 ? -1 : 1);
    g->difficulty = (int8_t)(difficulty < 0 ? 0 : difficulty > 2 ? 2
                                                                  : difficulty);
}

static inline int picco_rev_count(const picco_rev_t *g, int side)
{
    int n = 0;
    for (int i = 0; i < 64; i++) if (g->board[i] == side) n++;
    return n;
}

/* Discs `side` would flip by placing at idx; fills flips[] if given.
 * 0 = illegal (occupied, off-board, or no bracket). */
static inline int picco_rev_flips(const picco_rev_t *g, int side, int idx,
                                  int *flips)
{
    static const int dirs[8][2] = {{1,0},{-1,0},{0,1},{0,-1},
                                   {1,1},{1,-1},{-1,1},{-1,-1}};
    if (idx < 0 || idx > 63 || g->board[idx]) return 0;
    int c = idx % 8, r = idx / 8, total = 0;
    for (int d = 0; d < 8; d++) {
        int run[7], n = 0;
        int cc = c + dirs[d][0], rr = r + dirs[d][1];
        while (cc >= 0 && cc < 8 && rr >= 0 && rr < 8 &&
               g->board[rr * 8 + cc] == -side) {
            run[n++] = rr * 8 + cc;
            cc += dirs[d][0]; rr += dirs[d][1];
        }
        if (n && cc >= 0 && cc < 8 && rr >= 0 && rr < 8 &&
            g->board[rr * 8 + cc] == side) {
            if (flips) for (int k = 0; k < n; k++) flips[total + k] = run[k];
            total += n;
        }
    }
    return total;
}

/* Legal move idx list for side; returns count. */
static inline int picco_rev_legal(const picco_rev_t *g, int side, int *out)
{
    int n = 0;
    for (int i = 0; i < 64; i++)
        if (picco_rev_flips(g, side, i, NULL)) {
            if (out) out[n] = i;
            n++;
        }
    return n;
}

static inline int picco_rev_status(const picco_rev_t *g)
{
    if (!picco_rev_count(g, 1) || !picco_rev_count(g, -1))
        return PICCO_REV_OVER;
    if (!picco_rev_legal(g, 1, NULL) && !picco_rev_legal(g, -1, NULL))
        return PICCO_REV_OVER;
    return PICCO_REV_PLAYING;
}

/* +1 / -1 winner by disc count, 0 draw. Only meaningful when over. */
static inline int picco_rev_winner(const picco_rev_t *g)
{
    int b = picco_rev_count(g, 1), w = picco_rev_count(g, -1);
    return b > w ? 1 : w > b ? -1 : 0;
}

/* If side to move has no legal move (but the game isn't over), pass:
 * record it for undo and hand the turn back. Returns 1 if passed. */
static inline int picco_rev_maybe_pass(picco_rev_t *g)
{
    if (picco_rev_status(g) != PICCO_REV_PLAYING) return 0;
    if (picco_rev_legal(g, g->side, NULL)) return 0;
    if (g->hist_n < 60) g->hist[g->hist_n++] = -1;
    g->passed = g->side;
    g->side = (int8_t)-g->side;
    return 1;
}

/* Place for side to move. Returns discs flipped, or -1 illegal. */
static inline int picco_rev_place(picco_rev_t *g, int idx)
{
    if (picco_rev_status(g) != PICCO_REV_PLAYING) return -1;
    int flips[48];
    int n = picco_rev_flips(g, g->side, idx, flips);
    if (!n) return -1;
    g->board[idx] = g->side;
    for (int k = 0; k < n; k++) g->board[flips[k]] = g->side;
    if (g->hist_n < 60) g->hist[g->hist_n++] = (int8_t)idx;
    g->moves++;
    g->last = (int8_t)idx;
    g->passed = 0;
    g->side = (int8_t)-g->side;
    return n;
}

/* Undo one ply (placement or pass). Flipped discs are recomputed by
 * replaying history from the initial position: exact, no snapshots. */
static inline int picco_rev_undo(picco_rev_t *g)
{
    if (!g->hist_n) return 0;
    int8_t hist[60];
    int n = g->hist_n - 1;
    memcpy(hist, g->hist, sizeof(hist));
    int16_t w = g->wins, l = g->losses, d = g->draws;
    uint32_t rng = g->rng;
    int human = g->human, diff = g->difficulty;
    picco_rev_init(g, human, diff);
    g->wins = w; g->losses = l; g->draws = d; g->rng = rng;
    for (int i = 0; i < n; i++) {
        if (hist[i] < 0) picco_rev_maybe_pass(g);
        else picco_rev_place(g, hist[i]);
    }
    return 1;
}

/* ── AI: negamax alpha-beta, positional weights + mobility ────────── */
static const int8_t picco_rev_weight[64] = {
    120,-20, 20,  5,  5, 20,-20,120,
    -20,-40, -5, -5, -5, -5,-40,-20,
     20, -5, 15,  3,  3, 15, -5, 20,
      5, -5,  3,  3,  3,  3, -5,  5,
      5, -5,  3,  3,  3,  3, -5,  5,
     20, -5, 15,  3,  3, 15, -5, 20,
    -20,-40, -5, -5, -5, -5,-40,-20,
    120,-20, 20,  5,  5, 20,-20,120,
};

static inline int picco_rev_eval(const picco_rev_t *g, int side)
{
    int score = 0, discs = 0;
    for (int i = 0; i < 64; i++) {
        if (g->board[i] == side) { score += picco_rev_weight[i]; discs++; }
        else if (g->board[i] == -side) { score -= picco_rev_weight[i]; discs--; }
    }
    int my_mob = picco_rev_legal(g, side, NULL);
    int op_mob = picco_rev_legal(g, -side, NULL);
    score += 6 * (my_mob - op_mob);
    /* Disc count only matters late; early it misleads. */
    int filled = picco_rev_count(g, 1) + picco_rev_count(g, -1);
    if (filled > 48) score += 4 * discs;
    return score;
}

static inline int picco_rev_search(picco_rev_t *g, int depth, int alpha,
                                   int beta, int side)
{
    if (++g->nodes > 40000) return picco_rev_eval(g, side);
    if (picco_rev_status(g) == PICCO_REV_OVER) {
        int diff = picco_rev_count(g, side) - picco_rev_count(g, -side);
        return diff > 0 ? 100000 + diff : diff < 0 ? -100000 + diff : 0;
    }
    if (depth == 0) return picco_rev_eval(g, side);
    int moves[64];
    int n = picco_rev_legal(g, side, moves);
    if (!n)  /* pass */
        return -picco_rev_search(g, depth - 1, -beta, -alpha, -side);
    /* Corners/edges first for better pruning. */
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            if (picco_rev_weight[moves[j]] > picco_rev_weight[moves[i]]) {
                int t = moves[i]; moves[i] = moves[j]; moves[j] = t;
            }
    int best = -2000000;
    for (int i = 0; i < n; i++) {
        picco_rev_t save = *g;
        g->side = (int8_t)side;
        picco_rev_place(g, moves[i]);
        int s = -picco_rev_search(g, depth - 1, -beta, -alpha, -side);
        int32_t nodes = g->nodes;
        *g = save;
        g->nodes = nodes;
        if (s > best) best = s;
        if (s > alpha) alpha = s;
        if (alpha >= beta) break;
    }
    return best;
}

/* Move idx for side to move, or -1 if none. Easy = depth 1 + big
 * jitter, medium depth 3, hard depth 5 (endgame solved deeper). */
static inline int picco_rev_ai_move(picco_rev_t *g)
{
    static const int depths[3] = {1, 3, 5};
    static const int jitter[3] = {70, 10, 0};
    if (picco_rev_status(g) != PICCO_REV_PLAYING) return -1;
    int moves[64];
    int n = picco_rev_legal(g, g->side, moves);
    if (!n) return -1;
    int side = g->side, depth = depths[g->difficulty];
    int empties = 64 - picco_rev_count(g, 1) - picco_rev_count(g, -1);
    if (g->difficulty == 2 && empties <= 10) depth = empties;
    if (g->difficulty == 1 && empties <= 7) depth = empties;
    g->nodes = 0;
    int best_idx = -1, best = -2000000;
    for (int i = 0; i < n; i++) {
        picco_rev_t save = *g;
        picco_rev_place(g, moves[i]);
        int s = -picco_rev_search(g, depth - 1, -2000000, 2000000, -side);
        int32_t nodes = g->nodes;
        *g = save;
        g->nodes = nodes;
        g->rng = g->rng * 1664525u + 1013904223u;
        if (jitter[g->difficulty])
            s += (int)((g->rng >> 16) %
                       (uint32_t)(2 * jitter[g->difficulty] + 1)) -
                 jitter[g->difficulty];
        if (s > best) { best = s; best_idx = moves[i]; }
    }
    return best_idx;
}

/* ── Save blob: magic + fields + FNV checksum ─────────────────────── */
static inline int picco_rev_pack(const picco_rev_t *g, uint8_t *out, int cap)
{
    int len = 4 + 64 + 7 + 60 + 6 + 4;
    if (cap < len) return -1;
    uint8_t *p = out;
    memcpy(p, "REV1", 4); p += 4;
    memcpy(p, g->board, 64); p += 64;
    *p++ = (uint8_t)g->side; *p++ = (uint8_t)g->human;
    *p++ = (uint8_t)g->difficulty; *p++ = (uint8_t)g->last;
    *p++ = (uint8_t)g->passed; *p++ = (uint8_t)g->moves;
    *p++ = (uint8_t)g->hist_n;
    memcpy(p, g->hist, 60); p += 60;
    int16_t tally[3] = {g->wins, g->losses, g->draws};
    memcpy(p, tally, 6); p += 6;
    uint32_t h = 2166136261u;
    for (uint8_t *q = out; q < p; q++) { h ^= *q; h *= 16777619u; }
    memcpy(p, &h, 4); p += 4;
    return (int)(p - out);
}

static inline int picco_rev_unpack(picco_rev_t *g, const uint8_t *in, int len)
{
    int want = 4 + 64 + 7 + 60 + 6 + 4;
    if (len != want || memcmp(in, "REV1", 4) != 0) return 0;
    uint32_t h = 2166136261u, stored;
    for (int i = 0; i < len - 4; i++) { h ^= in[i]; h *= 16777619u; }
    memcpy(&stored, in + len - 4, 4);
    if (h != stored) return 0;
    picco_rev_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = in + 4;
    memcpy(t.board, p, 64); p += 64;
    t.side = (int8_t)*p++; t.human = (int8_t)*p++;
    t.difficulty = (int8_t)*p++; t.last = (int8_t)*p++;
    t.passed = (int8_t)*p++; t.moves = (int8_t)*p++;
    t.hist_n = (int8_t)*p++;
    memcpy(t.hist, p, 60); p += 60;
    int16_t tally[3];
    memcpy(tally, p, 6);
    t.wins = tally[0]; t.losses = tally[1]; t.draws = tally[2];
    if ((t.side != 1 && t.side != -1) ||
        (t.human != 1 && t.human != -1) ||
        t.difficulty < 0 || t.difficulty > 2 ||
        t.last < -1 || t.last > 63 ||
        t.moves < 0 || t.moves > 60 ||
        t.hist_n < 0 || t.hist_n > 60 || t.hist_n < t.moves)
        return 0;
    int discs = 0;
    for (int i = 0; i < 64; i++) {
        if (t.board[i] < -1 || t.board[i] > 1) return 0;
        if (t.board[i]) discs++;
    }
    if (discs != 4 + t.moves) return 0;   /* forged/inconsistent */
    for (int i = 0; i < t.hist_n; i++)
        if (t.hist[i] < -1 || t.hist[i] > 63) return 0;
    t.rng = 0x9E3779B9u ^ h;
    *g = t;
    return 1;
}

#endif
