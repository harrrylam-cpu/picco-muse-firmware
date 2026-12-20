/* BOOX Picco — Cantonese lesson logic. See picco_cantonese.h. */
#include "picco_cantonese.h"

#include <string.h>

struct can_def {
    const char *en;
    const char *jp;      /* Jyutping with tone numbers */
    const char *chars;   /* traditional characters, UTF-8 */
    uint8_t cat;
};

/* Useful spoken Cantonese first (Vancouver dim sum / Richmond
 * shopping / family), not textbook Mandarin in disguise: 唔該 for
 * thanks-for-help vs 多謝 for a gift, 埋單 for the bill, 細佬/妹妹
 * for younger siblings. Jyutping is LSHK standard. */
static const struct can_def ITEMS[] = {
    /* Greetings */
    { "hello",                  "nei5 hou2",       "你好",     PICCO_CAN_CAT_GREETINGS },
    { "good morning",           "zou2 san4",       "早晨",     PICCO_CAN_CAT_GREETINGS },
    { "thank you (for help)",   "m4 goi1",         "唔該",     PICCO_CAN_CAT_GREETINGS },
    { "thank you (for a gift)", "do1 ze6",         "多謝",     PICCO_CAN_CAT_GREETINGS },
    { "sorry",                  "deoi3 m4 zyu6",   "對唔住",   PICCO_CAN_CAT_GREETINGS },
    { "goodbye",                "zoi3 gin3",       "再見",     PICCO_CAN_CAT_GREETINGS },
    { "yes (it is)",            "hai6",            "係",       PICCO_CAN_CAT_GREETINGS },
    { "no (it isn't)",          "m4 hai6",         "唔係",     PICCO_CAN_CAT_GREETINGS },
    /* Food */
    { "to eat",                 "sik6",            "食",       PICCO_CAN_CAT_FOOD },
    { "to drink",               "jam2",            "飲",       PICCO_CAN_CAT_FOOD },
    { "rice / a meal",          "faan6",           "飯",       PICCO_CAN_CAT_FOOD },
    { "tea",                    "caa4",            "茶",       PICCO_CAN_CAT_FOOD },
    { "water",                  "seoi2",           "水",       PICCO_CAN_CAT_FOOD },
    { "dim sum",                "dim2 sam1",       "點心",     PICCO_CAN_CAT_FOOD },
    { "delicious",              "hou2 sik6",       "好食",     PICCO_CAN_CAT_FOOD },
    { "the bill, please",       "maai4 daan1",     "埋單",     PICCO_CAN_CAT_FOOD },
    /* Numbers */
    { "one",                    "jat1",            "一",       PICCO_CAN_CAT_NUMBERS },
    { "two",                    "ji6",             "二",       PICCO_CAN_CAT_NUMBERS },
    { "three",                  "saam1",           "三",       PICCO_CAN_CAT_NUMBERS },
    { "four",                   "sei3",            "四",       PICCO_CAN_CAT_NUMBERS },
    { "five",                   "ng5",             "五",       PICCO_CAN_CAT_NUMBERS },
    { "six",                    "luk6",            "六",       PICCO_CAN_CAT_NUMBERS },
    { "seven",                  "cat1",            "七",       PICCO_CAN_CAT_NUMBERS },
    { "eight",                  "baat3",           "八",       PICCO_CAN_CAT_NUMBERS },
    { "nine",                   "gau2",            "九",       PICCO_CAN_CAT_NUMBERS },
    { "ten",                    "sap6",            "十",       PICCO_CAN_CAT_NUMBERS },
    /* Family */
    { "mother",                 "maa4 maa1",       "媽媽",     PICCO_CAN_CAT_FAMILY },
    { "father",                 "baa4 baa1",       "爸爸",     PICCO_CAN_CAT_FAMILY },
    { "older brother",          "go4 go1",         "哥哥",     PICCO_CAN_CAT_FAMILY },
    { "older sister",           "ze4 ze1",         "姐姐",     PICCO_CAN_CAT_FAMILY },
    { "younger brother",        "sai3 lou2",       "細佬",     PICCO_CAN_CAT_FAMILY },
    { "younger sister",         "mui4 mui2",       "妹妹",     PICCO_CAN_CAT_FAMILY },
    { "friend",                 "pang4 jau5",      "朋友",     PICCO_CAN_CAT_FAMILY },
    { "family",                 "gaa1 jan4",       "家人",     PICCO_CAN_CAT_FAMILY },
    /* Directions */
    { "left side",              "zo2 bin1",        "左邊",     PICCO_CAN_CAT_DIRECTIONS },
    { "right side",             "jau6 bin1",       "右邊",     PICCO_CAN_CAT_DIRECTIONS },
    { "straight ahead",         "zik6 hang4",      "直行",     PICCO_CAN_CAT_DIRECTIONS },
    { "here",                   "ni1 dou6",        "呢度",     PICCO_CAN_CAT_DIRECTIONS },
    { "there",                  "go2 dou6",        "嗰度",     PICCO_CAN_CAT_DIRECTIONS },
    { "where?",                 "bin1 dou6",       "邊度",     PICCO_CAN_CAT_DIRECTIONS },
    { "near",                   "kan5",            "近",       PICCO_CAN_CAT_DIRECTIONS },
    { "far",                    "jyun5",           "遠",       PICCO_CAN_CAT_DIRECTIONS },
    /* Shopping */
    { "how much?",              "gei2 cin2",       "幾錢",     PICCO_CAN_CAT_SHOPPING },
    { "expensive",              "gwai3",           "貴",       PICCO_CAN_CAT_SHOPPING },
    { "cheap",                  "peng4",           "平",       PICCO_CAN_CAT_SHOPPING },
    { "to buy",                 "maai5",           "買",       PICCO_CAN_CAT_SHOPPING },
    { "I want it",              "ngo5 jiu3",       "我要",     PICCO_CAN_CAT_SHOPPING },
    { "money",                  "cin2",            "錢",       PICCO_CAN_CAT_SHOPPING },
    { "big",                    "daai6",           "大",       PICCO_CAN_CAT_SHOPPING },
    { "small",                  "sai3",            "細",       PICCO_CAN_CAT_SHOPPING },
};
#define ITEM_COUNT ((int)(sizeof(ITEMS) / sizeof(ITEMS[0])))

