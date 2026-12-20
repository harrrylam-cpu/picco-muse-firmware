/* BOOX Picco — Words logic. See picco_words.h. */
#include "picco_words.h"

#include <string.h>

struct word_def { const char *text; uint8_t cat; };

/* Order must match the PICCO_WORD_PIC_* ids in the header. Short,
 * concrete, sayable words a toddler meets every day. */
static const struct word_def WORDS[PICCO_WORD_COUNT] = {
    { "CAT",    PICCO_WORD_CAT_ANIMAL },
    { "DOG",    PICCO_WORD_CAT_ANIMAL },
    { "FISH",   PICCO_WORD_CAT_ANIMAL },
    { "BIRD",   PICCO_WORD_CAT_ANIMAL },
    { "PIG",    PICCO_WORD_CAT_ANIMAL },
    { "COW",    PICCO_WORD_CAT_ANIMAL },
    { "FROG",   PICCO_WORD_CAT_ANIMAL },
    { "BEAR",   PICCO_WORD_CAT_ANIMAL },
    { "LION",   PICCO_WORD_CAT_ANIMAL },
    { "DUCK",   PICCO_WORD_CAT_ANIMAL },
    { "APPLE",  PICCO_WORD_CAT_FOOD },
    { "BANANA", PICCO_WORD_CAT_FOOD },
    { "EGG",    PICCO_WORD_CAT_FOOD },
    { "CAKE",   PICCO_WORD_CAT_FOOD },
    { "MILK",   PICCO_WORD_CAT_FOOD },
    { "BREAD",  PICCO_WORD_CAT_FOOD },
    { "PEAR",   PICCO_WORD_CAT_FOOD },
    { "GRAPE",  PICCO_WORD_CAT_FOOD },
    { "SUN",    PICCO_WORD_CAT_NATURE },
    { "MOON",   PICCO_WORD_CAT_NATURE },
    { "STAR",   PICCO_WORD_CAT_NATURE },
    { "TREE",   PICCO_WORD_CAT_NATURE },
    { "FLOWER", PICCO_WORD_CAT_NATURE },
    { "RAIN",   PICCO_WORD_CAT_NATURE },
    { "SNOW",   PICCO_WORD_CAT_NATURE },
    { "LEAF",   PICCO_WORD_CAT_NATURE },
    { "BALL",   PICCO_WORD_CAT_THING },
    { "BOOK",   PICCO_WORD_CAT_THING },
    { "CAR",    PICCO_WORD_CAT_THING },
    { "BOAT",   PICCO_WORD_CAT_THING },
    { "KEY",    PICCO_WORD_CAT_THING },
    { "HAT",    PICCO_WORD_CAT_THING },
    { "SHOE",   PICCO_WORD_CAT_THING },
    { "CLOCK",  PICCO_WORD_CAT_THING },
};

static const char *const CAT_NAMES[PICCO_WORD_CATS] = {
    "Animals", "Food", "Nature", "Things",
};

static uint32_t rng_next(picco_words_t *g)
{
    /* 0 sticks xorshift at 0 forever: pick_learn would spin
     * when last_learn == 0 on an uninitialised struct. */
    uint32_t s = g->rng ? g->rng : 0x9E3779B9u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    g->rng = s;
    return s;
}

static int rng_below(picco_words_t *g, int n)
{
    return n > 0 ? (int)(rng_next(g) % (uint32_t)n) : 0;
}

/* Round wraps on a multiple of three so the learn/learn/quiz
 * rhythm survives the cap (a plain cap froze the game on learn
 * cards forever once round hit it). */
#define WORDS_ROUND_CYCLE 999999

static int clamp_word(int word);

static void sanitize(picco_words_t *g)
{
    if (g->stars < 0) g->stars = 0;
    if (g->stars > 1000000) g->stars = 1000000;
    if (g->round < 0 || g->round >= WORDS_ROUND_CYCLE) g->round = 0;
    /* -1 is the no-card-yet sentinel init deals from. */
    if (g->word < -1 || g->word >= PICCO_WORD_COUNT) g->word = -1;
    if (g->last_learn < -1 || g->last_learn >= PICCO_WORD_COUNT)
        g->last_learn = -1;
    for (int i = 0; i < 2; i++)
        if (g->recent[i] < -1 || g->recent[i] >= PICCO_WORD_COUNT)
            g->recent[i] = -1;
    /* A wild answer_pos wedged the quiz: every tap was "wrong",
     * all three slots tried, no way to finish the card. */
    if (g->answer_pos < 0 || g->answer_pos > 2) g->answer_pos = 0;
    g->tried_mask &= 0x7 & ~(1 << g->answer_pos);  /* answer untried */
    for (int i = 0; i < 3; i++)
        g->choices[i] = clamp_word(g->choices[i]);
    if (g->mode != PICCO_WORDS_QUIZ) g->mode = PICCO_WORDS_LEARN;
    if (g->mode == PICCO_WORDS_QUIZ) {
        /* The answer slot must show the asked word, and the three
         * pictures must differ: corrupt choices otherwise made the
         * picture of the right word tap "wrong" (or two slots show
         * it and only one counts). Repair in place, deterministically. */
        g->word = clamp_word(g->word);
        g->choices[g->answer_pos] = g->word;
        for (int i = 0; i < 3; i++) {
            if (i == g->answer_pos) continue;
            bool dup = g->choices[i] == g->word;
            for (int j = 0; j < i && !dup; j++)
                if (g->choices[i] == g->choices[j]) dup = true;
            if (!dup) continue;
            for (int w = 0; w < PICCO_WORD_COUNT; w++) {
                bool used = w == g->word;
                for (int j = 0; j < 3 && !used; j++)
                    if (j != i && g->choices[j] == w) used = true;
                if (!used) { g->choices[i] = w; break; }
            }
        }
    }
}

