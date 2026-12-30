/* Unified library index records — see picco_libindex.h. Pure C. */
#include "picco_libindex.h"
#include "picco_formats_parse.h"   /* picco_ext_folded */
#include "picco_reader_logic.h"    /* folded path hash, single definition */

#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(picco_libidx_rec_t) == 64, "record must stay 64 B");

#define LIBIDX_MAGIC 0x42494c50u /* "PLIB" little-endian */
#define LIBIDX_VERSION 1u
#define LIBIDX_HEADER_LEN 32u
#define LIBIDX_TOMBSTONE (UINT32_MAX - 1u)  /* dropped slot: probe past it */

/* Copy src[0..len) into dst[cap], truncating on a UTF-8 boundary so a
 * long CJK title never carries a split sequence into parse/pool. */
static void copy_trunc_utf8(char *dst, size_t cap, const char *src, size_t len)
{
    if (!cap) return;
    size_t n = len < cap - 1 ? len : cap - 1;
    if (n < len) {
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80)
            n--;                       /* drop split continuations */
        if (n > 0 && (unsigned char)src[n - 1] >= 0xC2)
            n--;                       /* lead byte lost its tail */
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int ci_cmp_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return ca < cb ? -1 : 1;
        if (!ca) return 0;
    }
    return 0;
}

static int ci_strcmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        unsigned char ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return ca < cb ? -1 : 1;
        if (!ca) return 0;
    }
}

/* CRC32 (IEEE) for the serialized index: a same-length torn/corrupt
 * library.idx must not put a wrong path in the delete lane. */
static uint32_t libidx_crc32(const uint8_t *data, size_t len, uint32_t crc)
{
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

uint32_t picco_libidx_path_hash(const char *rel_path)
{
    if (!rel_path) return 0;
    /* Folded, like the reader state key for "/sdcard/<rel>":
     * case-variant spellings are one item on FAT. */
    return picco_fnv1a_folded_str(
        picco_fnv1a_folded_str(PICCO_FNV1A_INIT, "/sdcard/"), rel_path);
}

/* Pre-fold exact-case hash, only to find records/journal entries
 * written before the fold (dual find / journal merge). */
uint32_t picco_libidx_path_hash_legacy(const char *rel_path)
{
    if (!rel_path) return 0;
    return picco_fnv1a_exact_str(
        picco_fnv1a_exact_str(PICCO_FNV1A_INIT, "/sdcard/"), rel_path);
}

/* Slot-table hash: the folded path hash over a not-necessarily-
 * terminated unit, matching unit_rec's ci_cmp_n unit comparison
 * (FAT paths differing only in case are one file). The stored
 * path_hash is this same folded hash. */
static uint32_t slot_hash(const char *unit, size_t unit_len)
{
    return picco_fnv1a_folded_mem(
        picco_fnv1a_folded_str(PICCO_FNV1A_INIT, "/sdcard/"),
        unit, unit_len);
}

void picco_libidx_builder_init(picco_libidx_builder_t *b,
                               picco_libidx_rec_t *recs, size_t rec_cap,
                               char *pool, size_t pool_cap,
                               uint32_t *slots, size_t slot_cap)
{
    if (!b) return;
    memset(b, 0, sizeof(*b));
    b->recs = recs;
    b->rec_cap = rec_cap;
    b->pool = pool;
    b->pool_cap = pool_cap;
    b->slots = slots;
    /* Probing masks with slot_cap - 1, so enforce the power-of-two
     * contract here: round a non-power-of-two cap down instead of
     * visiting only a subset of slots and duplicating records. */
    if (!slots)
        slot_cap = 0;
    while (slot_cap & (slot_cap - 1))
        slot_cap &= slot_cap - 1;
    b->slot_cap = slot_cap;
    if (slots && slot_cap)
        memset(slots, 0xff, slot_cap * sizeof(*slots)); /* empty = UINT32_MAX */
    if (pool && pool_cap)
        pool[0] = '\0'; /* offset 0 is always the empty string */
    b->pool_len = (pool && pool_cap) ? 1 : 0;
}

void picco_libidx_builder_page_scratch(picco_libidx_builder_t *b,
                                       uint64_t *slots, size_t cap)
{
    if (!b) return;
    if (!slots) cap = 0;
    while (cap & (cap - 1))
        cap &= cap - 1;
    b->page_slots = slots;
    b->page_slot_cap = cap;
    if (slots && cap)
        memset(slots, 0, cap * sizeof(*slots)); /* empty = 0 */
}

/* Seen-page probe: returns the slot holding this page path, the
 * empty slot it should occupy, or SIZE_MAX when there is no scratch
 * or the table is full. *seen says the page was already counted.
 * Case-folded like unit_rec: FAT paths differing only in case are
 * one file. 64-bit FNV-1a so a hash collision dropping a real page
 * from the count is negligible at manifest scale. */
static size_t page_slot(picco_libidx_builder_t *b, const char *path,
                        size_t len, uint64_t *hash_out, bool *seen)
{
    *seen = false;
    *hash_out = 0;
    if (!b->page_slots || !b->page_slot_cap)
        return SIZE_MAX;
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)path[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        h ^= c;
        h *= 1099511628211ull;
    }
    if (!h) h = 1; /* 0 is the empty sentinel */
    *hash_out = h;
    size_t mask = b->page_slot_cap - 1;
    size_t at = (size_t)h & mask;
    for (size_t probe = 0; probe < b->page_slot_cap; ++probe) {
        if (b->page_slots[at] == h) {
            *seen = true;
            return at;
        }
        if (!b->page_slots[at])
            return at;
        at = (at + 1) & mask;
    }
    return SIZE_MAX; /* full: count the page, prove nothing */
}

