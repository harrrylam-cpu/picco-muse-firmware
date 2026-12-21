/* Word Tiles: solo tile-word game vs dash, pure logic, no
 * platform deps. 11x11 board, 7-tile racks, 98-tile bag (no
 * blanks, documented in game), premium squares, bingo +50.
 * Dictionary is the curated picco_wordtiles_words.h plus the
 * Word Dash 5-letter list. Host-tested in
 * tests/test_picco_wordtiles.c. */
#ifndef PICCO_WORDTILES_H
#define PICCO_WORDTILES_H

#include <stdint.h>
#include <string.h>
#include "picco_wordtiles_words.h"
#include "picco_worddash_words.h"

#define PICCO_WT_N 11
#define PICCO_WT_CELLS (PICCO_WT_N * PICCO_WT_N)
#define PICCO_WT_RACK 7
#define PICCO_WT_BAG 98
#define PICCO_WT_SAVE_MAX 512

/* premium codes */
#define PICCO_WT_PLAIN 0
#define PICCO_WT_DL 1
#define PICCO_WT_TL 2
#define PICCO_WT_DW 3
#define PICCO_WT_TW 4

/* validate/play errors (returned negated) */
#define PICCO_WT_OK 0
#define PICCO_WT_ERR_EMPTY 1
#define PICCO_WT_ERR_OCCUPIED 2
#define PICCO_WT_ERR_LINE 3
#define PICCO_WT_ERR_GAP 4
#define PICCO_WT_ERR_CENTRE 5
#define PICCO_WT_ERR_TOUCH 6
#define PICCO_WT_ERR_RACK 7
#define PICCO_WT_ERR_WORD 8
#define PICCO_WT_ERR_SHORT 9
#define PICCO_WT_ERR_TURN 10
#define PICCO_WT_ERR_BAG 11

typedef struct {
    uint8_t r, c, letter;
} picco_wt_place_t;

typedef struct {
    uint8_t board[PICCO_WT_CELLS];   /* 0 or 'A'..'Z' */
    uint8_t rack[2][PICCO_WT_RACK];
    uint8_t rack_n[2];
    uint8_t bag[PICCO_WT_BAG];
    uint8_t bag_n;
    int16_t score[2];
    uint8_t turn;                    /* 0 human, 1 dash */
    uint8_t over;
    int8_t winner;                   /* -1 none, 0/1, 2 draw */
    uint8_t scoreless;               /* consecutive pass/exchange */
    uint8_t difficulty;              /* 0 easy 1 medium 2 hard */
    uint16_t moves;
    uint32_t rng;
    int32_t wins, losses, draws, played;  /* human tally */
    char last_word[12];
    int16_t last_score;
    int8_t last_player;              /* -1 none */
    uint8_t last_cells[PICCO_WT_RACK];
    uint8_t last_n;
} picco_wt_t;