static const char *const CAT_NAMES[PICCO_CAN_CATS] = {
    "Greetings", "Food", "Numbers", "Family", "Directions", "Shopping",
};

/* The classic six tones on one syllable. */
struct tone_def { const char *jp, *chars, *meaning, *shape; };
static const struct tone_def TONES[6] = {
    { "si1", "詩", "poem",    "high and flat" },
    { "si2", "史", "history", "rising, like a question" },
    { "si3", "試", "to try",  "mid and flat" },
    { "si4", "時", "time",    "low and falling" },
    { "si5", "市", "market",  "low, rising a little" },
    { "si6", "事", "matter",  "low and flat" },
};

static uint32_t rng_next(picco_cantonese_t *s)
{
    uint32_t v = s->rng ? s->rng : 0x9E3779B9u;  /* 0 sticks xorshift */
    v ^= v << 13;
    v ^= v >> 17;
    v ^= v << 5;
    s->rng = v;
    return v;
}

static int rng_below(picco_cantonese_t *s, int n)
{
    return n > 0 ? (int)(rng_next(s) % (uint32_t)n) : 0;
}

static int clamp_item(int item)
{
    return item >= 0 && item < ITEM_COUNT ? item : 0;
}

int picco_cantonese_count(void) { return ITEM_COUNT; }
const char *picco_cantonese_english(int item) { return ITEMS[clamp_item(item)].en; }
const char *picco_cantonese_jyutping(int item) { return ITEMS[clamp_item(item)].jp; }
const char *picco_cantonese_chars(int item) { return ITEMS[clamp_item(item)].chars; }
int picco_cantonese_category(int item) { return ITEMS[clamp_item(item)].cat; }

const char *picco_cantonese_category_name(int cat)
{
    return cat >= 0 && cat < PICCO_CAN_CATS ? CAT_NAMES[cat] : "";
}

int picco_cantonese_first_tone(int item)
{
    const char *jp = ITEMS[clamp_item(item)].jp;
    for (const char *p = jp; *p && *p != ' '; p++)
        if (*p >= '1' && *p <= '6') return *p - '0';
    return 0;
}