/* Append s (len bytes) to the pool; returns offset or UINT32_MAX. */
static uint32_t pool_add(picco_libidx_builder_t *b, const char *s, size_t len)
{
    if (len == 0)
        return 0;
    if (!b->pool || len >= b->pool_cap ||
        b->pool_len > b->pool_cap - len - 1)
        return UINT32_MAX;
    uint32_t off = (uint32_t)b->pool_len;
    memcpy(b->pool + off, s, len);
    b->pool[off + len] = '\0';
    b->pool_len += len + 1;
    return off;
}

/* Series strings dedupe: hundreds of chapters share one series. */
static uint32_t pool_add_series(picco_libidx_builder_t *b, const char *s,
                                uint32_t series_id)
{
    if (!s[0])
        return 0;
    for (size_t i = 0; i < b->rec_count; ++i) {
        if (b->recs[i].series_id == series_id && b->recs[i].series_off &&
            ci_strcmp(b->pool + b->recs[i].series_off, s) == 0)
            return b->recs[i].series_off;
    }
    return pool_add(b, s, strlen(s));
}

static bool has_ext(const char *name, size_t len, const char *ext)
{
    /* Folded compare over the component tail (name is not
     * NUL-terminated at len): fullwidth "００１．ｊｐｇ" pages the
     * reader scans must index/count too. A truncated tail gets a
     * placeholder stem char so a dot at its start still has the
     * stem that precedes it in the full component. */
    char tail[64];
    size_t n = len < sizeof(tail) - 2 ? len : sizeof(tail) - 2;
    size_t off = 0;
    if (n < len)
        tail[off++] = 'x';
    memcpy(tail + off, name + len - n, n);
    tail[off + n] = '\0';
    char folded[16];
    return picco_ext_folded(tail, folded, sizeof(folded)) &&
           strcmp(folded, ext) == 0;
}

static bool is_page_image(const char *name, size_t len)
{
    /* The page set the manga reader counts (picco_reader.c
     * manga_image_ext): renderable pages plus the unseen formats
     * (webp/gif/avif/tif/heic/jxl) it refuses to show but still counts
     * against finishing the chapter. Indexing only the renderable
     * set made a webp-only chapter invisible to search/favorites/
     * counts while listing on the shelf, and under-counted mixed
     * chapters. */
    return has_ext(name, len, ".jpg") || has_ext(name, len, ".jpeg") ||
           has_ext(name, len, ".jfif") || has_ext(name, len, ".jpe") ||
           has_ext(name, len, ".png") ||
           has_ext(name, len, ".bmp") || has_ext(name, len, ".raw") ||
           has_ext(name, len, ".webp") || has_ext(name, len, ".gif") ||
           has_ext(name, len, ".avif") || has_ext(name, len, ".tif") ||
           has_ext(name, len, ".tiff") || has_ext(name, len, ".heic") ||
           has_ext(name, len, ".heif") || has_ext(name, len, ".jxl");
}

static bool is_book_file(const char *name, size_t len, bool manga)
{
    /* Every format the shelf lists/opens must index, or search,
     * counts and Fav/Recent silently miss it. ".md" stays out
     * (notes, by design); ".zip" is a chapter archive only on the
     * manga shelf (reader counts it there), a stray archive among
     * books is not a book. */
    return has_ext(name, len, ".epub") || has_ext(name, len, ".pdf") ||
           has_ext(name, len, ".cbz") || has_ext(name, len, ".cbr") || has_ext(name, len, ".txt") ||
           has_ext(name, len, ".mobi") || has_ext(name, len, ".azw3") ||
           has_ext(name, len, ".azw") || has_ext(name, len, ".fb2") ||
           (manga && has_ext(name, len, ".zip"));
}

/* Series cover art by name: shared classifier (picco_library.c) so
 * index, shelf and badge counting agree on what is art vs a page. */
static bool is_cover_art(const char *name, size_t len)
{
    (void)len;   /* name is the final component: NUL-terminated */
    return picco_lib_cover_art(name);
}

