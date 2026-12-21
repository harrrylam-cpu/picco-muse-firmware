/* Match-3 gem swap: pure logic, no platform deps. 8x8 board,
 * idx = row*8+col, row 0 = top. Cell byte: low nibble type
 * (0 empty transient, 1..6 gems, 7 bomb), high nibble special
 * (0 none, 1 clears its row when matched, 2 clears its column).
 * Swap adjacent gems; a swap making no match reverts free.
 * Match 4 leaves a line gem, match 5 (or an L/T cross) leaves a
 * bomb; swapping a bomb with a gem clears every gem of that type.
 * Cascades multiply score (chain x1, x2, ...). Modes: endless
 * (best score) and moves (30 moves to hit the level target).
 * Resolution is stepped so the UI can show each cascade beat:
 * begin_swap -> resolve_step (CLEARED/FELL/...)* -> DONE.
 * Host-tested in tests/test_picco_match3.c. */
#ifndef PICCO_MATCH3_H
#define PICCO_MATCH3_H

#include <stdint.h>
#include <string.h>

#define PICCO_M3_TYPES 6
#define PICCO_M3_BOMB 7
#define PICCO_M3_SPEC_NONE 0
#define PICCO_M3_SPEC_ROW 1
#define PICCO_M3_SPEC_COL 2
#define PICCO_M3_TYPE(v) ((v) & 15)
#define PICCO_M3_SPEC(v) (((v) >> 4) & 15)

#define PICCO_M3_ENDLESS 0
#define PICCO_M3_MOVES 1
#define PICCO_M3_PLAYING 0
#define PICCO_M3_WON 1
#define PICCO_M3_LOST 2

#define PICCO_M3_SWAP_OK 0
#define PICCO_M3_SWAP_BAD 1     /* not adjacent / not playing */

#define PICCO_M3_STEP_CLEARED 0  /* mask filled, gems removed */
#define PICCO_M3_STEP_FELL 1     /* gravity + refill applied */
#define PICCO_M3_STEP_DONE 2     /* settled, back to idle */
#define PICCO_M3_STEP_REVERTED 3 /* swap made no match, undone */

#define PICCO_M3_SAVE_MAX 160

typedef struct {
    uint8_t board[64];
    uint8_t mode;
    uint8_t state;          /* PLAYING / WON / LOST */
    uint8_t phase;          /* 0 idle, 1 resolving */
    uint8_t chain;          /* cascade depth of current resolve */
    int16_t level;
    int16_t moves_left;
    int32_t score;
    int32_t target;
    int32_t best;           /* endless best score, persists */
    int16_t best_level;     /* highest moves level reached */
    int32_t moves_made;
    int32_t cleared_total;
    uint32_t rng;
    /* transient resolve state (not saved; save only when idle) */
    int8_t swap_a, swap_b;
    uint8_t pending[64];    /* cells cleared, awaiting gravity */
    uint8_t has_pending;
    int16_t last_cleared;   /* gems cleared in last step */
    int32_t last_gain;      /* score gained in last step */
    int8_t last_special;    /* special created in last step, 0 none */
    uint8_t shuffled;       /* last finish auto-shuffled a dead board */
} picco_m3_t;