static const struct tone_def *tone_row(int tone)
{
    return &TONES[tone >= 1 && tone <= 6 ? tone - 1 : 0];
}
const char *picco_cantonese_tone_example(int tone)
{ return tone_row(tone)->jp; }
const char *picco_cantonese_tone_chars(int tone)
{ return tone_row(tone)->chars; }
const char *picco_cantonese_tone_meaning(int tone)
{ return tone_row(tone)->meaning; }
const char *picco_cantonese_tone_shape(int tone)
{ return tone_row(tone)->shape; }

/* Deal the choices for the current quiz card: the answer plus
 * distinct distractors, same category preferred (they are the
 * confusable ones), shuffled. Tone cards choose tone numbers. */
static void deal_choices(picco_cantonese_t *s)
{
    s->item = clamp_item(s->item);
    s->chosen_pos = -1;
    if (s->kind == PICCO_CAN_QUIZ_TONE) {
        int ans = picco_cantonese_first_tone(s->item);
        int pool[5], n = 0;
        for (int t = 1; t <= 6; t++)
            if (t != ans) pool[n++] = t;
        s->choices[0] = ans;
        for (int i = 1; i < PICCO_CAN_CHOICES; i++) {
            int k = rng_below(s, n);
            s->choices[i] = pool[k];
            pool[k] = pool[--n];
        }
    } else {
        int cat = ITEMS[s->item].cat;
        s->choices[0] = s->item;
        int filled = 1;
        /* Two passes: same category first, then anywhere. A
         * distractor must differ in the shown string too, or two
         * buttons could both look right. */
        for (int pass = 0; pass < 2 && filled < PICCO_CAN_CHOICES; pass++) {
            int tries = 0;
            while (filled < PICCO_CAN_CHOICES && tries++ < 200) {
                int c = rng_below(s, ITEM_COUNT);
                if (pass == 0 && ITEMS[c].cat != cat) continue;
                bool dup = false;
                for (int i = 0; i < filled; i++) {
                    if (s->choices[i] == c) dup = true;
                    const char *a = s->kind == PICCO_CAN_QUIZ_EN2JP
                                        ? ITEMS[s->choices[i]].jp
                                        : ITEMS[s->choices[i]].en;
                    const char *b = s->kind == PICCO_CAN_QUIZ_EN2JP
                                        ? ITEMS[c].jp : ITEMS[c].en;
                    if (strcmp(a, b) == 0) dup = true;
                }
                if (!dup) s->choices[filled++] = c;
            }
        }
        while (filled < PICCO_CAN_CHOICES)  /* unreachable with 50 items */
            s->choices[filled] = s->choices[filled - 1], filled++;
    }
    /* Shuffle, tracking where the answer lands. */
    s->answer_pos = 0;
    for (int i = PICCO_CAN_CHOICES - 1; i > 0; i--) {
        int k = rng_below(s, i + 1);
        int tmp = s->choices[i];
        s->choices[i] = s->choices[k];
        s->choices[k] = tmp;
        if (s->answer_pos == i) s->answer_pos = k;
        else if (s->answer_pos == k) s->answer_pos = i;
    }
}

static void show_card(picco_cantonese_t *s)
{
    if (s->queue_len < 0) s->queue_len = 0;
    if (s->queue_len > PICCO_CAN_QUEUE_MAX)
        s->queue_len = PICCO_CAN_QUEUE_MAX;
    if (s->queue_pos < 0) s->queue_pos = 0;
    if (s->queue_pos >= s->queue_len) {
        s->phase = PICCO_CAN_PHASE_DONE;
        return;
    }
    s->item = clamp_item(s->queue_item[s->queue_pos]);
    s->kind = s->queue_kind[s->queue_pos];
    if (s->kind < PICCO_CAN_LEARN || s->kind > PICCO_CAN_QUIZ_TONE)
        s->kind = PICCO_CAN_QUIZ_EN2JP;   /* corrupt kind: ask plainly */
    if (s->xp < 0) s->xp = 0;
    if (s->xp > 100000) s->xp = 100000;
    if (s->mastered < 0) s->mastered = 0;
    if (s->mastered > PICCO_CAN_LESSON_ITEMS)
        s->mastered = PICCO_CAN_LESSON_ITEMS;
    /* Defensive: a tone card needs a tone digit (deal_choices'
     * pool[5] assumes ans in 1..6); fall back to EN->JP. */
    if (s->kind == PICCO_CAN_QUIZ_TONE &&
        picco_cantonese_first_tone(s->item) == 0)
        s->kind = PICCO_CAN_QUIZ_EN2JP;
    s->phase = PICCO_CAN_PHASE_CARD;
    s->chosen_pos = -1;
    s->last_correct = false;
    s->last_xp = 0;
    if (s->kind != PICCO_CAN_LEARN) deal_choices(s);
}