/* Find-or-create the record for a unit path. NULL when out of room. */
static picco_libidx_rec_t *unit_rec(picco_libidx_builder_t *b,
                                    const char *unit, size_t unit_len,
                                    bool *created)
{
    *created = false;
    uint32_t hash = slot_hash(unit, unit_len);   /* folded, stored as-is */

    size_t mask = b->slot_cap ? b->slot_cap - 1 : 0;
    size_t at = slot_hash(unit, unit_len) & mask;
    size_t tomb_at = SIZE_MAX;
    bool empty_slot = false;
    for (size_t probe = 0; b->slot_cap && probe < b->slot_cap; ++probe) {
        uint32_t idx = b->slots[at];
        if (idx == UINT32_MAX) {
            empty_slot = true;
            break;
        }
        if (idx == LIBIDX_TOMBSTONE) {
            if (tomb_at == SIZE_MAX)
                tomb_at = at;
            at = (at + 1) & mask;
            continue;
        }
        const char *have = b->pool + b->recs[idx].path_off;
        if (strlen(have) == unit_len && ci_cmp_n(have, unit, unit_len) == 0)
            return &b->recs[idx];
        at = (at + 1) & mask;
    }
    /* No slot table, or table full: records created past slot_cap are
     * not in the table, so a probe miss proves nothing — linear scan
     * before creating, or the same unit gets a duplicate record. */
    if (!empty_slot || b->rec_count >= b->slot_cap) {
        for (size_t i = 0; i < b->rec_count; ++i) {
            const char *have = b->pool + b->recs[i].path_off;
            if (strlen(have) == unit_len && ci_cmp_n(have, unit, unit_len) == 0)
                return &b->recs[i];
        }
    }

    if (b->rec_count >= b->rec_cap)
        return NULL;
    uint32_t path_off = pool_add(b, unit, unit_len);
    if (path_off == UINT32_MAX)
        return NULL;
    picco_libidx_rec_t *r = &b->recs[b->rec_count];
    memset(r, 0, sizeof(*r));
    r->path_hash = hash;
    r->path_off = path_off;
    r->vol_x100 = -1;
    r->chapter_x100 = -1;
    if (tomb_at != SIZE_MAX)
        b->slots[tomb_at] = (uint32_t)b->rec_count;
    else if (empty_slot)
        b->slots[at] = (uint32_t)b->rec_count;
    b->rec_count++;
    *created = true;
    return r;
}

/* Undo a just-created record (always the last one) whose parse fill
 * failed, e.g. pool full: a half-filled record left in the index would
 * carry UINT32_MAX string offsets into sort/serialize. */
static void drop_created(picco_libidx_builder_t *b, picco_libidx_rec_t *r,
                         size_t pool_snapshot)
{
    uint32_t idx = (uint32_t)(r - b->recs);
    for (size_t i = 0; i < b->slot_cap; ++i)
        if (b->slots[i] == idx)
            b->slots[i] = LIBIDX_TOMBSTONE;  /* keep probe chains intact */
    memset(r, 0, sizeof(*r));
    if (b->rec_count > 0)
        b->rec_count--;
    /* Roll back path/parse strings appended for the failed unit; no
     * live record references offsets >= snapshot (series dedup only
     * returns earlier offsets). */
    if (pool_snapshot >= 1 && pool_snapshot < b->pool_len)
        b->pool_len = pool_snapshot;
}

/* A volume/season/part folder ("Vol.02", "Volume 01", "v03",
 * "Season 1"): not the series, but its number is the volume.
 * Returns vol_x100 or -1 when the folder is not one. */
static int32_t volume_folder(const char *comp, size_t len)
{
    static const char *const words[] = {
        "volume", "vol", "season", "part", "v",
    };
    char buf[64];
    if (len == 0 || len >= sizeof(buf)) return -1;
    memcpy(buf, comp, len);
    buf[len] = '\0';
    for (size_t w = 0; w < sizeof(words) / sizeof(words[0]); w++) {
        size_t wl = strlen(words[w]);
        if (len <= wl || ci_cmp_n(buf, words[w], wl) != 0) continue;
        size_t j = wl;
        if (wl == 1) {
            if (buf[j] == '.') j++;
        } else {
            while (buf[j] == '.' || buf[j] == ' ' || buf[j] == '-' ||
                   buf[j] == '_')
                j++;
        }
        /* Whole folder must be word+number ("Volcano" is a series). */
        bool digits = false, dot = false;
        int32_t whole = 0, frac = 0, fdig = 0;
        size_t k = j;
        for (; buf[k]; k++) {
            if (buf[k] >= '0' && buf[k] <= '9') {
                digits = true;
                if (!dot) {
                    if (whole < 100000) whole = whole * 10 + (buf[k] - '0');
                } else if (fdig == 0) {
                    frac = (buf[k] - '0') * 10; fdig++;
                } else if (fdig == 1) {
                    frac += buf[k] - '0'; fdig++;
                }
            } else if (buf[k] == '.' && !dot && digits) {
                dot = true;
            } else {
                break;
            }
        }
        if (digits && buf[k] == '\0') return whole * 100 + frac;
    }
    return -1;
}

