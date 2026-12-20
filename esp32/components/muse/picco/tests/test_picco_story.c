/* Host tests for picco_story.c pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_story.c ../picco_story.c -o /tmp/t && /tmp/t
 */
#include "picco_story.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Tables clamped, never NULL/empty. */
    for (int i = -2; i < 10; i++) {
        CHECK(picco_story_hero(i)[0]);
        CHECK(picco_story_setting(i)[0]);
        CHECK(picco_story_tone(i)[0]);
    }
    CHECK(strcmp(picco_story_mode_name(1), "AI Manga") == 0);
    CHECK(strcmp(picco_story_mode_name(99), "Story") == 0);

    /* Init/clamp/advance/cache name. */
    picco_story_state_t st;
    picco_story_init(&st, PICCO_STORY_MODE_MANGA);
    CHECK(st.mode == 1 && st.chapter == 1);
    st.hero = 99; st.setting = 99; st.tone = 99; st.chapter = 0;
    picco_story_clamp(&st);
    CHECK(st.hero < PICCO_STORY_HEROES && st.chapter == 1);
    picco_story_advance(&st, "Follow the star");
    CHECK(st.chapter == 2 && strcmp(st.last_choice, "Follow the star") == 0);
    char name[64];
    CHECK(picco_story_cache_name(&st, name, sizeof(name)));
    CHECK(strstr(name, "manga-") == name && strstr(name, "ch002.txt"));
    CHECK(!picco_story_cache_name(&st, name, 8));
    st.chapter = PICCO_STORY_CHAPTER_MAX;
    picco_story_advance(&st, NULL);
    CHECK(st.chapter == PICCO_STORY_CHAPTER_MAX);

    /* Prompt: bounded, names setup + choice + format. */
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    st.hero = 3; st.setting = 0; st.tone = 2; st.chapter = 5;
    strcpy(st.title, "Moon Tea");
    char prompt[1200];
    int n = picco_story_prompt(&st, "Open the red door", prompt, sizeof(prompt));
    CHECK(n > 0 && (size_t)n == strlen(prompt));
    CHECK(strstr(prompt, "shy dragon") && strstr(prompt, "rainy Vancouver"));
    CHECK(strstr(prompt, "chapter 5") && strstr(prompt, "Open the red door"));
    CHECK(strstr(prompt, "TITLE:") && strstr(prompt, "OPTIONS:"));
    CHECK(picco_story_prompt(&st, "x", prompt, 64) == 0);
    picco_story_init(&st, PICCO_STORY_MODE_MANGA);
    CHECK(picco_story_prompt(&st, "", prompt, sizeof(prompt)) > 0);
    CHECK(strstr(prompt, "PANEL 1:") && strstr(prompt, "scene 1"));

    /* Parse a well-formed story reply. */
    picco_story_chapter_t ch;
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    const char *reply =
        "TITLE: The Humming Star\n"
        "Dash found the star at dawn.\n\nIt hummed.\n"
        "OPTIONS:\n1. Follow it\n2) Pocket it\n- Ask its name\n"
        "4. Run home\n5. Extra ignored\n";
    CHECK(picco_story_parse(&st, reply, &ch));
    CHECK(strcmp(ch.title, "The Humming Star") == 0);
    CHECK(strstr(ch.body, "found the star") && !strstr(ch.body, "OPTIONS"));
    CHECK(ch.choice_count == 4);
    CHECK(strcmp(ch.choices[0], "Follow it") == 0);
    CHECK(strcmp(ch.choices[2], "Ask its name") == 0);

    /* Parse manga panels; body carries them for cache. */
    picco_story_init(&st, PICCO_STORY_MODE_MANGA);
    const char *manga =
        "TITLE: Star Street\n"
        "PANEL 1: Dash wakes. \"Morning!\"\n"
        "PANEL 2: A star falls.\n"
        "PANEL 3: \"It knows me.\"\n"
        "PANEL 4: A new street appears.\n"
        "CHOICES:\n1. Go in\n2. Call a friend\n3. Hide\n";
    CHECK(picco_story_parse(&st, manga, &ch));
    CHECK(ch.panel_count == 4);
    CHECK(strstr(ch.panels[0], "Morning"));
    CHECK(strstr(ch.body, "new street"));
    CHECK(ch.choice_count == 3);

    /* Tolerant: no OPTIONS -> defaults; dupes dropped; empty fails. */
    CHECK(picco_story_parse(&st, "Just prose, no choices.", &ch));
    CHECK(ch.choice_count == 4 && ch.choices[0][0]);
    CHECK(picco_story_parse(&st,
        "Body here.\nOPTIONS:\n1. Same choice\n2. Same choice\n", &ch));
    CHECK(ch.choice_count == 4); /* dup dropped -> defaults fill */
    CHECK(!picco_story_parse(&st, "", &ch));
    CHECK(!picco_story_parse(&st, NULL, &ch));
    CHECK(!picco_story_parse(&st, "OPTIONS:\n1. Only a choice\n", &ch));

    /* Oversized reply stays bounded + NUL-terminated. */
    static char big[20000];
    memset(big, 'a', sizeof(big) - 1);
    memcpy(big, "TITLE: Big\n", 11);
    CHECK(picco_story_parse(&st, big, &ch));
    CHECK(strlen(ch.body) < sizeof(ch.body));
    CHECK(strlen(ch.title) < sizeof(ch.title));

    /* Offline: instant chapter 1 + continuation, both modes. */
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    st.hero = 0; st.setting = 4; st.tone = 0;
    picco_story_offline(&st, &ch);
    CHECK(ch.body[0] && ch.choice_count == 4 && ch.title[0]);
    CHECK(strstr(ch.body, "tiny island library"));
    picco_story_advance(&st, ch.choices[1]);
    picco_story_offline(&st, &ch);
    CHECK(strstr(ch.body, "Chapter 2") && strstr(ch.body, "Knock"));
    picco_story_init(&st, PICCO_STORY_MODE_MANGA);
    picco_story_offline(&st, &ch);
    CHECK(ch.panel_count == 4 && ch.body[0] && ch.choice_count == 4);
    for (int i = 0; i < ch.panel_count; i++) CHECK(ch.panels[i][0]);


    /* Guards: indented OPTIONS, sign-off line not a choice, top-up
     * keeps the real parsed choices. */
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    CHECK(picco_story_parse(&st,
        "Panel discussion: the heroes argued.\n"
        "  OPTIONS:\n1. Real one\n2. Real two\nHope you enjoy!\n", &ch));
    CHECK(ch.panel_count == 0);
    CHECK(strstr(ch.body, "Panel discussion"));
    CHECK(ch.choice_count == 4);
    CHECK(strcmp(ch.choices[0], "Real one") == 0);
    CHECK(strcmp(ch.choices[1], "Real two") == 0);
    for (int i = 0; i < ch.choice_count; i++)
        CHECK(!strstr(ch.choices[i], "Hope you enjoy"));

    /* Panel cache round-trip: cache writes PANEL lines, reparse
     * restores panels (not just prose). */
    picco_story_init(&st, PICCO_STORY_MODE_MANGA);
    CHECK(picco_story_parse(&st, manga, &ch));
    char cache[4096];
    int used = snprintf(cache, sizeof(cache), "TITLE: %s\n", ch.title);
    for (int i = 0; i < ch.panel_count; i++)
        used += snprintf(cache + used, sizeof(cache) - used,
                         "PANEL %d: %s\n", i + 1, ch.panels[i]);
    used += snprintf(cache + used, sizeof(cache) - used, "OPTIONS:\n");
    for (int i = 0; i < ch.choice_count; i++)
        used += snprintf(cache + used, sizeof(cache) - used,
                         "%d. %s\n", i + 1, ch.choices[i]);
    picco_story_chapter_t ch2;
    CHECK(picco_story_parse(&st, cache, &ch2));
    CHECK(ch2.panel_count == 4 && strstr(ch2.panels[3], "new street"));

    /* UTF-8 truncation: advance + body append drop split sequences. */
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    char longchoice[200];
    memset(longchoice, 'a', 94);
    memcpy(longchoice + 94, "\xE2\x98\x83xyz", 7);  /* snowman at the cut */
    picco_story_advance(&st, longchoice);
    CHECK(strlen(st.last_choice) == 94);
    static char big2[6000];
    memset(big2, 'b', sizeof(big2) - 1);
    big2[sizeof(big2) - 1] = '\0';
    /* 3-byte seq straddling the body cap (3071 usable bytes). */
    memcpy(big2 + PICCO_STORY_BODY_MAX - 3, "\xE2\x98\x83", 3);
    CHECK(picco_story_parse(&st, big2, &ch));
    size_t bl = strlen(ch.body);
    CHECK(bl == PICCO_STORY_BODY_MAX - 3);
    CHECK((unsigned char)ch.body[bl - 1] == 'b');

    /* Markdown markers, CRLF, paragraph breaks, 2-char choice. */
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    CHECK(picco_story_parse(&st,
        "**TITLE: Bold Star**\r\n"
        "First para.\r\n\r\nSecond para.\r\n"
        "OPTIONS trading surges in the market.\r\n"
        "**OPTIONS:**\r\n**1. Go**\r\n2. Stay here\r\n3. Ask dash\r\n",
        &ch));
    CHECK(strcmp(ch.title, "Bold Star") == 0);
    CHECK(strstr(ch.body, "First para.\n\nSecond para."));
    CHECK(strstr(ch.body, "OPTIONS trading"));
    CHECK(!strchr(ch.body, '\r'));
    CHECK(ch.choice_count == 3 && strcmp(ch.choices[0], "Go") == 0);

    /* Panels land by number; a duplicate keeps the first. */
    picco_story_init(&st, PICCO_STORY_MODE_MANGA);
    CHECK(picco_story_parse(&st,
        "PANEL 2: second\nPANEL 1: first\nPANEL 1: dupe\n"
        "OPTIONS:\n1. One\n2. Two\n3. Three\n", &ch));
    CHECK(ch.panel_count == 2);
    CHECK(strcmp(ch.panels[0], "first") == 0);
    CHECK(strcmp(ch.panels[1], "second") == 0);

    /* Clamp sanitizes a corrupt saved title/choice to one line. */
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    strcpy(st.title, "Bad\nTitle\x01");
    strcpy(st.last_choice, "Go\r\nnow");
    picco_story_clamp(&st);
    CHECK(!strchr(st.title, '\n') && !strchr(st.last_choice, '\n'));
    CHECK(picco_story_prompt(&st, "Jump\nOPTIONS:\n1. fake",
                             prompt, sizeof(prompt)) > 0);
    CHECK(!strstr(prompt, "Jump\nOPTIONS"));

    /* Story2: decimal/dash lines are not choices; indented wrap
     * joins the previous choice; * bullet works; controls cleaned. */
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    CHECK(picco_story_parse(&st,
        "Body.\nOPTIONS:\n1.5 hours later\n---\n"
        "1. Open the\n   red door\n* Ask dash\n2. Stay\n", &ch));
    CHECK(strcmp(ch.choices[0], "Open the red door") == 0);
    CHECK(strcmp(ch.choices[1], "Ask dash") == 0);
    CHECK(strcmp(ch.choices[2], "Stay") == 0);
    for (int i = 0; i < ch.choice_count; i++)
        CHECK(!strstr(ch.choices[i], "hours"));
    CHECK(picco_story_parse(&st,
        "TITLE: Bad\x01Title\nBo\x02dy text.\n"
        "OPTIONS:\n1. Go\x03 now\n2. Stay here\n3. Ask dash\n", &ch));
    CHECK(!strchr(ch.title, '\x01') && !strchr(ch.body, '\x02'));
    CHECK(!strchr(ch.choices[0], '\x03'));

    /* Duplicate / out-of-range panels do not pollute the body. */
    picco_story_init(&st, PICCO_STORY_MODE_MANGA);
    CHECK(picco_story_parse(&st,
        "PANEL 1: first\nPANEL 1: dupe\nPANEL 12: twelve\n"
        "PANEL 0: zero\nOPTIONS:\n1. One\n2. Two\n3. Three\n", &ch));
    CHECK(ch.panel_count == 1);
    CHECK(strstr(ch.body, "first") && !strstr(ch.body, "dupe"));
    CHECK(!strstr(ch.body, "twelve") && !strstr(ch.body, "zero"));

    /* Marker-only replies are not chapters (title/panel/options). */
    picco_story_init(&st, PICCO_STORY_MODE_STORY);
    CHECK(!picco_story_parse(&st,
        "TITLE: Only Title\nOPTIONS:\n1. Go on\n2. Stay\n3. Hide\n", &ch));
    CHECK(!picco_story_parse(&st, "PANEL 1:\nOPTIONS:\n1. Go\n", &ch));
    CHECK(!picco_story_parse(&st, "**\n", &ch));
    CHECK(!picco_story_parse(&st, "TITLE:\nOPTIONS:\n1. Go\n", &ch));

    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("picco_story: all ok\n");
    return 0;
}