static inline uint32_t picco_wt_rand(picco_wt_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline int picco_wt_letter_value(int letter)
{
    static const uint8_t V[26] = {
        1,3,3,2,1,4,2,4,1,8,5,1,3,1,1,3,10,1,1,1,1,4,4,8,4,10
    };
    if (letter < 'A' || letter > 'Z') return 0;
    return V[letter - 'A'];
}

static inline int picco_wt_premium(int r, int c)
{
    static const char MAP[PICCO_WT_N][PICCO_WT_N + 1] = {
        "T..d.T.d..T",
        ".D...t...D.",
        "..D.d.d.D..",
        "d..D...D..d",
        "..d.D.D.d..",
        "Tt...*...tT",
        "..d.D.D.d..",
        "d..D...D..d",
        "..D.d.d.D..",
        ".D...t...D.",
        "T..d.T.d..T",
    };
    if (r < 0 || r >= PICCO_WT_N || c < 0 || c >= PICCO_WT_N)
        return PICCO_WT_PLAIN;
    switch (MAP[r][c]) {
    case 'd': return PICCO_WT_DL;
    case 't': return PICCO_WT_TL;
    case 'D': case '*': return PICCO_WT_DW;
    case 'T': return PICCO_WT_TW;
    default: return PICCO_WT_PLAIN;
    }
}

/* Dictionary lookup: curated packed list (binary search over
 * offsets) plus Word Dash 5-letter guesses. */
static inline int picco_wt_word_valid(const char *word, int len)
{
    if (!word || len < 2 || len > PICCO_WT_N) return 0;
    if (len == 5) {
        int lo = 0, hi = PICCO_WD_GUESSES_COUNT - 1;
        while (lo <= hi) {
            int mid = (lo + hi) / 2;
            int cmp = memcmp(word, PICCO_WD_GUESSES + mid * 5, 5);
            if (cmp == 0) return 1;
            if (cmp < 0) hi = mid - 1; else lo = mid + 1;
        }
    }
    int lo = 0, hi = PICCO_WT_WORD_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const char *w = PICCO_WT_WORDS + PICCO_WT_OFFSETS[mid];
        int wl = 0;
        while (w[wl] && w[wl] != ' ') wl++;
        int cmp = 0;
        int n = wl < len ? wl : len;
        cmp = memcmp(word, w, (size_t)n);
        if (cmp == 0) cmp = len - wl;
        if (cmp == 0) return 1;
        if (cmp < 0) hi = mid - 1; else lo = mid + 1;
    }
    return 0;
}

static inline void picco_wt_draw(picco_wt_t *g, int p)
{
    while (g->rack_n[p] < PICCO_WT_RACK && g->bag_n > 0)
        g->rack[p][g->rack_n[p]++] = g->bag[--g->bag_n];
}

static inline void picco_wt_new_game(picco_wt_t *g)
{
    /* standard-ish distribution, no blanks */
    static const uint8_t COUNT[26] = {
        9,2,2,4,12,2,3,2,9,1,1,4,2,6,8,2,1,6,4,6,4,2,2,1,2,1
    };
    memset(g->board, 0, sizeof(g->board));
    g->bag_n = 0;
    for (int i = 0; i < 26; i++)
        for (int k = 0; k < COUNT[i]; k++)
            g->bag[g->bag_n++] = (uint8_t)('A' + i);
    for (int i = g->bag_n - 1; i > 0; i--) {
        int j = (int)(picco_wt_rand(g) % (uint32_t)(i + 1));
        uint8_t t = g->bag[i]; g->bag[i] = g->bag[j]; g->bag[j] = t;
    }
    g->rack_n[0] = g->rack_n[1] = 0;
    g->score[0] = g->score[1] = 0;
    g->turn = 0; g->over = 0; g->winner = -1;
    g->scoreless = 0; g->moves = 0;
    g->last_word[0] = 0; g->last_score = 0;
    g->last_player = -1; g->last_n = 0;
    picco_wt_draw(g, 0);
    picco_wt_draw(g, 1);
}

static inline void picco_wt_init(picco_wt_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x1234567u;
    g->difficulty = 1;
    g->winner = -1;
    g->last_player = -1;
    picco_wt_new_game(g);
}

static inline int picco_wt_rack_value(const picco_wt_t *g, int p)
{
    int s = 0;
    for (int i = 0; i < g->rack_n[p]; i++)
        s += picco_wt_letter_value(g->rack[p][i]);
    return s;
}

static inline void picco_wt_finish(picco_wt_t *g, int rack_out)
{
    if (g->over) return;
    if (rack_out >= 0) {
        int other = 1 - rack_out;
        int v = picco_wt_rack_value(g, other);
        g->score[rack_out] = (int16_t)(g->score[rack_out] + v);
        g->score[other] = (int16_t)(g->score[other] - v);
    } else {
        for (int p = 0; p < 2; p++)
            g->score[p] = (int16_t)(g->score[p] -
                                    picco_wt_rack_value(g, p));
    }
    g->over = 1;
    g->winner = g->score[0] > g->score[1] ? 0
              : g->score[1] > g->score[0] ? 1 : 2;
    g->played++;
    if (g->winner == 0) g->wins++;
    else if (g->winner == 1) g->losses++;
    else g->draws++;
}