/* Does this folder name parse as a chapter unit (marker, special,
 * or bare number)? Used to tell a loose chapter / chapter cover
 * from stray art in a series folder. */
static bool folder_is_chapter(const char *comp, size_t len)
{
    char buf[192];
    copy_trunc_utf8(buf, sizeof(buf), comp, len);
    picco_lib_parsed_t p;
    picco_lib_parse_name(buf, "Series", PICCO_LIB_KIND_MANGA, &p);
    return p.chapter_x100 >= 0 || p.vol_x100 >= 0;
}

/* Fill parse-derived fields once, when the unit is first seen.
 * name/parent are NUL-terminated scratch copies. */
static bool fill_parsed(picco_libidx_builder_t *b, picco_libidx_rec_t *r,
                        const char *name, const char *parent,
                        picco_lib_kind_t kind)
{
    picco_lib_parsed_t p;
    picco_lib_parse_name(name, parent, kind, &p);
    r->kind = (uint8_t)kind;
    r->vol_x100 = p.vol_x100;
    r->chapter_x100 = p.chapter_x100;
    r->series_id = picco_lib_series_id(p.series);
    if (p.flags & PICCO_LIB_F_SPECIAL)
        r->flags |= PICCO_LIBIDX_F_SPECIAL;
    if (p.flags & PICCO_LIB_F_LANG_EN)
        r->flags |= PICCO_LIBIDX_F_LANG_EN;
    r->series_off = pool_add_series(b, p.series, r->series_id);
    r->title_off = pool_add(b, p.title, strlen(p.title));
    r->author_off = pool_add(b, p.author, strlen(p.author));
    r->group_off = pool_add(b, p.group, strlen(p.group));
    return r->series_off != UINT32_MAX && r->title_off != UINT32_MAX &&
           r->author_off != UINT32_MAX && r->group_off != UINT32_MAX;
}

