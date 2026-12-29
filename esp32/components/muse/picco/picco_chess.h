/* Chess vs dash (Harry's pick): full rules, alpha-beta AI.
 * Pure header, host-tested in tests/test_picco_chess.c.
 * Squares 0..63: file = sq & 7 (a..h), rank = sq >> 3 (1..8,
 * rank 0 is White's home rank). Pieces: +1..+6 White, -1..-6
 * Black (P N B R Q K), 0 empty. Castling bits 1=WK 2=WQ 4=BK 8=BQ.
 * ep = square behind a pawn that just double-pushed, else -1.
 * History entries reverse exactly (captured piece, prior castle /
 * ep / halfmove), so undo is O(1) and the save blob carries the
 * last moves for undo + the move list after resume. Position
 * hashes ride along for threefold repetition. */
#ifndef PICCO_CHESS_H
#define PICCO_CHESS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PICCO_CHESS_P 1
#define PICCO_CHESS_N 2
#define PICCO_CHESS_B 3
#define PICCO_CHESS_R 4
#define PICCO_CHESS_Q 5
#define PICCO_CHESS_K 6

#define PICCO_CHESS_PLAYING   0
#define PICCO_CHESS_CHECK     1   /* side to move is in check */
#define PICCO_CHESS_MATE      2   /* side to move is checkmated */
#define PICCO_CHESS_STALEMATE 3
#define PICCO_CHESS_DRAW      4   /* 50-move / repetition / material */

#define PICCO_CHESS_MAX_MOVES 256
#define PICCO_CHESS_HIST 256
#define PICCO_CHESS_NODE_CAP 30000

typedef struct { int8_t from, to, promo; } picco_chess_move_t;

typedef struct {
    int8_t from, to, promo;
    int8_t captured;            /* signed piece taken (ep pawn too) */
    uint8_t castle;             /* rights before the move */
    int8_t ep;                  /* ep square before the move */
    uint8_t halfmove;           /* halfmove clock before the move */
    uint32_t hash;              /* position hash after the move */
} picco_chess_hist_t;

typedef struct {
    int8_t board[64];
    int8_t side;                /* +1 White to move, -1 Black */
    uint8_t castle;
    int8_t ep;
    uint8_t halfmove;
    int fullmove;
    int8_t human;               /* +1 human is White, -1 Black */
    int8_t difficulty;          /* 0 easy 1 medium 2 hard */
    uint32_t start_hash;        /* hash of the position hist began at */
    int hist_n;
    picco_chess_hist_t hist[PICCO_CHESS_HIST];
} picco_chess_t;

/* Board-only copy buffer: head fields only, no hist array. A full
 * picco_chess_t local is ~3.2 KB; search recurses three deep under
 * hub_tick_inner's own frame on the UI task (16 KB, 10 KB reduced
 * fallback), so full-size copies overflowed that stack. Light
 * copies must only reach functions that never touch hist[]
 * (do/legal_moves/in_check/search/eval/notation all qualify;
 * apply/undo/status/pack/unpack need the real game). */
typedef struct {
    _Alignas(picco_chess_t) uint8_t head[offsetof(picco_chess_t, hist)];
} picco_chess_light_t;
_Static_assert(sizeof(picco_chess_light_t) <= 128,
               "chess light copy must stay a small stack local");

static inline int picco_chess_file(int sq) { return sq & 7; }
static inline int picco_chess_rank(int sq) { return sq >> 3; }
static inline int picco_chess_abs(int p) { return p < 0 ? -p : p; }
static inline int picco_chess_sign(int p) { return (p > 0) - (p < 0); }

static inline uint32_t picco_chess_hash(const picco_chess_t *g)
{
    /* FNV-1a over board + side + castle + ep: repetition identity. */
    uint32_t h = 2166136261u;
    for (int i = 0; i < 64; i++) {
        h ^= (uint32_t)(g->board[i] + 8);
        h *= 16777619u;
    }
    h ^= (uint32_t)(g->side + 2);   h *= 16777619u;
    h ^= g->castle;                 h *= 16777619u;
    h ^= (uint32_t)(g->ep + 1);     h *= 16777619u;
    return h;
}

static inline void picco_chess_init(picco_chess_t *g, int human,
                                    int difficulty)
{
    static const int8_t back[8] = { PICCO_CHESS_R, PICCO_CHESS_N,
        PICCO_CHESS_B, PICCO_CHESS_Q, PICCO_CHESS_K, PICCO_CHESS_B,
        PICCO_CHESS_N, PICCO_CHESS_R };
    memset(g, 0, sizeof(*g));
    for (int f = 0; f < 8; f++) {
        g->board[f] = back[f];
        g->board[8 + f] = PICCO_CHESS_P;
        g->board[48 + f] = -PICCO_CHESS_P;
        g->board[56 + f] = (int8_t)-back[f];
    }
    g->side = 1;
    g->castle = 1 | 2 | 4 | 8;
    g->ep = -1;
    g->fullmove = 1;
    g->human = human < 0 ? -1 : 1;
    g->difficulty = difficulty < 0 ? 0 : difficulty > 2 ? 2
                                                         : (int8_t)difficulty;
    g->start_hash = picco_chess_hash(g);
}


