/* Unified library index records — see picco_libindex.h. Pure C. */
#include "picco_libindex.h"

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

uint32_t picco_libidx_path_hash(const char *rel_path)
{
    uint32_t h = 2166136261u;
    for (const char *p = "/sdcard/"; *p; ++p) {
        h ^= (uint8_t)*p;
        h *= 16777619u;
    }
    for (const char *p = rel_path; *p; ++p) {
        h ^= (uint8_t)*p;
        h *= 16777619u;
    }
    return h;
}

void picco_libidx_builder_init(picco_libidx_builder_t *b,
                               picco_libidx_rec_t *recs, size_t rec_cap,
                               char *pool, size_t pool_cap,
                               uint32_t *slots, size_t slot_cap)
{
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
            strcmp(b->pool + b->recs[i].series_off, s) == 0)
            return b->recs[i].series_off;
    }
    return pool_add(b, s, strlen(s));
}

static bool has_ext(const char *name, size_t len, const char *ext)
{
    size_t elen = strlen(ext);
    if (len <= elen)
        return false;
    const char *tail = name + len - elen;
    for (size_t i = 0; i < elen; ++i) {
        char c = tail[i];
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c != ext[i])
            return false;
    }
    return true;
}

static bool is_page_image(const char *name, size_t len)
{
    /* Same page set the manga reader scans (picco_reader.c), plus
     * webp: a BMP/raw-page chapter used to be invisible to the
     * index (search/favorites/counts) while opening fine. */
    return has_ext(name, len, ".jpg") || has_ext(name, len, ".jpeg") ||
           has_ext(name, len, ".png") || has_ext(name, len, ".webp") ||
           has_ext(name, len, ".bmp") || has_ext(name, len, ".raw");
}

static bool is_book_file(const char *name, size_t len, bool manga)
{
    /* Every format the shelf lists/opens must index, or search,
     * counts and Fav/Recent silently miss it. ".md" stays out
     * (notes, by design); ".zip" is a chapter archive only on the
     * manga shelf (reader counts it there), a stray archive among
     * books is not a book. */
    return has_ext(name, len, ".epub") || has_ext(name, len, ".pdf") ||
           has_ext(name, len, ".cbz") || has_ext(name, len, ".txt") ||
           has_ext(name, len, ".mobi") || has_ext(name, len, ".azw3") ||
           has_ext(name, len, ".azw") || has_ext(name, len, ".fb2") ||
           (manga && has_ext(name, len, ".zip"));
}

/* Series cover art by name, any case/depth: "Cover.jpg", "COVER-1",
 * "folder.jpg", "poster.png" in a series folder used to become a
 * chapter record for the series folder itself (search/counts/
 * Fav-Recent showed the series as a chapter). "coverage.jpg" is a
 * page, not cover art: the stem must end at a separator/digit/dot. */
static bool is_cover_art(const char *name, size_t len)
{
    static const char *const stems[] = { "cover", "folder", "poster" };
    for (size_t s = 0; s < sizeof(stems) / sizeof(stems[0]); s++) {
        size_t sl = strlen(stems[s]);
        if (len <= sl)
            continue;
        bool same = true;
        for (size_t i = 0; i < sl; i++) {
            char c = name[i];
            if (c >= 'A' && c <= 'Z')
                c = (char)(c - 'A' + 'a');
            if (c != stems[s][i])
                same = false;
        }
        char next = name[sl];
        if (same && (next == '.' || next == '-' || next == '_' ||
                     next == ' ' || (next >= '0' && next <= '9')))
            return true;
    }
    return false;
}