static inline uint32_t picco_m3_rand(picco_m3_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline int32_t picco_m3_target_for_level(int level)
{
    if (level < 1) level = 1;
    return 1500 + (level - 1) * 600;
}

/* Cells in any run of 3+ same type (bomb/empty never match).
 * Fills mask[64] if given; returns matched cell count. */
static inline int picco_m3_find_matches(const picco_m3_t *g,
                                        uint8_t *mask)
{
    uint8_t m[64];
    memset(m, 0, sizeof(m));
    for (int r = 0; r < 8; r++) {
        int c = 0;
        while (c < 8) {
            int t = PICCO_M3_TYPE(g->board[r * 8 + c]);
            int n = 1;
            while (c + n < 8 &&
                   PICCO_M3_TYPE(g->board[r * 8 + c + n]) == t) n++;
            if (t >= 1 && t <= PICCO_M3_TYPES && n >= 3)
                for (int k = 0; k < n; k++) m[r * 8 + c + k] = 1;
            c += n;
        }
    }
    for (int c = 0; c < 8; c++) {
        int r = 0;
        while (r < 8) {
            int t = PICCO_M3_TYPE(g->board[r * 8 + c]);
            int n = 1;
            while (r + n < 8 &&
                   PICCO_M3_TYPE(g->board[(r + n) * 8 + c]) == t) n++;
            if (t >= 1 && t <= PICCO_M3_TYPES && n >= 3)
                for (int k = 0; k < n; k++) m[(r + k) * 8 + c] = 1;
            r += n;
        }
    }
    int total = 0;
    for (int i = 0; i < 64; i++) total += m[i];
    if (mask) memcpy(mask, m, 64);
    return total;
}

static inline int picco_m3_adjacent(int a, int b)
{
    if (a < 0 || a >= 64 || b < 0 || b >= 64) return 0;
    int dr = a / 8 - b / 8; if (dr < 0) dr = -dr;
    int dc = a % 8 - b % 8; if (dc < 0) dc = -dc;
    return dr + dc == 1;
}

/* Would swapping a,b make a match (or involve a bomb)? Board is
 * restored before returning. */
static inline int picco_m3_swap_works(picco_m3_t *g, int a, int b)
{
    if (!picco_m3_adjacent(a, b)) return 0;
    if (PICCO_M3_TYPE(g->board[a]) == PICCO_M3_BOMB ||
        PICCO_M3_TYPE(g->board[b]) == PICCO_M3_BOMB) return 1;
    uint8_t tmp = g->board[a];
    g->board[a] = g->board[b]; g->board[b] = tmp;
    int ok = picco_m3_find_matches(g, NULL) > 0;
    tmp = g->board[a];
    g->board[a] = g->board[b]; g->board[b] = tmp;
    return ok;
}

static inline int picco_m3_hint(picco_m3_t *g, int *out_a, int *out_b)
{
    static const int dirs[2] = {1, 8};
    for (int i = 0; i < 64; i++)
        for (int d = 0; d < 2; d++) {
            int j = i + dirs[d];
            if (j >= 64) continue;
            if (dirs[d] == 1 && i % 8 == 7) continue;
            if (picco_m3_swap_works(g, i, j)) {
                if (out_a) *out_a = i;
                if (out_b) *out_b = j;
                return 1;
            }
        }
    return 0;
}

static inline int picco_m3_has_move(picco_m3_t *g)
{
    return picco_m3_hint(g, NULL, NULL);
}

/* Fresh board: no initial matches, at least one legal swap. */
static inline void picco_m3_gen_board(picco_m3_t *g)
{
    for (int attempt = 0; attempt < 200; attempt++) {
        for (int r = 0; r < 8; r++)
            for (int c = 0; c < 8; c++) {
                int t;
                do {
                    t = 1 + (int)(picco_m3_rand(g) % PICCO_M3_TYPES);
                } while ((c >= 2 &&
                          PICCO_M3_TYPE(g->board[r * 8 + c - 1]) == t &&
                          PICCO_M3_TYPE(g->board[r * 8 + c - 2]) == t) ||
                         (r >= 2 &&
                          PICCO_M3_TYPE(g->board[(r - 1) * 8 + c]) == t &&
                          PICCO_M3_TYPE(g->board[(r - 2) * 8 + c]) == t));
                g->board[r * 8 + c] = (uint8_t)t;
            }
        if (picco_m3_has_move(g)) return;
    }
}

/* Dead board -> fresh board. Returns 1 if it shuffled. */
static inline int picco_m3_ensure_move(picco_m3_t *g)
{
    if (picco_m3_has_move(g)) return 0;
    picco_m3_gen_board(g);
    return 1;
}

static inline void picco_m3_start_run(picco_m3_t *g)
{
    g->state = PICCO_M3_PLAYING;
    g->phase = 0;
    g->chain = 0;
    g->score = 0;
    g->moves_made = 0;
    g->cleared_total = 0;
    g->has_pending = 0;
    g->shuffled = 0;
    g->last_cleared = 0;
    g->last_gain = 0;
    g->last_special = 0;
    if (g->mode == PICCO_M3_MOVES) {
        g->moves_left = 30;
        g->target = picco_m3_target_for_level(g->level);
        if (g->level > g->best_level) g->best_level = g->level;
    } else {
        g->moves_left = 0;
        g->target = 0;
    }
    picco_m3_gen_board(g);
}

static inline void picco_m3_init(picco_m3_t *g, int mode)
{
    int32_t best = g->best;
    int16_t best_level = g->best_level;
    uint32_t rng = g->rng ? g->rng : 0x9E3779B9u;
    if (g->mode == PICCO_M3_ENDLESS && g->score > best)
        best = g->score;
    memset(g, 0, sizeof(*g));
    g->best = best;
    g->best_level = best_level;
    g->rng = rng;
    g->mode = (uint8_t)(mode == PICCO_M3_MOVES ? PICCO_M3_MOVES
                                               : PICCO_M3_ENDLESS);
    g->level = 1;
    picco_m3_start_run(g);
}

static inline void picco_m3_next_level(picco_m3_t *g)
{
    if (g->mode != PICCO_M3_MOVES) return;
    g->level++;
    picco_m3_start_run(g);
}

/* Validate + perform the swap; resolution via resolve_step. */
static inline int picco_m3_begin_swap(picco_m3_t *g, int a, int b)
{
    if (g->state != PICCO_M3_PLAYING || g->phase != 0)
        return PICCO_M3_SWAP_BAD;
    if (!picco_m3_adjacent(a, b)) return PICCO_M3_SWAP_BAD;
    uint8_t tmp = g->board[a];
    g->board[a] = g->board[b]; g->board[b] = tmp;
    g->swap_a = (int8_t)a;
    g->swap_b = (int8_t)b;
    g->chain = 0;
    g->phase = 1;
    g->has_pending = 0;
    g->shuffled = 0;
    return PICCO_M3_SWAP_OK;
}

/* Expand a clear mask through line specials until stable. */
static inline void picco_m3_expand_specials(const picco_m3_t *g,
                                            uint8_t *mask)
{
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int i = 0; i < 64; i++) {
            if (!mask[i]) continue;
            int spec = PICCO_M3_SPEC(g->board[i]);
            if (spec == PICCO_M3_SPEC_ROW) {
                for (int c = 0; c < 8; c++)
                    if (!mask[(i / 8) * 8 + c]) {
                        mask[(i / 8) * 8 + c] = 1; changed = 1;
                    }
            } else if (spec == PICCO_M3_SPEC_COL) {
                for (int r = 0; r < 8; r++)
                    if (!mask[r * 8 + i % 8]) {
                        mask[r * 8 + i % 8] = 1; changed = 1;
                    }
            }
        }
    }
}

