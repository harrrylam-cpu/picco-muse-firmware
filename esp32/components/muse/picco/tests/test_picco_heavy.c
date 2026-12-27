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
    assert(picco_heavy_claim(PICCO_HEAVY_MANGADEX));
    assert(!picco_heavy_claim(PICCO_HEAVY_SYNC));     /* mangadex blocks sync */
    picco_heavy_release(PICCO_HEAVY_MANGADEX);
    assert(picco_heavy_claim(PICCO_HEAVY_CATALOG));
    assert(!picco_heavy_claim(PICCO_HEAVY_DASH));     /* catalog blocks dash */
    picco_heavy_release(PICCO_HEAVY_CATALOG);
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
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_MANGADEX), "MangaDex") == 0);
    assert(strcmp(picco_heavy_name(PICCO_HEAVY_CATALOG), "Catalog") == 0);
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
     * jobs don't. A MangaDex chapter (up to 1024 pages, 30 s/page),
     * a Catalog book download, and a Comics load+prefetch all pass
     * 180 s on slow Wi-Fi while healthy — expiring them let a second
     * TLS job overlap the running download. */
    assert(picco_heavy_stale(PICCO_HEAVY_REDDIT, 1000000, 1000000 + 181000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_REDDIT, 1000000, 1000000 + 179000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_SYNC, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_OTA, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_MANGADEX, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_CATALOG, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_COMICS, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_NONE, 1000000, 1000000 + 999000000LL));
    assert(!picco_heavy_stale(PICCO_HEAVY_DASH, 0, 999000000LL));
    printf("test_picco_heavy: ok\n");
    return 0;
}
