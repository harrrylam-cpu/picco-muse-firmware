/*
 * BOOX Picco — Words, a toddler word-learning game with dash
 * (Harry: "Make a toddler word learning game, With dash himself").
 * Pure game logic only: no drawing, no timers, no NVS — the hub page
 * in picco_ui.cpp owns those, so this module host-tests as-is
 * (tests/test_picco_words.c).
 *
 * The rhythm is gentle by design: two LEARN cards (big picture, huge
 * word, tap anywhere and dash celebrates), then one QUIZ card
 * ("Which is CAT?") asking for one of the two words just learned,
 * with three big picture choices. There is no fail state and no
 * score pressure: a wrong tap just marks that picture tried and
 * dash says try again; stars only ever go up (one per learn card
 * finished and per quiz answered), and the hub persists the total.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PICCO_WORD_CAT_ANIMAL = 0,
    PICCO_WORD_CAT_FOOD,
    PICCO_WORD_CAT_NATURE,
    PICCO_WORD_CAT_THING,
    PICCO_WORD_CATS
};

/* Picture ids, in word-table order. The hub draws each with vector
 * shapes (no image assets); the id is also the word's table index. */
enum {
    PICCO_WORD_PIC_CAT = 0, PICCO_WORD_PIC_DOG, PICCO_WORD_PIC_FISH,
    PICCO_WORD_PIC_BIRD, PICCO_WORD_PIC_PIG, PICCO_WORD_PIC_COW,
    PICCO_WORD_PIC_FROG, PICCO_WORD_PIC_BEAR, PICCO_WORD_PIC_LION,
    PICCO_WORD_PIC_DUCK,
    PICCO_WORD_PIC_APPLE, PICCO_WORD_PIC_BANANA, PICCO_WORD_PIC_EGG,
    PICCO_WORD_PIC_CAKE, PICCO_WORD_PIC_MILK, PICCO_WORD_PIC_BREAD,
    PICCO_WORD_PIC_PEAR, PICCO_WORD_PIC_GRAPE,
    PICCO_WORD_PIC_SUN, PICCO_WORD_PIC_MOON, PICCO_WORD_PIC_STAR,
    PICCO_WORD_PIC_TREE, PICCO_WORD_PIC_FLOWER, PICCO_WORD_PIC_RAIN,
    PICCO_WORD_PIC_SNOW, PICCO_WORD_PIC_LEAF,
    PICCO_WORD_PIC_BALL, PICCO_WORD_PIC_BOOK, PICCO_WORD_PIC_CAR,
    PICCO_WORD_PIC_BOAT, PICCO_WORD_PIC_KEY, PICCO_WORD_PIC_HAT,
    PICCO_WORD_PIC_SHOE, PICCO_WORD_PIC_CLOCK,
    PICCO_WORD_COUNT
};

enum {
    PICCO_WORDS_LEARN = 0,   /* big picture + huge word; tap = celebrate */
    PICCO_WORDS_QUIZ,        /* "Which is CAT?" + 3 picture choices */
};

/* picco_words_tap_choice() results. */
enum {
    PICCO_WORDS_WRONG = 0,   /* gentle: that picture is marked tried */
    PICCO_WORDS_CORRECT = 1, /* star earned; hub celebrates, then next */
    PICCO_WORDS_IGNORED = 2, /* already tried / not a quiz / finished */
};

typedef struct {
    int word;            /* current word (learn card, or quiz answer) */
    int mode;            /* PICCO_WORDS_LEARN / PICCO_WORDS_QUIZ */
    int round;           /* cards dealt so far, 0-based */
    int choices[3];      /* quiz: the three picture words, shuffled */
    int answer_pos;      /* quiz: which choice slot holds the answer */
    int tried_mask;      /* quiz: bit per wrongly-tapped choice slot */
    int stars;           /* only ever goes up */
    bool done;           /* this card is finished (celebrating) */
    int recent[2];       /* last two learned words (-1 = none yet) */
    int last_learn;      /* previous learn word, never dealt twice */
    uint32_t rng;
} picco_words_t;

/* Fresh game at the first learn card. seed 0 is replaced (xorshift
 * sticks at 0); stars carries the persisted total in. */
void picco_words_init(picco_words_t *g, uint32_t seed, int stars);

/* Deal the next card: learn, learn, quiz, learn, learn, quiz...
 * The quiz asks for one of the two words just learned. */
void picco_words_next(picco_words_t *g);

/* Learn card tapped (dash / picture / word): earns a star and
 * remembers the word for the quiz. False if not a fresh learn card. */
bool picco_words_tap_learn(picco_words_t *g);

/* Quiz choice tapped (slot 0..2). Wrong taps mark the slot tried
 * and cost nothing; the right one earns a star. */
int picco_words_tap_choice(picco_words_t *g, int pos);

/* Wrong taps on the current quiz card (0..2). */
int picco_words_tried_count(const picco_words_t *g);

/* May the quiz choice labels show? Only once the card is done
 * (celebrating): before the guess the prompt word matching one
 * label exactly gave the answer away (Harry 2026-12-20), and a
 * tried card's label would do the elimination for the toddler.
 * Pictures only until the star lands, then labels teach. */
static inline bool picco_words_label_visible(const picco_words_t *g)
{
    return g && g->done;
}

/* The word table. Index = picture id. Out-of-range clamps to 0. */
int picco_words_count(void);
const char *picco_words_text(int word);       /* "CAT" */
int picco_words_category(int word);           /* PICCO_WORD_CAT_* */
const char *picco_words_category_name(int cat);  /* "Animals" */

#ifdef __cplusplus
}
#endif