/* Longest run through the matches; reports survivor cell + the
 * special it should become (0 = plain clear). */
static inline int picco_m3_special_for(const picco_m3_t *g,
                                       const uint8_t *mask,
                                       int *survivor)
{
    int best_len = 0, best_cell = -1, best_spec = 0;
    /* Horizontal runs. */
    for (int r = 0; r < 8; r++) {
        int c = 0;
        while (c < 8) {
            if (!mask[r * 8 + c]) { c++; continue; }
            int t = PICCO_M3_TYPE(g->board[r * 8 + c]);
            int n = 1;
            while (c + n < 8 && mask[r * 8 + c + n] &&
                   PICCO_M3_TYPE(g->board[r * 8 + c + n]) == t) n++;
            if (n >= 4 && n > best_len) {
                best_len = n;
                best_spec = n >= 5 ? PICCO_M3_BOMB : PICCO_M3_SPEC_ROW;
                best_cell = r * 8 + c + n / 2;
                if (g->swap_a >= r * 8 + c && g->swap_a < r * 8 + c + n)
                    best_cell = g->swap_a;
                else if (g->swap_b >= r * 8 + c &&
                         g->swap_b < r * 8 + c + n)
                    best_cell = g->swap_b;
            }
            c += n;
        }
    }
    for (int c = 0; c < 8; c++) {
        int r = 0;
        while (r < 8) {
            if (!mask[r * 8 + c]) { r++; continue; }
            int t = PICCO_M3_TYPE(g->board[r * 8 + c]);
            int n = 1;
            while (r + n < 8 && mask[(r + n) * 8 + c] &&
                   PICCO_M3_TYPE(g->board[(r + n) * 8 + c]) == t) n++;
            if (n >= 4 && n > best_len) {
                best_len = n;
                best_spec = n >= 5 ? PICCO_M3_BOMB : PICCO_M3_SPEC_COL;
                best_cell = (r + n / 2) * 8 + c;
                if (g->swap_a % 8 == c && g->swap_a / 8 >= r &&
                    g->swap_a / 8 < r + n)
                    best_cell = g->swap_a;
                else if (g->swap_b % 8 == c && g->swap_b / 8 >= r &&
                         g->swap_b / 8 < r + n)
                    best_cell = g->swap_b;
            }
            r += n;
        }
    }
    if (best_spec == 0) {
        /* L/T cross: a cell matched both ways makes a bomb. */
        for (int i = 0; i < 64 && best_spec == 0; i++) {
            if (!mask[i]) continue;
            int r = i / 8, c = i % 8, t = PICCO_M3_TYPE(g->board[i]);
            int h = 1, v = 1;
            for (int k = c - 1; k >= 0 &&
                 PICCO_M3_TYPE(g->board[r * 8 + k]) == t; k--) h++;
            for (int k = c + 1; k < 8 &&
                 PICCO_M3_TYPE(g->board[r * 8 + k]) == t; k++) h++;
            for (int k = r - 1; k >= 0 &&
                 PICCO_M3_TYPE(g->board[k * 8 + c]) == t; k--) v++;
            for (int k = r + 1; k < 8 &&
                 PICCO_M3_TYPE(g->board[k * 8 + c]) == t; k++) v++;
            if (h >= 3 && v >= 3) {
                best_spec = PICCO_M3_BOMB;
                best_cell = i;
            }
        }
    }
    if (survivor) *survivor = best_cell;
    return best_spec;
}

