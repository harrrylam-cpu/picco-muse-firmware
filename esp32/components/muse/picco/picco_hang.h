/* Hangman: rescue dash, pure logic, no platform deps. Categories
 * of common words embedded compact; daily (date-seeded) + endless.
 * Wrong guesses build the gallows in PICCO_HM_MAX_WRONG stages;
 * a hint reveals a letter for one stage. Host-tested in
 * tests/test_picco_hang.c. */
#ifndef PICCO_HANG_H
#define PICCO_HANG_H

#include <stdint.h>
#include <string.h>

#define PICCO_HM_DAILY   0
#define PICCO_HM_ENDLESS 1

#define PICCO_HM_PLAYING 0
#define PICCO_HM_WON     1
#define PICCO_HM_LOST    2

/* picco_hm_guess results */
#define PICCO_HM_HIT     0
#define PICCO_HM_MISS    1
#define PICCO_HM_WIN     2
#define PICCO_HM_LOSE    3
#define PICCO_HM_REPEAT  4   /* already guessed: no penalty */
#define PICCO_HM_OVER    5
#define PICCO_HM_INVALID 6

#define PICCO_HM_MAX_WRONG 7
#define PICCO_HM_MAXLEN    12
#define PICCO_HM_CATS      5
#define PICCO_HM_SAVE_MAX  128

static const char *const PICCO_HM_CAT_NAMES[PICCO_HM_CATS] = {
    "ANIMALS", "FOOD", "CANADA", "PLACES", "MANGA",
};

static const char *const PICCO_HM_WORDS_0[] = {   /* animals */
    "ELEPHANT", "GIRAFFE", "PENGUIN", "OCTOPUS", "DOLPHIN",
    "KANGAROO", "CHEETAH", "GORILLA", "RACCOON", "SQUIRREL",
    "HEDGEHOG", "FLAMINGO", "CROCODILE", "BUTTERFLY", "JELLYFISH",
    "SEAHORSE", "PLATYPUS", "ARMADILLO", "CHAMELEON", "PORCUPINE",
    "ALLIGATOR", "RHINOCEROS", "HIPPOPOTAMUS", "OSTRICH", "WALRUS",
    "BEAVER", "MOOSE", "OTTER", "LYNX", "BISON",
};
static const char *const PICCO_HM_WORDS_1[] = {   /* food */
    "PANCAKE", "BURGER", "PIZZA", "SUSHI", "RAMEN",
    "BURRITO", "WAFFLE", "MUFFIN", "COOKIE", "BROWNIE",
    "POPCORN", "PRETZEL", "SANDWICH", "SPAGHETTI", "MEATBALL",
    "DUMPLING", "CROISSANT", "AVOCADO", "BROCCOLI", "CUCUMBER",
    "PINEAPPLE", "STRAWBERRY", "BLUEBERRY", "CHOCOLATE", "VANILLA",
    "CINNAMON", "POUTINE", "NOODLES", "CHEESE", "BACON",
};
static const char *const PICCO_HM_WORDS_2[] = {   /* Canada */
    "TORONTO", "VANCOUVER", "MONTREAL", "CALGARY", "OTTAWA",
    "WINNIPEG", "HALIFAX", "YUKON", "NUNAVUT", "MAPLE",
    "HOCKEY", "CANOE", "IGLOO", "TUNDRA", "PRAIRIE",
    "ROCKIES", "NIAGARA", "QUEBEC", "ALBERTA", "MANITOBA",
    "SASKATCHEWAN", "RICHMOND", "KELOWNA", "VICTORIA", "EDMONTON",
    "REGINA", "FREDERICTON", "WHITEHORSE", "YELLOWKNIFE", "CHURCHILL",
};
static const char *const PICCO_HM_WORDS_3[] = {   /* places */
    "PARIS", "LONDON", "TOKYO", "SYDNEY", "BERLIN",
    "MADRID", "ROME", "CAIRO", "SEOUL", "BANGKOK",
    "ISTANBUL", "REYKJAVIK", "AMSTERDAM", "BARCELONA", "SINGAPORE",
    "HONOLULU", "ANCHORAGE", "FAIRBANKS", "BANFF", "JASPER",
    "TOFINO", "OSAKA", "KYOTO", "TAIPEI", "HANOI",
    "MANILA", "JAKARTA", "LISBON", "DUBLIN", "PRAGUE",
};
static const char *const PICCO_HM_WORDS_4[] = {   /* manga (generic) */
    "NINJA", "SAMURAI", "SENSEI", "KATANA", "SHONEN",
    "SHOJO", "MECHA", "KAWAII", "OTAKU", "MANGAKA",
    "CHAPTER", "VOLUME", "PANEL", "HERO", "VILLAIN",
    "QUEST", "DRAGON", "PIRATE", "ROBOT", "MAGIC",
    "SCHOOL", "FESTIVAL", "COSPLAY", "ANIME", "STUDIO",
    "INKING", "SCREENTONE", "SPEECH", "BUBBLE", "CLIFFHANGER",
};

