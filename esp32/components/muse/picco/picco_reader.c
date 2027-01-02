/*
 * BOOX Picco — News, Books, and Manga Reader Engine.
 */

#include "picco_reader.h"
#include "picco_library.h"
#include "picco_journal.h"
#include <time.h>
#include "picco_hw.h"
#include "picco_formats.h"
#include "picco_comics.h"   /* GIF page decoder, shared with Comics */
#include "picco_formats_parse.h"
#include "picco_textnorm.h"
#include "picco_natural.h"
#include "picco_reader_logic.h"
#include "picco_state_migrate.h"
#include "picco_store_text.h" /* picco_store_swap_in */
#include "picco_manga_seek.h"
#include "picco_task.h"

#include <ctype.h>
#include <stdint.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <errno.h>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"

static const char *TAG = "picco.reader";

static char s_doc_path[192];
static char s_doc_title[96];
static char *s_doc_buf;
static size_t s_doc_len;
static bool s_doc_truncated;   /* file longer than the 4 MB RAM cap */
static size_t s_doc_offset;
static bool s_doc_preserve_offset; /* saved place past truncated window */
static bool s_doc_pos_no_save;     /* .pos unreadable at load: do not overwrite */
static size_t s_doc_preserved_offset; /* clamped display offset while preserving */
static size_t s_doc_preserved_saved;  /* the real saved place beyond it */
static bool doc_ensure_window(size_t offset);
static size_t s_page_history[64];
static int s_page_hist_len;
#define PICCO_MAX_CHAPTERS 1024
static uint32_t *s_chap;   /* chapter start offsets: form feeds (EPUB/PDF cache), "# " headings, "Chapter ..." lines */
static int s_chap_n;

/* Windowed cache documents (EPUB/PDF): s_doc_buf holds a RAM window
 * over the cache file at s_doc_base, not the whole book, so a
 * mid-book resume loads only the current chapter's neighbourhood
 * and paging back reloads earlier text from the card on demand.
 * s_doc_len is the window length; s_doc_avail is the converted
 * (partial) or total (complete) byte count in the file; s_doc_est
 * is the percent denominator (estimate while partial). Plain
 * text/news keep the whole-load path: base 0, avail == len. */
static char s_doc_cache_path[112];
static size_t s_doc_base;
static size_t s_doc_buf_cap;
static size_t s_doc_avail;
static size_t s_doc_est;
static bool s_doc_partial;    /* EPUB prefix only; rest converting */
static bool s_doc_windowed;
static size_t s_chap_loaded_bytes;
static bool s_chap_scanned;   /* lazy \f scan done (legacy/PDF cache) */

/* Background conversion task state. Two stop slots alternate per
 * spawn so a task still exiting after a switch never sees its stop
 * flag reset by the next book's task; generations keep a stale
 * task's progress callbacks out of the newly opened book. */
static volatile bool s_bg_stop[2];
static volatile bool s_bg_running;
static volatile int s_bg_gen;
static volatile int s_doc_gen;
static volatile size_t s_bg_bytes;
static volatile size_t s_bg_est;
static volatile bool s_bg_complete;
static volatile bool s_bg_stalled;
static volatile bool s_bg_truncated;
static bool s_bg_wanted;
static bool s_bg_urgent_wanted;
static bool s_bg_task_urgent;

#define PICCO_MANGA_MAX_PAGES 1024
static picco_item_t *s_manga_pages;   /* PSRAM, allocated on first manga folder */
static int s_manga_cap;               /* allocated slots (1024, less under PSRAM pressure) */
static int s_manga_count;
static int s_manga_idx;
static bool s_cbz_mode;
static bool s_manga_truncated;   /* folder pages beyond the 1024 cap */
static bool s_manga_preserve_pos; /* saved page past present count: don't persist clamp */
static bool s_manga_pos_no_save;   /* .mpos unreadable at load: do not overwrite */
static int s_manga_preserved_idx; /* clamped display page while preserving */
static bool s_manga_preserve_moved; /* saved another page since clamp */
static int s_manga_seen_idx = -1;  /* page whose render succeeded this open */
static volatile bool s_manga_save_suppressed; /* async-open worker: persist on landing only */
static char s_manga_src[192];
static char s_mpag_src[192];     /* chapter the saved .mpag total belongs to */
static int s_mpag_count;

/* One manga chapter state, two tasks: the UI turns/opens pages while
 * the prefetch task decodes neighbours. Every entry point that reads
 * or replaces the chapter (open, set-current, render, prefetch)
 * takes this mutex; without it, opening a new chapter mid-prefetch
 * rescanned s_manga_pages under the decoder, and the prefetch's
 * save/restore of s_manga_idx could rewind a page turn made while it
 * ran. Static storage: creation cannot fail or leak. First taken on
 * the UI task (open), before any prefetch task exists. */
static StaticSemaphore_t s_manga_mu_buf;
static SemaphoreHandle_t s_manga_mu;
static portMUX_TYPE s_manga_mu_mux = portMUX_INITIALIZER_UNLOCKED;
static void manga_lock(void)
{
    if (!s_manga_mu) {
        portENTER_CRITICAL(&s_manga_mu_mux);
        if (!s_manga_mu) s_manga_mu = xSemaphoreCreateMutexStatic(&s_manga_mu_buf);
        portEXIT_CRITICAL(&s_manga_mu_mux);
    }
    if (s_manga_mu) xSemaphoreTake(s_manga_mu, portMAX_DELAY);
}
static void manga_unlock(void)
{
    if (s_manga_mu) xSemaphoreGive(s_manga_mu);
}

static int cmp_items_desc(const void *a, const void *b)
{
    const picco_item_t *ia = (const picco_item_t *)a;
    const picco_item_t *ib = (const picco_item_t *)b;
    if (ia->is_dir != ib->is_dir) return ia->is_dir ? -1 : 1;
    return strcmp(ib->name, ia->name);
}

/* "Vol 2" before "Vol 10": picco_natural.h (overflow-safe). */
#define natural_cmp picco_natural_cmp

static int cmp_items_asc(const void *a, const void *b)
{
    const picco_item_t *ia = (const picco_item_t *)a;
    const picco_item_t *ib = (const picco_item_t *)b;
    if (ia->is_dir != ib->is_dir) return ia->is_dir ? -1 : 1;
    return natural_cmp(ia->name, ib->name);
}

static int cmp_items_newest(const void *a, const void *b)
{
    const picco_item_t *ia = (const picco_item_t *)a;
    const picco_item_t *ib = (const picco_item_t *)b;
    if (ia->mtime != ib->mtime) return ia->mtime > ib->mtime ? -1 : 1;
    return natural_cmp(ia->name, ib->name);
}

static picco_sort_t s_sort = PICCO_SORT_NEWEST;
void picco_reader_set_sort(picco_sort_t sort) { s_sort = sort < PICCO_SORT_COUNT ? sort : PICCO_SORT_NEWEST; }

static bool s_manga_latest = false;   /* earliest first unless flipped */
void picco_reader_set_manga_latest(bool latest) { s_manga_latest = latest; }
bool picco_reader_manga_latest(void) { return s_manga_latest; }

static int cmp_items_desc_natural(const void *a, const void *b)
{
    const picco_item_t *ia = (const picco_item_t *)a;
    const picco_item_t *ib = (const picco_item_t *)b;
    if (ia->is_dir != ib->is_dir) return ia->is_dir ? -1 : 1;
    return natural_cmp(ib->name, ia->name);
}

/* Manga order by parsed numbers, not raw names (Harry: still out of
 * order). Raw natural sort puts "Ch.2" before "Vol.01 Ch.0001" and
 * titled/special chapters wherever their title lands. The library
 * parser extracts series/vol/chapter (decimals x100, specials last);
 * sort series -> vol -> chapter -> name. Unknown vol sorts as 0 so
 * chapter-only names interleave by chapter; unknown chapter last.
 * Static parse buffers: qsort is single-threaded here and the parsed
 * struct is ~300 B -- two of them do not belong on the UI stack. */
static const char *s_manga_parent;
static int manga_key_cmp(const picco_item_t *ia, const picco_item_t *ib)
{
    static picco_lib_parsed_t pa, pb;
    picco_lib_parse_name(ia->name, s_manga_parent, PICCO_LIB_KIND_MANGA, &pa);
    picco_lib_parse_name(ib->name, s_manga_parent, PICCO_LIB_KIND_MANGA, &pb);
    char ka[96], kb[96];
    picco_lib_series_key(pa.series[0] ? pa.series : ia->name, ka, sizeof(ka));
    picco_lib_series_key(pb.series[0] ? pb.series : ib->name, kb, sizeof(kb));
    int c = strcmp(ka, kb);
    if (c) return c;
    int va = pa.vol_x100 < 0 ? 0 : pa.vol_x100;
    int vb = pb.vol_x100 < 0 ? 0 : pb.vol_x100;
    if (va != vb) return va < vb ? -1 : 1;
    int ca = pa.chapter_x100 < 0 ? 800000 : pa.chapter_x100;
    int cb = pb.chapter_x100 < 0 ? 800000 : pb.chapter_x100;
    if (ca != cb) return ca < cb ? -1 : 1;
    return natural_cmp(ia->name, ib->name);
}
int picco_reader_manga_name_cmp(const char *a, const char *b,
                                const char *parent)
{
    static picco_item_t ia, ib;
    memset(&ia, 0, sizeof(ia));
    memset(&ib, 0, sizeof(ib));
    strlcpy(ia.name, a ? a : "", sizeof(ia.name));
    strlcpy(ib.name, b ? b : "", sizeof(ib.name));
    s_manga_parent = parent;
    return manga_key_cmp(&ia, &ib);
}
/* Folder browsing (Harry 2026-12-23, reverting the one-ordered-
 * scroll flattening): a folder lists its direct contents --
 * subfolders first, then .cbz/archives -- each vol/chapter
 * ordered, and he keeps opening subfolders until chapter/pages. */
static int cmp_manga_asc(const void *a, const void *b)
{
    const picco_item_t *ia = (const picco_item_t *)a;
    const picco_item_t *ib = (const picco_item_t *)b;
    if (ia->is_dir != ib->is_dir)
        return ia->is_dir ? -1 : 1;
    return manga_key_cmp(ia, ib);
}
static int cmp_manga_desc(const void *a, const void *b)
{
    const picco_item_t *ia = (const picco_item_t *)a;
    const picco_item_t *ib = (const picco_item_t *)b;
    if (ia->is_dir != ib->is_dir)
        return ia->is_dir ? -1 : 1;
    return manga_key_cmp(ib, ia);
}

static bool manga_image_ext(const char *name);   /* defined below */

/* Direct page images in a folder (cover art beside chapter
 * subfolders is not a page). Same ext set manga_scan counts:
 * an all-GIF/avif/tif/heic chapter folder still opens as a
 * chapter, never vanished (its pages may be unseen,
 * which manga_scan already marks truncated). */
static bool manga_dir_direct_pages(const char *path)
{
    DIR *d = opendir(path);
    if (!d) return false;
    bool found = false;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' || picco_lib_cover_art(e->d_name))
            continue;
        if (manga_image_ext(e->d_name)) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

bool picco_manga_dir_is_chapter(const char *path)
{
    return path && manga_dir_direct_pages(path);
}

static int s_list_total;
int picco_reader_last_total(void) { return s_list_total; }
int picco_reader_list(const char *dir_path, picco_item_t *out, int max_out)
{
    if (!dir_path || !out || max_out <= 0 || !picco_sd_mounted()) return 0;
    DIR *d = opendir(dir_path);
    if (!d) return 0;

    /* News newest-first (YYYY-MM-DD prefix); manga earliest-first
     * (Harry: Ch.1 first, menu flips to latest) at shelf and chapter
     * level alike; Books by the chosen order, series folders in
     * order. The comparator is chosen before scanning so a folder
     * bigger than the cap keeps the FIRST max_out in display order
     * (earliest chapters), not an arbitrary readdir slice. */
    bool is_manga = strncmp(dir_path, "/sdcard/manga", 13) == 0 &&
                    (dir_path[13] == '\0' || dir_path[13] == '/');
    bool in_series = strncmp(dir_path, "/sdcard/", 8) == 0 &&
                     strchr(dir_path + 8, '/') != NULL;
    bool is_news = strncmp(dir_path, "/sdcard/news", 12) == 0 &&
                   (dir_path[12] == '\0' || dir_path[12] == '/');
    int (*cmp)(const void *, const void *);
    /* Exact library prefix only: a manga/books folder whose name
     * merely contains "news" must not flip to news order. */
    if (is_news) cmp = cmp_items_desc;
    else if (is_manga) {
        cmp = s_manga_latest ? cmp_manga_desc : cmp_manga_asc;
        const char *slash = strrchr(dir_path, '/');
        s_manga_parent = slash ? slash + 1 : dir_path;
    }
    else if (s_sort == PICCO_SORT_NEWEST && !in_series)
        cmp = cmp_items_newest;
    else cmp = cmp_items_asc;

    int count = 0;
    int total = 0;
    int worst = -1;   /* cached worst kept row (topk helper) */
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        /* Stat first: listability depends on dir-ness, and an entry
         * that vanished mid-scan (sync/USB) used to list as a
         * zero-size file that only failed when tapped. */
        char path[192];
        if (snprintf(path, sizeof(path), "%s/%s", dir_path, ent->d_name) >=
            (int)sizeof(path)) {
            /* A path that doesn't fit whole would stat/open the
             * wrong file: skip it (total still counts it for
             * "N of M" when it is a readable unit). */
            if (picco_lib_listable(ent->d_name, false)) total++;
            continue;
        }
        struct stat st;
        if (stat(path, &st) != 0) continue;
        bool is_dir = S_ISDIR(st.st_mode);
        /* Cover art / metadata / partial downloads are not rows:
         * cover.jpg in a series folder listed as an unread
         * chapter, a .PART (uppercase) as a book. Junk also stays
         * out of total, so "Showing N of M" counts readable units. */
        if (!picco_lib_listable(ent->d_name, is_dir)) continue;
        total++;
        if (strlen(ent->d_name) >= sizeof(((picco_item_t *)0)->name))
            continue;
        picco_item_t it;
        memset(&it, 0, sizeof(it));
        strlcpy(it.name, ent->d_name, sizeof(it.name));
        strlcpy(it.path, path, sizeof(it.path));
        it.is_dir = is_dir;
        it.size = (size_t)st.st_size;
        it.mtime = (uint32_t)st.st_mtime;
        /* Keep the first max_out in display order; the worst-row
         * cache keeps a thousands-entry shelf from rescanning the
         * kept 384 (manga cmp parses names) per overflow entry. */
        picco_reader_topk_offer(out, &count, max_out, sizeof(it), &it,
                                cmp, &worst);
    }
    closedir(d);
    s_list_total = total;
    ESP_LOGI("picco.reader", "scan %s: %d entries, showing %d%s",
             dir_path, total, count, total > count ? " (CAPPED)" : "");
    qsort(out, (size_t)count, sizeof(picco_item_t), cmp);
    return count;
}

static void state_path_hash_ext(uint32_t h, const char *ext, char *out,
                                size_t cap)
{
    snprintf(out, cap, "/sdcard/.picco_state/%08lx.%s", (unsigned long)h, ext);
}

static void state_path_ext(const char *file_path, const char *ext, char *out, size_t cap)
{
    state_path_hash_ext(picco_reader_state_hash(file_path), ext, out, cap);
}

static void state_path_for(const char *file_path, char *out, size_t cap)
{
    state_path_ext(file_path, "pos", out, cap);
}

/* Case-variant state migration, once per boot before the first
 * state read/write (also called explicitly at library-index load,
 * so it never lands inside a page turn: opening a book/chapter
 * reads state before any turn can save). The marker in
 * .picco_state makes later boots skip the scan. Concurrent first
 * access (UI shelf probe vs async-open worker) waits for the
 * migrator instead of racing its merge with a folded write;
 * dual-read covers reads if the wait ever times out. An unmounted
 * card does not latch the guard, so mounting later still migrates
 * before the first mounted state access. */
