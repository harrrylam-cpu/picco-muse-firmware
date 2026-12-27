/* Checkers vs dash: pure rules + alpha-beta AI, no platform deps.
 * Board sq = rank*8+file, rank 0 = light home side. Pieces:
 * +1 light man, +2 light king, -1 dark man, -2 dark king.
 * Light moves toward rank 7, dark toward rank 0. Forced jumps,
 * multi-jump chains (chain_from keeps the turn), kinging ends turn.
 * Host-tested in tests/test_picco_checkers.c. */
#ifndef PICCO_CHECKERS_H
#define PICCO_CHECKERS_H

#include <stdint.h>
#include <string.h>

#define PICCO_CHECKERS_PLAYING 0
#define PICCO_CHECKERS_LOST 1     /* side to move has no move */
#define PICCO_CHECKERS_DRAW 2     /* 80 plies without a capture */
#define PICCO_CHECKERS_MAX_MOVES 64
#define PICCO_CHECKERS_HIST_MAX 256
#define PICCO_CHECKERS_SAVE_MAX 2200

typedef struct {
    int8_t from, to;
    int8_t captured;              /* square of captured piece, -1 */
} picco_checkers_move_t;

typedef struct {
    int8_t from, to;
    int8_t captured_sq;           /* -1 if quiet */
    int8_t captured_piece;
    int8_t moved_piece;           /* piece before the move */
    int8_t prev_chain;
    int8_t prev_side;
    int16_t prev_quiet;
} picco_checkers_hist_t;

typedef struct {
    int8_t board[64];
    int8_t side;                  /* +1 light, -1 dark */
    int8_t human;                 /* +1 light, -1 dark */
    int8_t difficulty;            /* 0 easy, 1 medium, 2 hard */
    int8_t chain_from;            /* square that must jump again, -1 */
    int16_t quiet;                /* plies since last capture */
    uint32_t rng;
    int hist_n;
    picco_checkers_hist_t hist[PICCO_CHECKERS_HIST_MAX];
} picco_checkers_t;

static inline int picco_checkers_sign(int p) { return p > 0 ? 1 : p < 0 ? -1 : 0; }
static inline int picco_checkers_abs(int p) { return p < 0 ? -p : p; }

static inline void picco_checkers_init(picco_checkers_t *g, int human,
                                       int difficulty)
{
    memset(g, 0, sizeof(*g));
    for (int r = 0; r < 8; r++)
        for (int f = 0; f < 8; f++) {
            if (((f + r) & 1) == 0) continue;    /* dark squares only */
            if (r < 3) g->board[r * 8 + f] = 1;
            else if (r > 4) g->board[r * 8 + f] = -1;
        }
    g->side = 1;
    g->human = (int8_t)(human < 0 ? -1 : 1);
    g->difficulty = (int8_t)(difficulty < 0 ? 0 : difficulty > 2 ? 2
                                                                  : difficulty);
    g->chain_from = -1;
    g->rng = 0x9E3779B9u;
}

static inline int picco_checkers_count(const picco_checkers_t *g, int side)
{
    int n = 0;
    for (int i = 0; i < 64; i++)
        if (picco_checkers_sign(g->board[i]) == side) n++;
    return n;
}

/* Captures (or steps) for one piece; returns count appended. */
static inline int picco_checkers_piece_moves(const picco_checkers_t *g,
                                             int sq, int captures_only,
                                             picco_checkers_move_t *out,
                                             int max)
{
    int p = g->board[sq];
    if (!p) return 0;
    int side = picco_checkers_sign(p);
    int king = picco_checkers_abs(p) == 2;
    int f = sq & 7, r = sq >> 3, n = 0;
    static const int8_t DF[4] = { -1, 1, -1, 1 };
    static const int8_t DR[4] = { 1, 1, -1, -1 };
    for (int d = 0; d < 4; d++) {
        int dr = DR[d];
        if (!king && dr != side) continue;       /* men go forward */
        int f1 = f + DF[d], r1 = r + dr;
        if (f1 < 0 || f1 > 7 || r1 < 0 || r1 > 7) continue;
        int mid = r1 * 8 + f1;
        if (!g->board[mid]) {
            if (!captures_only && n < max) {
                out[n].from = (int8_t)sq;
                out[n].to = (int8_t)mid;
                out[n].captured = -1;
                n++;
            }
            continue;
        }
        if (picco_checkers_sign(g->board[mid]) == side) continue;
        int f2 = f + 2 * DF[d], r2 = r + 2 * dr;
        if (f2 < 0 || f2 > 7 || r2 < 0 || r2 > 7) continue;
        int land = r2 * 8 + f2;
        if (g->board[land]) continue;
        if (n < max) {
            out[n].from = (int8_t)sq;
            out[n].to = (int8_t)land;
            out[n].captured = (int8_t)mid;
            n++;
        }
    }
    return n;
}

