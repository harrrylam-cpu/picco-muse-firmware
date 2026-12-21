/* Tic-Tac-Toe vs dash: pure rules + minimax AI, no platform deps.
 * Board idx = row*3+col. Human is always X (+1), dash O (-1);
 * `first` picks who moves first. Host-tested in tests/test_picco_ttt.c. */
#ifndef PICCO_TTT_H
#define PICCO_TTT_H

#include <stdint.h>
#include <string.h>

#define PICCO_TTT_PLAYING 0
#define PICCO_TTT_WON 1
#define PICCO_TTT_DRAW 2
#define PICCO_TTT_SAVE_MAX 64

typedef struct {
    int8_t board[9];
    int8_t win[9];                /* 1 = part of the winning three */
    int8_t side;                  /* +1 X / -1 O to move */
    int8_t first;                 /* +1 human first, -1 dash first */
    int8_t difficulty;            /* 0 easy, 1 medium, 2 hard */
    int8_t winner;                /* 0 none/draw */
    int8_t moves;
    int8_t hist_n;
    int8_t hist[9];               /* cells played, for undo */
    int16_t wins, losses, draws;  /* human tally, persists */
    uint32_t rng;
} picco_ttt_t;

static const int8_t PICCO_TTT_LINES[8][3] = {
    {0,1,2},{3,4,5},{6,7,8},{0,3,6},
    {1,4,7},{2,5,8},{0,4,8},{2,4,6},
};

static inline void picco_ttt_init(picco_ttt_t *g, int human_first,
                                  int difficulty)
{
    int16_t w = g->wins, l = g->losses, d = g->draws;
    uint32_t rng = g->rng ? g->rng : 0x9E3779B9u;
    memset(g, 0, sizeof(*g));
    g->wins = w; g->losses = l; g->draws = d; g->rng = rng;
    g->first = (int8_t)(human_first ? 1 : -1);
    g->side = g->first;
    g->difficulty = (int8_t)(difficulty < 0 ? 0
                             : difficulty > 2 ? 2 : difficulty);
}

static inline int picco_ttt_status(const picco_ttt_t *g)
{
    if (g->winner) return PICCO_TTT_WON;
    if (g->moves >= 9) return PICCO_TTT_DRAW;
    return PICCO_TTT_PLAYING;
}

/* Winner on a raw board, or 0. Optionally marks the winning line. */
static inline int picco_ttt_board_winner(const int8_t *b, int8_t *win)
{
    for (int L = 0; L < 8; L++) {
        int a = PICCO_TTT_LINES[L][0], c = PICCO_TTT_LINES[L][1],
            d = PICCO_TTT_LINES[L][2];
        if (b[a] && b[a] == b[c] && b[c] == b[d]) {
            if (win) win[a] = win[c] = win[d] = 1;
            return b[a];
        }
    }
    return 0;
}

/* Place for side to move. Returns 1 if placed. */
static inline int picco_ttt_place(picco_ttt_t *g, int cell)
{
    if (cell < 0 || cell > 8 || g->board[cell]) return 0;
    if (picco_ttt_status(g) != PICCO_TTT_PLAYING) return 0;
    g->board[cell] = g->side;
    g->hist[g->hist_n++] = (int8_t)cell;
    g->moves++;
    int w = picco_ttt_board_winner(g->board, g->win);
    if (w) g->winner = (int8_t)w;
    else g->side = (int8_t)-g->side;
    return 1;
}

static inline int picco_ttt_undo(picco_ttt_t *g)
{
    if (!g->hist_n) return 0;
    int cell = g->hist[--g->hist_n];
    g->side = g->board[cell];
    g->board[cell] = 0;
    g->winner = 0;
    memset(g->win, 0, sizeof(g->win));
    g->moves--;
    return 1;
}

/* ── AI ──────────────────────────────────────────────────────────────
 * Easy: random empty (misses blocks). Medium: takes wins, blocks
 * losses, otherwise minimax with an occasional positional mistake.
 * Hard: perfect minimax, never loses. */
static inline uint32_t picco_ttt_rand(picco_ttt_t *g)
{
    g->rng = g->rng * 1664525u + 1013904223u;
    return g->rng >> 16;
}

/* Minimax score for `side` to move on raw board; depth prefers
 * fast wins and slow losses. */
static inline int picco_ttt_minimax(int8_t *b, int side, int depth)
{
    int w = picco_ttt_board_winner(b, 0);
    if (w) return w == side ? 10 - depth : depth - 10;
    int best = -100, any = 0;
    for (int c = 0; c < 9; c++) {
        if (b[c]) continue;
        any = 1;
        b[c] = (int8_t)side;
        int s = -picco_ttt_minimax(b, -side, depth + 1);
        b[c] = 0;
        if (s > best) best = s;
    }
    return any ? best : 0;
}

/* Immediate winning cell for `side`, or -1. */
static inline int picco_ttt_winning_cell(picco_ttt_t *g, int side)
{
    for (int c = 0; c < 9; c++) {
        if (g->board[c]) continue;
        g->board[c] = (int8_t)side;
        int w = picco_ttt_board_winner(g->board, 0);
        g->board[c] = 0;
        if (w == side) return c;
    }
    return -1;
}

