/* Reader paging / chapter / BMP-fit arithmetic (pure, host-tested). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Where a chapter jump lands. chaps[] are chapter start offsets in
 * ascending order; with at most one chapter the jump is a 10% step.
 * Returns false (and leaves *out alone) at the first/last chapter,
 * so the UI can say so instead of redrawing the same page. */
static inline bool picco_reader_chapter_target(const uint32_t *chaps, int n,
                                               size_t offset, int dir,
                                               size_t len, size_t *out)
{
    if (!out || len == 0 || offset >= len) return false;
    size_t target = offset;
    if (chaps && n > 1) {
        if (dir > 0) {
            /* Strictly past the current offset: a page that ends one
             * byte before a heading is not in that chapter yet, and
             * the old "> offset + 1" skipped the heading entirely. */
            bool found = false;
            for (int i = 0; i < n; ++i) {
                if ((size_t)chaps[i] > offset) {
                    target = chaps[i];
                    found = true;
                    break;
                }
            }
            if (!found) return false;
        } else {
            int cur = -1;
            for (int i = 0; i < n; ++i) {
                if ((size_t)chaps[i] <= offset) cur = i;
            }
            /* Well into a chapter: back to its start; at its start:
             * the one before. */
            if (cur >= 0 && offset - (size_t)chaps[cur] > 200)
                target = chaps[cur];
            else if (cur > 0)
                target = chaps[cur - 1];
            else
                target = 0;
        }
    } else {
        size_t step = len / 10;
        if (step == 0) step = 1;   /* a tiny book still moves */
        if (dir > 0) {
            if (offset + step >= len) return false;
            target = offset + step;
        } else {
            target = offset > step ? offset - step : 0;
        }
    }
    if (target == offset || target >= len) return false;
    *out = target;
    return true;
}

/* Push a page offset onto the bounded history, dropping the oldest
 * entry when full. The old "stop pushing at 64" left the top of the
 * stack at page 64, so Prev on page 100 jumped back 36 pages. */
static inline void picco_reader_history_push(size_t *hist, int *len,
                                             int cap, size_t offset)
{
    if (!hist || !len || cap <= 0) return;
    if (*len < 0) *len = 0;
    if (*len >= cap) {
        for (int i = 1; i < cap; ++i) hist[i - 1] = hist[i];
        *len = cap - 1;
    }
    hist[(*len)++] = offset;
}

/* Next plain-text load cap after a failed allocation, or 0 to
 * give up. The caller always tries its initial cap first -- the
 * exact file size for a small book -- so this only sizes retries:
 * halve, but never below the 256 KB floor a large book's window
 * needs to stay useful. (The old loop tested the floor before
 * the first attempt, so a txt/md under 256 KB never allocated
 * at all and failed NO_MEM however much PSRAM was free.) */
static inline size_t picco_reader_load_retry_cap(size_t cap)
{
    if (cap <= 256 * 1024) return 0;
    size_t half = cap / 2;
    return half < 256 * 1024 ? 256 * 1024 : half;
}

/* Previous-page start when there is no page history (just resumed):
 * step back roughly one page, then snap to a word boundary so the
 * page does not start mid-word. CJK/long-token text with no nearby
 * delimiter keeps the raw step (snapped off a UTF-8 continuation). */
static inline size_t picco_reader_prev_snap(const char *buf, size_t offset,
                                            size_t approx)
{
    if (!buf || offset == 0) return 0;
    if (approx == 0) approx = 650;
    if (offset <= approx) return 0;
    size_t t = offset - approx;
    while (t > 0 && ((unsigned char)buf[t] & 0xC0) == 0x80) t--;
    for (size_t i = t; i > 0 && t - i < 48; --i) {
        char c = buf[i - 1];
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r') return i;
    }
    return t;
}

/* Prev-snap clamped to the loaded window: a reader offset can sit
 * past the window after a failed reload (SD short read), and the
 * unbounded snap then reads hundreds of KB past the PSRAM buffer. */
static inline size_t picco_reader_prev_snap_bounded(const char *buf,
                                                    size_t len,
                                                    size_t offset,
                                                    size_t approx)
{
    if (!buf || len == 0) return 0;
    if (offset > len) offset = len;
    return picco_reader_prev_snap(buf, offset, approx);
}

