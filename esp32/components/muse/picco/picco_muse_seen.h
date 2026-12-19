/* Final-message dedupe for the live dash turn (picco_muse_text.c).
 * Interim finals can exceed the table: the old code stopped recording
 * at the cap, so a repeat final past it appended the same text twice.
 * This is a ring — the oldest id is forgotten, the newest 16 are
 * always remembered, which is where repeats actually arrive. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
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

static inline bool picco_muse_seen_contains(const picco_muse_seen_t *s,
                                            const char *id)
{
    if (!s || !id || !id[0]) return false;
    for (int i = 0; i < PICCO_MUSE_SEEN_MAX; i++)
        /* Slots hold ids truncated to 79 chars; compare that prefix so a
         * repeat long id still dedupes. */
        if (s->ids[i][0] &&
            strncmp(s->ids[i], id, PICCO_MUSE_SEEN_ID - 1) == 0 &&
            (strlen(id) < PICCO_MUSE_SEEN_ID ||
             strlen(s->ids[i]) == PICCO_MUSE_SEEN_ID - 1))
            return true;
    return false;
}

/* Record id (truncated whole to the slot). Empty ids are ignored:
 * an id-less final must never dedupe against another id-less one. */
static inline void picco_muse_seen_add(picco_muse_seen_t *s, const char *id)
{
    if (!s || !id || !id[0]) return;
    if (picco_muse_seen_contains(s, id)) return;
    size_t n = strlen(id);
    if (n >= PICCO_MUSE_SEEN_ID) n = PICCO_MUSE_SEEN_ID - 1;
    memcpy(s->ids[s->next], id, n);
    s->ids[s->next][n] = '\0';
    s->next = (s->next + 1) % PICCO_MUSE_SEEN_MAX;
}
