/*
 * BOOX Picco — read news articles: marked when opened, deleted from the card a
 * minute later (never while open), and never downloaded again by sync.
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_NEWS_DELETE_AFTER_S (12 * 3600)   /* read column keeps them half a day, then clears */

/* Marks a /sdcard/news/... article read (the first time only: the clock starts then). */
void picco_news_mark_read(const char *path);
bool picco_news_is_read(const char *path);
/* Deletes read articles older than PICCO_NEWS_DELETE_AFTER_S, except keep_path.
 * Returns how many it deleted. UI task. */
int picco_news_purge(const char *keep_path);
/* The trash can: deletes the article now. UI task. */
/* Delete every read article now (the Clear read button). Returns count. */
int picco_news_delete_all_read(void);
/* Copy up to max read-article paths (for batched delete with
 * progress); returns count. Delete each with picco_news_delete_now. */
int picco_news_read_paths(char (*out)[192], int max);
/* True when the article is gone (trashed/removed/already missing). */
bool picco_news_delete_now(const char *path);
/* A book or manga file or folder you deleted (path under /sdcard/books or /sdcard/manga):
 * remembered for good, so sync doesn't bring it back. */
void picco_lib_note_deleted(const char *path, bool is_dir);
/* Sync: true for a path ("news/...", "books/...", "manga/...") you deleted, or one inside
 * a deleted folder: don't download it again. */
bool picco_was_deleted(const char *rel_path);
/* Exact gone record for rel_path itself (not a deleted folder). */
bool picco_was_deleted_exact(const char *rel_path);
/* Undo delete: forget rel_path in both gone lists (exact + folder
 * prefix), so sync keeps the restored file instead of re-deleting. */
void picco_undelete(const char *rel_path);
/* Drop only the exact gone record; folder records stay. */
void picco_undelete_exact(const char *rel_path);

#ifdef __cplusplus
}
#endif