bool picco_libidx_add(picco_libidx_builder_t *b,
                      const picco_libidx_entry_t *e)
{
    if (!b || !e || !e->path)
        return true;
    const char *path = e->path;
    while (*path == '/')
        path++;
    size_t len = strlen(path);

    /* Split: keep the first three components (shelf/series/unit) plus
     * the last two (parent folder/file) however deep the path is, so a
     * volume folder or extra book subfolders don't merge units or
     * swallow the file name into comp[3]. */
    const char *comp[3];
    size_t clen[3];
    const char *last = NULL, *prev = NULL, *prev2 = NULL, *prev3 = NULL;
    size_t last_len = 0, prev_len = 0, prev2_len = 0, prev3_len = 0;
    int ncomp = 0;
    const char *start = path;
    for (size_t i = 0; i <= len; ++i) {
        if (path[i] == '/' || path[i] == '\0') {
            if (ncomp < 3) {
                comp[ncomp] = start;
                clen[ncomp] = (size_t)(path + i - start);
            }
            prev3 = prev2;
            prev3_len = prev2_len;
            prev2 = prev;
            prev2_len = prev_len;
            prev = last;
            prev_len = last_len;
            last = start;
            last_len = (size_t)(path + i - start);
            ncomp++;
            start = path + i + 1;
            if (path[i] == '\0')
                break;
        }
    }
    if (ncomp < 2)
        return true;
    /* Empty, "." or ".." components (torn manifest path) would build
     * a unit that aliases another folder or escapes the shelf. */
    {
        const char *cs = path;
        for (size_t i = 0; i <= len; ++i) {
            if (path[i] != '/' && path[i] != '\0') continue;
            size_t cl = (size_t)(path + i - cs);
            /* Any leading-dot component: hidden/AppleDouble files
             * ("._002.jpg", ".picco_state") are never library units,
             * matching the shelf listable rule. */
            if (cl == 0 || cs[0] == '.')
                return true;
            cs = path + i + 1;
        }
    }

    /* FAT is case-insensitive and sync treats Books//Manga/ as the
     * shelves: match case-insensitively or those libraries vanish
     * from search/counts while listing fine on the shelf. */
    bool manga = clen[0] == 5 && ci_cmp_n(comp[0], "manga", 5) == 0;
    bool books = clen[0] == 5 && ci_cmp_n(comp[0], "books", 5) == 0;
    if (!manga && !books)
        return true; /* news/comics/etc. are not library units */

    char name[192], parent[128];
    int32_t parent_vol = -1;
    bool created = false;
    picco_libidx_rec_t *r = NULL;

    if (manga && ncomp >= 3 && is_page_image(last, last_len)) {
        /* Stray art in a series folder (front.jpg, thumb.png, a
         * loose page beside chapter subfolders) must not become a
         * record whose path is the whole series folder: marking it
         * finished would put the entire series in the delete lane.
         * A loose chapter folder (manga/<chapter>/<page>) parses
         * as a chapter; a series folder does not. Cover art inside
         * a real chapter folder counts as a page (reader shows it). */
        {
            const char *uc = ncomp == 3 ? comp[1] : ncomp == 4 ? comp[2] : prev;
            size_t ul = ncomp == 3 ? clen[1] : ncomp == 4 ? clen[2] : prev_len;
            if (is_cover_art(last, last_len) && !folder_is_chapter(uc, ul))
                return true;
            if (ncomp == 3 && !folder_is_chapter(uc, ul))
                return true;
        }
        /* manga/<series>/<chapter>/<page>, or a loose chapter directly
         * on the shelf manga/<chapter>/<page>: unit is the chapter
         * folder. Deeper nesting (a volume folder above chapters) uses
         * the page's own parent folder, so chapters stay separate. */
        const char *unit = ncomp == 3 ? comp[1] : ncomp == 4 ? comp[2] : prev;
        size_t unit_clen = ncomp == 3 ? clen[1] : ncomp == 4 ? clen[2] : prev_len;
        size_t unit_len = (size_t)(unit + unit_clen - path);
        /* Duplicate manifest entry for this page: counting it again
         * inflates pages and the chapter size (the book branch
         * already guards its duplicate). */
        uint64_t page_hash = 0;
        bool page_seen = false;
        size_t page_at = page_slot(b, path, len, &page_hash, &page_seen);
        size_t pool_snap = b->pool_len;
        r = unit_rec(b, path, unit_len, &created);
        if (!r) {
            b->dropped++;
            return false;
        }
        if (created) {
            copy_trunc_utf8(name, sizeof(name), unit, unit_clen);
            const char *par = NULL;
            if (ncomp >= 4) {
                /* Parent = folder above the chapter unit, however
                 * deep Harry nests series (manga/Cat/Series/Ch/page
                 * -> Series, not Cat). A volume folder above the
                 * chapter (manga/S/Vol.01/Ch/page) is not the
                 * series: step one more up. */
                const char *pc = prev2;
                size_t pl0 = prev2_len;
                int32_t pvol = pc ? volume_folder(pc, pl0) : -1;
                if (pvol >= 0 && prev3) {
                    /* Series is above the volume folder; keep the
                     * volume number (discarding it sorted Vol.02
                     * Ch.1 before Vol.01 Ch.2, and "Volume 01" /
                     * "v03" parents merged different series). */
                    pc = prev3;
                    pl0 = prev3_len;
                    if (r->vol_x100 < 0) { /* set after fill below */ }
                    parent_vol = pvol;
                }
                if (pc) {
                    copy_trunc_utf8(parent, sizeof(parent), pc, pl0);
                    par = parent;
                }
            }
            if (!fill_parsed(b, r, name, par, PICCO_LIB_KIND_MANGA)) {
                drop_created(b, r, pool_snap);
                b->dropped++;
                return false;
            }
            if (r->vol_x100 < 0 && parent_vol >= 0)
                r->vol_x100 = parent_vol;
            r->flags |= PICCO_LIBIDX_F_PAGES;
        }
        if (page_seen) {
            if (e->added_ts > r->added_ts) r->added_ts = e->added_ts;
            return true;
        }
        if (page_at != SIZE_MAX)
            b->page_slots[page_at] = page_hash;
        if (r->pages < UINT16_MAX)
            r->pages++;
    } else if (is_book_file(last, last_len, manga) ||
               (books && !memchr(last, '.', last_len))) {
        /* Extensionless books list/open on the shelf (text reader),
         * so they index too; a dotted unknown extension does not. */
        /* A book file, or a .cbz chapter on either shelf. */
        size_t pool_snap = b->pool_len;
        r = unit_rec(b, path, len, &created);
        if (!r) {
            b->dropped++;
            return false;
        }
        if (!created) {
            /* Duplicate manifest entry for the same book file:
             * counting its size again inflates the record. */
            if (e->added_ts > r->added_ts) r->added_ts = e->added_ts;
            return true;
        }
        if (created) {
            copy_trunc_utf8(name, sizeof(name), last, last_len);
            const char *par = NULL;
            if (ncomp >= 3) { /* folder above the file may name a series */
                const char *pc = prev;
                size_t pl0 = prev_len;
                int32_t pvol = volume_folder(pc, pl0);
                if (pvol >= 0 && prev2) {
                    pc = prev2;
                    pl0 = prev2_len;
                    parent_vol = pvol;
                }
                copy_trunc_utf8(parent, sizeof(parent), pc, pl0);
                par = parent;
            }
            picco_lib_kind_t kind = manga ? PICCO_LIB_KIND_MANGA
                                          : PICCO_LIB_KIND_BOOK;
            if (!fill_parsed(b, r, name, par, kind)) {
                drop_created(b, r, pool_snap);
                b->dropped++;
                return false;
            }
            if (r->vol_x100 < 0 && parent_vol >= 0)
                r->vol_x100 = parent_vol;
        }
    } else {
        return true; /* cover art, metadata, stray files: not units */
    }

    uint32_t sum = r->size + e->size;
    r->size = sum < r->size ? UINT32_MAX : sum;
    if (e->added_ts > r->added_ts)
        r->added_ts = e->added_ts;
    return true;
}

