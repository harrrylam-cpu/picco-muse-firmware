/*
 * BOOX Picco — library read journal (approved queue slice 1d).
 *
 * The library index (library.idx) is rebuilt by every sync, so read
 * state cannot live in it: a sync that mirrors Drive deletions could
 * also wipe the per-item .mread/.bread markers. The journal is the
 * durable side: an append-only text file in
 * /sdcard/.picco_state/journal.txt, one line per event:
 *
 *   <path_hash hex8> <flags> <progress_pct> <open_seq> <opened_ts>
 *
 * flags uses PICCO_LIBIDX_F_FINISHED / _FAV bits. Lines for a hash
 * accumulate (flags OR, pct/seq/ts max; flags==0 && pct==0 clears),
 * because appenders write partial entries. At index load the journal merges into the records, so
 * the two-lane read lane (manual deletion queue, never auto-delete)
 * survives syncs, index rebuilds and marker loss.
 *
 * Pure C + stdio only: host-testable (tests/test_picco_journal.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "picco_libindex.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_JOURNAL_FILE "/sdcard/.picco_state/journal.txt"

/* Entry-only bit (serialized in flags): an explicit clear happened
 * and a later partial open line must not resurrect FINISHED/FAV
 * preset on the record. A later finish/fav line clears it. */
#define PICCO_JOURNAL_F_CLEARED (1u << 12)

typedef struct {
    uint32_t path_hash;
    uint32_t flags;        /* PICCO_LIBIDX_F_FINISHED | _FAV */
    uint8_t progress_pct;  /* 0..100 */
    uint32_t open_seq;     /* monotonic, for Recent ordering */
    uint32_t opened_ts;
} picco_journal_entry_t;

/* Parse journal text into entries (caller storage). Malformed lines
 * are skipped; lines for the same hash accumulate in place (see
 * above). Returns the entry count. */
size_t picco_journal_parse(const char *text, size_t len,
                           picco_journal_entry_t *out, size_t cap);

/* Fold one entry into an accumulator for the same hash (zeroed
 * acc takes the entry as-is; a flags==0/pct==0 entry is the
 * CLEARED tombstone). Same accumulation picco_journal_parse
 * applies per hash, exposed so a caller can stream the journal
 * line by line for one hash instead of loading it whole. */
void picco_journal_fold(picco_journal_entry_t *acc,
                        const picco_journal_entry_t *e);

/* Format one entry as a journal line (with newline). Returns bytes
 * written excluding the NUL, or 0 if cap is too small. */
size_t picco_journal_format(const picco_journal_entry_t *e,
                            char *out, size_t cap);

/* Append one entry to the journal file (creates it). Device-side
 * convenience; false on any IO error. Callers treat it as
 * best-effort: the .mread/.bread marker is still written. */
bool picco_journal_append(const char *file,
                          const picco_journal_entry_t *e);

/* Merge journal entries into mutable index records: finished/fav
 * flags are OR-ed in, progress/open fields take the journal
 * values when newer (open_seq higher). Returns how many entries
 * were applied.
 *
 * folded_hashes/exact_hashes (either may be NULL, rec_count long)
 * are each record's folded and pre-fold exact-case path hashes,
 * computed by the caller from the string pool: an entry matches a
 * record under either key, so legacy exact-case journal entries
 * land on folded records and new folded entries land on a
 * pre-upgrade index. Without them only the stored path_hash
 * matches. An entry whose hash matches more than one record
 * under any key is skipped (collision fail-closed: the journal
 * cannot say which item it meant; owner-checked .bread/.mread
 * still mark the right one).
 *
 * Precedence: exact-key (legacy) entries apply before folded-key
 * ones. Folded entries are only written by post-fold firmware,
 * so a folded clear/finish is newer than the frozen legacy entry
 * it supersedes, while a partial folded open line still cannot
 * erase a legacy finish (only a tombstone clears).
 *
 * Clearing: an entry with flags==0 and progress 0 is a tombstone
 * (un-favorite / mark unread): it clears FINISHED|FAV on the record. */
size_t picco_journal_merge(picco_libidx_rec_t *recs, size_t rec_count,
                           const picco_journal_entry_t *entries,
                           size_t entry_count,
                           const uint32_t *folded_hashes,
                           const uint32_t *exact_hashes);

/* Finished verdict combining a legacy exact-key entry and a
 * folded-key entry for the same item (either may be absent):
 * the folded entry wins when it finishes or clears, a partial
 * folded open line leaves the legacy verdict standing. */
static inline bool picco_journal_finish_combine(bool exact_present,
                                                uint32_t exact_flags,
                                                bool folded_present,
                                                uint32_t folded_flags)
{
    bool finished = exact_present &&
                    (exact_flags & PICCO_LIBIDX_F_FINISHED) &&
                    !(exact_flags & PICCO_JOURNAL_F_CLEARED);
    if (folded_present) {
        if (folded_flags & PICCO_JOURNAL_F_CLEARED)
            finished = false;
        else if (folded_flags & PICCO_LIBIDX_F_FINISHED)
            finished = true;
    }
    return finished;
}

/* Counts over merged records, for Home/Fav-Recent headers. Any
 * output may be NULL. */
void picco_journal_counts(const picco_libidx_rec_t *recs, size_t rec_count,
                          size_t *finished, size_t *unread, size_t *fav);

#ifdef __cplusplus
}
#endif
