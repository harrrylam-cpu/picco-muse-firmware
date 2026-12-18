/* Host tests for picco_library.c. Not built into the firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_library.c ../picco_library.c -o /tmp/t && /tmp/t
 */
#include "picco_library.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static void check(const char *name, const char *parent, picco_lib_kind_t kind,
                  const char *series, const char *title, const char *author,
                  const char *group, int vol, int ch)
{
    picco_lib_parsed_t p;
    picco_lib_parse_name(name, parent, kind, &p);
    if (strcmp(p.series, series) || strcmp(p.title, title) ||
        strcmp(p.author, author) || strcmp(p.group, group) ||
        p.vol_x100 != vol || p.chapter_x100 != ch) {
        printf("FAIL %s\n  got  series='%s' title='%s' author='%s' group='%s' vol=%d ch=%d\n"
               "  want series='%s' title='%s' author='%s' group='%s' vol=%d ch=%d\n",
               name, p.series, p.title, p.author, p.group, p.vol_x100,
               p.chapter_x100, series, title, author, group, vol, ch);
        failures++;
    }
}

static void check_label(const char *name, const char *parent,
                        picco_lib_kind_t kind, const char *want)
{
    picco_lib_parsed_t p;
    picco_lib_parse_name(name, parent, kind, &p);
    char label[48];
    bool ok = picco_lib_chapter_label(&p, label, sizeof(label));
    if (!want) {
        if (ok) {
            printf("FAIL label %s: got '%s', want none\n", name, label);
            failures++;
        }
        return;
    }
    if (!ok || strcmp(label, want)) {
        printf("FAIL label %s: got '%s', want '%s'\n", name, label, want);
        failures++;
    }
}

int main(void)
{
    /* Harry's actual chapter folder, inside its series folder. */
    check("Vol.01 Ch.0001 (en) [Jaimini's Box, Black Cat]", "Gantz Color Ban",
          PICCO_LIB_KIND_MANGA, "Gantz Color Ban", "", "",
          "Jaimini's Box, Black Cat", 100, 100);
    check("Gantz Color Ban - 010.5", NULL, PICCO_LIB_KIND_MANGA,
          "Gantz Color Ban", "", "", "", -1, 1050);
    check("[Group] Series - 001", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "Group", -1, 100);
    check("Series #2.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 200);
    check("001 - Title", "Some Series", PICCO_LIB_KIND_MANGA,
          "Some Series", "Title", "", "", -1, 100);
    check("Author - Title (Series #2).epub", NULL, PICCO_LIB_KIND_BOOK,
          "Series", "Title", "Author", "", -1, 200);
    check("Some Book.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Some Book", "", "", -1, -1);
    check("No Digits At All", NULL, PICCO_LIB_KIND_MANGA,
          "", "No Digits At All", "", "", -1, -1);

    /* Design-doc patterns. */
    check("Volume 1 - Chapter 1.5", "Series", PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", 100, 150);
    check("v01 c001", "Series", PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", 100, 100);
    check("Series 001.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 100);
    check("Series - Ch 001 [Group]", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "Group", -1, 100);
    check("Title - Author ( WeLib.gl).epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Author", "Title", "", -1, -1); /* filename order wins; EPUB metadata will override later */
    check("Series - Extra", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, PICCO_LIB_SPECIAL_BASE_X100);
    check("Series - Omake 2", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, PICCO_LIB_SPECIAL_BASE_X100 + 200);
    check("/sdcard/manga/Gantz/Vol.02 Ch.0010 (en) [Group]", "Gantz",
          PICCO_LIB_KIND_MANGA, "Gantz", "", "", "Group", 200, 1000);

    /* Shelf hint matters: bare trailing number is a chapter only for manga. */
    check("Catch 22.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Catch 22", "", "", -1, -1);
    /* Generic parent folders never become a series. */
    check("Some Book.epub", "books", PICCO_LIB_KIND_BOOK,
          "", "Some Book", "", "", -1, -1);
    /* A plain chapter folder in a series folder. */
    check("Chapter 12", "Berserk", PICCO_LIB_KIND_MANGA,
          "Berserk", "", "", "", -1, 1200);

    /* Regression: bare numeric chapter folder takes parent as series. */
    check("001", "Gantz", PICCO_LIB_KIND_MANGA, "Gantz", "", "", "", -1, 100);
    check("010.5", "Gantz", PICCO_LIB_KIND_MANGA, "Gantz", "", "", "", -1, 1050);
    check("001", NULL, PICCO_LIB_KIND_MANGA, "", "001", "", "", -1, -1);
    /* Regression: specials are manga-only. */
    check("A Special Day.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "A Special Day", "", "", -1, -1);
    /* Regression: glued long markers; letter continuation still rejected. */
    check("Gantz Chapter12", NULL, PICCO_LIB_KIND_MANGA,
          "Gantz", "", "", "", -1, 1200);
    check("Gantz Volume2", NULL, PICCO_LIB_KIND_MANGA,
          "Gantz", "", "", "", 200, -1);
    check("Volcano Tales", NULL, PICCO_LIB_KIND_MANGA,
          "", "Volcano Tales", "", "", -1, -1);
    /* Book in a series folder groups under it without an author split. */
    check("Dune Messiah.epub", "Dune", PICCO_LIB_KIND_BOOK,
          "Dune", "Dune Messiah", "", "", -1, -1);

    check_label("Vol.01 Ch.0001 (en) [Group]", "Gantz", PICCO_LIB_KIND_MANGA,
                "Vol. 1 Ch. 1");
    check_label("Series - 010.5", NULL, PICCO_LIB_KIND_MANGA, "Ch. 10.5");
    check_label("Series - Extra", NULL, PICCO_LIB_KIND_MANGA, "Extra");
    check_label("Some Book.epub", NULL, PICCO_LIB_KIND_BOOK, NULL);

    /* Series grouping key: case/punctuation/leading-the insensitive. */
    if (picco_lib_series_id("The Gantz: Color Ban!") !=
        picco_lib_series_id("gantz color ban")) {
        printf("FAIL series_id normalization\n");
        failures++;
    }
    if (picco_lib_series_id("") != 0) {
        printf("FAIL series_id empty\n");
        failures++;
    }
    /* English tag flag. */
    {
        picco_lib_parsed_t p;
        picco_lib_parse_name("Vol.01 Ch.0001 (en) [Group]", "Gantz",
                             PICCO_LIB_KIND_MANGA, &p);
        if (!(p.flags & PICCO_LIB_F_LANG_EN) ||
            !(p.flags & PICCO_LIB_F_HAS_SERIES) ||
            !(p.flags & PICCO_LIB_F_HAS_VOL) ||
            !(p.flags & PICCO_LIB_F_HAS_CHAPTER)) {
            printf("FAIL flags %u\n", p.flags);
            failures++;
        }
    }

    /* First/Latest paging jumps (earliest-first chapter lists). */
    CHECK(picco_lib_page_first(500, 9) == 0);
    CHECK(picco_lib_page_latest(500, 9) == 495);
    CHECK(picco_lib_page_latest(9, 9) == 0);
    CHECK(picco_lib_page_latest(10, 9) == 9);
    CHECK(picco_lib_page_latest(0, 9) == 0);
    CHECK(picco_lib_page_latest(500, 8) == 496);
    CHECK(picco_lib_page_latest(500, 0) == 0);

    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("all picco_library tests passed\n");
    return 0;
}