/* Validate a placement; on OK returns score and fills word_out
 * (main word, may be NULL). Does not modify the game. */
static inline int picco_wt_validate(const picco_wt_t *g, int player,
                                    const picco_wt_place_t *pl, int n,
                                    char *word_out)
{
    if (g->over || player != g->turn) return -PICCO_WT_ERR_TURN;
    if (n < 1 || n > PICCO_WT_RACK) return -PICCO_WT_ERR_EMPTY;
    /* rack multiset */
    {
        uint8_t have[26] = {0};
        for (int i = 0; i < g->rack_n[player]; i++)
            have[g->rack[player][i] - 'A']++;
        for (int i = 0; i < n; i++) {
            if (pl[i].letter < 'A' || pl[i].letter > 'Z' ||
                have[pl[i].letter - 'A'] == 0)
                return -PICCO_WT_ERR_RACK;
            have[pl[i].letter - 'A']--;
        }
    }
    int r0 = pl[0].r, c0 = pl[0].c;
    int same_r = 1, same_c = 1;
    for (int i = 0; i < n; i++) {
        int r = pl[i].r, c = pl[i].c;
        if (r >= PICCO_WT_N || c >= PICCO_WT_N)
            return -PICCO_WT_ERR_LINE;
        if (g->board[r * PICCO_WT_N + c])
            return -PICCO_WT_ERR_OCCUPIED;
        for (int j = i + 1; j < n; j++)
            if (pl[j].r == r && pl[j].c == c)
                return -PICCO_WT_ERR_OCCUPIED;
        if (r != r0) same_r = 0;
        if (c != c0) same_c = 0;
    }
    if (n > 1 && !same_r && !same_c) return -PICCO_WT_ERR_LINE;
    int dir;   /* 0 across, 1 down; single tile: pick longer run */
    if (n > 1) dir = same_r ? 0 : 1;
    else {
        int horiz = (c0 > 0 && g->board[r0 * PICCO_WT_N + c0 - 1]) ||
                    (c0 + 1 < PICCO_WT_N &&
                     g->board[r0 * PICCO_WT_N + c0 + 1]);
        dir = horiz ? 0 : 1;
    }
    /* scratch board with placements applied */
    uint8_t bd[PICCO_WT_CELLS];
    memcpy(bd, g->board, sizeof(bd));
    int is_new[PICCO_WT_CELLS] = {0};
    for (int i = 0; i < n; i++) {
        bd[pl[i].r * PICCO_WT_N + pl[i].c] = pl[i].letter;
        is_new[pl[i].r * PICCO_WT_N + pl[i].c] = 1;
    }
    /* main word extent */
    int dr = dir ? 1 : 0, dc = dir ? 0 : 1;
    int sr = r0, sc = c0;
    while (sr - dr >= 0 && sc - dc >= 0 &&
           bd[(sr - dr) * PICCO_WT_N + (sc - dc)]) { sr -= dr; sc -= dc; }
    int er = r0, ec = c0;
    while (er + dr < PICCO_WT_N && ec + dc < PICCO_WT_N &&
           bd[(er + dr) * PICCO_WT_N + (ec + dc)]) { er += dr; ec += dc; }
    int main_len = dir ? er - sr + 1 : ec - sc + 1;
    /* every placed tile must lie in the main run (no gaps) */
    for (int i = 0; i < n; i++) {
        int r = pl[i].r, c = pl[i].c;
        int along = dir ? r : c;
        int lo = dir ? sr : sc, hi = dir ? er : ec;
        if (along < lo || along > hi) return -PICCO_WT_ERR_GAP;
        if (dir ? c != c0 : r != r0) return -PICCO_WT_ERR_LINE;
    }
    if (main_len < 2) return -PICCO_WT_ERR_SHORT;
    int board_empty = 1;
    for (int i = 0; i < PICCO_WT_CELLS; i++)
        if (g->board[i]) { board_empty = 0; break; }
    int touches = 0, covers_centre = 0;
    for (int i = 0; i < n; i++) {
        int r = pl[i].r, c = pl[i].c;
        if (r == 5 && c == 5) covers_centre = 1;
        static const int D[4][2] = {{-1,0},{1,0},{0,-1},{0,1}};
        for (int d = 0; d < 4; d++) {
            int rr = r + D[d][0], cc = c + D[d][1];
            if (rr >= 0 && rr < PICCO_WT_N && cc >= 0 &&
                cc < PICCO_WT_N && g->board[rr * PICCO_WT_N + cc])
                touches = 1;
        }
    }
    if (board_empty) {
        if (!covers_centre) return -PICCO_WT_ERR_CENTRE;
    } else if (!touches) {
        return -PICCO_WT_ERR_TOUCH;
    }
    /* score main + cross words, validate all */
    char word[PICCO_WT_N + 1];
    int total = 0;
    {
        int sum = 0, mult = 1, wi = 0;
        for (int r = sr, c = sc;; r += dr, c += dc) {
            int idx = r * PICCO_WT_N + c;
            int v = picco_wt_letter_value(bd[idx]);
            if (is_new[idx]) {
                int prem = picco_wt_premium(r, c);
                if (prem == PICCO_WT_DL) v *= 2;
                if (prem == PICCO_WT_TL) v *= 3;
                if (prem == PICCO_WT_DW) mult *= 2;
                if (prem == PICCO_WT_TW) mult *= 3;
            }
            sum += v;
            word[wi++] = (char)bd[idx];
            if (r == er && c == ec) break;
        }
        word[wi] = 0;
        if (!picco_wt_word_valid(word, wi))
            return -PICCO_WT_ERR_WORD;
        total += sum * mult;
        if (word_out) memcpy(word_out, word, (size_t)wi + 1);
    }
    for (int i = 0; i < n; i++) {
        int r = pl[i].r, c = pl[i].c;
        int pr = dc, pc = dr;   /* perpendicular */
        int ar = r, ac = c;
        while (ar - pr >= 0 && ac - pc >= 0 &&
               bd[(ar - pr) * PICCO_WT_N + (ac - pc)]) { ar -= pr; ac -= pc; }
        int br = r, bc = c;
        while (br + pr < PICCO_WT_N && bc + pc < PICCO_WT_N &&
               bd[(br + pr) * PICCO_WT_N + (bc + pc)]) { br += pr; bc += pc; }
        int len = pr ? br - ar + 1 : bc - ac + 1;
        if (len < 2) continue;
        int sum = 0, mult = 1, wi = 0;
        for (int rr = ar, cc = ac;; rr += pr, cc += pc) {
            int idx = rr * PICCO_WT_N + cc;
            int v = picco_wt_letter_value(bd[idx]);
            if (is_new[idx]) {
                int prem = picco_wt_premium(rr, cc);
                if (prem == PICCO_WT_DL) v *= 2;
                if (prem == PICCO_WT_TL) v *= 3;
                if (prem == PICCO_WT_DW) mult *= 2;
                if (prem == PICCO_WT_TW) mult *= 3;
            }
            sum += v;
            word[wi++] = (char)bd[idx];
            if (rr == br && cc == bc) break;
        }
        word[wi] = 0;
        if (!picco_wt_word_valid(word, wi))
            return -PICCO_WT_ERR_WORD;
        total += sum * mult;
    }
    if (n == PICCO_WT_RACK) total += 50;   /* bingo */
    return total;
}