/* Find-or-create the record for a unit path. NULL when out of room. */
static picco_libidx_rec_t *unit_rec(picco_libidx_builder_t *b,
                                    const char *unit, size_t unit_len,
                                    bool *created)
{
    *created = false;
    uint32_t hash = 2166136261u;
    for (const char *p = "/sdcard/"; *p; ++p) {
        hash ^= (uint8_t)*p;
        hash *= 16777619u;
    }
    for (size_t i = 0; i < unit_len; ++i) {
        hash ^= (uint8_t)unit[i];
        hash *= 16777619u;
    }

    size_t mask = b->slot_cap ? b->slot_cap - 1 : 0;
    size_t at = hash & mask;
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
        if (strlen(have) == unit_len && memcmp(have, unit, unit_len) == 0)
            return &b->recs[idx];
        at = (at + 1) & mask;
    }
    /* No slot table, or table full: records created past slot_cap are
     * not in the table, so a probe miss proves nothing — linear scan
     * before creating, or the same unit gets a duplicate record. */
    if (!empty_slot || b->rec_count >= b->slot_cap) {
        for (size_t i = 0; i < b->rec_count; ++i) {
            const char *have = b->pool + b->recs[i].path_off;
            if (strlen(have) == unit_len && memcmp(have, unit, unit_len) == 0)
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
            if (cl == 0 || (cl == 1 && cs[0] == '.') ||
                (cl == 2 && cs[0] == '.' && cs[1] == '.'))
                return true;
            cs = path + i + 1;
        }
    }

    bool manga = clen[0] == 5 && memcmp(comp[0], "manga", 5) == 0;
    bool books = clen[0] == 5 && memcmp(comp[0], "books", 5) == 0;
    if (!manga && !books)
        return true; /* news/comics/etc. are not library units */

    char name[192], parent[128];
    bool created = false;
    picco_libidx_rec_t *r = NULL;

    if (manga && ncomp >= 3 && !is_cover_art(last, last_len) &&
        is_page_image(last, last_len)) {
        /* manga/<series>/<chapter>/<page>, or a loose chapter directly
         * on the shelf manga/<chapter>/<page>: unit is the chapter
         * folder. Deeper nesting (a volume folder above chapters) uses
         * the page's own parent folder, so chapters stay separate. */
        const char *unit = ncomp == 3 ? comp[1] : ncomp == 4 ? comp[2] : prev;
        size_t unit_clen = ncomp == 3 ? clen[1] : ncomp == 4 ? clen[2] : prev_len;
        size_t unit_len = (size_t)(unit + unit_clen - path);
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
                if (pc && pl0 >= 3 && (memcmp(pc, "Vol", 3) == 0 ||
                                       memcmp(pc, "vol", 3) == 0 ||
                                       memcmp(pc, "VOL", 3) == 0) &&
                    (pl0 == 3 || pc[3] == '.' || pc[3] == ' ' ||
                     pc[3] == '-' || pc[3] == '_' ||
                     (pc[3] >= '0' && pc[3] <= '9')) &&
                    prev3) {
                    pc = prev3;
                    pl0 = prev3_len;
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
            r->flags |= PICCO_LIBIDX_F_PAGES;
        }
        if (r->pages < UINT16_MAX)
            r->pages++;
    } else if (is_book_file(last, last_len, manga)) {
        /* A book file, or a .cbz chapter on either shelf. */
        size_t pool_snap = b->pool_len;
        r = unit_rec(b, path, len, &created);
        if (!r) {
            b->dropped++;
            return false;
        }
        if (created) {
            copy_trunc_utf8(name, sizeof(name), last, last_len);
            const char *par = NULL;
            if (ncomp >= 3) { /* folder above the file may name a series */
                copy_trunc_utf8(parent, sizeof(parent), prev, prev_len);
                par = parent;
            }
            picco_lib_kind_t kind = manga ? PICCO_LIB_KIND_MANGA
                                          : PICCO_LIB_KIND_BOOK;
            if (!fill_parsed(b, r, name, par, kind)) {
                drop_created(b, r, pool_snap);
                b->dropped++;
                return false;
            }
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
        int d = strcmp(s_sort_b->pool + a->series_off,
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
    int d = strcmp(s_sort_b->pool + a->title_off,
                   s_sort_b->pool + c->title_off);
    if (d)
        return d;
    return strcmp(s_sort_b->pool + a->path_off, s_sort_b->pool + c->path_off);
}

void picco_libidx_sort(picco_libidx_builder_t *b)
{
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

size_t picco_libidx_series_count(const picco_libidx_builder_t *b)
{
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

/* ---- serialization ---- */

size_t picco_libidx_serialized_size(const picco_libidx_builder_t *b)
{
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
    return need;
}

bool picco_libidx_open(const uint8_t *buf, size_t len,
                       picco_libidx_view_t *view)
{
    if (!buf || !view || len < LIBIDX_HEADER_LEN)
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
        return false;
    for (size_t i = 0; i < rec_count; ++i) {
        const picco_libidx_rec_t *r = &view->recs[i];
        const uint32_t offs[5] = { r->title_off, r->series_off,
                                   r->author_off, r->group_off, r->path_off };
        for (int k = 0; k < 5; ++k) {
            if (offs[k] >= pool_len ||
                !memchr(view->pool + offs[k], '\0', pool_len - offs[k]))
                return false;
        }
    }
    return true;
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
