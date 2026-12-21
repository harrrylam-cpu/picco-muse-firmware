/* Brain Training pure logic: a daily workout of six short
 * exercises (quick maths, memory sequence, odd one out,
 * Stroop shade clash, number order, reaction choice), five
 * questions each, big tap targets, no fast flashing. The
 * daily set is seeded by the date so it is the same all day;
 * practice runs one exercise. Scores 0-100 per exercise and
 * a generic "dash age" rating, day streaks and a 14-day
 * history graph. Header-only, host-tested. */
#ifndef PICCO_BRAIN_LOGIC_H
#define PICCO_BRAIN_LOGIC_H

#include <stdint.h>
#include <string.h>

#define PICCO_BRAIN_EXERCISES 6
#define PICCO_BRAIN_QUESTIONS 5
#define PICCO_BRAIN_HISTORY 14
#define PICCO_BRAIN_SAVE_MAX 320

enum {
    PICCO_BRAIN_MATHS = 0,
    PICCO_BRAIN_MEMORY,
    PICCO_BRAIN_ODD,
    PICCO_BRAIN_STROOP,
    PICCO_BRAIN_ORDER,
    PICCO_BRAIN_REACT
};

enum {
    PICCO_BRAIN_MENU = 0,
    PICCO_BRAIN_PLAY,
    PICCO_BRAIN_DONE
};

enum {
    PICCO_BRAIN_ASK = 0,     /* waiting for an answer tap */
    PICCO_BRAIN_SHOW,        /* memory: sequence playing */
    PICCO_BRAIN_WAIT,        /* reaction: waiting for GO */
    PICCO_BRAIN_FEEDBACK     /* answered; next() advances */
};

typedef struct {
    int16_t a, b;            /* maths operands */
    uint8_t op;              /* 0 + 1 - 2 x */
    int16_t choices[4];      /* maths choices */
    uint8_t answer;          /* maths/stroop/react correct index */
    uint8_t seq[6];          /* memory pads 0..3 */
    uint8_t seq_len;
    uint8_t tiles[6];        /* odd shapes / order numbers */
    uint8_t base_shape;      /* odd: the majority shape */
    uint8_t odd_pos;         /* odd: the different tile */
    uint8_t word;            /* stroop: word shown 0..3 */
    uint8_t shade;           /* stroop: shade it is printed in */
    uint16_t wait_ms;        /* reaction delay before GO */
} picco_brain_q_t;

typedef struct {
    uint32_t date;           /* YYYYMMDD */
    uint8_t score;           /* 0..100 */
} picco_brain_hist_t;

typedef struct {
    uint8_t mode;            /* MENU / PLAY / DONE */
    uint8_t daily;           /* 1 = daily workout, 0 = practice */
    uint8_t counts;          /* this run records streak/history */
    uint8_t ex;              /* current exercise */
    uint8_t q_idx;           /* 0..4 within the exercise */
    uint8_t phase;
    uint8_t show_pos;        /* memory playback position */
    uint8_t input_pos;       /* memory/order taps so far */
    uint8_t last_correct;
    uint8_t last_points;
    uint8_t ex_score[PICCO_BRAIN_EXERCISES];   /* 0..100 each */
    uint32_t rng;
    uint32_t date;           /* workout date (daily) */
    uint32_t last_date;      /* last recorded daily date */
    uint16_t streak;
    uint16_t best_streak;
    uint16_t workouts;       /* recorded dailies */
    uint8_t hist_n;
    picco_brain_hist_t hist[PICCO_BRAIN_HISTORY];
    picco_brain_q_t q;
} picco_brain_t;