static volatile int s_state_migrate_state;   /* 0 todo, 1 running, 2 done */
void picco_reader_state_migrate_once(void)
{
    if (s_state_migrate_state == 2) return;
    if (!picco_sd_mounted()) return;
    if (!__atomic_compare_exchange_n(&s_state_migrate_state,
                                     &(int){0}, 1, false,
                                     __ATOMIC_ACQ_REL,
                                     __ATOMIC_ACQUIRE)) {
        for (int i = 0; i < 6000 && s_state_migrate_state == 1; i++)
            vTaskDelay(pdMS_TO_TICKS(10));
        return;
    }
    picco_state_migrate_stats_t st;
    picco_state_migrate_dir("/sdcard/.picco_state", &st);
    if (!st.marker_present)
        ESP_LOGI(TAG,
                 "state casefold migrate: scanned=%u renamed=%u "
                 "merged=%u already=%u no-owner=%u corrupt=%u "
                 "collision=%u failed=%u marker=%d",
                 st.scanned, st.renamed, st.merged, st.already,
                 st.no_owner, st.corrupt, st.collision, st.failed,
                 (int)st.marker_written);
    __atomic_store_n(&s_state_migrate_state, 2, __ATOMIC_RELEASE);
}

static bool journal_cleared_hash(uint32_t path_hash);  /* defined below */

/* Drop saved position/finished state for a deleted book/chapter, so a
 * later re-add of the same path does not inherit the old place or land
 * straight in the Read lane. A directory (series folder) also forgets
 * its descendants, whose chapter state is keyed by their own paths;
 * nested manga (series > Vol > chapters) puts that state two levels
 * down, so recurse a bounded depth. The journal needs a tombstone
 * too: markers alone left the journal's finished/progress entry to
 * resurrect the Read lane on re-add via the index merge. Only index
 * units (dirs, listable files) get one -- page images are not index
 * records and a chapter holds hundreds.
 *
 * Capture runs BEFORE removal and apply only after it lands:
 * stat/opendir fail on the just-deleted path, so the old
 * forget-after-delete walk wrote no tombstone at all and cleared
 * no child state. Entries are hashes only, so the capture of a
 * whole series stays a few KB of PSRAM, freed on apply/discard. */
struct picco_reader_forget_list {
    picco_forget_entry_t *entries;
    size_t n;
    size_t cap;
    bool overflow;   /* cap hit: later units keep their state */
};

/* 8192 index units (chapters/books) is far past any shelf Harry
 * deletes in one tap; the cap only bounds a pathological tree. */
#define PICCO_FORGET_MAX 8192

static bool forget_capture_add(picco_reader_forget_list_t *list,
                               const char *path, bool listable, bool is_root)
{
    if (!picco_forget_capture_wanted(is_root, listable)) return true;
    picco_forget_entry_t e = {
        .state_hash = picco_reader_state_hash(path),
        .journal_hash = 0,
        .legacy_state_hash = picco_reader_state_hash_legacy(path),
        .legacy_journal_hash = 0,
        .tombstone = false,
    };
    if (listable && strncmp(path, "/sdcard/", 8) == 0) {
        e.journal_hash = picco_libidx_path_hash(path + 8);
        e.legacy_journal_hash = picco_libidx_path_hash_legacy(path + 8);
        e.tombstone = true;
    }
    if (list->n >= list->cap && list->cap < PICCO_FORGET_MAX) {
        size_t ncap = list->cap ? list->cap * 2 : 64;
        if (ncap > PICCO_FORGET_MAX) ncap = PICCO_FORGET_MAX;
        picco_forget_entry_t *grown = (picco_forget_entry_t *)
            heap_caps_realloc(list->entries,
                              ncap * sizeof(*grown), MALLOC_CAP_SPIRAM);
        if (!grown) return false;
        list->entries = grown;
        list->cap = ncap;
    }
    if (!picco_forget_list_add(list->entries, list->cap, &list->n, e)) {
        list->overflow = true;
        return false;
    }
    return true;
}

static void forget_capture_depth(picco_reader_forget_list_t *list,
                                 const char *path, int depth)
{
    struct stat pst;
    bool have_stat = stat(path, &pst) == 0;
    bool is_dir = have_stat && S_ISDIR(pst.st_mode);
    const char *base = strrchr(path, '/');
    /* Root with no stat (already gone): still capture it, listable
     * as a dir, so a late forget tombstones the root at least. */
    bool listable = picco_lib_listable(base ? base + 1 : path,
                                       have_stat ? is_dir : depth == 0);
    forget_capture_add(list, path, listable, depth == 0);
    if (depth >= 6 || !is_dir) return;
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;   // ".", "..", hidden dirs
        char child[320];
        if (snprintf(child, sizeof(child), "%s/%s", path, e->d_name) >=
            (int)sizeof(child)) continue;
        forget_capture_depth(list, child, depth + 1);
    }
    closedir(d);
}

picco_reader_forget_list_t *picco_reader_forget_capture(const char *path)
{
    if (!path || !path[0]) return NULL;
    picco_reader_forget_list_t *list = (picco_reader_forget_list_t *)
        heap_caps_calloc(1, sizeof(*list), MALLOC_CAP_SPIRAM);
    if (!list) return NULL;
    forget_capture_depth(list, path, 0);
    if (list->overflow)
        ESP_LOGW(TAG, "forget capture capped at %d units for %s",
                 PICCO_FORGET_MAX, path);
    return list;
}

void picco_reader_forget_discard(picco_reader_forget_list_t *list)
{
    if (!list) return;
    heap_caps_free(list->entries);
    heap_caps_free(list);
}

static bool at_or_under(const char *child, const char *parent)
{
    size_t pl = strlen(parent);
    while (pl > 1 && parent[pl - 1] == '/') pl--;
    return strncmp(child, parent, pl) == 0 &&
           (child[pl] == '\0' || child[pl] == '/');
}

void picco_reader_forget_apply(picco_reader_forget_list_t *list,
                               const char *path)
{
    if (!path || !path[0]) {
        picco_reader_forget_discard(list);
        return;
    }
    /* The deleted item may still be the open doc/chapter in RAM:
     * the next close/page-turn would re-save its position (and
     * finished marker) over the state just dropped. Detach the
     * save keys; the in-RAM pages stay readable. */
    if (s_doc_path[0] && at_or_under(s_doc_path, path)) {
        picco_reader_stop_conversion();   /* deleting the converting book */
        s_bg_wanted = false;
        s_bg_urgent_wanted = false;
        s_doc_path[0] = '\0';
    }
    if (s_manga_src[0] && at_or_under(s_manga_src, path)) s_manga_src[0] = '\0';
    if (s_mpag_src[0] && at_or_under(s_mpag_src, path)) {
        s_mpag_src[0] = '\0';
        s_mpag_count = 0;
    }
    if (!list) list = picco_reader_forget_capture(path);
    if (!list) return;   /* allocation failed: nothing safe to clear */
    static const char *exts[] = {"pos", "bread", "mpos", "mread", "mpag"};
    for (size_t i = 0; i < list->n; i++) {
        const picco_forget_entry_t *e = &list->entries[i];
        if (e->tombstone) {
            journal_cleared_hash(e->journal_hash);
            /* Legacy exact-case journal finish must die too, or the
             * dual-key merge resurrects the Read lane on re-add. */
            if (e->legacy_journal_hash &&
                e->legacy_journal_hash != e->journal_hash)
                journal_cleared_hash(e->legacy_journal_hash);
        }
        /* Folded and legacy exact-case keys both: a legacy file
         * migration left behind (no owner, collision) would
         * otherwise resurrect the deleted item's place/read lane
         * through dual-read. */
        uint32_t keys[2] = {e->state_hash, e->legacy_state_hash};
        for (int key = 0; key < 2; key++) {
            if (key == 1 && keys[1] == keys[0]) break;
            char sp[128];
            for (size_t k = 0; k < sizeof(exts) / sizeof(exts[0]); k++) {
                state_path_hash_ext(keys[key], exts[k], sp, sizeof(sp));
                remove(sp);
                /* The .bak a crash mid-swap parked (readers fall
                 * back to it) and any torn .tmp must die too, or a
                 * re-added chapter resurrects the deleted one's
                 * place/read lane. */
                char alt[140];
                snprintf(alt, sizeof(alt), "%s.bak", sp);
                remove(alt);
                snprintf(alt, sizeof(alt), "%s.tmp", sp);
                remove(alt);
            }
        }
    }
    picco_reader_forget_discard(list);
}


/* Position files: "<pos>\n<source path>\n", written via .tmp + rename so
 * power loss mid-write can't truncate the saved place away. The path line
 * makes a 32-bit hash collision detectable instead of silently sharing a
 * position between two books/chapters. */
static bool state_write(const char *sp, unsigned pos, const char *owner)
{
    picco_reader_state_migrate_once();
    mkdir("/sdcard/.picco_state", 0775);
    char tmp[140];
    snprintf(tmp, sizeof(tmp), "%s.tmp", sp);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fprintf(f, "%u\n%s\n", pos, owner) >= 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp); return false; }
    /* Shared swap: FAT rename won't overwrite, and a .bak holding
     * the only saved position survives until the new one lands. */
    char bak[140];
    snprintf(bak, sizeof(bak), "%s.bak", sp);
    if (!picco_store_swap_in(tmp, sp, bak)) { remove(tmp); return false; }
    return true;
}


/* Journal the finish so the read lane survives sync/index rebuilds
 * even if the .mread/.bread marker is mirrored away. Best-effort. */
/* Sane wall clock only: a future-skewed open_seq is kept as the
 * max forever and would pin the item atop Recent permanently; a
 * pre-NTP epoch buries it. Out-of-range reads as unknown (0). */
static uint32_t journal_now(void)
{
    time_t now = time(NULL);
    return (now > 1700000000 && now < 2000000000) ? (uint32_t)now : 0;
}

static void journal_finished(const char *path)
{
    if (!path || strncmp(path, "/sdcard/", 8) != 0) return;
    picco_journal_entry_t e = {
        .path_hash = picco_libidx_path_hash(path + 8),
        .flags = PICCO_LIBIDX_F_FINISHED,
        .progress_pct = 100,
        .open_seq = 0,
        .opened_ts = journal_now(),
    };
    picco_journal_append(PICCO_JOURNAL_FILE, &e);
}

/* Chapter grew past its finished count: tombstone the journal
 * finish too, or the index overlay keeps it in the Read lane and
 * Delete-all-read deletes the new unread pages. */
static bool journal_cleared_hash(uint32_t path_hash)
{
    picco_journal_entry_t e = {
        .path_hash = path_hash,
        .flags = 0,
        .progress_pct = 0,
        .open_seq = 0,
        .opened_ts = journal_now(),
    };
    return picco_journal_append(PICCO_JOURNAL_FILE, &e);
}

static bool journal_cleared(const char *path)
{
    /* No journal entry can exist for a non-SD path (journal_finished
     * has the same guard), so the clear is vacuously done. */
    if (!path || strncmp(path, "/sdcard/", 8) != 0) return true;
    bool ok = journal_cleared_hash(picco_libidx_path_hash(path + 8));
    /* Tombstone the legacy exact-case key too: a pre-fold finish
     * entry would otherwise outlive this clear in the dual-key
     * merge and keep a grown chapter in the Read lane. */
    uint32_t legacy = picco_libidx_path_hash_legacy(path + 8);
    if (legacy != picco_libidx_path_hash(path + 8))
        ok = journal_cleared_hash(legacy) && ok;
    return ok;
}

/* Journal finish verdict for one path, streamed line by line (the
 * journal can be MBs; loading it whole here would compete with the
 * page render). UNKNOWN = exists but unreadable: the finish may
 * still be in there, so callers must not record the question
 * handled. Absent journal proves no finish. */
enum journal_finish { JOURNAL_NOT_FINISHED, JOURNAL_FINISHED,
                      JOURNAL_UNKNOWN };
static enum journal_finish journal_finish_state(const char *path)
{
    if (!path || strncmp(path, "/sdcard/", 8) != 0)
        return JOURNAL_NOT_FINISHED;
    /* Folded and legacy exact-case entries both count (a legacy
     * finish written under a variant spelling cannot be migrated
     * -- the journal stores no path -- but this spelling's exact
     * key still finds it). */
    uint32_t hash = picco_libidx_path_hash(path + 8);
    uint32_t legacy_hash = picco_libidx_path_hash_legacy(path + 8);
    if (!picco_bak_restore(PICCO_JOURNAL_FILE)) return JOURNAL_UNKNOWN;
    errno = 0;
    FILE *f = fopen(PICCO_JOURNAL_FILE, "rb");
    if (!f) return errno == ENOENT ? JOURNAL_NOT_FINISHED
                                   : JOURNAL_UNKNOWN;
    picco_journal_entry_t acc = {0};
    picco_journal_entry_t legacy_acc = {0};
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        if (len == sizeof(line) - 1 && line[len - 1] != '\n' &&
            !feof(f)) {
            /* Overlong line: consume the rest, never parse a chunk
             * of it as its own entry. */
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n') { }
            continue;
        }
        picco_journal_entry_t e;
        if (picco_journal_parse(line, len, &e, 1) == 1) {
            if (e.path_hash == hash)
                picco_journal_fold(&acc, &e);
            else if (e.path_hash == legacy_hash)
                picco_journal_fold(&legacy_acc, &e);
        }
    }
    bool err = ferror(f) != 0;
    fclose(f);
    if (err) return JOURNAL_UNKNOWN;
    return picco_journal_finish_combine(
               legacy_acc.path_hash != 0, legacy_acc.flags,
               acc.path_hash != 0, acc.flags)
               ? JOURNAL_FINISHED : JOURNAL_NOT_FINISHED;
}

/* Recent ordering: every successful library open (book, manga
 * chapter folder, .cbz on either shelf) journals open_seq=now.
 * Manga opens used to append nothing, so Fav/Recent ordered manga
 * by sync added-time and a chapter read yesterday sank below
 * every newly synced unread chapter. pct>=1: never a tombstone. */
static void journal_opened(const char *path)
{
    if (s_manga_save_suppressed) return;   /* cancelled open: no Recent pollution */
    if (!path || (strncmp(path, "/sdcard/books/", 14) != 0 &&
                  strncmp(path, "/sdcard/manga/", 14) != 0))
        return;
    uint32_t now = journal_now();
    picco_journal_entry_t e = {
        .path_hash = picco_libidx_path_hash(path + 8),
        .flags = 0, .progress_pct = 1,
        .open_seq = now,
        .opened_ts = now,
    };
    picco_journal_append(PICCO_JOURNAL_FILE, &e);
}

/* One state file: true when it holds a valid record for owner
 * (a saved 0 counts -- page 1 / offset 0 is still in progress).
 * Legacy one-line files (no owner line) are still accepted. */
static bool state_read_file(const char *sp, const char *owner,
                            unsigned *out)
{
    if (out) *out = 0;
    FILE *f = fopen(sp, "rb");
    if (!f) return false;
    char num[32];
    /* %u would wrap a corrupt "-1" to ~4 billion: reject signs and
     * values no real book/chapter can hold (doc cap is 4 MB). */
    bool ok = fscanf(f, "%31s", num) == 1 &&
              num[0] >= '0' && num[0] <= '9';
    unsigned pos = 0;
    if (ok) {
        char *end = NULL;
        unsigned long v = strtoul(num, &end, 10);
        if (!end || *end || v > 64ul * 1024 * 1024) ok = false;
        else pos = (unsigned)v;
    }
    char line[256];
    if (ok && fgets(line, sizeof(line), f)) {   /* rest of line 1 */
        if (fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = '\0';
            /* Case-insensitive: a folded file written under
             * spelling A validates for spelling B; a different
             * path (hash collision) still rejects. */
            if (line[0] && !picco_path_ci_equal(line, owner))
                ok = false;
        }
    }
    fclose(f);
    if (ok && out) *out = pos;
    return ok;
}

