/* QOL batch pure logic (host-tested): finger-centre zoom, series
 * progress/new badge, known-Wi-Fi sync gate, chapter prefetch picks,
 * page-turn animation frames, resume-app validity. No ESP deps. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Tap (x,y in a w x h frame) -> zoom centre permille, clamped so a
 * 2x view stays inside the page (250..750). */
void picco_qol_zoom_centre(int x, int y, int w, int h, int *cx, int *cy);
/* Drag pan: finger moves (dx,dy) px in a w x h frame; the page
 * follows the finger, so the centre moves the other way. Clamped. */
void picco_qol_zoom_pan(int *cx, int *cy, int dx, int dy, int w, int h);

/* Series progress percent: read chapters of total; -1 if total 0.
 * In-progress chapter adds its page fraction when known. */
int picco_qol_series_pct(int read, int total, int cur_page, int cur_pages);
/* New-chapter badge: newest chapter mtime after the series was last
 * opened (seen_ts 0 = never opened: no badge, everything is new). */
bool picco_qol_series_new(int64_t newest_mtime, int64_t seen_ts);

/* Known-Wi-Fi sync: current SSID is in the saved list. Empty current
 * or empty list = not known (auto-sync waits; manual sync is free). */
bool picco_qol_wifi_known(const char *ssid, const char *const *saved, int n);

/* Prefetch picks: indices of the next `want` chapters after cur in a
 * list of `count` (dir flags: only dirs are chapters). Returns how
 * many were picked into out[]. */
int picco_qol_prefetch_next(int cur, const bool *is_dir, int count,
                            int want, int *out);

/* Page-turn animation: frame 0..2 fold size (px) for dir +1/-1;
 * frame >= 3 = done (0). Partial-refresh corner fold. */
int picco_qol_turn_fold(int frame);
#define PICCO_QOL_TURN_FRAMES 3

/* Resume-everywhere: pages worth reopening after sleep/crash.
 * Values mirror HubPage in picco_ui.cpp; keep in sync. */
bool picco_qol_resume_page(int page);

#ifdef __cplusplus
}
#endif
