/* Piano Notes: learn the notes (Harry: "just want to learn the
 * notes"). Two octaves C4..B5, free play + three quizzes (name the
 * highlighted key, find the named key, read the staff treble/bass)
 * and six lessons that unlock as you get answers right.
 * The Picco has no speaker, so this is visual only: tap a key and
 * see its name and where it sits on the staff.
 * Pure logic, host-tested in tests/test_picco_piano.c. */
#ifndef PICCO_PIANO_H
#define PICCO_PIANO_H

#include <stdint.h>
#include <string.h>

#define PICCO_PN_LO 60            /* C4, middle C */
#define PICCO_PN_HI 83            /* B5 */
#define PICCO_PN_LESSONS 6
#define PICCO_PN_UNLOCK_AT 10     /* correct in a lesson unlocks next */
#define PICCO_PN_SAVE_MAX 64

enum {
    PICCO_PN_FREE = 0,            /* tap keys, see name + staff */
    PICCO_PN_NAME,                /* key lit, pick its name */
    PICCO_PN_FIND,                /* name shown, tap the key */
    PICCO_PN_STAFF                /* note on staff, tap the key */
};
enum { PICCO_PN_TREBLE = 0, PICCO_PN_BASS = 1 };

typedef struct {
    uint32_t rng;
    uint8_t mode;
    uint8_t lesson;               /* 0..5 */
    uint8_t unlocked;             /* highest lesson index allowed */
    uint8_t labels;               /* key labels on/off */
    uint8_t clef;                 /* staff quiz clef */
    uint8_t feedback;             /* 0 none 1 correct 2 wrong */
    uint8_t just_unlocked;        /* set on the unlocking answer */
    int8_t target;                /* quiz note (midi) */
    int8_t tapped;                /* last answer key / choice note */
    int8_t last;                  /* free-play last note */
    int8_t choices[4];            /* name-quiz options (midi) */
    uint8_t correct_idx;
    uint16_t streak;
    uint16_t best_streak;
    uint16_t lesson_correct[PICCO_PN_LESSONS];
    uint32_t score;
    uint32_t asked;
    uint32_t correct;
} picco_pn_t;

static const char *const PICCO_PN_LESSON_NAMES[PICCO_PN_LESSONS] = {
    "WHITE KEYS", "TWO OCTAVES", "BLACK KEYS",
    "TREBLE STAFF", "BASS STAFF", "EVERYTHING"
};

/* pitch class -> letter index (C=0..B=6), -1 for black keys */
static const int8_t PICCO_PN_LETTER[12] = {
    0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6
};
/* pitch class -> letter it sharpens (C#->C etc), -1 for white keys */
static const int8_t PICCO_PN_SHARP_OF[12] = {
    -1, 0, -1, 1, -1, -1, 3, -1, 4, -1, 5, -1
};

static inline int picco_pn_is_black(int midi)
{
    if (midi < 0) return 0;
    return PICCO_PN_LETTER[midi % 12] < 0;
}

/* 0..13 across C4..B5, -1 for black/out-of-range. */
static inline int picco_pn_white_index(int midi)
{
    if (midi < PICCO_PN_LO || midi > PICCO_PN_HI ||
        picco_pn_is_black(midi))
        return -1;
    int idx = 0;
    for (int m = PICCO_PN_LO; m < midi; m++)
        if (!picco_pn_is_black(m)) idx++;
    return idx;
}

/* "C4", "F#5" ... empty string out of keyboard range. */
static inline void picco_pn_name(int midi, char *buf, int cap)
{
    if (cap < 4) { if (cap > 0) buf[0] = '\0'; return; }
    if (midi < PICCO_PN_LO || midi > PICCO_PN_HI) {
        buf[0] = '\0';
        return;
    }
    int pc = midi % 12;
    int letter = picco_pn_is_black(midi) ? PICCO_PN_SHARP_OF[pc]
                                         : PICCO_PN_LETTER[pc];
    int n = 0;
    buf[n++] = (char)('A' + (letter + 2) % 7);   /* C->C ... B->B */
    if (picco_pn_is_black(midi)) buf[n++] = '#';
    buf[n++] = (char)('0' + midi / 12 - 1);
    buf[n] = '\0';
}

/* Staff slot in half-spaces above the bottom line (even = line).
 * Sharps sit in their letter's slot. Works for any midi. */
static inline int picco_pn_staff_pos(int midi, int clef)
{
    int pc = ((midi % 12) + 12) % 12;
    int letter = picco_pn_is_black(midi) ? PICCO_PN_SHARP_OF[pc]
                                         : PICCO_PN_LETTER[pc];
    int diatonic = (midi / 12 - 1) * 7 + letter;  /* C4 = 28 */
    /* treble bottom line E4 = 30, bass bottom line G2 = 18 */
    return diatonic - (clef == PICCO_PN_BASS ? 18 : 30);
}