int picco_words_count(void) { return PICCO_WORD_COUNT; }

static int clamp_word(int word)
{
    return (word < 0 || word >= PICCO_WORD_COUNT) ? 0 : word;
}

const char *picco_words_text(int word) { return WORDS[clamp_word(word)].text; }
int picco_words_category(int word) { return WORDS[clamp_word(word)].cat; }

const char *picco_words_category_name(int cat)
{
    return (cat < 0 || cat >= PICCO_WORD_CATS) ? "" : CAT_NAMES[cat];
}

/* A learn word: anything except the one just learned and the card
 * on screen now, so the same card never comes up twice in a row —
 * including when a parent skips a learn card untapped (last_learn
 * never saw it, and the repeat looked like Next did nothing). */
static int pick_learn(picco_words_t *g)
{
    int w;
    do {
        w = rng_below(g, PICCO_WORD_COUNT);
    } while (w == g->last_learn || w == g->word);
    return w;
}

/* Quiz choices: the answer plus two distractors, preferring the
 * answer's own category (CAT among DOG and PIG teaches more than
 * CAT among CAR and SUN), all distinct, answer in a random slot. */
static void deal_choices(picco_words_t *g)
{
    g->word = clamp_word(g->word);
    int cand[PICCO_WORD_COUNT];
    int n = 0;
    for (int i = 0; i < PICCO_WORD_COUNT; i++)
        if (i != g->word && WORDS[i].cat == WORDS[g->word].cat)
            cand[n++] = i;
    if (n < 2) {   /* a tiny category someday: fall back to any word */
        n = 0;
        for (int i = 0; i < PICCO_WORD_COUNT; i++)
            if (i != g->word) cand[n++] = i;
    }
    /* Partial shuffle: only the first two slots get used. */
    for (int i = 0; i < 2; i++) {
        int j = i + rng_below(g, n - i);
        int t = cand[i];
        cand[i] = cand[j];
        cand[j] = t;
    }
    g->answer_pos = rng_below(g, 3);
    int d = 0;
    for (int i = 0; i < 3; i++)
        g->choices[i] = (i == g->answer_pos) ? g->word : cand[d++];
    g->tried_mask = 0;
}

static void deal(picco_words_t *g)
{
    sanitize(g);
    g->done = false;
    if (g->round % 3 == 2) {
        /* Quiz: ask for one of the two words just learned. */
        g->mode = PICCO_WORDS_QUIZ;
        int a = g->recent[0], b = g->recent[1];
        if (a >= PICCO_WORD_COUNT) a = -1;
        if (b >= PICCO_WORD_COUNT) b = -1;
        if (a >= 0 && b >= 0 && a != b)
            g->word = rng_below(g, 2) ? a : b;
        else if (a >= 0)
            g->word = a;
        else if (b >= 0)
            g->word = b;
        else
            g->word = pick_learn(g);
        deal_choices(g);
    } else {
        g->mode = PICCO_WORDS_LEARN;
        g->word = pick_learn(g);
        g->choices[0] = g->choices[1] = g->choices[2] = g->word;
        g->answer_pos = 0;
        g->tried_mask = 0;
    }
}

void picco_words_init(picco_words_t *g, uint32_t seed, int stars)
{
    if (!g) return;
    /* deal()->sanitize() reads mode/choices/tried_mask: without
     * this, init on a fresh struct read uninitialised memory. */
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0xC47u;
    g->stars = stars > 0 ? (stars > 1000000 ? 1000000 : stars) : 0;
    g->round = 0;
    g->word = -1;
    g->recent[0] = g->recent[1] = -1;
    g->last_learn = -1;
    deal(g);
}

void picco_words_next(picco_words_t *g)
{
    if (!g) return;
    sanitize(g);
    g->round = (g->round + 1) % WORDS_ROUND_CYCLE;
    deal(g);
}

bool picco_words_tap_learn(picco_words_t *g)
{
    if (!g) return false;
    sanitize(g);   /* first: a corrupt mode must not wedge the card */
    if (g->mode != PICCO_WORDS_LEARN || g->done) return false;
    /* word -1 is init's no-card sentinel; on a live learn card the
     * hub renders word 0, so credit/remember that word, not -1. */
    if (g->word < 0) g->word = 0;
    g->done = true;
    if (g->stars < 1000000) g->stars++;
    g->recent[1] = g->recent[0];
    g->recent[0] = g->word;
    g->last_learn = g->word;
    return true;
}

int picco_words_tap_choice(picco_words_t *g, int pos)
{
    if (!g || pos < 0 || pos > 2) return PICCO_WORDS_IGNORED;
    sanitize(g);
    if (g->mode != PICCO_WORDS_QUIZ || g->done)
        return PICCO_WORDS_IGNORED;
    if (g->tried_mask & (1 << pos)) return PICCO_WORDS_IGNORED;
    if (pos == g->answer_pos) {
        g->done = true;
        if (g->stars < 1000000) g->stars++;
        return PICCO_WORDS_CORRECT;
    }
    g->tried_mask |= 1 << pos;   /* marked tried; nothing is lost */
    return PICCO_WORDS_WRONG;
}

int picco_words_tried_count(const picco_words_t *g)
{
    if (!g) return 0;
    /* Contract is 0..2 wrong taps: a corrupt mask with the answer
     * bit set must not report 3 (the hub hints at exactly 2). */
    int mask = g->tried_mask & 0x7;
    if (g->answer_pos >= 0 && g->answer_pos <= 2)
        mask &= ~(1 << g->answer_pos);
    int n = 0;
    for (int i = 0; i < 3; i++)
        if (mask & (1 << i)) n++;
    return n > 2 ? 2 : n;
}
