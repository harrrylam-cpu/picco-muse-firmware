/* Word Dash: Wordle-style daily word game, pure logic, no platform
 * deps. Marks: 0 absent, 1 present, 2 correct (duplicate-letter
 * correct). Host-tested in tests/test_picco_worddash.c. */
#ifndef PICCO_WORDDASH_H
#define PICCO_WORDDASH_H

#include <stdint.h>
#include <string.h>
#include "picco_worddash_words.h"

#define PICCO_WD_ANSWER_COUNT PICCO_WD_ANSWERS_COUNT
#define PICCO_WD_GUESS_COUNT  PICCO_WD_GUESSES_COUNT

#define PICCO_WD_DAILY    0
#define PICCO_WD_PRACTICE 1

#define PICCO_WD_PLAYING 0
#define PICCO_WD_WON     1
#define PICCO_WD_LOST    2

/* picco_wd_submit results */
#define PICCO_WD_OK      0
#define PICCO_WD_WIN     1
#define PICCO_WD_LOSE    2
#define PICCO_WD_INVALID 3   /* not in word list: guess not consumed */
#define PICCO_WD_SHORT   4   /* fewer than 5 letters */
#define PICCO_WD_OVER    5

#define PICCO_WD_SAVE_MAX 192

typedef struct {
    int32_t played, wins, streak, best_streak;
    int32_t dist[6];          /* wins in 1..6 guesses */
    int32_t last_counted_day; /* daily stats counted once per day */
    int32_t last_win_day;
} picco_wd_stats_t;

typedef struct {
    int8_t  mode;             /* PICCO_WD_DAILY / PRACTICE */
    int8_t  status;           /* PLAYING / WON / LOST */
    int8_t  n_guess;
    int8_t  cur_len;
    int32_t day;              /* days since epoch (daily) */
    char    answer[6];
    char    guesses[6][6];
    uint8_t marks[6][5];
    char    cur[6];
    int32_t practice_wins, practice_played;
    picco_wd_stats_t stats;
} picco_wd_t;

static inline void picco_wd_score(const char *guess, const char *answer,
                                  uint8_t marks[5])
{
    int left[26] = {0};
    for (int i = 0; i < 5; i++) {
        marks[i] = 0;
        if (guess[i] == answer[i]) marks[i] = 2;
        else left[answer[i] - 'A']++;
    }
    for (int i = 0; i < 5; i++) {
        if (marks[i] == 2) continue;
        if (left[guess[i] - 'A'] > 0) {
            marks[i] = 1;
            left[guess[i] - 'A']--;
        }
    }
}

static inline int picco_wd_valid(const char *w)
{
    if (!w || strlen(w) != 5) return 0;
    char up[6];
    for (int i = 0; i < 5; i++) {
        char c = w[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c < 'A' || c > 'Z') return 0;
        up[i] = c;
    }
    up[5] = 0;
    int lo = 0, hi = PICCO_WD_GUESS_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        int cmp = memcmp(up, PICCO_WD_GUESSES + mid * 5, 5);
        if (cmp == 0) return 1;
        if (cmp < 0) hi = mid - 1; else lo = mid + 1;
    }
    return 0;
}

/* Date-seeded answer: same all day, well spread across days. */
static inline int picco_wd_daily_index(int32_t day)
{
    uint32_t h = (uint32_t)day * 2654435761u;
    h ^= h >> 13;
    h *= 2246822519u;
    h ^= h >> 16;
    return (int)(h % (uint32_t)PICCO_WD_ANSWER_COUNT);
}

static inline void picco_wd_new(picco_wd_t *g, int mode, int32_t day,
                                uint32_t seed)
{
    picco_wd_stats_t stats = g->stats;
    int32_t pw = g->practice_wins, pp = g->practice_played;
    memset(g, 0, sizeof(*g));
    g->stats = stats;
    g->practice_wins = pw;
    g->practice_played = pp;
    g->mode = (int8_t)mode;
    g->day = day;
    int idx;
    if (mode == PICCO_WD_DAILY) {
        idx = picco_wd_daily_index(day);
    } else {
        uint32_t h = seed * 2654435761u + 1013904223u;
        h ^= h >> 13;
        idx = (int)(h % (uint32_t)PICCO_WD_ANSWER_COUNT);
    }
    memcpy(g->answer, PICCO_WD_ANSWERS + idx * 5, 5);
    g->answer[5] = 0;
}

static inline int picco_wd_add(picco_wd_t *g, char c)
{
    if (g->status != PICCO_WD_PLAYING || g->cur_len >= 5) return 0;
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'Z') return 0;
    g->cur[g->cur_len++] = c;
    g->cur[g->cur_len] = 0;
    return 1;
}

static inline int picco_wd_back(picco_wd_t *g)
{
    if (g->status != PICCO_WD_PLAYING || g->cur_len <= 0) return 0;
    g->cur[--g->cur_len] = 0;
    return 1;
}