/* Dual-read transition: try the folded key (main, then .bak --
 * a crash mid-swap parks the only saved position there), then
 * the pre-fold exact-case key for the current spelling (main,
 * then .bak). Migration moves every attributable legacy file,
 * so the legacy leg covers no-owner files, collisions, and any
 * file a failed/interrupted migration left behind. Writes
 * always go to the folded key. Remove the legacy leg only in a
 * later bundle, once no card can still hold exact-case files. */
/* mtime_out (optional): mtime of the exact file that validated,
 * 0 when stat fails -- the book-finish demotion compares it
 * against the book file's mtime, so it must be the marker that
 * actually holds the record, not a sibling copy. */
static bool state_read_present_ex(const char *owner, const char *ext,
                                  unsigned *out, int64_t *mtime_out)
{
    picco_reader_state_migrate_once();
    if (mtime_out) *mtime_out = 0;
    uint32_t keys[2] = {picco_reader_state_hash(owner),
                        picco_reader_state_hash_legacy(owner)};
    for (int key = 0; key < 2; key++) {
        if (key == 1 && keys[1] == keys[0]) break;
        char sp[128];
        state_path_hash_ext(keys[key], ext, sp, sizeof(sp));
        const char *suffixes[2] = {"", ".bak"};
        for (int i = 0; i < 2; i++) {
            char path[140];
            snprintf(path, sizeof(path), "%s%s", sp, suffixes[i]);
            if (!state_read_file(path, owner, out)) continue;
            if (mtime_out) {
                struct stat st;
                if (stat(path, &st) == 0)
                    *mtime_out = (int64_t)st.st_mtime;
            }
            return true;
        }
    }
    if (out) *out = 0;
    return false;
}

static bool state_read_present(const char *owner, const char *ext,
                               unsigned *out)
{
    return state_read_present_ex(owner, ext, out, NULL);
}

/* Returns the stored position, or 0 if absent/corrupt/owned by
 * another path. */
static unsigned state_read(const char *owner, const char *ext)
{
    unsigned pos = 0;
    state_read_present(owner, ext, &pos);
    return pos;
}

/* Remove a state file under both keys (main/.bak/.tmp): clearing
 * only the folded marker would let dual-read resurrect a legacy
 * .mread for a chapter that grew. False when any copy that
 * exists could not be removed. */
static bool state_remove(const char *owner, const char *ext)
{
    uint32_t keys[2] = {picco_reader_state_hash(owner),
                        picco_reader_state_hash_legacy(owner)};
    bool ok = true;
    for (int key = 0; key < 2; key++) {
        if (key == 1 && keys[1] == keys[0]) break;
        char sp[128];
        state_path_hash_ext(keys[key], ext, sp, sizeof(sp));
        const char *suffixes[3] = {"", ".bak", ".tmp"};
        for (int i = 0; i < 3; i++) {
            char path[140];
            snprintf(path, sizeof(path), "%s%s", sp, suffixes[i]);
            if (remove(path) != 0) {
                struct stat st;
                if (stat(path, &st) == 0) ok = false;
            }
        }
    }
    return ok;
}

/* Probe verdict for one state file (main or .bak): VALID record,
 * ABSENT (ENOENT), CORRUPT (readable but invalid/foreign: rewrite
 * is the repair), UNREADABLE (exists, transient failure: saving
 * the RAM stand-in would wipe the stored place). */
static enum picco_state_probe state_probe_file(const char *sp,
                                               const char *owner,
                                               unsigned *out)
{
    if (state_read_file(sp, owner, out)) return PICCO_STATE_VALID;
    FILE *f = fopen(sp, "rb");
    if (!f) return errno == ENOENT ? PICCO_STATE_ABSENT
                                   : PICCO_STATE_UNREADABLE;
    char num[32];
    int got = fscanf(f, "%31s", num);
    bool err = ferror(f) != 0;
    fclose(f);
    if (got != 1 && err) return PICCO_STATE_UNREADABLE;
    return PICCO_STATE_CORRUPT;
}

/* Dual-key probe, same order as state_read_present: any VALID
 * wins (its value is the stored place), else any UNREADABLE
 * blocks saving over a place that may still be there, else
 * CORRUPT when something readable-but-invalid exists, else
 * ABSENT. */
static enum picco_state_probe state_probe(const char *owner,
                                          const char *ext,
                                          unsigned *out)
{
    picco_reader_state_migrate_once();
    uint32_t keys[2] = {picco_reader_state_hash(owner),
                        picco_reader_state_hash_legacy(owner)};
    bool unreadable = false, corrupt = false;
    for (int key = 0; key < 2; key++) {
        if (key == 1 && keys[1] == keys[0]) break;
        char sp[128];
        state_path_hash_ext(keys[key], ext, sp, sizeof(sp));
        const char *suffixes[2] = {"", ".bak"};
        for (int i = 0; i < 2; i++) {
            char path[140];
            snprintf(path, sizeof(path), "%s%s", sp, suffixes[i]);
            unsigned value = 0;
            enum picco_state_probe v =
                state_probe_file(path, owner, &value);
            if (v == PICCO_STATE_VALID) {
                if (out) *out = value;
                return v;
            }
            if (v == PICCO_STATE_UNREADABLE) unreadable = true;
            else if (v == PICCO_STATE_CORRUPT) corrupt = true;
        }
    }
    if (out) *out = 0;
    if (unreadable) return PICCO_STATE_UNREADABLE;
    return corrupt ? PICCO_STATE_CORRUPT : PICCO_STATE_ABSENT;
}

/* Manga/CBZ page position, keyed by chapter path like the text offset. */
static void manga_save_pos(void)
{
    /* Async-open worker decode: .mpos/.mpag/.mread/journal all
     * wait for landing (finish_async_open), so escaping a
     * prev-chapter open cannot overwrite the saved place or
     * finish the chapter unseen. */
    if (s_manga_save_suppressed) return;
    if (!s_manga_src[0] || s_manga_count <= 0 || !picco_sd_mounted()) return;
    /* Still sitting on the clamped page of a partially-synced
     * chapter: persisting it (or the partial .mpag total) would
     * wipe the real saved place. A page turn moves idx off the
     * clamp and saves normally below. */
    if (!picco_manga_pos_save_ok(s_manga_preserve_pos, s_manga_idx,
                                 s_manga_preserved_idx,
                                 s_manga_preserve_moved))
        return;
    char sp[128];
    state_path_ext(s_manga_src, "mpos", sp, sizeof(sp));
    if (s_manga_pos_no_save) {
        /* Re-probe: once readable/absent, Harry's current page
         * is intentional and may save; while unreadable, the
         * stored place must survive this stand-in. */
        unsigned stored = 0;
        s_manga_pos_no_save = picco_state_probe_blocks_save(
            state_probe(s_manga_src, "mpos", &stored));
    }
    bool mpos_ok = !s_manga_pos_no_save &&
                   state_write(sp, (unsigned)s_manga_idx, s_manga_src);
    s_manga_preserve_moved = picco_manga_preserve_moved_after(
        s_manga_preserve_moved, s_manga_idx, s_manga_preserved_idx,
        mpos_ok);
    /* Total pages beside the position: a .cbz cannot be counted
     * from the shelf without opening it (disturbing the chapter
     * being read), so its label read "p. 12" with no denominator.
     * Written only when the chapter/total changes, not per turn. */
    if (strcmp(s_mpag_src, s_manga_src) != 0 ||
        s_mpag_count != s_manga_count) {
        state_path_ext(s_manga_src, "mpag", sp, sizeof(sp));
        /* Probe the recorded total BEFORE overwriting it: for a
         * journal-only finish it is the only growth proof. */
        unsigned old_total = 0;
        enum picco_state_probe mpag_probe =
            state_probe(s_manga_src, "mpag", &old_total);
        /* Chapter grew past its finished count: drop the stale
         * .mread so it leaves the Read lane until the new last
         * page. Checked only on chapter/total change, not per turn. */
        bool clear_failed = false;
        bool preserve_mpag = false;
        if (s_manga_idx < s_manga_count - 1) {
            unsigned done = 0;
            enum picco_state_probe marker =
                state_probe(s_manga_src, "mread", &done);
            enum picco_manga_mread_clear act =
                picco_manga_mread_clear_action(marker, done,
                                               s_manga_count);
            bool journal_only = false;
            if (act == PICCO_MANGA_MREAD_KEEP &&
                (marker == PICCO_STATE_ABSENT ||
                 marker == PICCO_STATE_CORRUPT) &&
                (mpag_probe == PICCO_STATE_UNREADABLE ||
                 (mpag_probe == PICCO_STATE_VALID && old_total > 0 &&
                  old_total < (unsigned)s_manga_count))) {
                /* No marker: a journal-only finish may still hold
                 * the grown chapter in the Read lane. */
                enum journal_finish jf =
                    journal_finish_state(s_manga_src);
                act = picco_manga_journal_clear_action(
                    marker, mpag_probe, old_total, s_manga_count,
                    jf == JOURNAL_FINISHED, jf == JOURNAL_UNKNOWN);
                journal_only = act != PICCO_MANGA_MREAD_KEEP;
            }
            if (act == PICCO_MANGA_MREAD_RETRY) {
                /* Marker/journal/.mpag unreadable: don't record
                 * the total as handled, or the stale finish is
                 * never cleared. Journal-only retry also keeps
                 * the old .mpag: overwriting it destroys the
                 * growth proof the retry needs. */
                clear_failed = true;
                preserve_mpag = journal_only;
            } else if (act == PICCO_MANGA_MREAD_CLEAR) {
                if (!journal_cleared(s_manga_src)) {
                    /* Tombstone append failed: the journal finish
                     * still promotes the Read lane. Keep marker
                     * and old .mpag so the next save retries with
                     * both proofs intact. */
                    clear_failed = true;
                    preserve_mpag = true;
                } else {
                    /* A failed remove leaves the stale .mread in
                     * the Read lane; don't record the total as
                     * handled, or no later save retries the clear.
                     * A corrupt/absent marker promotes nothing, so
                     * its remove failing is harmless. */
                    /* Both keys: a legacy .mread left behind
                     * would resurrect via dual-read. */
                    if (!state_remove(s_manga_src, "mread") &&
                        !journal_only)
                        clear_failed = true;
                }
            }
        }
        bool mpag_ok = !preserve_mpag &&
                       state_write(sp, (unsigned)s_manga_count,
                                   s_manga_src);
        if (picco_manga_mpag_record_after(mpag_ok, clear_failed)) {
            strlcpy(s_mpag_src, s_manga_src, sizeof(s_mpag_src));
            s_mpag_count = s_manga_count;
        }
    }
    if (picco_manga_finish_ok(s_manga_idx, s_manga_count,
                              s_manga_truncated, s_manga_preserve_pos,
                              s_manga_seen_idx)) {
        /* Last page reached: finished. Persisted for the Read lane;
         * nothing is ever auto-deleted. Value = total pages. A
         * truncated chapter's last KEPT page is not its end. */
        state_path_ext(s_manga_src, "mread", sp, sizeof(sp));
        bool first_finish = state_read(s_manga_src, "mread") == 0;
        /* Journal first: if the marker write then fails, the next
         * last-page save retries both (duplicate journal lines
         * accumulate harmlessly). Marker-first lost the journal
         * entry forever on a torn append. */
        if (first_finish) journal_finished(s_manga_src);
        state_write(sp, (unsigned)s_manga_count, s_manga_src);
    }
}

static int manga_load_pos(void)
{
    s_manga_preserve_pos = false;
    s_manga_preserved_idx = 0;
    s_manga_preserve_moved = false;
    s_manga_seen_idx = -1;   /* new chapter: nothing seen yet */
    if (!s_manga_src[0] || s_manga_count <= 0) return 0;
    unsigned saved = 0;
    s_manga_pos_no_save = picco_state_probe_blocks_save(
        state_probe(s_manga_src, "mpos", &saved));
    int pos = picco_manga_resume_page((int)saved,
                                      s_manga_count, &s_manga_preserve_pos);
    s_manga_preserved_idx = pos;
    ESP_LOGI(TAG, "manga resume %s page %d/%d", s_manga_src,
             pos + 1, s_manga_count);
    return pos;
}

/* Image files in a chapter folder (its page count), or 0 when
 * unknown (.cbz, unreadable). Mirrors manga_scan exactly -- same
 * extensions, dotfiles skipped, subfolders recursed, same-stem
 * duplicates counted once (manga_dedupe_same_stem) -- or the
 * progress denominator lies (p. 50/44). Bounded scan. */
#define MANGA_COUNT_SEEN_CAP 2048
/* any_newer (optional): set when a page or nested-archive file is
 * newer than newer_than (the .mread marker) -- the edition was
 * replaced after finishing even if the count still matches. The
 * walk already stats every file, so this costs nothing extra; it
 * only runs when the folder-mtime gate already triggered a count,
 * so an untouched finished chapter still skips the scan. */
