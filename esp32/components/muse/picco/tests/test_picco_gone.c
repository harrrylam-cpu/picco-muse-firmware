/* Host tests for picco_gone.h. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_gone.c -o /tmp/t && /tmp/t
 */
#include "picco_gone.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* FAT is case-insensitive: a case-variant manifest path must
     * still match the deleted record, or sync resurrects it. */
    const char *exact = "books/Dune.epub";
    CHECK(picco_gone_line_covers(exact, strlen(exact), "Books/dune.EPUB"));
    CHECK(picco_gone_line_covers(exact, strlen(exact), "books/Dune.epub"));
    CHECK(!picco_gone_line_covers(exact, strlen(exact), "books/Dune2.epub"));
    CHECK(!picco_gone_line_covers(exact, strlen(exact), "books/Dune.epu"));
    CHECK(!picco_gone_line_covers(exact, strlen(exact), "books/Dune.epubx"));

    /* Folder record covers everything inside, any case. */
    const char *folder = "manga/Gantz E/";
    CHECK(picco_gone_line_covers(folder, strlen(folder), "Manga/gantz e/ch1/01.jpg"));
    CHECK(!picco_gone_line_covers(folder, strlen(folder), "manga/Gantz Ex/ch1/01.jpg"));
    CHECK(!picco_gone_line_covers(folder, strlen(folder), "manga/Gantz E"));

    /* Exact-only check: folder record is not an exact match. */
    CHECK(picco_gone_exact(folder, strlen(folder), "MANGA/GANTZ E/"));
    CHECK(!picco_gone_exact(folder, strlen(folder), "manga/Gantz E/ch1"));

    /* Undelete drop rules, case-folded both directions. */
    const char *rel = "Books/DUNE.epub";
    CHECK(picco_gone_drop("books/dune.epub", 15, rel, strlen(rel), true));
    CHECK(picco_gone_drop("books/dune.epub", 15, rel, strlen(rel), false));
    CHECK(!picco_gone_drop("books/", 6, rel, strlen(rel), true));
    CHECK(picco_gone_drop("BOOKS/", 6, rel, strlen(rel), false));
    const char *relfolder = "Manga/Gantz E/";
    CHECK(picco_gone_drop("manga/gantz e/ch1.cbz", 21, relfolder,
                           strlen(relfolder), false));
    CHECK(!picco_gone_drop("manga/gantz e/ch1.cbz", 21, relfolder,
                            strlen(relfolder), true));
    CHECK(!picco_gone_drop("manga/other/ch1.cbz", 19, relfolder,
                            strlen(relfolder), false));

    /* Non-ASCII bytes compare exactly (no locale folding). */
    const char *utf = "books/Caf\xc3\xa9.epub";
    CHECK(picco_gone_line_covers(utf, strlen(utf), "BOOKS/Caf\xc3\xa9.EPUB"));
    CHECK(!picco_gone_line_covers(utf, strlen(utf), "books/Caf\xc3\x89.epub"));

    if (failures) printf("%d failures\n", failures);
    return failures != 0;
}
