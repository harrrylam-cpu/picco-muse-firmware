/*
 * BOOX Picco — unified library index records (approved queue item 1,
 * slice 1b core). Pure C, no allocation, no ESP-IDF dependencies:
 * the caller supplies the record array, string pool and hash scratch
 * (PSRAM on device, stack/static in host tests).
 *
 * Slice 1c wired capture into sync: the books/manga pass feeds the
 * builder and serializes to /sdcard/.picco_state/library.idx
 * (tmp+rename). Still dark — nothing reads it until the journal
 * merge (1d) and two-lane UI (1e) land.
 *
 * A record is one readable unit: a book file, a .cbz chapter, or a
 * manga chapter folder collapsed from its page files. The two-lane
 * read/unread UI reads PICCO_LIBIDX_F_FINISHED: finished items move
 * to the read lane, which is a manual deletion queue only — nothing
 * here ever auto-deletes.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "picco_library.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Record flags. Low bits mirror picco_lib_parsed_t flags so the
 * parser result can be carried over; finished/fav/new are index-only
 * state merged in from the journal at load time (slice 1c). */
#define PICCO_LIBIDX_F_SPECIAL  PICCO_LIB_F_SPECIAL
#define PICCO_LIBIDX_F_LANG_EN  PICCO_LIB_F_LANG_EN
#define PICCO_LIBIDX_F_FINISHED (1u << 8) /* read lane (manual delete queue) */
#define PICCO_LIBIDX_F_FAV      (1u << 9)
#define PICCO_LIBIDX_F_NEW      (1u << 10) /* added since last library open */
#define PICCO_LIBIDX_F_PAGES    (1u << 11) /* chapter folder, pages counted */

/* Fixed 64-byte record; strings live in the pool at *_off offsets. */
typedef struct {
    uint32_t path_hash;  /* folded FNV-1a of "/sdcard/<rel>", as reader .pos */
    uint32_t series_id;  /* picco_lib_series_id(series), 0 = standalone */
    int32_t vol_x100;
    int32_t chapter_x100;
    uint32_t size;       /* bytes, summed over pages, saturates */
    uint16_t pages;      /* page files in a chapter folder, else 0 */
    uint8_t kind;        /* picco_lib_kind_t */
    uint8_t progress_pct;
    uint32_t flags;      /* PICCO_LIBIDX_F_* */
    uint32_t added_ts;   /* newest page/file added time, 0 = unknown */
    uint32_t opened_ts;
    uint32_t open_seq;   /* monotonic open counter for Recent ordering */
    uint32_t title_off;
    uint32_t series_off;
    uint32_t author_off;
    uint32_t group_off;
    uint32_t path_off;   /* rel path, e.g. "manga/Gantz/Vol.01 Ch.0001" */
    uint32_t reserved;
} picco_libidx_rec_t;

/* One input file, as the sync manifest lists it (rel path, no leading
 * slash or /sdcard prefix). */
typedef struct {
    const char *path;
    uint32_t size;
    uint32_t added_ts;
} picco_libidx_entry_t;

typedef struct {
    picco_libidx_rec_t *recs;
    size_t rec_cap;
    size_t rec_count;
    char *pool;
    size_t pool_cap;
    size_t pool_len;
    uint32_t *slots;     /* hash scratch, slot_cap a power of two */
    size_t slot_cap;
    uint64_t *page_slots; /* seen page-path hashes, optional scratch */
    size_t page_slot_cap;
    size_t dropped;      /* units skipped: caps hit or unreadable */
} picco_libidx_builder_t;

/* Prepare a builder over caller storage. slots must hold at least
 * twice rec_cap entries for sane load; smaller still works, slower. */
void picco_libidx_builder_init(picco_libidx_builder_t *b,
                               picco_libidx_rec_t *recs, size_t rec_cap,
                               char *pool, size_t pool_cap,
                               uint32_t *slots, size_t slot_cap);

/* Optional seen-page scratch: with it, a duplicate manifest entry
 * for the same manga page (Drive can list one path twice) counts
 * once, like a duplicate book file already does; without it pages
 * count per entry. Caller storage, cap rounded down to a power of
 * two; size it well past the manifest file count. A full table
 * degrades to counting, never to dropping a real page. */
void picco_libidx_builder_page_scratch(picco_libidx_builder_t *b,
                                       uint64_t *slots, size_t cap);

/* Feed one manifest file. Manga page files collapse into their
 * chapter-folder record; book/.cbz files become their own record;
 * anything outside books/ and manga/, and non-readable extensions,
 * are ignored (not counted as dropped). Returns false only when a
 * readable unit had to be dropped for lack of room. */
bool picco_libidx_add(picco_libidx_builder_t *b,
                      const picco_libidx_entry_t *e);

/* Sort records for browsing: series (normalized key), then vol,
 * chapter (specials last via the parser's base offset), then title.
 * Standalone books (no series) sort by title among themselves after
 * series items of the same kind. Call once after all adds. */
void picco_libidx_sort(picco_libidx_builder_t *b);

/* Fav/Recent order: fill order[0..n) with record indices, newest
 * first (open_seq, then added_ts, then index for stability).
 * Sorting once replaces the UI's repeated best-remaining scan,
 * which was O(picks x records) and froze on a big index with many
 * deleted-since-sync ghosts to skip. Caller storage, n entries. */