static inline int picco_wt_play(picco_wt_t *g, int player,
                                const picco_wt_place_t *pl, int n)
{
    char word[PICCO_WT_N + 1];
    int score = picco_wt_validate(g, player, pl, n, word);
    if (score < 0) return score;
    for (int i = 0; i < n; i++) {
        g->board[pl[i].r * PICCO_WT_N + pl[i].c] = pl[i].letter;
        for (int k = 0; k < g->rack_n[player]; k++)
            if (g->rack[player][k] == pl[i].letter) {
                memmove(&g->rack[player][k], &g->rack[player][k + 1],
                        (size_t)(g->rack_n[player] - k - 1));
                g->rack_n[player]--;
                break;
            }
    }
    g->score[player] = (int16_t)(g->score[player] + score);
    memcpy(g->last_word, word, strlen(word) + 1);
    g->last_score = (int16_t)score;
    g->last_player = (int8_t)player;
    g->last_n = (uint8_t)n;
    for (int i = 0; i < n; i++)
        g->last_cells[i] = (uint8_t)(pl[i].r * PICCO_WT_N + pl[i].c);
    g->scoreless = 0;
    g->moves++;
    picco_wt_draw(g, player);
    if (g->rack_n[player] == 0 && g->bag_n == 0) {
        picco_wt_finish(g, player);
    } else {
        g->turn = (uint8_t)(1 - player);
    }
    return score;
}

