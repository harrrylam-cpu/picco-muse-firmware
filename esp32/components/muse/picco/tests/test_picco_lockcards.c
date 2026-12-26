/* Host tests for picco_lockcards.c pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_lockcards.c \
 *      ../picco_lockcards.c -o /tmp/t && /tmp/t
 */
#include "picco_lockcards.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Rotation wraps both ways and survives junk input. */
    CHECK(picco_lock_next(0, 5, 1) == 1);
    CHECK(picco_lock_next(4, 5, 1) == 0);
    CHECK(picco_lock_next(0, 5, -1) == 4);
    CHECK(picco_lock_next(2, 5, -1) == 1);
    CHECK(picco_lock_next(0, 1, 1) == 0);
    CHECK(picco_lock_next(0, 0, 1) == 0);
    CHECK(picco_lock_next(-3, 5, 1) == 1);
    CHECK(picco_lock_next(99, 5, 1) == 0);
    CHECK(picco_lock_next(99, 5, -1) == 3);

    /* Quote/fortune tables: populated, card-sized, stable per day,
     * changing across days, never NULL for any day value. */
    CHECK(picco_lock_quote_count() >= 20);
    CHECK(picco_lock_fortune_count() >= 20);
    for (uint32_t d = 0; d < 400; d++) {
        const char *q = picco_lock_quote(d);
        const char *a = picco_lock_quote_author(d);
        const char *f = picco_lock_fortune(d);
        CHECK(q && q[0] && strlen(q) <= 110);
        CHECK(a && a[0] && strlen(a) <= 32);
        CHECK(f && f[0] && strlen(f) <= 110);
        CHECK(picco_lock_quote(d) == q);      /* stable within the day */
        CHECK(picco_lock_fortune(d) == f);
    }
    CHECK(strcmp(picco_lock_quote(0), picco_lock_quote(1)) != 0);
    CHECK(picco_lock_quote(0xffffffffu) != NULL);
    CHECK(picco_lock_fortune(0xffffffffu) != NULL);

    /* Moon: known new moon 2000-01-06 18:14 UTC, full ~14.77 d later,
     * first quarter ~7.38 d, last quarter ~22.15 d. */
    int illum = -1;
    const char *name = NULL;
    picco_lock_moon(947182440LL, &illum, &name);
    CHECK(illum >= 0 && illum <= 2);
    CHECK(name && strcmp(name, "New moon") == 0);
    picco_lock_moon(947182440LL + 1275721LL, &illum, &name); /* +half synodic */
    CHECK(illum >= 98 && illum <= 100);
    CHECK(name && strcmp(name, "Full moon") == 0);
    picco_lock_moon(947182440LL + 637860LL, &illum, &name);  /* +quarter */
    CHECK(illum >= 45 && illum <= 55);
    CHECK(name && strcmp(name, "First quarter") == 0);
    picco_lock_moon(947182440LL + 1913582LL, &illum, &name); /* +3/4 */
    CHECK(illum >= 45 && illum <= 55);
    CHECK(name && strcmp(name, "Last quarter") == 0);
    /* Before the known new moon (negative ages) still works. */
    picco_lock_moon(0, &illum, &name);
    CHECK(illum >= 0 && illum <= 100 && name && name[0]);
    picco_lock_moon(1766000000LL, NULL, NULL); /* NULL outs are safe */

    /* Headline extraction: article-per-page format wins. */
    char out[192];
    const char *briefing =
        "Richmond council approves new library branch\n"
        "- The branch opens next spring near Steveston\n"
        "- Funding passed 7-2 on Monday night\n"
        "\n"
        "Canucks win in overtime thriller\n"
        "- Demko made 41 saves\n"
        "\n"
        "OPTIONS:\n1. Read more\n2. New items\n";
    CHECK(picco_lock_headline(briefing, out, sizeof(out)));
    CHECK(strcmp(out, "Richmond council approves new library branch") == 0);

    /* Markdown heading + bold are stripped. */
    CHECK(picco_lock_headline("## **Storm hits the coast tonight**\n- Winds to 90 km/h\n",
                              out, sizeof(out)));
    CHECK(strcmp(out, "Storm hits the coast tonight") == 0);

    /* Old intro+bullets format: the intro line above bullets is used,
     * never a bullet itself and never the OPTIONS block. */
    CHECK(picco_lock_headline("Morning Harry, here is your Friday briefing\n"
                              "- Rain later today\n- Markets flat\nOPTIONS:\n1. More\n",
                              out, sizeof(out)));
    CHECK(strstr(out, "briefing") != NULL);

    /* No bullets: first substantial line; short lines skipped. */
    CHECK(picco_lock_headline("Hi\n\nA very long headline about transit funding today\nmore\n",
                              out, sizeof(out)));
    CHECK(strstr(out, "transit funding") != NULL);

    /* Empty / junk / tiny buffers fail cleanly. */
    CHECK(!picco_lock_headline("", out, sizeof(out)));
    CHECK(!picco_lock_headline(NULL, out, sizeof(out)));
    CHECK(!picco_lock_headline("- only a bullet here, quite long\n", out, sizeof(out)));
    CHECK(!picco_lock_headline(briefing, out, 8));
    /* Long headline truncates at a word boundary within the buffer. */
    char small[40];
    CHECK(picco_lock_headline(briefing, small, sizeof(small)));
    CHECK(strlen(small) < sizeof(small));
    CHECK(small[strlen(small) - 1] != ' ');

    /* Wrapped store briefing: header skipped, intro paragraph
     * joined whole - never the fragment above the first bullet. */
    CHECK(picco_lock_headline(
        "dash briefing - Sat Dec 19, 2026, 8:38 a.m. MST\n\n"
        "Hey Harry - dash here, early Saturday\n"
        "refresh. Champions! Whitecaps won\n"
        "their first MLS Cup 1-0, parade today\n\n"
        "- VANCOUVER: The Whitecaps are MLS Cup\n"
        "  champions for the first time\n",
        out, sizeof(out)));
    CHECK(strstr(out, "Hey Harry") != NULL);
    CHECK(strstr(out, "Whitecaps won their first") != NULL);
    /* Bullets first: continuations never become the headline. */
    CHECK(!picco_lock_headline(
        "- VANCOUVER: a long bullet line here today\n"
        "  continuation of that bullet wraps on\n"
        "- RICHMOND: another long bullet line here\n",
        out, sizeof(out)));
    /* No bullets: first paragraph whole, not its first fragment. */
    CHECK(picco_lock_headline(
        "dash briefing - Sat Dec 19, 2026\n\n"
        "A very long headline about transit\n"
        "funding today in Richmond council\n\n"
        "Second paragraph should not win here\n",
        out, sizeof(out)));
    CHECK(strstr(out, "transit funding today") != NULL);

    /* News filenames become headlines. */
    CHECK(picco_lock_news_name("2026-12-16_Hacker_News_big_story.txt", out, sizeof(out)));
    CHECK(strcmp(out, "Hacker News big story") == 0);
    CHECK(picco_lock_news_name("/sdcard/news/2026-12-18_Richmond-council-votes.txt",
                               out, sizeof(out)));
    CHECK(strcmp(out, "Richmond council votes") == 0);
    CHECK(picco_lock_news_name("plain_headline_here.txt", out, sizeof(out)));
    CHECK(strcmp(out, "plain headline here") == 0);
    CHECK(!picco_lock_news_name("2026-12-16_a.txt", out, sizeof(out)));
    CHECK(!picco_lock_news_name("", out, sizeof(out)));
    CHECK(!picco_lock_news_name(NULL, out, sizeof(out)));
    /* Truncation never splits UTF-8 (e-acute = C3 A9 at the cut). */
    {
        char tiny[18];
        CHECK(picco_lock_news_name("abcdefghijklmnop\xc3\xa9xyz.txt",
                                   tiny, sizeof(tiny)));
        CHECK(strlen(tiny) < sizeof(tiny));
        CHECK(((unsigned char)tiny[strlen(tiny) - 1] & 0xC0) != 0xC0);
    }

    /* Control bytes / invalid UTF-8 in briefing or filename text
     * never reach the card renderer as tofu (clean_note already
     * sanitizes the note card the same way). */
    CHECK(picco_lock_headline(
        "Storm\tcleanup\x01 begins across Richmond today\n- Crews out\n",
        out, sizeof(out)));
    CHECK(strchr(out, '\t') == NULL && strchr(out, '\x01') == NULL);
    CHECK(strstr(out, "Storm cleanup") != NULL);
    CHECK(picco_lock_headline(
        "Caf\xe9 society opens on the coast today now\n- Doors open\n",
        out, sizeof(out)));
    CHECK(strchr(out, '\xe9') == NULL);
    CHECK(strstr(out, "society opens") != NULL);
    CHECK(picco_lock_news_name("Caf\xe9_society_opens_today.txt",
                               out, sizeof(out)));
    CHECK(strchr(out, '\xe9') == NULL);
    CHECK(strstr(out, "society opens today") != NULL);
    /* A control/invalid byte at either end is trimmed by the
     * sanitizer; that shortening is not truncation, so the
     * mid-word cut must not eat the headline's last word. */
    CHECK(picco_lock_headline(
        "\x01Vancouver council approves housing plan today\n- Vote\n",
        out, sizeof(out)));
    CHECK(strcmp(out, "Vancouver council approves housing plan today") == 0);
    CHECK(picco_lock_headline(
        "Vancouver council approves housing plan today\x01\n- Vote\n",
        out, sizeof(out)));
    CHECK(strcmp(out, "Vancouver council approves housing plan today") == 0);
    CHECK(picco_lock_headline(
        "\xe9Vancouver council approves housing plan today\n- Vote\n",
        out, sizeof(out)));
    CHECK(strcmp(out, "Vancouver council approves housing plan today") == 0);

    /* Invisible blanks (NBSP from web headlines, ZWSP/BOM from
     * editors) drew tofu on the card; a ZWSP-only note counted as
     * readable. NBSP reads as a space, the rest drop. */
    CHECK(!picco_lock_clean_note("\xe2\x80\x8b", out, sizeof(out)));
    CHECK(!picco_lock_clean_note("\xc2\xa0\xef\xbb\xbf", out, sizeof(out)));
    CHECK(picco_lock_clean_note("Hello\xc2\xa0world\xe2\x80\x8b!",
                                out, sizeof(out)));
    CHECK(strcmp(out, "Hello world!") == 0);
    CHECK(picco_lock_clean_note("\xef\xbb\xbfNote text here",
                                out, sizeof(out)));
    CHECK(strcmp(out, "Note text here") == 0);
    CHECK(picco_lock_headline(
        "Big\xc2\xa0story breaks today in town\n- Details\n",
        out, sizeof(out)));
    CHECK(strcmp(out, "Big story breaks today in town") == 0);
    CHECK(picco_lock_news_name("2026-12-25_Big\xc2\xa0story_breaks_today.txt",
                               out, sizeof(out)));
    CHECK(strcmp(out, "Big story breaks today") == 0);
    picco_lock_dash_line(out, sizeof(out), 3, "Big\xe2\x80\x8bstory",
                         80, false, false, -1, NULL, 0);
    CHECK(strcmp(out, "3 unread. First: Bigstory") == 0);

    /* Wider invisible set copied/synced text carries: Unicode
     * blanks (em/ideographic/ogham/medium-math spaces) read as a
     * space, bidi marks/embeddings/isolates and C1 controls drop,
     * NEL and line/paragraph separators read as a space. Before,
     * they drew tofu and an invisible-only note/headline counted
     * as readable (blank card, dangling "First:"). */
    CHECK(!picco_lock_clean_note("\xe3\x80\x80\xe2\x80\x8e\xe2\x80\x8f",
                                 out, sizeof(out)));
    CHECK(picco_lock_clean_note(
        "Hello\xe2\x80\x83world\xe3\x80\x80" "again\xe1\x9a\x80now"
        "\xe2\x81\x9f" "then", out, sizeof(out)));
    CHECK(strcmp(out, "Hello world again now then") == 0);
    CHECK(picco_lock_clean_note(
        "\xe2\x80\xaaHello\xe2\x80\xac \xe2\x81\xa6world\xe2\x81\xa9"
        "\xc2\x9b!\xe1\xa0\x8e", out, sizeof(out)));
    CHECK(strcmp(out, "Hello world!") == 0);
    CHECK(picco_lock_clean_note("Hello\xc2\x85world\xe2\x80\xa8" "again"
                                "\xe2\x80\xa9" "now", out, sizeof(out)));
    CHECK(strcmp(out, "Hello world again now") == 0);
    CHECK(picco_lock_headline(
        "Big\xe2\x80\x83story breaks today in town\n- Details\n",
        out, sizeof(out)));
    CHECK(strcmp(out, "Big story breaks today in town") == 0);

    /* Invisible operators (U+2061-2064), deprecated format
     * controls (U+206A-206F), the Arabic letter mark (U+061C),
     * variation selectors (U+FE00-FE0F) and interlinear anchors
     * (U+FFF9-FFFB) lagged the Reddit/MangaDex tables: tofu on
     * the card, and an operator/selector-only note counted as
     * readable. All drop; ZWNJ/ZWJ stay for script joining. */
    CHECK(!picco_lock_clean_note("\xe2\x81\xa1\xef\xb8\x8f\xd8\x9c"
                                 "\xef\xbf\xb9", out, sizeof(out)));
    CHECK(picco_lock_clean_note(
        "Hi\xe2\x81\xa1there\xe2\x81\xaa\xd8\x9c!\xef\xb8\x8f"
        "\xef\xbf\xba", out, sizeof(out)));
    CHECK(strcmp(out, "Hithere!") == 0);
    CHECK(picco_lock_clean_note("a\xe2\x80\x8c" "b\xe2\x80\x8d" "c",
                                out, sizeof(out)));
    CHECK(strcmp(out, "a\xe2\x80\x8c" "b\xe2\x80\x8d" "c") == 0);
    CHECK(picco_lock_news_name(
        "2026-12-25_Big\xe3\x80\x80story_breaks_today.txt",
        out, sizeof(out)));
    CHECK(strcmp(out, "Big story breaks today") == 0);
    picco_lock_dash_line(out, sizeof(out), 3, "\xe2\x80\x83\xe2\x80\x8e",
                         80, false, false, -1, NULL, 0);
    CHECK(strcmp(out, "3 unread articles waiting in Dash News") == 0);

    /* OPTIONS headline is content, not the marker block. */
    CHECK(picco_lock_headline(
        "OPTIONS trading surges on the coast today\n- Volume doubled\n"
        "OPTIONS:\n1. More\n", out, sizeof(out)));
    CHECK(strstr(out, "OPTIONS trading") != NULL);
    CHECK(picco_lock_headline(
        "Storm cleanup begins across Richmond today\n- Crews out\n"
        "options:\n1. More\n", out, sizeof(out)));
    /* Invalid date prefix is part of the name, not stripped. */
    CHECK(picco_lock_news_name("2026-99-99_big_story_here.txt",
                               out, sizeof(out)));
    CHECK(strstr(out, "2026") != NULL);
    CHECK(picco_lock_news_name("2026-02-29_big_story_here.txt",
                               out, sizeof(out)));
    CHECK(strstr(out, "2026") != NULL);   /* 2026 not a leap year */
    /* Moon survives extreme clock values. */
    picco_lock_moon(-9223372036854775807LL, &illum, &name);
    CHECK(illum >= 0 && illum <= 100 && name && name[0]);
    picco_lock_moon(9223372036854775807LL, &illum, &name);
    CHECK(illum >= 0 && illum <= 100 && name && name[0]);

    /* Slot index: unset/negative clocks and junk inputs stay in range. */
    CHECK(picco_lock_slot_index(0, 900, 5) == 0);
    CHECK(picco_lock_slot_index(-5000, 900, 5) == 0);
    CHECK(picco_lock_slot_index(900 * 7, 900, 5) == 2);
    CHECK(picco_lock_slot_index(900 * 7, 0, 5) == 0);
    CHECK(picco_lock_slot_index(900 * 7, 900, 0) == 0);
    CHECK(picco_lock_slot_index(9223372036854775807LL, 900, 18) >= 0);
    CHECK(picco_lock_slot_index(9223372036854775807LL, 900, 18) < 18);

    /* Local day flips at local midnight, not UTC: 2026-12-19
     * 01:00 UTC is still Dec 18 evening in Vancouver (UTC-7). */
    {
        int64_t utc_midnight = 1797638400LL; /* 2026-12-19 00:00 UTC */
        uint32_t utc_day = (uint32_t)(utc_midnight / 86400);
        CHECK(picco_lock_local_day(utc_midnight + 3600, 18, 0, 0) == utc_day - 1);
        CHECK(picco_lock_local_day(utc_midnight + 7 * 3600, 0, 0, 0) == utc_day);
        CHECK(picco_lock_local_day(0, 12, 0, 0) == 0);
        CHECK(picco_lock_local_day(-99, 99, 99, 99) == 0);
    }

    /* UTF-8 trim: complete text untouched, split tails dropped. */
    {
        char t[32];
        strcpy(t, "caf\xc3\xa9 \xe4\xb8\xad\xe6\x96\x87");
        picco_lock_utf8_trim(t);
        CHECK(strcmp(t, "caf\xc3\xa9 \xe4\xb8\xad\xe6\x96\x87") == 0);
        strcpy(t, "caf\xc3");            /* split e-acute */
        picco_lock_utf8_trim(t);
        CHECK(strcmp(t, "caf") == 0);
        strcpy(t, "abc\xe4\xb8");       /* split CJK */
        picco_lock_utf8_trim(t);
        CHECK(strcmp(t, "abc") == 0);
        strcpy(t, "abc\x80\x80");       /* stray continuations */
        picco_lock_utf8_trim(t);
        CHECK(strcmp(t, "abc") == 0);
        strcpy(t, "abc\xc0\xaf");       /* overlong lead */
        picco_lock_utf8_trim(t);
        CHECK(strcmp(t, "abc") == 0);
        strcpy(t, "abc\xed\xa0\x80x");  /* surrogate: not text */
        picco_lock_utf8_trim(t);
        CHECK(strcmp(t, "abc") == 0);
        strcpy(t, "abc\xe0\x80\x80x");  /* overlong 3-byte */
        picco_lock_utf8_trim(t);
        CHECK(strcmp(t, "abc") == 0);
        strcpy(t, "abc\xf4\x90\x80\x80x"); /* past U+10FFFF */
        picco_lock_utf8_trim(t);
        CHECK(strcmp(t, "abc") == 0);
        picco_lock_utf8_trim(NULL);       /* safe */
    }

    /* Note cleaning: blanks/controls collapse, truncation is safe. */
    CHECK(picco_lock_clean_note("\n\n  Sleep well,\r\n Harry \t ", out, sizeof(out)));
    CHECK(strcmp(out, "Sleep well, Harry") == 0);
    /* Torn API cache body: controls collapse, never tofu. */
    CHECK(picco_lock_clean_note("12\x01" "C and \x7f" "sunny\t today",
                                out, sizeof(out)));
    CHECK(strcmp(out, "12 C and sunny today") == 0);
    CHECK(!picco_lock_clean_note("\x01\x02\x7f", out, sizeof(out)));
    CHECK(!picco_lock_clean_note("  \n\t ", out, sizeof(out)));
    CHECK(!picco_lock_clean_note(NULL, out, sizeof(out)));
    /* One OEM-codepage byte blanks, it does not truncate the note. */
    CHECK(picco_lock_clean_note("Caf\xe9 society opens today",
                                out, sizeof(out)));
    CHECK(strcmp(out, "Caf society opens today") == 0);
    CHECK(!picco_lock_clean_note("\xe9\xe9", out, sizeof(out)));
    {
        char tiny[12];
        CHECK(picco_lock_clean_note("abcdefghij\xc3\xa9klm", tiny, sizeof(tiny)));
        CHECK(strlen(tiny) < sizeof(tiny));
        CHECK(((unsigned char)tiny[strlen(tiny) - 1] & 0xC0) != 0xC0);
    }

    /* Rebuild due: minute change, or 60 s even with clock unset */
    CHECK(picco_lock_rebuild_due(1000000, 2000000, 61, 60));
    CHECK(!picco_lock_rebuild_due(1000000, 2000000, 60, 60));
    CHECK(!picco_lock_rebuild_due(1000000, 30000000, -1, -1));
    CHECK(picco_lock_rebuild_due(1000000, 61000000, -1, -1));
    CHECK(picco_lock_rebuild_due(0, 1000, -1, -1));

    /* Lock idle/power deadlines: entering lock re-arms a full
     * 60 s idle window (a deadline set before a Settings/Sync
     * detour must not sleep the device the moment Back returns
     * to lock), a writer blocks the idle sleep, and a stale
     * single-Power arm only fires inside its own window. */
    CHECK(picco_lock_idle_deadline_us(1000000) == 61000000LL);
    CHECK(!picco_lock_idle_due(61000000LL, 60999999LL, false));
    CHECK(picco_lock_idle_due(61000000LL, 61000000LL, false));
    CHECK(!picco_lock_idle_due(61000000LL, 999000000LL, true));
    CHECK(!picco_lock_idle_due(0, 999000000LL, false));
    CHECK(!picco_lock_power_sleep_due(0, 999000000LL));
    CHECK(!picco_lock_power_sleep_due(1000000, 1900000));
    CHECK(picco_lock_power_sleep_due(1000000, 1900001));
    CHECK(!picco_lock_power_sleep_due(2000000, 1000000));

    /* Date-bound freshness: unset clock drops alerts/tides */
    CHECK(picco_lock_card_fresh(0, 0, 0));              /* keep-labelled */
    CHECK(!picco_lock_card_fresh(1800000000LL, 0, 36 * 3600));
    CHECK(!picco_lock_card_fresh(0, 1800000000LL, 36 * 3600));
    CHECK(picco_lock_card_fresh(1800000000LL - 3600, 1800000000LL, 36 * 3600));
    CHECK(picco_lock_card_fresh(1800000000LL - 36 * 3600, 1800000000LL, 36 * 3600));
    CHECK(!picco_lock_card_fresh(1800000000LL - 36 * 3600 - 1, 1800000000LL, 36 * 3600));
    CHECK(!picco_lock_card_fresh(1800000000LL + 7200, 1800000000LL, 36 * 3600));


    /* Styles: names for all, cycle wraps, junk clamps */
    for (int i = 0; i < PICCO_LOCK_STYLE_COUNT; i++)
        CHECK(picco_lock_style_name(i) && picco_lock_style_name(i)[0]);
    CHECK(picco_lock_style_cycle(0, -1) == PICCO_LOCK_STYLE_COUNT - 1);
    CHECK(picco_lock_style_cycle(PICCO_LOCK_STYLE_COUNT - 1, 1) == 0);
    CHECK(picco_lock_style_cycle(99, 1) == 1);
    CHECK(strcmp(picco_lock_style_name(PICCO_LOCK_STYLE_SMART),
                 "Smart sleep") == 0);
    CHECK(strcmp(picco_lock_style_name(PICCO_LOCK_STYLE_PANELS),
                 "My 4 panels") == 0);

    /* Panels: default Weather/News/Stocks/Continue */
    uint8_t pan[PICCO_LOCK_PANELS_MAX];
    picco_lock_panels_default(pan);
    CHECK(pan[0] == PICCO_LOCK_PANEL_WEATHER &&
          pan[1] == PICCO_LOCK_PANEL_NEWS &&
          pan[2] == PICCO_LOCK_PANEL_STOCKS &&
          pan[3] == PICCO_LOCK_PANEL_CONTINUE);
    for (int i = 0; i < PICCO_LOCK_PANEL_COUNT; i++)
        CHECK(picco_lock_panel_name(i)[0] != '?');

    /* Sanitize: junk/dupes dropped, order kept, filled to 4 */
    uint8_t bad[4] = {PICCO_LOCK_PANEL_COMIC, 99,
                      PICCO_LOCK_PANEL_COMIC, PICCO_LOCK_PANEL_QUOTE};
    CHECK(picco_lock_panels_sanitize(bad, 4) == 4);
    CHECK(bad[0] == PICCO_LOCK_PANEL_COMIC &&
          bad[1] == PICCO_LOCK_PANEL_QUOTE &&
          bad[2] == PICCO_LOCK_PANEL_WEATHER &&
          bad[3] == PICCO_LOCK_PANEL_NEWS);
    uint8_t none[4] = {0, 0, 0, 0};
    CHECK(picco_lock_panels_sanitize(none, 0) == 4);
    CHECK(none[0] == PICCO_LOCK_PANEL_WEATHER);

    /* Toggle: remove keeps order, append at end, full refuses */
    uint8_t pick[4];
    picco_lock_panels_default(pick);
    CHECK(picco_lock_panel_toggle(pick, 4, PICCO_LOCK_PANEL_CLOCK) == -1);
    CHECK(pick[3] == PICCO_LOCK_PANEL_CONTINUE);   /* unchanged */
    int n = picco_lock_panel_toggle(pick, 4, PICCO_LOCK_PANEL_NEWS);
    CHECK(n == 3 && pick[0] == PICCO_LOCK_PANEL_WEATHER &&
          pick[1] == PICCO_LOCK_PANEL_STOCKS &&
          pick[2] == PICCO_LOCK_PANEL_CONTINUE);
    n = picco_lock_panel_toggle(pick, n, PICCO_LOCK_PANEL_CLOCK);
    CHECK(n == 4 && pick[3] == PICCO_LOCK_PANEL_CLOCK);
    CHECK(picco_lock_panel_pos(pick, n, PICCO_LOCK_PANEL_CLOCK) == 3);
    CHECK(picco_lock_panel_pos(pick, n, PICCO_LOCK_PANEL_NEWS) == -1);
    CHECK(picco_lock_panel_toggle(pick, n, 99) == n);
    /* A corrupt count is clamped even for an invalid panel, so
     * the caller never stores 99 as its panel count. */
    CHECK(picco_lock_panel_toggle(pick, 99, 99) == PICCO_LOCK_PANELS_MAX);
    CHECK(picco_lock_panel_toggle(pick, -3, 99) == 0);

    /* Rotate daily: stable in a day, cycles, never keep-page/photo */
    CHECK(picco_lock_rotate_style(0) == PICCO_LOCK_STYLE_SMART);
    CHECK(picco_lock_rotate_style(8) == PICCO_LOCK_STYLE_SMART);
    for (uint32_t d = 0; d < 64; d++) {
        int s = picco_lock_rotate_style(d);
        CHECK(s >= PICCO_LOCK_STYLE_SMART && s < PICCO_LOCK_STYLE_ROTATE);
        CHECK(s != PICCO_LOCK_STYLE_SLIDESHOW);
    }
    CHECK(picco_lock_rotate_style(1) != picco_lock_rotate_style(2));
    CHECK(strcmp(picco_lock_style_name(PICCO_LOCK_STYLE_ROTATE),
                 "Rotate daily") == 0);

    /* Tap-dash line priority */
    char line[192];
    picco_lock_dash_line(line, sizeof(line), 12, "Big story", 90,
                         false, false, 40, "Book", 3);
    CHECK(strstr(line, "12 unread") && strstr(line, "Big story"));
    picco_lock_dash_line(line, sizeof(line), 0, NULL, 15,
                         false, false, 40, "Book", 3);
    CHECK(strstr(line, "Battery 15%"));
    picco_lock_dash_line(line, sizeof(line), 0, NULL, 15,
                         true, true, 40, "Book", 3);
    CHECK(strstr(line, "Charging: 15%"));
    picco_lock_dash_line(line, sizeof(line), 0, NULL, 90,
                         false, false, 40, "Book", 3);
    CHECK(strstr(line, "40% through Book"));
    picco_lock_dash_line(line, sizeof(line), 0, NULL, 90,
                         false, false, 100, "Book", 3);
    CHECK(strstr(line, "3-day"));
    picco_lock_dash_line(line, sizeof(line), 0, NULL, -1,
                         false, false, -1, NULL, 0);
    CHECK(line[0]);
    /* Invalid UTF-8 in headline/doc title blanks, keeps the rest. */
    picco_lock_dash_line(line, sizeof(line), 3,
                         "Caf\xe9 society opens today", 90,
                         false, false, -1, NULL, 0);
    CHECK(strstr(line, "Caf society opens today"));
    picco_lock_dash_line(line, sizeof(line), 0, NULL, 90,
                         false, false, 40, "Caf\xe9 Tales", 0);
    CHECK(strstr(line, "40% through Caf Tales"));
    /* Invisible-only headline/title must not dangle at
     * "First:" / "through": fall to the next line instead. */
    picco_lock_dash_line(line, sizeof(line), 3,
                         "\xe2\x80\x8b\xef\xbb\xbf", 90,
                         false, false, -1, NULL, 0);
    CHECK(strstr(line, "waiting in Dash News"));
    picco_lock_dash_line(line, sizeof(line), 0, NULL, 90,
                         false, false, 40, "\xc2\xa0\xe2\x80\x8b", 0);
    CHECK(strstr(line, "all caught up"));
    /* NBSP padding around a real headline still shows it. */
    picco_lock_dash_line(line, sizeof(line), 3,
                         "\xc2\xa0 Big story ", 90,
                         false, false, -1, NULL, 0);
    CHECK(strstr(line, "First: Big story"));

    if (failures) printf("%d failures\n", failures);
    else printf("all lockcards tests passed\n");
    return failures ? 1 : 0;
}