static const char *const *const PICCO_HM_TABLE[PICCO_HM_CATS] = {
    PICCO_HM_WORDS_0, PICCO_HM_WORDS_1, PICCO_HM_WORDS_2,
    PICCO_HM_WORDS_3, PICCO_HM_WORDS_4,
};
static const int PICCO_HM_COUNTS[PICCO_HM_CATS] = {30, 30, 30, 30, 30};

static inline int picco_hm_cat_count(int cat)
{
    return (cat >= 0 && cat < PICCO_HM_CATS) ? PICCO_HM_COUNTS[cat] : 0;
}
static inline const char *picco_hm_cat_name(int cat)
{
    return (cat >= 0 && cat < PICCO_HM_CATS)
               ? PICCO_HM_CAT_NAMES[cat] : "?";
}
static inline const char *picco_hm_word(int cat, int idx)
{
    if (cat < 0 || cat >= PICCO_HM_CATS || idx < 0 ||
        idx >= PICCO_HM_COUNTS[cat])
        return "";
    return PICCO_HM_TABLE[cat][idx];
}

typedef struct {
    int32_t played, wins, streak, best_streak;
    int32_t last_counted_day; /* daily stats counted once per day */
    int32_t last_win_day;
} picco_hm_stats_t;

typedef struct {
    int8_t  mode;             /* PICCO_HM_DAILY / ENDLESS */
    int8_t  status;           /* PLAYING / WON / LOST */
    int8_t  cat;              /* category index */
    int8_t  wrong;            /* gallows stages built (misses+hints) */
    int8_t  hints;
    int32_t day;              /* days since epoch (daily) */
    uint32_t guessed;         /* bit per letter A-Z */
    char    word[PICCO_HM_MAXLEN + 1];
    picco_hm_stats_t stats;
} picco_hm_t;

static inline uint32_t picco_hm_hash(uint32_t h)
{
    h ^= h >> 13;
    h *= 2246822519u;
    h ^= h >> 16;
    return h;
}

/* Start a game with an explicit word (tests; new() picks listed). */
static inline void picco_hm_new_word(picco_hm_t *g, int mode,
                                     int32_t day, int cat,
                                     const char *word)
{
    picco_hm_stats_t stats = g->stats;
    memset(g, 0, sizeof(*g));
    g->stats = stats;
    g->mode = (int8_t)mode;
    g->day = day;
    g->cat = (int8_t)((cat >= 0 && cat < PICCO_HM_CATS) ? cat : 0);
    size_t n = strlen(word);
    if (n > PICCO_HM_MAXLEN) n = PICCO_HM_MAXLEN;
    memcpy(g->word, word, n);
    g->word[n] = 0;
}

static inline void picco_hm_new(picco_hm_t *g, int mode, int32_t day,
                                uint32_t seed)
{
    uint32_t h = (mode == PICCO_HM_DAILY)
                     ? picco_hm_hash((uint32_t)day * 2654435761u)
                     : picco_hm_hash(seed * 2654435761u + 1013904223u);
    int cat = (int)(h % PICCO_HM_CATS);
    int idx = (int)((h / PICCO_HM_CATS) %
                    (uint32_t)PICCO_HM_COUNTS[cat]);
    picco_hm_new_word(g, mode, day, cat, PICCO_HM_TABLE[cat][idx]);
}

static inline int picco_hm_revealed(const picco_hm_t *g)
{
    int n = 0;
    for (const char *p = g->word; *p; p++)
        if (g->guessed & (1u << (*p - 'A'))) n++;
    return n;
}

/* Keyboard state: 2 in word, 0 guessed miss, -1 unused. */
static inline int picco_hm_key_state(const picco_hm_t *g, char c)
{
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'Z') return -1;
    if (!(g->guessed & (1u << (c - 'A')))) return -1;
    return strchr(g->word, c) ? 2 : 0;
}

static inline void picco_hm_finish(picco_hm_t *g, int won)
{
    g->status = (int8_t)(won ? PICCO_HM_WON : PICCO_HM_LOST);
    if (g->mode == PICCO_HM_DAILY &&
        g->stats.last_counted_day == g->day)
        return;                       /* daily counted once */
    if (g->mode == PICCO_HM_DAILY)
        g->stats.last_counted_day = g->day;
    g->stats.played++;
    if (won) {
        g->stats.wins++;
        g->stats.streak =
            (g->mode == PICCO_HM_DAILY &&
             g->stats.last_win_day != g->day - 1 &&
             g->stats.last_win_day != 0)
                ? 1 : g->stats.streak + 1;
        if (g->mode == PICCO_HM_DAILY)
            g->stats.last_win_day = g->day;
        if (g->stats.streak > g->stats.best_streak)
            g->stats.best_streak = g->stats.streak;
    } else {
        g->stats.streak = 0;
    }
}