/* Board-only copy for search/legal filtering: fills a light
 * buffer and returns it viewed as a game (hist[] absent). */
static inline picco_chess_t *picco_chess_copy_light(
    picco_chess_light_t *dst, const picco_chess_t *src)
{
    picco_chess_t *g = (picco_chess_t *)dst;
    memcpy(g, src, offsetof(picco_chess_t, hist));
    g->hist_n = 0;
    return g;
}

/* Is sq attacked by colour `by` (+1/-1)? */
static inline int picco_chess_attacked(const picco_chess_t *g, int sq,
                                       int by)
{
    int f = picco_chess_file(sq), r = picco_chess_rank(sq);
    /* Pawns: a `by` pawn attacks from one rank behind its march. */
    int pr = r - by;
    if (pr >= 0 && pr < 8)
        for (int df = -1; df <= 1; df += 2) {
            int pf = f + df;
            if (pf >= 0 && pf < 8 &&
                g->board[pr * 8 + pf] == by * PICCO_CHESS_P)
                return 1;
        }
    static const int8_t kn[8][2] = { {1,2},{2,1},{2,-1},{1,-2},
                                     {-1,-2},{-2,-1},{-2,1},{-1,2} };
    for (int i = 0; i < 8; i++) {
        int nf = f + kn[i][0], nr = r + kn[i][1];
        if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8 &&
            g->board[nr * 8 + nf] == by * PICCO_CHESS_N)
            return 1;
    }
    for (int df = -1; df <= 1; df++)
        for (int dr = -1; dr <= 1; dr++) {
            if (!df && !dr) continue;
            int nf = f + df, nr = r + dr;
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8 &&
                g->board[nr * 8 + nf] == by * PICCO_CHESS_K)
                return 1;
        }
    static const int8_t dirs[8][2] = { {1,0},{-1,0},{0,1},{0,-1},
                                       {1,1},{1,-1},{-1,1},{-1,-1} };
    for (int d = 0; d < 8; d++) {
        int nf = f, nr = r;
        for (;;) {
            nf += dirs[d][0]; nr += dirs[d][1];
            if (nf < 0 || nf > 7 || nr < 0 || nr > 7) break;
            int p = g->board[nr * 8 + nf];
            if (!p) continue;
            if (picco_chess_sign(p) == by) {
                int a = picco_chess_abs(p);
                if (a == PICCO_CHESS_Q ||
                    (d < 4 && a == PICCO_CHESS_R) ||
                    (d >= 4 && a == PICCO_CHESS_B))
                    return 1;
            }
            break;
        }
    }
    return 0;
}

static inline int picco_chess_king_sq(const picco_chess_t *g, int colour)
{
    for (int i = 0; i < 64; i++)
        if (g->board[i] == colour * PICCO_CHESS_K) return i;
    return -1;
}

static inline int picco_chess_in_check(const picco_chess_t *g, int colour)
{
    int k = picco_chess_king_sq(g, colour);
    return k >= 0 && picco_chess_attacked(g, k, -colour);
}

/* Pseudo-legal moves for side to move (king safety checked by the
 * legal filter; castling transit squares checked here). */
