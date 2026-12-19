/* Final-message dedupe for the live dash turn (picco_muse_text.c).
 * Interim finals can exceed the table: the old code stopped recording
 * at the cap, so a repeat final past it appended the same text twice.
 * This is a ring — the oldest id is forgotten, the newest 16 are
 * always remembered, which is where repeats actually arrive. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PICCO_MUSE_SEEN_MAX 16
#define PICCO_MUSE_SEEN_ID 80

typedef struct {
    char ids[PICCO_MUSE_SEEN_MAX][PICCO_MUSE_SEEN_ID];
    int next;   /* ring write position */
} picco_muse_seen_t;

static inline void picco_muse_seen_clear(picco_muse_seen_t *s)
{
    if (s) memset(s, 0, sizeof(*s));
}

/* Slot form of an id. Ids that fill the slot keep a hash of the
 * WHOLE id in the tail: plain truncation made a distinct 79-char
 * id (or a longer id sharing the 79-char prefix) dedupe against
 * the stored one, silently dropping a real final. */
static inline void picco_muse_seen_slot(const char *id,
                                        char out[PICCO_MUSE_SEEN_ID])
{
    size_t n = strlen(id);
    if (n < PICCO_MUSE_SEEN_ID) {
        memcpy(out, id, n + 1);
        return;
    }
    uint32_t h = 2166136261u;
    for (const unsigned char *q = (const unsigned char *)id; *q; q++) {
        h ^= *q;
        h *= 16777619u;
    }
    memcpy(out, id, PICCO_MUSE_SEEN_ID - 10);
    snprintf(out + PICCO_MUSE_SEEN_ID - 10, 10, "#%08x", (unsigned)h);
}

static inline bool picco_muse_seen_contains(const picco_muse_seen_t *s,
                                            const char *id)
{
    if (!s || !id || !id[0]) return false;
    char slot[PICCO_MUSE_SEEN_ID];
    picco_muse_seen_slot(id, slot);
    for (int i = 0; i < PICCO_MUSE_SEEN_MAX; i++)
        if (s->ids[i][0] && strcmp(s->ids[i], slot) == 0) return true;
    return false;
}

/* Record id (slot form above). Empty ids are ignored:
 * an id-less final must never dedupe against another id-less one. */
static inline void picco_muse_seen_add(picco_muse_seen_t *s, const char *id)
{
    if (!s || !id || !id[0]) return;
    if (picco_muse_seen_contains(s, id)) return;
    picco_muse_seen_slot(id, s->ids[s->next]);
    s->next = (s->next + 1) % PICCO_MUSE_SEEN_MAX;
}

/* Real reply content, not just bytes: a whitespace/control-only
 * final used to settle the turn as success, save a blank archive
 * file, and (news) could replace the briefing cache with blanks.
 * UTF-8 bytes >= 0x80 are content. */
static inline bool picco_muse_has_content(const char *text)
{
    if (!text) return false;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++)
        if (*p > ' ' && *p != 0x7f) return true;
    return false;
}