/* ---- sorting ---- */

static const picco_libidx_builder_t *s_sort_b;

static int rec_cmp(const picco_libidx_rec_t *a, const picco_libidx_rec_t *c)
{
    if (a->kind != c->kind)
        return a->kind < c->kind ? -1 : 1;
    bool a_series = a->series_id != 0, c_series = c->series_id != 0;
    if (a_series != c_series)
        return a_series ? -1 : 1; /* series groups before standalones */
    if (a_series && a->series_id != c->series_id) {
        /* Display-name order; series_id breaks normalized-key ties. */
        /* Case-folded: case-sensitive compare split one series
         * ("Gantz"/"gantz") around another and sorted "berserk"
         * after "Zebra". */
        int d = ci_strcmp(s_sort_b->pool + a->series_off,
                          s_sort_b->pool + c->series_off);
        if (d)
            return d;
        return a->series_id < c->series_id ? -1 : 1;
    }
    /* Unknown vol/chapter (-1) sorts after known values, so an
     * unnumbered Extra never jumps ahead of Vol. 1. */
    int32_t av = a->vol_x100 < 0 ? INT32_MAX : a->vol_x100;
    int32_t cv = c->vol_x100 < 0 ? INT32_MAX : c->vol_x100;
    if (av != cv)
        return av < cv ? -1 : 1;
    int32_t ac = a->chapter_x100 < 0 ? INT32_MAX : a->chapter_x100;
    int32_t cc = c->chapter_x100 < 0 ? INT32_MAX : c->chapter_x100;
    if (ac != cc)
        return ac < cc ? -1 : 1;
    int d = ci_strcmp(s_sort_b->pool + a->title_off,
                      s_sort_b->pool + c->title_off);
    if (d)
        return d;
    return strcmp(s_sort_b->pool + a->path_off, s_sort_b->pool + c->path_off);
}

void picco_libidx_sort(picco_libidx_builder_t *b)
{
    if (!b || !b->recs) return;
    /* Insertion sort: index builds are incremental-ish and mostly
     * pre-grouped by the manifest; n is thousands, worst case still
     * well under a second, and it needs no scratch or qsort_r. */
    s_sort_b = b;
    for (size_t i = 1; i < b->rec_count; ++i) {
        picco_libidx_rec_t tmp = b->recs[i];
        size_t j = i;
        while (j > 0 && rec_cmp(&b->recs[j - 1], &tmp) > 0) {
            b->recs[j] = b->recs[j - 1];
            j--;
        }
        b->recs[j] = tmp;
    }
    s_sort_b = NULL;
    /* Slots pointed at pre-sort indices: an add after sort probed
     * the wrong records and duplicated an existing unit. Rebuild. */
    if (b->slots && b->slot_cap) {
        memset(b->slots, 0xff, b->slot_cap * sizeof(*b->slots));
        size_t mask = b->slot_cap - 1;
        for (size_t i = 0; i < b->rec_count; i++) {
            const char *path = b->pool + b->recs[i].path_off;
            size_t at = slot_hash(path, strlen(path)) & mask;
            size_t probe = 0;
            while (probe < b->slot_cap && b->slots[at] != UINT32_MAX) {
                at = (at + 1) & mask;
                probe++;
            }
            if (probe < b->slot_cap) b->slots[at] = (uint32_t)i;
        }
    }
}

static const picco_libidx_rec_t *s_recent_recs;

static int recent_cmp(const void *pa, const void *pb)
{
    uint32_t ia = *(const uint32_t *)pa, ib = *(const uint32_t *)pb;
    const picco_libidx_rec_t *a = &s_recent_recs[ia];
    const picco_libidx_rec_t *c = &s_recent_recs[ib];
    if (a->open_seq != c->open_seq)
        return a->open_seq > c->open_seq ? -1 : 1;
    if (a->added_ts != c->added_ts)
        return a->added_ts > c->added_ts ? -1 : 1;
    return ia < ib ? -1 : ia > ib ? 1 : 0;
}

void picco_libidx_recent_order(const picco_libidx_rec_t *recs, size_t n,
                               uint32_t *order)
{
    if (!recs || !order)
        return;
    for (size_t i = 0; i < n; i++)
        order[i] = (uint32_t)i;
    s_recent_recs = recs;
    /* qsort is fine here: comparator is pure field compares (no
     * name parsing), unlike the browsing sort above. */
    qsort(order, n, sizeof(*order), recent_cmp);
    s_recent_recs = NULL;
}