static inline int picco_chess_pseudo(const picco_chess_t *g,
                                     picco_chess_move_t *mv, int cap)
{
    int n = 0, side = g->side;
    #define ADD(fr, to_, pr) do { \
        if (n < cap) { mv[n].from = (int8_t)(fr); \
                       mv[n].to = (int8_t)(to_); \
                       mv[n].promo = (int8_t)(pr); n++; } } while (0)
    static const int8_t kn[8][2] = { {1,2},{2,1},{2,-1},{1,-2},
                                     {-1,-2},{-2,-1},{-2,1},{-1,2} };
    static const int8_t dirs[8][2] = { {1,0},{-1,0},{0,1},{0,-1},
                                       {1,1},{1,-1},{-1,1},{-1,-1} };
    for (int sq = 0; sq < 64; sq++) {
        int p = g->board[sq];
        if (!p || picco_chess_sign(p) != side) continue;
        int a = picco_chess_abs(p);
        int f = picco_chess_file(sq), r = picco_chess_rank(sq);
        if (a == PICCO_CHESS_P) {
            int dir = side, start = side > 0 ? 1 : 6;
            int last = side > 0 ? 7 : 0;
            int one = sq + dir * 8;
            if (one >= 0 && one < 64 && !g->board[one]) {
                if (picco_chess_rank(one) == last) {
                    ADD(sq, one, PICCO_CHESS_Q); ADD(sq, one, PICCO_CHESS_R);
                    ADD(sq, one, PICCO_CHESS_B); ADD(sq, one, PICCO_CHESS_N);
                } else {
                    ADD(sq, one, 0);
                    int two = sq + dir * 16;
                    if (r == start && !g->board[two]) ADD(sq, two, 0);
                }
            }
            for (int df = -1; df <= 1; df += 2) {
                int nf = f + df, nr = r + dir;
                if (nf < 0 || nf > 7 || nr < 0 || nr > 7) continue;
                int to = nr * 8 + nf;
                int t = g->board[to];
                if ((t && picco_chess_sign(t) == -side) || to == g->ep) {
                    if (nr == last) {
                        ADD(sq, to, PICCO_CHESS_Q); ADD(sq, to, PICCO_CHESS_R);
                        ADD(sq, to, PICCO_CHESS_B); ADD(sq, to, PICCO_CHESS_N);
                    } else ADD(sq, to, 0);
                }
            }
        } else if (a == PICCO_CHESS_N || a == PICCO_CHESS_K) {
            for (int i = 0; i < 8; i++) {
                int df = a == PICCO_CHESS_N ? kn[i][0] : dirs[i][0];
                int dr = a == PICCO_CHESS_N ? kn[i][1] : dirs[i][1];
                int nf = f + df, nr = r + dr;
                if (nf < 0 || nf > 7 || nr < 0 || nr > 7) continue;
                int t = g->board[nr * 8 + nf];
                if (!t || picco_chess_sign(t) == -side)
                    ADD(sq, nr * 8 + nf, 0);
            }
            if (a == PICCO_CHESS_K) {
                int home = side > 0 ? 0 : 56;
                int kside = side > 0 ? 1 : 4, qside = side > 0 ? 2 : 8;
                if (sq == home + 4 && !picco_chess_in_check(g, side)) {
                    if ((g->castle & kside) &&
                        g->board[home + 7] == side * PICCO_CHESS_R &&
                        !g->board[home + 5] && !g->board[home + 6] &&
                        !picco_chess_attacked(g, home + 5, -side) &&
                        !picco_chess_attacked(g, home + 6, -side))
                        ADD(sq, home + 6, 0);
                    if ((g->castle & qside) &&
                        g->board[home] == side * PICCO_CHESS_R &&
                        !g->board[home + 1] && !g->board[home + 2] &&
                        !g->board[home + 3] &&
                        !picco_chess_attacked(g, home + 3, -side) &&
                        !picco_chess_attacked(g, home + 2, -side))
                        ADD(sq, home + 2, 0);
                }
            }
        } else {
            int d0 = a == PICCO_CHESS_B ? 4 : 0;
            int d1 = a == PICCO_CHESS_R ? 4 : 8;
            for (int d = d0; d < d1; d++) {
                int nf = f, nr = r;
                for (;;) {
                    nf += dirs[d][0]; nr += dirs[d][1];
                    if (nf < 0 || nf > 7 || nr < 0 || nr > 7) break;
                    int t = g->board[nr * 8 + nf];
                    if (!t) { ADD(sq, nr * 8 + nf, 0); continue; }
                    if (picco_chess_sign(t) == -side)
                        ADD(sq, nr * 8 + nf, 0);
                    break;
                }
            }
        }
    }
    #undef ADD
    return n;
}

/* Apply a move assumed pseudo-legal (no history push; search uses
 * this on copies). Returns captured piece. */
static inline int picco_chess_do(picco_chess_t *g, picco_chess_move_t m)
{
    int p = g->board[m.from];
    int side = picco_chess_sign(p);
    int captured = g->board[m.to];
    int is_ep = picco_chess_abs(p) == PICCO_CHESS_P && m.to == g->ep &&
                !captured && picco_chess_file(m.from) !=
                                 picco_chess_file(m.to);
    if (is_ep) {
        int cap_sq = m.to - side * 8;
        captured = g->board[cap_sq];
        g->board[cap_sq] = 0;
    }
    g->board[m.to] = m.promo ? (int8_t)(side * m.promo) : (int8_t)p;
    g->board[m.from] = 0;
    if (picco_chess_abs(p) == PICCO_CHESS_K &&
        picco_chess_abs(m.to - m.from) == 2) {          /* castle */
        int home = side > 0 ? 0 : 56;
        if (m.to == home + 6) {
            g->board[home + 5] = g->board[home + 7];
            g->board[home + 7] = 0;
        } else {
            g->board[home + 3] = g->board[home];
            g->board[home] = 0;
        }
    }
    if (picco_chess_abs(p) == PICCO_CHESS_K)
        g->castle &= (uint8_t)~(side > 0 ? 3 : 12);
    if (m.from == 7 || m.to == 7) g->castle &= (uint8_t)~1;
    if (m.from == 0 || m.to == 0) g->castle &= (uint8_t)~2;
    if (m.from == 63 || m.to == 63) g->castle &= (uint8_t)~4;
    if (m.from == 56 || m.to == 56) g->castle &= (uint8_t)~8;
    g->ep = (picco_chess_abs(p) == PICCO_CHESS_P &&
             picco_chess_abs(m.to - m.from) == 16)
                ? (int8_t)((m.from + m.to) / 2) : -1;
    if (picco_chess_abs(p) == PICCO_CHESS_P || captured)
        g->halfmove = 0;
    else if (g->halfmove < 255)
        g->halfmove++;
    if (side < 0) g->fullmove++;
    g->side = (int8_t)-side;
    return captured;
}

static inline int picco_chess_legal_moves(const picco_chess_t *g,
                                          picco_chess_move_t *mv, int cap)
{
    picco_chess_move_t pseudo[PICCO_CHESS_MAX_MOVES];
    int np = picco_chess_pseudo(g, pseudo, PICCO_CHESS_MAX_MOVES);
    int n = 0;
    for (int i = 0; i < np; i++) {
        picco_chess_light_t light;
        picco_chess_t *copy = picco_chess_copy_light(&light, g);
        picco_chess_do(copy, pseudo[i]);
        if (!picco_chess_in_check(copy, g->side) && n < cap)
            mv[n++] = pseudo[i];
    }
    return n;
}

