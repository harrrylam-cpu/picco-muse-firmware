/* Manga slider seek arithmetic (pure, host-tested). */
#pragma once

#include <stdbool.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_MANGA_SLIDER_STEPS 40

/* Loaded-guard probe verdict for a persisted state file: only
 * UNREADABLE (exists but transient read failure) blocks saving
 * over it; ABSENT is fresh and CORRUPT is repair-by-rewrite. */
enum picco_state_probe {
    PICCO_STATE_VALID,
    PICCO_STATE_ABSENT,
    PICCO_STATE_CORRUPT,
    PICCO_STATE_UNREADABLE,
};
static inline bool picco_state_probe_blocks_save(enum picco_state_probe v)
{
    return v == PICCO_STATE_UNREADABLE;
}

/* Tap step 0..39 -> page, clamped. */
static inline int picco_manga_page_for_step(int step, int count)
{
    if (count <= 1) return 0;
    if (step < 0) step = 0;
    if (step >= PICCO_MANGA_SLIDER_STEPS)
        step = PICCO_MANGA_SLIDER_STEPS - 1;
    return (int)((long long)step * (count - 1) /
                 (PICCO_MANGA_SLIDER_STEPS - 1));
}

/* Display page for a saved place against the pages present now.
 * Opening a chapter while sync is partial (or pages are temporarily
 * missing) left the saved page past the current count: the old
 * clamp-to-last then persisted on open and wiped the real place,
 * same bug the book reader had. Clamp the display to the last
 * present page and set *preserve_saved so the caller does not
 * overwrite the stored place (or mark the chapter finished on the
 * clamped page); once the missing pages land, resume is exact. */
static inline int picco_manga_resume_page(int saved, int count,
                                          bool *preserve_saved)
{
    if (preserve_saved) *preserve_saved = false;
    if (count <= 0 || saved <= 0) return 0;
    if (saved < count) return saved;
    if (preserve_saved) *preserve_saved = true;
    return count - 1;
}

/* Page-table capacity to try on a folder open: full cap from
 * nothing, else double toward it. A pressured first open that
 * landed 128 slots used to cap every later chapter at 128 pages
 * until reboot; retrying growth each open recovers as pressure
 * eases, keeping the old table when allocation fails. */
static inline int picco_manga_cap_grow_target(int current, int max_cap)
{
    if (max_cap <= 0) return 0;
    if (current <= 0) return max_cap;
    if (current >= max_cap) return max_cap;
    int doubled = current * 2;
    return doubled < max_cap ? doubled : max_cap;
}

/* May this page persist? While preserving a saved place past the
 * present count, sitting on the clamped page must not overwrite
 * it -- but once Harry has moved away and saved another page,
 * returning to the clamp is a real position and must save. */
static inline bool picco_manga_pos_save_ok(bool preserve, int idx,
                                           int preserved_idx, bool moved)
{
    return !preserve || moved || idx != preserved_idx;
}

/* Latches after a position/total save attempt: preserve_moved
 * sets only when the .mpos write actually landed (a failed write
 * latching it let returning to the clamp overwrite the real
 * saved place past the present count); the .mpag total records
 * as handled only when its write landed and the stale-.mread
 * clear did not fail. */
static inline bool picco_manga_preserve_moved_after(bool moved, int idx,
                                                    int preserved_idx,
                                                    bool write_ok)
{
    return moved || (write_ok && idx != preserved_idx);
}
static inline bool picco_manga_mpag_record_after(bool write_ok,
                                                 bool clear_failed)
{
    return write_ok && !clear_failed;
}

/* Chapter total changed while not on the last page: what to do
 * with a possibly stale .mread finish? A valid finish below the
 * new total clears (chapter grew, new pages unread). An
 * UNREADABLE marker retries: the old state_read folded it to 0
 * ("never finished"), recorded the new total handled, and never
 * revisited the clear, so the stale marker + journal finish kept
 * the grown chapter in the Read deletion queue. Absent/corrupt
 * keep (no marker evidence; a journal-only finish is not
 * provable here without reading the journal). */
