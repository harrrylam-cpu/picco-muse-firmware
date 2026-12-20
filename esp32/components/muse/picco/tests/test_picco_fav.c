/* Host tests for picco_fav.h. Not built into the firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_fav.c -o /tmp/t && /tmp/t
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "picco_fav.h"

int main(void)
{
    /* Line cleaning: BOM, blanks, CRLF. */
    char line[64];
    strcpy(line, "\xEF\xBB\xBF  /sdcard/books/A.epub \t\r\n");
    assert(strcmp(picco_fav_line_clean(line), "/sdcard/books/A.epub") == 0);
    strcpy(line, "   \r\n");
    assert(picco_fav_line_clean(line)[0] == '\0');
    strcpy(line, "/sdcard/manga/One Piece/Ch 1");
    assert(strcmp(picco_fav_line_clean(line),
                  "/sdcard/manga/One Piece/Ch 1") == 0);
    assert(picco_fav_line_clean(NULL) == NULL);

    /* Valid pins. */
    assert(picco_fav_path_valid("/sdcard/books/A.epub"));
    assert(picco_fav_path_valid("/sdcard/manga/One Piece/Vol.01 Ch.0001"));
    assert(picco_fav_path_valid("/sdcard/manga/One Piece/"));
    /* Rejected: state, traversal, hidden, other roots, bare library. */
    assert(!picco_fav_path_valid("/sdcard/.picco_state/favorites.txt"));
    assert(!picco_fav_path_valid("/sdcard/books/../.picco_state/x"));
    assert(!picco_fav_path_valid("/sdcard/books/.hidden.epub"));
    assert(!picco_fav_path_valid("/sdcard/news/a.txt"));
    assert(!picco_fav_path_valid("/sdcard/books"));
    assert(!picco_fav_path_valid("/sdcard/books/"));
    assert(!picco_fav_path_valid("books/A.epub"));
    assert(!picco_fav_path_valid("/sdcard/books/A\tB.epub"));
    assert(!picco_fav_path_valid(NULL));
    assert(!picco_fav_path_valid(""));
    /* 191 chars fits the item path, 192 does not. */
    char big[220];
    strcpy(big, "/sdcard/books/");
    memset(big + 14, 'a', 177);
    big[14 + 177] = '\0';               /* 191 total */
    assert(picco_fav_path_valid(big));
    big[14 + 177] = 'a';
    big[14 + 178] = '\0';               /* 192 total */
    assert(!picco_fav_path_valid(big));

    /* Pin identity ignores trailing-slash spelling both ways. */
    assert(picco_fav_line_matches("/sdcard/manga/One/Ch 1/",
                                  "/sdcard/manga/One/Ch 1"));
    assert(picco_fav_line_matches("/sdcard/manga/One/Ch 1",
                                  "/sdcard/manga/One/Ch 1//"));
    assert(!picco_fav_line_matches("/sdcard/manga/One/Ch 1",
                                   "/sdcard/manga/One/Ch 10"));
    assert(!picco_fav_line_matches("", "/sdcard/manga/One/Ch 1"));
    assert(!picco_fav_line_matches("/sdcard/manga/One/Ch 1", NULL));

    /* Sync match is component-boundary, not raw prefix. */
    assert(picco_fav_rel_match("manga/One", "manga/One"));
    assert(picco_fav_rel_match("manga/One", "manga/One/Ch1/01.jpg"));
    assert(picco_fav_rel_match("manga/One/", "manga/One/Ch1/01.jpg"));
    assert(!picco_fav_rel_match("manga/One", "manga/One Piece/Ch1/01.jpg"));
    assert(!picco_fav_rel_match("manga/One", "manga/OneX/Ch1/01.jpg"));
    assert(picco_fav_rel_match("books/A.epub", "books/A.epub"));
    assert(!picco_fav_rel_match("books/A.epub", "books/A.epub2"));
    assert(!picco_fav_rel_match("", "books/A.epub"));
    assert(!picco_fav_rel_match("books/A.epub", ""));
    assert(!picco_fav_rel_match("/", "books/A.epub"));
    assert(!picco_fav_rel_match(NULL, "books/A.epub"));

    /* Empty components must not validate: "books//" would sync-
     * match the whole shelf; "manga//One" never matches canonical. */
    assert(!picco_fav_path_valid("/sdcard/books//"));
    assert(!picco_fav_path_valid("/sdcard/manga//"));
    assert(!picco_fav_path_valid("/sdcard/manga//One/Ch 1"));
    assert(picco_fav_path_valid("/sdcard/manga/One/Ch 1/"));

    /* FAT case-insensitivity + BOM after blanks + trailing // */
    assert(picco_fav_line_matches("/sdcard/manga/one piece/ch 1",
                                  "/sdcard/manga/One Piece/Ch 1"));
    assert(picco_fav_rel_match("manga/one piece", "manga/One Piece/Ch 1"));
    assert(picco_fav_path_valid("/SDCARD/Books/A.epub"));
    assert(picco_fav_path_valid("/sdcard/manga/One/Ch 1//"));
    {
        char line[] = " \xef\xbb\xbf/sdcard/books/A.epub";
        assert(picco_fav_path_valid(picco_fav_line_clean(line)));
    }
    printf("all fav tests passed\n");
    return 0;
}