static inline int picco_chess_is_promo(const picco_chess_t *g, int from,
                                       int to)
{
    int p = g->board[from];
    return picco_chess_abs(p) == PICCO_CHESS_P &&
           (picco_chess_rank(to) == 7 || picco_chess_rank(to) == 0);
}

/* Validate + apply a real move, pushing undo history. promo is a
 * piece type (N/B/R/Q); 0 means queen when promotion is due. */
static inline int picco_chess_apply(picco_chess_t *g, int from, int to,
                                    int promo)
{
    picco_chess_move_t mv[PICCO_CHESS_MAX_MOVES];
    int n = picco_chess_legal_moves(g, mv, PICCO_CHESS_MAX_MOVES);
    picco_chess_move_t chosen = { 0, 0, 0 };
    int found = 0;
    for (int i = 0; i < n; i++) {
        if (mv[i].from != from || mv[i].to != to) continue;
        if (mv[i].promo) {
            if ((promo && mv[i].promo == promo) ||
                (!promo && mv[i].promo == PICCO_CHESS_Q)) {
                chosen = mv[i]; found = 1; break;
            }
        } else { chosen = mv[i]; found = 1; break; }
    }
    if (!found) return 0;
    if (g->hist_n == PICCO_CHESS_HIST) {    /* drop oldest half */
        memmove(g->hist, g->hist + PICCO_CHESS_HIST / 2,
                sizeof(picco_chess_hist_t) * (PICCO_CHESS_HIST / 2));
        g->hist_n = PICCO_CHESS_HIST / 2;
        g->start_hash = g->hist[g->hist_n - 1].hash;
    }
    picco_chess_hist_t *h = &g->hist[g->hist_n];
    h->from = chosen.from; h->to = chosen.to; h->promo = chosen.promo;
    h->castle = g->castle; h->ep = g->ep; h->halfmove = g->halfmove;
    h->captured = (int8_t)picco_chess_do(g, chosen);
    h->hash = picco_chess_hash(g);
    g->hist_n++;
    return 1;
}

static inline int picco_chess_undo(picco_chess_t *g)
{
    if (!g->hist_n) return 0;
    picco_chess_hist_t *h = &g->hist[g->hist_n - 1];
    int side = -g->side;                    /* who made the move */
    int p = g->board[h->to];
    if (h->promo) p = side * PICCO_CHESS_P;
    g->board[h->from] = (int8_t)p;
    /* h->ep is the ep square before the move: landing on it with
     * a pawn file-change is exactly an en-passant capture. */
    int is_ep = picco_chess_abs(p) == PICCO_CHESS_P &&
                h->to == h->ep &&
                picco_chess_file(h->from) != picco_chess_file(h->to);
    g->board[h->to] = 0;
    if (is_ep)
        g->board[h->to - side * 8] = h->captured;
    else
        g->board[h->to] = h->captured;
    if (picco_chess_abs(p) == PICCO_CHESS_K &&
        picco_chess_abs(h->to - h->from) == 2) {
        int home = side > 0 ? 0 : 56;
        if (h->to == home + 6) {
            g->board[home + 7] = g->board[home + 5];
            g->board[home + 5] = 0;
        } else {
            g->board[home] = g->board[home + 3];
            g->board[home + 3] = 0;
        }
    }
    g->castle = h->castle;
    g->ep = h->ep;
    g->halfmove = h->halfmove;
    if (side < 0 && g->fullmove > 1) g->fullmove--;
    g->side = (int8_t)side;
    g->hist_n--;
    return 1;
}

static inline int picco_chess_status(const picco_chess_t *g)
{
    picco_chess_move_t mv[PICCO_CHESS_MAX_MOVES];
    int n = picco_chess_legal_moves(g, mv, PICCO_CHESS_MAX_MOVES);
    int check = picco_chess_in_check(g, g->side);
    if (!n) return check ? PICCO_CHESS_MATE : PICCO_CHESS_STALEMATE;
    if (g->halfmove >= 100) return PICCO_CHESS_DRAW;
    /* Insufficient material: K vs K, K+minor vs K, K+B vs K+B
     * same-colour bishops. */
    int minors = 0, others = 0, bishop_colours = 0;
    for (int i = 0; i < 64; i++) {
        int a = picco_chess_abs(g->board[i]);
        if (a == PICCO_CHESS_N) minors++;
        else if (a == PICCO_CHESS_B) {
            minors++;
            bishop_colours |= 1 << ((picco_chess_file(i) +
                                     picco_chess_rank(i)) & 1);
        } else if (a && a != PICCO_CHESS_K) others++;
    }
    if (!others && (minors <= 1 ||
                    (minors == 2 && bishop_colours != 3)))
        return PICCO_CHESS_DRAW;
    /* Threefold repetition over the recorded position hashes. */
    if (g->hist_n >= 4) {
        uint32_t cur = g->hist[g->hist_n - 1].hash;
        int seen = 1;
        if (g->start_hash == cur) seen++;
        for (int i = 0; i < g->hist_n - 1; i++)
            if (g->hist[i].hash == cur) seen++;
        if (seen >= 3) return PICCO_CHESS_DRAW;
    }
    return check ? PICCO_CHESS_CHECK : PICCO_CHESS_PLAYING;
}