static inline void picco_m3_settle_end(picco_m3_t *g)
{
    g->phase = 0;
    g->chain = 0;
    if (g->mode == PICCO_M3_ENDLESS) {
        if (g->score > g->best) g->best = g->score;
    } else if (g->score >= g->target) {
        g->score += g->moves_left * 20;   /* unused-move bonus */
        g->state = PICCO_M3_WON;
        if (g->level > g->best_level) g->best_level = g->level;
    } else if (g->moves_left <= 0) {
        g->state = PICCO_M3_LOST;
    }
    if (g->state == PICCO_M3_PLAYING)
        g->shuffled = (uint8_t)picco_m3_ensure_move(g);
}

/* One cascade beat. mask (optional) receives cleared cells on
 * STEP_CLEARED. Call until STEP_DONE / STEP_REVERTED. */
static inline int picco_m3_resolve_step(picco_m3_t *g, uint8_t *mask)
{
    if (g->phase == 0) return PICCO_M3_STEP_DONE;
    if (g->has_pending) {
        /* Gravity: compact each column down, refill from the top. */
        for (int c = 0; c < 8; c++) {
            int write = 7;
            for (int r = 7; r >= 0; r--) {
                uint8_t v = g->board[r * 8 + c];
                if (v) {
                    g->board[write * 8 + c] = v;
                    if (write != r) g->board[r * 8 + c] = 0;
                    write--;
                }
            }
            for (int r = write; r >= 0; r--)
                g->board[r * 8 + c] =
                    (uint8_t)(1 + picco_m3_rand(g) % PICCO_M3_TYPES);
        }
        g->has_pending = 0;
        return PICCO_M3_STEP_FELL;
    }

    uint8_t clear[64];
    memset(clear, 0, sizeof(clear));
    int bomb_swap = g->chain == 0 &&
        (PICCO_M3_TYPE(g->board[g->swap_a]) == PICCO_M3_BOMB ||
         PICCO_M3_TYPE(g->board[g->swap_b]) == PICCO_M3_BOMB);
    int special = 0, survivor = -1;
    if (bomb_swap) {
        int ba = PICCO_M3_TYPE(g->board[g->swap_a]) == PICCO_M3_BOMB;
        int other = ba ? g->swap_b : g->swap_a;
        int t = PICCO_M3_TYPE(g->board[other]);
        clear[g->swap_a] = 1;
        clear[g->swap_b] = 1;
        if (t == PICCO_M3_BOMB) {
            memset(clear, 1, 64);          /* bomb + bomb: all */
        } else {
            for (int i = 0; i < 64; i++)
                if (PICCO_M3_TYPE(g->board[i]) == t) clear[i] = 1;
        }
    } else {
        if (picco_m3_find_matches(g, clear) == 0) {
            if (g->chain == 0) {
                uint8_t tmp = g->board[g->swap_a];
                g->board[g->swap_a] = g->board[g->swap_b];
                g->board[g->swap_b] = tmp;
                g->phase = 0;
                return PICCO_M3_STEP_REVERTED;
            }
            picco_m3_settle_end(g);
            return PICCO_M3_STEP_DONE;
        }
        special = picco_m3_special_for(g, clear, &survivor);
    }
    picco_m3_expand_specials(g, clear);
    if (special && survivor >= 0) clear[survivor] = 0;

    if (g->chain == 0) {                   /* a real move happened */
        g->moves_made++;
        if (g->mode == PICCO_M3_MOVES && g->moves_left > 0)
            g->moves_left--;
    }
    g->chain++;
    int n = 0;
    for (int i = 0; i < 64; i++) n += clear[i];
    int32_t gain = (int32_t)n * 10 * g->chain;
    if (special == PICCO_M3_SPEC_ROW || special == PICCO_M3_SPEC_COL)
        gain += 40;
    if (special == PICCO_M3_BOMB) gain += 100;
    g->score += gain;
    g->cleared_total += n;
    g->last_cleared = (int16_t)n;
    g->last_gain = gain;
    g->last_special = (int8_t)(special == PICCO_M3_BOMB ? PICCO_M3_BOMB
                                                        : special);
    if (mask) memcpy(mask, clear, 64);
    for (int i = 0; i < 64; i++)
        if (clear[i]) g->board[i] = 0;
    if (special && survivor >= 0) {
        if (special == PICCO_M3_BOMB)
            g->board[survivor] = PICCO_M3_BOMB;
        else
            g->board[survivor] = (uint8_t)(
                PICCO_M3_TYPE(g->board[survivor]) | (special << 4));
    }
    memcpy(g->pending, clear, 64);
    g->has_pending = 1;
    return PICCO_M3_STEP_CLEARED;
}