int picco_libidx_recent_victim(const uint32_t *seqs,
                               const uint32_t *mtimes, int n,
                               uint32_t cand_seq)
{
    if (!seqs || !mtimes || n <= 0 || !cand_seq) return -1;
    int worst = 0;
    for (int i = 1; i < n; i++) {
        if (seqs[i] < seqs[worst] ||
            (seqs[i] == seqs[worst] && mtimes[i] < mtimes[worst]))
            worst = i;
    }
    return cand_seq > seqs[worst] ? worst : -1;
}

size_t picco_libidx_series_count(const picco_libidx_builder_t *b)
{
    if (!b || !b->recs) return 0;
    size_t n = 0;
    for (size_t i = 0; i < b->rec_count; ++i) {
        if (!b->recs[i].series_id)
            continue;
        bool seen = false;
        for (size_t j = 0; j < i && !seen; ++j)
            seen = b->recs[j].series_id == b->recs[i].series_id;
        if (!seen)
            n++;
    }
    return n;
}

bool picco_libidx_shrink_refused(size_t rec_count, size_t prev_count)
{
    return prev_count > 20 && rec_count * 2 < prev_count;
}

bool picco_libidx_heal_ok(bool complete, size_t manifest_count,
                          bool prev_total_known, size_t prev_total,
                          bool sidecar_valid, size_t prev_manifest)
{
    if (!complete || manifest_count == 0)
        return false;
    if (sidecar_valid)
        return !picco_libidx_shrink_refused(manifest_count,
                                            prev_manifest);
    if (prev_total_known)
        return manifest_count * 2 >= prev_total;
    return false; /* both torn: no baseline to prove not halved */
}

bool picco_libidx_local_scan_path(const char *rel_path)
{
    if (!rel_path) return false;
    const char *slash = strchr(rel_path, '/');
    if (!slash || slash == rel_path || !slash[1]) return false;
    size_t shelf = (size_t)(slash - rel_path);
    if (shelf != 5 || (ci_cmp_n(rel_path, "books", 5) != 0 &&
                       ci_cmp_n(rel_path, "manga", 5) != 0))
        return false;
    size_t len = strlen(rel_path);
    if ((len > 5 && ci_cmp_n(rel_path + len - 5, ".part", 5) == 0) ||
        (len > 4 && ci_cmp_n(rel_path + len - 4, ".bak", 4) == 0))
        return false;
    for (const char *p = rel_path; *p; p++)
        if ((p == rel_path || p[-1] == '/') && *p == '.') return false;
    return true;
}

bool picco_libidx_bak_canonical(const char *rel_path, char *out,
                                size_t out_cap)
{
    if (!rel_path || !out || out_cap == 0) return false;
    size_t len = strlen(rel_path);
    if (len <= 4 || ci_cmp_n(rel_path + len - 4, ".bak", 4) != 0)
        return false;
    size_t cut = len - 4;
    if (cut + 1 > out_cap) return false;
    memcpy(out, rel_path, cut);
    out[cut] = '\0';
    /* Stripped name must itself be a scannable shelf file: this
     * rejects .bak.bak, hidden names, and other shelves. */
    if (!picco_libidx_local_scan_path(out)) return false;
    return true;
}

bool picco_libidx_replace_ok(bool complete, size_t rec_count,
                             size_t dropped, size_t prev_count,
                             bool local_complete)
{
    if (!complete || dropped > 0)
        return false;
    if (rec_count == 0 && prev_count > 0)
        return false;
    if (!local_complete &&
        picco_libidx_shrink_refused(rec_count, prev_count))
        return false;
    return true;
}

/* ---- serialization ---- */

size_t picco_libidx_serialized_size(const picco_libidx_builder_t *b)
{
    if (!b) return 0;
    return LIBIDX_HEADER_LEN + b->rec_count * sizeof(picco_libidx_rec_t) +
           b->pool_len;
}

size_t picco_libidx_serialize(const picco_libidx_builder_t *b,
                              uint32_t built_seq,
                              uint8_t *out, size_t out_cap)
{
    size_t need = picco_libidx_serialized_size(b);
    if (!out || out_cap < need)
        return 0;
    uint32_t hdr[8] = { LIBIDX_MAGIC, LIBIDX_VERSION,
                        (uint32_t)b->rec_count,
                        (uint32_t)picco_libidx_series_count(b),
                        (uint32_t)b->pool_len, built_seq,
                        LIBIDX_HEADER_LEN, 0 };
    memcpy(out, hdr, sizeof(hdr));
    memcpy(out + LIBIDX_HEADER_LEN, b->recs,
           b->rec_count * sizeof(picco_libidx_rec_t));
    memcpy(out + LIBIDX_HEADER_LEN +
               b->rec_count * sizeof(picco_libidx_rec_t),
           b->pool, b->pool_len);
    /* CRC over records+pool in the reserved header word. Old
     * readers ignore it; new readers verify when nonzero (an
     * index written before CRC existed has 0 and still opens,
     * guarded by the record sanity checks in open). */
    uint32_t crc = libidx_crc32(out + LIBIDX_HEADER_LEN,
                                need - LIBIDX_HEADER_LEN, 0);
    if (crc == 0) crc = 1;
    memcpy(out + 7 * sizeof(uint32_t), &crc, sizeof(crc));
    return need;
}

