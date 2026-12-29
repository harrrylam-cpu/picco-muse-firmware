/* Home-screen pure helpers, host-tested (tests/test_picco_home.c). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Count badge on a Home tile: capped so a five-figure manga-chapter
 * count can't grow the badge left over the tile icon. */
static inline void picco_home_badge(char *out, size_t cap, int count)
{
    if (!out || cap == 0) return;
    if (count < 0) count = 0;
    if (count > 9999) snprintf(out, cap, "9999+");
    else snprintf(out, cap, "%d", count);
}

/* "About N min left" on the Continue card, same ~900 chars/min the
 * chapter-end card uses (Home used /1000+1, so the two disagreed).
 * 0 = unknown / nothing left; caller falls back to plain wording. */
static inline int picco_home_continue_mins(int left_chars)
{
    if (left_chars <= 0) return 0;
    if (left_chars > 100000000) left_chars = 100000000;
    return (left_chars + 899) / 900;
}

/* The Continue doc is gone (deleted over USB, mirror-synced away,
 * read-news cleanup) only when the card is actually mounted: with
 * the SD out every path stats missing, and forgetting the book then
 * would lose Harry's place for good. */
static inline bool picco_home_doc_gone(bool has_doc, bool sd_mounted,
                                       bool exists)
{
    return has_doc && sd_mounted && !exists;
}

/* Which shelf a Continue doc belongs to, from its path (values match
 * picco_lib_t: 0 news, 1 books, 2 manga; -1 = none of them). The
 * Continue tap lists the doc's parent folder for Back, but left
 * s_cur_lib at whatever shelf Harry visited last, so Back from a
 * manga chapter could land in a list titled "Today - News" with
 * news lane rules. Component-boundary match: "manga2" is not manga. */
static inline int picco_home_lib_for_path(const char *path)
{
    static const char *const roots[3] = {
        "/sdcard/news", "/sdcard/books", "/sdcard/manga",
    };
    if (!path) return -1;
    for (int i = 0; i < 3; i++) {
        size_t n = strlen(roots[i]);
        if (strncmp(path, roots[i], n) == 0 &&
            (path[n] == '\0' || path[n] == '/'))
            return i;
    }
    return -1;
}

/* Page argument for reopening the Continue doc: manga resumes from
 * its .mpos (written every page turn), never the NVS copy (written
 * at open/sleep only) -- after a crash mid-chapter the NVS page is
 * where the chapter started, and passing it explicitly overrode
 * the newer .mpos, sending Harry back to chapter-open page. */
static inline int picco_home_resume_page(bool doc_manga)
{
    return doc_manga ? -1 : 0;
}

/* Badge counts scanned from the card after a local add/delete (the
 * sync-built index doesn't know about either) stay in force until
 * the index itself changes; a plain refresh must not resurrect the
 * index's ghost counts over them. With no usable index the scan is
 * the only truth there is: keep it too, or every trip Home rescans
 * the whole card (8192-entry walk) just to recount an empty or
 * never-synced library. A card inserted/removed since the scan
 * invalidates it either way. */
static inline bool picco_home_counts_keep_scan(bool scanned,
                                               int64_t scan_stamp,
                                               bool scan_mounted,
                                               bool index_ok,
                                               int64_t index_stamp,
                                               bool mounted)
{
    if (!scanned || scan_mounted != mounted) return false;
    return !index_ok || scan_stamp == index_stamp;
}

/* A zero badge is noise (Dash News already hid its zero; Today /
 * Books / Manga showed a black "0" pill). Negative = unknown. */
static inline bool picco_home_badge_visible(int count)
{
    return count > 0;
}

/* "about N h left" rounded to the nearest hour: 150 min read as
 * "about 2 h" (truncation) understated it by half an hour. */
static inline int picco_home_continue_hours(int mins)
{
    if (mins <= 0) return 0;
    return (mins + 30) / 60;
}

/* Efficiency bundle (Harry): Home most-used, badge language,
 * left-edge Back, pull-to-refresh -- pure decisions, host-tested. */

/* Order n items most-used first into out[] (indices), stable:
 * equal counts keep canonical order, so a fresh device shows the
 * designed grid and tiles only move as Harry actually uses them. */