static inline int picco_wd_submit(picco_wd_t *g)
{
    if (g->status != PICCO_WD_PLAYING) return PICCO_WD_OVER;
    if (g->cur_len < 5) return PICCO_WD_SHORT;
    if (!picco_wd_valid(g->cur)) return PICCO_WD_INVALID;
    int row = g->n_guess;
    memcpy(g->guesses[row], g->cur, 6);
    picco_wd_score(g->cur, g->answer, g->marks[row]);
    g->n_guess++;
    g->cur_len = 0;
    g->cur[0] = 0;
    int won = strcmp(g->guesses[row], g->answer) == 0;
    if (won) g->status = PICCO_WD_WON;
    else if (g->n_guess >= 6) g->status = PICCO_WD_LOST;
    if (g->status != PICCO_WD_PLAYING) {
        if (g->mode == PICCO_WD_PRACTICE) {
            g->practice_played++;
            if (won) g->practice_wins++;
        } else if (g->stats.last_counted_day != g->day) {
            g->stats.last_counted_day = g->day;
            g->stats.played++;
            if (won) {
                g->stats.wins++;
                g->stats.dist[g->n_guess - 1]++;
                g->stats.streak =
                    (g->stats.last_win_day == g->day - 1)
                        ? g->stats.streak + 1 : 1;
                g->stats.last_win_day = g->day;
                if (g->stats.streak > g->stats.best_streak)
                    g->stats.best_streak = g->stats.streak;
            } else {
                g->stats.streak = 0;
            }
        }
    }
    return won ? PICCO_WD_WIN
               : g->status == PICCO_WD_LOST ? PICCO_WD_LOSE : PICCO_WD_OK;
}

/* -1 unused, else best mark seen: correct > present > absent. */
static inline int picco_wd_key_state(const picco_wd_t *g, char c)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    int best = -1;
    for (int r = 0; r < g->n_guess && r < 6; r++)
        for (int i = 0; i < 5; i++)
            if (g->guesses[r][i] == c && (int)g->marks[r][i] > best)
                best = g->marks[r][i];
    return best;
}

/* Share-style result: "WORD DASH 4/6" + #/+/. grid. Returns length. */
static inline int picco_wd_share(const picco_wd_t *g, char *out, int cap)
{
    if (cap < 32) return -1;
    int n = 0;
    const char *head = "WORD DASH ";
    while (*head && n < cap - 1) out[n++] = *head++;
    if (g->status != PICCO_WD_LOST) out[n++] = (char)('0' + g->n_guess);
    else out[n++] = 'X';
    out[n++] = '/'; out[n++] = '6'; out[n++] = '\n';
    for (int r = 0; r < g->n_guess && r < 6; r++) {
        for (int i = 0; i < 5 && n < cap - 2; i++)
            out[n++] = g->marks[r][i] == 2 ? '#'
                       : g->marks[r][i] == 1 ? '+' : '.';
        if (n < cap - 1) out[n++] = '\n';
    }
    out[n] = 0;
    return n;
}

/* ── Save blob: magic + fields + FNV checksum ─────────────────────── */
static inline int picco_wd_pack(const picco_wd_t *g, uint8_t *out, int cap)
{
    int len = 4 + 4 + 4 + 6 + 36 + 30 + 6 + 8 + 48 + 4;
    if (cap < len) return -1;
    uint8_t *p = out;
    memcpy(p, "WD01", 4); p += 4;
    *p++ = (uint8_t)g->mode; *p++ = (uint8_t)g->status;
    *p++ = (uint8_t)g->n_guess; *p++ = (uint8_t)g->cur_len;
    memcpy(p, &g->day, 4); p += 4;
    memcpy(p, g->answer, 6); p += 6;
    memcpy(p, g->guesses, 36); p += 36;
    memcpy(p, g->marks, 30); p += 30;
    memcpy(p, g->cur, 6); p += 6;
    memcpy(p, &g->practice_wins, 4); p += 4;
    memcpy(p, &g->practice_played, 4); p += 4;
    memcpy(p, &g->stats, 48); p += 48;
    uint32_t h = 2166136261u;
    for (uint8_t *q = out; q < p; q++) { h ^= *q; h *= 16777619u; }
    memcpy(p, &h, 4); p += 4;
    return (int)(p - out);
}

static inline int picco_wd_unpack(picco_wd_t *g, const uint8_t *in, int len)
{
    int want = 4 + 4 + 4 + 6 + 36 + 30 + 6 + 8 + 48 + 4;
    if (len != want || memcmp(in, "WD01", 4) != 0) return 0;
    uint32_t h = 2166136261u, stored;
    for (int i = 0; i < len - 4; i++) { h ^= in[i]; h *= 16777619u; }
    memcpy(&stored, in + len - 4, 4);
    if (h != stored) return 0;
    picco_wd_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = in + 4;
    t.mode = (int8_t)*p++; t.status = (int8_t)*p++;
    t.n_guess = (int8_t)*p++; t.cur_len = (int8_t)*p++;
    memcpy(&t.day, p, 4); p += 4;
    memcpy(t.answer, p, 6); p += 6;
    memcpy(t.guesses, p, 36); p += 36;
    memcpy(t.marks, p, 30); p += 30;
    memcpy(t.cur, p, 6); p += 6;
    memcpy(&t.practice_wins, p, 4); p += 4;
    memcpy(&t.practice_played, p, 4); p += 4;
    memcpy(&t.stats, p, 48);
    if ((t.mode != PICCO_WD_DAILY && t.mode != PICCO_WD_PRACTICE) ||
        t.status < 0 || t.status > 2 ||
        t.n_guess < 0 || t.n_guess > 6 ||
        t.cur_len < 0 || t.cur_len > 5 ||
        strlen(t.answer) != 5 || !picco_wd_valid(t.answer))
        return 0;
    for (int r = 0; r < t.n_guess; r++)
        if (strlen(t.guesses[r]) != 5) return 0;
    *g = t;
    return 1;
}

#endif