/* Can the loaded window [base, base+len) render offset? A page
 * turn/chapter jump may only commit and save an offset this
 * holds for (or a reload just made it hold): committing an
 * outside offset after a failed reload blanks the page and
 * persists the blank place over Harry's real one. */
static inline bool picco_reader_window_contains(size_t base, size_t len,
                                                size_t offset)
{
    return len > 0 && offset >= base && offset - base < len;
}

/* May a delete forget the item's reading place/read state and
 * converted cache? Only after the removal itself landed: forgetting
 * first meant a failed delete (SD hiccup, partial tree) left the
 * book on the shelf with its place and read lane wiped. */
static inline bool picco_reader_forget_after_delete(bool removed)
{
    return removed;
}

/* Delete-forget capture: what to forget must be captured BEFORE the
 * removal lands -- stat/opendir fail on the just-deleted path, so a
 * post-delete walk wrote no journal tombstone and cleared no child
 * chapter state, and a re-added finished book/chapter resurrected
 * in the Read lane. The captured entry is hashes only (the state
 * filenames and the journal are both hash-keyed), so a whole series
 * captures in a few KB; apply runs only after a successful delete,
 * preserving forget-after-delete above. */
typedef struct {
    uint32_t state_hash;    /* folded .pos/.bread/.mpos/.mread/.mpag key */
    uint32_t journal_hash;  /* folded library-index path hash */
    /* Pre-fold exact-case keys for the same spelling: a legacy
     * state file / journal entry the migration could not move
     * (no owner line, collision) must die with the delete too,
     * or a re-add resurrects it. Equal to the folded key when
     * the spelling was already lowercase. */
    uint32_t legacy_state_hash;
    uint32_t legacy_journal_hash;
    bool tombstone;         /* write a journal CLEARED entry */
} picco_forget_entry_t;

/* Path identity is case-folded (ASCII A-Z -> a-z only, non-ASCII
 * bytes exact): FAT is case-insensitive, so the same chapter/book
 * reached under a different-case spelling (manifest/Search/Recent
 * vs card) is one item and must share one state key. This is the
 * single hash definition for state files, journal entries and
 * index records; picco_libidx_path_hash feeds it "/sdcard/"+rel.
 * The exact variant survives only to find pre-fold legacy keys
 * (dual-read, migration, forget) -- never for new writes. */
#define PICCO_FNV1A_INIT 2166136261u
static inline uint32_t picco_fnv1a_folded_mem(uint32_t h, const char *s,
                                              size_t len)
{
    if (!s) return h;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        h ^= c;
        h *= 16777619u;
    }
    return h;
}
static inline uint32_t picco_fnv1a_folded_str(uint32_t h, const char *s)
{
    return s ? picco_fnv1a_folded_mem(h, s, strlen(s)) : h;
}
static inline uint32_t picco_fnv1a_exact_str(uint32_t h, const char *s)
{
    if (!s) return h;
    for (const char *p = s; *p; ++p) {
        h ^= (uint8_t)*p;
        h *= 16777619u;
    }
    return h;
}

/* Folded FNV-1a over the full path: the key state_path_ext uses
 * for /sdcard/.picco_state/<hash>.<ext> filenames. */
static inline uint32_t picco_reader_state_hash(const char *path)
{
    return picco_fnv1a_folded_str(PICCO_FNV1A_INIT, path);
}

/* Pre-fold exact-case key, for dual-read/migration/forget only. */
static inline uint32_t picco_reader_state_hash_legacy(const char *path)
{
    return picco_fnv1a_exact_str(PICCO_FNV1A_INIT, path);
}

/* ASCII case-insensitive path equality (owner-line check: a state
 * file written under spelling A validates for spelling B, while a
 * genuinely different path -- hash collision -- still rejects). */
static inline bool picco_path_ci_equal(const char *a, const char *b)
{
    if (!a || !b) return a == b;
    for (;; a++, b++) {
        unsigned char ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return false;
        if (!ca) return true;
    }
}

/* State-file merge winner when a legacy exact-case file folds
 * onto an existing folded file (migration). Finished/total
 * markers (.bread/.mread/.mpag) take the max: either finished
 * wins, larger known total wins. Places (.pos/.mpos) take the
 * newer mtime -- both are Harry's places and recency is the only
 * signal -- with larger value on a tie (FAT 2 s resolution,
 * possibly unset clock). */
