/* Host tests for picco_news_path_ok (picco_newsread.h). Not built
 * into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_newsread.c -o /tmp/t && /tmp/t
 */
#include "picco_newsread.h"

#include <stdio.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Real articles, flat or nested, stay valid. */
    CHECK(picco_news_path_ok("/sdcard/news/2026-12-26_top-story.txt"));
    CHECK(picco_news_path_ok("/sdcard/news/sub/a.txt"));
    CHECK(picco_news_path_ok("/sdcard/news/..hidden.txt"));
    CHECK(picco_news_path_ok("/sdcard/news/.hidden.txt"));

    /* The news folder itself is not an article: a corrupt or
     * hand-edited news_read.txt line naming it must never reach
     * delete_now, whose rename would move the whole folder to
     * trash. Same for "." and trailing-slash directory forms. */
    CHECK(!picco_news_path_ok("/sdcard/news/"));
    CHECK(!picco_news_path_ok("/sdcard/news/."));
    CHECK(!picco_news_path_ok("/sdcard/news/sub/"));
    CHECK(!picco_news_path_ok("/sdcard/news/.."));

    /* Escapes and identity-splitting segments: a gone record for
     * "news/./a.txt" or "news//a.txt" matches nothing sync asks
     * about, so the deleted article would resurrect. */
    CHECK(!picco_news_path_ok("/sdcard/news/../books/Dune.epub"));
    CHECK(!picco_news_path_ok("/sdcard/news/sub/../../books/Dune.epub"));
    CHECK(!picco_news_path_ok("/sdcard/news/./a.txt"));
    CHECK(!picco_news_path_ok("/sdcard/news//a.txt"));
    CHECK(!picco_news_path_ok("/sdcard/news/sub//a.txt"));

    /* Outside the news folder entirely. */
    CHECK(!picco_news_path_ok("/sdcard/books/Dune.epub"));
    CHECK(!picco_news_path_ok("/sdcard/newsflash/a.txt"));
    CHECK(!picco_news_path_ok("news/a.txt"));
    CHECK(!picco_news_path_ok(""));
    CHECK(!picco_news_path_ok(NULL));

    if (failures) printf("%d failures\n", failures);
    return failures != 0;
}