static inline int picco_wt_pass(picco_wt_t *g, int player)
{
    if (g->over || player != g->turn) return -PICCO_WT_ERR_TURN;
    g->last_word[0] = 0; g->last_score = 0;
    g->last_player = (int8_t)player; g->last_n = 0;
    g->moves++;
    if (++g->scoreless >= 6) picco_wt_finish(g, -1);
    else g->turn = (uint8_t)(1 - player);
    return 0;
}

static inline int picco_wt_exchange(picco_wt_t *g, int player, int mask)
{
    if (g->over || player != g->turn) return -PICCO_WT_ERR_TURN;
    if (g->bag_n < PICCO_WT_RACK) return -PICCO_WT_ERR_BAG;
    int cnt = 0;
    for (int i = 0; i < g->rack_n[player]; i++)
        if (mask & (1 << i)) cnt++;
    if (cnt == 0) return -PICCO_WT_ERR_EMPTY;
    uint8_t back[PICCO_WT_RACK];
    int bn = 0;
    uint8_t keep[PICCO_WT_RACK];
    int kn = 0;
    for (int i = 0; i < g->rack_n[player]; i++) {
        if (mask & (1 << i)) back[bn++] = g->rack[player][i];
        else keep[kn++] = g->rack[player][i];
    }
    memcpy(g->rack[player], keep, (size_t)kn);
    g->rack_n[player] = (uint8_t)kn;
    picco_wt_draw(g, player);
    for (int i = 0; i < bn; i++) g->bag[g->bag_n++] = back[i];
    for (int i = g->bag_n - 1; i > 0; i--) {
        int j = (int)(picco_wt_rand(g) % (uint32_t)(i + 1));
        uint8_t t = g->bag[i]; g->bag[i] = g->bag[j]; g->bag[j] = t;
    }
    g->last_word[0] = 0; g->last_score = 0;
    g->last_player = (int8_t)player; g->last_n = 0;
    g->moves++;
    if (++g->scoreless >= 6) picco_wt_finish(g, -1);
    else g->turn = (uint8_t)(1 - player);
    return 0;
}

/* Best-move search: scan every dictionary word on every line.
 * Rack/board plausibility prunes almost everything before the
 * full validate (cross words). Keeps the top few by score +
 * leave value; difficulty picks from them deterministically. */
#define PICCO_WT_TOP 16
typedef struct {
    picco_wt_place_t pl[PICCO_WT_RACK];
    uint8_t n;
    int16_t score;
    int16_t value;   /* score + leave heuristic */
} picco_wt_move_t;