static inline bool picco_state_ext_is_place(const char *ext)
{
    return ext && (strcmp(ext, "pos") == 0 || strcmp(ext, "mpos") == 0);
}
static inline unsigned picco_state_merge_value(bool place,
                                               unsigned src,
                                               int64_t src_mtime,
                                               unsigned dst,
                                               int64_t dst_mtime)
{
    if (place && src_mtime != dst_mtime)
        return src_mtime > dst_mtime ? src : dst;
    return src > dst ? src : dst;
}

/* Parse a .picco_state filename "<8hex>.<ext>[.bak]" (ext one of
 * pos/bread/mpos/mread/mpag, case-insensitive: FAT may report any
 * case). ext_out receives the lowercase ext. False for anything
 * else (journal.txt, library.idx, marker, .tmp, over-long). */
static inline bool picco_state_filename_parse(const char *name,
                                              uint32_t *hash_out,
                                              char *ext_out,
                                              size_t ext_cap,
                                              bool *bak_out)
{
    static const char *const exts[] = {"pos", "bread", "mpos",
                                       "mread", "mpag"};
    if (!name || strlen(name) < 12) return false;
    uint32_t h = 0;
    for (int i = 0; i < 8; i++) {
        char c = name[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        h = h * 16u + (uint32_t)d;
    }
    if (name[8] != '.') return false;
    const char *ext = name + 9;
    size_t ext_len = 0;
    while (ext[ext_len] && ext[ext_len] != '.') ext_len++;
    bool bak = false;
    if (ext[ext_len] == '.') {
        const char *suf = ext + ext_len + 1;
        if (!picco_path_ci_equal(suf, "bak")) return false;
        bak = true;
    }
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++) {
        if (strlen(exts[i]) != ext_len) continue;
        bool same = true;
        for (size_t k = 0; k < ext_len; k++) {
            unsigned char c = (unsigned char)ext[k];
            if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
            if (c != (unsigned char)exts[i][k]) { same = false; break; }
        }
        if (!same) continue;
        if (hash_out) *hash_out = h;
        if (bak_out) *bak_out = bak;
        if (ext_out && ext_cap) {
            size_t n = ext_len < ext_cap - 1 ? ext_len : ext_cap - 1;
            memcpy(ext_out, exts[i], n);
            ext_out[n] = '\0';
        }
        return true;
    }
    return false;
}

/* Root is always captured (the shelf item Harry deleted);
 * descendants only when they are listable units -- page images
 * inside a chapter hold no state of their own, and capturing them
 * would let hundreds of pages crowd out later chapters. */
static inline bool picco_forget_capture_wanted(bool is_root, bool listable)
{
    return is_root || listable;
}

/* Append, merging a duplicate (all four hash keys equal: same
 * state files and journal entries, the tombstone flag ORs). A
 * same-folded entry with different legacy keys stays separate --
 * merging it would drop one spelling's legacy cleanup. False
 * when full/invalid: caller logs it, entries already captured
 * still apply. */
static inline bool picco_forget_list_add(picco_forget_entry_t *list,
                                         size_t cap, size_t *n,
                                         picco_forget_entry_t e)
{
    if (!list || !n || *n > cap) return false;
    for (size_t i = 0; i < *n; i++) {
        if (list[i].state_hash == e.state_hash &&
            list[i].journal_hash == e.journal_hash &&
            list[i].legacy_state_hash == e.legacy_state_hash &&
            list[i].legacy_journal_hash == e.legacy_journal_hash) {
            list[i].tombstone = list[i].tombstone || e.tombstone;
            return true;
        }
    }
    if (*n >= cap) return false;
    list[(*n)++] = e;
    return true;
}

/* Display offset for a saved place against the loaded window.
 * Fragmented PSRAM can halve the window below the saved offset of
 * a long novel: the old "past the end -> 0" then persisted 0 on
 * open and wiped the reader's place. When the window is truncated
 * and the saved place is beyond it, clamp the display to the last
 * page-ish of the window and set *preserve_saved so the caller
 * does not overwrite the stored place; a later open with RAM free
 * resumes exactly. Whole book loaded and saved past the end is a
 * stale place (book replaced/shortened): restart at 0. */
