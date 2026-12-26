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

    /* Long ids are stored truncated; repeats must still dedupe. */
    char long_id[120], other_id[120];
    memset(long_id, 'x', sizeof(long_id) - 1);
    long_id[sizeof(long_id) - 1] = '\0';
    memcpy(other_id, long_id, sizeof(other_id));
    other_id[10] = 'y';
    picco_muse_seen_add(&s, long_id);
    assert(picco_muse_seen_contains(&s, long_id));
    assert(!picco_muse_seen_contains(&s, other_id));

    /* A distinct id sharing the stored 79-char prefix (and an
     * exact 79-char id) must not dedupe against the long one. */
    char prefix79[80], longer[100];
    memset(prefix79, 'x', 79);
    prefix79[79] = '\0';
    memset(longer, 'x', 79);
    strcpy(longer + 79, "-tail");
    assert(!picco_muse_seen_contains(&s, prefix79));
    assert(!picco_muse_seen_contains(&s, longer));
    picco_muse_seen_add(&s, longer);
    assert(picco_muse_seen_contains(&s, longer));
    assert(!picco_muse_seen_contains(&s, prefix79));

    /* Content check: blank finals are not replies. */
    assert(!picco_muse_has_content(NULL));
    assert(!picco_muse_has_content(""));
    assert(!picco_muse_has_content("  \n\t\r\x7f "));
    assert(picco_muse_has_content(" x "));
    assert(picco_muse_has_content("\xe4\xb8\xad"));   /* UTF-8 is content */

    /* Unicode-space / invisible-only finals are blank too: they
     * committed, marked the message seen, and the real final
     * after them dropped as already-seen. */
    assert(!picco_muse_has_content("\xc2\xa0\xe2\x80\x83\xe3\x80\x80"));
    assert(!picco_muse_has_content("\xe2\x81\xa1\xe2\x81\xa2")); /* operators */
    assert(!picco_muse_has_content("\xef\xbb\xbf\xe2\x80\x8b")); /* BOM ZWSP */
    assert(!picco_muse_has_content("\xef\xb8\x8f"));       /* variation sel. */
    assert(!picco_muse_has_content("\xd8\x9c"));           /* Arabic mark */
    assert(!picco_muse_has_content("\xc2\x85\xc2\xad"));   /* NEL soft hyphen */
    assert(!picco_muse_has_content(" \xe2\x81\xa6\xe2\x81\xa9 "));
    assert(picco_muse_has_content(" \xe2\x81\xa1x "));
    assert(picco_muse_has_content("\xc2\xa0x\xe3\x80\x80"));
    assert(picco_muse_has_content("\xff"));                /* invalid: content */

    picco_muse_seen_clear(&s);
    assert(!picco_muse_seen_contains(&s, "m39"));

    printf("all muse seen tests passed\n");
    return 0;
}