static inline int picco_wt_leave_value(const picco_wt_t *g, int player,
                                       const picco_wt_place_t *pl, int n)
{
    uint8_t have[26] = {0};
    for (int i = 0; i < g->rack_n[player]; i++)
        have[g->rack[player][i] - 'A']++;
    for (int i = 0; i < n; i++) have[pl[i].letter - 'A']--;
    int v = 0, vowels = 0, left = 0;
    for (int i = 0; i < 26; i++) {
        if (!have[i]) continue;
        left += have[i];
        if (i == 0 || i == 4 || i == 8 || i == 14 || i == 20)
            vowels += have[i];
        if (i == 'S' - 'A') v += 4;
        if (i == 'Q' - 'A' && !have['U' - 'A']) v -= 6;
        if (have[i] > 2) v -= (have[i] - 2) * 2;
    }
    if (left > 0 && (vowels == 0 || vowels == left)) v -= 4;
    return v;
}

static inline int picco_wt_find_moves(const picco_wt_t *g, int player,
                                      picco_wt_move_t *top, int top_n)
{
    int found = 0;
    uint8_t rack_have[26] = {0};
    for (int i = 0; i < g->rack_n[player]; i++)
        rack_have[g->rack[player][i] - 'A']++;
    int board_empty = 1;
    for (int i = 0; i < PICCO_WT_CELLS; i++)
        if (g->board[i]) { board_empty = 0; break; }

    for (int wi = 0; wi < PICCO_WT_WORD_COUNT; wi++) {
        const char *w = PICCO_WT_WORDS + PICCO_WT_OFFSETS[wi];
        int len = 0;
        while (w[len] && w[len] != ' ') len++;
        if (len > PICCO_WT_N) continue;
        for (int dir = 0; dir < 2; dir++) {
            for (int line = 0; line < PICCO_WT_N; line++) {
                for (int start = 0; start + len <= PICCO_WT_N; start++) {
                    /* cells before/after must be empty (word is
                     * the whole main run) */
                    int br = dir ? start - 1 : line;
                    int bc = dir ? line : start - 1;
                    int ar = dir ? start + len : line;
                    int ac = dir ? line : start + len;
                    if (br >= 0 && bc >= 0 &&
                        g->board[br * PICCO_WT_N + bc]) continue;
                    if (ar < PICCO_WT_N && ac < PICCO_WT_N &&
                        g->board[ar * PICCO_WT_N + ac]) continue;
                    picco_wt_place_t pl[PICCO_WT_RACK];
                    int n = 0, ok = 1, uses_board = 0;
                    uint8_t need[26] = {0};
                    for (int i = 0; i < len; i++) {
                        int r = dir ? start + i : line;
                        int c = dir ? line : start + i;
                        uint8_t cell = g->board[r * PICCO_WT_N + c];
                        if (cell) {
                            if (cell != (uint8_t)w[i]) { ok = 0; break; }
                            uses_board = 1;
                        } else {
                            if (n >= PICCO_WT_RACK) { ok = 0; break; }
                            if (++need[w[i] - 'A'] >
                                rack_have[w[i] - 'A']) { ok = 0; break; }
                            pl[n].r = (uint8_t)r; pl[n].c = (uint8_t)c;
                            pl[n].letter = (uint8_t)w[i]; n++;
                        }
                    }
                    if (!ok || n == 0) continue;
                    if (board_empty) {
                        int covers = 0;
                        for (int i = 0; i < n; i++)
                            if (pl[i].r == 5 && pl[i].c == 5) covers = 1;
                        if (!covers || len < 2) continue;
                    } else if (!uses_board) {
                        /* must touch existing tiles (validate
                         * checks, but prune here cheaply) */
                        int touch = 0;
                        for (int i = 0; i < n && !touch; i++) {
                            static const int D[4][2] =
                                {{-1,0},{1,0},{0,-1},{0,1}};
                            for (int d = 0; d < 4; d++) {
                                int rr = pl[i].r + D[d][0];
                                int cc = pl[i].c + D[d][1];
                                if (rr >= 0 && rr < PICCO_WT_N &&
                                    cc >= 0 && cc < PICCO_WT_N &&
                                    g->board[rr * PICCO_WT_N + cc])
                                    touch = 1;
                            }
                        }
                        if (!touch) continue;
                    }
                    int score = picco_wt_validate(g, player, pl, n,
                                                  NULL);
                    if (score < 0) continue;
                    int value = score +
                        picco_wt_leave_value(g, player, pl, n);
                    /* insert into top list (descending value) */
                    int pos = found < top_n ? found : top_n - 1;
                    if (found >= top_n && value <= top[pos].value)
                        continue;
                    while (pos > 0 && top[pos - 1].value < value) {
                        if (pos < top_n) top[pos] = top[pos - 1];
                        pos--;
                    }
                    memcpy(top[pos].pl, pl, sizeof(pl));
                    top[pos].n = (uint8_t)n;
                    top[pos].score = (int16_t)score;
                    top[pos].value = (int16_t)value;
                    if (found < top_n) found++;
                }
            }
        }
    }
    return found;
}