static uint32_t picco_brain_rand(picco_brain_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static int picco_brain_below(picco_brain_t *g, int n)
{
    return (int)(picco_brain_rand(g) % (uint32_t)n);
}

static void picco_brain_shuffle4(picco_brain_t *g, int16_t *v)
{
    for (int i = 3; i > 0; i--) {
        int j = picco_brain_below(g, i + 1);
        int16_t t = v[i]; v[i] = v[j]; v[j] = t;
    }
}

static void picco_brain_gen(picco_brain_t *g)
{
    picco_brain_q_t *q = &g->q;
    memset(q, 0, sizeof(*q));
    g->input_pos = 0;
    g->show_pos = 0;
    g->phase = PICCO_BRAIN_ASK;
    int lvl = g->q_idx;      /* 0..4, ramps within an exercise */
    switch (g->ex) {
    case PICCO_BRAIN_MATHS: {
        q->op = (uint8_t)picco_brain_below(g, lvl < 2 ? 2 : 3);
        if (q->op == 2) {
            q->a = (int16_t)(3 + picco_brain_below(g, 6 + lvl * 2));
            q->b = (int16_t)(3 + picco_brain_below(g, 6 + lvl));
        } else {
            q->a = (int16_t)(7 + picco_brain_below(g, 20 + lvl * 18));
            q->b = (int16_t)(3 + picco_brain_below(g, 15 + lvl * 14));
            if (q->op == 1 && q->b > q->a) {
                int16_t t = q->a; q->a = q->b; q->b = t;
            }
        }
        int want = q->op == 0 ? q->a + q->b :
                   q->op == 1 ? q->a - q->b : q->a * q->b;
        int16_t v[4];
        v[0] = (int16_t)want;
        int made = 1;
        while (made < 4) {
            int d = 1 + picco_brain_below(g, 9);
            int cand = want + (picco_brain_below(g, 2) ? d : -d);
            if (cand < 0) cand = want + d;
            int dup = 0;
            for (int i = 0; i < made; i++)
                if (v[i] == cand) dup = 1;
            if (!dup) v[made++] = (int16_t)cand;
        }
        picco_brain_shuffle4(g, v);
        for (int i = 0; i < 4; i++) {
            q->choices[i] = v[i];
            if (v[i] == want) q->answer = (uint8_t)i;
        }
        break;
    }
    case PICCO_BRAIN_MEMORY:
        q->seq_len = (uint8_t)(3 + (lvl >= 2) + (lvl >= 3) +
                               (lvl >= 4));
        for (int i = 0; i < q->seq_len; i++)
            q->seq[i] = (uint8_t)picco_brain_below(g, 4);
        g->phase = PICCO_BRAIN_SHOW;
        break;
    case PICCO_BRAIN_ODD: {
        q->base_shape = (uint8_t)picco_brain_below(g, 6);
        int odd = picco_brain_below(g, 5);
        if (odd >= q->base_shape) odd++;
        q->odd_pos = (uint8_t)picco_brain_below(g, 6);
        for (int i = 0; i < 6; i++)
            q->tiles[i] = (uint8_t)(i == q->odd_pos ? odd
                                                    : q->base_shape);
        break;
    }
    case PICCO_BRAIN_STROOP:
        q->word = (uint8_t)picco_brain_below(g, 4);
        q->shade = (uint8_t)picco_brain_below(g, 3);
        if (q->shade >= q->word) q->shade++;
        q->answer = q->shade;
        break;
    case PICCO_BRAIN_ORDER: {
        int16_t v[6] = {1, 2, 3, 4, 5, 6};
        for (int i = 5; i > 0; i--) {
            int j = picco_brain_below(g, i + 1);
            int16_t t = v[i]; v[i] = v[j]; v[j] = t;
        }
        for (int i = 0; i < 6; i++) q->tiles[i] = (uint8_t)v[i];
        break;
    }
    default:                 /* REACT */
        q->wait_ms = (uint16_t)(700 + picco_brain_below(g, 1900));
        q->answer = (uint8_t)picco_brain_below(g, 4);
        g->phase = PICCO_BRAIN_WAIT;
        break;
    }
}

static void picco_brain_init(picco_brain_t *g)
{
    memset(g, 0, sizeof(*g));
    g->mode = PICCO_BRAIN_MENU;
    g->rng = 0x9E3779B9u;
}

static void picco_brain_start(picco_brain_t *g, int daily, int ex,
                              uint32_t seed)
{
    g->mode = PICCO_BRAIN_PLAY;
    g->daily = (uint8_t)daily;
    g->ex = (uint8_t)(daily ? 0 : ex);
    g->q_idx = 0;
    memset(g->ex_score, 0, sizeof(g->ex_score));
    g->rng = seed ? seed : 0x9E3779B9u;
    picco_brain_gen(g);
}

/* Daily workout seeded by the date: same questions all day.
 * Only the first completion of a day records streak/history. */
static void picco_brain_daily(picco_brain_t *g, uint32_t date)
{
    g->date = date;
    g->counts = (uint8_t)(date != 0 && date != g->last_date);
    picco_brain_start(g, 1, 0,
                      date * 2654435761u ^ 0xB7A1u);
}

static void picco_brain_practice(picco_brain_t *g, int ex,
                                 uint32_t seed)
{
    g->counts = 0;
    picco_brain_start(g, 0, ex, seed);
}

static void picco_brain_quit(picco_brain_t *g)
{
    g->mode = PICCO_BRAIN_MENU;
    g->counts = 0;
}

static int picco_brain_total(const picco_brain_t *g)
{
    int sum = 0;
    for (int i = 0; i < PICCO_BRAIN_EXERCISES; i++)
        sum += g->ex_score[i];
    return sum / PICCO_BRAIN_EXERCISES;
}

/* Generic rating: 100 -> 20, 0 -> 80. */
static int picco_brain_age(const picco_brain_t *g)
{
    return 80 - picco_brain_total(g) * 60 / 100;
}

static void picco_brain_score_q(picco_brain_t *g, int correct,
                                int points)
{
    g->last_correct = (uint8_t)correct;
    g->last_points = (uint8_t)points;
    g->ex_score[g->ex] = (uint8_t)(g->ex_score[g->ex] + points);
    g->phase = PICCO_BRAIN_FEEDBACK;
}

/* Choice exercises (maths/stroop/odd/react). Returns 1 right,
 * 0 wrong, -1 refused (wrong phase / too early). */
static int picco_brain_answer(picco_brain_t *g, int choice,
                              int elapsed_ms)
{
    if (g->mode != PICCO_BRAIN_PLAY) return -1;
    int correct;
    if (g->ex == PICCO_BRAIN_ODD) {
        if (g->phase != PICCO_BRAIN_ASK) return -1;
        correct = choice == g->q.odd_pos;
    } else if (g->ex == PICCO_BRAIN_REACT) {
        if (g->phase != PICCO_BRAIN_ASK) return -1;
        correct = choice == g->q.answer;
    } else if (g->ex == PICCO_BRAIN_MATHS ||
               g->ex == PICCO_BRAIN_STROOP) {
        if (g->phase != PICCO_BRAIN_ASK) return -1;
        correct = choice == g->q.answer;
    } else {
        return -1;
    }
    int points = 0;
    if (correct) {
        points = 20;
        if (g->ex == PICCO_BRAIN_REACT) {
            if (elapsed_ms > 1100) points = 5;
            else if (elapsed_ms > 700) points = 10;
            else if (elapsed_ms > 450) points = 15;
        }
    }
    picco_brain_score_q(g, correct, points);
    return correct;
}

/* Memory playback: advance one step; returns the pad lit, or
 * -1 when playback ends and recall begins. */
static int picco_brain_show_step(picco_brain_t *g)
{
    if (g->phase != PICCO_BRAIN_SHOW) return -1;
    if (g->show_pos >= g->q.seq_len) {
        g->phase = PICCO_BRAIN_ASK;
        g->input_pos = 0;
        return -1;
    }
    return g->q.seq[g->show_pos++];
}

/* Reaction: the wait is over, target is live. */
static void picco_brain_react_go(picco_brain_t *g)
{
    if (g->phase == PICCO_BRAIN_WAIT) g->phase = PICCO_BRAIN_ASK;
}

/* Sequential taps (memory pads / order tiles). Returns 2 =
 * good so far, 1 = question complete right, 0 = wrong,
 * -1 refused. */
static int picco_brain_tap(picco_brain_t *g, int idx)
{
    if (g->mode != PICCO_BRAIN_PLAY || g->phase != PICCO_BRAIN_ASK)
        return -1;
    if (g->ex == PICCO_BRAIN_MEMORY) {
        if (idx != g->q.seq[g->input_pos]) {
            picco_brain_score_q(g, 0, 0);
            return 0;
        }
        g->input_pos++;
        if (g->input_pos >= g->q.seq_len) {
            picco_brain_score_q(g, 1, 20);
            return 1;
        }
        return 2;
    }
    if (g->ex == PICCO_BRAIN_ORDER) {
        if (idx < 0 || idx >= 6) return -1;
        if (g->q.tiles[idx] != g->input_pos + 1) {
            picco_brain_score_q(g, 0, 0);
            return 0;
        }
        g->input_pos++;
        if (g->input_pos >= 6) {
            picco_brain_score_q(g, 1, 20);
            return 1;
        }
        return 2;
    }
    return -1;
}

static int picco_brain_days_in_month(int y, int m)
{
    static const int8_t d[12] =
        {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)))
        return 29;
    return d[m - 1];
}

