#include <stdio.h>
#include <string.h>
#include "../picco_worddash.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void type_word(picco_wd_t *g, const char *w)
{
    for (int i = 0; w[i]; i++) CHECK(picco_wd_add(g, w[i]) == 1);
}

int main(void)
{
    /* Scoring, incl. duplicate letters (Wordle rules). */
    uint8_t m[5];
    picco_wd_score("CRANE", "CRANE", m);
    CHECK(m[0]==2 && m[1]==2 && m[2]==2 && m[3]==2 && m[4]==2);
    picco_wd_score("EERIE", "EXPEL", m);   /* E x3 vs E x2: third E absent */
    CHECK(m[0]==2 && m[1]==1 && m[2]==0 && m[3]==0 && m[4]==0);
    picco_wd_score("SPEED", "ERASE", m);   /* both Es present, none exact */
    CHECK(m[0]==1 && m[1]==0 && m[2]==1 && m[3]==1 && m[4]==0);
    picco_wd_score("LLAMA", "ALARM", m);
    CHECK(m[0]==0 && m[1]==2 && m[2]==2 && m[3]==1 && m[4]==1);
    picco_wd_score("ABBEY", "BABES", m);
    CHECK(m[0]==1 && m[1]==1 && m[2]==2 && m[3]==2 && m[4]==0);

    /* Word lists: sorted, answers subset of guesses, common words in.
     * Expanded from the Word Tiles curated lexicon: common words that
     * used to be refused (ALONG, CHEST, COLOR...) must be accepted,
     * and the everyday ones must be possible answers too. */
    CHECK(PICCO_WD_ANSWER_COUNT >= 900);
    CHECK(PICCO_WD_GUESS_COUNT >= 1600);
    for (int i = 1; i < PICCO_WD_GUESS_COUNT; i++)
        CHECK(memcmp(PICCO_WD_GUESSES + i * 5,
                     PICCO_WD_GUESSES + (i - 1) * 5, 5) > 0);
    for (int i = 0; i < PICCO_WD_ANSWER_COUNT; i++) {
        char w[6]; memcpy(w, PICCO_WD_ANSWERS + i * 5, 5); w[5] = 0;
        CHECK(picco_wd_valid(w));
    }
    CHECK(picco_wd_valid("CRANE") && picco_wd_valid("slate"));
    CHECK(picco_wd_valid("AUDIO") && picco_wd_valid("ADIEU"));
    const char *common[] = {
        "ALONG", "AMONG", "CHEST", "COLOR", "COUNT", "COVER", "CRASH",
        "CROWN", "DREAM", "DRIVE", "EMAIL", "EVERY", "EXACT", "FIRST",
        "FLOOR", "FRESH", "FRUIT", "GIANT", "GLASS", "HAPPY", "HELLO",
        "HOTEL", "JUICE", "KNIFE", "LAUGH", "LEARN", "LEVEL", "MUSIC",
        "ONION", "PARTY", "PIANO", "PLACE", "PLANT", "POINT", "PRICE",
        "PRINT", "REACH", "RELAX", "SHARP", "SHEEP", "SLEEP", "SMALL",
        "SMILE", "SOLID", "SPEAK", "SPEED", "SPENT", "STORY", "STUDY",
        "SWORD", "TEACH", "THIRD", "THREE", "TIGER", "TOOTH", "TOUCH",
        "TRAIN", "UNDER", "UNTIL", "VALUE", "VISIT", "WATCH", "WATER",
        "WHITE", "WOMAN", "WRITE", "WRONG", "YEARS",
        /* inflections are valid guesses, just not answers */
        "BACKS", "BEANS", "BOOTS", "CAKES", "DATES", "FACES", "GAMES",
        "HILLS", "KICKS", "LIONS", "MOVED", "NOTES", "POEMS", "ROOMS",
        "SHOES", "TREES", "WALKS",
    };
    for (unsigned i = 0; i < sizeof(common) / sizeof(common[0]); i++)
        CHECK(picco_wd_valid(common[i]));
    const char *everyday_answers[] = {
        "ALONG", "CHEST", "COLOR", "COUNT", "COVER", "CRASH", "CROWN",
        "DREAM", "DRIVE", "EMAIL", "EVERY", "FIRST", "FLOOR", "FRESH",
        "FRUIT", "GIANT", "GLASS", "HAPPY", "HELLO", "HOTEL", "JUICE",
        "KNIFE", "LAUGH", "LEARN", "LEVEL", "MUSIC", "ONION", "PARTY",
        "PIANO", "PLACE", "PLANT", "POINT", "PRICE", "PRINT", "REACH",
        "RELAX", "SHARP", "SHEEP", "SLEEP", "SMALL", "SMILE", "SOLID",
        "SPEAK", "SPEED", "STORY", "STUDY", "SWORD", "TEACH", "THIRD",
        "THREE", "TIGER", "TOOTH", "TOUCH", "TRAIN", "UNDER", "UNTIL",
        "VALUE", "VISIT", "WATCH", "WATER", "WHITE", "WOMAN", "WRITE",
        "WRONG",
    };
    for (unsigned i = 0;
         i < sizeof(everyday_answers) / sizeof(everyday_answers[0]); i++) {
        int found = 0;
        for (int a = 0; a < PICCO_WD_ANSWER_COUNT; a++)
            if (memcmp(PICCO_WD_ANSWERS + a * 5, everyday_answers[i], 5) == 0)
                found = 1;
        CHECK(found);
    }
    /* Answers stay sorted too (daily/practice index into them). */
    for (int i = 1; i < PICCO_WD_ANSWER_COUNT; i++)
        CHECK(memcmp(PICCO_WD_ANSWERS + i * 5,
                     PICCO_WD_ANSWERS + (i - 1) * 5, 5) > 0);
    CHECK(!picco_wd_valid("ZZZZZ") && !picco_wd_valid("ABCDE"));
    CHECK(!picco_wd_valid("CRAN") && !picco_wd_valid("CRANES"));
    CHECK(!picco_wd_valid("CR4NE") && !picco_wd_valid(""));

    /* Daily seed: stable all day, moves across days. */
    int a = picco_wd_daily_index(20000);
    CHECK(a == picco_wd_daily_index(20000));
    CHECK(a >= 0 && a < PICCO_WD_ANSWER_COUNT);
    int seen[64]; int distinct = 0;
    for (int d = 0; d < 64; d++) {
        int idx = picco_wd_daily_index(20000 + d);
        int dup = 0;
        for (int i = 0; i < distinct; i++) if (seen[i] == idx) dup = 1;
        if (!dup) seen[distinct++] = idx;
    }
    CHECK(distinct > 55);

    /* Game flow: invalid word rejected, no guess consumed. */
    picco_wd_t g; memset(&g, 0, sizeof(g));
    picco_wd_new(&g, PICCO_WD_DAILY, 20000, 0);
    char ans[6]; memcpy(ans, g.answer, 6);
    type_word(&g, "ZZZZZ");
    CHECK(picco_wd_submit(&g) == PICCO_WD_INVALID);
    CHECK(g.n_guess == 0 && g.cur_len == 5);
    for (int i = 0; i < 5; i++) CHECK(picco_wd_back(&g) == 1);
    CHECK(picco_wd_back(&g) == 0);
    type_word(&g, "CRA");
    CHECK(picco_wd_submit(&g) == PICCO_WD_SHORT);
    CHECK(g.n_guess == 0);
    picco_wd_back(&g); picco_wd_back(&g); picco_wd_back(&g);

    /* Win in 1, stats counted once even if submit re-tried. */
    type_word(&g, ans);
    CHECK(picco_wd_submit(&g) == PICCO_WD_WIN);
    CHECK(g.status == PICCO_WD_WON && g.n_guess == 1);
    CHECK(g.stats.played == 1 && g.stats.wins == 1);
    CHECK(g.stats.streak == 1 && g.stats.best_streak == 1);
    CHECK(g.stats.dist[0] == 1);
    CHECK(picco_wd_add(&g, 'A') == 0);
    CHECK(picco_wd_submit(&g) == PICCO_WD_OVER);
    CHECK(g.stats.played == 1);

    /* Next day win extends streak; a skipped day resets it. */
    picco_wd_new(&g, PICCO_WD_DAILY, 20001, 0);
    memcpy(ans, g.answer, 6); type_word(&g, ans);
    CHECK(picco_wd_submit(&g) == PICCO_WD_WIN);
    CHECK(g.stats.streak == 2 && g.stats.best_streak == 2);
    picco_wd_new(&g, PICCO_WD_DAILY, 20005, 0);
    memcpy(ans, g.answer, 6); type_word(&g, ans);
    CHECK(picco_wd_submit(&g) == PICCO_WD_WIN);
    CHECK(g.stats.streak == 1 && g.stats.best_streak == 2);

    /* Lose in 6: streak resets, distribution untouched. */
    picco_wd_new(&g, PICCO_WD_DAILY, 20006, 0);
    const char *wrong = strcmp(g.answer, "CRANE") ? "CRANE" : "SLATE";
    for (int i = 0; i < 6; i++) {
        type_word(&g, wrong);
        int r = picco_wd_submit(&g);
        CHECK(r == (i < 5 ? PICCO_WD_OK : PICCO_WD_LOSE));
    }
    CHECK(g.status == PICCO_WD_LOST && g.stats.streak == 0);
    CHECK(g.stats.played == 4 && g.stats.wins == 3);

    /* Practice: seed picks answer, stats not polluted. */
    picco_wd_t p; memset(&p, 0, sizeof(p));
    picco_wd_new(&p, PICCO_WD_PRACTICE, 0, 12345);
    char pans[6]; memcpy(pans, p.answer, 6);
    picco_wd_t p2; memset(&p2, 0, sizeof(p2));
    picco_wd_new(&p2, PICCO_WD_PRACTICE, 0, 12345);
    CHECK(strcmp(pans, p2.answer) == 0);
    type_word(&p, pans);
    CHECK(picco_wd_submit(&p) == PICCO_WD_WIN);
    CHECK(p.stats.played == 0 && p.practice_wins == 1);

    /* Keyboard state precedence: correct > present > absent. */
    picco_wd_t k; memset(&k, 0, sizeof(k));
    picco_wd_new(&k, PICCO_WD_PRACTICE, 0, 7);
    memcpy(k.answer, "CRANE", 6);
    type_word(&k, "EERIE");            /* may be invalid guess: force marks */
    k.n_guess = 0; k.cur_len = 0;
    memcpy(k.guesses[0], "EERIE", 6);
    picco_wd_score("EERIE", "CRANE", k.marks[0]);
    k.n_guess = 1;
    memcpy(k.guesses[1], "CRANE", 6);
    picco_wd_score("CRANE", "CRANE", k.marks[1]);
    k.n_guess = 2;
    CHECK(picco_wd_key_state(&k, 'E') == 2);   /* correct beats absent */
    CHECK(picco_wd_key_state(&k, 'R') == 2);
    CHECK(picco_wd_key_state(&k, 'I') == 0);   /* absent */
    CHECK(picco_wd_key_state(&k, 'Z') == -1);  /* unused */

    /* Share grid text. */
    char share[160];
    int n = picco_wd_share(&k, share, sizeof(share));
    CHECK(n > 0 && strstr(share, "2/6") != NULL);
    CHECK(strchr(share, '#') != NULL && strchr(share, '.') != NULL);

    /* Save roundtrip + corruption rejection. */
    uint8_t buf[PICCO_WD_SAVE_MAX];
    int len = picco_wd_pack(&g, buf, sizeof(buf));
    CHECK(len > 0 && len <= PICCO_WD_SAVE_MAX);
    picco_wd_t r; memset(&r, 0, sizeof(r));
    CHECK(picco_wd_unpack(&r, buf, len) == 1);
    CHECK(r.day == g.day && r.n_guess == g.n_guess);
    CHECK(strcmp(r.answer, g.answer) == 0);
    CHECK(r.stats.played == g.stats.played);
    CHECK(r.stats.best_streak == g.stats.best_streak);
    buf[10] ^= 0xFF;
    CHECK(picco_wd_unpack(&r, buf, len) == 0);
    CHECK(picco_wd_unpack(&r, buf, len - 1) == 0);

    if (fails) { printf("%d FAILURES\n", fails); return 1; }
    printf("all worddash tests passed (%d answers, %d guesses)\n",
           PICCO_WD_ANSWER_COUNT, PICCO_WD_GUESS_COUNT);
    return 0;
}