/* Legal moves for side to move: jumps are forced; mid-chain only
 * the chaining piece may jump again. */
static inline int picco_checkers_legal_moves(const picco_checkers_t *g,
                                             picco_checkers_move_t *out,
                                             int max)
{
    if (g->chain_from >= 0) {
        if (picco_checkers_sign(g->board[g->chain_from]) != g->side)
            return 0;
        return picco_checkers_piece_moves(g, g->chain_from, 1, out, max);
    }
    int n = 0;
    for (int sq = 0; sq < 64 && n < max; sq++)
        if (picco_checkers_sign(g->board[sq]) == g->side)
            n += picco_checkers_piece_moves(g, sq, 1, out + n, max - n);
    if (n) return n;                              /* forced jump */
    for (int sq = 0; sq < 64 && n < max; sq++)
        if (picco_checkers_sign(g->board[sq]) == g->side) {
            /* steps only: reuse generator, filter captures out
             * (none exist, but keep it honest) */
            picco_checkers_move_t tmp[4];
            int t = picco_checkers_piece_moves(g, sq, 0, tmp, 4);
            for (int i = 0; i < t && n < max; i++)
                if (tmp[i].captured < 0) out[n++] = tmp[i];
        }
    return n;
}

static inline int picco_checkers_status(const picco_checkers_t *g)
{
    picco_checkers_move_t mv[PICCO_CHECKERS_MAX_MOVES];
    if (!picco_checkers_legal_moves(g, mv, PICCO_CHECKERS_MAX_MOVES))
        return PICCO_CHECKERS_LOST;
    if (g->quiet >= 80) return PICCO_CHECKERS_DRAW;
    return PICCO_CHECKERS_PLAYING;
}

/* Apply a legal move by from/to. Returns 1 if applied. */
static inline int picco_checkers_apply(picco_checkers_t *g, int from, int to)
{
    picco_checkers_move_t mv[PICCO_CHECKERS_MAX_MOVES];
    int n = picco_checkers_legal_moves(g, mv, PICCO_CHECKERS_MAX_MOVES);
    const picco_checkers_move_t *m = 0;
    for (int i = 0; i < n; i++)
        if (mv[i].from == from && mv[i].to == to) { m = &mv[i]; break; }
    if (!m) return 0;
    if (g->hist_n < PICCO_CHECKERS_HIST_MAX) {
        picco_checkers_hist_t *h = &g->hist[g->hist_n++];
        h->from = m->from;
        h->to = m->to;
        h->captured_sq = m->captured;
        h->captured_piece = m->captured >= 0 ? g->board[m->captured] : 0;
        h->moved_piece = g->board[from];
        h->prev_chain = g->chain_from;
        h->prev_side = g->side;
        h->prev_quiet = g->quiet;
    }
    int piece = g->board[from];
    g->board[from] = 0;
    if (m->captured >= 0) g->board[m->captured] = 0;
    int kinged = 0;
    if (picco_checkers_abs(piece) == 1 &&
        ((piece > 0 && (to >> 3) == 7) || (piece < 0 && (to >> 3) == 0))) {
        piece = picco_checkers_sign(piece) * 2;
        kinged = 1;
    }
    g->board[to] = (int8_t)piece;
    g->quiet = m->captured >= 0 ? 0 : (int16_t)(g->quiet + 1);
    /* Chain: same piece must jump again; kinging ends the turn. */
    g->chain_from = -1;
    if (m->captured >= 0 && !kinged) {
        picco_checkers_move_t more[4];
        if (picco_checkers_piece_moves(g, to, 1, more, 4) > 0) {
            g->chain_from = (int8_t)to;
            return 1;                             /* side unchanged */
        }
    }
    g->side = (int8_t)-g->side;
    return 1;
}

static inline int picco_checkers_undo(picco_checkers_t *g)
{
    if (!g->hist_n) return 0;
    picco_checkers_hist_t *h = &g->hist[--g->hist_n];
    g->board[h->from] = h->moved_piece;
    g->board[h->to] = 0;
    if (h->captured_sq >= 0) g->board[h->captured_sq] = h->captured_piece;
    g->chain_from = h->prev_chain;
    g->side = h->prev_side;
    g->quiet = h->prev_quiet;
    return 1;
}