/* Is `date` the day right after `prev` (both YYYYMMDD)? */
static int picco_brain_next_day(uint32_t prev, uint32_t date)
{
    int y = (int)(prev / 10000), m = (int)(prev / 100 % 100);
    int d = (int)(prev % 100);
    if (m < 1 || m > 12 || d < 1) return 0;
    d++;
    if (d > picco_brain_days_in_month(y, m)) {
        d = 1;
        if (++m > 12) { m = 1; y++; }
    }
    return date == (uint32_t)(y * 10000 + m * 100 + d);
}

static void picco_brain_finish(picco_brain_t *g)
{
    g->mode = PICCO_BRAIN_DONE;
    if (!g->daily || !g->counts) return;
    g->counts = 0;
    if (picco_brain_next_day(g->last_date, g->date))
        g->streak++;
    else
        g->streak = 1;
    if (g->streak > g->best_streak) g->best_streak = g->streak;
    g->last_date = g->date;
    g->workouts++;
    if (g->hist_n == PICCO_BRAIN_HISTORY) {
        memmove(&g->hist[0], &g->hist[1],
                sizeof(g->hist[0]) * (PICCO_BRAIN_HISTORY - 1));
        g->hist_n--;
    }
    g->hist[g->hist_n].date = g->date;
    g->hist[g->hist_n].score = (uint8_t)picco_brain_total(g);
    g->hist_n++;
}

