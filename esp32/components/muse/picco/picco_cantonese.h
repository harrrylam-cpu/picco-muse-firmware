/*
 * BOOX Picco — Cantonese lessons with dash, Duolingo-style
 * (Harry: "Duolingo style dash... to learn a language, Cantonese
 * please"). Pure logic only: no drawing, no timers, no NVS — the
 * hub page in picco_ui.cpp owns those, so this module host-tests
 * as-is (tests/test_picco_cantonese.c).
 *
 * A lesson is six items taken in table order from a rotating start
 * (the hub persists where the next lesson begins, so lessons walk
 * greetings -> food -> numbers -> ... and wrap). Flow: a LEARN card
 * per item (dash teaches: English, Jyutping with tone numbers, the
 * characters), then a QUIZ card per item rotating three question
 * kinds — English -> Jyutping, Jyutping -> English, and "which
 * tone?" on the first syllable. A wrong answer explains itself and
 * the item is requeued at the end of the session (simple spaced
 * repetition, capped so a session always ends); a right answer
 * after a miss earns half XP. XP feeds a daily goal and a day
 * streak; both use a sane-clock guard (an unset or stepped-back
 * clock never resets progress, it just doesn't advance it).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PICCO_CAN_CAT_GREETINGS = 0,
    PICCO_CAN_CAT_FOOD,
    PICCO_CAN_CAT_NUMBERS,
    PICCO_CAN_CAT_FAMILY,
    PICCO_CAN_CAT_DIRECTIONS,
    PICCO_CAN_CAT_SHOPPING,
    PICCO_CAN_CATS
};

enum {
    PICCO_CAN_LEARN = 0,     /* dash teaches the item; tap Next */
    PICCO_CAN_QUIZ_EN2JP,    /* "How do you say X?" -> Jyutping choices */
    PICCO_CAN_QUIZ_JP2EN,    /* "What does Y mean?" -> English choices */
    PICCO_CAN_QUIZ_TONE,     /* "Which tone is the first syllable?" */
};

/* Session phase. FEEDBACK holds the explanation until Next. */
enum {
    PICCO_CAN_PHASE_CARD = 0,
    PICCO_CAN_PHASE_FEEDBACK,
    PICCO_CAN_PHASE_DONE,
};

/* picco_cantonese_answer() results. */
enum {
    PICCO_CAN_WRONG = 0,     /* explained + requeued (if retries left) */
    PICCO_CAN_CORRECT = 1,
    PICCO_CAN_IGNORED = 2,   /* not a quiz card / already answered */
};

enum {
    PICCO_CAN_LESSON_ITEMS = 6,  /* items taught per lesson */
    PICCO_CAN_CHOICES = 4,
    PICCO_CAN_MAX_REQUEUE = 2,   /* per item; then the session moves on */
    PICCO_CAN_QUEUE_MAX = 32,    /* 6 learn + 6 quiz + 12 requeues + slack */
    PICCO_CAN_XP_LEARN = 2,
    PICCO_CAN_XP_CORRECT = 10,   /* first try */
    PICCO_CAN_XP_RETRY = 5,      /* right after a miss */
    PICCO_CAN_DAILY_GOAL = 50,   /* XP a day */
};

typedef struct {
    int item;            /* table index of the current card */
    int kind;            /* PICCO_CAN_LEARN / QUIZ_* */
    int phase;           /* PICCO_CAN_PHASE_* */
    int choices[PICCO_CAN_CHOICES]; /* quiz: item indices, or tone
                                       numbers 1..6 for QUIZ_TONE */
    int answer_pos;      /* quiz: which choice slot is right */
    int chosen_pos;      /* feedback: slot tapped, -1 before */
    bool last_correct;   /* feedback: was the tap right */
    int last_xp;         /* feedback: XP that tap earned */
    int xp;              /* XP earned this session */
    int mastered;        /* items answered right (of LESSON_ITEMS) */
    int queue_len;       /* cards queued (grows as misses requeue) */
    int queue_pos;       /* current card within the queue */
    int items[PICCO_CAN_LESSON_ITEMS];
    int missed[PICCO_CAN_LESSON_ITEMS];   /* requeues used per item slot */
    int queue_item[PICCO_CAN_QUEUE_MAX];
    int queue_kind[PICCO_CAN_QUEUE_MAX];
    uint32_t rng;
} picco_cantonese_t;