void picco_cantonese_init(picco_cantonese_t *s, uint32_t seed, int start)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->rng = seed ? seed : 0x9E3779B9u;
    if (start < 0 || start >= ITEM_COUNT) start = 0;
    for (int i = 0; i < PICCO_CAN_LESSON_ITEMS; i++)
        s->items[i] = (start + i) % ITEM_COUNT;
    int q = 0;
    for (int i = 0; i < PICCO_CAN_LESSON_ITEMS; i++) {
        s->queue_item[q] = s->items[i];
        s->queue_kind[q++] = PICCO_CAN_LEARN;
    }
    /* Quiz in a shuffled order, kinds rotating so every lesson
     * asks all three ways. */
    int order[PICCO_CAN_LESSON_ITEMS];
    for (int i = 0; i < PICCO_CAN_LESSON_ITEMS; i++) order[i] = i;
    for (int i = PICCO_CAN_LESSON_ITEMS - 1; i > 0; i--) {
        int k = rng_below(s, i + 1);
        int tmp = order[i]; order[i] = order[k]; order[k] = tmp;
    }
    static const int KINDS[3] = {
        PICCO_CAN_QUIZ_EN2JP, PICCO_CAN_QUIZ_JP2EN, PICCO_CAN_QUIZ_TONE,
    };
    for (int i = 0; i < PICCO_CAN_LESSON_ITEMS; i++) {
        s->queue_item[q] = s->items[order[i]];
        s->queue_kind[q++] = KINDS[i % 3];
    }
    s->queue_len = q;
    s->queue_pos = 0;
    show_card(s);
}

int picco_cantonese_next_start(const picco_cantonese_t *s)
{
    if (!s) return 0;
    return (clamp_item(s->items[0]) + PICCO_CAN_LESSON_ITEMS) %
           ITEM_COUNT;
}

int picco_cantonese_next(picco_cantonese_t *s)
{
    if (!s) return PICCO_CAN_PHASE_DONE;
    if (s->phase < PICCO_CAN_PHASE_CARD ||
        s->phase > PICCO_CAN_PHASE_DONE) {
        s->phase = PICCO_CAN_PHASE_DONE;   /* corrupt phase: end cleanly */
        return s->phase;
    }
    if (s->phase == PICCO_CAN_PHASE_DONE) return s->phase;
    if (s->queue_len < 0) s->queue_len = 0;
    if (s->queue_len > PICCO_CAN_QUEUE_MAX)
        s->queue_len = PICCO_CAN_QUEUE_MAX;
    if (s->queue_pos < 0) s->queue_pos = 0;
    if (s->queue_pos >= s->queue_len) {
        s->phase = PICCO_CAN_PHASE_DONE;
        return s->phase;
    }
    if (s->phase == PICCO_CAN_PHASE_CARD && s->kind != PICCO_CAN_LEARN)
        return s->phase;   /* answer first */
    if (s->phase == PICCO_CAN_PHASE_CARD) {   /* a learn card finished */
        s->xp += PICCO_CAN_XP_LEARN;
        s->last_xp = PICCO_CAN_XP_LEARN;
    }
    s->queue_pos++;
    if (s->queue_pos >= s->queue_len) {
        s->phase = PICCO_CAN_PHASE_DONE;
        return s->phase;
    }
    show_card(s);
    return s->phase;
}