/* Advance after feedback: next question, next exercise, or
 * the results screen. */
static void picco_brain_next(picco_brain_t *g)
{
    if (g->mode != PICCO_BRAIN_PLAY ||
        g->phase != PICCO_BRAIN_FEEDBACK)
        return;
    g->q_idx++;
    if (g->q_idx >= PICCO_BRAIN_QUESTIONS) {
        g->q_idx = 0;
        if (!g->daily || g->ex >= PICCO_BRAIN_EXERCISES - 1) {
            picco_brain_finish(g);
            return;
        }
        g->ex++;
    }
    picco_brain_gen(g);
}

/* ─── Save pack/unpack (versioned, FNV checksum) ─────────── */
static uint32_t picco_brain_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static int picco_brain_pack(const picco_brain_t *g, uint8_t *buf,
                            int cap)
{
    int need = 4 + 10 + PICCO_BRAIN_EXERCISES + 4 * 4 + 2 * 3 + 1 +
               PICCO_BRAIN_HISTORY * 5 + (int)sizeof(picco_brain_q_t);
    if (cap < need) return 0;
    uint8_t *p = buf;
    *p++ = 'B'; *p++ = 'R'; *p++ = 1; *p++ = 0;
    *p++ = g->mode; *p++ = g->daily; *p++ = g->counts;
    *p++ = g->ex; *p++ = g->q_idx; *p++ = g->phase;
    *p++ = g->show_pos; *p++ = g->input_pos;
    *p++ = g->last_correct; *p++ = g->last_points;
    for (int i = 0; i < PICCO_BRAIN_EXERCISES; i++)
        *p++ = g->ex_score[i];
    uint32_t words[4] = {g->rng, g->date, g->last_date, 0};
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 4; k++)
            *p++ = (uint8_t)(words[i] >> (8 * k));
    uint16_t halves[3] = {g->streak, g->best_streak, g->workouts};
    for (int i = 0; i < 3; i++) {
        *p++ = (uint8_t)halves[i];
        *p++ = (uint8_t)(halves[i] >> 8);
    }
    *p++ = g->hist_n;
    for (int i = 0; i < PICCO_BRAIN_HISTORY; i++) {
        for (int k = 0; k < 4; k++)
            *p++ = (uint8_t)(g->hist[i].date >> (8 * k));
        *p++ = g->hist[i].score;
    }
    memcpy(p, &g->q, sizeof(g->q));
    p += sizeof(g->q);
    uint32_t h = picco_brain_fnv(buf, (int)(p - buf));
    if (cap < (int)(p - buf) + 4) return 0;
    for (int k = 0; k < 4; k++) *p++ = (uint8_t)(h >> (8 * k));
    return (int)(p - buf);
}

