/* BOOX Picco — library read journal (see picco_journal.h). */
#include "picco_journal.h"
#include "picco_store_text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Strict unsigned field: digits only, no sign/overflow (sscanf %u on
 * a torn 20-digit run is UB, and %8x on a 9-digit hash shifts every
 * later field). Returns chars consumed, 0 on junk. */
static size_t parse_u32(const char *s, int hex, uint32_t *out)
{
    uint32_t v = 0;
    size_t i = 0;
    for (;; i++) {
        char c = s[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        uint32_t base = hex ? 16u : 10u;
        if (v > (UINT32_MAX - (uint32_t)d) / base) return 0;
        v = v * base + (uint32_t)d;
    }
    if (!i || (hex && i > 8)) return 0;
    *out = v;
    return i;
}

void picco_journal_fold(picco_journal_entry_t *acc,
                        const picco_journal_entry_t *e)
{
    if (!acc || !e || e->path_hash == 0) return;
    if (acc->path_hash == 0) {
        *acc = *e;
        if (acc->flags == 0 && acc->progress_pct == 0)
            acc->flags = PICCO_JOURNAL_F_CLEARED;
        return;
    }
    if (acc->path_hash != e->path_hash) return;
    /* Appenders write partial entries (open: flags=0 pct=1;
     * finish: seq=0), so accumulate instead of last-line-wins:
     * reopening a finished book must not erase finished/fav,
     * finishing must not erase open_seq. An explicit clear line
     * (flags==0 && pct==0) is the tombstone. */
    if ((e->flags & PICCO_JOURNAL_F_CLEARED) ||
        (e->flags == 0 && e->progress_pct == 0)) {
        acc->flags = PICCO_JOURNAL_F_CLEARED;
        acc->progress_pct = e->progress_pct;
    } else {
        if (e->flags & (PICCO_LIBIDX_F_FINISHED | PICCO_LIBIDX_F_FAV))
            acc->flags &= ~PICCO_JOURNAL_F_CLEARED;
        acc->flags |= e->flags;
        if (e->progress_pct > acc->progress_pct)
            acc->progress_pct = e->progress_pct;
    }
    if (e->open_seq > acc->open_seq) acc->open_seq = e->open_seq;
    if (e->opened_ts > acc->opened_ts) acc->opened_ts = e->opened_ts;
}

size_t picco_journal_parse(const char *text, size_t len,
                           picco_journal_entry_t *out, size_t cap)
{
    if (!text || !out || cap == 0) return 0;
    size_t n = 0;
    size_t i = 0;
    while (i < len) {
        size_t line_end = i;
        while (line_end < len && text[line_end] != '\n') line_end++;
        size_t line_len = line_end - i;
        /* Torn append (crash mid-write): final line without \n is
         * incomplete; require all 5 fields too, else a partial line
         * could clear finished/fav with zeroed fields. */
        if (line_end < len && line_len > 0 && line_len < 96) {
            char line[96];
            memcpy(line, text + i, line_len);
            line[line_len] = '\0';
            uint32_t hash = 0, flags = 0, pct = 0, seq = 0, ts = 0;
            /* Exactly "hash flags pct seq ts" (+ optional CR from a
             * Windows/USB edit): any junk, sign, or overflow rejects
             * the whole line instead of shifting fields. */
            const char *q = line;
            size_t used = parse_u32(q, 1, &hash);
            bool ok = used > 0;
            uint32_t *fields[4] = {&flags, &pct, &seq, &ts};
            for (int k = 0; ok && k < 4; k++) {
                q += used;
                if (*q != ' ') { ok = false; break; }
                used = parse_u32(++q, 0, fields[k]);
                ok = used > 0;
            }
            if (ok) {
                q += used;
                if (*q == '\r') q++;
                ok = *q == '\0';
            }
            if (ok && hash != 0) {
                picco_journal_entry_t e = {
                    .path_hash = hash,
                    .flags = flags & (PICCO_LIBIDX_F_FINISHED |
                                      PICCO_LIBIDX_F_FAV |
                                      PICCO_JOURNAL_F_CLEARED),
                    .progress_pct = (uint8_t)(pct > 100 ? 100 : pct),
                    .open_seq = seq,
                    .opened_ts = ts,
                };
                /* CLEARED only counts alone: an all-bits junk
                 * flags field is fin|fav, not a tombstone. */
                if (e.flags & (PICCO_LIBIDX_F_FINISHED | PICCO_LIBIDX_F_FAV))
                    e.flags &= ~PICCO_JOURNAL_F_CLEARED;
                size_t slot = n;
                for (size_t j = 0; j < n; j++)
                    if (out[j].path_hash == e.path_hash) { slot = j; break; }
                if (slot == n) {
                    if (n >= cap) { i = line_end + 1; continue; }
                    if (e.flags == 0 && e.progress_pct == 0)
                        e.flags = PICCO_JOURNAL_F_CLEARED;
                    out[n++] = e;
                } else {
                    picco_journal_fold(&out[slot], &e);
                }
            }
        }
        i = line_end + 1;
    }
    return n;
}

size_t picco_journal_format(const picco_journal_entry_t *e,
                            char *out, size_t cap)
{
    if (!e || !out || cap == 0) return 0;
    int w = snprintf(out, cap, "%08x %u %u %u %u\n",
                     (unsigned)e->path_hash, (unsigned)e->flags,
                     (unsigned)e->progress_pct, (unsigned)e->open_seq,
                     (unsigned)e->opened_ts);
    if (w < 0 || (size_t)w >= cap) return 0;
    return (size_t)w;
}

bool picco_journal_append(const char *file,
                          const picco_journal_entry_t *e)
{
    if (!file || !e || e->path_hash == 0) return false;
    char line[96];
    if (picco_journal_format(e, line, sizeof(line)) == 0) return false;
    /* The journal can be the first state write on a fresh card
     * (open/finish before any marker): without the parent dir the
     * append silently failed and, for a finish, was never retried
     * once the marker existed. Best-effort, EEXIST is fine. */
    const char *slash = strrchr(file, '/');
    if (slash && slash != file && slash - file < 192) {
        char dir[192];
        memcpy(dir, file, (size_t)(slash - file));
        dir[slash - file] = '\0';
        mkdir(dir, 0775);
    }
    if (!picco_bak_restore(file)) return false;
    FILE *f = fopen(file, "ab+");
    if (!f) return false;
    /* Torn last line (crash mid-append, USB edit without final
     * newline): start fresh or this entry glues onto the tail and
     * parse rejects both. Append mode still writes at the end. */
    bool ok = true;
    if (fseek(f, 0, SEEK_END) == 0 && ftell(f) > 0 &&
        fseek(f, -1, SEEK_END) == 0 && fgetc(f) != '\n')
        ok = fputc('\n', f) != EOF;
    if (ok) ok = fputs(line, f) >= 0;
    if (fclose(f) != 0) ok = false;
    return ok;
}

/* Which key an entry matched a record under. Stored is the
 * no-pool fallback; with pool hashes supplied the stored hash
 * equals one of them in any legit index, and a stored hash equal
 * to neither is corrupt/foreign, so it never matches. */
enum journal_key { JOURNAL_KEY_NONE = 0, JOURNAL_KEY_EXACT,
                   JOURNAL_KEY_FOLDED, JOURNAL_KEY_STORED };

static enum journal_key journal_entry_key(
    const picco_libidx_rec_t *rec, uint32_t entry_hash,
    const uint32_t *folded_hashes, const uint32_t *exact_hashes,
    size_t i)
{
    if (exact_hashes && entry_hash == exact_hashes[i] &&
        !(folded_hashes && entry_hash == folded_hashes[i]))
        return JOURNAL_KEY_EXACT;
    if (folded_hashes && entry_hash == folded_hashes[i])
        return JOURNAL_KEY_FOLDED;
    if (!folded_hashes && !exact_hashes &&
        entry_hash == rec->path_hash)
        return JOURNAL_KEY_STORED;
    return JOURNAL_KEY_NONE;
}

static void journal_apply(picco_libidx_rec_t *rec,
                          const picco_journal_entry_t *e)
{
    if ((e->flags & PICCO_JOURNAL_F_CLEARED) ||
        (e->flags == 0 && e->progress_pct == 0)) {
        rec->flags &= ~(PICCO_LIBIDX_F_FINISHED | PICCO_LIBIDX_F_FAV);
        rec->progress_pct = e->progress_pct;
    } else {
        rec->flags |= e->flags;
        if (e->progress_pct > rec->progress_pct)
            rec->progress_pct = e->progress_pct;
        if (e->flags & PICCO_LIBIDX_F_FINISHED)
            rec->progress_pct = 100;
    }
    if (e->open_seq > rec->open_seq) rec->open_seq = e->open_seq;
    if (e->opened_ts > rec->opened_ts) rec->opened_ts = e->opened_ts;
}

size_t picco_journal_merge(picco_libidx_rec_t *recs, size_t rec_count,
                           const picco_journal_entry_t *entries,
                           size_t entry_count,
                           const uint32_t *folded_hashes,
                           const uint32_t *exact_hashes)
{
    if (!recs || !entries) return 0;
    size_t applied = 0;
    /* Two phases: legacy exact-key entries first, folded-key
     * (post-fold, newer) entries second; see header precedence.
     * Stored-key entries ride the folded phase. */
    for (int phase = 0; phase < 2; phase++) {
        for (size_t j = 0; j < entry_count; j++) {
            const picco_journal_entry_t *e = &entries[j];
            /* 32-bit hash collision: the entry hash matches more
             * than one record under some key, so it cannot say
             * which item it meant. Fail closed — owner-checked
             * .bread/.mread still mark the right item; guessing
             * could put the wrong book in Delete-all-read. */
            size_t sole = SIZE_MAX;
            enum journal_key sole_key = JOURNAL_KEY_NONE;
            bool ambiguous = false;
            for (size_t i = 0; i < rec_count; i++) {
                enum journal_key key = journal_entry_key(
                    &recs[i], e->path_hash, folded_hashes,
                    exact_hashes, i);
                if (key == JOURNAL_KEY_NONE) continue;
                if (sole != SIZE_MAX) { ambiguous = true; break; }
                sole = i;
                sole_key = key;
            }
            if (ambiguous || sole == SIZE_MAX) continue;
            bool legacy_phase = sole_key == JOURNAL_KEY_EXACT;
            if (legacy_phase != (phase == 0)) continue;
            journal_apply(&recs[sole], e);
            applied++;
        }
    }
    return applied;
}

void picco_journal_counts(const picco_libidx_rec_t *recs, size_t rec_count,
                          size_t *finished, size_t *unread, size_t *fav)
{
    size_t fin = 0, fav_n = 0;
    if (recs) {
        for (size_t i = 0; i < rec_count; i++) {
            if (recs[i].flags & PICCO_LIBIDX_F_FINISHED) fin++;
            if (recs[i].flags & PICCO_LIBIDX_F_FAV) fav_n++;
        }
    }
    if (finished) *finished = fin;
    if (unread) *unread = rec_count > fin ? rec_count - fin : 0;
    if (fav) *fav = fav_n;
}
