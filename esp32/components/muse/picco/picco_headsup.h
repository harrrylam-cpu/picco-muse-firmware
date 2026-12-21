/* Heads Up charades pure logic: the holder holds the Picco to
 * their forehead, friends act or describe the HUGE word, holder
 * taps GOT IT or PASS before the timer runs out. 6 categories x
 * 30 embedded words, deck shuffled with no repeats until it runs
 * out (then reshuffled, never repeating the last word first).
 * 1-4 teams take turns, round score banks to the team, summary
 * lists every word got/passed. A saved mid-round game always
 * resumes PAUSED so the clock never runs while away.
 * Header-only, host-tested. */
#ifndef PICCO_HEADSUP_H
#define PICCO_HEADSUP_H

#include <stdint.h>
#include <string.h>

#define PICCO_HU_CATS 6
#define PICCO_HU_WORDS 30
#define PICCO_HU_TEAMS_MAX 4
#define PICCO_HU_HIST_MAX 64
#define PICCO_HU_SAVE_MAX 256

enum {
    PICCO_HU_IDLE = 0,
    PICCO_HU_PLAYING,
    PICCO_HU_PAUSED,
    PICCO_HU_DONE,          /* round summary */
};

static const char *const PICCO_HU_CAT_NAMES[PICCO_HU_CATS] = {
    "ANIMALS", "FOOD", "ACTIONS", "CANADA", "SCREEN", "MANGA",
};

static const char *const PICCO_HU_WORD_LIST[PICCO_HU_CATS]
                                            [PICCO_HU_WORDS] = {
    {   /* ANIMALS */
        "PENGUIN", "OCTOPUS", "KANGAROO", "ELEPHANT", "GIRAFFE",
        "HEDGEHOG", "FLAMINGO", "CROCODILE", "BUTTERFLY", "RACCOON",
        "POLAR BEAR", "SEA TURTLE", "HONEY BEE", "JELLYFISH",
        "CHAMELEON", "PORCUPINE", "ARMADILLO", "PLATYPUS", "SEAHORSE",
        "SNOW LEOPARD", "RED PANDA", "BABY GOAT", "WILD HORSE",
        "BARN OWL", "FIREFLY", "STARFISH", "WALRUS", "MOOSE",
        "BEAVER", "OTTER",
    },
    {   /* FOOD */
        "PANCAKES", "SPAGHETTI", "AVOCADO", "CROISSANT", "POPCORN",
        "STRAWBERRY", "CHEESEBURGER", "SUSHI ROLL", "ICE CREAM",
        "CHOCOLATE", "WATERMELON", "PINEAPPLE", "DUMPLINGS",
        "FRENCH FRIES", "HOT DOG", "CUPCAKE", "PRETZEL", "BURRITO",
        "BLUEBERRY", "MARSHMALLOW", "PEANUT BUTTER", "COTTON CANDY",
        "GINGERBREAD", "LEMONADE", "MUSHROOM", "CUCUMBER",
        "BACON", "WAFFLES", "NOODLES", "DONUT",
    },
    {   /* ACTIONS */
        "BRUSHING TEETH", "JUGGLING", "SNOWBOARDING", "FISHING",
        "TAKING A SELFIE", "RIDING A BIKE", "PLAYING PIANO",
        "WASHING DISHES", "FLYING A KITE", "SNOWMAN BUILDING",
        "DANCING BALLET", "LIFTING WEIGHTS", "WALKING A DOG",
        "PAINTING A WALL", "CAMPING", "SURFING", "SKATEBOARDING",
        "PLAYING TENNIS", "MAKING TEA", "READING A MAP",
        "PLANTING SEEDS", "ROWING A BOAT", "CLIMBING A TREE",
        "TYING SHOELACES", "BLOWING BUBBLES", "CATCHING A BALL",
        "SINGING KARAOKE", "DOING YOGA", "SHOVELING SNOW",
        "TAKING A NAP",
    },
    {   /* CANADA */
        "MAPLE SYRUP", "NIAGARA FALLS", "HOCKEY", "TOQUE",
        "TIM HORTONS", "VANCOUVER", "TORONTO", "MONTREAL",
        "ROCKY MOUNTAINS", "NORTHERN LIGHTS", "IGLOO", "CANOE",
        "POUTINE", "LOONIE", "TOONIE", "POLAR BEAR DIP",
        "WHISTLER", "BANFF", "OTTAWA", "HALIFAX", "WINNIPEG",
        "CALGARY STAMPEDE", "CN TOWER", "BUTTER TART",
        "NANAIMO BAR", "ICE FISHING", "DOG SLED", "LUMBERJACK",
        "MOUNTIE", "CANADA DAY",
    },
    {   /* SCREEN: generic movie/TV archetypes, no titles */
        "SUPERHERO", "DETECTIVE", "PIRATE CAPTAIN", "SPACE PILOT",
        "WIZARD", "VAMPIRE", "ROBOT", "COWBOY", "PRINCESS",
        "MAD SCIENTIST", "SECRET AGENT", "ZOMBIE", "MERMAID",
        "KNIGHT", "WITCH", "GHOST HUNTER", "TIME TRAVELER",
        "TALK SHOW HOST", "WEATHER REPORTER", "STUNT DRIVER",
        "TREASURE HUNTER", "DRAGON RIDER", "EVIL VILLAIN",
        "SIDEKICK", "MOVIE DIRECTOR", "POP STAR", "MAGICIAN",
        "EXPLORER", "CAPTAIN", "SIDE QUEST",
    },
    {   /* MANGA: generic tropes, no titles or characters */
        "MAGICAL GIRL", "GIANT ROBOT", "SCHOOL FESTIVAL",
        "TOURNAMENT ARC", "FINAL FORM", "POWER UP", "SENSEI",
        "RIVAL", "TRAINING MONTAGE", "BEACH EPISODE",
        "HOT SPRING", "CAT EARS", "MECHA PILOT", "SWORDSMAN",
        "NINJA", "SAMURAI", "SHRINE MAIDEN", "TRANSFER STUDENT",
        "STUDENT COUNCIL", "CLUB ROOM", "BENTO BOX", "RAMEN SHOP",
        "CORNER STORE", "CHERRY BLOSSOM", "FIREWORKS",
        "SUMMER FESTIVAL", "TRANSFORMATION", "SECRET TECHNIQUE",
        "CLIFFHANGER", "FILLER EPISODE",
    },
};

