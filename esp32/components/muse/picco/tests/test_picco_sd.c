/* Host tests: Picco microSD state + FAT name helpers.
 * cc -Wall -Wextra -Werror test_picco_sd.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_sd.h"

int main(void)
{
    /* State: USB ownership wins, then mounted, then the slot. */
    assert(picco_sd_state(false, false, false, false) == PICCO_SD_NO_CARD);
    assert(picco_sd_state(true, true, false, false) == PICCO_SD_MOUNTED);
    assert(picco_sd_state(true, false, false, false) == PICCO_SD_MOUNTING);
    assert(picco_sd_state(true, false, false, true) == PICCO_SD_UNMOUNTABLE);
    assert(picco_sd_state(true, false, true, true) == PICCO_SD_USB_DRIVE);
    assert(picco_sd_state(false, false, true, false) == PICCO_SD_USB_DRIVE);
    /* A stale failure flag must not mask a card that mounted. */
    assert(picco_sd_state(true, true, false, true) == PICCO_SD_MOUNTED);
    /* Removed after a failure reads as no card, not unreadable. */
    assert(picco_sd_state(false, false, false, true) == PICCO_SD_NO_CARD);

    assert(picco_sd_state_line(PICCO_SD_MOUNTED) == NULL);
    assert(strstr(picco_sd_state_line(PICCO_SD_UNMOUNTABLE), "FAT32"));
    assert(strstr(picco_sd_unavailable_toast(PICCO_SD_UNMOUNTABLE), "FAT32"));
    assert(strcmp(picco_sd_unavailable_toast(PICCO_SD_NO_CARD),
                  "No microSD card") == 0);

    /* Retry backoff caps at a minute. */
    assert(picco_sd_retry_delay_s(0) == 5);
    assert(picco_sd_retry_delay_s(1) == 5);
    assert(picco_sd_retry_delay_s(2) == 15);
    assert(picco_sd_retry_delay_s(3) == 30);
    assert(picco_sd_retry_delay_s(4) == 60);
    assert(picco_sd_retry_delay_s(100) == 60);

    /* Reserved device names, any case, any extension. */
    assert(picco_fat_reserved_base("CON", 3));
    assert(picco_fat_reserved_base("con.epub", 8));
    assert(picco_fat_reserved_base("Aux", 3));
    assert(picco_fat_reserved_base("NUL.txt", 7));
    assert(picco_fat_reserved_base("COM1", 4));
    assert(picco_fat_reserved_base("lpt9.cbz", 8));
    assert(picco_fat_reserved_base("con .epub", 9));
    assert(picco_fat_reserved_base("CONIN$", 6));
    assert(picco_fat_reserved_base("conout$.txt", 11));
    assert(!picco_fat_reserved_base("CONSOLE", 7));
    assert(!picco_fat_reserved_base("CONIN", 5));
    assert(!picco_fat_reserved_base("COM0", 4));
    assert(!picco_fat_reserved_base("COM10", 5));
    assert(!picco_fat_reserved_base("auxiliary.epub", 14));
    assert(!picco_fat_reserved_base("", 0));
    assert(!picco_fat_reserved_base(NULL, 3));

    /* Components FAT/Windows round-trip exactly. */
    assert(picco_fat_component_ok("Vol.01 Ch.0001 (en)", 19));
    assert(picco_fat_component_ok(".hack.epub", 10));
    assert(picco_fat_component_ok("One Piece", 9));
    assert(!picco_fat_component_ok("", 0));
    assert(!picco_fat_component_ok(".", 1));
    assert(!picco_fat_component_ok("..", 2));
    assert(!picco_fat_component_ok("name.", 5));       /* stripped on store */
    assert(!picco_fat_component_ok("name ", 5));
    assert(!picco_fat_component_ok(" name", 5));
    assert(!picco_fat_component_ok("a:b", 3));
    assert(!picco_fat_component_ok("a?b", 3));
    assert(!picco_fat_component_ok("a*b", 3));
    assert(!picco_fat_component_ok("a\"b", 3));
    assert(!picco_fat_component_ok("a<b>c", 5));
    assert(!picco_fat_component_ok("a|b", 3));
    assert(!picco_fat_component_ok("a\\b", 3));
    assert(!picco_fat_component_ok("a/b", 3));
    assert(!picco_fat_component_ok("CON.epub", 8));
    {
        char big[257];
        memset(big, 'a', 256);
        big[256] = '\0';
        assert(picco_fat_component_ok(big, 255));
        assert(!picco_fat_component_ok(big, 256));
    }

    /* Whole relative paths. */
    assert(picco_fat_rel_path_ok("manga/One Piece/Vol.01/001.jpg"));
    assert(picco_fat_rel_path_ok("books/.hack.epub"));
    assert(!picco_fat_rel_path_ok(""));
    assert(!picco_fat_rel_path_ok(NULL));
    assert(!picco_fat_rel_path_ok("/books/x.epub"));
    assert(!picco_fat_rel_path_ok("books/x.epub/"));
    assert(!picco_fat_rel_path_ok("books//x.epub"));
    assert(!picco_fat_rel_path_ok("books/CON.epub"));
    assert(!picco_fat_rel_path_ok("manga/Aux/001.jpg"));
    assert(!picco_fat_rel_path_ok("news/what?.txt"));
    assert(!picco_fat_rel_path_ok("books/Dune .epub "));

    printf("all sd tests passed\n");
    return 0;
}