static inline int picco_ttt_ai_cell(picco_ttt_t *g)
{
    if (picco_ttt_status(g) != PICCO_TTT_PLAYING) return -1;
    int side = g->side;
    int empty[9], n = 0;
    for (int c = 0; c < 9; c++)
        if (!g->board[c]) empty[n++] = c;
    if (!n) return -1;

    if (g->difficulty == 0)
        return empty[picco_ttt_rand(g) % (uint32_t)n];

    int win = picco_ttt_winning_cell(g, side);
    if (win >= 0) return win;
    int block = picco_ttt_winning_cell(g, -side);
    if (block >= 0) return block;

    /* Medium blunders positionally about one move in four. */
    if (g->difficulty == 1 && picco_ttt_rand(g) % 4 == 0)
        return empty[picco_ttt_rand(g) % (uint32_t)n];

    /* Perfect play; centre/corner order breaks ties, rng varies
     * among equally-best moves so games don't repeat. */
    static const int order[9] = {4, 0, 2, 6, 8, 1, 3, 5, 7};
    int best = -100, best_cells[9], bn = 0;
    for (int i = 0; i < 9; i++) {
        int c = order[i];
        if (g->board[c]) continue;
        g->board[c] = (int8_t)side;
        int s = -picco_ttt_minimax(g->board, -side, 1);
        g->board[c] = 0;
        if (s > best) { best = s; bn = 0; best_cells[bn++] = c; }
        else if (s == best) best_cells[bn++] = c;
    }
    return best_cells[picco_ttt_rand(g) % (uint32_t)bn];
}

/* ── Save blob: magic + fields + FNV checksum ─────────────────────── */
static inline int picco_ttt_pack(const picco_ttt_t *g, uint8_t *out,
                                 int cap)
{
    int len = 4 + 9 + 9 + 6 + 9 + 6 + 4;
    if (cap < len) return -1;
    uint8_t *p = out;
    memcpy(p, "TTT1", 4); p += 4;
    memcpy(p, g->board, 9); p += 9;
    memcpy(p, g->win, 9); p += 9;
    *p++ = (uint8_t)g->side; *p++ = (uint8_t)g->first;
    *p++ = (uint8_t)g->difficulty; *p++ = (uint8_t)g->winner;
    *p++ = (uint8_t)g->moves; *p++ = (uint8_t)g->hist_n;
    memcpy(p, g->hist, 9); p += 9;
    int16_t tally[3] = {g->wins, g->losses, g->draws};
    memcpy(p, tally, 6); p += 6;
    uint32_t h = 2166136261u;
    for (uint8_t *q = out; q < p; q++) { h ^= *q; h *= 16777619u; }
    memcpy(p, &h, 4); p += 4;
    return (int)(p - out);
}

static inline int picco_ttt_unpack(picco_ttt_t *g, const uint8_t *in,
                                   int len)
{
    int want = 4 + 9 + 9 + 6 + 9 + 6 + 4;
    if (len != want || memcmp(in, "TTT1", 4) != 0) return 0;
    uint32_t h = 2166136261u, stored;
    for (int i = 0; i < len - 4; i++) { h ^= in[i]; h *= 16777619u; }
    memcpy(&stored, in + len - 4, 4);
    if (h != stored) return 0;
    picco_ttt_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = in + 4;
    memcpy(t.board, p, 9); p += 9;
    memcpy(t.win, p, 9); p += 9;
    t.side = (int8_t)*p++; t.first = (int8_t)*p++;
    t.difficulty = (int8_t)*p++; t.winner = (int8_t)*p++;
    t.moves = (int8_t)*p++; t.hist_n = (int8_t)*p++;
    memcpy(t.hist, p, 9); p += 9;
    int16_t tally[3];
    memcpy(tally, p, 6);
    t.wins = tally[0]; t.losses = tally[1]; t.draws = tally[2];
    if ((t.side != 1 && t.side != -1) ||
        (t.first != 1 && t.first != -1) ||
        t.difficulty < 0 || t.difficulty > 2 ||
        t.moves < 0 || t.moves > 9 || t.hist_n != t.moves ||
        (t.winner != 0 && t.winner != 1 && t.winner != -1))
        return 0;
    /* Board, history and counts must agree, or undo would corrupt. */
    int filled = 0;
    for (int i = 0; i < 9; i++) {
        if (t.board[i] < -1 || t.board[i] > 1) return 0;
        if (t.win[i] < 0 || t.win[i] > 1) return 0;
        if (t.board[i]) filled++;
    }
    if (filled != t.moves) return 0;
    for (int i = 0; i < t.hist_n; i++) {
        int c = t.hist[i];
        if (c < 0 || c > 8 || !t.board[c]) return 0;
        for (int j = 0; j < i; j++)
            if (t.hist[j] == c) return 0;
    }
    if (picco_ttt_board_winner(t.board, 0) != t.winner) return 0;
    t.rng = 0x9E3779B9u ^ h;
    *g = t;
    return 1;
}

#endif
