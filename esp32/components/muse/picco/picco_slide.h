/* Sliding Blocks (15-puzzle) pure logic: 3x3/4x4/5x5, numbers or
 * dash picture tiles (rendering only; tiles are ids either way).
 * Tap a tile in the blank's row/column and the whole segment
 * slides (one tap = one move). Shuffle is a random permutation
 * parity-fixed to always be solvable. Header-only, host-tested. */
#ifndef PICCO_SLIDE_H
#define PICCO_SLIDE_H

#include <stdint.h>
#include <string.h>

#define PICCO_SLD_MAX 5
#define PICCO_SLD_UNDO_MAX 256
#define PICCO_SLD_NUMBERS 0
#define PICCO_SLD_PICTURE 1
#define PICCO_SLD_SAVE_MAX 384

typedef struct {
    uint8_t size;                 /* 3, 4 or 5 */
    uint8_t mode;                 /* PICCO_SLD_NUMBERS / _PICTURE */
    uint8_t board[PICCO_SLD_MAX * PICCO_SLD_MAX];  /* tile ids, 0=blank */
    uint8_t won;
    uint16_t moves;
    uint32_t seconds;             /* banked timer */
    uint16_t undo_len;
    uint8_t undo[PICCO_SLD_UNDO_MAX];  /* blank index before each tap */
    uint16_t best_moves[3];       /* per size-3, 0 = none */
    uint32_t best_secs[3];
    uint16_t played[3];
    uint16_t won_count[3];
    uint16_t won_best_prev;       /* best_moves before this win */
    uint32_t won_secs_prev;       /* best_secs before this win */
    uint32_t rng;
} picco_sld_t;

