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
    /* "Series - 001 - Title": dash-number-dash is a chapter with a
     * title, not one long title with no series/chapter grouping. */
    check("Series - 001 - The Beginning.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "The Beginning", "", "", -1, 100);
    check("Series - 10.5 - Side Title.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "Side Title", "", "", -1, 1050);
    check("[Group] Series - 002 - Next.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "Next", "", "Group", -1, 200);
    /* A year between dashes is title text, not a chapter. */
    check("Series - 1984 - A Retrospective.cbz", NULL,
          PICCO_LIB_KIND_MANGA,
          "", "Series - 1984 - A Retrospective", "", "", -1, -1);
    /* "(Series, Book 2)" / "(Series Book 2)": series + book number,
     * not the author (Calibre/Amazon filename style). */
    check("Author - Title (Series, Book 2).epub", NULL,
          PICCO_LIB_KIND_BOOK,
          "Series", "Title", "Author", "", -1, 200);
    check("Title (Series Book 2).epub", NULL, PICCO_LIB_KIND_BOOK,
          "Series", "Title", "", "", -1, 200);
    check("Title (Series, Book 2.5).epub", NULL, PICCO_LIB_KIND_BOOK,
          "Series", "Title", "", "", -1, 250);
    check("Author - Title (Series #2).epub", NULL, PICCO_LIB_KIND_BOOK,
          "Series", "Title", "Author", "", -1, 200);
    /* Space after '#': common book/manga filename style; used to
     * leave the tag in the title with no series/chapter grouping. */
    check("Series # 2.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 200);
    check("Author - Title (Series # 2).epub", NULL, PICCO_LIB_KIND_BOOK,
          "Series", "Title", "Author", "", -1, 200);
    check("Author - Title (Series # 2.5).epub", NULL, PICCO_LIB_KIND_BOOK,
          "Series", "Title", "Author", "", -1, 250);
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

    /* Guards bundle: long numbers saturate, never leave a stray digit. */
    check("Series - 12345678", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 123456700);
    check("Series Ch 12345678", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 123456700);
    check("Series #12345678", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 123456700);
    /* Books: leading/trailing dash numbers are title text, not chapters,
     * and a numeric side never becomes the author. */
    check("1984 - A Novel.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "1984 - A Novel", "", "", -1, -1);
    check("Some Title - 1984.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Some Title - 1984", "", "", -1, -1);
    check("001 - Title.epub", "Shelf", PICCO_LIB_KIND_BOOK,
          "Shelf", "001 - Title", "", "", -1, -1);
    /* "Special" as a series word vs a trailing extra bucket. */
    check("Special A Ch 1", NULL, PICCO_LIB_KIND_MANGA,
          "Special A", "", "", "", -1, 100);
    check("Series Ch 1 Extra", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, PICCO_LIB_SPECIAL_BASE_X100 + 100);
    /* "<Special> Chapter N" is a special chapter, not a series named
     * "Special": it must bucket (sort after real chapters) and keep
     * the parent series, or it groups/sorts away from its series. */
    check("Special Chapter 5", "Parent Series", PICCO_LIB_KIND_MANGA,
          "Parent Series", "", "", "", -1,
          PICCO_LIB_SPECIAL_BASE_X100 + 500);
    check("Extra Chapter 5", "Parent Series", PICCO_LIB_KIND_MANGA,
          "Parent Series", "", "", "", -1,
          PICCO_LIB_SPECIAL_BASE_X100 + 500);
    check("Series - Special Chapter 5", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, PICCO_LIB_SPECIAL_BASE_X100 + 500);
    check("Special Ch. 5", "Parent Series", PICCO_LIB_KIND_MANGA,
          "Parent Series", "", "", "", -1,
          PICCO_LIB_SPECIAL_BASE_X100 + 500);
    /* UTF-8 truncation: 100 x U+3042 (3 bytes) into title[96] must cut
     * on a character boundary (31 chars = 93 bytes), never mid-sequence. */
    {
        char name[320];
        name[0] = '\0';
        for (int i = 0; i < 100; i++) strcat(name, "\xE3\x81\x82");
        strcat(name, ".epub");
        picco_lib_parsed_t p;
        picco_lib_parse_name(name, NULL, PICCO_LIB_KIND_BOOK, &p);
        CHECK(strlen(p.title) == 93);
        CHECK((unsigned char)p.title[92] == 0x82);
    }
    /* >255-byte basename: extension stripped before truncation. */
    {
        char name[320];
        memset(name, 'a', 300);
        strcpy(name + 300, ".epub");
        picco_lib_parsed_t p;
        picco_lib_parse_name(name, NULL, PICCO_LIB_KIND_BOOK, &p);
        CHECK(strstr(p.title, ".epub") == NULL);
        CHECK(strlen(p.title) == 95);
    }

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
    /* Accent/curly-apostrophe variants of one series group together,
     * like search already folds them: folders from different sources
     * ("Pokemon" vs "Pok\xc3\xa9mon") must not split the series. */
    CHECK(picco_lib_series_id("Pok\xc3\xa9mon") ==
          picco_lib_series_id("Pokemon"));
    CHECK(picco_lib_series_id("Sh\xc5\x8dnen Jump") ==
          picco_lib_series_id("Shonen Jump"));
    CHECK(picco_lib_series_id("Caf\xc3\xa9") ==
          picco_lib_series_id("Cafe"));
    CHECK(picco_lib_series_id("Cafe\xcc\x81") ==  /* decomposed e + acute */
          picco_lib_series_id("Cafe"));
    CHECK(picco_lib_series_id("JoJo\xe2\x80\x99s Bizarre Adventure") ==
          picco_lib_series_id("JoJo's Bizarre Adventure"));
    /* An apostrophe between letters joins, as in search: a source
     * that strips it ("JoJos", "Dont") is the same series. */
    CHECK(picco_lib_series_id("JoJo's Bizarre Adventure") ==
          picco_lib_series_id("JoJos Bizarre Adventure"));
    CHECK(picco_lib_series_id("Don't Toy With Me") ==
          picco_lib_series_id("Dont Toy With Me"));
    CHECK(picco_lib_series_id("Don\xe2\x80\x99t Toy With Me") ==
          picco_lib_series_id("Dont Toy With Me"));
    /* Fullwidth spelling (Japanese-release folders) groups with
     * the ASCII one, digits included. */
    CHECK(picco_lib_series_id("\xef\xbc\xaf\xef\xbd\x8e\xef\xbd\x85 "
                              "\xef\xbc\xb0\xef\xbd\x89\xef\xbd\x85"
                              "\xef\xbd\x83\xef\xbd\x85") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("\xef\xbc\xa4\xef\xbd\x8f\xef\xbd\x8e"
                              "\xef\xbc\x87\xef\xbd\x94") ==
          picco_lib_series_id("Dont"));
    /* Circled/superscript digit spelling groups with the ASCII
     * one, like fullwidth. */
    CHECK(picco_lib_series_id("One Piece \xe2\x91\xa0") ==
          picco_lib_series_id("One Piece 1"));
    CHECK(picco_lib_series_id("Vol \xc2\xb2") ==
          picco_lib_series_id("Vol 2"));
    /* NBSP (U+00A0, C2 A0) is a blank like any space: real metadata
     * uses it, and a series mixing NBSP/space spellings must not
     * split in two, nor lose its author/chapter parse. */
    CHECK(picco_lib_series_id("One\xc2\xa0Piece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("\xc2\xa0One Piece\xc2\xa0") ==
          picco_lib_series_id("One Piece"));
    check("Author\xc2\xa0-\xc2\xa0Title.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Title", "Author", "", -1, -1);
    check("One\xc2\xa0Piece - 001", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 100);
    check("Series\xc2\xa0-\xc2\xa0" "001", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 100);
    /* En/em dash (U+2013/U+2014) is the separator ebook metadata
     * uses: author split must work and no trailing dash may stay
     * in the series (it would split the group). */
    check("Jane Austen \xe2\x80\x93 Pride and Prejudice.epub", NULL,
          PICCO_LIB_KIND_BOOK, "", "Pride and Prejudice",
          "Jane Austen", "", -1, -1);
    check("Jane Austen \xe2\x80\x94 Pride and Prejudice.epub", NULL,
          PICCO_LIB_KIND_BOOK, "", "Pride and Prejudice",
          "Jane Austen", "", -1, -1);
    check("Berserk \xe2\x80\x93 Ch. 364.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Berserk", "", "", "", -1, 36400);
    check("One Piece \xe2\x80\x93 001.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 100);
    /* Raw series names keyed directly (reader fallback) must
     * group en-dash / narrow-NBSP spellings with hyphen/space. */
    CHECK(picco_lib_series_id("Berserk \xe2\x80\x93") ==
          picco_lib_series_id("Berserk"));
    CHECK(picco_lib_series_id("One\xe2\x80\xaf" "Piece") ==
          picco_lib_series_id("One Piece"));
    check("Jane Austen\xe2\x80\xaf-\xe2\x80\xaf"
          "Pride and Prejudice.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Pride and Prejudice", "Jane Austen", "", -1, -1);
    check("One\xe2\x80\xaf" "Piece Ch. 1", NULL,
          PICCO_LIB_KIND_MANGA, "One Piece", "", "", "", -1, 100);
    /* Ideographic space / katakana dot / curly quotes group with
     * the spaced/plain spelling, as in search. */
    CHECK(picco_lib_series_id("One\xe3\x80\x80" "Piece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("One\xe3\x83\xbb" "Piece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("\xe2\x80\x9c" "Dune\xe2\x80\x9d") ==
          picco_lib_series_id("Dune"));
    check("Jane Austen\xe3\x80\x80-\xe3\x80\x80"
          "Pride and Prejudice.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Pride and Prejudice", "Jane Austen", "", -1, -1);
    check("One\xe3\x80\x80" "Piece - 001", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 100);
    /* Line/paragraph separators U+2028/U+2029 and Ogham space
     * U+1680 copied metadata carries are blanks like NBSP:
     * author split must work, no tofu may stay in the series,
     * and the spellings group with the spaced form. */
    check("Frank Herbert\xe2\x80\xa8" "-\xe2\x80\xa8" "Dune.epub",
          NULL, PICCO_LIB_KIND_BOOK, "", "Dune", "Frank Herbert",
          "", -1, -1);
    check("Frank Herbert\xe1\x9a\x80" "-\xe1\x9a\x80" "Dune.epub",
          NULL, PICCO_LIB_KIND_BOOK, "", "Dune", "Frank Herbert",
          "", -1, -1);
    check("One\xe2\x80\xa9" "Piece Vol.2", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", 200, -1);
    CHECK(picco_lib_series_id("One\xe1\x9a\x80" "Piece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("One\xe2\x80\xa8" "Piece") ==
          picco_lib_series_id("One Piece"));
    /* Invisible blanks (zero-width space U+200B, BOM U+FEFF, soft
     * hyphen U+00AD) copied metadata carries: group with the spaced
     * spelling and never stay in the parsed series/title. */
    CHECK(picco_lib_series_id("One\xe2\x80\x8b" "Piece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("\xef\xbb\xbf" "Dune") ==
          picco_lib_series_id("Dune"));
    CHECK(picco_lib_series_id("Dune\xc2\xad" "Messiah") ==
          picco_lib_series_id("Dune Messiah"));
    check("One\xe2\x80\x8b" "Piece Ch. 1", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 100);
    check("\xef\xbb\xbf" "Dune.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Dune", "", "", -1, -1);
    /* Bidi marks/controls (LRM U+200E, isolates U+2066/U+2069)
     * copied metadata carries: group with the plain spelling and
     * never stay in the parsed series/title. */
    CHECK(picco_lib_series_id("One\xe2\x80\x8e" "Piece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("\xe2\x80\x8f" "Dune") ==
          picco_lib_series_id("Dune"));
    check("One\xe2\x81\xa6" "Piece\xe2\x81\xa9 Ch. 1", NULL,
          PICCO_LIB_KIND_MANGA, "One Piece", "", "", "", -1, 100);
    check("\xe2\x80\x8e" "Dune.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Dune", "", "", -1, -1);
    /* Invisible operators/selectors (U+2061-2064, deprecated
     * U+206A-206F, Arabic mark U+061C, variation selectors
     * U+FE00-FE0F, interlinear anchors U+FFF9-FFFB): group with
     * the plain spelling and never stay in series/title. */
    CHECK(picco_lib_series_id("One\xe2\x81\xa1" "Piece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("\xd8\x9c" "Dune") ==
          picco_lib_series_id("Dune"));
    CHECK(picco_lib_series_id("Dune\xef\xbf\xbb") ==
          picco_lib_series_id("Dune"));
    check("One\xef\xb8\x8f" "Piece\xe2\x81\xaf Ch. 1", NULL,
          PICCO_LIB_KIND_MANGA, "One Piece", "", "", "", -1, 100);
    check("\xef\xbf\xb9" "Dune.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Dune", "", "", -1, -1);
    /* Control chars copied metadata carries: whitespace controls
     * and NEL are blanks, other C0/DEL/C1 drop, so the parsed
     * series/title group with the plain spelling. */
    CHECK(picco_lib_series_id("One\nPiece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("One\xc2\x85" "Piece") ==
          picco_lib_series_id("One Piece"));
    CHECK(picco_lib_series_id("One\xc2\x9b" "Piece") ==
          picco_lib_series_id("One Piece"));
    check("One\x7f" "Piece Ch. 1", NULL, PICCO_LIB_KIND_MANGA,
          "OnePiece", "", "", "", -1, 100);
    check("\x01" "Dune.epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Dune", "", "", -1, -1);
    check("One\nPiece Ch. 1", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 100);
    /* A name ending in a truncated UTF-8 sequence (E2 80, no third
     * byte) must not read past the name: the tail drops. */
    check("Series \xe2\x80", NULL, PICCO_LIB_KIND_MANGA,
          "", "Series", "", "", -1, -1);
    /* Folding must not merge different series. */
    CHECK(picco_lib_series_id("Caf\xc3\xa9") !=
          picco_lib_series_id("Cafes"));
    CHECK(picco_lib_series_id("Dune") !=
          picco_lib_series_id("Dune Messiah"));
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

    /* Range bundles group with their series; dash-title survives. */
    check("Series Ch 1-3.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 100);
    check("Series Vol.1-2.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", 100, -1);
    check("Series #1-3.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 100);
    check("Series Ch 1 - Dawn.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "Dawn", "", "", -1, 100);
    /* Titled chapter in its series folder: parent is the series,
     * remainder is the chapter title (was: title became series). */
    check("Vol.01 Ch.0001 - Zebra Title", "One Piece",
          PICCO_LIB_KIND_MANGA, "One Piece", "Zebra Title", "", "",
          100, 100);
    check("One Piece Ch. 1100 - The Island", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "The Island", "", "", -1, 110000);
    check("Ch.0001 Zebra Title", "One Piece", PICCO_LIB_KIND_MANGA,
          "One Piece", "Zebra Title", "", "", -1, 100);
    /* Bracketed markers/specials are not group/author tags. */
    check("Series [Vol.01].cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", 100, -1);
    check("Series (Vol.1).cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", 100, -1);
    check("Series [Ch.1].cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 100);
    /* Leading Special/Extra is a series name, not a bucket. */
    check("Special A", NULL, PICCO_LIB_KIND_MANGA,
          "", "Special A", "", "", -1, -1);
    check("Extra Ordinary Ch 1", NULL, PICCO_LIB_KIND_MANGA,
          "Extra Ordinary", "", "", "", -1, 100);
    /* Dash range bundles take the first chapter. */
    check("Series - 001-003.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 100);
    check("Series 001-003.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "", "", "", -1, 100);
    /* Ordinal title is not a range tail. */
    check("Series Ch 1 - 2nd Part.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "2nd Part", "", "", -1, 100);
    /* Book volume: author split before the marker. */
    check("Author - Series Vol.1.epub", NULL, PICCO_LIB_KIND_BOOK,
          "Series", "", "Author", "", 100, -1);
    /* Parentheticals that are not (Series #n) stay in the title. */
    check("Title (C# Programming).epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Title (C# Programming)", "", "", -1, -1);
    check("Dune (Deluxe Edition).epub", NULL, PICCO_LIB_KIND_BOOK,
          "", "Dune", "", "", -1, -1);
    /* Non-Latin bare trailing chapter. */
    check("\xe3\x82\xb7\xe3\x83\xaa\xe3\x83\xbc\xe3\x82\xba 001", NULL,
          PICCO_LIB_KIND_MANGA,
          "\xe3\x82\xb7\xe3\x83\xaa\xe3\x83\xbc\xe3\x82\xba", "",
          "", "", -1, 100);

    /* Split chapters ("Ch. 100a"/"100b", common scanlation naming):
     * the glued letter is part of the chapter number, not series
     * text — it used to make series "One Piece a"/"One Piece b",
     * splitting each half into its own group away from the series.
     * The letter orders in the hundredths (100 < 100a < 100b < 101)
     * so the halves sort in reading order and label distinctly. */
    check("One Piece Ch. 100a.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 10001);
    check("One Piece Ch. 100b - Dawn.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "Dawn", "", "", -1, 10002);
    check("One Piece Chapter 100A.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 10001);
    check("Ch. 100a.cbz", "One Piece", PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 10001);
    check("One Piece - 100a.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 10001);
    check("One Piece 100a.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "One Piece", "", "", "", -1, 10001);
    check("100a - Dawn.cbz", "One Piece", PICCO_LIB_KIND_MANGA,
          "One Piece", "Dawn", "", "", -1, 10001);
    check_label("One Piece Ch. 100a.cbz", NULL, PICCO_LIB_KIND_MANGA,
                "Ch. 100.01");
    /* A glued word is not a suffix: ordinals and titles stay text. */
    check("Series Ch 1 - 2nd Part.cbz", NULL, PICCO_LIB_KIND_MANGA,
          "Series", "2nd Part", "", "", -1, 100);

    /* Listable rows: junk never lists, books always do. */
    CHECK(!picco_lib_listable("cover.jpg", false));
    CHECK(!picco_lib_listable("COVER.PNG", false));
    CHECK(!picco_lib_listable("Thumbs.db", false));
    CHECK(!picco_lib_listable("desktop.ini", false));
    CHECK(!picco_lib_listable("metadata.opf", false));
    CHECK(!picco_lib_listable("Book.epub.part", false));
    CHECK(!picco_lib_listable("Book.epub.PART", false));
    CHECK(!picco_lib_listable("001.jpg", false));
    CHECK(!picco_lib_listable("015.jxl", false));   /* page, not a row */
    CHECK(picco_lib_listable("cover.jpg", true));   /* a folder is a row */
    CHECK(picco_lib_listable("Dune.epub", false));
    CHECK(picco_lib_listable("notes.md", false));
    CHECK(picco_lib_listable("Chapter 001", false)); /* extensionless */
    CHECK(picco_lib_listable("Vol.01", false));
    CHECK(!picco_lib_listable(".hidden.epub", false));
    CHECK(!picco_lib_listable("._Dune.epub", false));  /* AppleDouble */
    CHECK(!picco_lib_listable("", false));
    CHECK(!picco_lib_listable(NULL, false));

    /* Cover-art classifier (badge counting): art beside chapter
     * subfolders must not make the series folder one chapter. */
    CHECK(picco_lib_cover_art("cover.jpg"));
    CHECK(picco_lib_cover_art("COVER.PNG"));
    CHECK(picco_lib_cover_art("Cover-1.jpg"));
    CHECK(picco_lib_cover_art("cover2.jpg"));
    CHECK(picco_lib_cover_art("folder.jpg"));
    CHECK(picco_lib_cover_art("poster.png"));
    CHECK(picco_lib_cover_art("front.jpg"));
    CHECK(picco_lib_cover_art("thumb_01.jpg"));
    CHECK(picco_lib_cover_art("/sdcard/manga/S/cover.jpg"));
    CHECK(!picco_lib_cover_art("coverage.jpg"));  /* a page */
    CHECK(!picco_lib_cover_art("001.jpg"));
    CHECK(!picco_lib_cover_art("cover"));         /* no separator */
    CHECK(!picco_lib_cover_art(""));
    CHECK(!picco_lib_cover_art(NULL));

    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("all picco_library tests passed\n");
    return 0;
}