/* Resolve everything at once (pause/save, tests). */
static inline void picco_m3_finish(picco_m3_t *g)
{
    for (int guard = 0; guard < 200 && g->phase; guard++) {
        int rc = picco_m3_resolve_step(g, NULL);
        if (rc == PICCO_M3_STEP_DONE || rc == PICCO_M3_STEP_REVERTED)
            break;
    }
    g->phase = 0;
    g->has_pending = 0;
}

/* ─── save / load (idle boards only) ─────────────────────────────── */
static inline uint32_t picco_m3_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static inline int picco_m3_pack(const picco_m3_t *g, uint8_t *buf,
                                int cap)
{
    if (cap < 100) return 0;
    int o = 0;
    buf[o++] = 'M'; buf[o++] = '3'; buf[o++] = 1;
    buf[o++] = g->mode;
    buf[o++] = g->state;
    buf[o++] = (uint8_t)(g->level & 255);
    buf[o++] = (uint8_t)(g->level >> 8);
    buf[o++] = (uint8_t)(g->moves_left & 255);
    buf[o++] = (uint8_t)(g->moves_left >> 8);
    buf[o++] = (uint8_t)(g->best_level & 255);
    buf[o++] = (uint8_t)(g->best_level >> 8);
    int32_t vals[4] = {g->score, g->best, g->moves_made,
                       g->cleared_total};
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++)
            buf[o++] = (uint8_t)(vals[i] >> (8 * k));
    for (int k = 0; k < 4; k++)
        buf[o++] = (uint8_t)(g->rng >> (8 * k));
    memcpy(buf + o, g->board, 64);
    o += 64;
    uint32_t h = picco_m3_fnv(buf, o);
    for (int k = 0; k < 4; k++) buf[o++] = (uint8_t)(h >> (8 * k));
    return o;
}

