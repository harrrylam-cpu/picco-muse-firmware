/*
 * BOOX Picco — Local News, Books, and Manga Reader Engine (microSD).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "picco_epub_prog.h"   /* picco_page_turn_t */

#ifdef __cplusplus
extern "C" {
#endif

/* 384: Harry synced 700+ items and saw 6/4/35 -- the old 96 cap plus
 * top-level-only counts hid most of the card. Items live in PSRAM. */
#define PICCO_LIST_MAX 384

typedef enum {
    PICCO_LIB_NEWS = 0,
    PICCO_LIB_BOOKS,
    PICCO_LIB_MANGA,
    PICCO_LIB_MUSE,
    PICCO_LIB_RECENT,   /* merged newest books + manga (UI-only view) */
} picco_lib_t;

typedef struct {
    char name[96];
    char path[192];
    bool is_dir;
    size_t size;
    uint32_t mtime;   /* when it was added to Drive (sync sets it), else when copied */
} picco_item_t;

/* Library order for Books and Manga (News is always newest first). */
typedef enum { PICCO_SORT_NEWEST = 0, PICCO_SORT_AZ = 1, PICCO_SORT_COUNT } picco_sort_t;
void picco_reader_set_sort(picco_sort_t sort);

/* Manga shelf/chapters are earliest-first by default (Harry), whatever
 * the Books order setting says; the manga menu can flip to latest. */
void picco_reader_set_manga_latest(bool latest);
bool picco_reader_manga_latest(void);
/* Canonical chapter order (series/vol/chapter), independent of the
 * display sort: next/previous chapter must mean chronological
 * even in New-first, Search, or Recent lists. */
int picco_reader_manga_name_cmp(const char *a, const char *b,
                                const char *parent);

/* Read state of one manga chapter (folder or .cbz): 0 unread,
 * 1 in progress (*page = 1-based page reached, *pages = total when
 * known else 0), 2 read (last page reached; persisted, never
 * auto-deleted). Either out pointer may be NULL. */
int picco_manga_read_state(const char *chapter_path, int *page, int *pages);

/* True when a folder holds page images directly: it IS a chapter
 * (open it), even if a subfolder/.cbz also sits inside it. A series
 * folder holds only chapter units, no direct pages. */
bool picco_manga_dir_is_chapter(const char *path);

/* Read state of one book file: 0 unread, 1 in progress (*pct =
 * 0..99 when the total is knowable from the shelf, else -1),
 * 2 finished (turned past the last page; persisted .bread, never
 * auto-deleted). pct may be NULL. */
int picco_book_read_state(const char *book_path, int *pct);

/* List items inside /sdcard/{news,books,manga,muse} (or a specific subdirectory). */
int picco_reader_list(const char *dir_path, picco_item_t *out, int max_out);
/* Entries the last picco_reader_list actually saw (before the cap):
 * UI shows "384 of N" instead of silently hiding the rest. */
int picco_reader_last_total(void);
/* Clear saved position/finished state for a deleted book/chapter
 * (series folders: descendants too). Delete paths must capture
 * BEFORE removal and apply only after it lands: stat/opendir fail
 * on the just-deleted path, so forgetting afterwards wrote no
 * journal tombstone and cleared no child chapter state. Capture
 * returns NULL on allocation failure (apply then falls back to
 * forgetting just the root path); discard frees a capture whose
 * delete failed, leaving reading state untouched. */
/* Case-variant state migration, once per boot (marker in
 * .picco_state skips later boots): folds pre-fold exact-case
 * state files onto the case-insensitive key before the first
 * state read/write. Called explicitly at library-index load so
 * the one scan never lands inside a page turn; every state
 * read/write also calls it, so no entry point can race ahead. */
void picco_reader_state_migrate_once(void);

typedef struct picco_reader_forget_list picco_reader_forget_list_t;
picco_reader_forget_list_t *picco_reader_forget_capture(const char *path);
void picco_reader_forget_apply(picco_reader_forget_list_t *list,
                               const char *path);
void picco_reader_forget_discard(picco_reader_forget_list_t *list);
void picco_reader_forget(const char *path);

/* Open a text/markdown/news document, restoring saved byte offset.
 * EPUB/PDF cache documents load a RAM window around the saved
 * place (previous chapters stay on the card until paged back to);
 * plain text/news load whole as before. */
esp_err_t picco_reader_open_text(const char *file_path);
void picco_reader_close_text(void);
bool picco_reader_is_open(void);
/* The open document was longer than the 4 MB RAM cap: only its
 * first part is loaded, so % / finished describe that part. */
bool picco_reader_truncated(void);
/* Progressive EPUB: only a converted prefix exists yet and the
 * rest is converting in the background (or stalled on a chapter).
 * Percent is an estimate and the converted end never finishes. */
bool picco_reader_partial(void);
bool picco_reader_converting(void);
/* The conversion task itself is still alive, even after the book
 * closed or a stop was requested (picco_reader_converting goes
 * false then, while the task may still be writing the cache).
 * Anything that unmounts the card must wait for this to clear. */
bool picco_reader_conversion_running(void);
bool picco_reader_stalled(void);
size_t picco_reader_converted_bytes(void);
/* Stop background conversion cleanly (book switched/closed/sleep):
 * committed chapters stay, the staged chapter is discarded. */
void picco_reader_stop_conversion(void);
/* Ensure background conversion is running (deferred spawn after a
 * switch, wake back into the reader). Call from the UI tick while
 * the reader page is up. Returns true when preservation landed on
 * the deep saved place and moved the offset under the page on
 * screen (UI must invalidate its page measurement + redraw). */
bool picco_reader_tick(void);
const char *picco_reader_path(void);   /* the open document's original path ("" if none) */
const char *picco_manga_source(void);  /* the open manga folder or .cbz */
bool picco_manga_is_cbz(void);
/* The page a chapter jump lands on (CBZ folders; else 10 pages). */
int picco_manga_chapter_target(int dir);
const char *picco_reader_title(void);
const char *picco_reader_page_text(size_t *out_offset, size_t *out_total);
/* Turn past the shown page. Returns picco_page_turn_t: ADVANCE
 * moved, WAIT is the converted end of a still-converting book
 * (urgent conversion requested; poll converted_bytes and retry),
 * END_TRUNC / FINISHED are the real ends. */
int picco_reader_next_page(size_t chars_shown);
void picco_reader_prev_page(size_t approx_chars);
/* Long press: the next (dir > 0) or previous chapter, or 10% on
 * without chapters. 1 moved, 0 at the first/last chapter,
 * -1 the next chapter is still converting (requested urgently). */
int picco_reader_chapter(int dir);

/* Manga folder/image page viewer (480x800 8-bit grayscale .bmp or .raw). */
esp_err_t picco_manga_open_dir(const char *dir_path);
/* Open a .cbz comic archive (JPEG pages) in the same viewer. */
esp_err_t picco_manga_open_cbz(const char *cbz_path);
int picco_manga_page_count(void);
/* The chapter folder held more pages than the viewer keeps (1024):
 * the last kept page is not the chapter end, so it never marks
 * finished / lands in the Read deletion queue. */
bool picco_manga_truncated(void);
int picco_manga_current_page(void);
void picco_manga_set_current(int page_idx);
/* Page shown from the Hub's prefetch cache (no render call):
 * record it seen so a cached last page can finish the chapter. */
void picco_manga_note_seen(int page_idx);
/* Async-open worker decode persists nothing (cancelled open must
 * not overwrite .mpos/finish unseen); landing applies instead. */
void picco_manga_set_save_suppressed(bool suppressed);
void picco_manga_save_current(void);   /* placeholder landing: place only */
void picco_manga_note_opened(void);    /* landing: journal for Recent */
const char *picco_manga_page_name(void);   /* file name of the current page */
esp_err_t picco_manga_show_page(int page_idx);
/* The page dithered into a 480x800 BW1 bitmap (60-byte rows, set bit = ink), for
 * the Hub to draw as part of its screen. */
esp_err_t picco_manga_render_bw1(int page_idx, uint8_t *bw1);
/* The same, zoomed: one quarter (0..3: top right, top left, bottom right, bottom
 * left) of the page at twice the size; quarter < 0 is the whole page. */
esp_err_t picco_manga_render_bw1_zoom(int page_idx, uint8_t *bw1, int quarter);
esp_err_t picco_manga_render_bw1_zoom_xy(int page_idx, uint8_t *bw1, int cx, int cy);
/* Render a page without making it current (next/prev prefetch). */
esp_err_t picco_manga_prefetch_bw1(int page_idx, uint8_t *bw1);

#ifdef __cplusplus
}
#endif