enum picco_manga_mread_clear {
    PICCO_MANGA_MREAD_KEEP,
    PICCO_MANGA_MREAD_CLEAR,
    PICCO_MANGA_MREAD_RETRY,
};
static inline enum picco_manga_mread_clear
picco_manga_mread_clear_action(enum picco_state_probe v,
                               unsigned done, int count)
{
    if (v == PICCO_STATE_UNREADABLE) return PICCO_MANGA_MREAD_RETRY;
    if (v == PICCO_STATE_VALID && done > 0 && count > 0 &&
        done < (unsigned)count)
        return PICCO_MANGA_MREAD_CLEAR;
    return PICCO_MANGA_MREAD_KEEP;
}

/* Journal-only finish (marker absent/corrupt: wiped by a sync
 * mirror, or its write failed after the journal append landed):
 * the journal overlay alone keeps a grown chapter in the Read
 * deletion queue. Clearing needs BOTH proofs -- the journal says
 * finished, and the recorded .mpag total is below the count now
 * (growth; without it, paging back into a finished chapter would
 * un-finish it). An unreadable .mpag may still hold the growth
 * proof, and an unreadable journal may still hold the finish:
 * either unknown retries instead of recording the total handled
 * (the caller preserves the old .mpag on retry, or overwriting
 * it destroys the proof). A valid/unreadable marker is the
 * .mread action's case, never this one. */
static inline enum picco_manga_mread_clear
picco_manga_journal_clear_action(enum picco_state_probe marker,
                                 enum picco_state_probe mpag,
                                 unsigned old_total, int count,
                                 bool journal_finished,
                                 bool journal_unknown)
{
    if (marker != PICCO_STATE_ABSENT && marker != PICCO_STATE_CORRUPT)
        return PICCO_MANGA_MREAD_KEEP;
    if (count <= 0) return PICCO_MANGA_MREAD_KEEP;
    if (mpag == PICCO_STATE_VALID) {
        if (old_total == 0 || old_total >= (unsigned)count)
            return PICCO_MANGA_MREAD_KEEP;
    } else if (mpag == PICCO_STATE_UNREADABLE) {
        /* Growth unproven until the recorded total reads back:
         * clearing now could un-finish a chapter Harry is merely
         * paging back through. Retry while a finish may exist. */
        return (journal_finished || journal_unknown)
                   ? PICCO_MANGA_MREAD_RETRY
                   : PICCO_MANGA_MREAD_KEEP;
    } else {
        return PICCO_MANGA_MREAD_KEEP;
    }
    if (journal_unknown) return PICCO_MANGA_MREAD_RETRY;
    return journal_finished ? PICCO_MANGA_MREAD_CLEAR
                            : PICCO_MANGA_MREAD_KEEP;
}

/* May the chapter mark itself finished (.mread, Read lane)?
 * Landing on the last page is not seeing it: open/seek save the
 * position BEFORE the render, and a lone progressive/corrupt last
 * page passes the name+size renderable check (truncated still
 * false at save time) then placeholders -- the old gate wrote
 * .mread over that placeholder and Delete-all-read could take
 * the chapter with its last page unseen, defeating
 * picco_manga_render_unseen. seen_idx is the page whose render
 * actually succeeded this open (-1 = none); only a seen last
 * page finishes the chapter. */
static inline bool picco_manga_finish_ok(int idx, int count,
                                         bool truncated,
                                         bool preserve,
                                         int seen_idx)
{
    return count > 0 && idx >= count - 1 && !truncated &&
           !preserve && seen_idx == idx;
}

/* Async-open landing apply: the open worker decodes with saves
 * suppressed, so nothing persists until the job lands. A
 * cancelled job (Back/Home escape, superseded tap) applies
 * nothing -- its explicit last page (prev chapter) must not
 * overwrite .mpos or mark the chapter finished unseen. A landed
 * decoded page is seen; a landed placeholder saves place only. */