/* Persisted progress; the hub mirrors this in NVS. Days are
 * YYYYMMDD ints, 0 = clock was not sane when last stamped. */
typedef struct {
    int xp_total;
    int xp_today;
    uint32_t xp_day;       /* day xp_today belongs to */
    int streak;            /* lesson days in a row */
    uint32_t last_day;     /* last lesson-completed day */
    int lessons_done;
    int next_start;        /* table index the next lesson starts at */
} picco_cantonese_progress_t;

/* Start a lesson at table index `start` (wraps; out-of-range
 * clamps). seed 0 is replaced (xorshift sticks at 0). */
void picco_cantonese_init(picco_cantonese_t *s, uint32_t seed, int start);

/* Where the lesson after this one starts (start + items, wrapped). */
int picco_cantonese_next_start(const picco_cantonese_t *s);

/* Learn card's Next, or feedback's Continue: deal the next card,
 * or finish (phase DONE). Returns the new phase. Ignored (returns
 * current phase) on an unanswered quiz card. */
int picco_cantonese_next(picco_cantonese_t *s);

/* Quiz choice tapped (slot 0..3). Moves to FEEDBACK either way;
 * wrong requeues the item at the session's end. */
int picco_cantonese_answer(picco_cantonese_t *s, int pos);

/* Cards dealt / total queued, for the progress bar. Total grows
 * when a miss requeues, so the bar can step back — honest SRS. */
int picco_cantonese_progress_done(const picco_cantonese_t *s);
int picco_cantonese_progress_total(const picco_cantonese_t *s);

/* Add XP, rolling xp_today over when `today_ymd` is a sane new
 * day. today 0 (clock unset) or a stepped-back clock keeps the
 * existing day bucket. Negative XP is ignored. */
void picco_cantonese_add_xp(picco_cantonese_progress_t *p, int xp,
                            uint32_t today_ymd);

/* A lesson finished: lessons_done++, streak advances if today is
 * the day after last_day, holds if same day / clock not sane,
 * restarts at 1 after a gap. */
void picco_cantonese_complete_lesson(picco_cantonese_progress_t *p,
                                     uint32_t today_ymd);

/* The streak to show: stored value while alive (lesson today or
 * yesterday), 0 after a missed day; clock unset keeps stored. */
int picco_cantonese_effective_streak(const picco_cantonese_progress_t *p,
                                     uint32_t today_ymd);

/* XP counted toward today's goal (0 if xp_day is a past sane day
 * and no XP has been earned yet today). */
int picco_cantonese_xp_today(const picco_cantonese_progress_t *p,
                             uint32_t today_ymd);

/* The item table. Out-of-range clamps to 0. */
int picco_cantonese_count(void);
const char *picco_cantonese_english(int item);   /* "thank you (for help)" */
const char *picco_cantonese_jyutping(int item);  /* "m4 goi1" */
const char *picco_cantonese_chars(int item);     /* UTF-8 characters */
int picco_cantonese_category(int item);          /* PICCO_CAN_CAT_* */
const char *picco_cantonese_category_name(int cat);  /* "Greetings" */

/* Tone (1..6) of the item's first syllable, parsed from its
 * Jyutping; 0 if the table entry somehow has none. */
int picco_cantonese_first_tone(int item);

/* The tone guide: tones 1..6 on one syllable (si1..si6). */
const char *picco_cantonese_tone_example(int tone);  /* "si1" */
const char *picco_cantonese_tone_chars(int tone);    /* characters */
const char *picco_cantonese_tone_meaning(int tone);  /* "poem" */
const char *picco_cantonese_tone_shape(int tone);    /* "high, flat" */

#ifdef __cplusplus
}
#endif