/* Material balance in centipawns, White positive. */
static inline int picco_chess_piece_value(int piece)
{
    static const int v[7] = { 0, 100, 320, 330, 500, 900, 0 };
    return v[picco_chess_abs(piece)];
}
static inline int picco_chess_material(const picco_chess_t *g)
{
    int s = 0;
    for (int i = 0; i < 64; i++)
        s += picco_chess_sign(g->board[i]) *
             picco_chess_piece_value(g->board[i]);
    return s;
}

/* Captured pieces of colour `colour` (the ones missing from the
 * board), strongest first, as positive piece types. Promotion can
 * make this approximate (extra queens) — clamped at zero. */
static inline int picco_chess_captured(const picco_chess_t *g, int colour,
                                       int8_t *out)
{
    static const int start_n[7] = { 0, 8, 2, 2, 2, 1, 1 };
    int have[7] = { 0, 0, 0, 0, 0, 0, 0 };
    for (int i = 0; i < 64; i++)
        if (picco_chess_sign(g->board[i]) == colour)
            have[picco_chess_abs(g->board[i])]++;
    int n = 0;
    for (int a = PICCO_CHESS_Q; a >= PICCO_CHESS_P; a--) {
        int missing = start_n[a] - have[a];
        for (int i = 0; i < missing && n < 16; i++)
            out[n++] = (int8_t)a;
    }
    return n;
}

/* Short algebraic notation for a legal move in position g. */
static inline void picco_chess_notation(const picco_chess_t *g,
                                        picco_chess_move_t m,
                                        char *buf, int cap)
{
    static const char letters[] = " PNBRQK";
    char tmp[16];
    int p = g->board[m.from];
    int a = picco_chess_abs(p);
    int capture = g->board[m.to] != 0 ||
                  (a == PICCO_CHESS_P && m.to == g->ep &&
                   picco_chess_file(m.from) != picco_chess_file(m.to));
    int at = 0;
    if (a == PICCO_CHESS_K &&
        picco_chess_abs(m.to - m.from) == 2) {
        const char *s = picco_chess_file(m.to) == 6 ? "O-O" : "O-O-O";
        while (*s && at < 12) tmp[at++] = *s++;
    } else {
        if (a != PICCO_CHESS_P) {
            tmp[at++] = letters[a];
            /* Disambiguate same-type pieces that can also reach. */
            picco_chess_move_t mv[PICCO_CHESS_MAX_MOVES];
            int n = picco_chess_legal_moves(g, mv,
                                            PICCO_CHESS_MAX_MOVES);
            int other = 0, same_file = 0, same_rank = 0;
            for (int i = 0; i < n; i++) {
                if (mv[i].to != m.to || mv[i].from == m.from) continue;
                if (picco_chess_abs(g->board[mv[i].from]) != a) continue;
                other = 1;
                if (picco_chess_file(mv[i].from) ==
                    picco_chess_file(m.from)) same_file = 1;
                if (picco_chess_rank(mv[i].from) ==
                    picco_chess_rank(m.from)) same_rank = 1;
            }
            if (other && !same_file)
                tmp[at++] = (char)('a' + picco_chess_file(m.from));
            else if (other && !same_rank)
                tmp[at++] = (char)('1' + picco_chess_rank(m.from));
            else if (other) {
                tmp[at++] = (char)('a' + picco_chess_file(m.from));
                tmp[at++] = (char)('1' + picco_chess_rank(m.from));
            }
        } else if (capture) {
            tmp[at++] = (char)('a' + picco_chess_file(m.from));
        }
        if (capture) tmp[at++] = 'x';
        tmp[at++] = (char)('a' + picco_chess_file(m.to));
        tmp[at++] = (char)('1' + picco_chess_rank(m.to));
        if (m.promo) {
            tmp[at++] = '=';
            tmp[at++] = letters[m.promo];
        }
    }
    picco_chess_light_t light;
    picco_chess_t *copy = picco_chess_copy_light(&light, g);
    picco_chess_do(copy, m);
    if (picco_chess_in_check(copy, copy->side)) {
        picco_chess_move_t mv[PICCO_CHESS_MAX_MOVES];
        int n = picco_chess_legal_moves(copy, mv,
                                        PICCO_CHESS_MAX_MOVES);
        tmp[at++] = n ? '+' : '#';
    }
    tmp[at] = '\0';
    if (cap > 0) {
        int i = 0;
        while (tmp[i] && i < cap - 1) { buf[i] = tmp[i]; i++; }
        buf[i] = '\0';
    }
}

/* ─── AI: negamax alpha-beta, piece-square tables, node cap ──────
 * Difficulty: 0 depth 1 + blunder noise, 1 depth 2, 2 depth 3.
 * The node cap bounds worst-case time on the ESP32 regardless of
 * position; search copies are board-only (hist_n zeroed). */
static int picco_chess_nodes;
static inline int picco_chess_ai_nodes(void) { return picco_chess_nodes; }