static int picco_brain_unpack(picco_brain_t *g, const uint8_t *buf,
                              int len)
{
    int need = 4 + 10 + PICCO_BRAIN_EXERCISES + 4 * 4 + 2 * 3 + 1 +
               PICCO_BRAIN_HISTORY * 5 + (int)sizeof(picco_brain_q_t) + 4;
    if (len != need) return 0;
    if (buf[0] != 'B' || buf[1] != 'R' || buf[2] != 1) return 0;
    uint32_t h = 0;
    for (int k = 0; k < 4; k++)
        h |= (uint32_t)buf[len - 4 + k] << (8 * k);
    if (h != picco_brain_fnv(buf, len - 4)) return 0;
    picco_brain_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = buf + 4;
    t.mode = *p++; t.daily = *p++; t.counts = *p++;
    t.ex = *p++; t.q_idx = *p++; t.phase = *p++;
    t.show_pos = *p++; t.input_pos = *p++;
    t.last_correct = *p++; t.last_points = *p++;
    for (int i = 0; i < PICCO_BRAIN_EXERCISES; i++)
        t.ex_score[i] = *p++;
    uint32_t *words[3] = {&t.rng, &t.date, &t.last_date};
    for (int i = 0; i < 4; i++) {
        uint32_t v = 0;
        for (int k = 0; k < 4; k++) v |= (uint32_t)*p++ << (8 * k);
        if (i < 3) *words[i] = v;
    }
    uint16_t *halves[3] = {&t.streak, &t.best_streak, &t.workouts};
    for (int i = 0; i < 3; i++) {
        *halves[i] = (uint16_t)(p[0] | (p[1] << 8));
        p += 2;
    }
    t.hist_n = *p++;
    for (int i = 0; i < PICCO_BRAIN_HISTORY; i++) {
        uint32_t v = 0;
        for (int k = 0; k < 4; k++) v |= (uint32_t)*p++ << (8 * k);
        t.hist[i].date = v;
        t.hist[i].score = *p++;
    }
    memcpy(&t.q, p, sizeof(t.q));
    if (t.mode > PICCO_BRAIN_DONE || t.ex >= PICCO_BRAIN_EXERCISES ||
        t.q_idx >= PICCO_BRAIN_QUESTIONS ||
        t.phase > PICCO_BRAIN_FEEDBACK ||
        t.hist_n > PICCO_BRAIN_HISTORY || t.daily > 1 ||
        t.counts > 1 || t.q.seq_len > 6 || t.q.answer > 3 ||
        t.q.odd_pos > 5 || t.q.word > 3 || t.q.shade > 3)
        return 0;
    for (int i = 0; i < PICCO_BRAIN_EXERCISES; i++)
        if (t.ex_score[i] > 100) return 0;
    for (int i = 0; i < t.hist_n; i++)
        if (t.hist[i].score > 100) return 0;
    *g = t;
    return 1;
}

#endif