void picco_libidx_recent_order(const picco_libidx_rec_t *recs, size_t n,
                               uint32_t *order);

/* Row a recently-opened item cut by a shelf cap may evict: the
 * lowest open_seq (oldest mtime on a tie), or -1 when cand_seq
 * does not beat that row. The Books shelf cap keeps newest-mtime
 * rows before the Recent sort, so without this a book re-opened
 * yesterday under 384 newer books never reaches the shelf. */
int picco_libidx_recent_victim(const uint32_t *seqs,
                               const uint32_t *mtimes, int n,
                               uint32_t cand_seq);

/* Distinct series_id != 0 count. */
size_t picco_libidx_series_count(const picco_libidx_builder_t *b);

/* May a finished pass replace the on-card index? Only a complete
 * pass with nothing dropped. An empty result (valid manifest with
 * items:[]) never replaces an existing index — an empty Drive reply
 * is far more likely a script/account mismatch than a wiped library,
 * and a 0-record index zeroes counts/search/lanes. With no previous
 * index an empty write is harmless (first sync, empty Drive). */
/* local_complete: the shelf walk saw every local file. Total
 * shrink refuses only without it -- with a complete walk a big
 * total drop is Harry deleting local-only files, and refusing
 * would freeze the index (deleted locals in Search/counts, new
 * Drive books never indexed) on every later sync. Manifest
 * shrink is guarded separately on manifest counts. */
bool picco_libidx_replace_ok(bool complete, size_t rec_count,
                             size_t dropped, size_t prev_count,
                             bool local_complete);
/* A complete manifest listing under half the previous library
 * (prev > 20) is a partial reply (cache-walk/permission error),
 * not a mass deletion: refuse index/mirror/sizes rewrites. */
bool picco_libidx_shrink_refused(size_t rec_count, size_t prev_count);

/* May a complete pass heal a prev_unknown state (torn index header
 * and/or torn .manifest sidecar) by replacing the index and
 * rewriting the sidecar, while mirror/purge/sizes stay blocked
 * that sync? Only when the manifest provably is not a halved
 * reply, else healing would launder the halved count into the
 * trusted sidecar baseline and the next sync would mirror-delete
 * the missing half. Valid sidecar: not shrink-refused vs
 * prev_manifest. Header only: manifest*2 >= prev_total
 * (prev_manifest <= prev_total). Both torn: no baseline, fail
 * closed. An empty or partial pass never heals. */
bool picco_libidx_heal_ok(bool complete, size_t manifest_count,
                          bool prev_total_known, size_t prev_total,
                          bool sidecar_valid, size_t prev_manifest);

/* A card-relative path the sync-time local scan may feed the
 * builder: under books/ or manga/ (case-insensitive, FAT), no
 * hidden component, no .part/.bak staging suffix. Local-only
 * adds (USB/upload/SD) index beside Drive items this way; the
 * builder dedupes manifest duplicates. */
bool picco_libidx_local_scan_path(const char *rel_path);

/* Canonical name for an orphan download-swap .bak: a crash or
 * power loss between the swap's two renames (canonical -> .bak,
 * .part -> canonical) parks the only copy of a book/manga page
 * in .bak, and the size-index hit then skips it without a stat,
 * so it stayed missing forever. True only when rel_path is a
 * .bak whose stripped name is itself a scannable shelf file;
 * the caller restores it only when the canonical is absent. */
bool picco_libidx_bak_canonical(const char *rel_path, char *out,
                                size_t out_cap);

/* Serialized form: 32-byte header, records, pool. Returns bytes
 * written, or 0 when out_cap is too small. */
size_t picco_libidx_serialize(const picco_libidx_builder_t *b,
                              uint32_t built_seq,
                              uint8_t *out, size_t out_cap);
size_t picco_libidx_serialized_size(const picco_libidx_builder_t *b);

/* Zero-copy view over a serialized buffer (e.g. library.idx in PSRAM).
 * Validates magic/version/lengths and every string offset. */
typedef struct {
    const picco_libidx_rec_t *recs;
    size_t rec_count;
    const char *pool;
    size_t pool_len;
    uint32_t built_seq;
} picco_libidx_view_t;

bool picco_libidx_open(const uint8_t *buf, size_t len,
                       picco_libidx_view_t *view);

/* Record by path_hash (progress/finished journal join), or NULL. */
const picco_libidx_rec_t *picco_libidx_find(const picco_libidx_view_t *v,
                                            uint32_t path_hash);

/* Record by rel path: folded-hash find, falling back to the
 * pre-fold exact-case hash so a library.idx built before the
 * fold still resolves until the next sync rebuild. The pool path
 * must match case-insensitively, so a hash collision never
 * returns a different book. */
const picco_libidx_rec_t *picco_libidx_find_path(
    const picco_libidx_view_t *v, const char *rel_path);

/* Folded FNV-1a of "/sdcard/<rel path>" — matches picco_reader
 * state files; case-variant spellings hash alike. */
uint32_t picco_libidx_path_hash(const char *rel_path);

/* Pre-fold exact-case hash, for dual find/journal matching only. */
uint32_t picco_libidx_path_hash_legacy(const char *rel_path);

#ifdef __cplusplus
}
#endif