static inline void picco_home_most_used_order(const uint16_t *counts,
                                              int n, int *out)
{
    if (!counts || !out || n <= 0) return;
    for (int i = 0; i < n; i++) out[i] = i;
    for (int i = 1; i < n; i++) {
        int v = out[i], j = i - 1;
        while (j >= 0 && counts[out[j]] < counts[v]) {
            out[j + 1] = out[j];
            j--;
        }
        out[j + 1] = v;
    }
}

/* Dash decides Home's top row (Harry simplify): 4 picks by time of
 * day, unread news pinned first. Grid indices 0..15 in canonical
 * tile order (0 retired, 1 Books, 2 Manga, 3 Fav/Recent,
 * 4 Dash News, 5 Ask, 6 Dash, 7 Comics, 8 retired, 9 Apps,
 * 10 Search, 11 Reddit, 12 AskReddit, 13 Timer, 14 Light,
 * 15 Weather). hour < 0 / junk = daytime picks. Always 4 distinct. */
static inline void picco_home_dash_picks(int hour, int unread,
                                         int out[4])
{
    static const uint8_t MORNING[4] = {15, 4, 7, 5};
    static const uint8_t DAY[4] = {2, 1, 11, 7};
    static const uint8_t EVENING[4] = {2, 7, 12, 14};
    static const uint8_t NIGHT[4] = {14, 1, 6, 13};
    const uint8_t *base = DAY;
    if (hour >= 5 && hour < 11) base = MORNING;
    else if (hour >= 17 && hour < 23) base = EVENING;
    else if (hour >= 23 || (hour >= 0 && hour < 5)) base = NIGHT;
    int n = 0;
    if (unread > 0) out[n++] = 4;   /* Dash News first */
    for (int i = 0; i < 4 && n < 4; i++) {
        bool seen = false;
        for (int j = 0; j < n; j++) seen = seen || out[j] == base[i];
        if (!seen) out[n++] = base[i];
    }
}

/* Badge language everywhere: black pill = a count, dot = new /
 * waiting, nothing = neither. A count wins over the dot. */
enum { PICCO_BADGE_NONE = 0, PICCO_BADGE_PILL = 1, PICCO_BADGE_DOT = 2 };
static inline int picco_badge_kind(int count, bool is_new)
{
    if (count > 0) return PICCO_BADGE_PILL;
    return is_new ? PICCO_BADGE_DOT : PICCO_BADGE_NONE;
}

/* Left-edge swipe = Back (iPhone style): starts in the left 36 px,
 * moves right clearly more than vertically. Reader page-turn
 * swipes start anywhere, so the edge zone is what makes it Back
 * and not a page turn. */
static inline bool picco_edge_back(int x0, int dx, int dy)
{
    if (x0 < 0 || x0 >= 36) return false;
    if (dx < 80) return false;
    int ady = dy < 0 ? -dy : dy;
    return dx > ady;
}

/* Pull-to-refresh: a long downward pull starting below the
 * Control Center zone (top 80 px is CC), only from the top of a
 * list -- mid-list a downward swipe still pages back. */
static inline bool picco_pull_refresh(int y0, int dx, int dy, bool at_top)
{
    if (!at_top || y0 < 80) return false;
    if (dy < 140) return false;
    int adx = dx < 0 ? -dx : dx;
    return dy > adx;
}

/* Auto-hide empty shelves (Harry cleanup): a Books/Manga tile with
 * a scanned zero count on a mounted card leaves the Home grid
 * Unknown counts (not scanned
 * yet, card out) keep the tile -- hiding on a guess would strand
 * Harry with no way into a shelf that has books. */
static inline bool picco_home_shelf_visible(int count, bool scanned,
                                            bool mounted)
{
    return !(scanned && mounted && count <= 0);
}

/* Apps = Home page 2 (Harry 2026-12-20, iPhone style): swipe left
 * on Home for the Apps 4x4 pages, swipe right on Apps page 1 back
 * Home, no separate Apps tile. The tile enum value stays (persisted
 * Recent/focus bytes and use-count hashes name it), it just leaves
 * the grid order: copy order[] without exclude, close ranks, pad
 * the tail with -1. Returns the surviving count. */