enum picco_manga_open_apply {
    PICCO_MANGA_OPEN_APPLY_NONE,
    PICCO_MANGA_OPEN_APPLY_SEEN,
    PICCO_MANGA_OPEN_APPLY_SAVE,
};
static inline enum picco_manga_open_apply
picco_manga_open_apply(bool cancelled, bool decoded_ok)
{
    if (cancelled) return PICCO_MANGA_OPEN_APPLY_NONE;
    return decoded_ok ? PICCO_MANGA_OPEN_APPLY_SEEN
                      : PICCO_MANGA_OPEN_APPLY_SAVE;
}

/* Jump by delta pages (Harry: -10/+10), clamped to the chapter. */
static inline int picco_manga_jump(int page, int delta, int count)
{
    if (count <= 0) return 0;
    long long t = (long long)page + delta;   /* no int overflow */
    if (t < 0) t = 0;
    if (t >= count) t = count - 1;
    return (int)t;
}

/* Reading percent for footer/toast: page 1 of 44 is 2%, not 0%
 * (the old page/(count-1) gauge formula labelled the first page
 * 0% and only reached 100% on the last). Clamped, wild-safe. */
static inline int picco_manga_pct(int page, int count)
{
    if (count <= 0) return 0;
    if (page < 0) page = 0;
    if (page >= count) page = count - 1;
    int pct = (int)((long long)(page + 1) * 100 / count);
    return pct < 1 ? 1 : pct;   /* first page of 1000 is not 0% */
}

/* FAT is case-insensitive and paths reach here from mixed sources
 * (card scan, Drive manifest case, stored Recent/zoom keys): a
 * case-only rename must not split one series into two, make
 * shelf-level chapters siblings, or orphan the zoom key. ASCII
 * fold only, like the gone list; other bytes compare exact. */
