/*
 * BOOX Picco E-Ink Hub UI (News, Books, Manga, Ask Muse, OPDS Catalog,
 * Google Drive Sync, Frontlight, USB Drive, and Deep Sleep).
 */
#pragma once

#include "eink/muse_eink_priv.h"

namespace muse_eink {

void picco_hub_setup(App &app);
void picco_hub_screen(Screen &screen);
bool picco_hub_active(void);
void picco_hub_set_active(bool active);
bool picco_hub_typing(void);
bool picco_hub_keyboard_changed(void);
bool picco_hub_tick(void);
void picco_ui_heartbeat(void);  /* UI task loop, Settings included */
void picco_ui_wdt_exempt(bool exempt);  /* display paused on purpose */
bool picco_hub_input_due(void);   /* queued key / pending deadline: tick now */
void picco_hub_perf_presented(void);
void picco_hub_on_button(unsigned btn_mask);
void picco_hub_on_open_settings(void (*cb)(void));
/* UI task: a swipe while the Hub is up (pages, news articles, list pages). */
bool picco_hub_swipe(int dx, int dy, int x0, int y0); /* x0/y0: swipe start */
/* Drawing pad drag: touch task queues throttled moves only while the
 * pad is up; a drag stroke never becomes a tap/swipe. */
bool picco_hub_wants_drag(void);
bool picco_hub_wants_drag_at(int x, int y);
void picco_hub_drag(int x, int y, bool down);
/* Navigation changed under a drag-owned finger: drop the drag state
 * without firing a tap/pan/render on the new page. */
void picco_hub_drag_cancel(void);
/* Touch coords of the tap about to route (ActionEvent has none):
 * finger-centre manga zoom reads these. */
void picco_hub_note_tap(int x, int y);
/* A finger touched down: a side press still waiting out its
 * double-press window belongs to the content before the touch,
 * so it must not turn/scroll whatever the touch opens (same page
 * type included). UI task only. */
void picco_hub_note_touch(void);

/* Physical keys for the Hub. picco_hub_key() is safe from any task: it queues
 * the key and the UI task applies it (Up/Down move the focus, Select opens). */
enum PiccoKey {
    PICCO_KEY_UP = 1, PICCO_KEY_DOWN = 2, PICCO_KEY_SELECT = 3, PICCO_KEY_HOME = 4,
    PICCO_KEY_PREV_CHAPTER = 5, PICCO_KEY_NEXT_CHAPTER = 6,   /* long Up / long Down */
};
/* PICCO_KEY_HOME also works from the Muse face: it brings the Hub back. */
bool picco_hub_key(int key);
/* UI task: show the Hub (if the Muse face was up) at its Home screen. */
void picco_hub_go_home(void);
/* A short Power press selects only right after Up/Down moved the focus (and
 * never in a book); otherwise it sleeps the Picco. */
bool picco_hub_power_selects(void);
/* Hold Power on lock/sleep screen: open lock editor. False elsewhere.
 * Called from the input task: it only posts a request and waits for
 * the UI task's decision, never mutating Hub state itself. */
bool picco_hub_power_long_pressed(void);
/* UI task only: service a pending power-long request against the
 * page actually showing (Settings open = not the lock screen).
 * 0 = none, 1 = power off, 2 = lock editor opened. */
int picco_hub_power_long_service(bool settings_open);

}  // namespace muse_eink