static inline int picco_wt_hint(const picco_wt_t *g, int player,
                                picco_wt_place_t *pl_out, int *n_out,
                                int *score_out)
{
    picco_wt_move_t top[4];
    int found = picco_wt_find_moves(g, player, top, 4);
    if (!found) return 0;
    memcpy(pl_out, top[0].pl, sizeof(top[0].pl));
    *n_out = top[0].n;
    *score_out = top[0].score;
    return 1;
}

/* Play the current turn as the AI (either side). Returns score
 * played, 0 for pass/exchange, negative on error. */
static inline int picco_wt_ai_move(picco_wt_t *g)
{
    if (g->over) return -PICCO_WT_ERR_TURN;
    int player = g->turn;
    picco_wt_move_t top[PICCO_WT_TOP];
    int found = picco_wt_find_moves(g, player, top, PICCO_WT_TOP);
    if (found) {
        int pick = 0;
        if (g->difficulty == 0)
            pick = found - 1;                    /* weakest of top */
        else if (g->difficulty == 1)
            pick = found / 3;                    /* decent, not best */
        return picco_wt_play(g, player, top[pick].pl, top[pick].n);
    }
    /* no word: exchange the worst tiles, else pass */
    if (g->bag_n >= PICCO_WT_RACK && g->rack_n[player] > 0) {
        int mask = 0;
        for (int i = 0; i < g->rack_n[player]; i++) {
            int L = g->rack[player][i];
            if (L == 'Q' || L == 'Z' || L == 'J' || L == 'X' ||
                picco_wt_letter_value(L) >= 4)
                mask |= 1 << i;
        }
        if (!mask) mask = (1 << g->rack_n[player]) - 1;
        return picco_wt_exchange(g, player, mask);
    }
    return picco_wt_pass(g, player);
}

/* Save pack/unpack: versioned, FNV-checksummed, range-checked. */
static inline uint32_t picco_wt_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static inline int picco_wt_pack(const picco_wt_t *g, uint8_t *buf, int cap)
{
    int need = 4 + PICCO_WT_CELLS + 2 * PICCO_WT_RACK + 2 +
               PICCO_WT_BAG + 1 + 4 + 5 + 2 + 4 + 16 + 12 + 2 + 2 +
               PICCO_WT_RACK + 4;
    if (cap < need) return -1;
    uint8_t *p = buf;
    *p++ = 'W'; *p++ = 'T'; *p++ = 1; *p++ = 0;
    memcpy(p, g->board, PICCO_WT_CELLS); p += PICCO_WT_CELLS;
    memcpy(p, g->rack, 2 * PICCO_WT_RACK); p += 2 * PICCO_WT_RACK;
    *p++ = g->rack_n[0]; *p++ = g->rack_n[1];
    memcpy(p, g->bag, PICCO_WT_BAG); p += PICCO_WT_BAG;
    *p++ = g->bag_n;
    memcpy(p, &g->score[0], 2); p += 2;
    memcpy(p, &g->score[1], 2); p += 2;
    *p++ = g->turn; *p++ = g->over; *p++ = (uint8_t)g->winner;
    *p++ = g->scoreless; *p++ = g->difficulty;
    memcpy(p, &g->moves, 2); p += 2;
    memcpy(p, &g->rng, 4); p += 4;
    memcpy(p, &g->wins, 4); p += 4;
    memcpy(p, &g->losses, 4); p += 4;
    memcpy(p, &g->draws, 4); p += 4;
    memcpy(p, &g->played, 4); p += 4;
    memcpy(p, g->last_word, 12); p += 12;
    memcpy(p, &g->last_score, 2); p += 2;
    *p++ = (uint8_t)g->last_player; *p++ = g->last_n;
    memcpy(p, g->last_cells, PICCO_WT_RACK); p += PICCO_WT_RACK;
    uint32_t h = picco_wt_fnv(buf, (int)(p - buf));
    memcpy(p, &h, 4); p += 4;
    return (int)(p - buf);
}