bool picco_libidx_open(const uint8_t *buf, size_t len,
                       picco_libidx_view_t *view)
{
    if (!view) return false;
    memset(view, 0, sizeof(*view)); /* never leave a usable-looking view */
    if (!buf || len < LIBIDX_HEADER_LEN)
        return false;
    /* Records are cast in place: an unaligned buffer is UB and
     * faults on ESP32 unaligned loads. */
    if ((uintptr_t)buf & 3u)
        return false;
    uint32_t hdr[8];
    memcpy(hdr, buf, sizeof(hdr));
    if (hdr[0] != LIBIDX_MAGIC || hdr[1] != LIBIDX_VERSION ||
        hdr[6] != LIBIDX_HEADER_LEN)
        return false;
    size_t rec_count = hdr[2], pool_len = hdr[4];
    /* Division first: on 32-bit size_t a crafted rec_count could wrap
     * rec_count * sizeof(rec) back to a small value and pass the
     * exact-length check, then the offset loop reads out of bounds. */
    if (pool_len == 0 || pool_len > len - LIBIDX_HEADER_LEN ||
        rec_count > (len - LIBIDX_HEADER_LEN - pool_len) /
                        sizeof(picco_libidx_rec_t) ||
        LIBIDX_HEADER_LEN + rec_count * sizeof(picco_libidx_rec_t) +
                pool_len != len)
        return false;
    view->recs = (const picco_libidx_rec_t *)(buf + LIBIDX_HEADER_LEN);
    view->rec_count = rec_count;
    view->pool = (const char *)(buf + LIBIDX_HEADER_LEN +
                                rec_count * sizeof(picco_libidx_rec_t));
    view->pool_len = pool_len;
    view->built_seq = hdr[5];
    if (view->pool[0] != '\0' || view->pool[pool_len - 1] != '\0')
        goto fail;
    if (hdr[7] != 0 &&
        libidx_crc32(buf + LIBIDX_HEADER_LEN, len - LIBIDX_HEADER_LEN, 0) != hdr[7] &&
        !(hdr[7] == 1 &&
          libidx_crc32(buf + LIBIDX_HEADER_LEN, len - LIBIDX_HEADER_LEN, 0) == 0))
        goto fail;
    for (size_t i = 0; i < rec_count; ++i) {
        const picco_libidx_rec_t *r = &view->recs[i];
        const uint32_t offs[5] = { r->title_off, r->series_off,
                                   r->author_off, r->group_off, r->path_off };
        for (int k = 0; k < 5; ++k) {
            if (offs[k] >= pool_len ||
                !memchr(view->pool + offs[k], '\0', pool_len - offs[k]))
                goto fail;
        }
        /* Record sanity: a corrupt record must not reach the
         * finished/delete lane with a borrowed path. */
        if ((r->kind != PICCO_LIB_KIND_MANGA &&
             r->kind != PICCO_LIB_KIND_BOOK) ||
            r->progress_pct > 100 || r->vol_x100 < -1 ||
            r->chapter_x100 < -1 || !view->pool[r->path_off] ||
            (r->flags & ~(PICCO_LIBIDX_F_SPECIAL | PICCO_LIBIDX_F_LANG_EN |
                          PICCO_LIBIDX_F_FINISHED | PICCO_LIBIDX_F_FAV |
                          PICCO_LIBIDX_F_NEW | PICCO_LIBIDX_F_PAGES)))
            goto fail;
    }
    return true;
fail:
    memset(view, 0, sizeof(*view));
    return false;
}

const picco_libidx_rec_t *picco_libidx_find(const picco_libidx_view_t *v,
                                            uint32_t path_hash)
{
    if (!v) return NULL;
    for (size_t i = 0; i < v->rec_count; ++i)
        if (v->recs[i].path_hash == path_hash)
            return &v->recs[i];
    return NULL;
}

const picco_libidx_rec_t *picco_libidx_find_path(
    const picco_libidx_view_t *v, const char *rel_path)
{
    if (!v || !rel_path || !v->pool) return NULL;
    uint32_t folded = picco_libidx_path_hash(rel_path);
    uint32_t legacy = picco_libidx_path_hash_legacy(rel_path);
    const picco_libidx_rec_t *legacy_hit = NULL;
    for (size_t i = 0; i < v->rec_count; ++i) {
        const picco_libidx_rec_t *r = &v->recs[i];
        if (r->path_hash != folded && r->path_hash != legacy) continue;
        /* Hash is only a filter: a collision must not return a
         * different book. The pool path verifies, case-insensitively
         * (the query spelling may differ from the indexed one). */
        if (!picco_path_ci_equal(v->pool + r->path_off, rel_path))
            continue;
        if (r->path_hash == folded) return r;
        if (!legacy_hit) legacy_hit = r;
    }
    return legacy_hit;
}