/* Search scratch lives in static PSRAM, one slot per ply, never on
 * the UI stack: mv[256] + score[256] + light copy made a 1,696 B
 * search frame (xtensa -fstack-usage), and hard difficulty recurses
 * three deep under hub/render frames — an estimated ~10,600 B chain
 * that exceeds the 10,240 B reduced UI-stack fallback taken when
 * internal RAM is short at boot. Slot 0 is ai_move's own move list;
 * slots 1..3 are search plies 1..3 (ai_move depth <= 3). Chess AI
 * runs only on the UI task and picco_chess_nodes is already a plain
 * static, so this scratch is not reentrant either. */
#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define PICCO_CHESS_EXT EXT_RAM_BSS_ATTR
#else
#define PICCO_CHESS_EXT
#endif
#define PICCO_CHESS_SCRATCH_PLIES 4
typedef struct {
    picco_chess_move_t mv[PICCO_CHESS_MAX_MOVES];
    int16_t score[PICCO_CHESS_MAX_MOVES];
    picco_chess_light_t light;
} picco_chess_scratch_t;
static PICCO_CHESS_EXT picco_chess_scratch_t
    picco_chess_scratch[PICCO_CHESS_SCRATCH_PLIES];

static inline int picco_chess_eval(const picco_chess_t *g)
{
    /* PSTs from White's side, rank 1 first. */
    static const int8_t pst_p[64] = {
         0,  0,  0,  0,  0,  0,  0,  0,
         5, 10, 10,-20,-20, 10, 10,  5,
         5, -5,-10,  0,  0,-10, -5,  5,
         0,  0,  0, 20, 20,  0,  0,  0,
         5,  5, 10, 25, 25, 10,  5,  5,
        10, 10, 20, 30, 30, 20, 10, 10,
        50, 50, 50, 50, 50, 50, 50, 50,
         0,  0,  0,  0,  0,  0,  0,  0 };
    static const int8_t pst_n[64] = {
       -50,-40,-30,-30,-30,-30,-40,-50,
       -40,-20,  0,  5,  5,  0,-20,-40,
       -30,  5, 10, 15, 15, 10,  5,-30,
       -30,  0, 15, 20, 20, 15,  0,-30,
       -30,  5, 15, 20, 20, 15,  5,-30,
       -30,  0, 10, 15, 15, 10,  0,-30,
       -40,-20,  0,  0,  0,  0,-20,-40,
       -50,-40,-30,-30,-30,-30,-40,-50 };
    static const int8_t pst_b[64] = {
       -20,-10,-10,-10,-10,-10,-10,-20,
       -10,  5,  0,  0,  0,  0,  5,-10,
       -10, 10, 10, 10, 10, 10, 10,-10,
       -10,  0, 10, 10, 10, 10,  0,-10,
       -10,  5,  5, 10, 10,  5,  5,-10,
       -10,  0,  5, 10, 10,  5,  0,-10,
       -10,  0,  0,  0,  0,  0,  0,-10,
       -20,-10,-10,-10,-10,-10,-10,-20 };
    static const int8_t pst_r[64] = {
         0,  0,  5, 10, 10,  5,  0,  0,
        -5,  0,  0,  0,  0,  0,  0, -5,
        -5,  0,  0,  0,  0,  0,  0, -5,
        -5,  0,  0,  0,  0,  0,  0, -5,
        -5,  0,  0,  0,  0,  0,  0, -5,
        -5,  0,  0,  0,  0,  0,  0, -5,
         5, 10, 10, 10, 10, 10, 10,  5,
         0,  0,  5, 10, 10,  5,  0,  0 };
    static const int8_t pst_q[64] = {
       -20,-10,-10, -5, -5,-10,-10,-20,
       -10,  0,  5,  0,  0,  5,  0,-10,
       -10,  5,  5,  5,  5,  5,  5,-10,
        -5,  0,  5,  5,  5,  5,  0, -5,
         0,  0,  5,  5,  5,  5,  0, -5,
       -10,  0,  5,  5,  5,  5,  0,-10,
       -10,  0,  0,  0,  0,  0,  0,-10,
       -20,-10,-10, -5, -5,-10,-10,-20 };
    static const int8_t pst_k[64] = {
        20, 30, 10,  0,  0, 10, 30, 20,
        20, 20,  0,  0,  0,  0, 20, 20,
       -10,-20,-20,-20,-20,-20,-20,-10,
       -20,-30,-30,-40,-40,-30,-30,-20,
       -30,-40,-40,-50,-50,-40,-40,-30,
       -30,-40,-40,-50,-50,-40,-40,-30,
       -30,-40,-40,-50,-50,-40,-40,-30,
       -30,-40,-40,-50,-50,-40,-40,-30 };
    static const int8_t *pst[7] = { 0, pst_p, pst_n, pst_b, pst_r,
                                     pst_q, pst_k };
    int s = 0;
    for (int i = 0; i < 64; i++) {
        int p = g->board[i];
        if (!p) continue;
        int a = picco_chess_abs(p);
        int sq = p > 0 ? i : (7 - picco_chess_rank(i)) * 8 +
                             picco_chess_file(i);
        s += picco_chess_sign(p) *
             (picco_chess_piece_value(p) + pst[a][sq]);
    }
    return s * g->side;             /* side-to-move relative */
}