static inline size_t picco_reader_resume_offset(const char *buf, size_t saved,
                                                size_t len, bool truncated,
                                                bool *preserve_saved)
{
    if (preserve_saved) *preserve_saved = false;
    if (len == 0) return 0;
    if (saved < len) return saved;
    if (!truncated) return 0;
    if (preserve_saved) *preserve_saved = true;
    if (!buf) return 0;
    size_t t = len > 1024 ? len - 1024 : 0;
    while (t > 0 && ((unsigned char)buf[t] & 0xC0) == 0x80) t--;
    for (size_t i = t; i > 0 && t - i < 48; --i) {
        char c = buf[i - 1];
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r') return i;
    }
    return t;
}

/* May the current display offset be persisted? While a truncated
 * window / fresh converted prefix is preserving a saved place
 * beyond it, NOTHING saves: one turn off the clamp (Next, Prev,
 * chapter jump) used to persist clamp+-a-page over the real deep
 * place before conversion caught up. Preservation releases only
 * when the converted text reaches the saved place (or conversion
 * completes short of it: a stale place), see
 * picco_reader_preserve_release. */
static inline bool picco_reader_offset_save_ok(bool preserve_saved,
                                               size_t offset,
                                               size_t preserved_offset)
{
    (void)offset; (void)preserved_offset;
    return !preserve_saved;
}

/* Release preservation? avail = converted bytes now, saved = the
 * real place, complete = conversion finished, truncated = the
 * converted text is knowingly partial (PDF/txt window) so a place
 * past its end may still be real and must keep preserving. */
static inline bool picco_reader_preserve_release(size_t avail,
                                                 size_t saved,
                                                 bool complete,
                                                 bool truncated)
{
    if (avail > saved) return true;
    return complete && !truncated;
}

/* What the UI must do when a reader tick releases preservation.
 * Landing on the deep saved place moves the offset under the
 * clamp page still on screen: that page's measurement is stale,
 * so a Next tap (or a waited turn consumed the same tick) would
 * advance from the deep offset by clamp chars, skipping the
 * resume page unseen and persisting past it. Invalidate the
 * measurement, redraw onto the landed page, and drop any waited
 * turn. A release that leaves the offset where it was (Harry
 * browsed away, or the place was stale) needs none of that. */
typedef struct {
    bool invalidate_page;
    bool redraw;
    bool clear_wait;
} picco_reader_land_action_t;

static inline picco_reader_land_action_t
picco_reader_land_action(size_t offset_before, size_t offset_after)
{
    bool moved = offset_before != offset_after;
    picco_reader_land_action_t a = { moved, moved, moved };
    return a;
}

/* Manga chapter read state from its saved markers. mread_total is
 * the page count when the chapter was finished; actual_pages is the
 * count now (0 = unknown). A chapter that GREW after finishing
 * (pages added by a later sync) is in progress again, not Read --
 * the old code trusted .mread forever and the new pages sat in the
 * deletion queue. pages_replaced is the same-count twin: a page (or
 * nested archive) file newer than the .mread marker means the
 * edition was replaced after finishing, so the count matching
 * proves nothing -- demote like the .cbz/book mtime guards, or
 * Delete-all-read deletes the unread edition. Page reported is
 * 1-based. Returns 0 unread, 1 in progress, 2 read. */
static inline int picco_manga_state_decide(unsigned mread_total,
                                           bool mpos_present,
                                           unsigned mpos,
                                           int actual_pages,
                                           bool pages_replaced,
                                           int *page, int *pages)
{
    if (page) *page = 0;
    if (pages) *pages = 0;
    if (actual_pages < 0) actual_pages = 0;
    if (mread_total > 0 && !pages_replaced &&
        actual_pages <= (int)mread_total) {
        if (page) *page = (int)mread_total;
        if (pages) *pages = (int)mread_total;
        return 2;
    }
    if (mread_total == 0 && !mpos_present) return 0;
    int pg = mpos_present ? (int)mpos + 1 : (int)mread_total;
    if (pg < 1) pg = 1;
    if (actual_pages > 0 && pg > actual_pages) pg = actual_pages;
    if (page) *page = pg;
    if (pages) *pages = actual_pages;
    return 1;
}

/* Journal read-lane overlay: a journal finish restores Read (2)
 * only over an unread marker state (0) -- the .mread/.bread marker
 * was mirrored away by sync. It must never override a demotion to
 * in-progress (1): a chapter/book that grew, is incomplete, or was
 * replaced after finishing has unseen pages, and promoting it back
 * to Read puts them in the manual deletion queue. */
static inline int picco_journal_overlay_state(int state,
                                              bool journal_finished)
{
    if (state == 0 && journal_finished) return 2;
    return state;
}