/* ---- AI: alpha-beta, material + advancement + mobility ---- */
static inline int picco_checkers_eval(const picco_checkers_t *g)
{
    int score = 0;                                /* from light's view */
    for (int sq = 0; sq < 64; sq++) {
        int p = g->board[sq];
        if (!p) continue;
        int r = sq >> 3;
        int v = picco_checkers_abs(p) == 2 ? 300 : 100;
        if (picco_checkers_abs(p) == 1)
            v += (p > 0 ? r : 7 - r) * 6;         /* advancement */
        if ((sq & 7) == 0 || (sq & 7) == 7) v += 4;   /* edge safety */
        score += p > 0 ? v : -v;
    }
    return score;
}

/* Light head copy for search: everything before hist[] (80 B vs the
 * full 2640 B state). apply() only appends hist[hist_n++] and head
 * fields, and search/ai never read hist, so restoring the head
 * (hist_n included) makes appended entries dead. Full copies per
 * search level (~6 x 2640 B) overflowed the UI-task stack. */
typedef struct {
    int8_t board[64];
    int8_t side, human, difficulty, chain_from;
    int16_t quiet;
    uint32_t rng;
    int hist_n;
} picco_checkers_head_t;

static inline void picco_checkers_head_save(const picco_checkers_t *g,
                                            picco_checkers_head_t *h)
{
    memcpy(h->board, g->board, 64);
    h->side = g->side;
    h->human = g->human;
    h->difficulty = g->difficulty;
    h->chain_from = g->chain_from;
    h->quiet = g->quiet;
    h->rng = g->rng;
    h->hist_n = g->hist_n;
}

static inline void picco_checkers_head_restore(picco_checkers_t *g,
                                               const picco_checkers_head_t *h)
{
    memcpy(g->board, h->board, 64);
    g->side = h->side;
    g->human = h->human;
    g->difficulty = h->difficulty;
    g->chain_from = h->chain_from;
    g->quiet = h->quiet;
    g->rng = h->rng;
    g->hist_n = h->hist_n;
}

static inline int picco_checkers_search(picco_checkers_t *g, int depth,
                                        int alpha, int beta, int *nodes)
{
    if (++(*nodes) > 60000) return picco_checkers_eval(g) * g->side;
    picco_checkers_move_t mv[PICCO_CHECKERS_MAX_MOVES];
    int n = picco_checkers_legal_moves(g, mv, PICCO_CHECKERS_MAX_MOVES);
    if (!n) return -100000 - depth;               /* side to move lost */
    if (g->quiet >= 80) return 0;
    if (!depth) return picco_checkers_eval(g) * g->side;
    int best = -200000;
    for (int i = 0; i < n; i++) {
        picco_checkers_head_t save;
        picco_checkers_head_save(g, &save);
        picco_checkers_apply(g, mv[i].from, mv[i].to);
        /* Negamax only flips when the turn actually passed; a chain
         * keeps the same side, so its score keeps its sign. */
        int sc = g->side == save.side
                     ? picco_checkers_search(g, depth - 1, alpha, beta,
                                             nodes)
                     : -picco_checkers_search(g, depth - 1, -beta, -alpha,
                                              nodes);
        picco_checkers_head_restore(g, &save);
        if (sc > best) best = sc;
        if (best > alpha) alpha = best;
        if (alpha >= beta) break;
    }
    return best;
}

static inline uint32_t picco_checkers_rand(picco_checkers_t *g)
{
    g->rng ^= g->rng << 13;
    g->rng ^= g->rng >> 17;
    g->rng ^= g->rng << 5;
    return g->rng;
}

/* Pick a move for side to move. Depth/jitter by difficulty. */
static inline int picco_checkers_ai_move(picco_checkers_t *g,
                                         picco_checkers_move_t *out)
{
    picco_checkers_move_t mv[PICCO_CHECKERS_MAX_MOVES];
    int n = picco_checkers_legal_moves(g, mv, PICCO_CHECKERS_MAX_MOVES);
    if (!n) return 0;
    static const int8_t DEPTH[3] = { 2, 4, 6 };
    static const int16_t JITTER[3] = { 60, 12, 2 };
    int d = g->difficulty < 0 ? 0 : g->difficulty > 2 ? 2 : g->difficulty;
    int best = -200000, best_i = 0, nodes = 0;
    for (int i = 0; i < n; i++) {
        picco_checkers_head_t save;
        picco_checkers_head_save(g, &save);
        picco_checkers_apply(g, mv[i].from, mv[i].to);
        int sc = g->side == save.side
                     ? picco_checkers_search(g, DEPTH[d] - 1, -200000,
                                             200000, &nodes)
                     : -picco_checkers_search(g, DEPTH[d] - 1, -200000,
                                              200000, &nodes);
        picco_checkers_head_restore(g, &save);
        sc += (int)(picco_checkers_rand(g) %
                    (uint32_t)(2 * JITTER[d] + 1)) - JITTER[d];
        if (sc > best) { best = sc; best_i = i; }
    }
    *out = mv[best_i];
    return 1;
}