static inline int picco_hm_guess(picco_hm_t *g, char c)
{
    if (g->status != PICCO_HM_PLAYING) return PICCO_HM_OVER;
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'Z') return PICCO_HM_INVALID;
    if (g->guessed & (1u << (c - 'A'))) return PICCO_HM_REPEAT;
    g->guessed |= 1u << (c - 'A');
    if (strchr(g->word, c)) {
        if (picco_hm_revealed(g) == (int)strlen(g->word)) {
            picco_hm_finish(g, 1);
            return PICCO_HM_WIN;
        }
        return PICCO_HM_HIT;
    }
    if (++g->wrong >= PICCO_HM_MAX_WRONG) {
        picco_hm_finish(g, 0);
        return PICCO_HM_LOSE;
    }
    return PICCO_HM_MISS;
}

/* Reveal the first unrevealed letter for one gallows stage.
 * Refused (0) when it would use the last stage: a hint must
 * never be what dooms dash. May complete the word = win. */
static inline char picco_hm_hint(picco_hm_t *g)
{
    if (g->status != PICCO_HM_PLAYING) return 0;
    if (g->wrong >= PICCO_HM_MAX_WRONG - 1) return 0;
    for (const char *p = g->word; *p; p++) {
        if (!(g->guessed & (1u << (*p - 'A')))) {
            g->guessed |= 1u << (*p - 'A');
            g->hints++;
            g->wrong++;
            if (picco_hm_revealed(g) == (int)strlen(g->word))
                picco_hm_finish(g, 1);
            return *p;
        }
    }
    return 0;
}

/* ── Save blob: magic + fields + FNV checksum ─────────────────────── */
static inline int picco_hm_pack(const picco_hm_t *g, uint8_t *out,
                                int cap)
{
    int len = 4 + 5 + 4 + 4 + (PICCO_HM_MAXLEN + 1) + 24 + 4;
    if (cap < len) return -1;
    uint8_t *p = out;
    memcpy(p, "HM01", 4); p += 4;
    *p++ = (uint8_t)g->mode; *p++ = (uint8_t)g->status;
    *p++ = (uint8_t)g->cat; *p++ = (uint8_t)g->wrong;
    *p++ = (uint8_t)g->hints;
    memcpy(p, &g->day, 4); p += 4;
    memcpy(p, &g->guessed, 4); p += 4;
    memcpy(p, g->word, PICCO_HM_MAXLEN + 1);
    p += PICCO_HM_MAXLEN + 1;
    memcpy(p, &g->stats, 24); p += 24;
    uint32_t h = 2166136261u;
    for (uint8_t *q = out; q < p; q++) { h ^= *q; h *= 16777619u; }
    memcpy(p, &h, 4); p += 4;
    return (int)(p - out);
}

static inline int picco_hm_unpack(picco_hm_t *g, const uint8_t *in,
                                  int len)
{
    int want = 4 + 5 + 4 + 4 + (PICCO_HM_MAXLEN + 1) + 24 + 4;
    if (len != want || memcmp(in, "HM01", 4) != 0) return 0;
    uint32_t h = 2166136261u, stored;
    for (int i = 0; i < len - 4; i++) { h ^= in[i]; h *= 16777619u; }
    memcpy(&stored, in + len - 4, 4);
    if (h != stored) return 0;
    picco_hm_t t;
    memset(&t, 0, sizeof(t));
    const uint8_t *p = in + 4;
    t.mode = (int8_t)*p++; t.status = (int8_t)*p++;
    t.cat = (int8_t)*p++; t.wrong = (int8_t)*p++;
    t.hints = (int8_t)*p++;
    memcpy(&t.day, p, 4); p += 4;
    memcpy(&t.guessed, p, 4); p += 4;
    memcpy(t.word, p, PICCO_HM_MAXLEN + 1);
    p += PICCO_HM_MAXLEN + 1;
    memcpy(&t.stats, p, 24);
    int wlen = (int)strlen(t.word);
    if ((t.mode != PICCO_HM_DAILY && t.mode != PICCO_HM_ENDLESS) ||
        t.status < 0 || t.status > 2 ||
        t.cat < 0 || t.cat >= PICCO_HM_CATS ||
        t.wrong < 0 || t.wrong > PICCO_HM_MAX_WRONG ||
        t.hints < 0 || t.hints > PICCO_HM_MAX_WRONG ||
        wlen < 1 || wlen > PICCO_HM_MAXLEN ||
        (t.guessed >> 26) != 0)
        return 0;
    for (int i = 0; i < wlen; i++)
        if (t.word[i] < 'A' || t.word[i] > 'Z') return 0;
    /* wrong must equal missed letters + hints: no forged stages. */
    int misses = 0;
    for (int i = 0; i < 26; i++)
        if ((t.guessed & (1u << i)) && !strchr(t.word, 'A' + i))
            misses++;
    if (misses + t.hints != t.wrong) return 0;
    if (t.status == PICCO_HM_WON &&
        picco_hm_revealed(&t) != wlen) return 0;
    if (t.status == PICCO_HM_LOST &&
        t.wrong != PICCO_HM_MAX_WRONG) return 0;
    if (t.status == PICCO_HM_PLAYING &&
        (t.wrong >= PICCO_HM_MAX_WRONG ||
         picco_hm_revealed(&t) == wlen)) return 0;
    *g = t;
    return 1;
}

#endif
