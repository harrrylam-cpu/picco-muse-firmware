/*
 * BOOX Picco — case-variant state-file migration.
 *
 * Path identity folded to ASCII case-insensitive (see
 * picco_reader_logic.h): state files written by pre-fold firmware
 * sit under exact-case hash names, and a naive fold would orphan
 * them -- worse, entry via spelling B would save an early page
 * under the folded key and shadow spelling A's real place. This
 * scan runs once per card (marker file in the state dir, so it
 * travels with the card), before the first state read/write of
 * the boot: every "<8hex>.{pos,bread,mpos,mread,mpag}[.bak]" file
 * whose owner line folds to a different hash is renamed onto the
 * folded name, or merged into it when that already exists
 * (picco_state_merge_value rules), then the legacy name removed.
 *
 * Left in place, counted, marker still written (a permanently
 * unmigratable file must not rescan every boot; dual-read in
 * picco_reader.c covers same-spelling legacy):
 *   - no owner line (legacy one-line): cannot attribute safely;
 *   - corrupt value, or filename hash matching neither the exact
 *     nor folded hash of its owner (renamed/crafted file);
 *   - folded target owned by a genuinely different path (32-bit
 *     hash collision): merging would steal its place.
 * IO failures (rename/merge-write/scan) leave the source intact
 * and suppress the marker, so the next boot retries; an
 * interrupted run likewise has no marker and reruns idempotently
 * (merge-then-remove: a crash between swap and remove re-merges
 * the same values, mtime now favouring the merged target).
 *
 * Pure C + stdio/dirent/stat: host-tested on a temp dir
 * (tests/test_picco_state_migrate.c). No large statics; the name
 * list is heap, frames stay ~1 KB.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Marker inside the state dir: migration completed for this card. */
#define PICCO_STATE_MIGRATE_MARKER ".casefold-v1"

typedef struct {
    unsigned scanned;       /* state-pattern files seen */
    unsigned renamed;       /* legacy -> folded, target was absent */
    unsigned merged;        /* legacy merged into existing folded */
    unsigned already;       /* filename already the folded hash */
    unsigned no_owner;      /* legacy one-line, left in place */
    unsigned corrupt;       /* bad value / hash-owner mismatch */
    unsigned collision;     /* folded target owned by another path */
    unsigned failed;        /* IO failure: source left, no marker */
    bool marker_present;    /* skipped: already migrated */
    bool marker_written;
    bool scan_ok;           /* dir read to completion (or absent) */
} picco_state_migrate_stats_t;

/* Migrate one state dir (e.g. "/sdcard/.picco_state"). False only
 * on a hard failure (bad arg, dir unreadable for a reason other
 * than absence, allocation failure before any progress); stats
 * say what happened either way. Safe to call again: marker or
 * already-folded names make it a no-op. */
bool picco_state_migrate_dir(const char *dir,
                             picco_state_migrate_stats_t *stats);

#ifdef __cplusplus
}
#endif
