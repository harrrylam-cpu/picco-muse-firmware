/*
 * BOOX Picco — read news articles: marked when opened, deleted from the card a
 * minute later (never while open), and never downloaded again by sync.
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_NEWS_DELETE_AFTER_S 60

/* Marks a /sdcard/news/... article read (the first time only: the clock starts then). */
void picco_news_mark_read(const char *path);
bool picco_news_is_read(const char *path);
/* Deletes read articles older than PICCO_NEWS_DELETE_AFTER_S, except keep_path.
 * Returns how many it deleted. UI task. */
int picco_news_purge(const char *keep_path);
/* The trash can: deletes the article now. UI task. */
void picco_news_delete_now(const char *path);
/* Sync: true for a "news/..." path deleted after reading (don't download it again). */
bool picco_news_was_deleted(const char *rel_path);

#ifdef __cplusplus
}
#endif
