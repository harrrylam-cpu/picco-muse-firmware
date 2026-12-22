/* Host tests: Picco safe-mode bad-boot counter logic.
 * cc -Wall -Wextra -Werror test_picco_safemode.c */
#include <assert.h>
#include <stdio.h>
#include "../picco_safemode_logic.h"

#define LIMIT 3

int main(void)
{
    bool store = false;

    /* Absent counter starts at 0; a crash counts and persists. */
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_ABSENT, 99,
           PICCO_SAFE_RESET_CLEAN, LIMIT, &store) == 0 && !store);
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_ABSENT, 99,
           PICCO_SAFE_RESET_CRASH, LIMIT, &store) == 1 && store);

    /* Crashes accumulate to the limit and beyond, capped at 250. */
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 2,
           PICCO_SAFE_RESET_CRASH, LIMIT, &store) == 3 && store);
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 250,
           PICCO_SAFE_RESET_CRASH, LIMIT, &store) == 250 && !store);

    /* Brownout is neutral: neither counts nor clears. */
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 2,
           PICCO_SAFE_RESET_BROWNOUT, LIMIT, &store) == 2 && !store);
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 0,
           PICCO_SAFE_RESET_BROWNOUT, LIMIT, &store) == 0 && !store);

    /* Clean boot clears a sub-limit count, never a safe-mode one. */
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 2,
           PICCO_SAFE_RESET_CLEAN, LIMIT, &store) == 0 && store);
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 3,
           PICCO_SAFE_RESET_CLEAN, LIMIT, &store) == 3 && !store);
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 0,
           PICCO_SAFE_RESET_CLEAN, LIMIT, &store) == 0 && !store);

    /* Unreadable counter lands in safe mode, any reset reason, and
     * is not "stored" over blindly (clear-and-reboot repairs it). */
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_UNREADABLE, 0,
           PICCO_SAFE_RESET_CLEAN, LIMIT, &store) == LIMIT && !store);
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_UNREADABLE, 0,
           PICCO_SAFE_RESET_CRASH, LIMIT, &store) == LIMIT && !store);
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_UNREADABLE, 0,
           PICCO_SAFE_RESET_BROWNOUT, LIMIT, &store) == LIMIT && !store);

    /* NULL store flag is allowed. */
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 1,
           PICCO_SAFE_RESET_CRASH, LIMIT, NULL) == 2);

    /* Revert/install-from-safe clears the counter before restart:
     * bad=3 in safe mode, clear stores 0, the clean boot into the
     * previous/fixed build stays out of safe mode (no ping-pong). */
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 3,
           PICCO_SAFE_RESET_CLEAN, LIMIT, &store) == 3 && !store);
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 0,
           PICCO_SAFE_RESET_CLEAN, LIMIT, &store) == 0 && !store);

    /* First render proves the boot (sub-limit only, never in safe
     * mode); crash before render leaves the count to accumulate. */
    assert(picco_safemode_first_render_clears(1, LIMIT, false));
    assert(picco_safemode_first_render_clears(2, LIMIT, false));
    assert(!picco_safemode_first_render_clears(0, LIMIT, false));
    assert(!picco_safemode_first_render_clears(3, LIMIT, false));
    assert(!picco_safemode_first_render_clears(1, LIMIT, true));

    printf("safemode ok\n");
    return 0;
}
