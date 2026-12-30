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

    /* Clean boot alone does NOT clear: a crash loop that renders
     * then panics (Harry 2026-12-23, 26 panics) must accumulate to
     * safe mode; only 60 s stable uptime proves a boot. */
    assert(picco_safemode_next_bad(PICCO_SAFE_STORED_OK, 2,
           PICCO_SAFE_RESET_CLEAN, LIMIT, &store) == 2 && !store);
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

    /* First render does NOT prove the boot (the reader rendered,
     * then panicked, every reboot). 60 s stable uptime does;
     * clean sleep is gated the same way in picco_safemode.c. */
    assert(!picco_safemode_healthy_clears(1, LIMIT, false, 0));
    assert(!picco_safemode_healthy_clears(2, LIMIT, false, 59999));
    assert(picco_safemode_healthy_clears(1, LIMIT, false, 60000));
    assert(picco_safemode_healthy_clears(2, LIMIT, false, 3600000));
    assert(!picco_safemode_healthy_clears(0, LIMIT, false, 60000));
    assert(!picco_safemode_healthy_clears(3, LIMIT, false, 60000));
    assert(!picco_safemode_healthy_clears(1, LIMIT, true, 60000));
    /* Simulated loop: crash, render, panic ... reaches the limit. */
    {
        uint8_t bad = 0;
        for (int i = 0; i < LIMIT; i++)
            bad = picco_safemode_next_bad(PICCO_SAFE_STORED_OK, bad,
                    PICCO_SAFE_RESET_CRASH, LIMIT, &store);
        assert(bad == LIMIT);
    }

    /* UI-watchdog restart is a software reset (ESP_RST_SW), which
     * used to classify clean: a wedge loop never counted toward
     * safe mode and its suspect was cleared, not quarantined.
     * The wedge marker must classify as a crash. */
    assert(picco_safemode_classify(false, false, true) ==
           PICCO_SAFE_RESET_CRASH);
    assert(picco_safemode_classify(false, true, true) ==
           PICCO_SAFE_RESET_CRASH);
    assert(picco_safemode_classify(true, false, false) ==
           PICCO_SAFE_RESET_CRASH);
    assert(picco_safemode_classify(false, true, false) ==
           PICCO_SAFE_RESET_BROWNOUT);
    assert(picco_safemode_classify(false, false, false) ==
           PICCO_SAFE_RESET_CLEAN);
    /* Simulated wedge loop reaches the limit like a panic loop. */
    {
        uint8_t bad = 0;
        for (int i = 0; i < LIMIT; i++)
            bad = picco_safemode_next_bad(PICCO_SAFE_STORED_OK, bad,
                    picco_safemode_classify(false, false, true),
                    LIMIT, &store);
        assert(bad == LIMIT);
    }

    /* A crash increment that cannot be stored must not read as
     * counted: with NVS writes failing (full/corrupt) but reads
     * working, every crash boot re-read the old value, incremented
     * in RAM only, and never reached the limit -- an unbounded
     * crash loop safe mode could never land in, and the trial-boot
     * rollback's stated backstop gone with it. Fail closed to the
     * limit this boot, like an unreadable counter. A stored
     * increment, or no increment owed, changes nothing. */
    assert(picco_safemode_bad_after_store(1, LIMIT, true, false) == LIMIT);
    assert(picco_safemode_bad_after_store(2, LIMIT, true, false) == LIMIT);
    assert(picco_safemode_bad_after_store(1, LIMIT, true, true) == 1);
    assert(picco_safemode_bad_after_store(0, LIMIT, false, false) == 0);
    assert(picco_safemode_bad_after_store(2, LIMIT, false, true) == 2);

    /* Boot check runs exactly once per boot: the early (pre-board)
     * check increments/samples, the later hub-setup call must not
     * increment again or re-sample the force buttons. */
    assert(picco_safemode_boot_check_should_run(false));
    assert(!picco_safemode_boot_check_should_run(true));

    printf("safemode ok\n");
    return 0;
}