static inline int picco_m3_unpack(picco_m3_t *g, const uint8_t *buf,
                                  int len)
{
    if (len != 3 + 2 + 6 + 16 + 4 + 64 + 4) return 0;
    if (buf[0] != 'M' || buf[1] != '3' || buf[2] != 1) return 0;
    uint32_t h = picco_m3_fnv(buf, len - 4);
    uint32_t stored = 0;
    for (int k = 0; k < 4; k++)
        stored |= (uint32_t)buf[len - 4 + k] << (8 * k);
    if (h != stored) return 0;
    picco_m3_t t;
    memset(&t, 0, sizeof(t));
    int o = 3;
    t.mode = buf[o++];
    t.state = buf[o++];
    t.level = (int16_t)(buf[o] | (buf[o + 1] << 8)); o += 2;
    t.moves_left = (int16_t)(buf[o] | (buf[o + 1] << 8)); o += 2;
    t.best_level = (int16_t)(buf[o] | (buf[o + 1] << 8)); o += 2;
    int32_t vals[4];
    for (int i = 0; i < 4; i++) {
        vals[i] = 0;
        for (int k = 0; k < 4; k++)
            vals[i] |= (int32_t)buf[o++] << (8 * k);
    }
    t.score = vals[0]; t.best = vals[1];
    t.moves_made = vals[2]; t.cleared_total = vals[3];
    t.rng = 0;
    for (int k = 0; k < 4; k++)
        t.rng |= (uint32_t)buf[o++] << (8 * k);
    memcpy(t.board, buf + o, 64);
    if (t.mode > 1 || t.state > 2) return 0;
    if (t.level < 1 || t.level > 999) return 0;
    if (t.moves_left < 0 || t.moves_left > 30) return 0;
    if (t.score < 0 || t.best < 0) return 0;
    for (int i = 0; i < 64; i++) {
        int ty = PICCO_M3_TYPE(t.board[i]);
        int sp = PICCO_M3_SPEC(t.board[i]);
        if (ty < 1 || ty > PICCO_M3_BOMB) return 0;
        if (sp > PICCO_M3_SPEC_COL) return 0;
        if (ty == PICCO_M3_BOMB && sp != 0) return 0;
    }
    t.target = t.mode == PICCO_M3_MOVES
                   ? picco_m3_target_for_level(t.level) : 0;
    *g = t;
    return 1;
}

#endif
