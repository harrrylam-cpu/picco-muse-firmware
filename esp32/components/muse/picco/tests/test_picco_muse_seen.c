#include "../picco_muse_seen.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    picco_muse_seen_t s;
    picco_muse_seen_clear(&s);
    assert(!picco_muse_seen_contains(&s, "a"));
    assert(!picco_muse_seen_contains(&s, ""));
    assert(!picco_muse_seen_contains(&s, NULL));
    assert(!picco_muse_seen_contains(NULL, "a"));

    picco_muse_seen_add(&s, "a");
    picco_muse_seen_add(&s, "b");
    picco_muse_seen_add(&s, "a");   /* duplicate: no second slot */
    picco_muse_seen_add(&s, "");    /* id-less finals never dedupe */
    picco_muse_seen_add(&s, NULL);
    assert(picco_muse_seen_contains(&s, "a"));
    assert(picco_muse_seen_contains(&s, "b"));
    assert(!picco_muse_seen_contains(&s, ""));

    /* Past the cap the ring forgets the oldest, never the newest:
     * a repeat final of a recent interim must still dedupe. */
    char id[16];
    for (int i = 0; i < 40; i++) {
        snprintf(id, sizeof(id), "m%d", i);
        picco_muse_seen_add(&s, id);
    }
    assert(picco_muse_seen_contains(&s, "m39"));
    assert(picco_muse_seen_contains(&s, "m24"));
    assert(!picco_muse_seen_contains(&s, "m23"));
    assert(!picco_muse_seen_contains(&s, "a"));

    picco_muse_seen_clear(&s);
    assert(!picco_muse_seen_contains(&s, "m39"));

    printf("all muse seen tests passed\n");
    return 0;
}
