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
 * The generator varies its blanks, so Unicode spaces and pure
 * invisibles (ZWSP/BOM/bidi/invisible operators/Arabic mark/
 * variation selectors/interlinear anchors — the set Dash News
 * and Apps already drop) are not content either: an
 * invisible-only final committed, marked the message seen, and
 * the same message's real final then dropped as already-seen.
 * Any other well-formed UTF-8, and invalid bytes, are content. */
static inline bool picco_muse_has_content(const char *text)
{
    if (!text) return false;
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        unsigned char c = *p;
        if (c <= ' ' || c == 0x7f) { p++; continue; }
        if (c < 0xC2) return true;      /* ASCII / invalid lead */
        size_t want = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        uint32_t cp = c & (want == 4 ? 0x07 : want == 3 ? 0x0F : 0x1F);
        size_t k = 1;
        for (; k < want; k++) {
            if ((p[k] & 0xC0) != 0x80) break;
            cp = (cp << 6) | (p[k] & 0x3F);
        }
        if (k < want) return true;      /* truncated/invalid */
        bool blank = cp == 0x85 || cp == 0xA0 || cp == 0x1680 ||
                     (cp >= 0x2000 && cp <= 0x200A) ||
                     cp == 0x2028 || cp == 0x2029 || cp == 0x202F ||
                     cp == 0x205F || cp == 0x3000 ||
                     (cp >= 0x80 && cp <= 0x9F) || cp == 0xAD ||
                     cp == 0x061C || cp == 0x180E ||
                     (cp >= 0x200B && cp <= 0x200F) ||
                     (cp >= 0x202A && cp <= 0x202E) ||
                     (cp >= 0x2060 && cp <= 0x2064) ||
                     (cp >= 0x2066 && cp <= 0x206F) ||
                     (cp >= 0xFE00 && cp <= 0xFE0F) ||
                     (cp >= 0xFFF9 && cp <= 0xFFFB) || cp == 0xFEFF;
        if (!blank) return true;
        p += want;
    }
    return false;
}