int picco_cantonese_answer(picco_cantonese_t *s, int pos)
{
    if (!s || s->phase != PICCO_CAN_PHASE_CARD || s->kind == PICCO_CAN_LEARN ||
        pos < 0 || pos >= PICCO_CAN_CHOICES)
        return PICCO_CAN_IGNORED;
    s->chosen_pos = pos;
    s->phase = PICCO_CAN_PHASE_FEEDBACK;
    if (s->xp < 0) s->xp = 0;
    if (s->xp > 100000) s->xp = 100000;
    if (s->mastered < 0) s->mastered = 0;
    if (s->mastered > PICCO_CAN_LESSON_ITEMS)
        s->mastered = PICCO_CAN_LESSON_ITEMS;
    int slot = -1;
    for (int i = 0; i < PICCO_CAN_LESSON_ITEMS; i++)
        if (s->items[i] == s->item) slot = i;
    if (slot >= 0) {
        if (s->missed[slot] < 0) s->missed[slot] = 0;
        if (s->missed[slot] > PICCO_CAN_MAX_REQUEUE)
            s->missed[slot] = PICCO_CAN_MAX_REQUEUE;
    }
    if (pos == s->answer_pos) {
        s->last_correct = true;
        s->last_xp = slot >= 0 && s->missed[slot] ? PICCO_CAN_XP_RETRY
                                                  : PICCO_CAN_XP_CORRECT;
        s->xp += s->last_xp;
        if (s->mastered < PICCO_CAN_LESSON_ITEMS) s->mastered++;
        return PICCO_CAN_CORRECT;
    }
    s->last_correct = false;
    s->last_xp = 0;
    /* Spaced repetition: the missed item comes back at the end of
     * the session, asked a different way, capped so the lesson
     * always ends. Past the cap it counts as seen, not mastered. */
    if (slot >= 0 && s->missed[slot] < PICCO_CAN_MAX_REQUEUE &&
        s->queue_len >= 0 && s->queue_len < PICCO_CAN_QUEUE_MAX) {
        s->missed[slot]++;
        s->queue_item[s->queue_len] = s->item;
        s->queue_kind[s->queue_len] =
            s->kind == PICCO_CAN_QUIZ_TONE ? PICCO_CAN_QUIZ_EN2JP
            : s->kind == PICCO_CAN_QUIZ_EN2JP ? PICCO_CAN_QUIZ_JP2EN
                                              : PICCO_CAN_QUIZ_EN2JP;
        s->queue_len++;
    } else if (s->mastered < PICCO_CAN_LESSON_ITEMS) {
        s->mastered++;   /* moved on; progress bar still completes */
    }
    return PICCO_CAN_WRONG;
}

int picco_cantonese_progress_done(const picco_cantonese_t *s)
{
    if (!s || s->queue_pos <= 0) return 0;
    int total = picco_cantonese_progress_total(s);
    return s->queue_pos < total ? s->queue_pos : total;
}
int picco_cantonese_progress_total(const picco_cantonese_t *s)
{
    if (!s || s->queue_len <= 0) return 0;
    return s->queue_len > PICCO_CAN_QUEUE_MAX ? PICCO_CAN_QUEUE_MAX
                                               : s->queue_len;
}

/* Days since civil 1970-01-01 for a YYYYMMDD int (Hinnant), so
 * month/year boundaries compare correctly. Same math the hub's
 * reading streak uses. */