typedef struct {
    int8_t phase;                   /* PICCO_HU_* */
    int8_t cat;
    int8_t teams;                   /* 1..4 */
    int8_t team;                    /* whose turn */
    int16_t duration;               /* 30 / 60 / 90 */
    int16_t time_left;
    int16_t round_no;
    int16_t scores[PICCO_HU_TEAMS_MAX];
    int16_t got;                    /* this round */
    int16_t passed;
    int8_t current;                 /* word index, -1 none */
    int8_t deck[PICCO_HU_WORDS];    /* shuffled word indices */
    int8_t deck_pos;                /* next draw position */
    int8_t hist_n;
    int8_t hist_word[PICCO_HU_HIST_MAX];
    int8_t hist_got[PICCO_HU_HIST_MAX];
    int32_t rounds;                 /* lifetime stats */
    int32_t got_total;
    int32_t pass_total;
    int16_t best_round;
    uint32_t rng;
} picco_hu_t;

static const char *picco_hu_cat_name(int cat)
{
    if (cat < 0 || cat >= PICCO_HU_CATS) return NULL;
    return PICCO_HU_CAT_NAMES[cat];
}

static const char *picco_hu_word(int cat, int idx)
{
    if (cat < 0 || cat >= PICCO_HU_CATS) return NULL;
    if (idx < 0 || idx >= PICCO_HU_WORDS) return NULL;
    return PICCO_HU_WORD_LIST[cat][idx];
}

static const char *picco_hu_current_word(const picco_hu_t *g)
{
    if (g->phase != PICCO_HU_PLAYING && g->phase != PICCO_HU_PAUSED)
        return NULL;
    return picco_hu_word(g->cat, g->current);
}