/* Which notes a lesson quizzes. */
static inline int picco_pn_in_pool(int lesson, int midi)
{
    if (midi < PICCO_PN_LO || midi > PICCO_PN_HI) return 0;
    switch (lesson) {
    case 0: return midi <= 71 && !picco_pn_is_black(midi);
    case 1: return !picco_pn_is_black(midi);
    case 2: return picco_pn_is_black(midi) || midi % 12 == 0;
    case 3: return midi >= 60 && midi <= 77 && !picco_pn_is_black(midi);
    case 4: return midi >= 60 && midi <= 71 && !picco_pn_is_black(midi);
    default: return 1;
    }
}

static inline uint32_t picco_pn_rand(picco_pn_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}

static inline int picco_pn_pool_note(picco_pn_t *g, int avoid)
{
    int pool[24], n = 0;
    for (int m = PICCO_PN_LO; m <= PICCO_PN_HI; m++)
        if (picco_pn_in_pool(g->lesson, m)) pool[n++] = m;
    if (!n) return PICCO_PN_LO;
    int pick = pool[picco_pn_rand(g) % (uint32_t)n];
    if (pick == avoid && n > 1)
        pick = pool[(picco_pn_rand(g) % (uint32_t)(n - 1) +
                     (pick == pool[n - 1] ? 0 : 1)) % n];
    if (pick == avoid) {           /* belt and braces */
        for (int i = 0; i < n; i++)
            if (pool[i] != avoid) { pick = pool[i]; break; }
    }
    return pick;
}

static inline void picco_pn_next(picco_pn_t *g)
{
    g->feedback = 0;
    g->just_unlocked = 0;
    g->tapped = -1;
    if (g->mode == PICCO_PN_FREE) return;
    g->clef = g->lesson == 4 ? PICCO_PN_BASS
            : g->lesson == 3 ? PICCO_PN_TREBLE
            : (picco_pn_rand(g) & 1) ? PICCO_PN_BASS : PICCO_PN_TREBLE;
    g->target = (int8_t)picco_pn_pool_note(g, g->target);
    /* Name-quiz options: target + 3 distinct distractors nearby. */
    g->choices[0] = g->target;
    int got = 1, guard = 0;
    while (got < 4 && guard++ < 200) {
        int cand = g->target + (int)(picco_pn_rand(g) % 13) - 6;
        if (cand < PICCO_PN_LO || cand > PICCO_PN_HI) continue;
        int dup = 0;
        for (int i = 0; i < got; i++)
            if (g->choices[i] == cand) dup = 1;
        if (!dup) g->choices[got++] = (int8_t)cand;
    }
    while (got < 4) { g->choices[got] = (int8_t)(PICCO_PN_LO + got); got++; }
    for (int i = 3; i > 0; i--) {  /* shuffle */
        int j = (int)(picco_pn_rand(g) % (uint32_t)(i + 1));
        int8_t tmp = g->choices[i];
        g->choices[i] = g->choices[j];
        g->choices[j] = tmp;
    }
    for (int i = 0; i < 4; i++)
        if (g->choices[i] == g->target) g->correct_idx = (uint8_t)i;
}

static inline void picco_pn_init(picco_pn_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x1234567u;
    g->mode = PICCO_PN_FREE;
    g->labels = 1;
    g->target = -1;
    g->tapped = -1;
    g->last = -1;
}

static inline void picco_pn_set_mode(picco_pn_t *g, int mode)
{
    if (mode < PICCO_PN_FREE || mode > PICCO_PN_STAFF) return;
    g->mode = (uint8_t)mode;
    g->feedback = 0;
    g->tapped = -1;
    if (mode != PICCO_PN_FREE) picco_pn_next(g);
}

static inline int picco_pn_set_lesson(picco_pn_t *g, int lesson)
{
    if (lesson < 0 || lesson >= PICCO_PN_LESSONS ||
        lesson > g->unlocked)
        return 0;
    g->lesson = (uint8_t)lesson;
    g->feedback = 0;
    g->tapped = -1;
    if (g->mode != PICCO_PN_FREE) picco_pn_next(g);
    return 1;
}