static inline int picco_home_grid_without(const int *order, int n,
                                          int exclude, int *out)
{
    if (!order || !out || n <= 0) return 0;
    int w = 0;
    for (int i = 0; i < n; i++)
        if (order[i] != exclude) out[w++] = order[i];
    for (int i = w; i < n; i++) out[i] = -1;
    return w;
}

/* Timer pinned to the last Home slot (Harry 2026-12-21): move pin
 * to the end of the surviving (non -1) entries, others keep order.
 * No-op if pin absent. Returns surviving count. */
static inline int picco_home_grid_pin_last(int *grid, int n, int pin)
{
    if (!grid || n <= 0) return 0;
    int count = 0, at = -1;
    for (int i = 0; i < n; i++) {
        if (grid[i] < 0) break;
        if (grid[i] == pin) at = i;
        count++;
    }
    if (at < 0 || at == count - 1) return count;
    for (int i = at; i < count - 1; i++) grid[i] = grid[i + 1];
    grid[count - 1] = pin;
    return count;
}

/* Home <-> Apps page swipe: +1 = next page (swipe left), -1 =
 * previous page (swipe right), 0 = not a page swipe. Horizontal
 * and decisive, starting below the Control Center zone (top
 * 80 px). A rightward swipe starting in the left-edge zone is
 * Back (picco_edge_back), never a page turn, so the two gestures
 * can't fight over the same finger. */
static inline int picco_home_page_swipe(int dx, int dy, int x0, int y0)
{
    if (y0 < 80) return 0;
    int adx = dx < 0 ? -dx : dx;
    int ady = dy < 0 ? -dy : dy;
    if (adx < 80 || adx <= ady) return 0;
    if (dx < 0) return 1;
    return x0 >= 36 ? -1 : 0;
}

/* Page dots count Home as page 1: apps_page -1 is Home itself,
 * 0..apps_pages-1 are the Apps pages. apps_pages < 1 still gets
 * its one (empty) Apps page, so the dots always show >= 2. */
static inline void picco_home_page_numbers(int apps_page, int apps_pages,
                                           int *cur, int *total)
{
    if (apps_pages < 1) apps_pages = 1;
    if (apps_page < -1) apps_page = -1;
    if (apps_page > apps_pages - 1) apps_page = apps_pages - 1;
    if (cur) *cur = apps_page + 2;
    if (total) *total = apps_pages + 1;
}

/* Stale Recent destinations after Harry's 2026-12-27 removals
 * (tiles 1/4/6/9 out, Daily into Play, one Stocks on Home).
 * Tile numbers mirror enum HomeItem in picco_ui.cpp (persisted
 * Recent bytes keep their meaning): 1/4/6/9 retired, 10 Apps,
 * 22 Stocks, 23 Daily. A stored chip for a removed tile used to
 * render on Home and dead-tap (re-pushing itself to the front,
 * arming the app guard for a non-app); drop it at load. Stocks
 * app chips map to the surviving Home tile, Daily tile chips to
 * its Play app, so neither toasts "gone" for a live app. */