static void manga_chapter_pages_rec(const char *path, int depth, int *n,
                                    char *seen, int *n_seen,
                                    time_t newer_than, bool *any_newer,
                                    bool loose_root)
{
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *ent;
    /* Cap far past the reader's 1024 kept pages: capping the count
     * at 1024 made a chapter that grew past it read as unchanged. */
    while ((ent = readdir(d)) != NULL && *n < 100000) {
        if (ent->d_name[0] == '.') continue;
        char child[192];
        if (snprintf(child, sizeof(child), "%s/%s", path, ent->d_name) >=
            (int)sizeof(child)) continue;
        struct stat st;
        if (stat(child, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            /* Same depth manga_scan reads to: pages 4-5 folders
             * deep are shown, so they must count here too or a
             * chapter that gained them reads as unchanged. */
            if (depth < 5)
                manga_chapter_pages_rec(child, depth + 1, n, seen, n_seen,
                                        newer_than, any_newer, false);
            continue;
        }
        if (any_newer && st.st_mtime > newer_than &&
            (picco_manga_page_ext(ent->d_name) ||
             picco_manga_archive_unseen(ent->d_name,
                                        loose_root && depth == 5)))
            *any_newer = true;
        if (picco_manga_page_ext(ent->d_name)) {
            if (picco_manga_page_count_new(seen, 192, n_seen,
                                           MANGA_COUNT_SEEN_CAP, child))
                (*n)++;
        }
    }
    closedir(d);
}
/* Loose-pages unit marker (saved resume paths from the brief
 * flattened-list era): path ends
 * "/." and means direct pages of that folder only. */
static bool manga_loose_marker(const char *path)
{
    size_t n = path ? strlen(path) : 0;
    return n >= 2 && path[n - 2] == '/' && path[n - 1] == '.';
}
static int manga_chapter_pages(const char *path, time_t newer_than,
                               bool *any_newer)
{
    int n = 0, n_seen = 0;
    /* Seen set for same-stem dedupe; allocation failure falls back
     * to counting every file (the pre-dedupe behaviour). */
    char *seen = (char *)heap_caps_malloc(
        (size_t)MANGA_COUNT_SEEN_CAP * 192, MALLOC_CAP_SPIRAM);
    /* Loose unit: direct pages only (depth cap stops recursion),
     * not every chapter under the series folder. */
    bool loose = manga_loose_marker(path);
    manga_chapter_pages_rec(path, loose ? 5 : 0, &n, seen, &n_seen,
                            newer_than, any_newer, loose);
    free(seen);
    return n;
}

/* Pages added inside a chapter subfolder (split chapters) change
 * that subfolder's mtime, not the chapter folder's, so the mtime
 * gate below missed the growth and the chapter stayed Read.
 * Page-looking names are files; stat only the rest to find dirs,
 * so the gate stays cheaper than counting every page. */
static bool chapter_subdir_newer_rec(const char *path, time_t ts, int depth)
{
    DIR *d = opendir(path);
    if (!d) return true;   /* unreadable: count honestly */
    bool newer = false;
    struct dirent *ent;
    while (!newer && (ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (picco_manga_page_ext(ent->d_name)) continue;
        char child[320];
        if (snprintf(child, sizeof(child), "%s/%s", path, ent->d_name) >=
            (int)sizeof(child)) continue;
        struct stat st;
        if (stat(child, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        /* A page added two folders down changes only that folder's
         * mtime, not its parent's: checking direct subfolders
         * alone missed nested growth and the chapter stayed Read.
         * Walk as deep as manga_scan reads. */
        if (st.st_mtime > ts ||
            (depth < 5 && chapter_subdir_newer_rec(child, ts, depth + 1)))
            newer = true;
    }
    closedir(d);
    return newer;
}
static bool chapter_subdir_newer(const char *path, time_t ts)
{
    return chapter_subdir_newer_rec(path, ts, 0);
}

int picco_manga_read_state(const char *chapter_path, int *page, int *pages)
{
    if (page) *page = 0;
    if (pages) *pages = 0;
    if (!chapter_path || !chapter_path[0] || !picco_sd_mounted()) return 0;
    /* A path that doesn't fit whole would hash a truncated key and
     * read another chapter's state: unknown, not wrong. */
    if (strlen(chapter_path) >= 192) return 0;
    char norm[192];
    strlcpy(norm, chapter_path, sizeof(norm));
    {   /* same key normalization as manga open (trailing slash) */
        size_t n = strlen(norm);
        while (n > 1 && norm[n - 1] == '/') norm[--n] = '\0';
    }
    chapter_path = norm;
    char sp[128];
    unsigned total = 0;
    int64_t marker_mtime = 0;
    state_read_present_ex(chapter_path, "mread", &total, &marker_mtime);
    if (total > 100000) total = 0;   /* torn .mread: no chapter is this long */
    state_path_ext(chapter_path, "mpos", sp, sizeof(sp));
    unsigned pos = 0;
    bool have_pos = state_read_present(chapter_path, "mpos", &pos);
    if (pos > 100000) { have_pos = false; pos = 0; }  /* torn .mpos */
    /* Actual page count now, so a chapter that grew after finishing
     * reads in-progress again. Counting a folder per shelf row is
     * real SD work, so a finished chapter untouched since its
     * .mread was written skips the scan (mtime gate). */
    int actual = 0;
    bool need_actual = have_pos;
    /* Unknown marker mtime fails closed like the book guard: a
     * flapping in-progress label is recoverable, deleting an
     * unread edition is not. */
    bool pages_replaced = total > 0 && marker_mtime <= 0;
    if (total > 0) {
        struct stat cst;
        bool have_stat = stat(chapter_path, &cst) == 0 &&
                         marker_mtime > 0;
        need_actual = !have_stat ||
                      cst.st_mtime > (time_t)marker_mtime;
        if (have_stat && !need_actual && S_ISDIR(cst.st_mode))
            need_actual = chapter_subdir_newer(chapter_path,
                                               (time_t)marker_mtime);
        if (have_stat && need_actual && S_ISREG(cst.st_mode) &&
            cst.st_mtime > (time_t)marker_mtime) {
            /* A .cbz replaced since finishing may have grown; the
             * saved .mpag total is the OLD count, so trusting it
             * kept a grown chapter in the Read deletion queue.
             * In progress until reopened recounts it. */
            if (page) *page = have_pos ? (int)pos + 1 : (int)total;
            return 1;
        }
    }
    if (need_actual) {
        /* Same-count replacement: the count walk also flags any
         * page/archive file newer than the .mread marker, so a
         * re-downloaded edition leaves the Read deletion queue
         * even when it has exactly as many pages as the old one. */
        actual = manga_chapter_pages(chapter_path, (time_t)marker_mtime,
                                     total > 0 && marker_mtime > 0
                                         ? &pages_replaced : NULL);
        if (actual <= 0) {   /* .cbz: total saved beside the position */
            state_path_ext(chapter_path, "mpag", sp, sizeof(sp));
            unsigned saved = state_read(chapter_path, "mpag");
            if (saved <= 100000) actual = (int)saved;
        }
    }
    int decided = picco_manga_state_decide(total, have_pos, pos, actual,
                                           pages_replaced, page, pages);
    if (decided == 2) {
        char mp[224];
        snprintf(mp, sizeof(mp), "%s/.picco-incomplete", chapter_path);
        struct stat mst;
        if (stat(mp, &mst) == 0) decided = 1;   /* incomplete: never Read lane */
    }
    return decided;
}

static void save_offset(void)
{
    if (!s_doc_path[0] || !picco_sd_mounted()) return;
    /* Still on the clamped display offset of a truncated window:
     * persisting it (close, or opening another book) would wipe
     * the real saved place beyond the window. */
    if (!picco_reader_offset_save_ok(s_doc_preserve_offset, s_doc_offset,
                                     s_doc_preserved_offset))
        return;
    char sp[128];
    state_path_for(s_doc_path, sp, sizeof(sp));
    if (s_doc_pos_no_save) {
        unsigned stored = 0;
        s_doc_pos_no_save = picco_state_probe_blocks_save(
            state_probe(s_doc_path, "pos", &stored));
        if (s_doc_pos_no_save) return;
    }
    state_write(sp, (unsigned)s_doc_offset, s_doc_path);
}

int picco_book_read_state(const char *book_path, int *pct)
{
    if (pct) *pct = -1;
    if (!book_path || !book_path[0] || !picco_sd_mounted()) return 0;
    /* Same guard as manga state: a path that doesn't fit the item
     * record would read another book's state / lie on percent. */
    if (strlen(book_path) >= 192) return 0;
    char sp[128];
    unsigned bread = 0;
    int64_t marker_mtime = 0;
    if (state_read_present_ex(book_path, "bread", &bread,
                              &marker_mtime) && bread > 0) {
        /* Replaced/grown after finishing: the new edition is
         * unread and must leave the Read deletion queue (the
         * journal overlay keeps a demotion at 1). Percent stays
         * unknown: the saved offset counts the old edition. */
        struct stat bst;
        int64_t book_mtime = stat(book_path, &bst) == 0
                                 ? (int64_t)bst.st_mtime : 0;
        int state = picco_book_marker_state(bread, book_mtime,
                                            marker_mtime);
        if (state == 2 && pct) *pct = 100;
        return state;
    }
    state_path_for(book_path, sp, sizeof(sp));
    unsigned pos = 0;
    if (!state_read_present(book_path, "pos", &pos)) return 0;
    /* Percent only when the file itself is the text (txt/md): an
     * EPUB/PDF offset counts converted-cache chars, not file bytes,
     * so a shelf percent would be a lie. */
    if (pct && !picco_fmt_is_epub(book_path) && !picco_fmt_is_pdf(book_path)) {
        struct stat st;
        if (stat(book_path, &st) == 0 && st.st_size > 0) {
            unsigned p = (unsigned)((uint64_t)pos * 100 / (uint64_t)st.st_size);
            *pct = p > 99 ? 99 : (int)p;
        }
    }
    return 1;
}

static size_t load_offset(const char *file_path)
{
    unsigned saved = 0;
    s_doc_pos_no_save = picco_state_probe_blocks_save(
        state_probe(file_path, "pos", &saved));
    return (size_t)saved;
}

/* ─── Background EPUB conversion + windowed cache reading ──────────────── */

typedef struct {
    char src[192];
    int gen;
    bool urgent;
} bg_job_t;

static void bg_progress(void *ctx, const picco_fmt_prog_info_t *info)
{
    bg_job_t *job = (bg_job_t *)ctx;
    if (!job || job->gen != s_doc_gen) return;   /* stale task, new book */
    if (info->converted_bytes > s_bg_bytes)
        s_bg_bytes = info->converted_bytes;
    if (info->est_total > 0) s_bg_est = info->est_total;
    s_bg_stalled = info->stalled;
    if (info->truncated) s_bg_truncated = true;
    if (info->complete) s_bg_complete = true;
}

static void bg_task(void *arg)
{
    bg_job_t *job = (bg_job_t *)arg;
    picco_fmt_convert_rest(job->src, &s_bg_stop[job->gen & 1],
                           job->urgent, bg_progress, job);
    s_bg_running = false;
    free(job);
    picco_task_exit();
}

/* Fold background progress into the open document's view. Cheap
 * volatile reads only: safe from render/page-turn paths. */
static void doc_refresh(void)
{
    if (!s_doc_windowed || s_bg_gen != s_doc_gen) return;
    if (s_bg_bytes > s_doc_avail) s_doc_avail = s_bg_bytes;
    if (s_doc_partial && s_bg_est > s_doc_est) s_doc_est = s_bg_est;
    if (s_doc_partial && s_bg_complete) {
        s_doc_partial = false;
        if (s_bg_truncated) s_doc_truncated = true;
        s_doc_avail = s_bg_bytes;
        s_doc_est = s_doc_avail;
        /* .prog renamed to .txt at finalize: follow it. */
        size_t n = strlen(s_doc_cache_path);
        if (n > 5 && strcmp(s_doc_cache_path + n - 5, ".prog") == 0)
            s_doc_cache_path[n - 5] = '\0';
    }
    if (s_doc_est < s_doc_avail) s_doc_est = s_doc_avail;
}

static void bg_ensure(bool urgent)
{
    if (!s_doc_partial || !s_doc_path[0]) return;
    if (s_bg_stalled && !urgent) return;
    if (s_bg_running) {
        if (urgent && !s_bg_task_urgent) {
            /* Harry is waiting at the converted end: stop the
             * polite background pace; the tick respawns urgent. */
            s_bg_stop[s_bg_gen & 1] = true;
            s_bg_urgent_wanted = true;
        }
        return;
    }
    bg_job_t *job = (bg_job_t *)heap_caps_calloc(
        1, sizeof(bg_job_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!job) { s_bg_wanted = false; return; }
    strlcpy(job->src, s_doc_path, sizeof(job->src));
    job->urgent = urgent;
    job->gen = ++s_bg_gen;
    s_doc_gen = job->gen;
    s_bg_stop[job->gen & 1] = false;
    s_bg_bytes = s_doc_avail;
    s_bg_est = s_doc_est;
    s_bg_complete = false;
    s_bg_truncated = false;
    if (urgent) s_bg_stalled = false;
    s_bg_task_urgent = urgent;
    s_bg_running = true;
    if (!picco_task_spawn(bg_task, "picco_epub", 16384, job, 2)) {
        s_bg_running = false;
        s_bg_wanted = false;   /* page-next re-arms; no tick spam */
        free(job);
    }
}

void picco_reader_stop_conversion(void)
{
    if (s_bg_running) s_bg_stop[s_bg_gen & 1] = true;
    /* s_bg_wanted stays: sleep/switch stops the task, and waking
     * back into the reader tick resumes conversion. Close and
     * forget clear it. */
    s_doc_gen++;   /* stale callbacks can no longer touch this doc */
}

bool picco_reader_tick(void)
{
    size_t offset_before = s_doc_offset;
    doc_refresh();
    /* Conversion caught up with a preserved deep place (fresh
     * prefix clamp): land on the real place if Harry is still
     * sitting on the clamp, then let saves flow again. If he
     * browsed away meanwhile, his current place simply starts
     * saving from here -- it never overwrote the deep place. */
    if (s_doc_preserve_offset && s_doc_windowed &&
        picco_reader_preserve_release(s_doc_avail, s_doc_preserved_saved,
                                      !s_doc_partial, s_doc_truncated)) {
        bool on_clamp = s_doc_offset == s_doc_preserved_offset;
        size_t saved = s_doc_preserved_saved;
        if (on_clamp && saved < s_doc_avail &&
            !doc_ensure_window(saved)) {
            /* Window reload failed (SD hiccup): stay on the clamp
             * and keep preserving, retry next tick. Landing on the
             * deep place outside the loaded window blanked the page
             * and a Prev tap then snapped out of bounds. */
        } else {
            s_doc_preserve_offset = false;
            s_doc_preserved_saved = 0;
            if (on_clamp && saved < s_doc_avail) {
                s_doc_offset = saved;
                while (s_doc_offset < s_doc_base + s_doc_len &&
                       ((unsigned char)s_doc_buf[s_doc_offset - s_doc_base] &
                        0xC0) == 0x80)
                    s_doc_offset++;
            }
            save_offset();
        }
    }
    if (s_doc_partial && s_bg_wanted && !s_bg_running)
        bg_ensure(s_bg_urgent_wanted);
    if (!s_bg_running) s_bg_urgent_wanted = false;
    /* True when preservation landed on the deep place and moved
     * the offset: the UI's page measurement is stale (see
     * picco_reader_land_action). */
    return s_doc_offset != offset_before;
}

bool picco_reader_partial(void)
{
    doc_refresh();
    return s_doc_buf && s_doc_partial;
}

bool picco_reader_converting(void)
{
    return s_doc_partial && s_bg_running && s_bg_gen == s_doc_gen;
}

bool picco_reader_conversion_running(void)
{
    return s_bg_running;
}

bool picco_reader_stalled(void)
{
    doc_refresh();
    return s_doc_partial && s_bg_stalled && !s_bg_running;
}

size_t picco_reader_converted_bytes(void)
{
    doc_refresh();
    return s_doc_avail;
}

void picco_reader_close_text(void)
{
    picco_reader_stop_conversion();
    s_bg_wanted = false;
    s_bg_urgent_wanted = false;
    save_offset();
    free(s_doc_buf);
    s_doc_buf = NULL;
    s_doc_len = 0;
    s_doc_truncated = false;
    s_doc_offset = 0;
    s_doc_preserve_offset = false;
    s_doc_preserved_offset = 0;
    s_doc_preserved_saved = 0;
    s_page_hist_len = 0;
    s_doc_path[0] = '\0';
    s_doc_title[0] = '\0';
    s_doc_cache_path[0] = '\0';
    s_doc_base = 0;
    s_doc_buf_cap = 0;
    s_doc_avail = 0;
    s_doc_est = 0;
    s_doc_partial = false;
    s_doc_windowed = false;
    s_chap_loaded_bytes = 0;
    s_chap_scanned = false;
    free(s_chap);
    s_chap = NULL;
    s_chap_n = 0;
}

/* Load the RAM window around offset from the cache file. Only
 * committed bytes (s_doc_avail) are read, so a background append
 * in flight is never half-seen. */
static bool doc_window_load(size_t offset)
{
    doc_refresh();
    if (!s_doc_buf || s_doc_avail == 0) return false;
    if (offset >= s_doc_avail) offset = s_doc_avail - 1;
    size_t cap = s_doc_buf_cap;
    size_t base = picco_epub_window_base(offset, s_doc_avail, cap);
    size_t want = s_doc_avail - base;
    if (want > cap) want = cap;
    FILE *f = fopen(s_doc_cache_path, "rb");
    if (!f) {
        /* .prog renamed to .txt under us (finalize raced the
         * refresh): ask the cache where the book lives now. */
        picco_fmt_prog_info_t info;
        char rp[112];
        if (picco_fmt_prog_info(s_doc_path, &info, rp, sizeof(rp))) {
            strlcpy(s_doc_cache_path, rp, sizeof(s_doc_cache_path));
            if (info.complete) {
                s_doc_partial = false;
                if (info.truncated) s_doc_truncated = true;
                s_doc_avail = info.converted_bytes;
                s_doc_est = s_doc_avail;
                if (offset >= s_doc_avail) offset = s_doc_avail - 1;
                base = picco_epub_window_base(offset, s_doc_avail, cap);
                want = s_doc_avail - base;
                if (want > cap) want = cap;
            }
            f = fopen(s_doc_cache_path, "rb");
        }
    }
    if (!f) return false;
    bool ok = fseek(f, (long)base, SEEK_SET) == 0;
    size_t got = 0;
    while (ok && got < want) {
        size_t n = fread(s_doc_buf + got, 1, want - got, f);
        if (n == 0) break;
        got += n;
    }
    fclose(f);
    if (got < want) {
        /* Short read (SD hiccup). The read lands in the live
         * buffer, so a partial read has already overwritten the
         * old window: invalidate it (len 0) so no torn page is
         * served and the next page-text/turn retries the load.
         * A zero-byte failure left the old window intact. */
        ESP_LOGW(TAG, "%s: window short read %u of %u at %u",
                 s_doc_path, (unsigned)got, (unsigned)want, (unsigned)base);
        s_doc_len = picco_epub_window_len_after_load(s_doc_len, got, want);
        return false;
    }
    s_doc_buf[got] = '\0';
    for (size_t i = 0; i < got; i++)
        if (s_doc_buf[i] == '\f') s_doc_buf[i] = '\n';
    s_doc_base = base;
    s_doc_len = got;
    return true;
}

static bool doc_ensure_window(size_t offset)
{
    if (!s_doc_windowed) return true;
    doc_refresh();
    if (picco_epub_window_serves(s_doc_base, s_doc_len, offset, s_doc_avail))
        return true;
    return doc_window_load(offset);
}

static bool line_starts_chapter(const char *p)
{
    if (p[0] == '#' && (p[1] == ' ' || (p[1] == '#' && p[2] == ' '))) return true;
    return strncmp(p, "Chapter ", 8) == 0 || strncmp(p, "CHAPTER ", 8) == 0;
}

static void index_chapters(void)
{
    s_chap = (uint32_t *)heap_caps_malloc(sizeof(uint32_t) * PICCO_MAX_CHAPTERS, MALLOC_CAP_SPIRAM);
    if (!s_chap) return;
    for (size_t i = 0; i < s_doc_len && s_chap_n < PICCO_MAX_CHAPTERS; ++i) {
        bool mark = false;
        if (s_doc_buf[i] == '\f') {
            s_doc_buf[i] = '\n';
            mark = true;
        } else if ((i == 0 || s_doc_buf[i - 1] == '\n') && line_starts_chapter(s_doc_buf + i)) {
            mark = true;
        }
        if (mark && (s_chap_n == 0 || i - s_chap[s_chap_n - 1] > 64)) s_chap[s_chap_n++] = (uint32_t)i;
    }
    s_chap_loaded_bytes = s_doc_len;
}

/* Chapter marks for a windowed cache doc: from the meta journal
 * when the progressive converter wrote it; legacy complete caches
 * (and PDFs) get a lazy chunked \f scan on first chapter jump, so
 * opening never reads previous chapters just to index them. */
static void doc_load_chapters(void)
{
    free(s_chap);
    s_chap = (uint32_t *)heap_caps_malloc(sizeof(uint32_t) * PICCO_MAX_CHAPTERS, MALLOC_CAP_SPIRAM);
    s_chap_n = 0;
    if (!s_chap) return;
    s_chap_n = picco_fmt_prog_chapters(s_doc_path, s_chap, PICCO_MAX_CHAPTERS);
    while (s_chap_n > 0 && s_chap[s_chap_n - 1] >= s_doc_avail) s_chap_n--;
    s_chap_loaded_bytes = s_doc_avail;
}

static void doc_refresh_chapters(void)
{
    if (!s_doc_windowed) return;
    doc_refresh();
    if (s_chap_n > 0) {
        if (s_doc_avail > s_chap_loaded_bytes) doc_load_chapters();
        return;
    }
    if (s_chap_scanned) return;
    s_chap_scanned = true;
    if (!s_chap) {
        s_chap = (uint32_t *)heap_caps_malloc(sizeof(uint32_t) * PICCO_MAX_CHAPTERS, MALLOC_CAP_SPIRAM);
        if (!s_chap) return;
    }
    char *chunk = (char *)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM);
    if (!chunk) return;
    FILE *f = fopen(s_doc_cache_path, "rb");
    if (f) {
        size_t at = 0;
        size_t left = s_doc_avail;
        while (left > 0 && s_chap_n < PICCO_MAX_CHAPTERS) {
            size_t want = left < 8192 ? left : 8192;
            size_t got = fread(chunk, 1, want, f);
            if (got == 0) break;
            for (size_t i = 0; i < got && s_chap_n < PICCO_MAX_CHAPTERS; i++) {
                if (chunk[i] == '\f' &&
                    (s_chap_n == 0 || at + i - s_chap[s_chap_n - 1] > 64))
                    s_chap[s_chap_n++] = (uint32_t)(at + i);
            }
            at += got;
            left -= got;
            if (got < want) break;
        }
        fclose(f);
    }
    free(chunk);
    s_chap_loaded_bytes = s_doc_avail;
}

int picco_reader_chapter(int dir)
{
    if (!s_doc_buf) return 0;
    doc_refresh_chapters();
    if (dir > 0 && s_doc_partial) {
        bool ahead = false;
        for (int i = 0; i < s_chap_n; i++)
            if ((size_t)s_chap[i] > s_doc_offset) { ahead = true; break; }
        if (!ahead) {
            /* Next chapter not converted yet: convert urgently and
             * let the UI retry, never "No next chapter". */
            s_bg_wanted = true;
            bg_ensure(true);
            return -1;
        }
    }
    size_t target = s_doc_offset;
    if (s_doc_partial && s_chap_n <= 1 && dir < 0) {
        if (s_doc_offset == 0) return 0;
        target = 0;   /* 10%-of-converted would lie; start is honest */
    } else if (!picco_reader_chapter_target(s_chap, s_chap_n, s_doc_offset,
                                            dir, s_doc_avail, &target)) {
        return 0;   /* first/last chapter: UI says so */
    }
    if (!doc_ensure_window(target)) return 0;
    while (target < s_doc_base + s_doc_len &&
           (s_doc_buf[target - s_doc_base] == '\n' ||
            s_doc_buf[target - s_doc_base] == ' '))
        target++;
    if (target >= s_doc_avail || target == s_doc_offset) return 0;
    /* The whitespace skip can run past the window end; a failed
     * reload there must not commit+save a blank outside offset.
     * (Ensure still runs for forward margin when inside.) */
    if (!doc_ensure_window(target) &&
        !picco_reader_window_contains(s_doc_base, s_doc_len, target))
        return 0;
    /* Prev returns to where the jump left from, not ~a page before
     * the chapter start (clearing history did that). */
    picco_reader_history_push(s_page_history, &s_page_hist_len, 64,
                              s_doc_offset);
    s_doc_offset = target;
    save_offset();
    return 1;
}

static void doc_set_title(const char *file_path)
{
    strlcpy(s_doc_path, file_path, sizeof(s_doc_path));
    const char *slash = strrchr(file_path, '/');
    char raw_title[96];
    strlcpy(raw_title, slash ? slash + 1 : file_path, sizeof(raw_title));
    picco_textnorm_utf8(raw_title, strlen(raw_title), s_doc_title, sizeof(s_doc_title));
}

/* EPUB/PDF: progressive cache + windowed load around the saved
 * place. Previous chapters are neither converted nor loaded. */
static esp_err_t open_cache_doc(const char *file_path, size_t saved)
{
    picco_fmt_prog_info_t info;
    char cache_path[112];
    esp_err_t err = picco_fmt_open_cache(file_path, saved, cache_path,
                                         sizeof(cache_path), &info);
    if (err != ESP_OK) return err;
    if (info.converted_bytes == 0) return ESP_FAIL;

    size_t cap = 256 * 1024;
    s_doc_buf = NULL;
    while (cap >= 64 * 1024) {
        s_doc_buf = (char *)heap_caps_malloc(cap + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_doc_buf) break;
        cap /= 2;
    }
    if (!s_doc_buf) return ESP_ERR_NO_MEM;

    s_doc_windowed = true;
    s_doc_buf_cap = cap;
    strlcpy(s_doc_cache_path, cache_path, sizeof(s_doc_cache_path));
    s_doc_avail = info.converted_bytes;
    s_doc_est = info.est_total > s_doc_avail ? info.est_total : s_doc_avail;
    s_doc_partial = info.partial;
    s_doc_truncated = info.truncated;
    doc_set_title(file_path);

    bool preserve = false;
    size_t offset;
    if (saved < s_doc_avail) {
        offset = saved;
    } else if (!s_doc_partial && !s_doc_truncated) {
        offset = 0;   /* stale place past a complete book: restart */
    } else {
        /* Saved place past the converted prefix (cache pruned or a
         * torn rollback): show the converted end, preserve the real
         * place, background conversion extends toward it. */
        offset = s_doc_avail > 1024 ? s_doc_avail - 1024 : 0;
        preserve = true;
    }
    s_doc_offset = offset;
    s_doc_preserve_offset = preserve;   /* before any close can save */
    s_doc_preserved_offset = offset;
    s_doc_preserved_saved = preserve ? saved : 0;
    if (!doc_window_load(offset)) {
        picco_reader_close_text();
        return ESP_FAIL;
    }
    if (preserve) {
        /* Snap the clamped display to a word boundary in-window. */
        size_t local = s_doc_offset - s_doc_base;
        size_t t = picco_reader_prev_snap(s_doc_buf, local + 1024 > s_doc_len
                                              ? s_doc_len : local + 1024,
                                          1024);
        if (t > 0) s_doc_offset = s_doc_base + t;
    }
    /* A pre-normalization offset can land mid-sequence; snap forward. */
    while (s_doc_offset < s_doc_base + s_doc_len &&
           ((unsigned char)s_doc_buf[s_doc_offset - s_doc_base] & 0xC0) == 0x80)
        s_doc_offset++;
    s_doc_preserve_offset = preserve;
    s_doc_preserved_offset = s_doc_offset;
    s_page_hist_len = 0;
    doc_load_chapters();
    /* The converter already normalized glyphs; a window needing it
     * would shift byte offsets if rewritten, so log and leave it. */
    if (picco_textnorm_needed(s_doc_buf, s_doc_len))
        ESP_LOGW(TAG, "%s: cache window has unnormalized glyphs", file_path);
    save_offset();
    journal_opened(file_path);
    s_bg_stalled = info.stalled;
    s_bg_wanted = s_doc_partial;
    s_bg_urgent_wanted = false;
    s_bg_bytes = s_doc_avail;
    s_bg_est = s_doc_est;
    s_bg_complete = !s_doc_partial;
    if (s_doc_partial) bg_ensure(false);
    ESP_LOGI(TAG, "Opened %s (%u of ~%u bytes%s, offset %u)",
             s_doc_title, (unsigned)s_doc_avail, (unsigned)s_doc_est,
             s_doc_partial ? ", converting" : "", (unsigned)s_doc_offset);
    return ESP_OK;
}

esp_err_t picco_reader_open_text(const char *file_path)
{
    /* s_doc_path holds 191 chars: a longer path would truncate and
     * save/load position under different keys (resume lost). */
    if (!file_path || !file_path[0] || strlen(file_path) >= sizeof(s_doc_path))
        return ESP_ERR_INVALID_ARG;
    /* Listed but unconvertible (anything but EPUB/PDF/plain
     * text): refuse before touching the open book; the UI toasts
     * "Couldn't read that format". Raw-loading one rendered
     * garbage and could mark it finished unseen. */
    if (picco_book_unsupported_ext(file_path))
        return ESP_ERR_NOT_SUPPORTED;
    picco_reader_close_text();
    size_t saved = load_offset(file_path);

    if (picco_fmt_is_epub(file_path) || picco_fmt_is_pdf(file_path))
        return open_cache_doc(file_path, saved);

    FILE *f = fopen(file_path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return ESP_FAIL; }
    long sz = ftell(f);
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return ESP_FAIL; }
    if (sz <= 0) {
        fclose(f);
        return ESP_FAIL;
    }
    /* Cap single-document RAM load to 4 MB in 8 MB PSRAM (long novels) */
    size_t to_read = (sz > 4 * 1024 * 1024) ? (4 * 1024 * 1024) : (size_t)sz;
    /* Fragmented PSRAM (news archive + caches) can refuse one big
     * block while plenty is free in pieces: halve the window until
     * it fits instead of "Out of memory" on an ordinary novel.
     * The truncated flag keeps a partial window from ever marking
     * the book finished. */
    s_doc_buf = NULL;
    while (to_read > 0) {
        s_doc_buf = (char *)heap_caps_malloc(to_read + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_doc_buf) break;
        to_read = picco_reader_load_retry_cap(to_read);
    }
    if (!s_doc_buf) {
        fclose(f);
        return ESP_ERR_NO_MEM;
    }
    s_doc_truncated = to_read < (size_t)sz;
    s_doc_len = fread(s_doc_buf, 1, to_read, f);
    fclose(f);
    if (s_doc_len < to_read) {
        /* SD hiccup / file replaced mid-open: a truncated "book"
         * would page to a false end and mark itself finished.
         * Fail honestly; reopening retries the whole read. */
        ESP_LOGW(TAG, "%s: short read %u of %u bytes", file_path,
                 (unsigned)s_doc_len, (unsigned)to_read);
        free(s_doc_buf);
        s_doc_buf = NULL;
        s_doc_len = 0;
        s_doc_truncated = false;
        return ESP_FAIL;
    }
    s_doc_buf[s_doc_len] = '\0';

    /* UTF-16 plain-text book (BOM-marked): transcode to UTF-8
     * first, or the BOM draws as junk and every non-ASCII
     * character garbles. Exact-size allocation; on failure the
     * original buffer opens as before. Saved offsets live in
     * transcoded space, consistent across opens. */
    if (picco_textnorm_utf16_bom(s_doc_buf, s_doc_len)) {
        size_t nlen = picco_textnorm_utf16_len(s_doc_buf, s_doc_len);
        char *nbuf = nlen ? (char *)heap_caps_malloc(nlen + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
        if (nbuf) {
            s_doc_len = picco_textnorm_utf16_utf8(s_doc_buf, s_doc_len,
                                                  nbuf, nlen + 1);
            free(s_doc_buf);
            s_doc_buf = nbuf;
        }
    }

    /* No tofu boxes: rewrite glyphs the font chain can't draw (curly
     * quotes, em dashes, CP1252 bytes, emoji...) to renderable text.
     * Untouched books keep their buffer and exact saved offsets; on
     * allocation failure the original opens as before. */
    if (picco_textnorm_needed(s_doc_buf, s_doc_len)) {
        size_t nlen = picco_textnorm_len(s_doc_buf, s_doc_len);
        char *nbuf = (char *)heap_caps_malloc(nlen + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (nbuf) {
            s_doc_len = picco_textnorm_utf8(s_doc_buf, s_doc_len, nbuf, nlen + 1);
            free(s_doc_buf);
            s_doc_buf = nbuf;
        }
    }

    doc_set_title(file_path);
    s_doc_windowed = false;
    s_doc_partial = false;
    s_doc_base = 0;
    s_doc_buf_cap = s_doc_len;
    s_doc_avail = s_doc_len;
    s_doc_est = s_doc_len;
    index_chapters();
    s_doc_offset = picco_reader_resume_offset(s_doc_buf, saved,
                                              s_doc_len, s_doc_truncated,
                                              &s_doc_preserve_offset);
    /* A pre-normalization offset can land mid-sequence; snap forward. */
    while (s_doc_offset < s_doc_len &&
           ((unsigned char)s_doc_buf[s_doc_offset] & 0xC0) == 0x80)
        s_doc_offset++;
    s_doc_preserved_offset = s_doc_offset;
    s_doc_preserved_saved = s_doc_preserve_offset ? saved : 0;
    s_page_hist_len = 0;
    /* Save the place now, not only on the first turn: opening a
     * book and leaving/sleeping left no .pos, so the shelf called
     * a started book unread. Unless the window was truncated below
     * the saved place: persisting the clamped display offset would
     * wipe the real place (see picco_reader_resume_offset);
     * save_offset() itself refuses while on the clamp, so close
     * and page turns are covered by the same guard. */
    save_offset();
    /* Recently-opened first on Books shelf: journal open_seq=now,
     * only once the book actually opened (a corrupt tap must not
     * promote itself). pct>=1 so merge never clears finished/fav. */
    journal_opened(file_path);
    ESP_LOGI(TAG, "Opened %s (%u bytes, offset %u)", s_doc_title, (unsigned)s_doc_len, (unsigned)s_doc_offset);
    return ESP_OK;
}

bool picco_reader_is_open(void) { return s_doc_buf != NULL; }
bool picco_reader_truncated(void) { return s_doc_buf && s_doc_truncated; }
const char *picco_reader_path(void) { return s_doc_path; }
const char *picco_manga_source(void) { return s_manga_src; }

/* Chapter-jump target page, or -1 when the jump would land on
 * the current page (last/first chapter, +-10 clamped at an end):
 * the UI toasts instead of silently re-decoding the same page. */
int picco_manga_chapter_target(int dir)
{
    if (s_manga_count <= 0) return -1;
    int t;
    if (s_cbz_mode) t = picco_cbz_chapter_page(s_manga_idx, dir);
    else {
        t = s_manga_idx + (dir > 0 ? 10 : -10);
        if (t < 0) t = 0;
        if (t >= s_manga_count) t = s_manga_count - 1;
    }
    return picco_manga_jump_or_none(s_manga_idx, t);
}
bool picco_manga_is_cbz(void) { return s_cbz_mode; }
const char *picco_reader_title(void) { return s_doc_title; }

const char *picco_reader_page_text(size_t *out_offset, size_t *out_total)
{
    doc_refresh();
    if (out_offset) *out_offset = s_doc_offset;
    if (out_total)
        *out_total = s_doc_partial && s_doc_est > s_doc_avail
                         ? s_doc_est : s_doc_avail;
    if (!s_doc_buf) return "";
    if (s_doc_offset < s_doc_base ||
        s_doc_offset >= s_doc_base + s_doc_len) {
        /* Window reload failed on the turn (SD hiccup): retry here
         * rather than render a blank page. */
        if (!s_doc_windowed || !doc_window_load(s_doc_offset))
            return "";
    }
    return s_doc_buf + (s_doc_offset - s_doc_base);
}

int picco_reader_next_page(size_t chars_shown)
{
    if (!s_doc_buf || chars_shown == 0)
        return PICCO_PAGE_ADVANCE;
    doc_refresh();
    picco_page_turn_t turn = picco_epub_page_turn(
        s_doc_offset, chars_shown, s_doc_avail,
        !s_doc_partial, s_doc_truncated);
    if (turn == PICCO_PAGE_WAIT) {
        /* Converted end of a still-converting book: never finished,
         * never a false end. Convert urgently; UI polls and retries. */
        s_bg_wanted = true;
        bg_ensure(true);
        return turn;
    }
    if (turn == PICCO_PAGE_FINISHED) {
        /* Turned past the last page: finished. Persisted for the
         * Books Read lane; nothing is ever auto-deleted. News is
         * excluded by the path check. A partial or truncated book
         * never reaches here (WAIT / END_TRUNC above). */
        if (s_doc_path[0] && !s_doc_truncated &&
            strncmp(s_doc_path, "/sdcard/news/", 13) != 0 &&
            picco_sd_mounted()) {
            char sp[128];
            state_path_ext(s_doc_path, "bread", sp, sizeof(sp));
            bool first_finish = state_read(s_doc_path, "bread") == 0;
            if (first_finish) journal_finished(s_doc_path);
            state_write(sp, (unsigned)s_doc_avail, s_doc_path);
        }
        return turn;
    }
    if (turn == PICCO_PAGE_END_TRUNC) return turn;
    picco_reader_history_push(s_page_history, &s_page_hist_len, 64,
                              s_doc_offset);
    s_doc_offset += chars_shown;
    if (!doc_ensure_window(s_doc_offset) &&
        !picco_reader_window_contains(s_doc_base, s_doc_len,
                                      s_doc_offset)) {
        /* Window reload failed: stay on the shown page instead of
         * landing on a blank one. */
        s_doc_offset = s_page_history[--s_page_hist_len];
        return PICCO_PAGE_WAIT;
    }
    while (s_doc_offset < s_doc_base + s_doc_len &&
           (s_doc_buf[s_doc_offset - s_doc_base] == ' ' ||
            s_doc_buf[s_doc_offset - s_doc_base] == '\r'))
        s_doc_offset++;
    if (s_doc_offset >= s_doc_base + s_doc_len &&
        s_doc_offset < s_doc_avail &&
        !doc_ensure_window(s_doc_offset) &&
        !picco_reader_window_contains(s_doc_base, s_doc_len,
                                      s_doc_offset)) {
        /* Space-skip ran past the window and the reload failed:
         * stay on the shown page, don't save the blank place. */
        s_doc_offset = s_page_history[--s_page_hist_len];
        return PICCO_PAGE_WAIT;
    }
    save_offset();
    return turn;
}

void picco_reader_prev_page(size_t approx_chars)
{
    if (!s_doc_buf || s_doc_offset == 0) return;
    if (approx_chars == 0) approx_chars = 650;
    if (s_page_hist_len > 0) {
        /* Peek, pop only on success: a failed reload used to lose
         * the history entry and stay put with no way back. */
        size_t target = s_page_history[s_page_hist_len - 1];
        if (doc_ensure_window(target) ||
            picco_reader_window_contains(s_doc_base, s_doc_len, target)) {
            s_page_hist_len--;
            s_doc_offset = target;
        }
        /* Reload failed: stay put rather than blank the page. */
    } else if (s_doc_windowed &&
               !picco_reader_window_contains(s_doc_base, s_doc_len,
                                             s_doc_offset) &&
               !doc_ensure_window(s_doc_offset)) {
        /* Offset outside the loaded window and the reload failed:
         * stay put. Snapping from here computed a local offset far
         * past (or wrapping before) the buffer and read OOB. */
        return;
    } else {
        /* Just resumed: no history, step back about a page and
         * snap to a word boundary instead of starting mid-word.
         * Reload the window first when the previous page lives
         * before it (previous chapters on demand). */
        size_t old_offset = s_doc_offset;
        if (s_doc_windowed &&
            s_doc_offset - s_doc_base < approx_chars + 4096 &&
            s_doc_base > 0) {
            size_t want = s_doc_offset > approx_chars + 4096
                              ? s_doc_offset - approx_chars - 4096 : 0;
            doc_window_load(want);
        }
        size_t local = s_doc_offset > s_doc_base
                           ? s_doc_offset - s_doc_base : 0;
        size_t t = picco_reader_prev_snap_bounded(s_doc_buf, s_doc_len,
                                                  local, approx_chars);
        if (t == 0 && s_doc_base > 0)
            s_doc_offset = s_doc_offset > approx_chars
                               ? s_doc_offset - approx_chars : 0;
        else
            s_doc_offset = s_doc_base + t;
        if (s_doc_windowed && !doc_ensure_window(s_doc_offset) &&
            !picco_reader_window_contains(s_doc_base, s_doc_len,
                                          s_doc_offset)) {
            /* Snap landed before the loaded window and the reload
             * failed (SD hiccup): stay on the shown page instead
             * of blanking it and saving the blank place. */
            s_doc_offset = old_offset;
            return;
        }
    }
    save_offset();
}

/* ─── Manga 4-level Grayscale Viewer (480x800 .raw or 8-bit/24-bit .bmp) ── */

static esp_err_t manga_open_cbz_locked(const char *cbz_path)
{
    if (!cbz_path || !cbz_path[0] || strlen(cbz_path) >= sizeof(s_manga_src))
        return ESP_ERR_INVALID_ARG;
    esp_err_t err = picco_cbz_open(cbz_path);
    if (err != ESP_OK) {
        /* No stale chapter behind a failed open: the footer/turn
         * paths must not act on the previous chapter's count. */
        s_cbz_mode = false;
        s_manga_truncated = false;
        s_manga_count = 0;
        s_manga_idx = 0;
        s_manga_src[0] = '\0';
        return err;
    }
    s_cbz_mode = true;
    s_manga_truncated = picco_cbz_truncated();
    strlcpy(s_manga_src, cbz_path, sizeof(s_manga_src));
    {   /* key normalization: trailing slash must not split .mpos */
        size_t n = strlen(s_manga_src);
        while (n > 1 && s_manga_src[n - 1] == '/')
            s_manga_src[--n] = '\0';
    }
    s_manga_count = picco_cbz_page_count();
    s_manga_idx = manga_load_pos();
    /* Save on open like a turn would: a 1-page chapter (or leaving
     * before any turn) otherwise never got .mpos/.mread, because
     * the render/set-current paths skip saving the resumed page. */
    manga_save_pos();
    journal_opened(s_manga_src);
    return ESP_OK;
}

esp_err_t picco_manga_open_cbz(const char *cbz_path)
{
    /* Wait out any in-flight prefetch decode of the old chapter
     * before replacing the chapter under it. */
    manga_lock();
    esp_err_t err = manga_open_cbz_locked(cbz_path);
    manga_unlock();
    return err;
}

static int s_manga_skipped;   /* files that looked like pages but couldn't be listed */
static bool s_manga_direct_only;   /* loose-pages unit: no subfolder scan */

static int cmp_manga_path(const void *a, const void *b)
{
    return natural_cmp(((const picco_item_t *)a)->path, ((const picco_item_t *)b)->path);
}

/* Pages in dir_path and its subfolders (a chapter split into folders still
 * reads as one book), up to PICCO_MANGA_MAX_PAGES. */
static int s_manga_worst;   /* index of latest kept page, -1 = unknown */

/* Image extensions the page decoder cannot render: a chapter mixing
 * these with JPEGs is missing pages, so its last kept page must not
 * mark it finished (Delete-all-read would take the unseen pages). */
static bool manga_image_ext(const char *name)
{
    return picco_manga_page_ext(name);
}

/* A skipped entry whose pages were never shown: an image the scan
 * could not keep, a nested .cbz/.zip archive, or a subfolder the
 * scan could not enter (path too long / stat failed — its pages
 * never listed). At a loose-pages unit's root a subfolder/archive
 * is a sibling chapter row, not unseen pages of the loose unit. */
static bool manga_skipped_unseen(const char *name, int depth, bool is_dir)
{
    return picco_manga_skipped_unseen(name, is_dir,
                                      s_manga_direct_only && depth == 0);
}

static void manga_scan(const char *dir_path, int depth)
{
    DIR *d = opendir(dir_path);
    if (!d) {
        if (depth > 0) s_manga_truncated = true;   /* unreadable subfolder: pages missing */
        return;
    }
    struct dirent *ent;
    /* Scan the whole folder even past the cap: stopping at 1024 kept
     * an arbitrary readdir slice, so a big volume could lose its
     * first pages. Full: evict the latest page for an earlier one. */
    while ((ent = readdir(d)) != NULL) {
        const char *nm = ent->d_name;
        if (nm[0] == '.') continue;
        if (strlen(dir_path) + 1 + strlen(nm) >= sizeof(s_manga_pages[0].path)) {
            s_manga_skipped++;   /* path too long to hold whole (a long
                                  * page NAME alone still opens: it only
                                  * truncates in the footer) */
            if (manga_skipped_unseen(nm, depth, ent->d_type == DT_DIR))
                s_manga_truncated = true;   /* a real page/subfolder is missing */
            continue;
        }
        char path[192];
        strlcpy(path, dir_path, sizeof(path));
        strlcat(path, "/", sizeof(path));
        strlcat(path, nm, sizeof(path));
        struct stat st;
        if (stat(path, &st) != 0) {
            s_manga_skipped++;
            if (manga_skipped_unseen(nm, depth, ent->d_type == DT_DIR))
                s_manga_truncated = true;
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            /* Loose-pages unit: subfolders are other chapters,
             * not split parts of this one -- skip, not truncated. */
            if (s_manga_direct_only && depth == 0) continue;
            if (depth < 5) manga_scan(path, depth + 1);   /* pages nested a few folders down still read */
            else s_manga_truncated = true;   /* pages below the scan depth are unseen */
            continue;
        }
        /* Every page-image ext is a page (Harry 2026-12-23: an
         * all-webp/gif chapter scanned to 0, open failed, and the
         * fallback browsed into an empty list). An undecodable
         * page placeholders with its filename and marks the
         * chapter truncated; the chapter still opens. */
        bool page = manga_image_ext(nm);
        if (!page) {
            s_manga_skipped++;
            if (manga_skipped_unseen(nm, depth, false)) s_manga_truncated = true;
            continue;
        }
        /* A page the decoder can never show (0-byte sync stub,
         * over-cap JPEG, sub-header BMP/PNG/raw) is an unseen page,
         * but only if it survives same-stem dedupe: a stale stub
         * beside its converted copy is dropped there and must not
         * keep the chapter truncated. Checked post-dedupe in
         * manga_open_dir_locked, mirroring the CBZ path. */
        picco_item_t cand;
        memset(&cand, 0, sizeof(cand));
        strlcpy(cand.name, nm, sizeof(cand.name));
        strlcpy(cand.path, path, sizeof(cand.path));
        cand.size = st.st_size < 0 ? 0 : (size_t)st.st_size;
        cand.mtime = (uint32_t)st.st_mtime;
        if (s_manga_count < s_manga_cap) {
            s_manga_pages[s_manga_count++] = cand;
            s_manga_worst = -1;
        } else {
            if (s_manga_worst < 0) {
                s_manga_worst = 0;
                for (int i = 1; i < s_manga_count; i++)
                    if (natural_cmp(s_manga_pages[i].path,
                                    s_manga_pages[s_manga_worst].path) > 0)
                        s_manga_worst = i;
            }
            if (natural_cmp(cand.path, s_manga_pages[s_manga_worst].path) < 0) {
                s_manga_pages[s_manga_worst] = cand;
                s_manga_worst = -1;
                s_manga_truncated = true;   /* evicted page is past cap */
            } else {
                s_manga_skipped++;
                s_manga_truncated = true;   /* past the 1024 cap */
            }
        }
    }
    closedir(d);
}

/* Sniff one duplicate candidate's header: JPEG/PNG via the shared
 * decodable check (baseline 8-bit 1/3-component, valid PNG IHDR),
 * BMP/raw via their renderable predicate. Header buffer is the
 * caller's, reused across candidates. */
static bool manga_page_sniff_decodable(const picco_item_t *it,
                                       uint8_t *head, size_t head_cap)
{
    /* Path, not name: name[96] truncates a long scanlation page
     * name and loses its extension, so predicates must read the
     * full path (ext_folded takes the basename). */
    char ext[6];
    if (picco_ext_folded(it->path, ext, sizeof(ext)) &&
        (!strcmp(ext, ".bmp") || !strcmp(ext, ".raw")))
        return picco_folder_page_renderable(it->path, it->size);
    FILE *f = fopen(it->path, "rb");
    if (!f) return false;
    size_t n = fread(head, 1, head_cap, f);
    fclose(f);
    /* GIF pages render via the Comics decoder: a GIF duplicate
     * beats a progressive-JPEG twin instead of placeholdering. */
    if (n >= 13 && !memcmp(head, "GIF8", 4) &&
        (head[4] == '7' || head[4] == '9') && head[5] == 'a')
        return it->size >= 14 &&
               it->size <= PICCO_MANGA_GIF_MAX_BYTES;
    /* BMP bytes under a JPEG/PNG name render by magic at page
     * time; count them decodable here too. */
    return picco_manga_bytes_decodable(head, n);
}

/* One page, two files: sync conversion renames a progressive
 * chapter-opening 01.jpg to 01.png, but manga is never
 * mirror-deleted, so the stale undecodable original stays beside
 * the converted copy and Harry hit both placeholders back to back
 * (pg 89 01.jpg, pg 90 01.png, 2026-12-20) while later baseline
 * pages worked. After sorting, same-stem neighbours are one page:
 * keep the first decodable copy, drop the rest. No decodable copy
 * keeps the first (one placeholder, chapter truncated: unseen). */
static void manga_dedupe_same_stem(void)
{
    if (s_manga_count < 2) return;
    uint8_t *head = NULL;   /* allocated only if a duplicate exists */
    int out = 0;
    for (int i = 0; i < s_manga_count; ) {
        int j = i + 1;
        while (j < s_manga_count &&
               picco_manga_same_stem(s_manga_pages[i].path,
                                     s_manga_pages[j].path))
            j++;
        if (j == i + 1) {
            s_manga_pages[out++] = s_manga_pages[i];
            i = j;
            continue;
        }
        if (!head)
            head = (uint8_t *)heap_caps_malloc(256 * 1024, MALLOC_CAP_SPIRAM);
        int keep = i;
        bool keep_ok = false;
        for (int k = i; k < j && head; k++) {
            if (manga_page_sniff_decodable(&s_manga_pages[k], head,
                                           256 * 1024)) {
                keep = k;
                keep_ok = true;
                break;
            }
        }
        ESP_LOGI(TAG, "manga duplicate page %s: keeping %s (%s)",
                 s_manga_pages[i].name, s_manga_pages[keep].name,
                 keep_ok ? "decodable" : "none decodable");
        if (!keep_ok) s_manga_truncated = true;
        s_manga_pages[out++] = s_manga_pages[keep];
        i = j;
    }
    free(head);
    s_manga_count = out;
}

static void manga_kept_page(void *ctx, int i,
                            const char **name, uint64_t *size)
{
    (void)ctx;
    *name = s_manga_pages[i].path;   /* full path: name[96] may
                                      * truncate away the extension */
    *size = (uint64_t)s_manga_pages[i].size;
}

static esp_err_t manga_open_dir_locked(const char *dir_path)
{
    if (!dir_path || !dir_path[0] || strlen(dir_path) >= sizeof(s_manga_src))
        return ESP_ERR_INVALID_ARG;
    if (s_cbz_mode) {
        picco_cbz_close();
        s_cbz_mode = false;
    }
    strlcpy(s_manga_src, dir_path, sizeof(s_manga_src));
    {   /* key normalization: trailing slash must not split .mpos */
        size_t n = strlen(s_manga_src);
        while (n > 1 && s_manga_src[n - 1] == '/')
            s_manga_src[--n] = '\0';
    }
    if (!s_manga_pages) {
        /* PSRAM pressure must not fail the chapter outright (the
         * fallback then browsed into an empty list): a smaller
         * page table still opens, truncated past its cap. */
        for (int cap = PICCO_MANGA_MAX_PAGES; cap >= 128 && !s_manga_pages;
             cap /= 2) {
            s_manga_pages = (picco_item_t *)heap_caps_malloc(
                sizeof(picco_item_t) * (size_t)cap,
                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (s_manga_pages) s_manga_cap = cap;
        }
    } else if (s_manga_cap < PICCO_MANGA_MAX_PAGES) {
        /* Retry growth on every folder open (under manga_lock via
         * the locked caller): a pressured first open at 128 slots
         * capped every later chapter until reboot. Keep the old
         * table when the bigger allocation fails. Retained peak
         * already budgets the full 1024-slot table. */
        int target = picco_manga_cap_grow_target(s_manga_cap,
                                                 PICCO_MANGA_MAX_PAGES);
        picco_item_t *bigger = (picco_item_t *)heap_caps_malloc(
            sizeof(picco_item_t) * (size_t)target,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (bigger) {
            free(s_manga_pages);
            s_manga_pages = bigger;
            s_manga_cap = target;
            ESP_LOGI(TAG, "manga page table grew to %d slots", target);
        }
    }
    if (!s_manga_pages) {
        s_manga_count = 0;
        s_manga_idx = 0;
        s_manga_src[0] = '\0';
        return ESP_ERR_NO_MEM;
    }
    /* Scan the whole folder, keeping pages only. (Listing through
     * picco_reader_list capped the folder at PICCO_LIST_MAX entries of any
     * kind, so a chapter of WebP pages with one JPEG showed a single page.) */
    s_manga_count = 0;
    s_manga_skipped = 0;
    s_manga_worst = -1;
    s_manga_truncated = false;
    /* Loose-pages unit ("/." marker): scan the folder itself
     * direct-only; s_manga_src keeps the marker so resume/read
     * state is the loose unit's own, not the series'. */
    s_manga_direct_only = manga_loose_marker(s_manga_src);
    char scan_dir[192];
    strlcpy(scan_dir, s_manga_src, sizeof(scan_dir));
    if (s_manga_direct_only) scan_dir[strlen(scan_dir) - 2] = '\0';
    manga_scan(scan_dir, 0);
    s_manga_direct_only = false;
    if (s_manga_count == 0) {
        /* Empty/unreadable chapter: clear, don't leave the previous
         * chapter's count/idx behind the failure. */
        ESP_LOGW(TAG, "manga folder %s: no pages (%d skipped)", dir_path, s_manga_skipped);
        s_manga_idx = 0;
        s_manga_src[0] = '\0';
        return ESP_ERR_NOT_FOUND;
    }
    qsort(s_manga_pages, (size_t)s_manga_count, sizeof(picco_item_t), cmp_manga_path);
    manga_dedupe_same_stem();
    /* Kept page the decoder can never show = unseen page: the
     * chapter must not mark itself finished over it. Post-dedupe,
     * so a dropped stale duplicate does not count. */
    if (picco_manga_kept_unseen(NULL, s_manga_count, manga_kept_page))
        s_manga_truncated = true;
    {
        char mp[224];
        snprintf(mp, sizeof(mp), "%s/.picco-incomplete", dir_path);
        struct stat mst;
        if (stat(mp, &mst) == 0) s_manga_truncated = true;
    }
    s_manga_idx = manga_load_pos();
    manga_save_pos();   /* see manga_open_cbz_locked */
    journal_opened(s_manga_src);
    ESP_LOGI(TAG, "manga folder %s: %d pages (%d skipped)", dir_path, s_manga_count, s_manga_skipped);
    return ESP_OK;
}

esp_err_t picco_manga_open_dir(const char *dir_path)
{
    manga_lock();   /* see picco_manga_open_cbz */
    esp_err_t err = manga_open_dir_locked(dir_path);
    manga_unlock();
    return err;
}

int picco_manga_page_count(void) { return s_manga_count; }
bool picco_manga_truncated(void) { return s_manga_truncated; }
int picco_manga_current_page(void) { return s_manga_idx; }
void picco_manga_set_current(int page_idx)
{
    manga_lock();
    if (page_idx >= 0 && page_idx < s_manga_count && page_idx != s_manga_idx) {
        s_manga_idx = page_idx;
        manga_save_pos();
    }
    manga_unlock();
}
/* The Hub showed this page from its prefetch cache (no render
 * call): that is a seen page, so a cached last page can finish
 * the chapter. Saves itself when the page is already current
 * (seek/open landed there and set_current no-opped). */
void picco_manga_note_seen(int page_idx)
{
    manga_lock();
    if (page_idx >= 0 && page_idx < s_manga_count) {
        s_manga_seen_idx = page_idx;
        if (page_idx == s_manga_idx) manga_save_pos();
    }
    manga_unlock();
}
/* Async-open worker: suppress every manga persist (save_pos,
 * journal opened) until the job lands; finish_async_open then
 * applies seen/save/opened for the landed chapter only. */
void picco_manga_set_save_suppressed(bool suppressed)
{
    s_manga_save_suppressed = suppressed;
}
/* Landing apply for a placeholder page: persist current place
 * without marking it seen (no finish). */
void picco_manga_save_current(void)
{
    manga_lock();
    manga_save_pos();
    manga_unlock();
}
/* Landing apply: journal the open for Recent ordering. */
void picco_manga_note_opened(void)
{
    if (s_manga_src[0]) journal_opened(s_manga_src);
}
const char *picco_manga_page_name(void)
{
    if (s_cbz_mode) return picco_cbz_page_name(s_manga_idx);
    return (s_manga_pages && s_manga_idx >= 0 && s_manga_idx < s_manga_count) ? s_manga_pages[s_manga_idx].name : "";
}

/* Page idx as 480x800 gray (white where the page doesn't reach). */
static esp_err_t manga_page_gray_sized(int page_idx, uint8_t *gray, int W, int H);
static esp_err_t manga_page_gray(int page_idx, uint8_t *gray) { return manga_page_gray_sized(page_idx, gray, 480, 800); }

/* GIF manga page (older scanlations): first frame via the Comics
 * LZW decoder. Its box-average scratch is W*H sums+counts, so decode
 * at fit size (480x800) and nearest-upscale for zoom instead of
 * asking PSRAM for ~9 MB of scratch at 960x1600. */
static esp_err_t manga_gif_gray(const uint8_t *img, size_t len,
                                uint8_t *gray, int W, int H)
{
    int dw = picco_manga_gif_dw(len, W);
    if (dw <= 0) return ESP_ERR_NOT_SUPPORTED;
    int dh = dw * 800 / 480;
    if (dh > H) dh = H;
    if (dh < 1) dh = 1;
    uint8_t *tmp = gray;
    if (dw != W || dh != H) {
        tmp = (uint8_t *)heap_caps_malloc((size_t)dw * dh, MALLOC_CAP_SPIRAM);
        if (!tmp) return ESP_ERR_NO_MEM;
    }
    uint32_t *sums = (uint32_t *)heap_caps_malloc(
        (size_t)dw * dh * sizeof(uint32_t), MALLOC_CAP_SPIRAM);
    uint16_t *counts = (uint16_t *)heap_caps_malloc(
        (size_t)dw * dh * sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    uint8_t *lzw = (uint8_t *)heap_caps_malloc(
        PICCO_COMICS_GIF_LZW_BYTES, MALLOC_CAP_SPIRAM);
    esp_err_t err = ESP_ERR_NO_MEM;
    if (sums && counts && lzw)
        err = picco_comics_gif_gray(img, len, tmp, dw, dh, sums, counts,
                                    lzw)
                  ? ESP_OK : ESP_FAIL;
    free(sums);
    free(counts);
    free(lzw);
    if (err == ESP_OK && tmp != gray) {
        for (int y = 0; y < H; ++y) {
            const uint8_t *src = tmp + (size_t)(y * dh / H) * dw;
            uint8_t *dst = gray + (size_t)y * W;
            for (int x = 0; x < W; ++x) dst[x] = src[x * dw / W];
        }
    }
    if (tmp != gray) free(tmp);
    return err;
}

/* Page idx as W x H gray: 480 x 800, or 960 x 1600 zoomed (JPEG and PNG pages;
 * a BMP or raw page is drawn at 480 x 800 in the corner). */
static esp_err_t manga_page_gray_sized(int page_idx, uint8_t *gray, int W, int H)
{
    memset(gray, 0xFF, (size_t)W * H);
    if (s_cbz_mode) {
        /* Unsupported CBZ pages (WebP entries) must fail like
         * folder pages do, so the placeholder names the file and
         * Next skips it -- a blank "success" looked like a lost page.
         * GIF entries (or GIF bytes under another name) render via
         * the Comics decoder, BMP entries (or BMP bytes under
         * another name) via the in-memory BMP decoder, instead of
         * placeholdering like loose pages never did. JPEG/PNG bytes
         * under a WebP/GIF/BMP name likewise: the ext gate in
         * picco_cbz_render_page_sized refused them sight unseen
         * (NOT_SUPPORTED), while loose pages decode by magic. */
        esp_err_t cerr = picco_cbz_render_page_sized(page_idx, gray, W, H);
        if (cerr == ESP_OK || cerr == ESP_ERR_NO_MEM) return cerr;
        size_t glen = 0;
        uint8_t *gimg = picco_cbz_extract_page(page_idx, &glen);
        if (!gimg) return cerr;
        esp_err_t gerr = cerr;
        if (cerr == ESP_ERR_NOT_SUPPORTED &&
            picco_fmt_image_decodable(gimg, glen))
            gerr = picco_fmt_image_sized(gimg, glen, gray, W, H);
        else if (glen >= 13 && glen <= PICCO_MANGA_GIF_MAX_BYTES &&
            !memcmp(gimg, "GIF8", 4))
            gerr = manga_gif_gray(gimg, glen, gray, W, H);
        else if (glen >= 54 && !memcmp(gimg, "BM", 2) &&
                 picco_bmp_decode_gray_mem(gimg, glen, gray, W, H))
            gerr = ESP_OK;
        free(gimg);
        return gerr;
    }
    FILE *f = fopen(s_manga_pages[page_idx].path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    uint8_t hdr[54] = {0};
    size_t got = fread(hdr, 1, sizeof(hdr), f);
    esp_err_t err = ESP_OK;
    if (got >= 8 && hdr[0] == 0x89 && hdr[1] == 'P') {
        /* PNG streamed from SD: big pages OOMed as a whole-file
         * copy beside the decode buffers (Harry: 19.png). */
        fclose(f);
        err = picco_fmt_png_file_sized(s_manga_pages[page_idx].path,
                                       gray, W, H);
        if (err != ESP_OK)
            ESP_LOGW(TAG, "page %s: PNG didn't decode (%s)",
                     s_manga_pages[page_idx].name,
                     esp_err_to_name(err));
        return err;
    }
    if (got >= 3 && hdr[0] == 0xFF && hdr[1] == 0xD8) {
        /* JPEG: decode and fit the page. */
        long sz = (fseek(f, 0, SEEK_END) == 0) ? ftell(f) : -1;
        if (sz > 2 * 1024 * 1024)
            ESP_LOGW(TAG, "page %s: JPEG %ld bytes over cap",
                     s_manga_pages[page_idx].name, sz);
        uint8_t *img = (sz > 0 && sz <= 2 * 1024 * 1024) ? (uint8_t *)heap_caps_malloc((size_t)sz, MALLOC_CAP_SPIRAM) : NULL;
        err = (esp_err_t)picco_manga_jpeg_load_err(sz, img != NULL);
        if (img) {
            if (fseek(f, 0, SEEK_SET) != 0) err = ESP_FAIL;
            else
            err = fread(img, 1, (size_t)sz, f) == (size_t)sz ? picco_fmt_image_sized(img, (size_t)sz, gray, W, H) : ESP_FAIL;
            free(img);
        }
        if (err != ESP_OK)
            ESP_LOGW(TAG, "page %s: picture didn't decode (%s)", s_manga_pages[page_idx].name, esp_err_to_name(err));
    } else if (got >= 6 && !memcmp(hdr, "GIF8", 4)) {
        /* GIF page: whole file (feasible cap) into the Comics decoder. */
        long sz = (fseek(f, 0, SEEK_END) == 0) ? ftell(f) : -1;
        if (sz <= 0 || sz > (long)PICCO_MANGA_GIF_MAX_BYTES) {
            err = ESP_ERR_NOT_SUPPORTED;
        } else {
            uint8_t *img = (uint8_t *)heap_caps_malloc((size_t)sz,
                                                       MALLOC_CAP_SPIRAM);
            if (!img) err = ESP_ERR_NO_MEM;
            else {
                err = (fseek(f, 0, SEEK_SET) == 0 &&
                       fread(img, 1, (size_t)sz, f) == (size_t)sz)
                          ? manga_gif_gray(img, (size_t)sz, gray, W, H)
                          : ESP_FAIL;
                free(img);
            }
        }
        if (err != ESP_OK)
            ESP_LOGW(TAG, "page %s: GIF didn't decode (%s)",
                     s_manga_pages[page_idx].name, esp_err_to_name(err));
    } else if (got == 54 && hdr[0] == 'B' && hdr[1] == 'M') {
        /* Uncompressed BMP (1/4/8-bit palette, 24-bit RGB, 32-bit BGRA), fitted
         * whole into W x H like JPEG/PNG pages: the old code drew
         * 1:1 in the top-left corner, cropping big pages and
         * shrinking small ones into a corner. */
        uint32_t data_off = (uint32_t)hdr[10] | ((uint32_t)hdr[11] << 8) | ((uint32_t)hdr[12] << 16) | ((uint32_t)hdr[13] << 24);
        uint32_t dib_size = (uint32_t)hdr[14] | ((uint32_t)hdr[15] << 8) | ((uint32_t)hdr[16] << 16) | ((uint32_t)hdr[17] << 24);
        int32_t w = (int32_t)((uint32_t)hdr[18] | ((uint32_t)hdr[19] << 8) | ((uint32_t)hdr[20] << 16) | ((uint32_t)hdr[21] << 24));
        int32_t h = (int32_t)((uint32_t)hdr[22] | ((uint32_t)hdr[23] << 8) | ((uint32_t)hdr[24] << 16) | ((uint32_t)hdr[25] << 24));
        uint16_t planes = (uint16_t)hdr[26] | ((uint16_t)hdr[27] << 8);
        uint16_t bpp = (uint16_t)hdr[28] | ((uint16_t)hdr[29] << 8);
        uint32_t compression = (uint32_t)hdr[30] | ((uint32_t)hdr[31] << 8) | ((uint32_t)hdr[32] << 16) | ((uint32_t)hdr[33] << 24);
        bool top_down = (h < 0);
        /* h == INT32_MIN would overflow -h; validate dims/bpp and
         * the pixel offset against the real file size before any
         * stride/fseek math on header-controlled values (a crafted
         * data_off near 4 GB overflowed 32-bit long). Compressed
         * (RLE) BMPs used to render as garbage "successfully". */
        int ah = (h == INT32_MIN) ? 0 : (top_down ? -h : h);
        long bmp_sz = (fseek(f, 0, SEEK_END) == 0) ? ftell(f) : -1;
        bool bmp_ok = picco_bmp_header_ok(w, h, bpp, planes, compression,
                                          dib_size, data_off, bmp_sz);
        /* Direct-colour masks: 16bpp RGB555 default, BI_BITFIELDS
         * masks read past the 54-byte header (54..65). */
        uint32_t bmp_rm = 0, bmp_gm = 0, bmp_bm = 0;
        bool bmp_masked = bpp == 16 || compression == 3;
        if (bmp_ok && bmp_masked) {
            uint8_t mask_bytes[12] = {0};
            if (compression == 3 &&
                (fseek(f, 54, SEEK_SET) != 0 ||
                 fread(mask_bytes, 1, 12, f) != 12))
                bmp_ok = false;
            else if (!picco_bmp_masks(bpp, compression,
                                      compression == 3 ? mask_bytes : NULL,
                                      &bmp_rm, &bmp_gm, &bmp_bm))
                bmp_ok = false;
        }
        int stride = bmp_ok ? (int)picco_bmp_stride(w, bpp) : 0;
        /* Row can be 24 KB: PSRAM, not scarce internal RAM. */
        uint8_t *row = bmp_ok ? (uint8_t *)heap_caps_malloc((size_t)stride, MALLOC_CAP_SPIRAM) : NULL;
        if (!bmp_ok) err = ESP_ERR_NOT_SUPPORTED;   /* blank page must not read as success */
        else if (!row) err = ESP_ERR_NO_MEM;
        /* Palette pages (1/4/8-bit) index a palette, not gray
         * levels: a colour palette rendered as raw indexes is
         * inverted/nonsense, and a short colors_used palette
         * (legal, optimizers emit it) used to fall back to raw
         * indexes = near-black page. Read the entries actually
         * present; missing entries default to scaled index gray. */
        uint8_t pal_gray[256];
        uint32_t colors_used = (uint32_t)hdr[46] | ((uint32_t)hdr[47] << 8) |
                               ((uint32_t)hdr[48] << 16) | ((uint32_t)hdr[49] << 24);
        int pal_entries = row ? picco_bmp_palette_entries(bpp, colors_used,
                                                          dib_size, data_off)
                              : 0;
        for (int i = 0; i < 256; ++i)
            pal_gray[i] = (uint8_t)(bpp <= 8 && bpp > 0
                                        ? i * 255 / ((1 << bpp) - 1)
                                        : i);
        if (pal_entries > 0 &&
            fseek(f, (long)(14 + dib_size), SEEK_SET) == 0) {
            for (int i = 0; i < pal_entries; ++i) {
                uint8_t bgra[4];
                if (fread(bgra, 1, 4, f) != 4) break;
                pal_gray[i] = (uint8_t)((bgra[2] * 77 + bgra[1] * 150 +
                                         bgra[0] * 29) >> 8);
            }
        }
        int rows = 0;
        if (row) {
            int dw, dh, ox, oy;
            picco_bmp_fit_dims(w, ah, W, H, &dw, &dh, &ox, &oy);
            int last_sy = -1, failed_sy = -1;
            for (int dy = 0; dy < dh; ++dy) {
                int sy = (int)((int64_t)dy * ah / dh);
                if (sy >= ah) sy = ah - 1;
                if (sy == failed_sy) continue;   /* missing row: white */
                if (sy != last_sy) {
                    int file_y = top_down ? sy : (ah - 1 - sy);
                    /* Truncated bottom-up BMPs lose their TOP rows
                     * first: skip missing rows instead of breaking,
                     * so the present rows still render (same rule
                     * as the in-memory CBZ decoder). */
                    if (fseek(f, (long)data_off + (long)file_y * stride,
                              SEEK_SET) != 0 ||
                        fread(row, 1, (size_t)stride, f) != (size_t)stride) {
                        failed_sy = sy;
                        continue;
                    }
                    rows++;
                    last_sy = sy;
                }
                uint8_t *dst = gray + (size_t)(oy + dy) * W + ox;
                for (int dx = 0; dx < dw; ++dx) {
                    int sx = (int)((int64_t)dx * w / dw);
                    if (sx >= w) sx = w - 1;
                    if (bpp <= 8) {
                        dst[dx] = pal_gray[picco_bmp_row_index(row, bpp, sx)];
                    } else if (bmp_masked) {
                        const uint8_t *px = row + sx * (bpp / 8);
                        uint32_t v = (uint32_t)px[0] |
                                     ((uint32_t)px[1] << 8);
                        if (bpp == 32)
                            v |= ((uint32_t)px[2] << 16) |
                                 ((uint32_t)px[3] << 24);
                        dst[dx] = picco_bmp_mask_gray(v, bmp_rm, bmp_gm,
                                                      bmp_bm);
                    } else {   /* 24bpp BGR / 32bpp BGRA (alpha ignored) */
                        int pb = bpp / 8;
                        uint8_t b = row[sx * pb], g = row[sx * pb + 1],
                                r = row[sx * pb + 2];
                        dst[dx] = (uint8_t)((r * 77 + g * 150 + b * 29) >> 8);
                    }
                }
            }
        }
        if (row && rows == 0) err = ESP_FAIL;   /* header ok, no pixel data */
        free(row);
    } else {
        /* Raw 480x800 8-bit grayscale -- only for .raw: anything else
         * here is a truncated/unsupported image, and an empty .raw
         * must not read as a blank-page success. */
        char ext[6];
        if (!picco_ext_folded(s_manga_pages[page_idx].path, ext,
                              sizeof(ext)) ||
            strcmp(ext, ".raw") != 0) {
            err = ESP_ERR_NOT_SUPPORTED;
        } else {
            /* Fit 480x800 into W x H (zoom renders 960x1600; the
             * old 1:1 copy left the zoom crop half blank). */
            int dw, dh, ox, oy;
            picco_bmp_fit_dims(480, 800, W, H, &dw, &dh, &ox, &oy);
            uint8_t *row = (uint8_t *)heap_caps_malloc(480, MALLOC_CAP_SPIRAM);
            if (!row) {
                err = ESP_ERR_NO_MEM;
            } else {
                int rows = 0, last_sy = -1;
                for (int dy = 0; dy < dh; ++dy) {
                    int sy = (int)((int64_t)dy * 800 / dh);
                    if (sy >= 800) sy = 799;
                    if (sy != last_sy) {
                        if (fseek(f, (long)sy * 480, SEEK_SET) != 0 ||
                            fread(row, 1, 480, f) != 480)
                            break;
                        rows++;
                        last_sy = sy;
                    }
                    uint8_t *dst = gray + (size_t)(oy + dy) * W + ox;
                    for (int dx = 0; dx < dw; ++dx) {
                        int sx = (int)((int64_t)dx * 480 / dw);
                        dst[dx] = row[sx >= 480 ? 479 : sx];
                    }
                }
                if (rows == 0) err = ESP_FAIL;
                free(row);
            }
        }
    }
    fclose(f);
    return err;
}


/* Page idx dithered (Floyd-Steinberg) into a 480x800 BW1 bitmap: rows of 60 bytes,
 * MSB first, set bit = ink. Drawn by the Hub like any other part of its screen. */

static esp_err_t manga_render_locked(int page_idx, uint8_t *bw1, int quarter,
                                     bool make_current);
static esp_err_t manga_render_locked_xy(int page_idx, uint8_t *bw1, int cx,
                                        int cy, bool make_current);

/* Zoom centred on a point: cx/cy permille of the page (0..1000),
 * 2x render cropped around it, clamped to the page. -1 = fit. */
esp_err_t picco_manga_render_bw1_zoom_xy(int page_idx, uint8_t *bw1, int cx, int cy)
{
    manga_lock();
    int prev = s_manga_idx;
    esp_err_t err = manga_render_locked_xy(page_idx, bw1, cx, cy, true);
    if (err == ESP_OK) s_manga_seen_idx = page_idx;
    /* Save even when decode fails: the placeholder IS the current
     * page (footer/Next agree), and resume should land on it, not
     * silently rewind to the page before. A seen last page saves
     * even when prev == page_idx (open/seek saved before render,
     * when finishing was not yet allowed). */
    if (err != ESP_ERR_INVALID_ARG &&
        (prev != page_idx ||
         (err == ESP_OK && page_idx >= s_manga_count - 1)))
        manga_save_pos();
    manga_unlock();
    return err;
}

esp_err_t picco_manga_render_bw1_zoom(int page_idx, uint8_t *bw1, int quarter)
{
    manga_lock();
    int prev = s_manga_idx;
    esp_err_t err = manga_render_locked(page_idx, bw1, quarter, true);
    if (err == ESP_OK) s_manga_seen_idx = page_idx;
    /* The cache-hit path saves the page via picco_manga_set_current;
     * this cache-miss/zoom path must too, or a sleep/crash resumes
     * the old page. Prefetch renders with make_current=false and
     * never saves or moves the index. A seen last page saves even
     * when prev == page_idx (open/seek saved before render, when
     * finishing was not yet allowed). */
    if (err != ESP_ERR_INVALID_ARG &&
        (prev != page_idx ||
         (err == ESP_OK && page_idx >= s_manga_count - 1)))
        manga_save_pos();
    manga_unlock();
    return err;
}

/* Render a page without making it current (the Hub's next/prev
 * prefetch). The old save/restore of s_manga_idx around this could
 * rewind a real page turn that landed while prefetch decoded. */
esp_err_t picco_manga_prefetch_bw1(int page_idx, uint8_t *bw1)
{
    manga_lock();
    esp_err_t err = manga_render_locked(page_idx, bw1, -1, false);
    manga_unlock();
    return err;
}

static esp_err_t manga_render_locked(int page_idx, uint8_t *bw1, int quarter,
                                     bool make_current)
{
    if (quarter < 0 || quarter >= 4)
        return manga_render_locked_xy(page_idx, bw1, -1, -1, make_current);
    int cx = (quarter == 0 || quarter == 2) ? 750 : 250;
    int cy = quarter >= 2 ? 750 : 250;
    return manga_render_locked_xy(page_idx, bw1, cx, cy, make_current);
}

static esp_err_t manga_render_locked_xy(int page_idx, uint8_t *bw1, int cx,
                                        int cy, bool make_current)
{
    if (page_idx < 0 || page_idx >= s_manga_count || !bw1) return ESP_ERR_INVALID_ARG;
    if (make_current) s_manga_idx = page_idx;
    if (cx < 0 && !s_cbz_mode && s_manga_pages) {
        /* Fit render of a folder JPEG: strip-decode straight to
         * bw1 (tens of KB) instead of gray 384K + whole file +
         * decode buffer. At manga-open PSRAM free can be ~135K
         * and every page died ESP_ERR_NO_MEM (Harry 2026-12-23,
         * Gantz E). Landscape/EXIF/progressive refuse and fall
         * through to the gray path below. */
        const char *path = s_manga_pages[page_idx].path;
        const char *dot = strrchr(path, '.');
        bool png_first = dot && strcasecmp(dot, ".png") == 0;
        /* PNG pages strip-decode the same way: gray-path OOM
         * placeholdered 04.png and crash-looped on 06.png
         * (Harry 2026-12-23). Interlaced/landscape refuse
         * to the checked gray path below.
         * Manga packs misname pages (PNG-in-.jpg, JPEG-in-.png,
         * either under .webp/.gif): both strip entries refuse
         * wrong-format content with NOT_SUPPORTED before touching
         * bw1, so on refusal try the other decoder before the
         * 384K gray path that OOMs at manga-open headroom. */
        esp_err_t serr = png_first ? picco_fmt_png_file_bw1(path, bw1)
                                   : picco_fmt_jpeg_file_bw1(path, bw1);
        if (serr == ESP_ERR_NOT_SUPPORTED)
            serr = png_first ? picco_fmt_jpeg_file_bw1(path, bw1)
                             : picco_fmt_png_file_bw1(path, bw1);
        if (serr != ESP_ERR_NOT_SUPPORTED) {
            /* Fit render failed: page unseen, chapter must not
             * finish over its placeholder (picco_manga_render_unseen). */
            if (picco_manga_render_unseen((int)serr))
                s_manga_truncated = true;
            return serr;
        }
    }
    uint8_t *gray = (uint8_t *)heap_caps_malloc(480 * 800, MALLOC_CAP_SPIRAM);
    int16_t *e0 = (int16_t *)heap_caps_calloc(482, sizeof(int16_t), MALLOC_CAP_SPIRAM);
    int16_t *e1 = (int16_t *)heap_caps_calloc(482, sizeof(int16_t), MALLOC_CAP_SPIRAM);
    esp_err_t err = (gray && e0 && e1) ? ESP_OK : ESP_ERR_NO_MEM;
    if (err == ESP_OK && cx >= 0 && cy >= 0 &&
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < 2200000) {
        /* Zoom needs ~1.5 MB big buffer + decode; under memory
         * pressure (sync/dash) fall back to fit instead of OOM
         * crashing into a safe-mode loop (Harry). */
        ESP_LOGW(TAG, "zoom: low PSRAM (%uK), showing fit page",
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
        cx = cy = -1;
    }
    if (cx > 1000) cx = 1000;
    if (cy > 1000) cy = 1000;
    if (err == ESP_OK && cx >= 0 && cy >= 0) {
        /* Zoomed 2x, cropped centred on (cx,cy) permille, clamped. */
        uint8_t *big = (uint8_t *)heap_caps_malloc(960 * 1600, MALLOC_CAP_SPIRAM);
        err = big ? manga_page_gray_sized(page_idx, big, 960, 1600)
                  : manga_page_gray(page_idx, gray);   /* OOM: fit, never crash */
        if (err == ESP_OK && big) {   /* fit fallback already in gray */
            int ox = cx * 960 / 1000 - 240, oy = cy * 1600 / 1000 - 400;
            if (ox < 0) ox = 0;
            if (ox > 480) ox = 480;
            if (oy < 0) oy = 0;
            if (oy > 800) oy = 800;
            for (int y = 0; y < 800; ++y) memcpy(gray + y * 480, big + (size_t)(oy + y) * 960 + ox, 480);
        }
        free(big);
    } else if (err == ESP_OK) {
        err = manga_page_gray(page_idx, gray);
    }
    if (err == ESP_OK) {
        memset(bw1, 0, 60 * 800);
        for (int y = 0; y < 800; ++y) {   /* e0: this row's carried error, e1: the next row's (offset by 1) */
            memset(e1, 0, 482 * sizeof(int16_t));
            for (int x = 0; x < 480; ++x) {
                int v = gray[y * 480 + x] + e0[x + 1];
                int out = v < 128 ? 0 : 255;
                if (!out) bw1[y * 60 + (x >> 3)] |= (uint8_t)(0x80 >> (x & 7));
                int q = v - out;
                e0[x + 2] += (int16_t)(q * 7 / 16);
                e1[x] += (int16_t)(q * 3 / 16);
                e1[x + 1] += (int16_t)(q * 5 / 16);
                e1[x + 2] += (int16_t)(q / 16);
            }
            int16_t *t = e0; e0 = e1; e1 = t;
        }
    }
    free(gray);
    free(e0);
    free(e1);
    /* Fit render failed: page unseen (a lone progressive JPEG
     * placeholders here; open-time name+size checks called it
     * renderable), so the chapter must not mark itself finished
     * over it. Zoom-only failure proves nothing -- the fit retry
     * may show the page -- so only fit renders mark. */
    if (cx < 0 && picco_manga_render_unseen((int)err))
        s_manga_truncated = true;
    return err;
}