static uint32_t picco_hu_rand(picco_hu_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

/* Fresh shuffle of the whole deck. avoid_first >= 0 keeps that
 * word from coming up first again after a reshuffle. */
static void picco_hu_shuffle(picco_hu_t *g, int avoid_first)
{
    for (int i = 0; i < PICCO_HU_WORDS; i++) g->deck[i] = (int8_t)i;
    for (int i = PICCO_HU_WORDS - 1; i > 0; i--) {
        int j = (int)(picco_hu_rand(g) % (uint32_t)(i + 1));
        int8_t t = g->deck[i];
        g->deck[i] = g->deck[j];
        g->deck[j] = t;
    }
    if (avoid_first >= 0 && g->deck[0] == avoid_first) {
        int8_t t = g->deck[0];
        g->deck[0] = g->deck[1];
        g->deck[1] = t;
    }
    g->deck_pos = 0;
}

static void picco_hu_init(picco_hu_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->phase = PICCO_HU_IDLE;
    g->cat = 0;
    g->teams = 2;
    g->duration = 60;
    g->round_no = 1;
    g->current = -1;
    g->rng = seed ? seed : 0x9E3779B9u;
    picco_hu_shuffle(g, -1);
}

static int picco_hu_set_category(picco_hu_t *g, int cat)
{
    if (cat < 0 || cat >= PICCO_HU_CATS) return 0;
    if (g->phase == PICCO_HU_PLAYING || g->phase == PICCO_HU_PAUSED)
        return 0;
    if (cat != g->cat) {
        g->cat = (int8_t)cat;
        picco_hu_shuffle(g, -1);
    }
    return 1;
}

static int picco_hu_set_teams(picco_hu_t *g, int teams)
{
    if (teams < 1 || teams > PICCO_HU_TEAMS_MAX) return 0;
    if (g->phase == PICCO_HU_PLAYING || g->phase == PICCO_HU_PAUSED)
        return 0;
    g->teams = (int8_t)teams;
    if (g->team >= teams) g->team = 0;
    return 1;
}

static int picco_hu_set_duration(picco_hu_t *g, int secs)
{
    if (secs != 30 && secs != 60 && secs != 90) return 0;
    if (g->phase == PICCO_HU_PLAYING || g->phase == PICCO_HU_PAUSED)
        return 0;
    g->duration = (int16_t)secs;
    return 1;
}

static void picco_hu_draw(picco_hu_t *g)
{
    if (g->deck_pos >= PICCO_HU_WORDS)
        picco_hu_shuffle(g, g->current);
    g->current = g->deck[g->deck_pos++];
}

static int picco_hu_start(picco_hu_t *g)
{
    if (g->phase == PICCO_HU_PLAYING || g->phase == PICCO_HU_PAUSED)
        return 0;
    g->phase = PICCO_HU_PLAYING;
    g->time_left = g->duration;
    g->got = 0;
    g->passed = 0;
    g->hist_n = 0;
    picco_hu_draw(g);
    return 1;
}

static int picco_hu_answer(picco_hu_t *g, int got_it)
{
    if (g->phase != PICCO_HU_PLAYING || g->time_left <= 0) return 0;
    if (g->hist_n < PICCO_HU_HIST_MAX) {
        g->hist_word[g->hist_n] = g->current;
        g->hist_got[g->hist_n] = (int8_t)(got_it ? 1 : 0);
        g->hist_n++;
    }
    if (got_it) g->got++;
    else g->passed++;
    picco_hu_draw(g);
    return 1;
}

static int picco_hu_got(picco_hu_t *g)  { return picco_hu_answer(g, 1); }
static int picco_hu_pass(picco_hu_t *g) { return picco_hu_answer(g, 0); }

static int picco_hu_pause(picco_hu_t *g)
{
    if (g->phase != PICCO_HU_PLAYING) return 0;
    g->phase = PICCO_HU_PAUSED;
    return 1;
}

static int picco_hu_resume(picco_hu_t *g)
{
    if (g->phase != PICCO_HU_PAUSED) return 0;
    g->phase = PICCO_HU_PLAYING;
    return 1;
}

/* Bank the round: score to the team, stats, turn passes on. */
static int picco_hu_finish(picco_hu_t *g)
{
    if (g->phase != PICCO_HU_PLAYING && g->phase != PICCO_HU_PAUSED)
        return 0;
    g->phase = PICCO_HU_DONE;
    g->time_left = 0;
    g->scores[g->team] = (int16_t)(g->scores[g->team] + g->got);
    g->rounds++;
    g->got_total += g->got;
    g->pass_total += g->passed;
    if (g->got > g->best_round) g->best_round = g->got;
    g->round_no++;
    g->team = (int8_t)((g->team + 1) % g->teams);
    g->current = -1;
    return 1;
}

/* Advance the clock; returns 1 only on the tick that ends it. */
static int picco_hu_tick(picco_hu_t *g, int secs)
{
    if (g->phase != PICCO_HU_PLAYING || secs <= 0) return 0;
    g->time_left = (int16_t)(g->time_left - secs);
    if (g->time_left > 0) return 0;
    return picco_hu_finish(g);
}

/* Summary back to the setup menu, scores kept. */
static int picco_hu_to_menu(picco_hu_t *g)
{
    if (g->phase != PICCO_HU_DONE) return 0;
    g->phase = PICCO_HU_IDLE;
    g->got = 0;
    g->passed = 0;
    g->hist_n = 0;
    return 1;
}

static void picco_hu_reset_match(picco_hu_t *g)
{
    for (int i = 0; i < PICCO_HU_TEAMS_MAX; i++) g->scores[i] = 0;
    g->team = 0;
    g->round_no = 1;
    g->phase = PICCO_HU_IDLE;
    g->got = 0;
    g->passed = 0;
    g->hist_n = 0;
    g->current = -1;
    g->time_left = 0;
}

/* Leading team, or -1 on a tie (including 0-0). */
static int picco_hu_winner(const picco_hu_t *g)
{
    int best = -1, best_score = -1, tied = 0;
    for (int i = 0; i < g->teams; i++) {
        if (g->scores[i] > best_score) {
            best = i;
            best_score = g->scores[i];
            tied = 0;
        } else if (g->scores[i] == best_score) {
            tied = 1;
        }
    }
    return tied ? -1 : best;
}

/* ── Save: versioned, checksummed, range/permutation checked ── */
static uint32_t picco_hu_fnv(const uint8_t *p, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static void picco_hu_put16(uint8_t *p, int v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static int picco_hu_get16(const uint8_t *p)
{
    return (int)(int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

#define PICCO_HU_SAVE_LEN 209

static int picco_hu_pack(const picco_hu_t *g, uint8_t *buf, int cap)
{
    if (cap < PICCO_HU_SAVE_LEN) return 0;
    uint8_t *p = buf;
    *p++ = 'H'; *p++ = 'U'; *p++ = 1; *p++ = 0;
    *p++ = (uint8_t)g->phase;
    *p++ = (uint8_t)g->cat;
    *p++ = (uint8_t)g->teams;
    *p++ = (uint8_t)g->team;
    picco_hu_put16(p, g->duration); p += 2;
    picco_hu_put16(p, g->time_left); p += 2;
    picco_hu_put16(p, g->round_no); p += 2;
    for (int i = 0; i < PICCO_HU_TEAMS_MAX; i++) {
        picco_hu_put16(p, g->scores[i]); p += 2;
    }
    picco_hu_put16(p, g->got); p += 2;
    picco_hu_put16(p, g->passed); p += 2;
    *p++ = (uint8_t)g->current;
    *p++ = (uint8_t)g->deck_pos;
    for (int i = 0; i < PICCO_HU_WORDS; i++) *p++ = (uint8_t)g->deck[i];
    *p++ = (uint8_t)g->hist_n;
    for (int i = 0; i < PICCO_HU_HIST_MAX; i++) {
        *p++ = (uint8_t)g->hist_word[i];
        *p++ = (uint8_t)g->hist_got[i];
    }
    picco_hu_put16(p, (int)(g->rounds & 0xFFFF)); p += 2;
    picco_hu_put16(p, (int)((g->rounds >> 16) & 0xFFFF)); p += 2;
    picco_hu_put16(p, (int)(g->got_total & 0xFFFF)); p += 2;
    picco_hu_put16(p, (int)((g->got_total >> 16) & 0xFFFF)); p += 2;
    picco_hu_put16(p, (int)(g->pass_total & 0xFFFF)); p += 2;
    picco_hu_put16(p, (int)((g->pass_total >> 16) & 0xFFFF)); p += 2;
    picco_hu_put16(p, g->best_round); p += 2;
    picco_hu_put16(p, (int)(g->rng & 0xFFFF)); p += 2;
    picco_hu_put16(p, (int)((g->rng >> 16) & 0xFFFF)); p += 2;
    uint32_t sum = picco_hu_fnv(buf, (int)(p - buf));
    *p++ = (uint8_t)(sum & 0xFF);
    *p++ = (uint8_t)((sum >> 8) & 0xFF);
    *p++ = (uint8_t)((sum >> 16) & 0xFF);
    *p++ = (uint8_t)((sum >> 24) & 0xFF);
    return (int)(p - buf);
}

static int picco_hu_unpack(picco_hu_t *g, const uint8_t *buf, int len)
{
    if (len != PICCO_HU_SAVE_LEN) return 0;
    picco_hu_t t;
    memset(&t, 0, sizeof(t));
    uint32_t sum = picco_hu_fnv(buf, len - 4);
    uint32_t stored = (uint32_t)buf[len - 4] |
                      ((uint32_t)buf[len - 3] << 8) |
                      ((uint32_t)buf[len - 2] << 16) |
                      ((uint32_t)buf[len - 1] << 24);
    if (sum != stored) return 0;
    if (buf[0] != 'H' || buf[1] != 'U' || buf[2] != 1) return 0;
    const uint8_t *p = buf + 4;
    t.phase = (int8_t)*p++;
    t.cat = (int8_t)*p++;
    t.teams = (int8_t)*p++;
    t.team = (int8_t)*p++;
    t.duration = (int16_t)picco_hu_get16(p); p += 2;
    t.time_left = (int16_t)picco_hu_get16(p); p += 2;
    t.round_no = (int16_t)picco_hu_get16(p); p += 2;
    for (int i = 0; i < PICCO_HU_TEAMS_MAX; i++) {
        t.scores[i] = (int16_t)picco_hu_get16(p); p += 2;
    }
    t.got = (int16_t)picco_hu_get16(p); p += 2;
    t.passed = (int16_t)picco_hu_get16(p); p += 2;
    t.current = (int8_t)*p++;
    t.deck_pos = (int8_t)*p++;
    for (int i = 0; i < PICCO_HU_WORDS; i++) t.deck[i] = (int8_t)*p++;
    t.hist_n = (int8_t)*p++;
    for (int i = 0; i < PICCO_HU_HIST_MAX; i++) {
        t.hist_word[i] = (int8_t)*p++;
        t.hist_got[i] = (int8_t)*p++;
    }
    t.rounds = (int32_t)((uint32_t)(uint16_t)picco_hu_get16(p) |
                  ((uint32_t)(uint16_t)picco_hu_get16(p + 2) << 16)); p += 4;
    t.got_total = (int32_t)((uint32_t)(uint16_t)picco_hu_get16(p) |
                  ((uint32_t)(uint16_t)picco_hu_get16(p + 2) << 16)); p += 4;
    t.pass_total = picco_hu_get16(p) |
                   (picco_hu_get16(p + 2) << 16); p += 4;
    t.best_round = (int16_t)picco_hu_get16(p); p += 2;
    t.rng = (uint32_t)(uint16_t)picco_hu_get16(p) |
            ((uint32_t)(uint16_t)picco_hu_get16(p + 2) << 16); p += 4;

    if (t.phase < PICCO_HU_IDLE || t.phase > PICCO_HU_DONE) return 0;
    if (t.cat < 0 || t.cat >= PICCO_HU_CATS) return 0;
    if (t.teams < 1 || t.teams > PICCO_HU_TEAMS_MAX) return 0;
    if (t.team < 0 || t.team >= t.teams) return 0;
    if (t.duration != 30 && t.duration != 60 && t.duration != 90)
        return 0;
    if (t.time_left < 0 || t.time_left > t.duration) return 0;
    if (t.round_no < 1 || t.got < 0 || t.passed < 0) return 0;
    if (t.current < -1 || t.current >= PICCO_HU_WORDS) return 0;
    if (t.deck_pos < 0 || t.deck_pos > PICCO_HU_WORDS) return 0;
    if (t.hist_n < 0 || t.hist_n > PICCO_HU_HIST_MAX) return 0;
    int seen[PICCO_HU_WORDS] = {0};
    for (int i = 0; i < PICCO_HU_WORDS; i++) {
        if (t.deck[i] < 0 || t.deck[i] >= PICCO_HU_WORDS) return 0;
        if (seen[t.deck[i]]) return 0;   /* deck is a permutation */
        seen[t.deck[i]] = 1;
    }
    for (int i = 0; i < t.hist_n; i++) {
        if (t.hist_word[i] < 0 || t.hist_word[i] >= PICCO_HU_WORDS)
            return 0;
        if (t.hist_got[i] != 0 && t.hist_got[i] != 1) return 0;
    }
    if (t.rounds < 0 || t.got_total < 0 || t.pass_total < 0 ||
        t.best_round < 0)
        return 0;
    /* A live round never resumes live: clock starts on RESUME. */
    if (t.phase == PICCO_HU_PLAYING) t.phase = PICCO_HU_PAUSED;
    *g = t;
    return 1;
}

#endif /* PICCO_HEADSUP_H */