static inline int picco_chess_search(picco_chess_t *g, int depth,
                                     int alpha, int beta, int ply)
{
    if (++picco_chess_nodes > PICCO_CHESS_NODE_CAP)
        return picco_chess_eval(g);
    if (g->halfmove >= 100) return 0;
    /* Scratch slot per ply (see above); ai_move depth <= 3 keeps
     * ply in 1..3. Out-of-range ply is unreachable from ai_move —
     * refuse by evaluating rather than aliasing another ply's
     * scratch mid-recursion. */
    if (ply < 1 || ply >= PICCO_CHESS_SCRATCH_PLIES)
        return picco_chess_eval(g);
    picco_chess_scratch_t *sc = &picco_chess_scratch[ply];
    picco_chess_move_t *mv = sc->mv;
    int n = picco_chess_legal_moves(g, mv, PICCO_CHESS_MAX_MOVES);
    if (!n)
        return picco_chess_in_check(g, g->side) ? -100000 + ply : 0;
    if (depth == 0) return picco_chess_eval(g);
    /* Captures first (MVV-LVA-ish) for alpha-beta pruning.
     * int16 is exact here: victim <= 900 (queen) + 800 (promo),
     * attacker term >= -56 (900/16), so score stays in [-56, 1700]. */
    int16_t *score = sc->score;
    for (int i = 0; i < n; i++) {
        int victim = picco_chess_piece_value(g->board[mv[i].to]);
        if (mv[i].promo) victim += 800;
        score[i] = (int16_t)(victim -
                   picco_chess_piece_value(g->board[mv[i].from]) / 16);
    }
    for (int i = 0; i < n; i++) {
        int best = i;
        for (int j = i + 1; j < n; j++)
            if (score[j] > score[best]) best = j;
        if (best != i) {
            picco_chess_move_t tm = mv[i]; mv[i] = mv[best]; mv[best] = tm;
            int16_t ts = score[i]; score[i] = score[best];
            score[best] = ts;
        }
        picco_chess_t *copy = picco_chess_copy_light(&sc->light, g);
        picco_chess_do(copy, mv[i]);
        int v = -picco_chess_search(copy, depth - 1, -beta, -alpha,
                                    ply + 1);
        if (v > alpha) alpha = v;
        if (alpha >= beta) break;
    }
    return alpha;
}

static inline int picco_chess_ai_move(const picco_chess_t *g,
                                      picco_chess_move_t *out)
{
    /* Slot 0 scratch (see above): this frame held mv[256] +
     * reply[256] + light on the UI stack under the search chain.
     * reply borrows slot 1's mv — it is dead before search ply 1
     * reuses that slot. */
    picco_chess_scratch_t *sc = &picco_chess_scratch[0];
    picco_chess_move_t *mv = sc->mv;
    int n = picco_chess_legal_moves(g, mv, PICCO_CHESS_MAX_MOVES);
    if (!n) return 0;
    int depth = g->difficulty == 0 ? 1 : g->difficulty == 1 ? 2 : 3;
    picco_chess_nodes = 0;
    int best = -2000000, best_i = 0;
    /* Deterministic jitter on Easy so dash blunders like a friend,
     * seeded from the position (no RNG state to persist). */
    uint32_t seed = picco_chess_hash(g) ^ (uint32_t)g->hist_n * 2654435761u;
    for (int i = 0; i < n; i++) {
        picco_chess_t *copy = picco_chess_copy_light(&sc->light, g);
        picco_chess_do(copy, mv[i]);
        int v;
        picco_chess_move_t *reply = picco_chess_scratch[1].mv;
        if (!picco_chess_legal_moves(copy, reply,
                                     PICCO_CHESS_MAX_MOVES) &&
            picco_chess_in_check(copy, copy->side))
            v = 100000;                          /* mate in one */
        else
            v = -picco_chess_search(copy, depth - 1, -2000000,
                                    2000000, 1);
        if (g->difficulty == 0) {
            seed = seed * 1664525u + 1013904223u;
            v += (int)((seed >> 16) % 240) - 120;
        }
        if (v > best) { best = v; best_i = i; }
    }
    *out = mv[best_i];
    return 1;
}

/* ─── Save blob: "CHS1" + meta + board nibbles + history ────────
 * History capped at the last 160 moves (undo + move list survive
 * resume; older repetition context is dropped). Checksummed. */
#define PICCO_CHESS_SAVE_HIST 160
#define PICCO_CHESS_SAVE_MAX (64 + PICCO_CHESS_SAVE_HIST * 11)

