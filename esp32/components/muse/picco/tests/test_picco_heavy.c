/* Host test: heavy-job arbiter claim/transfer/release. */
#include "../picco_heavy.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    assert(picco_heavy_owner() == PICCO_HEAVY_NONE);
    assert(picco_heavy_claim(PICCO_HEAVY_SYNC));
    assert(!picco_heavy_claim(PICCO_HEAVY_SYNC));     /* strict: no re-claim,
        a second starter must not spawn under the running job */
    assert(!picco_heavy_claim(PICCO_HEAVY_DASH));     /* exclusive */
    assert(!picco_heavy_claim(PICCO_HEAVY_CARDS));
    assert(!picco_heavy_transfer(PICCO_HEAVY_CARDS, PICCO_HEAVY_DASH));
    assert(picco_heavy_transfer(PICCO_HEAVY_SYNC, PICCO_HEAVY_DASH));
    assert(!picco_heavy_claim(PICCO_HEAVY_SYNC));     /* dash owns it */
    picco_heavy_release(PICCO_HEAVY_SYNC);            /* not ours: no-op */
    assert(picco_heavy_owner() == PICCO_HEAVY_DASH);
    assert(picco_heavy_transfer(PICCO_HEAVY_DASH, PICCO_HEAVY_SYNC));
    picco_heavy_release(PICCO_HEAVY_SYNC);
    assert(picco_heavy_owner() == PICCO_HEAVY_NONE);
    assert(picco_heavy_claim(PICCO_HEAVY_CARDS));
    picco_heavy_release(PICCO_HEAVY_CARDS);
    assert(picco_heavy_claim(PICCO_HEAVY_REDDIT));
    assert(!picco_heavy_claim(PICCO_HEAVY_DASH));     /* reddit blocks dash */
    picco_heavy_release(PICCO_HEAVY_REDDIT);
    assert(picco_heavy_claim(PICCO_HEAVY_COMICS));
    assert(!picco_heavy_claim(PICCO_HEAVY_CARDS));    /* comics blocks cards */
    picco_heavy_release(PICCO_HEAVY_COMICS);
    assert(picco_heavy_owner() == PICCO_HEAVY_NONE);
    assert(picco_heavy_claim(PICCO_HEAVY_SOURCES));
    assert(!picco_heavy_claim(PICCO_HEAVY_SYNC));     /* sources blocks sync */
    picco_heavy_release(PICCO_HEAVY_SOURCES);
    assert(picco_heavy_claim(PICCO_HEAVY_OTA));
    assert(!picco_heavy_claim(PICCO_HEAVY_SYNC));     /* ota blocks sync */
    picco_heavy_release(PICCO_HEAVY_OTA);
    assert(!picco_heavy_claim(PICCO_HEAVY_NONE));     /* NONE never owns */
    assert(!picco_heavy_transfer(PICCO_HEAVY_NONE, PICCO_HEAVY_SYNC));
    assert(picco_heavy_claim(PICCO_HEAVY_SYNC));
    assert(!picco_heavy_transfer(PICCO_HEAVY_SYNC, PICCO_HEAVY_NONE));
    picco_heavy_release(PICCO_HEAVY_NONE);            /* no-op, still ours */
    assert(picco_heavy_owner() == PICCO_HEAVY_SYNC);
    picco_heavy_release(PICCO_HEAVY_SYNC);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_SYNC), "Sync") == 0);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_REDDIT), "Reddit") == 0);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_COMICS), "Comics") == 0);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_SOURCES), "Sources") == 0);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_OTA), "Update") == 0);
    /* Ask/store/pair/logs TLS jobs claim too (they used to overlap). */
    const picco_heavy_t late[] = {PICCO_HEAVY_AI, PICCO_HEAVY_STORE,
                                  PICCO_HEAVY_PAIR, PICCO_HEAVY_LOGS};
    for (int i = 0; i < 4; i++) {
        assert(picco_heavy_claim(late[i]));
        assert(!picco_heavy_claim(PICCO_HEAVY_SYNC));
        assert(!picco_heavy_claim(late[i]));          /* strict for them too */
        picco_heavy_release(late[i]);
        assert(picco_heavy_owner() == PICCO_HEAVY_NONE);
    }
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_AI), "Ask dash") == 0);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_STORE), "Store") == 0);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_PAIR), "Sign-in") == 0);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_LOGS), "Log upload") == 0);
    /* Stale-claim rule: hung TLS owners expire; legitimately long
     * jobs don't. A Comics load+prefetch passes 180 s on slow
     * Wi-Fi while healthy — expiring it let a second TLS job
     * overlap the running download. */
    assert(picco_heavy_stale(PICCO_HEAVY_REDDIT, 1000000, 1000000 + 181000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_REDDIT, 1000000, 1000000 + 179000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_SYNC, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_OTA, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_COMICS, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_NONE, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_DASH, 0, 999000000LL));
    /* Census 2026-12-29: DASH (600 s turn cap, subscription
     * open) and PAIR (600 s sign-in poll) are legitimately long
     * and exempt; CARDS/STORE are NOT exempt — their whole-task
     * budgets release before expiry, so a claim past 180 s is a
     * hung worker and expires. Same for the other budgeted
     * owners. */
    assert(!picco_heavy_stale(PICCO_HEAVY_DASH, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_PAIR, 1000000, 1000000 + 999000000LL));
    const picco_heavy_t budgeted[] = {PICCO_HEAVY_CARDS, PICCO_HEAVY_STORE,
        PICCO_HEAVY_BRIEFING, PICCO_HEAVY_SOURCES, PICCO_HEAVY_AI,
        PICCO_HEAVY_LOGS};
    for (int i = 0; i < 6; i++) {
        assert(picco_heavy_stale(budgeted[i], 1000000,
                                 1000000 + 181000000LL));
        assert(!picco_heavy_stale(budgeted[i], 1000000,
                                  1000000 + 179000000LL));
    }
    /* Budget arithmetic: deadline from start; min with 0 = none. */
    assert(picco_heavy_budget_deadline_us(1000000, 150000) ==
           1000000 + 150000000LL);
    assert(picco_heavy_deadline_min(0, 42) == 42);
    assert(picco_heavy_deadline_min(42, 0) == 42);
    assert(picco_heavy_deadline_min(0, 0) == 0);
    assert(picco_heavy_deadline_min(30, 42) == 30);
    assert(picco_heavy_deadline_min(42, 30) == 30);
    /* Sleep writer census: owners whose worker writes SD/flash
     * under the claim alone (no busy flag covering every phase)
     * must block deep sleep. Comics clears its busy flag before
     * the prefetch download/prune, so the claim is the only
     * signal then — omitting it slept mid-write. Sync/OTA/cards/
     * briefing/reddit are covered by their own busy/status
     * checks at the sleep sites, not this helper. */
    assert(picco_heavy_is_sd_writer(PICCO_HEAVY_COMICS));
    assert(picco_heavy_is_sd_writer(PICCO_HEAVY_STORE));
    assert(picco_heavy_is_sd_writer(PICCO_HEAVY_SOURCES));
    assert(picco_heavy_is_sd_writer(PICCO_HEAVY_DASH));
    assert(!picco_heavy_is_sd_writer(PICCO_HEAVY_NONE));
    assert(!picco_heavy_is_sd_writer(PICCO_HEAVY_PAIR));
    assert(!picco_heavy_is_sd_writer(PICCO_HEAVY_LOGS));
    printf("test_picco_heavy: ok\n");
    return 0;
}