static uint32_t picco_sld_rand(picco_sld_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static int picco_sld_blank(const picco_sld_t *g)
{
    int n = g->size * g->size;
    for (int i = 0; i < n; i++)
        if (g->board[i] == 0) return i;
    return -1;
}

static int picco_sld_solved(const picco_sld_t *g)
{
    int n = g->size * g->size;
    for (int i = 0; i < n - 1; i++)
        if (g->board[i] != i + 1) return 0;
    return g->board[n - 1] == 0;
}

static int picco_sld_home_count(const picco_sld_t *g)
{
    int n = g->size * g->size, home = 0;
    for (int i = 0; i < n - 1; i++)
        if (g->board[i] == i + 1) home++;
    return home;
}

/* Parity rule: odd width needs even inversions; even width needs
 * inversions + blank-row-from-bottom odd. */
static int picco_sld_solvable(const picco_sld_t *g)
{
    int n = g->size * g->size, inv = 0;
    for (int i = 0; i < n; i++) {
        if (!g->board[i]) continue;
        for (int j = i + 1; j < n; j++)
            if (g->board[j] && g->board[j] < g->board[i]) inv++;
    }
    if (g->size % 2 == 1) return (inv % 2) == 0;
    int blank = picco_sld_blank(g);
    int row_from_bottom = g->size - blank / g->size;
    return ((inv + row_from_bottom) % 2) == 1;
}

static void picco_sld_shuffle(picco_sld_t *g)
{
    int n = g->size * g->size;
    for (;;) {
        for (int i = 0; i < n; i++) g->board[i] = (uint8_t)i;
        /* board holds 0..n-1; solved order is 1..n-1,0, so shuffle
         * the ids then parity-fix by swapping two tiles. */
        for (int i = n - 1; i > 0; i--) {
            int j = (int)(picco_sld_rand(g) % (uint32_t)(i + 1));
            uint8_t t = g->board[i];
            g->board[i] = g->board[j];
            g->board[j] = t;
        }
        if (!picco_sld_solvable(g)) {
            int first = -1;
            for (int i = 0; i < n; i++) {
                if (!g->board[i]) continue;
                if (first < 0) { first = i; continue; }
                uint8_t t = g->board[first];
                g->board[first] = g->board[i];
                g->board[i] = t;
                break;
            }
        }
        if (!picco_sld_solved(g) && picco_sld_home_count(g) < n - 4)
            break;   /* scrambled enough to be a game */
    }
}

static void picco_sld_new(picco_sld_t *g, int size, int mode,
                         uint32_t seed)
{
    if (size < 3) size = 3;
    if (size > PICCO_SLD_MAX) size = PICCO_SLD_MAX;
    g->size = (uint8_t)size;
    g->mode = (uint8_t)(mode == PICCO_SLD_PICTURE ? 1 : 0);
    g->moves = 0;
    g->seconds = 0;
    g->won = 0;
    g->undo_len = 0;
    g->rng = seed ? seed : 0x1234567u;
    if (g->played[size - 3] < 0xFFFF) g->played[size - 3]++;
    picco_sld_shuffle(g);
}

static void picco_sld_init(picco_sld_t *g, int size, int mode,
                          uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    picco_sld_new(g, size, mode, seed);
}

/* Slide the segment between idx and the blank. Returns tiles
 * moved, 0 if idx is not in the blank's row/column (or won). */
static int picco_sld_slide(picco_sld_t *g, int idx)
{
    int n = g->size * g->size;
    if (g->won || idx < 0 || idx >= n) return 0;
    int blank = picco_sld_blank(g);
    if (blank < 0 || idx == blank) return 0;
    int br = blank / g->size, bc = blank % g->size;
    int r = idx / g->size, c = idx % g->size;
    if (r != br && c != bc) return 0;
    if (g->undo_len >= PICCO_SLD_UNDO_MAX) {
        memmove(g->undo, g->undo + 1, PICCO_SLD_UNDO_MAX - 1);
        g->undo_len = PICCO_SLD_UNDO_MAX - 1;
    }
    g->undo[g->undo_len++] = (uint8_t)blank;
    int step = (r == br) ? (c > bc ? 1 : -1)
                         : (r > br ? g->size : -g->size);
    int moved = 0;
    for (int at = blank; at != idx; at += step) {
        g->board[at] = g->board[at + step];
        moved++;
    }
    g->board[idx] = 0;
    if (g->moves < 0xFFFF) g->moves++;
    if (picco_sld_solved(g)) {
        g->won = 1;
        int k = g->size - 3;
        if (g->won_count[k] < 0xFFFF) g->won_count[k]++;
        g->won_best_prev = g->best_moves[k];
        g->won_secs_prev = g->best_secs[k];
        if (!g->best_moves[k] || g->moves < g->best_moves[k])
            g->best_moves[k] = g->moves;
        if (g->seconds && (!g->best_secs[k] ||
                           g->seconds < g->best_secs[k]))
            g->best_secs[k] = g->seconds;
    }
    return moved;
}

static int picco_sld_undo(picco_sld_t *g)
{
    if (!g->undo_len) return 0;
    int target = g->undo[g->undo_len - 1];
    int blank = picco_sld_blank(g);
    if (blank < 0 || target == blank) return 0;
    int br = blank / g->size, bc = blank % g->size;
    int r = target / g->size, c = target % g->size;
    if (r != br && c != bc) return 0;
    int was_won = g->won;
    g->won = 0;   /* let the reverse slide run */
    int step = (r == br) ? (c > bc ? 1 : -1)
                         : (r > br ? g->size : -g->size);
    for (int at = blank; at != target; at += step)
        g->board[at] = g->board[at + step];
    g->board[target] = 0;
    g->undo_len--;
    if (g->moves) g->moves--;
    if (was_won) {
        int k = g->size - 3;
        if (g->won_count[k]) g->won_count[k]--;
        g->best_moves[k] = g->won_best_prev;
        g->best_secs[k] = g->won_secs_prev;
    }
    return 1;
}

static int picco_sld_manhattan(const picco_sld_t *g)
{
    int n = g->size * g->size, sum = 0;
    for (int i = 0; i < n; i++) {
        int tile = g->board[i];
        if (!tile) continue;
        int home = tile - 1;
        int dr = i / g->size - home / g->size;
        int dc = i % g->size - home % g->size;
        sum += (dr < 0 ? -dr : dr) + (dc < 0 ? -dc : dc);
    }
    return sum;
}

/* Hint: the tile next to the blank whose slide most reduces the
 * total Manhattan distance (never the immediate undo unless it is
 * the only improving move). -1 when already solved. */
static int picco_sld_hint(const picco_sld_t *g)
{
    if (g->won || picco_sld_solved(g)) return -1;
    int blank = picco_sld_blank(g);
    if (blank < 0) return -1;
    int br = blank / g->size, bc = blank % g->size;
    static const int DR[4] = {-1, 1, 0, 0};
    static const int DC[4] = {0, 0, -1, 1};
    int last_blank = g->undo_len ? g->undo[g->undo_len - 1] : -1;
    int best = -1, best_score = 1 << 30;
    for (int d = 0; d < 4; d++) {
        int r = br + DR[d], c = bc + DC[d];
        if (r < 0 || r >= g->size || c < 0 || c >= g->size) continue;
        int idx = r * g->size + c;
        picco_sld_t copy = *g;
        copy.undo_len = 0;
        if (!picco_sld_slide(&copy, idx)) continue;
        int score = picco_sld_manhattan(&copy) * 4 -
                    picco_sld_home_count(&copy);
        if (idx == last_blank) score += 2;   /* avoid undo loops */
        if (score < best_score) {
            best_score = score;
            best = idx;
        }
    }
    return best;
}

/* ─── save pack/unpack (versioned, FNV checksum, validated) ─── */

static uint32_t picco_sld_fnv(const uint8_t *p, int len)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static int picco_sld_valid(const picco_sld_t *g)
{
    if (g->size < 3 || g->size > PICCO_SLD_MAX) return 0;
    if (g->mode > 1 || g->won > 1) return 0;
    int n = g->size * g->size;
    uint8_t seen[PICCO_SLD_MAX * PICCO_SLD_MAX] = {0};
    for (int i = 0; i < n; i++) {
        if (g->board[i] >= n || seen[g->board[i]]) return 0;
        seen[g->board[i]] = 1;
    }
    if (g->undo_len > PICCO_SLD_UNDO_MAX) return 0;
    for (int i = 0; i < g->undo_len; i++)
        if (g->undo[i] >= n) return 0;
    if ((g->won != 0) != (picco_sld_solved(g) != 0)) return 0;
    if (!g->won && !picco_sld_solvable(g)) return 0;
    return 1;
}

static int picco_sld_pack(const picco_sld_t *g, uint8_t *buf, int cap)
{
    if (!picco_sld_valid(g)) return 0;
    int n = g->size * g->size;
    int len = 6 + n + 2 + 4 + 2 + g->undo_len + 3 * (2 + 4 + 2 + 2) +
              2 + 4 + 4 + 4;
    if (cap < len) return 0;
    uint8_t *p = buf;
    *p++ = 'S'; *p++ = 'L'; *p++ = 1; *p++ = g->size;
    *p++ = g->mode; *p++ = g->won;
    memcpy(p, g->board, (size_t)n); p += n;
    *p++ = (uint8_t)(g->moves & 0xFF);
    *p++ = (uint8_t)(g->moves >> 8);
    for (int i = 0; i < 4; i++)
        *p++ = (uint8_t)(g->seconds >> (8 * i));
    *p++ = (uint8_t)(g->undo_len & 0xFF);
    *p++ = (uint8_t)(g->undo_len >> 8);
    memcpy(p, g->undo, g->undo_len); p += g->undo_len;
    for (int k = 0; k < 3; k++) {
        *p++ = (uint8_t)(g->best_moves[k] & 0xFF);
        *p++ = (uint8_t)(g->best_moves[k] >> 8);
        for (int i = 0; i < 4; i++)
            *p++ = (uint8_t)(g->best_secs[k] >> (8 * i));
        *p++ = (uint8_t)(g->played[k] & 0xFF);
        *p++ = (uint8_t)(g->played[k] >> 8);
        *p++ = (uint8_t)(g->won_count[k] & 0xFF);
        *p++ = (uint8_t)(g->won_count[k] >> 8);
    }
    *p++ = (uint8_t)(g->won_best_prev & 0xFF);
    *p++ = (uint8_t)(g->won_best_prev >> 8);
    for (int i = 0; i < 4; i++)
        *p++ = (uint8_t)(g->won_secs_prev >> (8 * i));
    for (int i = 0; i < 4; i++)
        *p++ = (uint8_t)(g->rng >> (8 * i));
    uint32_t h = picco_sld_fnv(buf, (int)(p - buf));
    for (int i = 0; i < 4; i++)
        *p++ = (uint8_t)(h >> (8 * i));
    return (int)(p - buf);
}

static int picco_sld_unpack(picco_sld_t *g, const uint8_t *buf, int len)
{
    if (len < 6 + 9 + 2 + 4 + 2 + 30 + 2 + 4 + 4 + 4) return 0;
    if (buf[0] != 'S' || buf[1] != 'L' || buf[2] != 1) return 0;
    uint32_t want = 0;
    for (int i = 0; i < 4; i++)
        want |= (uint32_t)buf[len - 4 + i] << (8 * i);
    if (picco_sld_fnv(buf, len - 4) != want) return 0;
    picco_sld_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = buf + 3;
    t.size = *p++;
    t.mode = *p++;
    t.won = *p++;
    if (t.size < 3 || t.size > PICCO_SLD_MAX) return 0;
    int n = t.size * t.size;
    if (len < 6 + n + 2 + 4 + 2 + 30 + 2 + 4 + 4 + 4) return 0;
    memcpy(t.board, p, (size_t)n); p += n;
    t.moves = (uint16_t)(p[0] | (p[1] << 8)); p += 2;
    t.seconds = 0;
    for (int i = 0; i < 4; i++) t.seconds |= (uint32_t)p[i] << (8 * i);
    p += 4;
    t.undo_len = (uint16_t)(p[0] | (p[1] << 8)); p += 2;
    if (t.undo_len > PICCO_SLD_UNDO_MAX) return 0;
    if (len != 6 + n + 2 + 4 + 2 + t.undo_len + 30 + 2 + 4 + 4 + 4)
        return 0;
    memcpy(t.undo, p, t.undo_len); p += t.undo_len;
    for (int k = 0; k < 3; k++) {
        t.best_moves[k] = (uint16_t)(p[0] | (p[1] << 8)); p += 2;
        t.best_secs[k] = 0;
        for (int i = 0; i < 4; i++)
            t.best_secs[k] |= (uint32_t)p[i] << (8 * i);
        p += 4;
        t.played[k] = (uint16_t)(p[0] | (p[1] << 8)); p += 2;
        t.won_count[k] = (uint16_t)(p[0] | (p[1] << 8)); p += 2;
    }
    t.won_best_prev = (uint16_t)(p[0] | (p[1] << 8)); p += 2;
    t.won_secs_prev = 0;
    for (int i = 0; i < 4; i++)
        t.won_secs_prev |= (uint32_t)p[i] << (8 * i);
    p += 4;
    t.rng = 0;
    for (int i = 0; i < 4; i++) t.rng |= (uint32_t)p[i] << (8 * i);
    p += 4;
    if (!picco_sld_valid(&t)) return 0;
    *g = t;
    return 1;
}

#endif