static int32_t ymd_day_number(uint32_t ymd)
{
    int32_t y = (int32_t)(ymd / 10000);
    uint32_t m = (ymd / 100) % 100, d = ymd % 100;
    y -= m <= 2;
    int32_t era = (y >= 0 ? y : y - 399) / 400;
    uint32_t yoe = (uint32_t)(y - era * 400);
    uint32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

static bool sane_day(uint32_t ymd)
{
    static const uint8_t mdays[12] =
        {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    uint32_t y = ymd / 10000, m = (ymd / 100) % 100, d = ymd % 100;
    if (y < 2025 || y > 2100 || m < 1 || m > 12 || d < 1) return false;
    uint32_t dim = mdays[m - 1];
    if (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) dim = 29;
    return d <= dim;   /* Feb 31 would normalize to ~Mar 3 downstream */
}

/* A stamp more than a day ahead of today is not a timezone step:
 * it was written under a fast clock (or corrupt NVS) and would
 * wedge the daily bucket / streak until real time caught up —
 * xp_today never resetting, lessons never counting. One day of
 * grace keeps the stepped-back-clock behaviour. */
static bool future_bogus(uint32_t stamp, uint32_t today_ymd)
{
    return sane_day(stamp) && sane_day(today_ymd) &&
           ymd_day_number(stamp) - ymd_day_number(today_ymd) > 1;
}

void picco_cantonese_add_xp(picco_cantonese_progress_t *p, int xp,
                            uint32_t today_ymd)
{
    if (!p || xp <= 0) return;
    if (xp > 100000) xp = 100000;
    /* Corrupt NVS values must not wrap the counters negative. */
    if (p->xp_today < 0) p->xp_today = 0;
    if (p->xp_today > 10000000) p->xp_today = 10000000;
    if (p->xp_total < 0) p->xp_total = 0;
    if (p->xp_total > 100000000) p->xp_total = 100000000;
    if (future_bogus(p->xp_day, today_ymd)) {
        /* Fast-clock stamp: restamp to today, keep the XP — the
         * bucket unwedges (tomorrow resets) without erasing it. */
        p->xp_day = today_ymd;
    } else if (sane_day(today_ymd) && sane_day(p->xp_day) &&
        ymd_day_number(today_ymd) > ymd_day_number(p->xp_day)) {
        p->xp_today = 0;           /* a new day: goal resets */
        p->xp_day = today_ymd;
    } else if (sane_day(today_ymd) && !sane_day(p->xp_day)) {
        p->xp_day = today_ymd;     /* first sane stamp; keep the XP */
    }
    /* Clock unset or stepped back: same bucket, nothing resets. */
    if (p->xp_today < 10000000) p->xp_today += xp;
    if (p->xp_today > 10000000) p->xp_today = 10000000;
    if (p->xp_total < 100000000) p->xp_total += xp;
    if (p->xp_total > 100000000) p->xp_total = 100000000;
}

void picco_cantonese_complete_lesson(picco_cantonese_progress_t *p,
                                     uint32_t today_ymd)
{
    if (!p) return;
    if (p->lessons_done < 0) p->lessons_done = 0;
    if (p->lessons_done > 1000000) p->lessons_done = 1000000;
    if (p->lessons_done < 1000000) p->lessons_done++;
    if (p->streak < 0) p->streak = 0;
    if (p->streak > 36500) p->streak = 36500;
    if (!sane_day(today_ymd)) return;          /* no clock, no streak move */
    if (future_bogus(p->last_day, today_ymd)) {
        /* Fast-clock stamp: restamp to today, keep the streak —
         * lessons count again from tomorrow instead of freezing
         * until real time reaches the bogus date. */
        p->last_day = today_ymd;
        return;
    }
    if (sane_day(p->last_day)) {
        int32_t diff = ymd_day_number(today_ymd) -
                       ymd_day_number(p->last_day);
        if (diff == 0) return;                 /* already counted today */
        if (diff < 0) return;                  /* clock stepped back */
        p->streak = diff == 1 ? (p->streak < 36500 ? p->streak + 1
                                                   : p->streak) : 1;
    } else {
        p->streak = 1;
    }
    p->last_day = today_ymd;
}

int picco_cantonese_effective_streak(const picco_cantonese_progress_t *p,
                                     uint32_t today_ymd)
{
    if (!p) return 0;
    if (!sane_day(today_ymd) || !sane_day(p->last_day))
        return p->streak < 0 ? 0 : p->streak > 36500 ? 36500 : p->streak;
    int32_t diff = ymd_day_number(today_ymd) - ymd_day_number(p->last_day);
    /* Stepped-back clock keeps the streak, like complete_lesson. */
    if (diff > 1) return 0;
    return p->streak < 0 ? 0 : p->streak > 36500 ? 36500 : p->streak;
}

int picco_cantonese_xp_today(const picco_cantonese_progress_t *p,
                             uint32_t today_ymd)
{
    if (!p) return 0;
    if (sane_day(today_ymd) && sane_day(p->xp_day) &&
        ymd_day_number(today_ymd) > ymd_day_number(p->xp_day))
        return 0;   /* yesterday's XP doesn't count toward today */
    /* Future xp_day = stepped-back clock: keep the bucket, same
     * keep-don't-reset rule as add_xp/effective_streak. */
    return p->xp_today < 0 ? 0
           : p->xp_today > 10000000 ? 10000000 : p->xp_today;
}