/* Book finish marker vs the book file itself: a .bread written
 * before the file's mtime means the book was replaced or grew
 * after finishing (sync re-download, USB copy) -- the new
 * edition is unread, so demote to in-progress (1) instead of
 * leaving it in the Read deletion queue for Delete-all-read.
 * Manga chapters demote on page count; a book's converted length
 * is unknown from the shelf, so mtime order is the proof, the
 * same guard the .cbz shelf path uses. Unknown mtimes (stat
 * failed) fail closed to 1: a flapping "Reading" label is
 * recoverable, deleting an unread edition is not. Equal mtimes
 * (FAT 2 s granularity, finished right after download) stay
 * finished. */
static inline int picco_book_marker_state(unsigned bread,
                                          int64_t book_mtime,
                                          int64_t marker_mtime)
{
    if (bread == 0) return 0;
    if (book_mtime <= 0 || marker_mtime <= 0) return 1;
    return book_mtime > marker_mtime ? 1 : 2;
}

/* Fit w x h into W x H keeping shape (upscaling small pages too:
 * a 240x400 BMP used to sit in the top-left corner), centred. */
static inline void picco_bmp_fit_dims(int w, int h, int W, int H,
                                      int *dw, int *dh, int *ox, int *oy)
{
    int fw = W, fh = H;
    if (w > 0 && h > 0 && W > 0 && H > 0) {
        fh = (int)((int64_t)h * W / w);
        if (fh > H) {
            fh = H;
            fw = (int)((int64_t)w * H / h);
        }
        if (fw < 1) fw = 1;
        if (fh < 1) fh = 1;
        if (fw > W) fw = W;
        if (fh > H) fh = H;
    }
    if (dw) *dw = fw;
    if (dh) *dh = fh;
    if (ox) *ox = (W - fw) / 2;
    if (oy) *oy = (H - fh) / 2;
}

/* BMP page header sanity, incl. the pixel offset against the real
 * file size: a crafted data_off near 4 GB overflowed the 32-bit
 * fseek arithmetic (long) in the page decoder. At least one full
 * row must fit; a truncated tail still renders its whole rows.
 * 32bpp (BGRA, alpha ignored -- many converters emit it, sometimes
 * with zero alpha over valid RGB) decodes like 24bpp: refusing it
 * placeholdered the page while the name+size renderable predicate
 * counted it seen, so the chapter could mark finished unseen. */
/* BMP row stride: rows pad to 4 bytes, sub-byte pixels pack
 * MSB-first (1bpp/4bpp monochrome + 16-colour pages from
 * Paint/scanners placeholdered while the size predicate counted
 * them seen, so a chapter could mark finished unseen). */
static inline int64_t picco_bmp_stride(int32_t w, int bpp)
{
    return (((int64_t)w * bpp + 31) / 32) * 4;
}

/* Palette entries actually readable before the pixels: the
 * colors_used count when set (short palettes are legal), capped
 * by the room between header end and data_off. 0 = no palette. */
static inline int picco_bmp_palette_entries(int bpp, uint32_t colors_used,
                                            uint32_t dib_size,
                                            uint32_t data_off)
{
    /* Overflow-safe: a dib_size near 2^32 wraps 14 + dib_size
     * small, and the palette then reads from the file header. */
    if (bpp > 8 || dib_size < 40 || data_off < 14u ||
        dib_size > data_off - 14u)
        return 0;
    int max_entries = 1 << bpp;
    /* Clamp before the cast: colors_used past 2^31 wrapped
     * negative and skipped the palette entirely. */
    int want = (colors_used && colors_used < (uint32_t)max_entries)
                   ? (int)colors_used : max_entries;
    int room = (int)((data_off - 14u - dib_size) / 4u);
    return want < room ? want : room;
}

/* Palette index of pixel x in a packed row (bpp 1/4/8). */
static inline int picco_bmp_row_index(const uint8_t *row, int bpp, int x)
{
    if (bpp == 8) return row[x];
    if (bpp == 4) return (x & 1) ? (row[x / 2] & 0x0F) : (row[x / 2] >> 4);
    return (row[x / 8] >> (7 - (x & 7))) & 1;
}

