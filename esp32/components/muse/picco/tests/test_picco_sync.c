/* Host tests for picco_sync_parse.h pure guards. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_sync.c -o /tmp/t && /tmp/t
 */
#include "picco_sync_parse.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Ordinary synced paths pass, including nested manga and dots
     * inside a component. */
    CHECK(picco_sync_rel_path_ok("news/2026-12-19.txt"));
    CHECK(picco_sync_rel_path_ok("manga/One Piece/Vol.01 Ch.0001/001.jpg"));
    CHECK(picco_sync_rel_path_ok("books/.hack.epub"));
    CHECK(picco_sync_rel_path_ok("maps/home.png"));

    /* Escapes, root files, and the device's own state never sync. */
    CHECK(!picco_sync_rel_path_ok("../etc/passwd"));
    CHECK(!picco_sync_rel_path_ok("books/../../x"));
    CHECK(!picco_sync_rel_path_ok("/books/x.epub"));
    CHECK(!picco_sync_rel_path_ok("books//x.epub"));
    CHECK(!picco_sync_rel_path_ok("books/"));
    CHECK(!picco_sync_rel_path_ok("picco_config.json"));
    CHECK(!picco_sync_rel_path_ok(".picco_state/sync_key.json"));
    CHECK(!picco_sync_rel_path_ok(".picco_state/library.idx"));
    CHECK(!picco_sync_rel_path_ok("books\\x.epub"));
    CHECK(!picco_sync_rel_path_ok(NULL));
    CHECK(!picco_sync_rel_path_ok(""));

    /* Download swap suffixes would collide with a real file. */
    CHECK(!picco_sync_rel_path_ok("manga/S/001.jpg.part"));
    CHECK(!picco_sync_rel_path_ok("books/x.epub.bak"));
    CHECK(picco_sync_rel_path_ok("books/part.epub"));

    /* Over-long paths truncate into collisions: rejected whole. */
    {
        char big[300];
        memset(big, 'a', sizeof(big) - 1);
        big[sizeof(big) - 1] = '\0';
        memcpy(big, "books/", 6);
        CHECK(!picco_sync_rel_path_ok(big));
    }

    /* Manifest sizes: exact counts only. */
    CHECK(picco_sync_manifest_size(true, 0) == 0);
    CHECK(picco_sync_manifest_size(true, 123456) == 123456);
    CHECK(picco_sync_manifest_size(false, 123456) == -1);
    CHECK(picco_sync_manifest_size(true, 1.5) == -1);
    CHECK(picco_sync_manifest_size(true, -5) == -1);
    CHECK(picco_sync_manifest_size(true, 1e30) == -1);

    /* Manifest epochs: sane range only, no UB casts. */
    CHECK(picco_sync_manifest_epoch(true, 1766000000) == 1766000000);
    CHECK(picco_sync_manifest_epoch(true, 1e30) == 0);
    CHECK(picco_sync_manifest_epoch(true, 123) == 0);
    CHECK(picco_sync_manifest_epoch(false, 1766000000) == 0);

    /* Query encoding: separators and spaces can't smuggle params. */
    {
        char out[64];
        CHECK(picco_sync_url_encode("abc-DEF_123", out, sizeof(out)));
        CHECK(strcmp(out, "abc-DEF_123") == 0);
        CHECK(picco_sync_url_encode("a&b#c d=e", out, sizeof(out)));
        CHECK(strcmp(out, "a%26b%23c%20d%3De") == 0);
        CHECK(!picco_sync_url_encode("abcdef", out, 4));
        CHECK(!picco_sync_url_encode(NULL, out, sizeof(out)));
    }

    /* GAS separator follows an existing query. */
    CHECK(picco_sync_gas_sep("https://script.google.com/macros/s/X/exec") == '?');
    CHECK(picco_sync_gas_sep("https://example.com/exec?usp=sharing") == '&');
    CHECK(picco_sync_gas_sep(NULL) == '?');

    /* Actions are internal names only. */
    CHECK(picco_sync_action_ok("manifest"));
    CHECK(picco_sync_action_ok("reddit_comments"));
    CHECK(!picco_sync_action_ok("manifest&token=x"));
    CHECK(!picco_sync_action_ok("Manifest"));
    CHECK(!picco_sync_action_ok(""));
    CHECK(!picco_sync_action_ok(NULL));

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("sync parse tests ok\n");
    return 0;
}