static inline int picco_wt_unpack(picco_wt_t *g, const uint8_t *buf, int len)
{
    int need = 4 + PICCO_WT_CELLS + 2 * PICCO_WT_RACK + 2 +
               PICCO_WT_BAG + 1 + 4 + 5 + 2 + 4 + 16 + 12 + 2 + 2 +
               PICCO_WT_RACK + 4;
    if (!buf || len != need) return 0;
    if (buf[0] != 'W' || buf[1] != 'T' || buf[2] != 1) return 0;
    uint32_t h;
    memcpy(&h, buf + len - 4, 4);
    if (h != picco_wt_fnv(buf, len - 4)) return 0;
    picco_wt_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = buf + 4;
    memcpy(t.board, p, PICCO_WT_CELLS); p += PICCO_WT_CELLS;
    memcpy(t.rack, p, 2 * PICCO_WT_RACK); p += 2 * PICCO_WT_RACK;
    t.rack_n[0] = *p++; t.rack_n[1] = *p++;
    memcpy(t.bag, p, PICCO_WT_BAG); p += PICCO_WT_BAG;
    t.bag_n = *p++;
    memcpy(&t.score[0], p, 2); p += 2;
    memcpy(&t.score[1], p, 2); p += 2;
    t.turn = *p++; t.over = *p++; t.winner = (int8_t)*p++;
    t.scoreless = *p++; t.difficulty = *p++;
    memcpy(&t.moves, p, 2); p += 2;
    memcpy(&t.rng, p, 4); p += 4;
    memcpy(&t.wins, p, 4); p += 4;
    memcpy(&t.losses, p, 4); p += 4;
    memcpy(&t.draws, p, 4); p += 4;
    memcpy(&t.played, p, 4); p += 4;
    memcpy(t.last_word, p, 12); p += 12;
    t.last_word[11] = 0;
    memcpy(&t.last_score, p, 2); p += 2;
    t.last_player = (int8_t)*p++; t.last_n = *p++;
    memcpy(t.last_cells, p, PICCO_WT_RACK); p += PICCO_WT_RACK;
    /* range checks */
    if (t.rack_n[0] > PICCO_WT_RACK || t.rack_n[1] > PICCO_WT_RACK ||
        t.bag_n > PICCO_WT_BAG || t.turn > 1 || t.over > 1 ||
        t.winner < -1 || t.winner > 2 || t.scoreless > 6 ||
        t.difficulty > 2 || t.last_n > PICCO_WT_RACK ||
        t.last_player < -1 || t.last_player > 1)
        return 0;
    for (int i = 0; i < PICCO_WT_CELLS; i++)
        if (t.board[i] && (t.board[i] < 'A' || t.board[i] > 'Z'))
            return 0;
    for (int pl = 0; pl < 2; pl++)
        for (int i = 0; i < t.rack_n[pl]; i++)
            if (t.rack[pl][i] < 'A' || t.rack[pl][i] > 'Z') return 0;
    for (int i = 0; i < t.bag_n; i++)
        if (t.bag[i] < 'A' || t.bag[i] > 'Z') return 0;
    for (int i = 0; i < t.last_n; i++)
        if (t.last_cells[i] >= PICCO_WT_CELLS) return 0;
    *g = t;
    return 1;
}

#endif
