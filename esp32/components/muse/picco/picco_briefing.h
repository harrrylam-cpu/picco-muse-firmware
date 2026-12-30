/*
 * BOOX Picco — dash's briefing cache and its cron-published fallback.
 *
 * Live fresh news (picco_muse_fresh_news) is the primary path. This module
 * is the hands-off fallback: dash on a cron researches and commits
 * store/briefing.txt to main-fjunjr (same publish channel as the Store
 * catalog — no tokens, no server), and the Picco fetches it over HTTPS
 * into /sdcard/.picco_state/dash-briefing.txt. A live turn refreshes the
 * same cache file, so whichever ran last is what shows offline.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_BRIEFING_PATH "/sdcard/.picco_state/dash-briefing.txt"

/* Async: fetch store/briefing.txt into the cache (.part + rename, integrity
 * checked; a bad fetch never clobbers the previous briefing). */
esp_err_t picco_briefing_refresh_start(void);
bool picco_briefing_busy(void);
/* UI-task tick: abandon a briefing worker hung past its budget. */
void picco_briefing_abandon_if_hung(void);
uint32_t picco_briefing_seq(void);   /* bumps when a fetch finishes */
/* Cached briefing text ("" if none yet). Owned by the module. */
const char *picco_briefing_text(void);
/* True if the cache is missing or older than max_age_s (clock permitting). */
bool picco_briefing_stale(uint32_t max_age_s);

#ifdef __cplusplus
}
#endif