static inline int picco_pn_score_answer(picco_pn_t *g, int right)
{
    g->asked++;
    g->feedback = right ? 1 : 2;
    if (right) {
        g->correct++;
        g->streak++;
        if (g->streak > g->best_streak) g->best_streak = g->streak;
        g->score += 10 + (g->streak > 10 ? 10 : g->streak);
        if (g->lesson_correct[g->lesson] < 0xFFFF)
            g->lesson_correct[g->lesson]++;
        if (g->lesson == g->unlocked &&
            g->unlocked < PICCO_PN_LESSONS - 1 &&
            g->lesson_correct[g->lesson] >= PICCO_PN_UNLOCK_AT) {
            g->unlocked++;
            g->just_unlocked = 1;
        }
    } else {
        g->streak = 0;
    }
    return right;
}

/* Name quiz: answer by choice index. 1 right, 0 wrong, -1 refused. */
static inline int picco_pn_answer_choice(picco_pn_t *g, int idx)
{
    if (g->mode != PICCO_PN_NAME || g->feedback || idx < 0 || idx > 3)
        return -1;
    g->tapped = g->choices[idx];
    return picco_pn_score_answer(g, idx == g->correct_idx);
}

/* Find/staff quiz: answer by tapping a key. */
static inline int picco_pn_answer_key(picco_pn_t *g, int midi)
{
    if ((g->mode != PICCO_PN_FIND && g->mode != PICCO_PN_STAFF) ||
        g->feedback || midi < PICCO_PN_LO || midi > PICCO_PN_HI)
        return -1;
    g->tapped = (int8_t)midi;
    return picco_pn_score_answer(g, midi == g->target);
}

static inline int picco_pn_tap_free(picco_pn_t *g, int midi)
{
    if (midi < PICCO_PN_LO || midi > PICCO_PN_HI) return 0;
    g->last = (int8_t)midi;
    return 1;
}

/* ── Save: versioned, FNV-checksummed, range-checked ─────────────── */
static inline uint32_t picco_pn_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static inline int picco_pn_pack(const picco_pn_t *g, uint8_t *buf, int cap)
{
    if (cap < 46) return 0;
    uint8_t *p = buf;
    *p++ = 'P'; *p++ = 'N'; *p++ = 1;
    *p++ = g->mode; *p++ = g->lesson; *p++ = g->unlocked;
    *p++ = g->labels; *p++ = g->clef;
    *p++ = (uint8_t)g->target; *p++ = (uint8_t)g->last;
    memcpy(p, &g->rng, 4); p += 4;
    memcpy(p, &g->streak, 2); p += 2;
    memcpy(p, &g->best_streak, 2); p += 2;
    memcpy(p, g->lesson_correct, sizeof(g->lesson_correct));
    p += sizeof(g->lesson_correct);
    memcpy(p, &g->score, 4); p += 4;
    memcpy(p, &g->asked, 4); p += 4;
    memcpy(p, &g->correct, 4); p += 4;
    uint32_t h = picco_pn_fnv(buf, (int)(p - buf));
    memcpy(p, &h, 4); p += 4;
    return (int)(p - buf);
}

static inline int picco_pn_unpack(picco_pn_t *g, const uint8_t *buf, int len)
{
    if (len != 46 || buf[0] != 'P' || buf[1] != 'N' || buf[2] != 1)
        return 0;
    uint32_t h;
    memcpy(&h, buf + 42, 4);
    if (h != picco_pn_fnv(buf, 42)) return 0;
    picco_pn_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = buf + 3;
    t.mode = *p++; t.lesson = *p++; t.unlocked = *p++;
    t.labels = *p++; t.clef = *p++;
    t.target = (int8_t)*p++; t.last = (int8_t)*p++;
    memcpy(&t.rng, p, 4); p += 4;
    memcpy(&t.streak, p, 2); p += 2;
    memcpy(&t.best_streak, p, 2); p += 2;
    memcpy(t.lesson_correct, p, sizeof(t.lesson_correct));
    p += sizeof(t.lesson_correct);
    memcpy(&t.score, p, 4); p += 4;
    memcpy(&t.asked, p, 4); p += 4;
    memcpy(&t.correct, p, 4); p += 4;
    if (t.mode > PICCO_PN_STAFF || t.lesson >= PICCO_PN_LESSONS ||
        t.unlocked >= PICCO_PN_LESSONS || t.lesson > t.unlocked ||
        t.labels > 1 || t.clef > 1 ||
        (t.target != -1 &&
         (t.target < PICCO_PN_LO || t.target > PICCO_PN_HI)) ||
        (t.last != -1 && (t.last < PICCO_PN_LO || t.last > PICCO_PN_HI)) ||
        t.correct > t.asked)
        return 0;
    t.tapped = -1;
    *g = t;
    if (g->mode != PICCO_PN_FREE) picco_pn_next(g);
    return 1;
}

#endif