/* Channel masks for direct-colour BMPs: 16bpp comp 0 is RGB555
 * by spec; BI_BITFIELDS (comp 3, 16/32bpp) carries R/G/B masks
 * at file offset 54 (after a 40-byte DIB, or inside V4/V5).
 * mask_bytes is those 12 bytes when comp 3, else ignored.
 * Masks must be nonzero, disjoint, and inside the pixel width:
 * a crafted overlap would render garbage as success. */
static inline bool picco_bmp_masks(int bpp, uint32_t compression,
                                   const uint8_t *mask_bytes,
                                   uint32_t *rm, uint32_t *gm,
                                   uint32_t *bm)
{
    if (bpp == 16 && compression == 0) {
        *rm = 0x7C00u; *gm = 0x03E0u; *bm = 0x001Fu;
        return true;
    }
    if (compression != 3 || (bpp != 16 && bpp != 32) || !mask_bytes)
        return false;
    uint32_t m[3];
    for (int i = 0; i < 3; i++)
        m[i] = (uint32_t)mask_bytes[i * 4] |
               ((uint32_t)mask_bytes[i * 4 + 1] << 8) |
               ((uint32_t)mask_bytes[i * 4 + 2] << 16) |
               ((uint32_t)mask_bytes[i * 4 + 3] << 24);
    uint32_t limit = bpp == 16 ? 0xFFFFu : 0xFFFFFFFFu;
    if (!m[0] || !m[1] || !m[2]) return false;
    if ((m[0] & m[1]) || (m[0] & m[2]) || (m[1] & m[2])) return false;
    if ((m[0] | m[1] | m[2]) & ~limit) return false;
    *rm = m[0]; *gm = m[1]; *bm = m[2];
    return true;
}

/* Gray of a masked pixel: each channel extracted by mask and
 * scaled to 8 bits by its field maximum. */
static inline uint8_t picco_bmp_mask_gray(uint32_t px, uint32_t rm,
                                          uint32_t gm, uint32_t bm)
{
    uint32_t masks[3] = {rm, gm, bm};
    uint32_t ch[3];
    for (int i = 0; i < 3; i++) {
        uint32_t m = masks[i];
        int shift = 0;
        while (m && !(m & 1u)) { m >>= 1; shift++; }
        uint32_t field_max = m;
        uint32_t v = field_max ? ((px & masks[i]) >> shift) : 0;
        ch[i] = field_max ? v * 255u / field_max : 0;
    }
    return (uint8_t)((ch[0] * 77 + ch[1] * 150 + ch[2] * 29) >> 8);
}

static inline bool picco_bmp_header_ok(int32_t w, int32_t h, int bpp,
                                       int planes, uint32_t compression,
                                       uint32_t dib_size, uint32_t data_off,
                                       int64_t file_size)
{
    int32_t ah = (h == INT32_MIN) ? 0 : (h < 0 ? -h : h);
    if (w <= 0 || w > 8192 || ah <= 0 || ah > 16384) return false;
    if (planes != 1) return false;
    /* 16bpp pages (RGB555 comp 0, RGB565/BGR565 BI_BITFIELDS)
     * placeholdered while size-only predicates counted them
     * seen, so a chapter could mark finished unseen. */
    bool direct = (bpp == 16 && (compression == 0 || compression == 3)) ||
                  (bpp == 32 && compression == 3);
    bool plain = compression == 0 &&
                 (bpp == 1 || bpp == 4 || bpp == 8 || bpp == 24 ||
                  bpp == 32);
    if (!direct && !plain) return false;
    if (dib_size < 40 || data_off < 14u || dib_size > data_off - 14u)
        return false;   /* 14 + dib_size wraps for dib_size near 2^32 */
    /* BI_BITFIELDS masks live at 54..65: pixels must start past
     * them, and the file must hold them. */
    if (compression == 3 && (data_off < 66 || file_size < 66))
        return false;
    if (file_size <= 0) return false;
    return (int64_t)data_off + picco_bmp_stride(w, bpp) <= file_size;
}

/* Decode a whole BMP held in memory (a CBZ entry: folder BMPs stream
 * from SD, but entries arrive extracted) fitted into W x H gray,
 * white where the page doesn't reach. Same formats and palette rules
 * as the folder decoder; a truncated tail renders its whole rows.
 * BMP pages inside a .cbz used to placeholder while loose BMPs
 * rendered, and counted unrenderable/truncated besides. */