static inline bool picco_manga__eq_ci(const char *a, const char *b,
                                      size_t n)
{
    for (size_t i = 0; i < n; i++) {
        unsigned char x = (unsigned char)a[i];
        unsigned char y = (unsigned char)b[i];
        if (x >= 'A' && x <= 'Z') x = (unsigned char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (unsigned char)(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

/* Same parent folder? Chapter siblings must share one: the list a
 * chapter was opened from may be Fav/Recent/Search, where the next
 * folder is a different series, not the next chapter. */
static inline bool picco_manga_same_parent(const char *a, const char *b)
{
    if (!a || !b) return false;
    /* Trailing slashes don't change the folder. */
    size_t na = strlen(a), nb = strlen(b);
    while (na > 1 && a[na - 1] == '/') na--;
    while (nb > 1 && b[nb - 1] == '/') nb--;
    const char *sa = NULL, *sb = NULL;
    for (size_t i = 0; i < na; i++) if (a[i] == '/') sa = a + i;
    for (size_t i = 0; i < nb; i++) if (b[i] == '/') sb = b + i;
    if (!sa || !sb) return false;
    size_t la = (size_t)(sa - a), lb = (size_t)(sb - b);
    if (la != lb || !picco_manga__eq_ci(a, b, la)) return false;
    /* Shelf-level chapters are not siblings: their parent is the
     * shelf itself, so "next chapter" jumped to a different series. */
    if ((la == 13 && (picco_manga__eq_ci(a, "/sdcard/manga", 13) ||
                      picco_manga__eq_ci(a, "/sdcard/books", 13))) ||
        (la == 5 && (picco_manga__eq_ci(a, "manga", 5) ||
                     picco_manga__eq_ci(a, "books", 5))))
        return false;
    return true;
}

/* Same series = same first folder under either shelf (chapters may
 * nest under Vol/sub-chapter folders below it). A CBZ opened from
 * under books/ is still manga and Search/Recent/Fav mix shelves, so
 * both prefixes strip; the old manga-only strip left books paths
 * with an empty first component and ANY two books chapters counted
 * as one series, jumping Next/Prev into a different series. A loose
 * chapter at the shelf root only continues to its parent. */
static inline bool picco_manga_same_series(const char *a, const char *b)
{
    if (!a || !b) return false;
    const char *ra = a, *rb = b;
    if (picco_manga__eq_ci(ra, "/sdcard/manga/", 14) ||
        picco_manga__eq_ci(ra, "/sdcard/books/", 14)) ra += 14;
    else if (picco_manga__eq_ci(ra, "manga/", 6) ||
             picco_manga__eq_ci(ra, "books/", 6)) ra += 6;
    if (picco_manga__eq_ci(rb, "/sdcard/manga/", 14) ||
        picco_manga__eq_ci(rb, "/sdcard/books/", 14)) rb += 14;
    else if (picco_manga__eq_ci(rb, "manga/", 6) ||
             picco_manga__eq_ci(rb, "books/", 6)) rb += 6;
    const char *sa = strchr(ra, '/');
    const char *sb = strchr(rb, '/');
    if (!sa || !sb || sa == ra || sb == rb)
        return picco_manga_same_parent(a, b);
    return (sa - ra) == (sb - rb) &&
           picco_manga__eq_ci(ra, rb, (size_t)(sa - ra));
}

/* Per-series zoom key match: the key is the series folder (chapter
 * under it) or, for a shelf-level chapter, the chapter itself.
 * A bare prefix must not match a longer sibling name. */
static inline bool picco_manga_zoom_key_matches(const char *key,
                                                const char *chapter)
{
    if (!key || !key[0] || !chapter || !chapter[0]) return false;
    size_t n = strlen(key);
    while (n > 1 && key[n - 1] == '/') n--;   /* trailing slash forgiven */
    /* A shelf/root key (stale zoom.txt, hand edit) would zoom every
     * series; the writer only ever stores a series folder or a
     * shelf-level chapter itself. */
    if ((n == 7 && picco_manga__eq_ci(key, "/sdcard", 7)) ||
        (n == 13 && (picco_manga__eq_ci(key, "/sdcard/manga", 13) ||
                     picco_manga__eq_ci(key, "/sdcard/books", 13))) ||
        (n == 5 && (picco_manga__eq_ci(key, "manga", 5) ||
                    picco_manga__eq_ci(key, "books", 5))))
        return false;
    return picco_manga__eq_ci(chapter, key, n) &&
           (chapter[n] == '\0' || chapter[n] == '/');
}

/* A zoom render failure drops (and forgets) the per-series zoom
 * only when the fit retry renders: then zoom really was the
 * problem. A corrupt page failing both must not erase the zoom
 * preference Harry set for the series. */
static inline bool picco_manga_zoom_drop_on_fit(bool zoom_failed,
                                                bool fit_ok)
{
    return zoom_failed && fit_ok;
}

/* Footer page filename, ellipsized to a byte budget while keeping
 * the extension: "a-very-long-page-name.png" at 14 bytes is
 * "a-very-....png", never "a-very-long..." with the format cut off
 * (the extension is what tells Harry a converted .png from the
 * stale progressive .jpg beside it). The UI retries with smaller
 * budgets until the result fits its pixel width. UTF-8 safe: the
 * stem cut backs off to a codepoint boundary. A name with no
 * usable extension (dotfile, over-long suffix) ellipsizes plainly. */
static inline void picco_manga_footer_name(char *out, size_t cap,
                                           const char *name,
                                           size_t max_chars)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!name) return;
    if (max_chars > cap - 1) max_chars = cap - 1;
    size_t n = strlen(name);
    if (n <= max_chars) {
        memcpy(out, name, n + 1);
        return;
    }
    if (max_chars < 4) {   /* no room for "..." plus anything */
        size_t cut = max_chars;
        while (cut > 0 && ((unsigned char)name[cut] & 0xC0) == 0x80)
            cut--;
        memcpy(out, name, cut);
        out[cut] = '\0';
        return;
    }
    const char *dot = NULL;
    for (size_t i = 0; i < n; i++)
        if (name[i] == '.') dot = name + i;
    size_t ext = dot ? n - (size_t)(dot - name) : 0;   /* incl. dot */
    if (dot && dot != name && ext >= 2 && ext <= 8 &&
        max_chars > ext + 3) {
        size_t stem = max_chars - 3 - ext;
        while (stem > 0 && ((unsigned char)name[stem] & 0xC0) == 0x80)
            stem--;
        memcpy(out, name, stem);
        memcpy(out + stem, "...", 3);
        memcpy(out + stem + 3, dot, ext + 1);
        return;
    }
    size_t stem = max_chars - 3;
    while (stem > 0 && ((unsigned char)name[stem] & 0xC0) == 0x80)
        stem--;
    memcpy(out, name, stem);
    memcpy(out + stem, "...", 4);
}

#ifdef __cplusplus
}
#endif

/* A fit render that failed means the page was never seen: a lone
 * progressive/CMYK JPEG (no converted twin for dedupe to sniff),
 * a corrupt PNG, a vanished file. Name+size renderable checks at
 * open cannot see those, so without this the chapter marked
 * itself finished over a placeholder page and Delete-all-read
 * could take it unseen. OOM is transient (the retry after
 * dropping caches may show the page) and a bad index attempted
 * no page, so neither counts. esp_err values, kept literal so
 * this header stays host-pure: ESP_OK 0, ESP_ERR_NO_MEM 0x101,
 * ESP_ERR_INVALID_ARG 0x102. */
static inline bool picco_manga_render_unseen(int err)
{
    return err != 0 && err != 0x101 && err != 0x102;
}

/* Folder JPEG whole-file load outcome. A page over the 2 MiB
 * feasible cap (whole file beside gray+decode in ~2.7 MB heap;
 * strip decoder streams larger pages fine, this is only its
 * refused-page fallback)
 * (landscape spread / progressive / EXIF-rotated scanlation pages
 * the strip decoder refused) is a deterministic refusal, not OOM:
 * labelling it NO_MEM made the caller drop its prefetch cache and
 * cover thumbs and retry the same failure 4x with backoff on
 * every visit, and the placeholder said out-of-memory/try-again
 * for a page that can never load that way. esp_err literals:
 * ESP_FAIL -1, ESP_ERR_NO_MEM 0x101, ESP_ERR_NOT_SUPPORTED 0x106. */
static inline int picco_manga_jpeg_load_err(long sz, bool alloc_ok)
{
    if (sz <= 0) return -1;
    if (sz > 2L * 1024L * 1024L) return 0x106;
    if (!alloc_ok) return 0x101;
    return 0;
}

/* Manga GIF decode width: box-average scratch is 7 B/px
 * (sums+counts+tmp) + 16 KiB LZW, held beside the whole GIF file.
 * At 480x800 scratch alone is ~2.3 MB, past the ~1.8 MB free
 * beside retained caches+gray, so every GIF page failed NO_MEM
 * and retried 4x. Decode narrower as the file grows so
 * file+scratch stays feasible; past the cap is deterministic. */
#define PICCO_MANGA_GIF_MAX_BYTES (1792u * 1024u)
static inline int picco_manga_gif_dw(size_t len, int W)
{
    if (len == 0 || len > PICCO_MANGA_GIF_MAX_BYTES || W <= 0) return 0;
    int dw = len <= 512u * 1024u ? 320
             : len <= 1024u * 1024u ? 240
             : len <= 1408u * 1024u ? 160 : 120;
    return dw < W ? dw : W;
}

/* Side-key/button turn while the chapter-end card is up. Taps
 * and swipes are card-guarded, but keys turned the page UNDER
 * the card: prev went back to re-read while the 15 s auto-next
 * countdown kept running and then jumped to the next chapter
 * anyway ("tap anything to stay" never reached the keys), and
 * next re-showed the card and re-armed the countdown. Next is
 * the card's Next-chapter choice now; prev dismisses the card
 * (countdown cancelled with it) and turns back. */
enum picco_endcard_turn {
    PICCO_ENDCARD_TURN_NONE,
    PICCO_ENDCARD_TURN_NEXT,
    PICCO_ENDCARD_TURN_DISMISS,
};
static inline enum picco_endcard_turn
picco_endcard_turn_action(bool endcard, int dir)
{
    if (!endcard || dir == 0) return PICCO_ENDCARD_TURN_NONE;
    return dir > 0 ? PICCO_ENDCARD_TURN_NEXT
                   : PICCO_ENDCARD_TURN_DISMISS;
}

/* Chapter jump that lands where Harry already is is no jump. */
static inline int picco_manga_jump_or_none(int cur, int target)
{
    return target == cur ? -1 : target;
}

/* Next/prev-page prefetch PSRAM gate. The app XIPs from PSRAM:
 * .ext_ram.dummy reserves ~4.94 MB of the 8 MB for text+rodata and
 * EXT_RAM_BSS takes ~343 KB, leaving a ~2.7 MB heap. The old
 * 1.5 MB gate therefore blocked prefetch in normal reading and
 * every turn paid a serial decode (Harry: 2-3 s). A strip decode's
 * transient is <=128 KB including the retained 48 KB slot; a gray
 * fallback that cannot allocate fails NO_MEM, publishes nothing,
 * and marks nothing unseen. 300 KB free is the real need. */
#define PICCO_MANGA_PREFETCH_MIN_PSRAM 300000
static inline bool picco_manga_prefetch_psram_ok(size_t free_bytes)
{
    return free_bytes > PICCO_MANGA_PREFETCH_MIN_PSRAM;
}

/* A turn landing while prefetch still decodes the prev page skips
 * its spawn (busy flag), leaving the new next page cold. The
 * finishing prefetch task chains one for the page Harry is on now,
 * same chapter generation and not zoomed (zoom renders differ). */
static inline bool picco_manga_prefetch_chain(int spawned_page,
                                              int current_page,
                                              bool same_gen, bool zoom,
                                              bool in_reader)
{
    /* in_reader: leaving the chapter grid does not bump the
     * generation, so a prefetch finishing after Harry backs out
     * must not chain (its low-PSRAM branch would free cover
     * thumbs cross-task while the UI draws the grid). */
    return same_gen && !zoom && in_reader && current_page >= 0 &&
           current_page != spawned_page;
}

/* Stale-prev abort: the prev decode runs after next, and during a
 * rapid forward run Harry has already turned past the spawn page,
 * so decoding prev only delays the chain that starts the new
 * next decode. Skip prev once he has moved on; at reading pace
 * (still on spawn page) prev decodes, preserving instant-prev. */
static inline bool picco_manga_prefetch_decode_slot(int spawned_page,
                                                    int current_page,
                                                    bool prev_slot)
{
    return !prev_slot || current_page == spawned_page;
}

/* A prefetch publishes only for the chapter generation captured
 * when it was spawned. Capturing at task start instead let a task
 * spawned for the old chapter but first scheduled after a new
 * chapter open bumped the generation decode the old chapter's
 * page and publish it under the new generation: turning to that
 * page number in the new chapter showed the previous series'
 * page and marked it seen. */
static inline bool picco_manga_prefetch_publish_ok(int spawn_gen,
                                                   int current_gen,
                                                   bool decode_ok)
{
    return decode_ok && spawn_gen == current_gen;
}

/* Prefetch spawn claim, taken under the cache mutex so the
 * check-and-set is atomic across the UI task and the finishing
 * prefetch task. The chain spawn passes owned=true: ownership
 * transfers to the chained task without busy ever dropping --
 * clearing busy before the chain let a page turn in that window
 * spawn a second task, and both decoded into the same cache
 * slots while the UI copied one out (torn page, marked seen).
 * An owned claim with busy clear is a caller bug: refuse. */
static inline bool picco_manga_prefetch_claim(bool *busy, bool owned)
{
    if (owned) return *busy;
    if (*busy) return false;
    *busy = true;
    return true;
}