enum {
    PICCO_RECENT_KEEP = 0,
    PICCO_RECENT_DROP = 1,
    PICCO_RECENT_TO_STOCKS = 2,
    PICCO_RECENT_TO_DAILY = 3,
};
static inline bool picco_home_tile_removed(int tile)
{
    return tile == 1 || tile == 4 || tile == 6 || tile == 9 ||
           tile == 10;
}
static inline bool picco_recent_id_is(const char *id, const char *want)
{
    if (!id) return false;
    while (*id && *want) {
        char a = *id++, b = *want++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return false;
    }
    return *id == '\0' && *want == '\0';
}
static inline int picco_recent_sanitize(int kind, int tile,
                                        const char *app_id)
{
    if (kind == 1) {
        if (picco_home_tile_removed(tile)) return PICCO_RECENT_DROP;
        if (tile == 23) return PICCO_RECENT_TO_DAILY;
        return PICCO_RECENT_KEEP;
    }
    if (kind == 2) {
        if (!app_id || !app_id[0]) return PICCO_RECENT_DROP;
        if (picco_recent_id_is(app_id, "askdash") ||
            picco_recent_id_is(app_id, "words") ||
            picco_recent_id_is(app_id, "toddler") ||
            picco_recent_id_is(app_id, "pentomino") ||
            picco_recent_id_is(app_id, "ttt") ||
            picco_recent_id_is(app_id, "memory") ||
            picco_recent_id_is(app_id, "climb") ||
            picco_recent_id_is(app_id, "bubble") ||
            picco_recent_id_is(app_id, "bomber") ||
            picco_recent_id_is(app_id, "estates") ||
            picco_recent_id_is(app_id, "reversi") ||
            picco_recent_id_is(app_id, "piano") ||
            picco_recent_id_is(app_id, "corners") ||
            picco_recent_id_is(app_id, "slide") ||
            picco_recent_id_is(app_id, "spire") ||
            picco_recent_id_is(app_id, "pipe") ||
            picco_recent_id_is(app_id, "flow") ||
            picco_recent_id_is(app_id, "wordtiles") ||
            picco_recent_id_is(app_id, "brain") ||
            picco_recent_id_is(app_id, "hex") ||
            picco_recent_id_is(app_id, "factory") ||
            picco_recent_id_is(app_id, "street") ||
            picco_recent_id_is(app_id, "court") ||
            picco_recent_id_is(app_id, "packs"))
            return PICCO_RECENT_DROP;   /* deleted games, 2026-12-29 */
        if (picco_recent_id_is(app_id, "stocks"))
            return PICCO_RECENT_TO_STOCKS;
        return PICCO_RECENT_KEEP;
    }
    return PICCO_RECENT_DROP;
}

/* Crash-quarantine id for a Home tile: the canonical app/hub
 * type where one exists (pet/timerhub/reddit/askreddit/play/
 * weather/stocks/daily), a stable slug otherwise — never the
 * display label. activate_tile used to suspect-mark the label
 * ("Dash News", "Fav/Recent"), so a tile crash quarantined an
 * id no lookup ever matched: the entry orphaned, Harry's tap
 * never forgave it, and plain-page boot resume reopened the
 * crasher unchecked. Continue/Sleep are NULL: Continue's risky
 * open is the doc itself (book/manga suspect), Sleep opens
 * nothing. Tile numbers mirror enum HomeItem in picco_ui.cpp:
 * 0 Continue, 1 retired, 2 Books, 3 Manga, 4 Fav/Recent,
 * 5 Dash News, 6 Ask, 7 Dash, 8 Comics, 9 retired, 10 Apps,
 * 11 Search, 12 Reddit, 13 AskReddit, 14 Timer, 15 Play,
 * 16 Weather, 17 Connect, 18 Settings, 19 Sync, 20 Updates,
 * 21 Sleep, 22 Stocks, 23 Daily. */
static inline const char *picco_home_tile_qid(int tile)
{
    static const char *const QIDS[24] = {
        NULL, NULL, "books", "manga", "favrecent",
        "dashnews", "askdash", "pet", "comics", NULL,
        "apps", "search", "reddit", "askreddit", "timerhub",
        "play", "weather", "connect", "settings", "sync",
        "updates", NULL, "stocks", "daily",
    };
    if (tile < 0 || tile >= 24) return NULL;
    return QIDS[tile];
}

/* Plain pages boot resume reopens directly (no app id to
 * check): Dash News (HubPage 4), Comics (23), Reddit (39).
 * Map to the Home tile whose qid governs them; -1 = the page
 * has no tile quarantine (hub/app/doc resume checks its own
 * id, everything else wakes Home). */
static inline int picco_home_resume_tile(int page)
{
    switch (page) {
    case 4: return 5;    /* HUB_MUSE_CHAT -> Dash News tile */
    case 23: return 8;   /* HUB_COMICS -> Comics tile */
    case 39: return 12;  /* HUB_REDDIT -> Reddit tile */
    default: return -1;
    }
}

/* Frozen pre-2026-12-28 display-label suspect ids for those
 * plain pages: an entry quarantined under the old label must
 * still block auto-resume (and forgive on Harry's tile tap,
 * which checks the live label) instead of orphaning. */
static inline const char *picco_home_resume_legacy_qid(int page)
{
    switch (page) {
    case 4: return "Dash News";
    case 23: return "Comics";
    case 39: return "Reddit";
    default: return NULL;
    }
}
