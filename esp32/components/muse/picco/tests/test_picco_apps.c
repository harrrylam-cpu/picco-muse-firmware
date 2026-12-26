/* Host tests: Apps-grid helpers.
 * cc -Wall -Wextra -Werror test_picco_apps.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_apps.h"

int main(void)
{
    /* filenames */
    assert(picco_app_file_name("weather.json"));
    assert(picco_app_file_name("Weather.JSON"));
    assert(picco_app_file_name("a.Json"));
    assert(!picco_app_file_name(".hidden.json"));
    assert(!picco_app_file_name(".json"));
    assert(!picco_app_file_name("weather.json.bak"));
    assert(!picco_app_file_name("weatherjson"));
    assert(!picco_app_file_name("timer.json"));
    assert(!picco_app_file_name("Timer.JSON"));
    assert(!picco_app_file_name("stopwatch.json"));
    assert(!picco_app_file_name("focus-timer.json"));
    assert(picco_app_file_name("my-timer.json"));
    assert(!picco_app_file_name(NULL));
    assert(!picco_app_file_name(""));
    /* Debloat: hub-merged types + seeded builtins */
    assert(picco_app_hub_type("timer"));
    assert(picco_app_hub_type("stopwatch"));
    assert(picco_app_hub_type("quotes"));
    assert(picco_app_hub_type("flashcards"));
    assert(!picco_app_hub_type("checklist"));
    assert(!picco_app_hub_type(NULL));
    assert(picco_app_builtin_file("spanish-verbs.json"));
    assert(picco_app_builtin_file("Spanish-Verbs.JSON"));
    assert(picco_app_builtin_file("weather.json"));
    assert(!picco_app_builtin_file("my-app.json"));
    assert(!picco_app_builtin_file(NULL));

    /* Play hub most-used: stable ties */
    {
        uint16_t counts[5] = {3, 9, 9, 0, 3};
        int order[5];
        picco_hub_most_used_order(counts, 5, order);
        assert(order[0] == 1 && order[1] == 2 && order[2] == 0 &&
               order[3] == 4 && order[4] == 3);
        picco_hub_most_used_order(counts, 0, order);
        picco_hub_most_used_order(NULL, 5, order);
    }

    /* tile order */
    assert(picco_app_name_cmp("apple", "Banana") < 0);
    assert(picco_app_name_cmp("Banana", "apple") > 0);
    assert(picco_app_name_cmp("app", "apple") < 0);
    assert(picco_app_name_cmp("same", "same") == 0);
    assert(picco_app_name_cmp("Same", "same") != 0);   /* total order */
    assert(picco_app_name_cmp(NULL, "a") < 0);

    /* identity is fold-equal, unlike cmp's exact tiebreak */
    assert(picco_app_name_eq("Weather.JSON", "weather.json"));
    assert(picco_app_name_eq("briefing", "Briefing"));
    assert(picco_app_name_eq("tetris", "Tetris"));
    assert(picco_app_name_eq("same", "same"));
    assert(picco_app_name_eq("", ""));
    assert(!picco_app_name_eq("app", "apple"));
    assert(!picco_app_name_eq("apple", "app"));
    assert(!picco_app_name_eq("weather.json", "weather2.json"));
    assert(!picco_app_name_eq(NULL, "a"));
    assert(picco_app_name_eq(NULL, ""));

    /* top-level string extraction */
    char out[48];
    assert(picco_app_json_string(
        "{\"type\":\"checklist\",\"name\":\"Morning\"}",
        "name", out, sizeof(out)) && strcmp(out, "Morning") == 0);
    /* a "name" inside a string value must not impersonate the key */
    assert(picco_app_json_string(
        "{\"desc\":\"the \\\"name\\\": \\\"Fake\\\" field\","
        "\"name\":\"Real\"}",
        "name", out, sizeof(out)) && strcmp(out, "Real") == 0);
    /* nor one in a nested object */
    assert(picco_app_json_string(
        "{\"meta\":{\"name\":\"Nested\"},\"name\":\"Top\"}",
        "name", out, sizeof(out)) && strcmp(out, "Top") == 0);
    /* key as a value, then the real key */
    assert(picco_app_json_string(
        "{\"type\":\"name\",\"name\":\"After\"}",
        "name", out, sizeof(out)) && strcmp(out, "After") == 0);
    /* escapes: newline/tab become spaces, quote/backslash/slash real */
    assert(picco_app_json_string(
        "{\"name\":\"a\\nb\\tc\\\"d\\\\e\\/f\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "a b c\"d\\e/f") == 0);
    /* \u decoding, incl. CJK and a surrogate pair */
    assert(picco_app_json_string(
        "{\"name\":\"caf\\u00e9 \\u65e5\\u672c \\ud83d\\ude00\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "caf\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac "
                    "\xf0\x9f\x98\x80") == 0);
    /* lone surrogate becomes ?, not invalid UTF-8 */
    assert(picco_app_json_string("{\"name\":\"x\\ud83dy\"}",
                                 "name", out, sizeof(out)) &&
           strcmp(out, "x?y") == 0);
    /* BOM before the object is skipped over */
    assert(picco_app_json_string("\xef\xbb\xbf{\"name\":\"BOM\"}",
                                 "name", out, sizeof(out)) &&
           strcmp(out, "BOM") == 0);
    /* invisible blanks (raw or \u-escaped) draw tofu on tiles:
     * NBSP/narrow NBSP read as a space, ZWSP/BOM/word-joiner/
     * soft-hyphen drop; ZWNJ/ZWJ are real joiners and stay */
    assert(picco_app_json_string(
        "{\"name\":\"Morning\\u00a0Routine\\u200b\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "Morning Routine") == 0);
    assert(picco_app_json_string(
        "{\"name\":\"\xef\xbb\xbfNotes\xc2\xa0" "App\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "Notes App") == 0);
    assert(picco_app_json_string(
        "{\"name\":\"a\\u202fb\\u2060c\\u00add\"}",
        "name", out, sizeof(out)) && strcmp(out, "a bcd") == 0);
    assert(picco_app_json_string(
        "{\"name\":\"x\\u200cy\\u200dz\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "x\xe2\x80\x8c" "y\xe2\x80\x8d" "z") == 0);
    /* a blank-only name is no name: filename fallback must win */
    assert(!picco_app_json_string("{\"name\":\"\\u200b\\ufeff\"}",
                                  "name", out, sizeof(out)));
    /* and a padded type still matches its hub */
    assert(picco_app_json_string("{\"type\":\"timer\\u200b\"}",
                                 "type", out, sizeof(out)) &&
           picco_app_hub_type(out));
    /* NBSP/space edge padding trims too: " Briefing " dodged the
     * Briefing hide, "timer " missed its hub, " Tetris" never
     * numbered against the builtin. Inner spaces stay. */
    assert(picco_app_json_string(
        "{\"name\":\"\\u00a0Briefing\\u00a0\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "Briefing") == 0 &&
        picco_app_name_eq(out, "Briefing"));
    assert(picco_app_json_string("{\"type\":\"\\ttimer \"}",
                                 "type", out, sizeof(out)) &&
           picco_app_hub_type(out));
    assert(picco_app_json_string("{\"name\":\"  Morning  Routine  \"}",
                                 "name", out, sizeof(out)) &&
           strcmp(out, "Morning  Routine") == 0);
    /* typographic/ideographic spaces and bidi marks are invisible
     * blanks too (raw or \u-escaped): an ideographic-space-only
     * name shadowed the filename fallback with a blank tile,
     * "Briefing<ideographic>" dodged the Briefing hide, an
     * em-space-padded type missed its hub, and an LRM-only name
     * drew tofu instead of falling back */
    assert(!picco_app_json_string("{\"name\":\"\\u3000\\u2003\"}",
                                  "name", out, sizeof(out)));
    assert(!picco_app_json_string(
        "{\"name\":\"\xe3\x80\x80\xe2\x80\x8e\"}",
        "name", out, sizeof(out)));
    assert(picco_app_json_string(
        "{\"name\":\"Briefing\\u3000\"}",
        "name", out, sizeof(out)) &&
        picco_app_name_eq(out, "Briefing"));
    assert(picco_app_json_string(
        "{\"type\":\"\xe2\x80\x83" "timer\xe2\x80\x8f\"}",
        "type", out, sizeof(out)) && picco_app_hub_type(out));
    assert(picco_app_json_string(
        "{\"name\":\"Morning\\u2003Routine\\u202a\\u2066x\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "Morning Routinex") == 0);
    assert(picco_app_json_string(
        "{\"name\":\"a\\u205fb\\u180ec\"}",
        "name", out, sizeof(out)) && strcmp(out, "a bc") == 0);
    /* DEL/C1 controls are the same class (raw or \u-escaped): a
     * NEL/DEL-only name counted as a name and shadowed the
     * filename fallback with a blank tile, "Briefing<NEL>"
     * dodged the Briefing hide, "timer<CSI>" missed its hub.
     * NEL is a line break, so it reads as a space. */
    assert(!picco_app_json_string("{\"name\":\"\\u0085\\u007f\"}",
                                  "name", out, sizeof(out)));
    assert(!picco_app_json_string(
        "{\"name\":\"\xc2\x9b\x7f\"}", "name", out, sizeof(out)));
    assert(picco_app_json_string(
        "{\"name\":\"Briefing\\u0085\"}",
        "name", out, sizeof(out)) &&
        picco_app_name_eq(out, "Briefing"));
    assert(picco_app_json_string(
        "{\"type\":\"timer\\u009b\"}",
        "type", out, sizeof(out)) && picco_app_hub_type(out));
    assert(picco_app_json_string(
        "{\"name\":\"Foo\xc2\x85" "Bar\x7f" "Baz\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "Foo BarBaz") == 0);

    /* Ogham space + LS/PS were the blanks this table missed
     * (comics/Reddit/MangaDex already fold them): they drew tofu
     * in tile names, an Ogham/LS-only name shadowed the filename
     * fallback, and "timer<Ogham>" missed its hub. Raw and
     * \u-escaped both read as a space. */
    assert(!picco_app_json_string(
        "{\"name\":\"\\u1680\\u2028\\u2029\"}",
        "name", out, sizeof(out)));
    assert(!picco_app_json_string(
        "{\"name\":\"\xe1\x9a\x80\xe2\x80\xa8\xe2\x80\xa9\"}",
        "name", out, sizeof(out)));
    assert(picco_app_json_string(
        "{\"name\":\"Morning\\u1680Routine\\u2028x\\u2029y\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "Morning Routine x y") == 0);
    assert(picco_app_json_string(
        "{\"name\":\"Morning\xe1\x9a\x80" "Routine\xe2\x80\xa8" "x\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "Morning Routine x") == 0);
    assert(picco_app_json_string(
        "{\"type\":\"timer\\u1680\"}", "type", out, sizeof(out)) &&
        picco_app_hub_type(out));
    assert(picco_app_json_string(
        "{\"type\":\"\xe2\x80\xa9timer\"}", "type", out, sizeof(out)) &&
        picco_app_hub_type(out));

    /* Invisible operators/selectors (lock cards/Reddit/MangaDex
     * already drop them): U+2061-2064, deprecated U+206A-206F,
     * Arabic mark U+061C, variation selectors U+FE00-FE0F and
     * interlinear anchors U+FFF9-FFFB drew tofu in tile names, an
     * operator/selector-only name shadowed the filename fallback,
     * "timer<061C>" missed its hub, "Briefing<anchor>" dodged the
     * Briefing hide. Raw and \u-escaped both drop; ZWNJ/ZWJ stay. */
    assert(!picco_app_json_string(
        "{\"name\":\"\\u2061\\ufe0f\"}", "name", out, sizeof(out)));
    assert(!picco_app_json_string(
        "{\"name\":\"\xe2\x81\xa1\xef\xb8\x8f\"}",
        "name", out, sizeof(out)));
    assert(picco_app_json_string(
        "{\"type\":\"timer\\u061c\"}", "type", out, sizeof(out)) &&
        picco_app_hub_type(out));
    assert(picco_app_json_string(
        "{\"name\":\"Briefing\xef\xbf\xb9\"}",
        "name", out, sizeof(out)) &&
        picco_app_name_eq(out, "Briefing"));
    assert(picco_app_json_string(
        "{\"name\":\"a\\u206ab\\ufffac\\u2064d\"}",
        "name", out, sizeof(out)) && strcmp(out, "abcd") == 0);
    assert(picco_app_json_string(
        "{\"name\":\"a\xd8\x9c" "b\xe2\x81\xaf" "c\xef\xb8\x80" "d\"}",
        "name", out, sizeof(out)) && strcmp(out, "abcd") == 0);
    assert(picco_app_json_string(
        "{\"name\":\"a\\u200cb\\u200dc\"}",
        "name", out, sizeof(out)) &&
        strcmp(out, "a\xe2\x80\x8c" "b\xe2\x80\x8d" "c") == 0);

    /* failures leave out untouched */
    strcpy(out, "keep");
    assert(!picco_app_json_string("{\"name\":\"\"}",
                                  "name", out, sizeof(out)));
    assert(!picco_app_json_string("{\"name\":\"   \"}",
                                  "name", out, sizeof(out)));
    assert(!picco_app_json_string("{\"name\":42}",
                                  "name", out, sizeof(out)));
    assert(!picco_app_json_string("{\"name\":\"unterminated}",
                                  "name", out, sizeof(out)));
    assert(!picco_app_json_string("{\"name\":\"bad\\xescape\"}",
                                  "name", out, sizeof(out)));
    assert(!picco_app_json_string("{\"name\":\"bad\\u12\"}",
                                  "name", out, sizeof(out)));
    assert(!picco_app_json_string("{\"other\":\"x\"}",
                                  "name", out, sizeof(out)));
    assert(strcmp(out, "keep") == 0);
    /* whole-or-nothing on size: exact fit ok, one over refused */
    char small[6];
    assert(picco_app_json_string("{\"type\":\"timer\"}",
                                 "type", small, sizeof(small)) &&
           strcmp(small, "timer") == 0);
    /* padding doesn't count against the cap once trimmed */
    assert(picco_app_json_string("{\"type\":\" timer \"}",
                                 "type", small, sizeof(small)) &&
           strcmp(small, "timer") == 0);
    strcpy(small, "keep");
    assert(!picco_app_json_string("{\"type\":\"timers\"}",
                                  "type", small, sizeof(small)) &&
           strcmp(small, "keep") == 0);
    assert(!picco_app_json_string(NULL, "name", out, sizeof(out)));
    assert(!picco_app_json_string("{}", NULL, out, sizeof(out)));

    /* checklist marks past the old 32 cap */
    uint64_t checks = (1ull << 0) | (1ull << 32) | (1ull << 63);
    assert(picco_app_checks_done(checks, 64) == 3);
    assert(picco_app_checks_done(checks, 32) == 1);
    assert(picco_app_checks_done(checks, 200) == 3);   /* capped */
    assert(picco_app_checks_done(0, 10) == 0);
    assert(picco_app_checks_done(~0ull, 0) == 0);

    /* quote of the day */
    assert(picco_app_quote_idx(0, 7) == 0);
    assert(picco_app_quote_idx(8, 7) == 1);
    assert(picco_app_quote_idx(12345, 0) == 0);
    assert(picco_app_quote_idx(12345, -3) == 0);

    /* app state: strict, torn falls back to .bak */
    uint64_t ck = 99;
    int ix = 99;
    assert(picco_app_state_parse("5 3\n", &ck, &ix) && ck == 5 && ix == 3);
    assert(picco_app_state_parse("18446744073709551615 100000\n", &ck, &ix) &&
           ck == UINT64_MAX && ix == 100000);
    assert(picco_app_state_parse("0 -4\n", &ck, &ix) && ck == 0 && ix == 0);
    assert(picco_app_state_parse("7 999999999\n", &ck, &ix) && ix == 100000);
    assert(!picco_app_state_parse("123abc 1\n", &ck, &ix));
    assert(!picco_app_state_parse("-1 1\n", &ck, &ix));
    assert(!picco_app_state_parse("18446744073709551616 1\n", &ck, &ix));
    assert(!picco_app_state_parse("5\n", &ck, &ix));
    assert(!picco_app_state_parse("5 3 junk\n", &ck, &ix));
    assert(!picco_app_state_parse("", &ck, &ix));
    assert(!picco_app_state_parse(NULL, &ck, &ix));

    /* grid Down: a partial last row must not strand the focus.
     * 18 apps: focus 14/15 (bottom row, page 1) used to stick
     * even though apps 16/17 sit on the next page. */
    assert(picco_app_grid_down(0, 18, 4) == 4);
    assert(picco_app_grid_down(12, 18, 4) == 16);
    assert(picco_app_grid_down(14, 18, 4) == 17);
    assert(picco_app_grid_down(15, 18, 4) == 17);
    assert(picco_app_grid_down(2, 6, 4) == 5);
    assert(picco_app_grid_down(16, 18, 4) == 16);  /* last row: stay */
    assert(picco_app_grid_down(5, 6, 4) == 5);
    assert(picco_app_grid_down(0, 0, 4) == -1);
    assert(picco_app_grid_down(-1, 6, 4) == -1);
    assert(picco_app_grid_down(99, 6, 4) == 5);    /* stale focus clamps */

    printf("all apps tests passed\n");
    return 0;
}