static inline int picco_chess_pack(const picco_chess_t *g, uint8_t *buf,
                                   int cap)
{
    int hist = g->hist_n > PICCO_CHESS_SAVE_HIST
                   ? PICCO_CHESS_SAVE_HIST : g->hist_n;
    int len = 52 + hist * 11 + 1;
    if (cap < len) return 0;
    memset(buf, 0, len);
    memcpy(buf, "CHS1", 4);
    buf[4] = (uint8_t)(g->side + 1);
    buf[5] = g->castle;
    buf[6] = (uint8_t)(g->ep + 1);
    buf[7] = g->halfmove;
    buf[8] = (uint8_t)(g->human + 1);
    buf[9] = (uint8_t)g->difficulty;
    buf[10] = (uint8_t)(g->fullmove & 0xFF);
    buf[11] = (uint8_t)((g->fullmove >> 8) & 0xFF);
    memcpy(buf + 12, &g->start_hash, 4);
    for (int i = 0; i < 64; i++) {
        uint8_t nib = (uint8_t)(g->board[i] + 8);
        if (i & 1) buf[16 + i / 2] |= (uint8_t)(nib << 4);
        else buf[16 + i / 2] = nib;
    }
    buf[48] = (uint8_t)hist;
    buf[49] = (uint8_t)((hist >> 8) & 0xFF);
    int at = 52;
    for (int i = g->hist_n - hist; i < g->hist_n; i++) {
        const picco_chess_hist_t *h = &g->hist[i];
        buf[at++] = (uint8_t)h->from;
        buf[at++] = (uint8_t)h->to;
        buf[at++] = (uint8_t)h->promo;
        buf[at++] = (uint8_t)(h->captured + 8);
        buf[at++] = h->castle;
        buf[at++] = (uint8_t)(h->ep + 1);
        buf[at++] = h->halfmove;
        memcpy(buf + at, &h->hash, 4);
        at += 4;
    }
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++)
        sum = (uint8_t)(sum + buf[i] * 31 + i);
    buf[len - 1] = sum;
    return len;
}

static inline int picco_chess_unpack(picco_chess_t *g, const uint8_t *buf,
                                     int len)
{
    /* Two passes, no full picco_chess_t local: open_chess already
     * holds the 1824 B save buffer on the UI stack, and a 3.2 KB
     * tmp under it risks the 10 KB reduced fallback. Validate into
     * a light head copy first so *g stays untouched on failure,
     * then fill *g in place. */
    if (!buf || len < 53 || len > PICCO_CHESS_SAVE_MAX) return 0;
    if (memcmp(buf, "CHS1", 4) != 0) return 0;
    uint8_t sum = 0;
    for (int i = 0; i < len - 1; i++)
        sum = (uint8_t)(sum + buf[i] * 31 + i);
    if (sum != buf[len - 1]) return 0;
    int hist = buf[48] | (buf[49] << 8);
    if (hist > PICCO_CHESS_SAVE_HIST || len != 52 + hist * 11 + 1)
        return 0;
    if (buf[4] > 2 || buf[8] > 2 || buf[9] > 2) return 0;
    picco_chess_light_t light;
    memset(&light, 0, sizeof(light));
    picco_chess_t *tmp = (picco_chess_t *)&light;
    tmp->side = (int8_t)(buf[4] - 1);
    if (tmp->side != 1 && tmp->side != -1) return 0;
    tmp->castle = buf[5] & 15;
    tmp->ep = (int8_t)(buf[6] - 1);
    if (tmp->ep < -1 || tmp->ep > 63) return 0;
    tmp->halfmove = buf[7];
    tmp->human = (int8_t)(buf[8] - 1);
    if (tmp->human != 1 && tmp->human != -1) return 0;
    tmp->difficulty = (int8_t)buf[9];
    tmp->fullmove = buf[10] | (buf[11] << 8);
    if (tmp->fullmove < 1 || tmp->fullmove > 10000) return 0;
    memcpy(&tmp->start_hash, buf + 12, 4);
    int kings_w = 0, kings_b = 0;
    for (int i = 0; i < 64; i++) {
        int nib = (i & 1) ? (buf[16 + i / 2] >> 4)
                          : (buf[16 + i / 2] & 15);
        int pc = nib - 8;
        if (pc < -6 || pc > 6) return 0;
        if (picco_chess_abs(pc) == PICCO_CHESS_P &&
            (picco_chess_rank(i) == 0 || picco_chess_rank(i) == 7))
            return 0;
        if (pc == PICCO_CHESS_K) kings_w++;
        if (pc == -PICCO_CHESS_K) kings_b++;
        tmp->board[i] = (int8_t)pc;
    }
    if (kings_w != 1 || kings_b != 1) return 0;
    /* Side not to move must not be in check (illegal position). */
    if (picco_chess_in_check(tmp, -tmp->side)) return 0;
    for (int i = 0; i < hist; i++) {
        const uint8_t *e = buf + 52 + i * 11;
        int from = (int8_t)e[0], to = (int8_t)e[1];
        int promo = (int8_t)e[2], captured = (int8_t)(e[3] - 8);
        int ep = (int8_t)(e[5] - 1);
        if (from < 0 || from > 63 || to < 0 || to > 63 ||
            promo < 0 || promo > 5 || promo == 1 ||
            captured < -6 || captured > 6 || ep < -1 || ep > 63)
            return 0;
    }
    memset(g, 0, sizeof(*g));
    memcpy(g, &light, sizeof(light));
    for (int i = 0; i < hist; i++) {
        const uint8_t *e = buf + 52 + i * 11;
        picco_chess_hist_t *h = &g->hist[i];
        h->from = (int8_t)e[0];
        h->to = (int8_t)e[1];
        h->promo = (int8_t)e[2];
        h->captured = (int8_t)(e[3] - 8);
        h->castle = e[4] & 15;
        h->ep = (int8_t)(e[5] - 1);
        h->halfmove = e[6];
        memcpy(&h->hash, e + 7, 4);
    }
    g->hist_n = hist;
    return 1;
}

#endif /* PICCO_CHESS_H */