/* ---- Checksummed NVS blob ---- */
static inline uint32_t picco_checkers_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static inline int picco_checkers_pack(const picco_checkers_t *g,
                                      uint8_t *buf, int max)
{
    int need = 4 + 64 + 12 + g->hist_n * 8 + 4;
    if (need > max) return 0;
    uint8_t *p = buf;
    memcpy(p, "CHK1", 4); p += 4;
    memcpy(p, g->board, 64); p += 64;
    *p++ = (uint8_t)g->side;
    *p++ = (uint8_t)g->human;
    *p++ = (uint8_t)g->difficulty;
    *p++ = (uint8_t)g->chain_from;
    *p++ = (uint8_t)(g->quiet & 0xFF);
    *p++ = (uint8_t)((g->quiet >> 8) & 0xFF);
    *p++ = (uint8_t)(g->hist_n & 0xFF);
    *p++ = (uint8_t)((g->hist_n >> 8) & 0xFF);
    memcpy(p, &g->rng, 4); p += 4;
    for (int i = 0; i < g->hist_n; i++) {
        const picco_checkers_hist_t *h = &g->hist[i];
        *p++ = (uint8_t)h->from;
        *p++ = (uint8_t)h->to;
        *p++ = (uint8_t)h->captured_sq;
        *p++ = (uint8_t)h->captured_piece;
        *p++ = (uint8_t)h->moved_piece;
        *p++ = (uint8_t)h->prev_chain;
        *p++ = (uint8_t)h->prev_side;
        *p++ = (uint8_t)(h->prev_quiet & 0xFF);
    }
    uint32_t sum = picco_checkers_fnv(buf, (int)(p - buf));
    memcpy(p, &sum, 4); p += 4;
    return (int)(p - buf);
}

static inline int picco_checkers_unpack(picco_checkers_t *g,
                                        const uint8_t *buf, int len)
{
    /* Two passes, no full picco_checkers_t local: open_checkers
     * already holds the 2200 B save buffer on the UI stack, and a
     * 2640 B tmp under it risks the 10 KB reduced fallback.
     * Validate from buf first so *g stays untouched on failure,
     * then fill *g in place. */
    if (!buf || len < 4 + 64 + 12 + 4 || memcmp(buf, "CHK1", 4))
        return 0;
    uint32_t sum;
    memcpy(&sum, buf + len - 4, 4);
    if (sum != picco_checkers_fnv(buf, len - 4)) return 0;
    const uint8_t *p = buf + 4;
    int side = (int8_t)p[64], human = (int8_t)p[65];
    int difficulty = (int8_t)p[66], chain_from = (int8_t)p[67];
    int hist_n = p[70] | (p[71] << 8);
    if ((side != 1 && side != -1) ||
        (human != 1 && human != -1) ||
        difficulty < 0 || difficulty > 2 ||
        chain_from < -1 || chain_from > 63 ||
        hist_n > PICCO_CHECKERS_HIST_MAX ||
        len != 4 + 64 + 12 + hist_n * 8 + 4)
        return 0;
    int count_w = 0, count_b = 0;
    for (int i = 0; i < 64; i++) {
        int pc = (int8_t)p[i];
        if (pc < -2 || pc > 2) return 0;
        if (pc > 0) count_w++;
        else if (pc < 0) count_b++;
    }
    if (count_w > 12 || count_b > 12) return 0;
    const uint8_t *hist = p + 76;
    for (int i = 0; i < hist_n; i++) {
        int from = (int8_t)hist[i * 8], to = (int8_t)hist[i * 8 + 1];
        if (from < 0 || from > 63 || to < 0 || to > 63) return 0;
    }
    memset(g, 0, sizeof(*g));
    memcpy(g->board, p, 64);
    g->side = (int8_t)side;
    g->human = (int8_t)human;
    g->difficulty = (int8_t)difficulty;
    g->chain_from = (int8_t)chain_from;
    g->quiet = (int16_t)(p[68] | (p[69] << 8));
    g->hist_n = hist_n;
    memcpy(&g->rng, p + 72, 4);
    for (int i = 0; i < hist_n; i++) {
        const uint8_t *e = hist + i * 8;
        picco_checkers_hist_t *h = &g->hist[i];
        h->from = (int8_t)e[0];
        h->to = (int8_t)e[1];
        h->captured_sq = (int8_t)e[2];
        h->captured_piece = (int8_t)e[3];
        h->moved_piece = (int8_t)e[4];
        h->prev_chain = (int8_t)e[5];
        h->prev_side = (int8_t)e[6];
        h->prev_quiet = (int16_t)e[7];
    }
    return 1;
}

#endif