static inline bool picco_bmp_decode_gray_mem(const uint8_t *img, size_t len,
                                             uint8_t *gray, int W, int H)
{
    if (!img || !gray || W <= 0 || H <= 0 || len < 54) return false;
    if (img[0] != 'B' || img[1] != 'M') return false;
    uint32_t data_off = (uint32_t)img[10] | ((uint32_t)img[11] << 8) |
                        ((uint32_t)img[12] << 16) | ((uint32_t)img[13] << 24);
    uint32_t dib_size = (uint32_t)img[14] | ((uint32_t)img[15] << 8) |
                        ((uint32_t)img[16] << 16) | ((uint32_t)img[17] << 24);
    int32_t w = (int32_t)((uint32_t)img[18] | ((uint32_t)img[19] << 8) |
                          ((uint32_t)img[20] << 16) | ((uint32_t)img[21] << 24));
    int32_t h = (int32_t)((uint32_t)img[22] | ((uint32_t)img[23] << 8) |
                          ((uint32_t)img[24] << 16) | ((uint32_t)img[25] << 24));
    uint16_t planes = (uint16_t)img[26] | ((uint16_t)img[27] << 8);
    uint16_t bpp = (uint16_t)img[28] | ((uint16_t)img[29] << 8);
    uint32_t compression = (uint32_t)img[30] | ((uint32_t)img[31] << 8) |
                           ((uint32_t)img[32] << 16) | ((uint32_t)img[33] << 24);
    if (!picco_bmp_header_ok(w, h, bpp, planes, compression,
                             dib_size, data_off, (int64_t)len))
        return false;
    uint32_t rm = 0, gm = 0, bm = 0;
    bool masked = bpp == 16 || compression == 3;
    if (masked && !picco_bmp_masks(bpp, compression,
                                   compression == 3 ? img + 54 : NULL,
                                   &rm, &gm, &bm))
        return false;
    bool top_down = (h < 0);
    int ah = top_down ? -h : h;
    int64_t stride = picco_bmp_stride(w, bpp);
    uint32_t colors_used = (uint32_t)img[46] | ((uint32_t)img[47] << 8) |
                           ((uint32_t)img[48] << 16) | ((uint32_t)img[49] << 24);
    int pal_entries = picco_bmp_palette_entries(bpp, colors_used,
                                                dib_size, data_off);
    uint8_t pal_gray[256];
    for (int i = 0; i < 256; ++i)
        pal_gray[i] = (uint8_t)(bpp <= 8 ? i * 255 / ((1 << bpp) - 1) : i);
    for (int i = 0; i < pal_entries; ++i) {
        const uint8_t *bgra = img + 14 + dib_size + (size_t)i * 4;
        if (bgra + 4 > img + len) break;
        pal_gray[i] = (uint8_t)((bgra[2] * 77 + bgra[1] * 150 +
                                 bgra[0] * 29) >> 8);
    }
    memset(gray, 0xFF, (size_t)W * H);
    int dw, dh, ox, oy;
    picco_bmp_fit_dims(w, ah, W, H, &dw, &dh, &ox, &oy);
    int rows = 0;
    for (int dy = 0; dy < dh; ++dy) {
        int sy = (int)((int64_t)dy * ah / dh);
        if (sy >= ah) sy = ah - 1;
        int file_y = top_down ? sy : (ah - 1 - sy);
        int64_t off = (int64_t)data_off + (int64_t)file_y * stride;
        /* Truncated tail: bottom-up files lose their TOP rows
         * first, so skip the missing row (stays white) instead of
         * breaking -- the present rows still render. */
        if (off + stride > (int64_t)len) continue;
        const uint8_t *row = img + off;
        rows++;
        uint8_t *dst = gray + (size_t)(oy + dy) * W + ox;
        for (int dx = 0; dx < dw; ++dx) {
            int sx = (int)((int64_t)dx * w / dw);
            if (sx >= w) sx = w - 1;
            if (bpp <= 8) {
                dst[dx] = pal_gray[picco_bmp_row_index(row, bpp, sx)];
            } else if (masked) {
                const uint8_t *px = row + sx * (bpp / 8);
                uint32_t v = (uint32_t)px[0] | ((uint32_t)px[1] << 8);
                if (bpp == 32)
                    v |= ((uint32_t)px[2] << 16) | ((uint32_t)px[3] << 24);
                dst[dx] = picco_bmp_mask_gray(v, rm, gm, bm);
            } else {   /* 24bpp BGR / 32bpp BGRA (alpha ignored) */
                int pb = bpp / 8;
                uint8_t b = row[sx * pb], g = row[sx * pb + 1],
                        r = row[sx * pb + 2];
                dst[dx] = (uint8_t)((r * 77 + g * 150 + b * 29) >> 8);
            }
        }
    }
    return rows > 0;
}

