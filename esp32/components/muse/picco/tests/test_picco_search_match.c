/* Host test: cc -Wall -Wextra -Werror -I.. test_picco_search_match.c */
#include <stdio.h>
#include <string.h>
#include "picco_search_match.h"

static int fails;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %d: %s\n", __LINE__, #cond); fails++; } } while (0)

int main(void)
{
    /* Single token, case-insensitive, name or path. */
    CHECK(picco_search_match("Dune", "/sdcard/books/dune.epub", "DUN"));
    CHECK(picco_search_match("x", "/sdcard/manga/One_Piece", "piece"));
    CHECK(!picco_search_match("Dune", "/sdcard/books/dune.epub", "hobbit"));
    /* Multi-token AND across name+path, separators interchangeable. */
    CHECK(picco_search_match("One Piece - Vol.01", "/sdcard/manga/One_Piece/v1", "one piece"));
    CHECK(picco_search_match("x", "/sdcard/manga/One_Piece/Vol-01", "one-piece vol"));
    CHECK(picco_search_match("Dune Messiah", "/sdcard/books/dune2.epub", "dune messiah"));
    CHECK(!picco_search_match("Dune", "/sdcard/books/dune.epub", "dune messiah"));
    /* Extra/leading/trailing spaces are not tokens. */
    CHECK(picco_search_match("Dune", "/x", "  dune  "));
    CHECK(!picco_search_match("Dune", "/x", ""));
    CHECK(!picco_search_match("Dune", "/x", "   "));
    CHECK(!picco_search_match("Dune", "/x", NULL));
    CHECK(!picco_search_match(NULL, NULL, "dune"));
    /* Token longer than the haystack, and partial-token boundaries. */
    CHECK(!picco_search_match("Du", "/x", "dune"));
    CHECK(picco_search_match("Dune", "/x", "une"));
    /* Non-ASCII bytes still match exactly. */
    CHECK(picco_search_match("caf\xc3\xa9", "/x", "caf\xc3\xa9"));
    CHECK(!picco_search_match("cafe", "/x", "caf\xc3\xa9"));
    printf(fails ? "%d FAILURES\n" : "search match tests ok\n", fails);
    return fails != 0;
}