/* Offer one item to a capped, display-ordered list: keep the first
 * max_out in cmp order, evicting the current worst for a better
 * arrival. *worst caches the worst index across offers (-1 =
 * unknown): a shelf of thousands used to rescan all 384 kept rows
 * for EVERY overflow entry -- with the manga comparator parsing
 * both names per compare, opening a big shelf took seconds. The
 * cache stays valid while offers are refused (the kept set does
 * not change) and is dropped on any insert/evict. */
typedef int (*picco_reader_cmp_fn)(const void *, const void *);
static inline bool picco_reader_topk_offer(void *items, int *count,
                                           int max_out, size_t item_size,
                                           const void *item,
                                           picco_reader_cmp_fn cmp,
                                           int *worst)
{
    if (!items || !count || !item || !cmp || !worst || item_size == 0 ||
        max_out <= 0 || *count < 0)
        return false;
    char *base = (char *)items;
    if (*count < max_out) {
        memcpy(base + (size_t)(*count) * item_size, item, item_size);
        (*count)++;
        *worst = -1;
        return true;
    }
    if (*worst < 0 || *worst >= *count) {
        *worst = 0;
        for (int i = 1; i < *count; i++)
            if (cmp(base + (size_t)i * item_size,
                    base + (size_t)(*worst) * item_size) > 0)
                *worst = i;
    }
    if (cmp(item, base + (size_t)(*worst) * item_size) >= 0)
        return false;   /* cache still names the worst kept row */
    memcpy(base + (size_t)(*worst) * item_size, item, item_size);
    *worst = -1;
    return true;
}

/* Async document open (books and manga share one worker: the
 * reader state is global, so two scans/conversions must never run
 * at once). Harry can Back/Home out of the loading screen and tap
 * something else; the worker cannot be killed mid-scan/decode, so
 * the new tap queues behind it (latest tap wins) instead of
 * blocking the UI or racing the scan. Re-tapping the document
 * already opening adopts that job rather than rescanning. */
typedef enum {
    PICCO_OPEN_START = 0,   /* no worker: start now */
    PICCO_OPEN_ADOPT,       /* same doc already opening/queued */
    PICCO_OPEN_QUEUE,       /* busy with another doc: queue latest */
} picco_open_request_t;
static inline picco_open_request_t picco_open_request_action(
    bool busy, bool same_current, bool same_queued)
{
    if (!busy) return PICCO_OPEN_START;
    if (same_current || same_queued) return PICCO_OPEN_ADOPT;
    return PICCO_OPEN_QUEUE;
}

/* What finishing a worker job may do to the screen. A cancelled
 * job (Harry escaped, or a newer tap superseded it) must never
 * hijack whatever he is looking at now; a live queued job starts
 * next, a cancelled queued job is dropped. */
typedef enum {
    PICCO_OPEN_LAND = 0,          /* show the reader / the error */
    PICCO_OPEN_DISCARD,           /* cancelled: leave screen alone */
    PICCO_OPEN_DISCARD_AND_NEXT,  /* superseded: start the queue */
} picco_open_finish_t;
/* Adopting the running job makes it the latest tap again, so a
 * different doc queued behind it must drop: tap A, tap B (queued,
 * A cancelled), tap A (adopt, un-cancelled) otherwise finished
 * into DISCARD_AND_NEXT and landed B, the doc Harry last tapped
 * away from. Adopting the queued job keeps it -- it already is
 * the latest tap. (A queued job naming the same doc is adopted
 * itself, never the running one, so this never drops the tap.) */
static inline bool picco_open_adopt_drops_queue(bool adopt_is_current,
                                                bool has_queued)
{
    return adopt_is_current && has_queued;
}

static inline picco_open_finish_t picco_open_finish_action(
    bool cancelled, bool has_queued, bool queued_cancelled)
{
    if (has_queued && !queued_cancelled)
        return PICCO_OPEN_DISCARD_AND_NEXT;
    return cancelled ? PICCO_OPEN_DISCARD : PICCO_OPEN_LAND;
}

#ifdef __cplusplus
}
#endif
