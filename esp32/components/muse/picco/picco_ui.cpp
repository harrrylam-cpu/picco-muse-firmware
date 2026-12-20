/*
 * BOOX Picco — FreeInk E-Ink Hub UI
 *
 * Pages:
 *   - HOME:       Large touch tiles (News, Books, Manga, Ask Muse, OPDS Catalog,
 *                 Sync Drive, Frontlight, USB Drive, Settings, Sleep)
 *   - LIST:       File browser for News / Books / Manga
 *   - TEXT_READ:  Clean paginated text/Markdown reader (touch + physical page-turn buttons)
 *   - MANGA_READ: 4-level grayscale manga page viewer
 *   - MUSE_CHAT:  Text-first Muse Agent screen with quick prompts + on-screen keyboard
 *   - OPDS:       OPDS 1.2 catalog browser with on-screen keyboard search + direct download
 *   - SYNC:       Google Drive + Google Apps Script sync status & controls
 *   - FRONTLIGHT: Dual-channel Warm/Cool frontlight sliders
 *   - KEYBOARD:   Shared partial-refresh FreeInk touch keyboard (for Ask Muse & OPDS Search)
 */

extern "C" {   /* first, so later includes of it keep C linkage */
#include "muse_state.h"
#include "muse_battery.h"
}
#include "picco_ui.h"
#include "picco_settings.h"
#include "picco_hw.h"
#include "picco_muse_text.h"
#include "picco_opds.h"
#include "picco_mangadex.h"
#include "picco_comics.h"
#include "picco_reddit.h"
#include "picco_manga_seek.h"
#include "picco_natural.h"
#include "picco_search_match.h"
#include "picco_tetris.h"
#include "picco_words.h"
#include "picco_cantonese.h"
#include "picco_lockcards.h"
#include "picco_stats.h"
#include "picco_keyboard.h"
#include "picco_home.h"
#include "picco_input.h"
#include "picco_fav.h"
#include "picco_apps.h"
#include "picco_apicards.h"
#include "picco_stocks.h"
#include "picco_story.h"
#include "picco_btremote.h"
#include "picco_glasses.h"
#include "picco_dashworld.h"
#include "picco_play.h"
#include "picco_focus.h"
extern "C" {
#include "muse_ble.h"
}
#include "picco_reader.h"
#include "picco_reader_logic.h"
#include "picco_library.h"
#include "picco_libindex.h"
#include "picco_journal.h"
#include "picco_formats.h"
#include "picco_sync.h"
#include "picco_upload.h"
#include "picco_usbdrive.h"
#include "picco_sources.h"
#include "picco_update.h"
#include "picco_sleep_policy.h"
#include "picco_clock.h"
#include "picco_store.h"
#include "picco_ai.h"
#include "picco_ai_parse.h"
#include "picco_pair.h"
#include "picco_newsread.h"
#include "picco_newsresume.h"
#include "picco_briefing.h"
#include "picco_logs.h"
#include "picco_textnorm.h"
#include "picco_safemode.h"
#include "picco_task.h"
#include "picco_qol.h"
#include "picco_anim.h"
#include "picco_heavy.h"
extern "C" {
#include "muse_wifi.h"
}
extern "C" {
#include "qrcode.h"
}
#include "cJSON.h"
#include "picco_icons.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include <stdlib.h>
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "muse_board.h"
extern "C" {   /* C headers without their own C++ guards */
#include "muse_link.h"
#include "muse_restart.h"
}

/* main/identity.c: the SDK token, as the console's >sdk_token= command stores it. */
extern "C" bool identity_sdk_token_valid(const char *token);
extern "C" bool identity_set_sdk_token(const char *token);
extern "C" const char *identity_sdk_token(void);

namespace muse_eink {

/* Defined after the anonymous namespace, used inside it. */
static void apply_key(int key);
static void handle_key(int key);

namespace {

enum HubPage {
    HUB_HOME = 0,
    HUB_LIST,
    HUB_TEXT_READ,
    HUB_MANGA_READ,
    HUB_MUSE_CHAT,
    HUB_OPDS,
    HUB_SYNC,
    HUB_FRONTLIGHT,
    HUB_KEYBOARD,
    HUB_BOOT,      /* startup / wake animation */
    HUB_CONNECT,   /* Wi-Fi, Muse, Drive, USB and updates */
    HUB_SETTINGS,  /* reading and device settings */
    HUB_SLEEP,     /* the sleep screen, drawn just before deep sleep */
    HUB_OPENING,   /* the book-opening transition into the reader */
    HUB_APPS,      /* Apps & Store: installed first, Get more below */
    HUB_STORE,     /* the full Picco Store catalog (from Get more) */
    HUB_APP,       /* a running app */
    HUB_ASSIST,    /* the system assistant (AI through your Apps Script) */
    HUB_PAIR,      /* Google sign-in with a QR code */
    HUB_PET,       /* dash the tamagotchi */
    HUB_UPDATES,   /* version, revert, pin, version list */
    HUB_SAFE,      /* safe mode: boot-loop escape page, nothing automatic */
    HUB_MANGADEX,  /* MangaDex search + English chapter list (from Catalog) */
    HUB_COMICS,    /* standalone xkcd doomscroll (Comics tile) */
    HUB_TETRIS,    /* landscape Tetris (Apps grid, first tile) */
    HUB_WORDS,     /* toddler word game with dash (Apps grid, second tile) */
    HUB_CANTONESE, /* Cantonese lessons with dash (Apps grid, third tile) */
    HUB_LOCK,      /* lock cards: dash + clock + rotating cached cards (Apps) */
    HUB_STOCKS,    /* paper-trading game, dash coaches (Apps grid) */
    HUB_STORY,     /* AI Story + AI Manga generator (Apps grid) */
    HUB_BTREMOTE,  /* BLE HID keyboard/media remote (Apps grid) */
    HUB_SAYS,      /* Dash Says memory game (Apps grid) */
    HUB_PUZZLE,    /* Daily puzzle (Apps grid) */
    HUB_DRAW,      /* Drawing pad (Apps grid) */
    HUB_POMO,      /* Pomodoro focus timer with dash (Apps grid) */
    HUB_HIGHLIGHTS,/* saved highlights / quote shelf (Apps grid) */
    HUB_STATS,     /* reading stats + battery ETA + undo delete (Apps) */
    HUB_MAPS,      /* cached map packs from /sdcard/maps (Apps) */
    HUB_GLASSES,   /* MemoMind HUD + Maps share (Apps) */
    HUB_REDDIT,    /* AskReddit / r/pics doomscroll via Lemmy (Apps) */
};

enum KbTarget {
    KB_NONE = 0,
    KB_MUSE_PROMPT,
    KB_OPDS_SEARCH,
    KB_AI_ASK,
    KB_AI_FOLLOW,   /* a follow-up to the last answer */
    KB_AI_APP,
    KB_SOURCE_URL,   /* a feed or catalog link for Sources */
    KB_LIBRARY_SEARCH,   /* filter books + manga by name */
    KB_MANGADEX_SEARCH,  /* MangaDex title search */
    KB_REDDIT_SUB,       /* custom subreddit name */
    KB_REDDIT_SEARCH,    /* search subreddits */
};

/* Action IDs (200+ so they never collide with Face <100 or Settings 100..199) */
enum : freeink::ui::ActionId {
    ACT_PICCO_BACK = 200,
    ACT_PICCO_HOME = 201,
    ACT_PICCO_ASSIST = 202,         /* tap dash: the assistant */
    ACT_PICCO_TILE_BASE = 210,      /* HI_COUNT home items */
    ACT_PICCO_ITEM_BASE = 230,      /* up to 10 visible list rows */
    ACT_PICCO_LIST_PREV = 245,
    ACT_PICCO_LIST_NEXT = 246,
    ACT_PICCO_LIST_FIRST = 253,  /* jump to earliest (manga menu/footer) */
    ACT_PICCO_LIST_LATEST = 254, /* jump to latest */
    ACT_PICCO_MANGA_SORT = 257,  /* manga menu: Earliest <-> Latest */
    ACT_PICCO_MANGA_HIDE_READ = 258, /* manga menu: split <-> hide read */
    ACT_PICCO_MANGA_COMPACT = 259,   /* manga menu: grid/split <-> compact list */
    ACT_PICCO_READ_PREV = 247,
    ACT_PICCO_READ_NEXT = 248,
    ACT_PICCO_READ_TRASH = 249,   /* news: delete this article, show the next */
    ACT_PICCO_MUSE_TYPE = 250,
    ACT_PICCO_MUSE_QUICK1 = 251,
    ACT_PICCO_MUSE_QUICK2 = 252,
    ACT_PICCO_OPDS_SRV_NEXT = 255,
    ACT_PICCO_OPDS_SEARCH = 256,
    ACT_PICCO_OPDS_ROW_BASE = 260,  /* up to 8 visible OPDS entries */
    ACT_PICCO_SYNC_NOW = 270,   /* Sync page, and Download on Books/Manga */
    ACT_PICCO_LIB_REFRESH = 271,   /* Refresh (rescan) on Books/Manga; was SYNC_RSS, never drawn */
    ACT_PICCO_SYNC_AUTO = 272,
    ACT_PICCO_UPLOAD = 273,
    ACT_PICCO_SRC_SIGNIN = 274,
    ACT_PICCO_SRC_PREV = 336,
    ACT_PICCO_SRC_NEXT = 337,
    ACT_PICCO_SRC_BASE = 340,       /* SRC_PER_PAGE Sources rows */
    ACT_PICCO_DEL_BASE = 360,       /* the trash cans on the 9 Books / Manga tiles */
    ACT_PICCO_FL_BRI_BASE = 380,    /* the brightness slider: 21 steps, 0..100% */
    ACT_PICCO_FL_WARM_BASE = 410,   /* the warmth slider: 21 steps */
    ACT_PICCO_RMENU_BASE = 440,     /* the in-book menu's 8 buttons, and its close area */
    ACT_PICCO_APPX_BASE = 460,      /* timer slider (24), presets (6), start, stopwatch (3), full screen */
    ACT_PICCO_FL_BRI_DEC = 275,
    ACT_PICCO_FL_BRI_INC = 276,
    ACT_PICCO_FL_WARM_DEC = 277,
    ACT_PICCO_FL_WARM_INC = 278,
    ACT_PICCO_KB_KEY = 280,
    ACT_PICCO_KB_SHIFT = 281,
    ACT_PICCO_KB_MODE = 282,
    ACT_PICCO_KB_DEL = 283,
    ACT_PICCO_KB_OK = 284,
    ACT_PICCO_KB_LANG = 285,
    ACT_PICCO_CONN_BASE = 290,      /* 4 Connect rows */
    ACT_PICCO_SET_BASE = 300,       /* SET_ROWS Settings rows */
    ACT_PICCO_ROW_BASE = 320,       /* 10 rows on the Apps / Store / app screens */
    ACT_PICCO_MANGA_SLIDER_BASE = 520,   /* the manga page slider: 40 steps */
    ACT_PICCO_NEWS_ITEM_BASE = 560,      /* split-screen news: direct item index, up to 48 */
    ACT_PICCO_NEWS_CLEAR_READ = 620,     /* delete all read news */
    ACT_PICCO_PET_FEED = 630,
    ACT_PICCO_PET_PLAY = 631,
    ACT_PICCO_PET_NAP = 632,
    ACT_PICCO_PET_TAP = 633,
    ACT_PICCO_SRC_FAV_BASE = 640,   /* SRC_PER_PAGE star toggles */
    ACT_PICCO_APP_GRID_BASE = 650,  /* 16 Apps grid tiles / Reddit sub chips */
    ACT_PICCO_APPS_PREV = 666,
    ACT_PICCO_APPS_NEXT = 667,
    ACT_PICCO_DASH_NEWS = 668,   /* Fresh news: live dash briefing */
    ACT_PICCO_NEWS_PREV = 669,   /* briefing page back */
    ACT_PICCO_NEWS_NEXT = 670,   /* briefing page forward */
    ACT_PICCO_NEWS_REFRESH = 671,
    ACT_PICCO_NEWS_BACK = 672,   /* Dash News: previous batch (history) */
    ACT_PICCO_NEWS_LIKE = 673,   /* thumbs up: more of this topic */
    ACT_PICCO_NEWS_LESS = 674,   /* thumbs down: less of this topic */
    ACT_PICCO_NEWS_LANES = 675,  /* Dash News two-lane read/not-read view */
    ACT_PICCO_NEWS_CHIP_BASE = 676,  /* topic chips: All/Canada/World/Manga */
    ACT_PICCO_NEWS_OPT_BASE = 680,   /* up to 5 tappable dash options */
    ACT_PICCO_NEWS_2MIN = 685,   /* 2-minute mode: top 5 unread, big text */
    ACT_PICCO_UPD_BASE = 690,      /* Updates rows: check/install, revert, pin, versions[5] */
    ACT_PICCO_SAFE_BASE = 700,     /* Safe-mode rows: revert, pin, check, clear, sync, sleep */
    ACT_PICCO_MD_OPEN = 710,       /* Catalog -> MangaDex; on the page: back to results */
    /* MangaDex reuses OPDS search/row actions and list prev/next (page-
     * checked in the handlers): handler headroom is precious (367/384). */
};

static bool s_active = true;
static HubPage s_page = HUB_HOME;
static HubPage s_kb_return = HUB_HOME;
static KbTarget s_kb_target = KB_NONE;
static void (*s_open_settings_cb)(void) = nullptr;

static picco_lib_t s_cur_lib = PICCO_LIB_BOOKS;
static char s_cur_dir[192] = "/sdcard/books";
/* PSRAM, not internal BSS: these two lists were ~37 KB of internal
 * RAM, starving TLS DMA (link.register held). Allocated in hub setup. */
static picco_item_t *s_items;
static bool s_item_fav[PICCO_LIST_MAX];   /* starred (favorite) rows in the merged list */
/* Manga read state per listed item (0 unread, 1 in progress, 2 read),
 * computed when a manga list loads; lanes render from these. */
static uint8_t s_item_read[PICCO_LIST_MAX];
static int16_t s_item_page[PICCO_LIST_MAX];
static int16_t s_item_pages[PICCO_LIST_MAX];
static int16_t s_series_pct[PICCO_LIST_MAX];  /* manga shelf: % read, -1 n/a */
static bool s_series_new[PICCO_LIST_MAX];     /* new chapter since last open */
static int s_last_tap_x = 240, s_last_tap_y = 400;  /* finger coords (note_tap) */
static int s_turn_frame = PICCO_QOL_TURN_FRAMES, s_turn_dir = 1;
static int64_t s_turn_next_us = 0;
static char s_resume_app[96];                 /* app path/type to reopen */
static bool s_manga_hide_read = false;  /* menu toggle: split vs unread only */
static bool s_manga_compact = false;    /* menu toggle: dense small-row list */
static bool s_books_hide_read = false;  /* Books menu: split vs unread only */
static uint8_t s_books_view = 0;        /* Books: 0 split lanes, 1 compact list, 2 cover grid */
static bool s_quick = false;            /* quick-settings overlay (swipe down / header tap) */
static bool s_endcard = false;          /* chapter-end card overlay */
static bool s_endcard_manga = false;
static int s_endcard_stars = 0;
static bool s_endcard_fav = false;   /* doc already pinned */
static int64_t s_endcard_until_us = 0;  /* auto-next countdown (manga) */
static int s_lane_map[18];              /* split-lane row -> item index */
static int s_news_map[14];              /* news split slot (col*7+row) -> item index */
static int s_lane_offset = 0;           /* shared lane page offset */
static int64_t s_del_read_armed_until_us = 0;  /* Delete-all-read two-tap */
static int s_del_armed = -1;          /* grid tile whose trash was tapped once */
static int64_t s_del_until_us = 0;
/* Batched delete-all job, advanced a few files per hub_tick. */
static struct {
    bool active;
    uint8_t kind;   /* 0 news articles, 1 manga chapters, 2 books */
    char (*paths)[192];
    bool dirs[PICCO_LIST_MAX];
    int n, at, done;
    picco_lib_t lib;      /* list the job started from: finish only
                           * relists if Harry is still looking at it */
    char dir[192];
} s_del_job;
static char s_list_title[32] = "Books";   /* grid header: Books/Manga/Favorites + Recent/Search */
static int s_item_count = 0;
static int s_list_offset = 0;
static size_t s_last_page_chars = 650;
/* s_last_page_chars is only meaningful for the page/layout last
 * rendered: turning with a previous book's (or a smaller font's)
 * count skips unseen text. Invalid until render_text_reader runs. */
static bool s_last_page_valid = false;
static int s_feed_pos = 0, s_feed_count = 0;   /* a news article's place in its folder, 1-based */

static void open_list_item(int idx);
static bool manga_lane_view(void)
{
    /* A series' chapter list (not the shelf): split Unread/Read. */
    return s_cur_lib == PICCO_LIB_MANGA &&
           strcmp(s_cur_dir, "/sdcard/manga") != 0;
}
static bool books_lane_view(void)
{
    /* Books shelf, News/Manga-style split (view 0). */
    return s_cur_lib == PICCO_LIB_BOOKS && s_books_view == 0;
}
static bool lane_view(void) { return manga_lane_view() || books_lane_view(); }
static bool compact_view(void)
{
    return (s_cur_lib == PICCO_LIB_MANGA && s_manga_compact) ||
           (s_cur_lib == PICCO_LIB_BOOKS && s_books_view == 1);
}
/* Rows the lane view actually pages over: the longer lane, or just
 * the unread lane when read is hidden. Render, Next/Latest and swipe
 * must all bound s_lane_offset by this, not s_item_count. */
static int lane_page_count(void)
{
    int nl = 0, nr = 0;
    for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; i++)
        (s_item_read[i] == 2 ? nr : nl)++;
    bool hide = s_cur_lib == PICCO_LIB_BOOKS ? s_books_hide_read
                                             : s_manga_hide_read;
    return hide ? nl : (nl > nr ? nl : nr);
}
/* News split list pages 7 per column over the longer column, not
 * 9 over s_item_count: paging by 9 skipped column rows 7-8, and a
 * direct item-index action id past 47 collided with Delete-all-read
 * (620) and beyond. Slots map through s_news_map instead. */
static int news_page_count(void)
{
    int nl = 0, nr = 0;
    for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; i++)
        (!s_items[i].is_dir && picco_news_is_read(s_items[i].path) ? nr : nl)++;
    return nl > nr ? nl : nr;
}
static int list_per_page(void)
{
    if (s_cur_lib == PICCO_LIB_NEWS) return 7;
    return compact_view() ? 16 : 9;
}
static bool list_hide_read(void)
{
    return s_cur_lib == PICCO_LIB_BOOKS ? s_books_hide_read
                                        : s_manga_hide_read;
}
/* Hide-read must hide in every view, not just the split lanes:
 * compact rows and the Books cover grid filtered too (the toggle
 * toasted "Read hidden" while read rows stayed on screen). Manga
 * shelf rows are series, not chapters, so they never filter. */
static bool list_item_visible(int i)
{
    if (i < 0 || i >= s_item_count || i >= PICCO_LIST_MAX) return false;
    if (!list_hide_read() || s_item_read[i] != 2) return true;
    if (lane_view()) return false;
    if (compact_view())
        return s_cur_lib != PICCO_LIB_BOOKS && !manga_lane_view();
    return !(s_cur_lib == PICCO_LIB_BOOKS && s_books_view == 2);
}
static int list_visible_count(void)
{
    int n = 0;
    for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; i++)
        if (list_item_visible(i)) n++;
    return n;
}
static int list_visible_idx(int ordinal)
{
    for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; i++)
        if (list_item_visible(i) && ordinal-- == 0) return i;
    return -1;
}
static int list_page_bound(void)
{
    if (s_cur_lib == PICCO_LIB_NEWS) return news_page_count();
    if (compact_view() ||
        (s_cur_lib == PICCO_LIB_BOOKS && s_books_view == 2))
        return list_visible_count();
    return s_item_count;
}
/* Per-series last-opened stamp: .picco_state/seen.txt "ts path" lines,
 * newest line for a path wins. Drives the NEW chapter badge. */
/* seen.txt cached by size+mtime: the shelf scan asked once per
 * series, each reopening and rescanning the whole file (hundreds
 * of series x up to 64 KB on the UI task, every Manga open). */
static char *s_seen_buf;
static int64_t s_seen_stamp = -1;
static const char *seen_text(void)
{
    struct stat st;
    if (stat("/sdcard/.picco_state/seen.txt", &st) != 0 ||
        st.st_size < 0 || st.st_size > 262144) {
        free(s_seen_buf);
        s_seen_buf = nullptr;
        s_seen_stamp = -1;
        return nullptr;
    }
    int64_t stamp = ((int64_t)st.st_size << 32) | (uint32_t)st.st_mtime;
    if (s_seen_buf && stamp == s_seen_stamp) return s_seen_buf;
    char *buf = (char *)heap_caps_malloc((size_t)st.st_size + 1,
                                         MALLOC_CAP_SPIRAM);
    if (!buf) return nullptr;
    FILE *f = fopen("/sdcard/.picco_state/seen.txt", "rb");
    size_t got = f ? fread(buf, 1, (size_t)st.st_size, f) : 0;
    if (f) fclose(f);
    if (got != (size_t)st.st_size) { free(buf); return nullptr; }
    buf[got] = '\0';
    free(s_seen_buf);
    s_seen_buf = buf;
    s_seen_stamp = stamp;
    return s_seen_buf;
}
static int64_t series_seen_ts(const char *path)
{
    const char *text = seen_text();
    if (!text) return 0;
    int64_t best = 0;
    char line[256];
    for (const char *cur = text; *cur; ) {
        const char *nl = strchr(cur, '\n');
        size_t ll = nl ? (size_t)(nl - cur) + 1 : strlen(cur);
        if (ll >= sizeof(line)) { cur += ll; continue; }  /* over-long: skip whole */
        memcpy(line, cur, ll);
        line[ll] = '\0';
        cur += ll;
        long long ts = 0; int used = 0;
        if (sscanf(line, "%lld %n", &ts, &used) == 1 && used > 0 &&
            ts > 0 && ts <= 4102444800LL) {   /* sane epoch only */
            char *pp = line + used;
            pp[strcspn(pp, "\r\n")] = '\0';
            if (strcmp(pp, path) == 0 && ts > best) best = ts;
        }
    }
    return best;
}
static void series_mark_seen(const char *path)
{
    mkdir("/sdcard/.picco_state", 0777);
    /* seen.txt grows one line per series open and is scanned per
     * series on the shelf: compact to the newest 200 lines once it
     * passes 64 KB so the shelf scan stays bounded. Best-effort:
     * any failure just appends as before. */
    struct stat st;
    if (stat("/sdcard/.picco_state/seen.txt", &st) == 0 &&
        st.st_size > 65536 && st.st_size <= 262144) {
        char *buf = (char *)heap_caps_malloc((size_t)st.st_size + 1,
                                             MALLOC_CAP_SPIRAM);
        FILE *f = buf ? fopen("/sdcard/.picco_state/seen.txt", "rb") : NULL;
        if (f) {
            size_t got = fread(buf, 1, (size_t)st.st_size, f);
            fclose(f);
            buf[got] = '\0';
            int lines = 0;
            for (size_t i = 0; i < got; i++) if (buf[i] == '\n') lines++;
            const char *keep = buf;
            for (int skip = lines - 200; skip > 0 && *keep; skip--) {
                const char *nl = strchr(keep, '\n');
                if (!nl) { keep = buf + got; break; }
                keep = nl + 1;
            }
            FILE *t = fopen("/sdcard/.picco_state/seen.txt.tmp", "wb");
            bool ok = t && fwrite(keep, 1, got - (size_t)(keep - buf), t) ==
                               got - (size_t)(keep - buf);
            if (t && fclose(t) != 0) ok = false;
            if (ok) {
                remove("/sdcard/.picco_state/seen.txt.bak");
                if (rename("/sdcard/.picco_state/seen.txt",
                           "/sdcard/.picco_state/seen.txt.bak") == 0) {
                    if (rename("/sdcard/.picco_state/seen.txt.tmp",
                               "/sdcard/.picco_state/seen.txt") == 0)
                        remove("/sdcard/.picco_state/seen.txt.bak");
                    else {
                        rename("/sdcard/.picco_state/seen.txt.bak",
                               "/sdcard/.picco_state/seen.txt");
                        remove("/sdcard/.picco_state/seen.txt.tmp");
                    }
                } else remove("/sdcard/.picco_state/seen.txt.tmp");
            } else remove("/sdcard/.picco_state/seen.txt.tmp");
        }
        free(buf);
    }
    FILE *f = fopen("/sdcard/.picco_state/seen.txt", "a");
    if (f) { fprintf(f, "%lld %s\n", (long long)time(nullptr), path); fclose(f); }
}
static bool index_load(void);
static void books_recent_sort(void);
static bool index_finished(const char *path);
static void manga_compute_read_states(void)
{
    for (int i = 0; i < PICCO_LIST_MAX; i++) { s_series_pct[i] = -1; s_series_new[i] = false; }
    memset(s_item_read, 0, sizeof(s_item_read));
    memset(s_item_page, 0, sizeof(s_item_page));
    memset(s_item_pages, 0, sizeof(s_item_pages));
    if (s_cur_lib != PICCO_LIB_MANGA && s_cur_lib != PICCO_LIB_BOOKS) return;
    books_recent_sort();
    int n = s_item_count;
    if (n > PICCO_LIST_MAX) n = PICCO_LIST_MAX;
    for (int i = 0; i < n; i++) {
        if (s_cur_lib == PICCO_LIB_BOOKS) {
            if (s_items[i].is_dir) continue;   /* folders stay Unread lane */
            int pct = -1;
            s_item_read[i] = (uint8_t)picco_book_read_state(s_items[i].path, &pct);
            s_item_page[i] = (int16_t)pct;     /* percent, -1 unknown */
            continue;
        }
        int page = 0, pages = 0;
        s_item_read[i] = (uint8_t)picco_manga_read_state(
            s_items[i].path, &page, &pages);
        if (page < 0) page = 0;
        if (page > 32767) page = 32767;   /* int16 storage: no wrap */
        if (pages < 0) pages = 0;
        if (pages > 32767) pages = 32767;
        s_item_page[i] = (int16_t)page;
        s_item_pages[i] = (int16_t)pages;
    }
    /* Journal read lane: finished stays finished across syncs even
     * if the .mread/.bread marker was mirrored away. */
    if (index_load()) {
        for (int i = 0; i < n; i++)
            if (s_item_read[i] != 2 && index_finished(s_items[i].path)) {
                s_item_read[i] = 2;
                if (s_cur_lib == PICCO_LIB_BOOKS) s_item_page[i] = 100;
            }
    }
    /* Series shelf: progress % + NEW badge per series folder.
     * Bounded scan (chapters capped) so a huge library stays snappy. */
    if (s_cur_lib == PICCO_LIB_MANGA &&
        strcmp(s_cur_dir, "/sdcard/manga") == 0) {
        int budget = 3000;
        for (int i = 0; i < n && budget > 0; i++) {
            if (!s_items[i].is_dir) continue;
            DIR *d = opendir(s_items[i].path);
            if (!d) continue;
            int total = 0, read = 0, cp = 0, cpg = 0;
            char cp_name[96] = "";
            int64_t newest = 0;
            struct dirent *e;
            char child[224];
            while ((e = readdir(d)) != NULL && budget-- > 0) {
                if (e->d_name[0] == '.') continue;
                /* Whole path or skip: a truncated child stats and
                 * read-states a different folder. */
                if (snprintf(child, sizeof(child), "%s/%s",
                             s_items[i].path, e->d_name) >=
                    (int)sizeof(child)) continue;
                struct stat st;
                if (stat(child, &st) != 0) continue;
                /* Chapters only: cover art / notes in the series
                 * folder diluted the % and faked a NEW badge. */
                if (!S_ISDIR(st.st_mode) && !picco_fmt_is_cbz(child))
                    continue;
                if ((int64_t)st.st_mtime > newest) newest = (int64_t)st.st_mtime;
                total++;
                int pg = 0, pgs = 0;
                int rs = picco_manga_read_state(child, &pg, &pgs);
                if (rs == 2) read++;
                /* Earliest in-progress chapter feeds the %, not
                 * whichever readdir happened to return first. */
                else if (rs == 1 &&
                         (!cp_name[0] ||
                          picco_natural_cmp(e->d_name, cp_name) < 0)) {
                    cp = pg; cpg = pgs;
                    strlcpy(cp_name, e->d_name, sizeof(cp_name));
                }
            }
            closedir(d);
            s_series_pct[i] = (int16_t)picco_qol_series_pct(read, total, cp, cpg);
            s_series_new[i] = picco_qol_series_new(newest, series_seen_ts(s_items[i].path));
        }
    }
}

static int s_opds_srv = 0;
static picco_opds_entry_t *s_opds_entries;
static picco_opds_entry_t *s_opds_scratch;  /* worker fills, then swaps:
    rendering the live list mid-fetch showed torn title/author rows */
static int s_opds_count = 0;
static char s_opds_status[96] = "Tap a chip - no typing needed";
static int s_opds_offset = 0;
static const int OPDS_PER_PAGE = 5;  /* dense list under the chips */
/* Gutenberg tap chips (Harry: no typing). kind 0 = fetch URL in
 * query, 1 = catalog search for query. First 10 ride ROW_BASE,
 * last 5 NEWS_OPT_BASE (both page-checked, no new handlers). */
struct OpdsPreset { const char *label; int kind; const char *query; };
static const OpdsPreset OPDS_PRESETS[15] = {
    {"Popular", 0, "https://www.gutenberg.org/ebooks/search.opds/?sort_order=downloads"},
    {"Latest", 0, "https://www.gutenberg.org/ebooks/search.opds/?sort_order=release_date"},
    {"Random", 0, "https://www.gutenberg.org/ebooks/search.opds/?sort_order=random"},
    {"Classics", 1, "classic literature"},
    {"Sci-Fi", 1, "science fiction"},
    {"Mystery", 1, "mystery detective"},
    {"Romance", 1, "romance love"},
    {"Adventure", 1, "adventure"},
    {"Horror", 1, "horror ghost"},
    {"History", 1, "history"},
    {"Philosophy", 1, "philosophy"},
    {"Children", 1, "children stories"},
    {"Poetry", 1, "poetry poems"},
    {"Drama", 1, "drama plays"},
    {"Science", 1, "science nature"},
};
static bool s_opds_busy = false;
static volatile bool s_counts_dirty = false;   /* a worker added a book/manga the index doesn't know */

/* MangaDex (slices 1c/1d): search results, then one series' English
 * chapters; tapping a downloadable chapter downloads it (data-saver)
 * and opens it in the manga reader. Buffers are PSRAM, allocated
 * lazily and kept for the app lifetime; counts are published by the
 * worker only after a fill, and zeroed before spawning, so a redraw
 * mid-fetch never renders torn rows. */
static const int MD_PER_PAGE = 8;      /* chapters */
static const int MD_SERIES_PER_PAGE = 5;  /* series list under chips */
static int md_per_page();
static const int MD_SERIES_MAX = 24;
static const int MD_CHAPTERS_MAX = 512;
static picco_md_series_t *s_md_series;     /* PSRAM, MD_SERIES_MAX */
static picco_md_chapter_t *s_md_chapters;  /* PSRAM, MD_CHAPTERS_MAX */
static int s_md_series_count = 0;
static int s_md_chapter_count = 0;
static bool s_md_chapters_mode = false;    /* false: series results */
static int s_md_offset = 0;
static int s_md_series_offset = 0;         /* restored on Back to results */
static char s_md_status[128] = "Tap a chip - no typing needed";
/* MangaDex tap chips: order/tag browse, or a preset title search
 * (Gantz). Genre tag UUIDs from api.mangadex.org/manga/tag. */
struct MdPreset { const char *label; const char *order; const char *tag; const char *query; bool follows = false; };
static const MdPreset MD_PRESETS[15] = {
    {"Popular", "followedCount", nullptr, nullptr},
    {"Latest", "latestUploadedChapter", nullptr, nullptr},
    {"Top rated", "rating", nullptr, nullptr},
    {"New", "createdAt", nullptr, nullptr},
    {"Gantz", nullptr, nullptr, "Gantz"},
    {"Action", "followedCount", "391b0423-d847-456f-aff0-8b0cfc03066b", nullptr},
    {"Romance", "followedCount", "423e2eae-a7a2-4a8b-ac03-a8351462d71d", nullptr},
    {"Comedy", "followedCount", "4d32cc48-9f00-4cca-9b5a-a839f0764984", nullptr},
    {"Horror", "followedCount", "cdad7e68-1419-41dd-bdce-27753074a640", nullptr},
    {"Fantasy", "followedCount", "cdc58593-87dd-415e-bbc0-2ec27bf404cc", nullptr},
    {"Sci-Fi", "followedCount", "256c8bd9-4904-4360-bf4f-508a76d67183", nullptr},
    {"Isekai", "followedCount", "ace04997-f6bd-436e-b261-779182193d3d", nullptr},
    {"Adventure", "followedCount", "87cc87cd-a395-47af-b27a-93258283bbc6", nullptr},
    {"Mystery", "followedCount", "ee968100-4191-4968-93d3-f82d72be7e46", nullptr},
    {"Follows", nullptr, nullptr, nullptr, true},
};
static char s_md_series_title[96];
static bool s_md_busy = false;
static volatile bool s_md_downloading = false;  /* a chapter download runs */
static volatile bool s_md_cancel = false;       /* Back/Home/Cancel asks it to stop */
static char s_md_dl_label[64];                  /* "Vol.1 Ch.2" for progress */
static char s_md_open_dir[192];                 /* finished chapter to auto-open */
static volatile bool s_md_open_pending = false;
static int md_per_page() { return s_md_chapters_mode ? MD_PER_PAGE : MD_SERIES_PER_PAGE; }

/* Comics (xkcd doomscroll): the worker loads + decodes into the
 * inactive slot, then flips s_comic_slot as the single publish step,
 * so a redraw mid-fetch keeps showing the previous comic whole.
 * s_comic_at is the doomscroll position (the shown comic, or a
 * missing/undecodable number the buttons step from). */
static const int COMIC_W = 480, COMIC_H = 500;
static picco_comic_t s_comic_meta[2];
static uint8_t *s_comic_bw1[2];       /* PSRAM, 60 x COMIC_H each */
static bool s_comic_img_ok[2] = {false, false};
static volatile int s_comic_slot = 0;
static bool s_comic_have = false;     /* a comic has been published */
static int s_comic_at = 0;            /* 0 = nothing yet / latest unknown */
static int s_comic_prev_at = 0;       /* at before the last publish */
static int s_comic_latest = 0;        /* newest known xkcd number */
static char s_comic_status[128] = "Loading today's comic...";
static volatile bool s_comic_busy = false;
static int s_comic_src = 0;            /* 0 xkcd, 1 SMBC (synced folder) */
static bool s_comic_src_loaded = false;
static int s_smbc_at = 0;              /* SMBC index, 0 = newest */
static char s_smbc_name[128] = {0};    /* shown strip filename: indices shift on sync */
static bool s_comic_zoom = false;
static int s_comic_zoom_cx = 500, s_comic_zoom_cy = 500;  /* permille */
static char s_comic_img_path[160] = {0};  /* published strip, for zoom */
static int64_t s_comic_started_us = 0;  /* for the loading clock */

/* Reddit doomscroll (AskReddit text / r/pics images, Lemmy-backed):
 * manual open only, heavy-gated, cached JSON + images on card. */
static EXT_RAM_BSS_ATTR picco_reddit_post_t s_reddit_posts[PICCO_REDDIT_MAX_POSTS];
static int s_reddit_mode = 0;      /* PICCO_REDDIT_ASK / _PICS */
static int s_reddit_cat = 0;       /* category chip index */
#define REDDIT_CAT_COUNT 15
#define REDDIT_CAT_CUSTOM 15
static const struct { const char *label; const char *sub; int mode; }
    REDDIT_CATS[REDDIT_CAT_COUNT] = {
        {"Ask", "AskReddit", PICCO_REDDIT_ASK},
        {"pics", "pics", PICCO_REDDIT_PICS},
        {"aww", "aww", PICCO_REDDIT_PICS},
        {"funny", "funny", PICCO_REDDIT_PICS},
        {"TIL", "todayilearned", PICCO_REDDIT_ASK},
        {"manga", "manga", PICCO_REDDIT_ASK},
        {"anime", "anime", PICCO_REDDIT_ASK},
        {"science", "science", PICCO_REDDIT_ASK},
        {"world", "worldnews", PICCO_REDDIT_ASK},
        {"news", "news", PICCO_REDDIT_ASK},
        {"gaming", "gaming", PICCO_REDDIT_ASK},
        {"tech", "technology", PICCO_REDDIT_ASK},
        {"books", "books", PICCO_REDDIT_ASK},
        {"movies", "movies", PICCO_REDDIT_ASK},
        {"music", "music", PICCO_REDDIT_ASK},
    };
static char s_reddit_custom[24];   /* typed subreddit, validated */
static bool s_reddit_pick = false; /* subreddit picker grid up */
static EXT_RAM_BSS_ATTR picco_reddit_sub_t
    s_reddit_sub_results[PICCO_REDDIT_MAX_SUBS];
static int s_reddit_sub_result_count = 0;
static char s_reddit_search_query[48];
static bool s_reddit_show_results = false;
/* Tap-only suggested subreddits (Harry: no typing). Categories:
 * 1 Fun, 2 Manga, 3 Tech, 4 News, 5 Local/Life; 0 = All (+recent). */
struct RedditSugg { const char *label; const char *sub; int mode; int cat; };
static const RedditSugg REDDIT_SUGG[] = {
    {"AskReddit","AskReddit",PICCO_REDDIT_ASK,1},{"pics","pics",PICCO_REDDIT_PICS,1},
    {"aww","aww",PICCO_REDDIT_PICS,1},{"funny","funny",PICCO_REDDIT_PICS,1},
    {"TIL","todayilearned",PICCO_REDDIT_ASK,1},{"mildly","mildlyinteresting",PICCO_REDDIT_PICS,1},
    {"damn","damnthatsinteresting",PICCO_REDDIT_PICS,1},{"wholesome","wholesomememes",PICCO_REDDIT_PICS,1},
    {"memes","memes",PICCO_REDDIT_PICS,1},{"satisfying","oddlysatisfying",PICCO_REDDIT_PICS,1},
    {"eyebleach","eyebleach",PICCO_REDDIT_PICS,1},{"explain","explainlikeimfive",PICCO_REDDIT_ASK,1},
    {"manga","manga",PICCO_REDDIT_ASK,2},{"anime","anime",PICCO_REDDIT_ASK,2},
    {"manhwa","manhwa",PICCO_REDDIT_ASK,2},{"lightnovels","LightNovels",PICCO_REDDIT_ASK,2},
    {"collectors","MangaCollectors",PICCO_REDDIT_PICS,2},{"OnePiece","OnePiece",PICCO_REDDIT_ASK,2},
    {"Berserk","Berserk",PICCO_REDDIT_ASK,2},{"ChainsawMan","ChainsawMan",PICCO_REDDIT_ASK,2},
    {"Jujutsu","Jujutsufolk",PICCO_REDDIT_ASK,2},{"Naruto","Naruto",PICCO_REDDIT_ASK,2},
    {"anime pics","awwnime",PICCO_REDDIT_PICS,2},{"figures","AnimeFigures",PICCO_REDDIT_PICS,2},
    {"tech","technology",PICCO_REDDIT_ASK,3},{"gaming","gaming",PICCO_REDDIT_ASK,3},
    {"pcgaming","pcgaming",PICCO_REDDIT_ASK,3},{"Switch","NintendoSwitch",PICCO_REDDIT_ASK,3},
    {"PS5","PS5",PICCO_REDDIT_ASK,3},{"SteamDeck","SteamDeck",PICCO_REDDIT_ASK,3},
    {"apple","apple",PICCO_REDDIT_ASK,3},{"android","Android",PICCO_REDDIT_ASK,3},
    {"gadgets","gadgets",PICCO_REDDIT_ASK,3},{"future","Futurology",PICCO_REDDIT_ASK,3},
    {"programming","programming",PICCO_REDDIT_ASK,3},{"AI","artificial",PICCO_REDDIT_ASK,3},
    {"worldnews","worldnews",PICCO_REDDIT_ASK,4},{"news","news",PICCO_REDDIT_ASK,4},
    {"science","science",PICCO_REDDIT_ASK,4},{"canada","canada",PICCO_REDDIT_ASK,4},
    {"space","space",PICCO_REDDIT_ASK,4},{"history","history",PICCO_REDDIT_ASK,4},
    {"economics","Economics",PICCO_REDDIT_ASK,4},{"environment","environment",PICCO_REDDIT_ASK,4},
    {"vancouver","vancouver",PICCO_REDDIT_ASK,5},{"BC","britishcolumbia",PICCO_REDDIT_ASK,5},
    {"richmond","richmondbc",PICCO_REDDIT_ASK,5},{"books","books",PICCO_REDDIT_ASK,5},
    {"movies","movies",PICCO_REDDIT_ASK,5},{"music","music",PICCO_REDDIT_ASK,5},
    {"food","food",PICCO_REDDIT_PICS,5},{"cooking","Cooking",PICCO_REDDIT_ASK,5},
    {"fitness","fitness",PICCO_REDDIT_ASK,5},{"money","PersonalFinanceCanada",PICCO_REDDIT_ASK,5},
    {"travel","travel",PICCO_REDDIT_ASK,5},{"DIY","DIY",PICCO_REDDIT_PICS,5},
};
static const char *const REDDIT_SUGG_CATS[6] =
    {"All","Fun","Manga","Tech","News","Local"};
static int s_sugg_cat = 0, s_sugg_page = 0;
static struct { char name[24]; int mode; } s_reddit_recent[4];
static int s_reddit_recent_count = 0;
static void reddit_recent_push(const char *name, int mode)
{
    if (!name || !name[0]) return;
    int at = -1;
    for (int i = 0; i < s_reddit_recent_count; i++)
        if (strcasecmp(s_reddit_recent[i].name, name) == 0) at = i;
    if (at < 0) {
        at = s_reddit_recent_count < 4 ? s_reddit_recent_count++ : 3;
    }
    for (int i = at; i > 0; i--) s_reddit_recent[i] = s_reddit_recent[i-1];
    strlcpy(s_reddit_recent[0].name, name, sizeof(s_reddit_recent[0].name));
    s_reddit_recent[0].mode = mode;
}
static bool sugg_is_recent(const char *sub)
{
    for (int i = 0; i < s_reddit_recent_count; i++)
        if (strcasecmp(s_reddit_recent[i].name, sub) == 0) return true;
    return false;
}
static int sugg_count(void)
{
    int n = s_sugg_cat == 0 ? s_reddit_recent_count : 0;
    for (auto &e : REDDIT_SUGG)
        if ((s_sugg_cat == 0 || e.cat == s_sugg_cat) &&
            !(s_sugg_cat == 0 && sugg_is_recent(e.sub))) n++;
    return n;
}
static bool sugg_at(int pos, RedditSugg *out)
{
    if (s_sugg_cat == 0 && pos < s_reddit_recent_count) {
        out->label = s_reddit_recent[pos].name;
        out->sub = s_reddit_recent[pos].name;
        out->mode = s_reddit_recent[pos].mode;
        out->cat = 0;
        return true;
    }
    if (s_sugg_cat == 0) pos -= s_reddit_recent_count;
    for (auto &e : REDDIT_SUGG) {
        if (s_sugg_cat != 0 && e.cat != s_sugg_cat) continue;
        if (s_sugg_cat == 0 && sugg_is_recent(e.sub)) continue;
        if (pos-- == 0) { *out = e; return true; }
    }
    return false;
}
static const char *reddit_sub_name(void)
{
    return s_reddit_cat == REDDIT_CAT_CUSTOM ? s_reddit_custom
                                             : REDDIT_CATS[s_reddit_cat].sub;
}
static int reddit_cat_mode(void)
{
    return s_reddit_cat == REDDIT_CAT_CUSTOM ? s_reddit_mode
                                             : REDDIT_CATS[s_reddit_cat].mode;
}
static int s_reddit_count = 0;
static int s_reddit_at = 0;
static int s_reddit_sub = 0;   /* detail: 0 post, 1.. comment pages,
                                * pages+1 = end-of-comments prompt */
/* Harry: left lane = headlines only (>=5), tap = FULL SCREEN post/
 * comments, Back = headline list, read -> right column. */
static bool s_reddit_detail = false;
#define REDDIT_LIST_PER_PAGE 6
static int s_reddit_list_page = 0;
static bool s_reddit_list_advance = false;
static int s_reddit_pending_turn = 0;  /* Next/Prev during fetch */
#define REDDIT_DETAIL_MAX_COMMENTS 40
static EXT_RAM_BSS_ATTR picco_reddit_comment_t
    s_reddit_detail_comments[REDDIT_DETAIL_MAX_COMMENTS];
static int s_reddit_detail_count = 0;
static int s_reddit_detail_offset = 0;  /* raw comments fetched (dupes incl.) */
static int s_reddit_detail_at = -1;   /* post index buffer belongs to */
static bool s_reddit_detail_more = false;
static bool s_reddit_from_reddit = false;   /* Code.gs Reddit vs Lemmy */
static volatile bool s_reddit_busy = false;
static char s_reddit_status[128] = "Loading posts...";
static char s_reddit_shown_sub[24] = "";  /* sub the list belongs to */
static int s_reddit_shown_mode = -1;
static char s_reddit_job_sub[24] = "";    /* in-flight job snapshot */
static int s_reddit_job_mode = -1;
static void toast(const char *msg);
static void fmt_elapsed(char *out, size_t cap, uint32_t s);
static void trim_utf8_tail(char *s);
/* Two-lane Reddit (Harry): left = endless unread doomscroll,
 * right column = read posts. Read state persisted on SD. */
struct RedditRead { char key[24]; char title[64]; };
static EXT_RAM_BSS_ATTR RedditRead s_reddit_read[128];
static int s_reddit_read_count = 0;
static bool s_reddit_read_loaded = false;
static char s_reddit_after[24] = "";   /* endless pagination cursor */
static int s_reddit_sort = 0;          /* 0 Top today, 1 Recent, 2 Hot */
static bool s_reddit_sort_loaded = false;
static int64_t s_reddit_clear_armed_until_us = 0;

static void reddit_post_key(const picco_reddit_post_t &post, char *out,
                            size_t cap)
{
    if (post.rid[0]) { strlcpy(out, post.rid, cap); return; }
    uint32_t h = 2166136261u;
    for (const char *c = post.title; *c; c++) {
        h ^= (uint8_t)*c;
        h *= 16777619u;
    }
    snprintf(out, cap, "h%08lx", (unsigned long)h);
}
/* Rewrite the read file from RAM (.bak swap: FAT rename does not
 * overwrite), so evictions/compaction actually persist. */
static void reddit_read_rewrite(void)
{
    if (!picco_sd_mounted()) return;
    mkdir("/sdcard/.picco_state", 0777);
    const char *path = "/sdcard/.picco_state/reddit-read.txt";
    char tmp[80], bak[80];
    snprintf(tmp, sizeof(tmp), "%s.part", path);
    snprintf(bak, sizeof(bak), "%s.bak", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    bool ok = true;
    for (int i = 0; i < s_reddit_read_count && ok; i++)
        ok = fprintf(f, "%s\t%s\n", s_reddit_read[i].key,
                     s_reddit_read[i].title) > 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp); return; }
    remove(bak);
    bool had_old = rename(path, bak) == 0;
    if (rename(tmp, path) != 0) {
        remove(tmp);
        if (had_old) rename(bak, path);
        return;
    }
    if (had_old) remove(bak);
}
static void reddit_read_load(void)
{
    if (s_reddit_read_loaded && s_reddit_sort_loaded) return;
    if (!s_reddit_sort_loaded) {
        s_reddit_sort_loaded = true;
        nvs_handle_t h;
        if (nvs_open("picco_cfg", NVS_READONLY, &h) == ESP_OK) {
            uint8_t v = 0;
            if (nvs_get_u8(h, "reddit_sort", &v) == ESP_OK && v <= 2)
                s_reddit_sort = v;
            nvs_close(h);
        }
        picco_reddit_set_sort(s_reddit_sort);
    }
    if (s_reddit_read_loaded) return;
    /* Card out (USB drive): do not latch an empty read lane for
     * the whole boot, or read posts resurrect after remount and a
     * later rewrite clobbers the real file with the RAM subset. */
    if (!picco_sd_mounted()) return;
    s_reddit_read_loaded = true;
    FILE *f = fopen("/sdcard/.picco_state/reddit-read.txt", "rb");
    if (!f)  /* crash mid-rewrite parks the lane in .bak */
        f = fopen("/sdcard/.picco_state/reddit-read.txt.bak", "rb");
    if (!f) return;
    char line[112];
    bool compact = false;
    int scanned = 0;
    while (fgets(line, sizeof(line), f) && scanned < 8192) {
        scanned++;
        size_t len = strlen(line);
        if (len && line[len - 1] != '\n' && !feof(f)) {
            /* Over-long line: consume its tail whole so the tail
             * never parses as a second read entry. */
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n') {}
            compact = true;
            continue;
        }
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = '\0';
        char *title = tab + 1;
        title[strcspn(title, "\r\n")] = '\0';
        if (!line[0] || strlen(line) >= 24) { compact = true; continue; }
        /* Dedupe: newest occurrence wins, at the newest slot. */
        for (int i = 0; i < s_reddit_read_count; i++) {
            if (strcmp(s_reddit_read[i].key, line) == 0) {
                memmove(&s_reddit_read[i], &s_reddit_read[i + 1],
                        (s_reddit_read_count - i - 1) *
                            sizeof(RedditRead));
                s_reddit_read_count--;
                compact = true;
                break;
            }
        }
        if (s_reddit_read_count >= 128) {
            /* Keep the newest 128: loading only the first 128
             * resurrected every later read post after reboot. */
            memmove(&s_reddit_read[0], &s_reddit_read[1],
                    127 * sizeof(RedditRead));
            s_reddit_read_count = 127;
            compact = true;
        }
        strlcpy(s_reddit_read[s_reddit_read_count].key, line, 24);
        strlcpy(s_reddit_read[s_reddit_read_count].title, title, 64);
        trim_utf8_tail(s_reddit_read[s_reddit_read_count].title);
        s_reddit_read_count++;
    }
    fclose(f);
    if (compact) reddit_read_rewrite();
}
static bool reddit_is_read(const picco_reddit_post_t &post)
{
    reddit_read_load();
    char key[24];
    reddit_post_key(post, key, sizeof(key));
    for (int i = 0; i < s_reddit_read_count; i++)
        if (strcmp(s_reddit_read[i].key, key) == 0) return true;
    return false;
}
static void reddit_mark_read(const picco_reddit_post_t &post)
{
    reddit_read_load();
    if (reddit_is_read(post)) return;
    bool evicted = s_reddit_read_count >= 128;
    if (evicted) {
        memmove(&s_reddit_read[0], &s_reddit_read[1],
                127 * sizeof(RedditRead));
        s_reddit_read_count = 127;
    }
    RedditRead &r = s_reddit_read[s_reddit_read_count++];
    reddit_post_key(post, r.key, sizeof(r.key));
    strlcpy(r.title, post.title, sizeof(r.title));
    trim_utf8_tail(r.title);
    for (char *c = r.title; *c; c++)
        if (*c == '\t' || *c == '\n' || *c == '\r') *c = ' ';
    if (evicted) { reddit_read_rewrite(); return; }
    if (picco_sd_mounted()) {
        mkdir("/sdcard/.picco_state", 0777);
        FILE *f = fopen("/sdcard/.picco_state/reddit-read.txt", "ab+");
        if (f) {
            /* Torn last line (crash mid-append): start a fresh
             * line so this entry doesn't glue onto the tail. */
            if (fseek(f, 0, SEEK_END) == 0 && ftell(f) > 0 &&
                fseek(f, -1, SEEK_END) == 0 && fgetc(f) != '\n')
                fputc('\n', f);
            fseek(f, 0, SEEK_END);
            fprintf(f, "%s\t%s\n", r.key, r.title);
            fclose(f);
        }
    }
}
static void reddit_clear_read(void)
{
    if (s_reddit_busy) { toast("Still loading posts"); return; }
    if (!picco_sd_mounted()) {
        toast("Insert the microSD to clear read");
        return;
    }
    /* Two-tap, like Delete-all-read: one stray tap must not wipe
     * the whole read lane (it resurrects every read headline). */
    int64_t now = esp_timer_get_time();
    if (now >= s_reddit_clear_armed_until_us) {
        s_reddit_clear_armed_until_us = now + 4000000;
        toast("Tap again to clear read");
        request_draw();
        return;
    }
    s_reddit_clear_armed_until_us = 0;
    reddit_read_load();
    s_reddit_read_count = 0;
    remove("/sdcard/.picco_state/reddit-read.txt");
    remove("/sdcard/.picco_state/reddit-read.txt.bak");
    remove("/sdcard/.picco_state/reddit-read.txt.part");
    toast("Read column cleared");
    request_draw();
}
static uint8_t *s_reddit_bw1;      /* PSRAM, 60 x COMIC_H */
static bool s_reddit_img_ok = false;
static int s_comic_shown_s = -1;

/* Tetris (landscape): logic in picco_tetris.c; this page owns the
 * gravity deadline, pause state and the NVS high score. Leaving the
 * page (Back/Home/sleep) pauses; gravity only runs while it is up. */
static picco_tetris_t s_tet;
static bool s_tet_started = false;   /* a game exists (ready screen if not) */
static bool s_tet_paused = true;
static int s_tet_best = 0;
static bool s_tet_no_save = false;   /* best load hiccup: don't
                                      * overwrite a stored best */
static bool s_tet_best_dirty = false; /* RAM best not yet in NVS */
static bool s_tet_new_best = false;  /* this game beat the old best */
static int64_t s_tet_next_us = 0;    /* next gravity step */
static char s_tet_cheer[24];         /* dash on a line clear */
static int64_t s_tet_cheer_until_us = 0;
static int64_t s_tet_new_armed_until_us = 0;  /* NEW two-tap confirm */
static void open_tetris(void);
static void tetris_pause(void);
static void tetris_action(int row);  /* ROW_BASE rows, page-checked */

/* Words (toddler game): logic in picco_words.c; this page owns the
 * celebrate/wiggle animation clock and the persisted star total. */
static picco_words_t s_words;
static bool s_words_started = false;
static bool s_words_no_save = false; /* stars load hiccup */
static int s_words_saved_stars = 0;  /* last stars value in NVS */
static int s_words_anim = 0;         /* 0 none, 1 celebrate, 2 wiggle */
static int s_words_anim_frame = 0;
static int s_words_wiggle_pos = -1;  /* quiz slot that wiggles */
static int64_t s_words_anim_next_us = 0;
static int64_t s_words_blink_next_us = 0;
static void open_words(void);
static void words_action(int row);   /* ROW_BASE rows, page-checked */
static void words_save_stars(void);

/* Cantonese lessons: logic in picco_cantonese.c; this page owns the
 * view (home / lesson / tone guide), the celebrate clock and the
 * persisted XP/streak progress. */
static picco_cantonese_t s_can;
static picco_cantonese_progress_t s_can_prog;
static bool s_can_started = false;   /* progress loaded from NVS */
static bool s_can_no_save = false;   /* progress load hiccup */
static bool s_can_dirty = false;     /* unsaved progress changes */
static int s_can_resume_start = -1;  /* in-progress lesson start,
                                      * persisted: reboot mid-lesson
                                      * can't re-farm its XP */
static int s_can_resume_xp = 0;      /* XP already awarded for it */
static bool s_can_in_lesson = false; /* a session exists in s_can */
static int s_can_view = 0;           /* 0 home, 1 lesson, 2 tone guide */
static int s_can_anim_frame = 0;
static int64_t s_can_anim_next_us = 0;
static int64_t s_can_blink_next_us = 0;
static void open_cantonese(void);
static void cantonese_action(int row);  /* ROW_BASE rows, page-checked */
static void cantonese_save(void);

/* Lock cards: logic in picco_lockcards.c; this page owns the built
 * card list (cached/local data only, rebuilt on entry and on each
 * sleep-screen draw), the rotation clock and the shown minute. The
 * same list feeds the Dash sleep screen, so what rotates awake is
 * what the panel holds asleep. Zero new handler ids: card/buttons
 * reuse ROW_BASE rows, page-checked in on_row. */
static EXT_RAM_BSS_ATTR picco_lock_card_t s_lock_cards[PICCO_LOCK_MAX_CARDS];
static int s_lock_count = 0;
static int s_lock_idx = 0;
static int64_t s_lock_next_us = 0;   /* next 15 s rotation (awake) */
static int s_lock_minute = -1;       /* clock minute last drawn */
static int64_t s_lock_built_us = 0;  /* last build_lock_cards (SD scans) */
static void open_lock(void);
static void lock_action(int row);    /* ROW_BASE rows, page-checked */
static void build_lock_cards(void);

/* Stocks paper game: logic in picco_stocks.c; this page owns the
 * views (watchlist / trade / reset confirm), NVS persistence and
 * the price cache file. Prices are the labelled starter snapshot
 * until /sdcard/.picco_state/stocks.txt (a future Apps Script /
 * keyed fetcher) supplies real quotes — never faked live. Zero new
 * handler ids: everything reuses ROW_BASE rows, page-checked. */
static picco_stocks_game_t s_stk;
static picco_stock_prices_t s_stk_prices;
static bool s_stk_started = false;   /* game loaded from NVS */
static int s_stk_view = 0;           /* 0 watchlist, 1 trade, 2 reset? */
static int s_stk_sel = 0;            /* selected watchlist index */
static int s_stk_qty_idx = 0;        /* 0..3 -> 1 / 5 / 10 / Max */
static int64_t s_stk_blink_next_us = 0;
static int64_t s_stk_cache_check_us = 0;
static int64_t s_stk_cache_mtime = -1;
static int64_t s_stk_cache_size = -1;  /* mtime+size: FAT stamps
                                        * are 2 s coarse, a fast
                                        * rewrite can share one */
static bool s_stk_cache_exists = false; /* file there, even if
                                         * no line parsed */
static bool s_stk_cache_read = false;   /* read ok (may be empty) */
static bool s_stk_dirty = false;        /* unsaved game changes */
static bool s_stk_no_save = false;      /* load hiccup: never
                                         * overwrite stored game */
static void open_stocks(void);
static void pet_load(void);            /* Dash World page (HUB_PET) */
static void pet_flush(void);           /* persist throttled tap XP/stats */
static void scan_apps(void);
static bool open_app(int i, bool count_use = true);
static void open_comics(void);
static void open_reddit(int mode);
static void start_reddit_search(const char *query);
/* AskReddit comment pages pack several exact top comments to fill
 * the screen (Harry): s_reddit_sub is a packed page number
 * (0 = question, 1..pages), not a single comment index. */
static int reddit_comment_budget(void)
{
    int b = (g_h - 130) - 196;   /* full-screen detail area */
    return b > 120 ? b : 120;
}
static int reddit_comment_height(const picco_reddit_comment_t &cm)
{
    int lines = wrapped_lines(g_w - 28, FONT_M20, cm.text);
    if (lines < 1) lines = 1;
    return 26 + lines * (line_height(FONT_M20) + 4) + 16;
}
static int reddit_comment_pages(void)
{
    if (s_reddit_detail_count <= 0) return 0;
    int heights[REDDIT_DETAIL_MAX_COMMENTS];
    for (int i = 0; i < s_reddit_detail_count; i++)
        heights[i] = reddit_comment_height(s_reddit_detail_comments[i]);
    int pages = 0, at = 0;
    while (at < s_reddit_detail_count) {
        at = picco_reddit_comment_page_end(heights,
                                           s_reddit_detail_count, at,
                                           reddit_comment_budget());
        pages++;
    }
    return pages;
}
static void reddit_comment_range(int page, int *start, int *end)
{
    int heights[REDDIT_DETAIL_MAX_COMMENTS];
    for (int i = 0; i < s_reddit_detail_count; i++)
        heights[i] = reddit_comment_height(s_reddit_detail_comments[i]);
    int at = 0;
    for (int pg = 1; pg < page && at < s_reddit_detail_count; pg++)
        at = picco_reddit_comment_page_end(heights,
                                           s_reddit_detail_count, at,
                                           reddit_comment_budget());
    *start = at;
    *end = picco_reddit_comment_page_end(heights,
                                         s_reddit_detail_count, at,
                                         reddit_comment_budget());
}

static void reddit_turn(int dir);
static void manga_seek_to(int page);
static void open_apps_store(void);
static void open_says(bool restart);
static void open_puzzle(bool daily);
static void open_draw(void);
static void open_pomo(void);
static void open_highlights(void);
static void open_stats(void);
static void stats_action(int row);
static void note_page_turn(void);
static void says_action(int row);
static void puzzle_action(int row);
static void draw_action(int row);
static void pomo_action(int row);
static void highlights_action(int row);
static bool pomo_tick(void);
static void highlight_current_page(void);
static void render_stats(Screen &screen);
static void render_reddit(Screen &screen);
static void render_maps(Screen &screen);
static void open_maps(void);
static void maps_action(int row);
static void render_glasses(Screen &screen);
static void glasses_action(int row);
static void pet_scene_action(int row); /* scene chips, ROW_BASE page-checked */
static void stocks_action(int row);  /* ROW_BASE rows, page-checked */
static bool stocks_save(void);

/* AI Story / AI Manga: logic in picco_story.c; this page owns the
 * setup/reading views, the live dash turn and the SD chapter cache.
 * Zero new handler ids: ROW_BASE rows, page-checked in on_row. */
static picco_story_state_t s_story = {};
static int s_story_view = 0;   /* 0 setup, 1 reading */
static void open_story(int mode);

/* BT Remote: logic/service in picco_btremote.c; this page owns the
 * Media/Keys views and the on/off switch. Zero new handler ids:
 * keys reuse ROW_BASE rows, on/off + view reuse APP_GRID ids,
 * page-checked in on_row/on_app_grid. */
static int s_bt_view = 0;   /* 0 media, 1 keys */
static int s_bt_status_seen = -1;
static int64_t s_bt_poll_us = 0;
static void btremote_action(int row);
static bool btremote_tick(void);
static void story_action(int row);  /* ROW_BASE rows, page-checked */
static bool story_tick(void);

/* 256: a feed link or a real question outgrew the old 160 and the
 * extra keys were silently refused. Per-target limits below match
 * the downstream buffers, so nothing is truncated after OK either
 * (Reddit search kept 47 of 159 typed chars, MangaDex 127). */
static char s_kb_buf[256];
static freeink::ui::KeyboardEntry s_kb_entry;
static const freeink::ui::KeyboardLayout *s_kb_layout = nullptr;
/* One unsubmitted draft: Back/Home used to throw typed text away,
 * and reopening the same keyboard started blank. Saved on the way
 * out, restored on reopen, cleared by a successful OK. */
static char s_kb_draft[256];
static KbTarget s_kb_draft_target = KB_NONE;
static bool s_kb_draft_restored = false;

static size_t kb_limit(KbTarget target)
{
    switch (target) {
    case KB_REDDIT_SUB: return 23;      /* "r/" + 21 */
    case KB_REDDIT_SEARCH: return 47;   /* s_reddit_search_query[48] */
    case KB_MANGADEX_SEARCH: return 127;/* MdJob.query[128] */
    case KB_LIBRARY_SEARCH: return 127;
    default: return sizeof(s_kb_buf) - 1;
    }
}
static void kb_save_draft(void)
{
    if (picco_kb_blank(s_kb_buf)) {
        s_kb_draft[0] = '\0';
        s_kb_draft_target = KB_NONE;
        return;
    }
    strlcpy(s_kb_draft, s_kb_buf, sizeof(s_kb_draft));
    s_kb_draft_target = s_kb_target;
}
static void kb_clear_draft(void)
{
    s_kb_draft[0] = '\0';
    s_kb_draft_target = KB_NONE;
    s_kb_draft_restored = false;
}
/* Re-sync the entry after editing s_kb_buf behind its back (trim,
 * side-button space), keeping the shift/symbols layers. */
static void kb_reattach(void)
{
    bool shifted = s_kb_entry.shifted, symbols = s_kb_entry.symbols;
    s_kb_entry.attach(s_kb_buf, kb_limit(s_kb_target) + 1, shifted);
    s_kb_entry.symbols = symbols;
}

static bool s_last_slide_sw = false;
static picco_slide_debounce_t s_slide_debounce = {};

/* Button navigation: the focused Home tile and list row (-1 = the Back button). */
static int s_home_focus = 0;
static int s_list_focus = 0;
static bool s_keys_used = false;   /* show the focus once a physical key has been used */
static QueueHandle_t s_key_q = nullptr;

/* Home items, in focus order: Continue widget, 4x4 app-icon grid, Connect
 * strip. Harry 2026-12-17: Dash News gets its own icon, Favorites+Recent
 * merge into one tile, Store+Apps merge into one tile; the slot that
 * frees up (Ask stays) goes to Updates, previously buried in Connect. */
enum HomeItem {
    HI_CONTINUE = 0,
    HI_MANGADEX, HI_BOOKS, HI_MANGA, HI_FAV_RECENT,
    HI_DASH_NEWS, HI_ASK, HI_FACE, HI_COMICS,
    HI_CATALOG, HI_APPS_STORE, HI_SEARCH, HI_REDDIT,
    HI_ASKREDDIT, HI_TIMER, HI_LIGHT, HI_WEATHER,
    /* Bottom strip (Harry): Connect Settings Sync Updates Sleep */
    HI_CONNECT, HI_SETTINGS, HI_SYNC, HI_UPDATES, HI_SLEEP,
    HI_COUNT
};

/* The open (or last) document, for resume and the Continue card. */
static char s_doc_path[192];
static char s_doc_title[64];
static bool s_doc_manga = false;
static int s_doc_pct = -1;
static int s_manga_page_saved = 0;

static HubPage s_resume_page = HUB_HOME;
static int s_restore_manga_page = -1;   /* shown once the boot animation ends */
static int s_boot_frame = 0;
static int s_boot_frames = 6;
static bool s_waking = false;
static uint8_t s_fl_level = 50;         /* the light's level while the slide switch has it on */
static int s_counts[3] = {0, 0, 0};     /* news, books, manga */
static int s_connect_focus = 0;

/* Apps and the Store */
struct AppEntry { char path[96]; char name[48]; char type[16]; uint16_t uses; };
#define PICCO_APP_MAX 64
static EXT_RAM_BSS_ATTR AppEntry s_apps[PICCO_APP_MAX];
static int s_app_count = 0, s_apps_focus = -1,   /* -1: no app opened yet */ s_apps_page = 0, s_store_focus = 0, s_store_count = 0;
static int s_apps_hidden = 0;   /* valid app files past the grid cap */
#define APPS_PER_PAGE 16  /* 4x4 full page, no Store section (Harry) */
static HubPage s_updates_return = HUB_CONNECT;
static int s_upd_ver_off = 0, s_upd_focus = 0, s_stats_focus = 0;   /* side-button focus */   /* Back from Updates: Connect, or Home via its tile */
/* Back = one level up, Home = home grid (Harry: they did the same).
 * Pages reachable from both Home and Apps remember where they came from. */
static HubPage s_reddit_return = HUB_APPS;
static HubPage s_pet_return = HUB_HOME;
static HubPage s_app_return = HUB_APPS;
static picco_store_item_t *s_store_items;   /* PSRAM, PICCO_STORE_MAX */
static uint32_t s_store_seq_drawn = 0;
static cJSON *s_app;                        /* the running app's JSON */
static char s_app_state_path[112];
static int s_app_idx = 0;                   /* card / item / quote / preset */
static bool s_app_flag = false;             /* card flipped, timer running */
static uint64_t s_app_checks = 0;           /* checklist marks, 64 items */
static int64_t s_timer_end_us = 0;
static int s_timer_min = 25;            /* the timer's length, minutes (slider, presets, Up/Down) */
static int64_t s_sw_start_us = 0;       /* stopwatch: running since (0: stopped) */
static int64_t s_sw_accum_us = 0;       /* stopwatch: time before the last start */
static int64_t s_sw_laps[6];
static int s_sw_lap_n = 0;
static char s_weather_url[768];

/* The assistant */
static HubPage s_assist_return = HUB_HOME;
static char *s_assist_ctx;           /* PSRAM: what was on screen when it opened */
static bool s_assist_reader = false; /* opened from a book */
static int s_assist_focus = 0;
static size_t s_assist_scroll = 0;   /* into the answer */
static size_t s_assist_next = 0;     /* where the next answer page starts */
static size_t s_assist_hist[16];     /* answer page starts, for Up */
static int s_assist_hist_n = 0;
static uint32_t s_ai_seq_seen = 0;

/* Sign-in QR code: modules of the current pairing URL, 1 byte each (PSRAM). */
static uint8_t *s_qr;
static int s_qr_size = 0;
static char s_qr_text[256];
static uint32_t s_pair_seq_seen = 0;
static int s_timer_left_drawn = -1;

/* Reading settings (NVS "picco_cfg"). */
struct PiccoCfg {
    uint8_t font;      /* 0 sans, 1 pixel */
    uint8_t size;      /* 0..5 */
    uint8_t zones;     /* 0 left/right, 1 top/bottom, 2 off */
    uint8_t refresh;   /* index into REFRESH_PAGES */
    uint8_t sleep;     /* 0 book cover, 1 clock, 2 keep the page, 3 Dash */
    uint8_t spacing;   /* 0 tight, 1 normal, 2 relaxed */
    uint8_t margins;   /* 0 narrow, 1 normal, 2 wide */
    uint8_t dark;      /* reader in white on black */
};
static PiccoCfg s_cfg = {0, 3, 0, 2, 0, 0, 0, 0};   /* Harry: Extra large, tight, narrow (locked default) */
enum { SET_FONT, SET_SIZE, SET_SPACING, SET_MARGINS, SET_DARK, SET_LANDSCAPE, SET_ZONES, SET_REFRESH, SET_SLEEP, SET_ORDER, SET_NIGHT, SET_NIGHT_START, SET_NIGHT_END, SET_ANIM, SET_DIAG, SET_DEVICE, SET_ROWS };
static uint8_t s_sort = PICCO_SORT_NEWEST;   /* library order; its own NVS key so old settings survive */
static bool s_landscape_read = false;   /* horizontal reading; own NVS key, blob size unchanged */
/* Night schedule (own NVS keys): quiet hours dim the light and skip
 * quiet-wake sync/OTA unless charging. Default 22:00-07:00, off. */
static bool s_night_on = false;
static bool s_diag_on = true;   /* Harry: crash diagnostics auto-sent to dash */
static int s_night_start = 22 * 60;
static int s_night_end = 7 * 60;
static bool s_night_dimmed = false;   /* we applied the dim (restore after) */
static uint8_t s_night_dim_bri = 0;   /* level actually applied while dimmed */
static bool s_night_override = false; /* Harry set brightness by hand tonight:
                                       * his level wins until the window ends */
static long s_night_override_day = -1; /* window-start day it belongs to:
                                       * sleeping through the window's end
                                       * must not carry it into next night */
static bool night_active_now(void);
/* picco_frontlight_get returns Harry's SAVED level, not the dimmed
 * hardware level: labels/sliders must show what the light is doing. */
static uint8_t frontlight_shown_bri(uint8_t saved)
{
    return s_night_dimmed ? s_night_dim_bri : saved;
}
static void frontlight_user_set(uint8_t bri, uint8_t warm, bool bri_explicit);
static int s_doc_left_chars = -1;   /* characters after the saved page, for "min left" */
static uint8_t *s_cont_cover;       /* the Continue card's cover, 72 x 96 */
static int s_cont_cover_state = 0;  /* 0 not tried, 1 ready, 2 none */
/* Forget the Continue document whole: path/title alone left the old
 * book's % bar and minutes-left on the next book's card. */
static void forget_continue_doc(void)
{
    s_doc_path[0] = '\0';
    s_doc_title[0] = '\0';
    s_doc_pct = -1;
    s_doc_left_chars = -1;
    s_cont_cover_state = 0;
}
static bool s_muse_busy_drawn = false;
static uint32_t s_muse_seq_drawn = 0;
static bool s_news_mode = false;      /* Muse page is showing Fresh news */
/* Doomscroll theme: Fresh news, or a Trivia/Adventure/History tile.
 * The prompt is kept so Refresh/prefetch stay on-theme instead of
 * silently switching back to news. Empty prompt = Fresh news. */
static char s_news_theme[16] = "Fresh news";
static char s_news_theme_prompt[160];
static bool news_themed(void) { return s_news_theme_prompt[0] != '\0'; }
static int s_news_page = 0;
static size_t s_news_offsets[40];     /* byte offset of each briefing page */
static bool s_news_has_next = false;
static int s_news_total = 0;
static char s_news_options[5][96];   /* dash's tappable choices */
static int s_news_option_count = 0;
static char *s_news_body;            /* PSRAM: reply minus OPTIONS block */
static char *s_news_archive;         /* PSRAM: latest-first archive, cap 100 */
static bool s_news_append_pending;   /* top-up fired, append on arrival */
static bool s_news_prepend_pending;  /* fresh batch fired, prepend on arrival */
static bool s_news_prepend_jump;     /* tap New: land on the new #1 */
static bool s_news_retry_prepend;    /* Retry replays a prepend, not a replace */
static bool s_news_retry_append;
static int s_news_topup_attempts = 0; /* chain cap per open (dup replies) */
static int64_t s_news_archive_epoch = 0; /* last fresh batch landed */
/* Two-lane read state (Harry: RSS read/not-read, Dash News
 * content): headline hashes in read order, persisted on SD.
 * Read lane auto-trims to the last 25 read. */
static uint32_t s_news_read_hashes[128];
static int s_news_read_count = 0;
static bool s_news_read_loaded = false;
static bool s_news_lanes_view = false;
static int s_news_topic_filter = 0;  /* PICCO_NEWS_TOPIC_* on unread lane */
static bool s_news_2min = false;     /* top-5 unread, big text (Harry) */
static int s_news_2min_left = 0;
static int s_news_lane_offset = 0;
static int s_news_lane_map[18];   /* lane slot -> article index */
static int news_unread_badge(void);
static void news_set_page(int page);
#define NEWS_ARCHIVE_MAX 65536
#define NEWS_HISTORY_MAX 4
struct NewsHist { char *body; int page; };
static NewsHist s_news_hist[NEWS_HISTORY_MAX];
static int s_news_hist_count = 0;
static int s_news_resume_page = 0;
static bool s_news_expect_new = false;
static bool s_news_adopting = false;
static uint32_t s_news_old_hash = 0;
static uint32_t s_news_live_seen_hash = 0;  /* live body already consumed */
static bool s_news_state_loaded = false;
static const char *const NEWS_GRID[20] = {
    "Local", "World", "Canada", "Tech", "Manga",
    "Anime", "Sports", "Stocks", "Science", "Weather",
    "Comics", "Games", "Movies", "Music", "Travel",
    "Health", "Categories", "New", "Read-more", "Related",
};
static char s_news_headline[72];
static char s_news_sugg[8][48];
static int s_news_sugg_count = 0;
static void news_grid_action(int idx);
static const char *news_body_and_options(const char *reply, bool done,
                                         bool ask_defaults = false);
static int s_set_focus = 0;
static int s_safe_focus = 0;   /* safe-mode row focus for the side buttons */

/* Sync & Sources page, and auto-sync. */
static const int SRC_PER_PAGE = 6;
static int s_sync_focus = 0;        /* -1 Back, 0 Sync now, 1 Auto-sync, 2.. the rows */
static int s_src_offset = 0;        /* first source row on the page */
static uint8_t s_autosync = 1;      /* 0 off, 1 hourly (default), 2 every 3 h, 3 every 6 h */
static int64_t s_next_auto_us = 15000000;   /* first look ~15 s after start: Wi-Fi joins first */
static uint32_t s_sync_seq_seen = 0;
static uint32_t s_src_seq_seen = 0;
static int s_sleep_ticks = 0;
static volatile bool s_sleep_req = false;
static volatile bool s_sleeping = false;   /* sleep screen on its way: ask once */
static int64_t s_ota_wait_until_us = 0;   /* HUB_SLEEP OTA wait cap; reset per sleep attempt */
static int64_t s_writer_wait_since = 0;   /* HUB_SLEEP writer wait cap; per attempt */

/* Toast: a short message at the bottom of any Hub page. */
static char s_toast[64];
static int64_t s_toast_until_us = 0;
/* Heavy network jobs (sync / store / comics / dash / MangaDex) each
 * spin a TLS stack; run together they exhaust internal/DMA RAM
 * (Harry's 1f22d67 log: heap min 2K, DMA under the 16K the link
 * needs, Apps tap rebooted in the catalog refresh). One at a time:
 * user starts get a "busy" toast instead of a concurrent TLS. */
static void toast(const char *msg);
static volatile bool s_offline_comics_busy = false;
static const char * heavy_busy_what(void)
{
    picco_sync_status_t sy = {};
    picco_sync_get_status(&sy);
    if (sy.running) return "Sync";
    picco_store_status_t st = {};
    picco_store_get_status(&st);
    if (st.busy) return "Store";
    if (s_md_busy || s_md_downloading) return "MangaDex";
    if (s_opds_busy) return "Catalog";
    if (s_comic_busy || s_offline_comics_busy) return "Comics";
    if (s_reddit_busy) return "Reddit";
    if (picco_ai_busy()) return "Ask dash";
    if (picco_apicards_busy()) return "Cards";
    if (picco_briefing_busy()) return "Briefing";
    if (picco_heavy_owner() != PICCO_HEAVY_NONE)
        return picco_heavy_name(picco_heavy_owner());
    if (picco_glasses_busy()) return "Glasses";
    if (muse_ble_remote_on()) return "BT Remote";
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    if (ms.busy) return "dash";
    return nullptr;
}
static bool heavy_gate(const char *self)
{
    const char *what = heavy_busy_what();
    if (!what || (self && strcmp(what, self) == 0)) return true;
    char msg[64];
    snprintf(msg, sizeof(msg), "Busy: %s running - try again in a bit", what);
    toast(msg);
    return false;
}

/* Start a full sync from a tap, saying why not when it refuses:
 * the old if/else toasted "Syncing" over the busy toast when the
 * heavy gate said no, and called every refusal "already running"
 * (USB drive on and out-of-memory included). */
static void start_sync_toast(const char *ok_msg)
{
    if (picco_usbdrive_state() != PICCO_USBDRIVE_OFF) {
        toast("USB drive is on: eject it first");
        return;
    }
    if (!heavy_gate("Sync")) return;   /* gate toasted who is busy */
    esp_err_t err = picco_sync_start();
    toast(err == ESP_OK ? ok_msg
          : err == ESP_ERR_NO_MEM ? "Out of memory - try again in a bit"
                                  : "A sync is already running");
}

static void toast(const char *msg)
{
    strlcpy(s_toast, msg, sizeof(s_toast));
    s_toast_until_us = esp_timer_get_time() + 2500000;
    request_draw();
}

/* Low-battery warnings (muse_battery.c policy, input task). The LVGL
 * home that normally shows these isn't linked in the FreeInk UI, so
 * without this override the 10% warning and the clean-shutdown word
 * were silent on Picco. */
extern "C" void muse_ui_notify_low_battery(int pct, muse_battery_level_t level)
{
    if (level == MUSE_BATTERY_LEVEL_CRITICAL)
        toast("Battery empty - turning off");
    else if (level == MUSE_BATTERY_LEVEL_WARN10) {
        char msg[48];
        snprintf(msg, sizeof(msg), "Low battery: %d%% - plug in soon",
                 pct < 0 ? 0 : pct > 100 ? 100 : pct);
        toast(msg);
    }
}

/* dash, the Picco's ink-drop pet (an original character). */
enum PetMood { PET_IDLE, PET_BLINK, PET_HAPPY, PET_SLEEPY, PET_THINK, PET_DREAM };
static PetMood pet_mood(void);
static void draw_pet(Screen &screen, int x, int y, int u, PetMood m);
static void draw_dash_cute(Screen &screen, int x, int y, int u, PetMood m);
static void draw_dash_hero(Screen &screen, int x, int y, int u, PetMood m);
static void draw_tile3d(Screen &screen, Rect r, bool pressed, int seed);
static int draw_status(Screen &screen, int right);
static void draw_icon(Screen &screen, int x, int y, const uint8_t *icon, bool white);
static void draw_icon_big(Screen &screen, int x, int y, int size, const uint8_t *icon, bool white);
static void name_without_ext(const char *name, char *out, size_t cap);
static void run_assist(int i);
static int s_pet_frame = 0;
/* Advance dash's animation frame, wrapping seamlessly (1000008 is a
 * multiple of every cycle that reads it: bob 2, blink 3, form 6,
 * pose/sparkle 8) so fr*22-style scene math can never overflow. */
static void pet_frame_advance(void)
{
    if (++s_pet_frame >= 1000008) s_pet_frame = 0;
}
static int64_t s_pet_next_us = 0;
/* SD animation pack (/sdcard/dash-anim/<pack>/NNN.png), streamed one
 * frame at a time; empty name = vector dash. Own NVS key. */
static char s_anim_pack[PICCO_ANIM_NAME_MAX];
static char s_anim_packs[PICCO_ANIM_MAX_PACKS][PICCO_ANIM_NAME_MAX];
static int s_anim_pack_count = -1;          /* -1 = not scanned yet */
enum { ANIM_FRAME_NAME_MAX = 24 };
struct AnimFrame { int no; char name[ANIM_FRAME_NAME_MAX]; };
static AnimFrame *s_anim_frames;            /* PSRAM, sorted, real filenames kept:
                                               any zero-padding (0001.png) works */
static int s_anim_frame_count = 0;
static picco_anim_cfg_t s_anim_cfg = {2, PICCO_ANIM_LOOP};
static char s_anim_loaded[PICCO_ANIM_NAME_MAX];
static int64_t s_anim_start_us = 0;
static uint8_t *s_anim_bw1;                 /* PSRAM cached frame bitmap */
static int s_anim_bw1_frame = -1, s_anim_bw1_w = 0, s_anim_bw1_h = 0;
static int s_anim_failed_frame = -1;        /* don't re-decode a bad frame every tick */
static char s_anim_bw1_pack[PICCO_ANIM_NAME_MAX];
static int s_streak = 0;        /* days in a row with reading */
static int effective_streak(void);  /* 0 once a day has been missed */
static void dash_award_read_day(void);  /* Dash World XP for a reading day */
static uint32_t s_last_read_day = 0;
static bool s_pair_face = false;   /* the face is up for a pairing prompt */
static HubPage s_open_target = HUB_TEXT_READ;
static int s_open_frame = 0;
static bool s_living_wake = false;  /* woke on the sleep timer: redraw the pet, sleep again */

/* Cover thumbnails for the Books / Manga grid, made a few per tick. */
static const int THUMB_W = 126, THUMB_H = 168;
static const size_t THUMB_BYTES = (size_t)((126 + 7) / 8) * 168;
static uint8_t *s_thumb[PICCO_LIST_MAX];
static uint8_t s_thumb_state[PICCO_LIST_MAX];   /* 0 not tried, 1 ready, 2 none */

static void clear_thumbs(void)
{
    for (int i = 0; i < PICCO_LIST_MAX; ++i) {
        free(s_thumb[i]);
        s_thumb[i] = nullptr;
        s_thumb_state[i] = 0;
    }
}

static void begin_sleep(void);
static void go_home(void);
static void endcard_action(int row);
static void endcard_show(bool manga);
static int build_recent_favorites(void);   /* merged Favorites + Recent list into s_items */
static bool md_cancel_if_downloading(void);   /* MangaDex download: nav cancels */
extern "C" bool picco_ui_sleep_blocked(void);
static void go_back(void);
static void activate_setting(int row, bool reverse = false);
static void note_reading_today(void);

static const freeink::ui::KeyboardLayout &kb_layout_for_frame()
{
    s_kb_layout = &freeink::ui::builtinKeyboardLayout(s_kb_entry.layout, s_kb_entry.shifted,
                                                      s_kb_entry.symbols, false);
    return *s_kb_layout;
}

static void save_ui_state(void);
static void stats_flush_if_dirty(void);

/* Online = the station has an IP. Asking the driver for the AP while it isn't
 * associated logs a warning each time, so only ask once there's an address. */
static bool wifi_online(char *ssid, size_t cap)
{
    if (ssid && cap) ssid[0] = '\0';
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip = {};
    if (!n || esp_netif_get_ip_info(n, &ip) != ESP_OK || ip.ip.addr == 0) return false;
    if (ssid && cap) {
        wifi_ap_record_t ap = {};
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            /* ap.ssid is 32 bytes, not NUL-terminated at full length:
             * strlcpy would read on into the BSSID. */
            size_t sl = strnlen((const char *)ap.ssid, sizeof(ap.ssid));
            if (sl >= cap) sl = cap - 1;
            memcpy(ssid, ap.ssid, sl); ssid[sl] = '\0';
        }
    }
    return true;
}

/* Auto/quiet sync only on known (saved) Wi-Fi (Harry QOL): a café
 * network never triggers background downloads. Manual Sync is free. */
static bool wifi_known(void)
{
    char ssid[33];
    if (!wifi_online(ssid, sizeof(ssid)) || !ssid[0]) return false;
    muse_wifi_saved_t saved[MUSE_WIFI_SAVED_MAX];
    int n = muse_wifi_saved(saved, MUSE_WIFI_SAVED_MAX);
    if (n < 0) n = 0;
    if (n > MUSE_WIFI_SAVED_MAX) n = MUSE_WIFI_SAVED_MAX;
    const char *names[MUSE_WIFI_SAVED_MAX];
    for (int i = 0; i < n; i++) names[i] = saved[i].ssid;
    return picco_qol_wifi_known(ssid, names, n);
}
static void apply_orientation(void);   /* horizontal reading, below */

static void enter_page(HubPage p)
{
    s_quick = false;
    s_endcard = false;
    s_page = p;
    apply_orientation();
    navigation_changed();
    request_draw();
    save_ui_state();
}

/* Counts must match the card (Harry: 700+ synced, saw 6/4/35).
 * Top-level-only counting hid every chapter inside a series folder.
 * News = article files, Books = book files (recursive), Manga =
 * chapters (series subfolders + loose chapter files/folders). */
/* Manga chapters at any nesting (Harry reorganized Drive into
 * subfolders): a folder holding page images (or a .cbz file) is one
 * chapter; category/series/volume folders recurse. Counting by fixed
 * depth either hid nested chapters or counted pages. */
static bool dir_has_pages(const char *path)
{
    DIR *d = opendir(path);
    if (!d) return false;
    struct dirent *e;
    bool found = false;
    while ((e = readdir(d)) != NULL) {
        size_t nl = strlen(e->d_name);
        if (nl > 4 && (strcasecmp(e->d_name + nl - 4, ".jpg") == 0 ||
                       strcasecmp(e->d_name + nl - 4, ".png") == 0 ||
                       strcasecmp(e->d_name + nl - 4, ".bmp") == 0 ||
                       (nl > 5 && strcasecmp(e->d_name + nl - 5, ".jpeg") == 0))) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}
static int count_manga_chapters(const char *path, int depth, int *budget)
{
    DIR *d = opendir(path);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    char child[224];
    while ((e = readdir(d)) != NULL && *budget > 0) {
        if (e->d_name[0] == '.') continue;
        size_t nl = strlen(e->d_name);
        if (nl > 5 && strcmp(e->d_name + nl - 5, ".part") == 0) continue;
        (*budget)--;
        if (snprintf(child, sizeof(child), "%s/%s", path, e->d_name) >=
            (int)sizeof(child))
            continue;   /* truncated path would stat/count the wrong entry */
        struct stat st;
        if (stat(child, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (dir_has_pages(child)) n++;
            else if (depth > 0) n += count_manga_chapters(child, depth - 1, budget);
            else n++;   /* too deep to peek further: count the folder */
        } else if (nl > 4 && (strcasecmp(e->d_name + nl - 4, ".cbz") == 0 ||
                              strcasecmp(e->d_name + nl - 4, ".zip") == 0)) {
            n++;
        }
    }
    closedir(d);
    return n;
}
/* Budget is shared across the whole walk (pointer, like
 * count_manga_chapters): by value, every subfolder got a fresh
 * 4096 and a many-folder library could scan for a very long time
 * on the UI task. */
static int count_recursive(const char *path, int depth, int *budget)
{
    DIR *d = opendir(path);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    char child[224];
    while ((e = readdir(d)) != NULL && *budget > 0) {
        if (e->d_name[0] == '.') continue;
        size_t nl = strlen(e->d_name);
        if (nl > 5 && strcmp(e->d_name + nl - 5, ".part") == 0) continue;
        (*budget)--;
        if (snprintf(child, sizeof(child), "%s/%s", path, e->d_name) >=
            (int)sizeof(child))
            continue;   /* truncated path would stat/count the wrong entry */
        struct stat st;
        if (stat(child, &st) != 0) continue;
        bool is_dir = S_ISDIR(st.st_mode);
        if (is_dir && depth > 0) n += count_recursive(child, depth - 1, budget);
        else if (picco_lib_listable(e->d_name, is_dir)) n++;
        /* cover.jpg/Thumbs.db/.part are not books/articles */
    }
    closedir(d);
    return n;
}

/* ─── Library index + journal (slices 1d/1e) ─────────────────────────
 * library.idx is rebuilt by sync; journal.txt is the durable read
 * state. Load once, cache by file size+mtime, merge the journal, and
 * let counts / Fav-Recent / Search / read lanes read from it. Every
 * consumer falls back to the old card scan when no index exists. */
static uint8_t *s_idx_buf;                 /* PSRAM, serialized index */
static picco_libidx_rec_t *s_idx_recs;     /* PSRAM, journal-merged */
static picco_libidx_view_t s_idx_view;
static size_t s_idx_n;
static int64_t s_idx_stamp;                /* size<<32 | mtime */
static int64_t s_idx_jstamp, s_idx_fstamp; /* journal/favorites stamps */
static bool s_idx_ok;
static int s_idx_books, s_idx_manga, s_idx_finished, s_idx_fav;

/* One favorites.txt line into buf[192]; false at EOF. An over-long
 * line is consumed whole and returned empty: fgets alone split it,
 * and the tail parsed as a second (wrong) pinned path. */
static bool fav_line_read(FILE *f, char *buf, size_t cap)
{
    if (!fgets(buf, (int)cap, f)) return false;
    size_t n = strlen(buf);
    if (n && buf[n - 1] != '\n' && !feof(f)) {
        /* Buffer filled exactly: a 191-char pin + newline is valid,
         * only a longer line is over-long. Peek one char instead of
         * discarding the exact-fit pin (which then re-appended as a
         * duplicate on every end-card tap). */
        int c = fgetc(f);
        if (c != EOF && c != '\n') {
            while ((c = fgetc(f)) != EOF && c != '\n') {}
            buf[0] = '\0';
            return true;
        }
    }
    picco_fav_line_clean(buf);   /* BOM / blanks / CRLF from USB edits */
    return true;
}

static bool index_load(void)
{
    if (!picco_sd_mounted()) { s_idx_ok = false; return false; }
    /* Crash mid-swap parks the index in .bak: read that instead of
     * degrading to a card scan until the next sync. */
    const char *idx_path = "/sdcard/.picco_state/library.idx";
    struct stat st;
    if (stat(idx_path, &st) != 0) {
        idx_path = "/sdcard/.picco_state/library.idx.bak";
        if (stat(idx_path, &st) != 0) { s_idx_ok = false; return false; }
    }
    if (st.st_size <= 0 || st.st_size > 4 * 1024 * 1024) {
        s_idx_ok = false;
        return false;
    }
    int64_t stamp = ((int64_t)st.st_size << 32) | (uint32_t)st.st_mtime;
    /* Journal/favorites changes (finish a book, pin a fav) must bust
     * the cache too, else the read lane lags until sync/reboot. */
    struct stat jst0, fst0;
    int64_t jstamp = stat(PICCO_JOURNAL_FILE, &jst0) == 0
        ? ((int64_t)jst0.st_size << 32) | (uint32_t)jst0.st_mtime : 0;
    int64_t fstamp = stat("/sdcard/.picco_state/favorites.txt", &fst0) == 0
        ? ((int64_t)fst0.st_size << 32) | (uint32_t)fst0.st_mtime : 0;
    if (s_idx_ok && stamp == s_idx_stamp && jstamp == s_idx_jstamp &&
        fstamp == s_idx_fstamp) return true;
    uint8_t *buf = (uint8_t *)heap_caps_malloc((size_t)st.st_size,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { s_idx_ok = false; return false; }
    FILE *f = fopen(idx_path, "rb");
    bool read_ok = f && fread(buf, 1, (size_t)st.st_size, f) == (size_t)st.st_size;
    if (f) fclose(f);
    picco_libidx_view_t view;
    if (!read_ok || !picco_libidx_open(buf, (size_t)st.st_size, &view)) {
        free(buf);
        s_idx_ok = false;
        ESP_LOGW("picco.hub", "library.idx unreadable: card-scan fallback");
        return false;
    }
    picco_libidx_rec_t *recs = (picco_libidx_rec_t *)heap_caps_malloc(
        (view.rec_count ? view.rec_count : 1) * sizeof(picco_libidx_rec_t),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!recs) { free(buf); s_idx_ok = false; return false; }
    memcpy(recs, view.recs, view.rec_count * sizeof(picco_libidx_rec_t));
    /* Journal merge: read lane survives sync + marker loss. */
    size_t matched = 0;
    struct stat jst;
    if (stat(PICCO_JOURNAL_FILE, &jst) == 0 && jst.st_size > 0 &&
        jst.st_size <= 4 * 1024 * 1024) {
        char *jtext = (char *)heap_caps_malloc((size_t)jst.st_size + 1,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        picco_journal_entry_t *entries = (picco_journal_entry_t *)
            heap_caps_malloc(8192 * sizeof(picco_journal_entry_t),
                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        FILE *jf = jtext ? fopen(PICCO_JOURNAL_FILE, "rb") : nullptr;
        if (jf && entries) {
            size_t rd = fread(jtext, 1, (size_t)jst.st_size, jf);
            size_t en = picco_journal_parse(jtext, rd, entries, 8192);
            matched = picco_journal_merge(recs, view.rec_count, entries, en);
            /* Compaction: journal is append-only (every open/finish);
             * past 256 KB rewrite one accumulated line per entry so
             * it never hits the parse cap and loses all read state.
             * en==8192 may be truncated by the entry cap: skip then
             * -- unless the file passes 1 MB, where never compacting
             * was a deadlock: it grew to the 4 MB read cap and ALL
             * read state vanished. Past 1 MB, keeping the 8192
             * accumulated entries beats losing everything; the
             * unseen tail is already not merging. Original stays
             * put unless the rewrite fully succeeds. */
            if (rd == (size_t)jst.st_size && jst.st_size > 256 * 1024 &&
                en > 0 && (en < 8192 || jst.st_size > 1024 * 1024)) {
                FILE *tf = fopen(PICCO_JOURNAL_FILE ".tmp", "wb");
                bool wok = tf != nullptr;
                for (size_t k = 0; wok && k < en; k++) {
                    char line[96];
                    size_t w = picco_journal_format(&entries[k], line,
                                                    sizeof(line));
                    wok = w > 0 && fwrite(line, 1, w, tf) == w;
                }
                if (tf && fclose(tf) != 0) wok = false;
                /* A stale .bak from a crashed compaction would make
                 * the FAT rename fail every time, so the journal
                 * would never compact again. */
                if (wok) remove(PICCO_JOURNAL_FILE ".bak");
                if (wok && rename(PICCO_JOURNAL_FILE,
                                  PICCO_JOURNAL_FILE ".bak") == 0) {
                    if (rename(PICCO_JOURNAL_FILE ".tmp",
                               PICCO_JOURNAL_FILE) == 0) {
                        remove(PICCO_JOURNAL_FILE ".bak");
                        struct stat nst;
                        if (stat(PICCO_JOURNAL_FILE, &nst) == 0)
                            jstamp = ((int64_t)nst.st_size << 32) |
                                     (uint32_t)nst.st_mtime;
                        ESP_LOGI("picco.hub", "journal compacted: %u entries",
                                 (unsigned)en);
                    } else {
                        rename(PICCO_JOURNAL_FILE ".bak", PICCO_JOURNAL_FILE);
                        remove(PICCO_JOURNAL_FILE ".tmp");
                    }
                } else {
                    remove(PICCO_JOURNAL_FILE ".tmp");
                }
            }
        }
        if (jf) fclose(jf);
        free(jtext);
        free(entries);
    }
    /* favorites.txt pins (chapter-end card) count as journal favs. */
    {
        FILE *ff = fopen("/sdcard/.picco_state/favorites.txt", "rb");
        if (ff) {
            char line[192];
            while (fav_line_read(ff, line, sizeof(line))) {
                if (!picco_fav_path_valid(line)) continue;
                uint32_t h = picco_libidx_path_hash(line + 8);
                for (size_t i = 0; i < view.rec_count; i++) {
                    /* Hash is only a filter: a collision (or duplicate
                     * hash) must not star a different book. */
                    if (recs[i].path_hash == h &&
                        strcmp(view.pool + recs[i].path_off, line + 8) == 0) {
                        recs[i].flags |= PICCO_LIBIDX_F_FAV;
                        break;
                    }
                }
            }
            fclose(ff);
        }
    }
    free(s_idx_buf);
    free(s_idx_recs);
    s_idx_buf = buf;
    s_idx_recs = recs;
    s_idx_view = view;
    s_idx_view.recs = recs;
    s_idx_n = view.rec_count;
    s_idx_stamp = stamp;
    s_idx_jstamp = jstamp;
    s_idx_fstamp = fstamp;
    s_idx_books = s_idx_manga = 0;
    for (size_t i = 0; i < s_idx_n; i++) {
        if (recs[i].kind == PICCO_LIB_KIND_BOOK) s_idx_books++;
        else if (recs[i].kind == PICCO_LIB_KIND_MANGA) s_idx_manga++;
    }
    size_t fin = 0, fav = 0;
    picco_journal_counts(recs, s_idx_n, &fin, nullptr, &fav);
    s_idx_finished = (int)fin;
    s_idx_fav = (int)fav;
    s_idx_ok = true;
    ESP_LOGI("picco.hub",
             "library index: %u records books=%d manga=%d finished=%d fav=%d journal-matched=%u",
             (unsigned)s_idx_n, s_idx_books, s_idx_manga, s_idx_finished,
             s_idx_fav, (unsigned)matched);
    return true;
}

/* Journal-finished lookup for a shelf path (two-lane persistence). */
static bool index_finished(const char *path)
{
    if (!s_idx_ok || !path || strncmp(path, "/sdcard/", 8) != 0) return false;
    const picco_libidx_rec_t *r =
        picco_libidx_find(&s_idx_view, picco_libidx_path_hash(path + 8));
    return r && (r->flags & PICCO_LIBIDX_F_FINISHED);
}

static void books_recent_sort(void)
{
    /* Recently-opened first is the "Recent" order, top shelf only:
     * it used to re-sort every Books list, so A-to-Z never was A-to-Z
     * (opened books jumped the queue) and series folders lost their
     * in-order listing. Open-seqs are looked up once per row: the
     * old insertion sort re-ran a linear index find for every
     * comparison (384 rows x ~3000 records = a visible freeze). */
    if (s_cur_lib != PICCO_LIB_BOOKS || s_sort != PICCO_SORT_NEWEST ||
        strcmp(s_cur_dir, "/sdcard/books") != 0 || !index_load()) return;
    static uint32_t seqs[PICCO_LIST_MAX];
    int n = s_item_count < PICCO_LIST_MAX ? s_item_count : PICCO_LIST_MAX;
    for (int i = 0; i < n; i++) {
        const picco_libidx_rec_t *r =
            strncmp(s_items[i].path, "/sdcard/", 8) == 0
                ? picco_libidx_find(&s_idx_view,
                                    picco_libidx_path_hash(s_items[i].path + 8))
                : nullptr;
        seqs[i] = r ? r->open_seq : 0;
    }
    for (int i = 1; i < n; i++) {
        picco_item_t tmp = s_items[i];
        uint32_t seq = seqs[i];
        int j = i - 1;
        while (j >= 0 && seqs[j] < seq) {
            s_items[j + 1] = s_items[j];
            seqs[j + 1] = seqs[j];
            j--;
        }
        s_items[j + 1] = tmp;
        seqs[j + 1] = seq;
    }
}

/* Badge counts: the sync-built index is the fast truth, but it
 * knows nothing about local adds/deletes (delete-all-read, a
 * MangaDex/Catalog download, files changed over USB/phone upload)
 * -- Home kept counting ghosts and missing new chapters until the
 * next sync rebuilt it. Those events force a card scan, and the
 * scanned counts stay until the index stamp moves (a sync). */
static bool s_counts_scanned = false;
static int64_t s_counts_scan_stamp = 0;
static bool s_counts_scan_mounted = false;
static int s_counts_upload_seen = 0;
static void refresh_counts(bool force_scan = false)
{
    s_counts[0] = 0; /* RSS lane removed: no news-folder scan */
    if (picco_upload_count() != s_counts_upload_seen) {
        s_counts_upload_seen = picco_upload_count();
        force_scan = true;   /* phone upload landed files */
    }
    if (s_counts_dirty) { s_counts_dirty = false; force_scan = true; }
    bool idx = index_load();
    bool mounted = picco_sd_mounted();
    if (!force_scan && picco_home_counts_keep_scan(s_counts_scanned,
                                                   s_counts_scan_stamp,
                                                   s_counts_scan_mounted,
                                                   idx, s_idx_stamp,
                                                   mounted))
        return;   /* scan stands: local change, or no index at all */
    if (!force_scan && idx && (s_idx_books || s_idx_manga)) {
        /* Stamp it scanned too: a legitimately empty shelf was
         * re-walked on every trip Home to reconfirm its zero. */
        s_counts_scanned = true;
        s_counts_scan_stamp = s_idx_stamp;
        s_counts_scan_mounted = mounted;
        s_counts[1] = s_idx_books;
        s_counts[2] = s_idx_manga;
        if (!s_counts[1]) { int b = 4096; s_counts[1] = count_recursive("/sdcard/books", 4, &b); }
        if (!s_counts[2]) { int b = 8192; s_counts[2] = count_manga_chapters("/sdcard/manga", 4, &b); }
    } else {
        { int b = 8192; s_counts[1] = count_recursive("/sdcard/books", 4, &b); }
        { int b = 8192; s_counts[2] = count_manga_chapters("/sdcard/manga", 4, &b); }
        s_counts_scanned = true;
        s_counts_scan_stamp = idx ? s_idx_stamp : 0;
        s_counts_scan_mounted = mounted;
    }
    ESP_LOGI("picco.hub", "library counts: news=%d books=%d manga-chapters=%d",
             s_counts[0], s_counts[1], s_counts[2]);
}

/* ─── Resume: where you were, kept in NVS across deep sleep and power-off ── */

static void remember_progress(void)
{
    if (s_page == HUB_TEXT_READ && picco_reader_is_open()) {
        size_t off = 0, total = 0;
        picco_reader_page_text(&off, &total);
        s_doc_pct = total ? (int)((off * 100) / total) : 0;
        if (s_doc_pct > 100) s_doc_pct = 100;
        s_doc_left_chars = total > off ? (int)(total - off) : 0;
    } else if (s_page == HUB_MANGA_READ && picco_manga_page_count() > 0) {
        s_manga_page_saved = picco_manga_current_page();
        s_doc_pct = (s_manga_page_saved + 1) * 100 / picco_manga_page_count();
        if (s_doc_pct > 100) s_doc_pct = 100;
        if (s_doc_pct < 0) s_doc_pct = 0;
    }
}

static void save_ui_state(void)
{
    stats_flush_if_dirty();   /* sleep/crash path: keep page counts */
    remember_progress();
    HubPage p = s_page;
    if (!picco_qol_resume_page((int)p)) p = HUB_HOME;
    /* Which app to reopen: synthetic type or mini-app path. Pages that
     * are not app-backed (Comics/Pet/Apps/Home/...) clear it, or a stale
     * app from an earlier sleep would reopen instead of that page.
     * BT Remote/Glasses excluded: BLE must not silently re-advertise. */
    bool app_page = p == HUB_APP ||
                    (p >= HUB_TETRIS && p <= HUB_REDDIT &&
                     p != HUB_BTREMOTE && p != HUB_GLASSES);
    if (app_page && s_apps_focus >= 0 && s_apps_focus < s_app_count)
        strlcpy(s_resume_app, s_apps[s_apps_focus].path[0]
                ? s_apps[s_apps_focus].path : s_apps[s_apps_focus].type,
                sizeof(s_resume_app));
    else
        s_resume_app[0] = '\0';
    nvs_handle_t h;
    if (nvs_open("picco_ui", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, "page", (uint8_t)p);
    nvs_set_u8(h, "lib", (uint8_t)s_cur_lib);
    nvs_set_str(h, "dir", s_cur_dir);
    nvs_set_i16(h, "lfocus", (int16_t)s_list_focus);
    nvs_set_u8(h, "hfocus", (uint8_t)s_home_focus);
    nvs_set_str(h, "doc", s_doc_path);
    nvs_set_str(h, "title", s_doc_title);
    nvs_set_u8(h, "manga", s_doc_manga ? 1 : 0);
    nvs_set_i16(h, "mpage", (int16_t)s_manga_page_saved);
    nvs_set_i16(h, "pct", (int16_t)s_doc_pct);
    nvs_set_i32(h, "left", s_doc_left_chars);
    nvs_set_u8(h, "fl", s_fl_level);
    nvs_set_str(h, "app", s_resume_app);
    /* Books/manga view prefs (books4): Split/List/Grid + hide-read
     * reset every reboot, so Harry re-picked his view daily. */
    nvs_set_u8(h, "bview", s_books_view);
    nvs_set_u8(h, "bhide", s_books_hide_read ? 1 : 0);
    nvs_set_u8(h, "mhide", s_manga_hide_read ? 1 : 0);
    nvs_set_u8(h, "mcomp", s_manga_compact ? 1 : 0);
    nvs_commit(h);
    nvs_close(h);
}

/* Set while a document opens; survives a crash's restart (not a power-on: hence the magic).
 * Found set at start-up, the last open crashed: that document isn't reopened. */
#define OPEN_GUARD_MAGIC 0x0BE11A5Du
static RTC_NOINIT_ATTR uint32_t s_open_guard;

/* Covers too: a cover whose decoding crashed turns covers off until the next
 * start, and the last document is forgotten (the Continue card draws its cover). */
#define COVER_GUARD_MAGIC 0xC0E7C0E7u
static bool s_covers_off = false;
static esp_err_t guarded_cover(const char *path, bool is_dir, uint8_t *bw1, int w, int h)
{
    if (s_covers_off) return ESP_ERR_NOT_SUPPORTED;
    s_open_guard = COVER_GUARD_MAGIC;
    esp_err_t err = picco_fmt_cover_bw1(path, is_dir, bw1, w, h);
    s_open_guard = 0;
    return err;
}

/* A manga page, drawn under the same guard: a page that crashes the Picco isn't
 * reopened at start-up either. */
static uint8_t *s_manga_bw1;       /* the page on screen, 480x800 BW1 (PSRAM) */
static bool s_manga_bw1_ok = false;
static bool s_manga_zoom = false;  /* twice the size, a quarter at a time */
static int s_zoom_q = 0;           /* legacy quarter (pan order) */
static int s_zoom_cx = 500, s_zoom_cy = 500;  /* zoom centre, permille */
static bool s_rmenu = false;       /* the in-book menu (swipe down from the top) */

/* Horizontal reading lives only on the text reader page (books and
 * news): every other page, the in-book menu and sleep restore the
 * upright 480x800 frame, so no other layout ever sees 800x480.
 * Side buttons and tap zones already turn pages either way. */
static void apply_orientation(void)
{
    set_landscape(s_landscape_read && s_page == HUB_TEXT_READ && !s_rmenu &&
                  !s_quick && !s_endcard);
}
static int64_t s_hint_until_us = 0;   /* "how to turn pages" shows until then */
/* Next/prev pages decoded ahead of time: a big PNG takes seconds to decode,
 * and taps queued behind that decode feel like dead buttons. */
static uint8_t *s_manga_cache[2];       /* [0] = page-1, [1] = page+1 */
static int s_manga_cache_page[2] = {-1, -1};
/* Cache entries are keyed by page number only, so they must die with
 * the chapter: reopening another series at a coincident page number
 * showed the previous series' page. Generation bumps on every manga
 * open attempt; the prefetch task publishes only for its own. */
static volatile int s_manga_gen = 0;
static int s_manga_cache_gen[2] = {-1, -1};
static volatile bool s_manga_prefetch_busy = false;
/* Slot ownership: the prefetch task decodes INTO a slot while the UI
 * may memcpy the other one out. The old all-or-nothing busy flag
 * meant a quick turn never used the cache at all -- it waited for
 * the prefetch decode of that very page (manga_lock), then decoded
 * it again. Writing flags + a mutex held only for claim/publish/
 * memcpy (never across a decode) make the finished slot usable. */
static bool s_manga_cache_writing[2] = {false, false};
static StaticSemaphore_t s_manga_cache_mu_buf;
static SemaphoreHandle_t s_manga_cache_mu;
static void manga_cache_lock(void)
{
    if (!s_manga_cache_mu)
        s_manga_cache_mu = xSemaphoreCreateMutexStatic(&s_manga_cache_mu_buf);
    if (s_manga_cache_mu) xSemaphoreTake(s_manga_cache_mu, portMAX_DELAY);
}
static void manga_cache_unlock(void)
{
    if (s_manga_cache_mu) xSemaphoreGive(s_manga_cache_mu);
}

static void manga_prefetch_task(void *arg)
{
    int page = (int)(intptr_t)arg;
    int gen = s_manga_gen;
    /* Next page first: forward is how Harry reads, and the prev
     * decode used to sit in front of the page he was about to tap. */
    static const int order[2] = {1, 0};
    for (int o = 0; o < 2; ++o) {
        int i = order[o];
        if (gen != s_manga_gen) break;   /* chapter changed under us */
        int want = page + (i ? 1 : -1);
        if (want < 0 || want >= picco_manga_page_count()) {
            manga_cache_lock();
            s_manga_cache_page[i] = -1;
            manga_cache_unlock();
            continue;
        }
        if (!s_manga_cache[i]) s_manga_cache[i] = (uint8_t *)heap_caps_malloc(60 * 800, MALLOC_CAP_SPIRAM);
        if (!s_manga_cache[i]) {
            manga_cache_lock();
            s_manga_cache_page[i] = -1;
            manga_cache_unlock();
            continue;
        }
        manga_cache_lock();
        if (s_manga_cache_page[i] == want && s_manga_cache_gen[i] == gen) {
            manga_cache_unlock();   /* already warm: don't re-decode */
            continue;
        }
        s_manga_cache_page[i] = -1;
        s_manga_cache_writing[i] = true;
        manga_cache_unlock();
        esp_err_t err = picco_manga_prefetch_bw1(want, s_manga_cache[i]);
        manga_cache_lock();
        s_manga_cache_writing[i] = false;
        if (err == ESP_OK && gen == s_manga_gen) {
            s_manga_cache_gen[i] = gen;
            s_manga_cache_page[i] = want;
        }
        manga_cache_unlock();
    }
    s_manga_prefetch_busy = false;
    vTaskDelete(NULL);
}


/* Zoom remembered per series: .picco_state/zoom.txt "on series-path".
 * Applied when a chapter opens (open_document manga branch). */
static void zoom_remember_series(void)
{
    if (!s_doc_path[0]) return;
    char series[192];
    strlcpy(series, s_doc_path, sizeof(series));
    char *slash = strrchr(series, '/');
    if (slash) *slash = '\0';
    /* A shelf-level chapter's parent is the whole manga shelf:
     * keying zoom on it would zoom every series. Key the chapter
     * itself instead. */
    if (strcmp(series, "/sdcard/manga") == 0 ||
        strcmp(series, "/sdcard/books") == 0)
        strlcpy(series, s_doc_path, sizeof(series));
    mkdir("/sdcard/.picco_state", 0777);
    FILE *f = fopen("/sdcard/.picco_state/zoom.txt.tmp", "w");
    if (!f) return;
    bool ok = fprintf(f, "%d %s\n", s_manga_zoom ? 1 : 0, series) >= 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove("/sdcard/.picco_state/zoom.txt.tmp"); return; }
    remove("/sdcard/.picco_state/zoom.txt.bak");
    if (rename("/sdcard/.picco_state/zoom.txt",
               "/sdcard/.picco_state/zoom.txt.bak") == 0) {
        if (rename("/sdcard/.picco_state/zoom.txt.tmp",
                   "/sdcard/.picco_state/zoom.txt") == 0)
            remove("/sdcard/.picco_state/zoom.txt.bak");
        else {
            rename("/sdcard/.picco_state/zoom.txt.bak",
                   "/sdcard/.picco_state/zoom.txt");
            remove("/sdcard/.picco_state/zoom.txt.tmp");
        }
    } else if (rename("/sdcard/.picco_state/zoom.txt.tmp",
                      "/sdcard/.picco_state/zoom.txt") != 0) {
        remove("/sdcard/.picco_state/zoom.txt.tmp");
    }
}
static void zoom_apply_series(const char *chapter_path)
{
    /* Never re-enter zoom after a crash/safe boot: a zoom crash
     * remembered per-series looped Harry into safe mode. */
    if (picco_safemode_active() || picco_safemode_bad_boots() > 0) {
        s_manga_zoom = false;
        remove("/sdcard/.picco_state/zoom.txt");
        return;
    }
    /* Default fit: zoom is per-series, so a series with no saved
     * zoom must not inherit the previous series' zoom. */
    s_manga_zoom = false;
    FILE *f = fopen("/sdcard/.picco_state/zoom.txt", "r");
    if (!f) return;
    int on = 0, used = 0;
    char line[224];
    if (fgets(line, sizeof(line), f) &&
        (strchr(line, '\n') || feof(f)) &&   /* over-long line: no match */
        sscanf(line, "%d %n", &on, &used) == 1 && used > 0 &&
        (on == 0 || on == 1)) {
        char *series = line + used;
        series[strcspn(series, "\r\n")] = '\0';
        if (picco_manga_zoom_key_matches(series, chapter_path)) {
            s_manga_zoom = on != 0;
            s_zoom_q = 0;
            s_zoom_cx = 750; s_zoom_cy = 250;
        }
    }
    fclose(f);
}
static esp_err_t show_manga_page(int page)
{
    if (!s_manga_bw1) s_manga_bw1 = (uint8_t *)heap_caps_malloc(60 * 800, MALLOC_CAP_SPIRAM);
    if (!s_manga_bw1) return ESP_ERR_NO_MEM;
    esp_err_t err = ESP_FAIL;
    if (!s_manga_zoom) {
        /* A finished slot is usable even while the other decodes:
         * claim + memcpy under the cache mutex, which the prefetch
         * task holds only to mark writing/publish. */
        manga_cache_lock();
        for (int i = 0; i < 2 && err != ESP_OK; ++i) {
            if (!s_manga_cache_writing[i] &&
                s_manga_cache_page[i] == page &&
                s_manga_cache_gen[i] == s_manga_gen && s_manga_cache[i]) {
                memcpy(s_manga_bw1, s_manga_cache[i], 60 * 800);
                s_manga_cache_page[i] = -1;
                err = ESP_OK;
            }
        }
        manga_cache_unlock();
        if (err == ESP_OK) picco_manga_set_current(page);
    }
    if (err != ESP_OK) {
        s_open_guard = OPEN_GUARD_MAGIC;
        err = s_manga_zoom ? picco_manga_render_bw1_zoom_xy(page, s_manga_bw1, s_zoom_cx, s_zoom_cy)
                           : picco_manga_render_bw1_zoom(page, s_manga_bw1, -1);
        s_open_guard = 0;
    }
    if (err != ESP_OK && s_manga_zoom) {
        /* Zoom failed: drop to fit and forget it, page still shows. */
        s_manga_zoom = false;
        zoom_remember_series();
        toast("Zoom unavailable - fit page");
        err = picco_manga_render_bw1_zoom(page, s_manga_bw1, -1);
    }
    s_manga_bw1_ok = err == ESP_OK;
    ESP_LOGI("picco.hub", "manga page %d %s psram %uK int %uK",
             page, esp_err_to_name(err),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    /* Partial refresh per turn; the area-weighted clean budget handles ghosting. */
    request_draw();
    if (!s_manga_zoom && !s_manga_prefetch_busy &&
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > 1500000) {
        s_manga_prefetch_busy = true;
        if (!picco_task_spawn(manga_prefetch_task, "picco_manga_pf", 12288, (void *)(intptr_t)page, 2))
            s_manga_prefetch_busy = false;
    }
    return err;
}

/* Smart prefetch: decode-warm the next 3 chapters' first pages while
 * Harry reads this one; if fewer than 3 remain on card, kick a sync
 * (known Wi-Fi only) so new chapters land before he runs out. */
static volatile bool s_ch_prefetch_busy = false;
struct ChPrefetch { char paths[3][192]; int n; };
static void chapter_prefetch_task(void *arg)
{
    ChPrefetch *job = (ChPrefetch *)arg;
    uint8_t *buf = (uint8_t *)heap_caps_malloc(THUMB_BYTES, MALLOC_CAP_SPIRAM);
    int ok = 0;
    for (int i = 0; buf && i < job->n; i++)
        if (picco_fmt_cover_bw1(job->paths[i], true, buf, THUMB_W, THUMB_H) == ESP_OK) ok++;
    ESP_LOGI("picco.hub", "prefetch next chapters: %d/%d warm", ok, job->n);
    free(buf);
    free(job);
    s_ch_prefetch_busy = false;
    vTaskDelete(NULL);
}
static void prefetch_next_chapters(void)
{
    if (s_ch_prefetch_busy || s_cur_lib != PICCO_LIB_MANGA) return;
    /* Only warm siblings: from Fav/Recent/Search the next folders
     * are other series, not the next chapters. In lane view
     * s_cur_dir is the series folder = the chapter's parent. */
    {
        char parent[192];
        strlcpy(parent, s_doc_path, sizeof(parent));
        char *sl = strrchr(parent, '/');
        if (sl) *sl = '\0';
        if (strcmp(parent, s_cur_dir) != 0) return;
    }
    int cur = -1;
    for (int i = 0; i < s_item_count; i++)
        if (strcmp(s_items[i].path, s_doc_path) == 0) { cur = i; break; }
    if (cur < 0) return;
    bool *dirs = (bool *)heap_caps_malloc(s_item_count > 0 ? s_item_count : 1, MALLOC_CAP_SPIRAM);
    if (!dirs) return;
    for (int i = 0; i < s_item_count; i++) dirs[i] = s_items[i].is_dir;
    int pick[3];
    int n = picco_qol_prefetch_next(cur, dirs, s_item_count, 3, pick);
    free(dirs);
    /* No awake auto-sync (Harry): quiet wake fetches what's new. */
    if (n == 0) return;
    ChPrefetch *job = (ChPrefetch *)heap_caps_calloc(1, sizeof(ChPrefetch), MALLOC_CAP_SPIRAM);
    if (!job) return;
    job->n = n;
    for (int i = 0; i < n; i++) strlcpy(job->paths[i], s_items[pick[i]].path, 192);
    s_ch_prefetch_busy = true;
    if (!picco_task_spawn(chapter_prefetch_task, "picco_ch_pf", 12288, job, 2)) {
        s_ch_prefetch_busy = false;
        free(job);
    }
}
static bool open_document_inner(const char *path, bool manga_dir, int manga_page, bool show_now);

/* Async book open (Harry: a synced EPUB froze the Picco, no loading sign).
 * Conversion + parse used to run on the UI task before the opening screen
 * ever drew. Now a worker does only picco_reader_open_text(); the loading
 * dash animates on HUB_OPENING and hub_tick finishes the open (or reports
 * the error and returns) on the UI task. News flips and resume stay sync. */
static volatile bool s_open_busy = false;
static volatile bool s_open_done = false;
static esp_err_t s_open_err = ESP_OK;
static char s_open_path[192];
static char s_open_prev_title[64];
static HubPage s_open_return = HUB_HOME;
static int64_t s_open_started_us = 0;
static bool s_open_loading = false;   /* HUB_OPENING is loading, not the fan transition */

static void open_worker(void *)
{
    s_open_guard = OPEN_GUARD_MAGIC;
    s_open_err = picco_reader_open_text(s_open_path);
    s_open_guard = 0;
    s_open_done = true;   /* publish last; hub_tick picks it up */
    request_draw();
    picco_task_exit();
}

static bool start_async_open(const char *path)
{
    if (s_open_busy) { toast("Still opening your book"); return true; }
    strlcpy(s_open_path, path, sizeof(s_open_path));
    strlcpy(s_open_prev_title, s_doc_title, sizeof(s_open_prev_title));
    const char *slash = strrchr(path, '/');
    strlcpy(s_doc_title, slash ? slash + 1 : path, sizeof(s_doc_title));
    s_open_return = (s_page == HUB_OPENING || s_page == HUB_SLEEP || s_page == HUB_BOOT) ? HUB_HOME : s_page;
    s_open_done = false;
    s_open_err = ESP_OK;
    s_open_busy = true;
    if (!picco_task_spawn(open_worker, "picco_open", 10240, nullptr, 3)) {
        s_open_busy = false;
        strlcpy(s_doc_title, s_open_prev_title, sizeof(s_doc_title));
        return false;   /* caller falls back to the old synchronous open */
    }
    s_open_loading = true;
    s_open_frame = 0;
    s_open_started_us = esp_timer_get_time();
    s_page = HUB_OPENING;
    navigation_changed();
    request_draw();
    return true;
}

/* Open a document; manga_page < 0 = resume saved .mpos page,
 * >= 0 = explicit page (chapter jump / fresh download). */
static bool open_document(const char *path, bool manga_dir, int manga_page, bool show_now)
{
    if (show_now && !manga_dir && !picco_fmt_is_cbz(path) &&
        strncmp(path, "/sdcard/news/", 13) != 0 && start_async_open(path))
        return true;   /* accepted: hub_tick lands in the reader or reports why not */
    s_open_guard = OPEN_GUARD_MAGIC;
    bool ok = open_document_inner(path, manga_dir, manga_page, show_now);
    s_open_guard = 0;
    return ok;
}


/* Font memory per book: /sdcard/.picco_state/fontmap.txt lines
 * "size font path". Applied on open, saved on reader-menu A-/A+. */
/* Strict line parse: sscanf %d overflowed on a torn digit run, and a
 * truncated path could match a different book. */
static bool fontmap_parse(char *line, int *sz, int *fo, const char **path_out)
{
    const char *p = line;
    int v[2];
    for (int k = 0; k < 2; k++) {
        if (*p < '0' || *p > '9') return false;
        int val = 0;
        while (*p >= '0' && *p <= '9') {
            val = val * 10 + (*p++ - '0');
            if (val > 99) return false;
        }
        v[k] = val;
        if (*p != ' ' && *p != '\t') return false;
        while (*p == ' ' || *p == '\t') p++;
    }
    if (v[0] > 5 || v[1] > 1 || !*p) return false;
    *sz = v[0];
    *fo = v[1];
    *path_out = p;
    return true;
}
/* One line, CRLF stripped; over-long lines are consumed whole and
 * flagged (their tail must never parse as a second entry). */
static bool fontmap_read_line(FILE *f, char *line, size_t cap, bool *overlong)
{
    *overlong = false;
    if (!fgets(line, (int)cap, f)) return false;
    size_t n = strlen(line);
    if (n == cap - 1 && n > 0 && line[n - 1] != '\n') {
        int c = fgetc(f);
        if (c != EOF && c != '\n') {
            *overlong = true;
            while ((c = fgetc(f)) != EOF && c != '\n') {}
            return true;
        }
    }
    line[strcspn(line, "\r\n")] = '\0';
    return true;
}
static void fontmap_apply(const char *path)
{
    if (!path || !path[0]) return;
    FILE *f = fopen("/sdcard/.picco_state/fontmap.txt", "r");
    if (!f) return;
    char line[256];
    bool overlong;
    for (int scanned = 0; scanned < 8192 &&
         fontmap_read_line(f, line, sizeof(line), &overlong); scanned++) {
        int sz, fo;
        const char *lp;
        if (!overlong && fontmap_parse(line, &sz, &fo, &lp) &&
            strcmp(lp, path) == 0) {
            s_cfg.size = (uint8_t)sz;
            s_cfg.font = (uint8_t)fo;
            break;
        }
    }
    fclose(f);
}
static void fontmap_save(const char *path)
{
    /* A path that cannot fit a line whole would never match on apply
     * and its tail could parse as another book's entry. */
    if (!path || !path[0] || strlen(path) > 240) return;
    mkdir("/sdcard/.picco_state", 0777);
    /* rewrite without this path, then append (bounded: 128 lines,
     * newest kept — the old code kept the first 127 and dropped the
     * rest, and kept malformed/duplicate lines forever) */
    char (*keep)[256] = (char (*)[256])heap_caps_malloc(128 * 256, MALLOC_CAP_SPIRAM);
    if (!keep) return;
    int n = 0;
    FILE *f = fopen("/sdcard/.picco_state/fontmap.txt", "r");
    if (f) {
        char line[256];
        bool overlong;
        for (int scanned = 0; scanned < 8192 &&
             fontmap_read_line(f, line, sizeof(line), &overlong); scanned++) {
            int sz, fo;
            const char *lp;
            if (overlong || !fontmap_parse(line, &sz, &fo, &lp)) continue;
            if (strcmp(lp, path) == 0) continue;
            for (int i = 0; i < n; i++) {   /* dedupe: newest wins */
                int s2, f2;
                const char *p2;
                if (fontmap_parse(keep[i], &s2, &f2, &p2) &&
                    strcmp(p2, lp) == 0) {
                    memmove(keep[i], keep[i + 1], (size_t)(n - i - 1) * 256);
                    n--;
                    break;
                }
            }
            if (n == 127) {
                memmove(keep[0], keep[1], 126 * 256);
                n = 126;
            }
            if (snprintf(keep[n], 256, "%d %d %s", sz, fo, lp) < 256) n++;
        }
        fclose(f);
    }
    /* tmp + .bak swap: truncating in place lost every book's font
     * memory if power died mid-rewrite. */
    f = fopen("/sdcard/.picco_state/fontmap.txt.tmp", "w");
    if (!f) { free(keep); return; }
    bool ok = true;
    for (int i = 0; i < n && ok; i++)
        ok = fprintf(f, "%s\n", keep[i]) >= 0;
    if (ok) ok = fprintf(f, "%d %d %s\n", s_cfg.size, s_cfg.font, path) >= 0;
    if (fclose(f) != 0) ok = false;
    free(keep);
    if (!ok) { remove("/sdcard/.picco_state/fontmap.txt.tmp"); return; }
    remove("/sdcard/.picco_state/fontmap.txt.bak");
    rename("/sdcard/.picco_state/fontmap.txt",
           "/sdcard/.picco_state/fontmap.txt.bak");
    if (rename("/sdcard/.picco_state/fontmap.txt.tmp",
               "/sdcard/.picco_state/fontmap.txt") != 0)
        rename("/sdcard/.picco_state/fontmap.txt.bak",
               "/sdcard/.picco_state/fontmap.txt");
    else
        remove("/sdcard/.picco_state/fontmap.txt.bak");
}
static bool open_document_inner(const char *path, bool manga_dir, int manga_page, bool show_now)
{
    const char *slash = strrchr(path, '/');
    bool ok = false;
    if (manga_dir || picco_fmt_is_cbz(path)) {
        s_manga_gen = s_manga_gen + 1;   /* prefetch cache dies with the old chapter */
        manga_cache_lock();
        s_manga_cache_page[0] = s_manga_cache_page[1] = -1;
        manga_cache_unlock();
        ok = (manga_dir ? picco_manga_open_dir(path) : picco_manga_open_cbz(path)) == ESP_OK;
        if (ok) {
            /* Per-series zoom before the first page renders (it was
             * applied after show_manga_page, so page 1 ignored it),
             * CBZ chapters included. */
            zoom_apply_series(path);
            if (path != s_doc_path) strlcpy(s_doc_path, path, sizeof(s_doc_path));
            /* Resume (Harry: pg44 counter, Open took him to pg1):
             * open_dir/cbz already restored .mpos into the current
             * page; the old code discarded it and always showed 0
             * unless an explicit page was passed. */
            int count = picco_manga_page_count();
            int pg = manga_page >= 0 ? manga_page
                                     : picco_manga_current_page();
            if (pg < 0) pg = 0;
            if (count > 0 && pg >= count) pg = count - 1;
            ESP_LOGI("picco.hub", "manga open %s page %d/%d (%s)",
                     path, pg + 1, count,
                     manga_page >= 0 ? "explicit" : "resumed");
            s_manga_page_saved = pg;
            /* The ok-block below compares path to s_doc_path, but
             * the manga branch already overwrote s_doc_path, so a
             * new chapter kept the old chapter's %/minutes on the
             * Continue card until the next remember_progress. */
            s_doc_pct = count > 0 ? (pg + 1) * 100 / count : -1;
            if (s_doc_pct > 100) s_doc_pct = 100;
            s_doc_left_chars = -1;
            s_page = HUB_MANGA_READ;
            if (show_now) show_manga_page(pg);
            else s_restore_manga_page = pg;
            s_doc_manga = true;
        }
    } else if (esp_err_t rerr = picco_reader_open_text(path); rerr != ESP_OK) {
        ESP_LOGW("picco.hub", "couldn't open %s: %s", path, esp_err_to_name(rerr));
    } else {
        s_page = HUB_TEXT_READ;
        s_doc_manga = false;
        ok = true;
        if (show_now) {   /* the book-opening transition, then the page */
            s_open_target = HUB_TEXT_READ;
            s_open_frame = 0;
            s_page = HUB_OPENING;
        }
    }
    if (ok) {
        s_last_page_valid = false;
        if (strcmp(path, s_doc_path) != 0) {
            /* A different book: the old one's %/minutes must not ride
             * onto its Continue card if we sleep before go_home. */
            s_doc_pct = -1;
            s_doc_left_chars = -1;
        }
        if (path != s_doc_path) strlcpy(s_doc_path, path, sizeof(s_doc_path));
        if (!s_doc_manga) fontmap_apply(s_doc_path);   /* per-book font memory */
        s_feed_pos = s_feed_count = 0;
        picco_news_mark_read(s_doc_path);   /* news only: deleted a minute after you leave it */
        s_rmenu = false;
        s_zoom_q = 0;
        if (show_now) {   /* the first few books and manga say how to turn pages */
            nvs_handle_t hh;
            uint8_t n = 0;
            if (nvs_open("picco_cfg", NVS_READWRITE, &hh) == ESP_OK) {
                nvs_get_u8(hh, "hints", &n);
                if (n < 3) {
                    s_hint_until_us = esp_timer_get_time() + 5000000;
                    nvs_set_u8(hh, "hints", (uint8_t)(n + 1));
                    nvs_commit(hh);
                }
                nvs_close(hh);
            }
        }
        s_cont_cover_state = 0;
        if (s_doc_manga && show_now) prefetch_next_chapters();
        strlcpy(s_doc_title, slash ? slash + 1 : path, sizeof(s_doc_title));
        navigation_changed();
        if (show_now) {
            if (s_page != HUB_MANGA_READ) request_draw();
            save_ui_state();
        }
    }
    return ok;
}

static void load_ui_state(void)
{
    nvs_handle_t h;
    if (nvs_open("picco_ui", NVS_READONLY, &h) != ESP_OK) return;
    uint8_t page = HUB_HOME, lib = 0, hf = 0, manga = 0, fl = 50;
    int16_t lf = 0, mpage = 0, pct = -1;
    size_t len;
    nvs_get_u8(h, "page", &page);
    nvs_get_u8(h, "lib", &lib);
    len = sizeof(s_cur_dir);
    nvs_get_str(h, "dir", s_cur_dir, &len);
    nvs_get_i16(h, "lfocus", &lf);
    nvs_get_u8(h, "hfocus", &hf);
    len = sizeof(s_doc_path);
    nvs_get_str(h, "doc", s_doc_path, &len);
    len = sizeof(s_doc_title);
    nvs_get_str(h, "title", s_doc_title, &len);
    nvs_get_u8(h, "manga", &manga);
    nvs_get_i16(h, "mpage", &mpage);
    nvs_get_i16(h, "pct", &pct);
    nvs_get_u8(h, "fl", &fl);
    len = sizeof(s_resume_app);
    nvs_get_str(h, "app", s_resume_app, &len);
    int32_t left = -1;
    nvs_get_i32(h, "left", &left);
    uint8_t bview = 0, bhide = 0, mhide = 0, mcomp = 0;
    nvs_get_u8(h, "bview", &bview);
    nvs_get_u8(h, "bhide", &bhide);
    nvs_get_u8(h, "mhide", &mhide);
    nvs_get_u8(h, "mcomp", &mcomp);
    s_books_view = bview <= 2 ? bview : 0;
    s_books_hide_read = bhide != 0;
    s_manga_hide_read = mhide != 0;
    s_manga_compact = mcomp != 0;
    s_doc_left_chars = left < -1 ? -1 : left > 100000000 ? 100000000 : left;
    nvs_close(h);

    /* Today/RSS lane removed: old saved NEWS state lands in Books. */
    s_cur_lib = (picco_lib_t)(lib <= PICCO_LIB_RECENT && lib != PICCO_LIB_MUSE &&
                              lib != PICCO_LIB_NEWS ? lib : PICCO_LIB_BOOKS);
    if (lib == PICCO_LIB_NEWS) strlcpy(s_cur_dir, "/sdcard/books", sizeof(s_cur_dir));
    if (strncmp(s_doc_path, "/sdcard/news/", 13) == 0)
        forget_continue_doc(); /* Continue must not reopen the removed lane */
    strlcpy(s_list_title,
            s_cur_lib == PICCO_LIB_BOOKS ? "Books" : s_cur_lib == PICCO_LIB_MANGA ? "Manga"
            : s_cur_lib == PICCO_LIB_RECENT ? "Favorites + Recent" : "Books",
            sizeof(s_list_title));
    memset(s_item_fav, 0, sizeof(s_item_fav));
    s_home_focus = hf < HI_COUNT ? hf : 0;
    s_doc_manga = manga != 0;
    s_manga_page_saved = mpage > 0 ? mpage : 0;
    s_doc_pct = pct < -1 ? -1 : pct > 100 ? 100 : pct;
    s_fl_level = !fl ? 50 : fl > 100 ? 100 : fl;
    s_resume_page = HUB_HOME;
    if (!picco_sd_mounted()) return;

    if (page == HUB_LIST || page == HUB_TEXT_READ || page == HUB_MANGA_READ) {
        clear_thumbs();
        /* The merged list isn't a folder: rebuild it, don't list /sdcard. */
        s_item_count = s_cur_lib == PICCO_LIB_RECENT
                           ? build_recent_favorites()
                           : picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
        manga_compute_read_states();
        s_list_focus = (lf >= -1 && lf < s_item_count) ? lf : (s_item_count ? 0 : -1);
        /* Persisted hide-read can hide the resumed focus; compact
         * pages 16, lanes page by lane, not 9 over the raw list. */
        if (!list_item_visible(s_list_focus))
            s_list_focus = list_visible_idx(0);
        int per = compact_view() ? 16 : 9;
        int ord = 0;
        for (int i = 0; i < s_list_focus && i < s_item_count; i++)
            if (list_item_visible(i)) ord++;
        s_list_offset = ord > 0 ? (ord / per) * per : 0;
        s_lane_offset = 0;
        s_resume_page = HUB_LIST;
    }
    if (s_open_guard == COVER_GUARD_MAGIC) {   /* drawing a cover crashed the Picco */
        ESP_LOGW("picco.hub", "a cover crashed last time: covers off until the next start");
        s_covers_off = true;
        s_open_guard = OPEN_GUARD_MAGIC;   /* and don't reopen the last document either (below) */
    }
    if (s_open_guard == OPEN_GUARD_MAGIC) {   /* opening it crashed the Picco: don't loop */
        s_open_guard = 0;
        ESP_LOGW("picco.hub", "opening %s crashed last time: not reopening it", s_doc_path);
        forget_continue_doc();
        if (page == HUB_TEXT_READ || page == HUB_MANGA_READ) page = HUB_LIST;
    }
    if ((page == HUB_TEXT_READ || page == HUB_MANGA_READ) && s_doc_path[0]) {
        struct stat st;
        bool is_dir = stat(s_doc_path, &st) == 0 && S_ISDIR(st.st_mode);
        /* Resume from .mpos, not the NVS page: a crash mid-chapter
         * left mpage at chapter-open while .mpos tracked every turn. */
        if (open_document(s_doc_path, s_doc_manga && is_dir,
                          picco_home_resume_page(s_doc_manga), false))
            s_resume_page = s_page;
    }
    /* Resume-everywhere: reopen the app that was up (games, mini-apps,
     * comics, Dash World...). Crash guard above already vetoed a
     * document that crashed; apps reopen to their start screens. */
    if (picco_qol_resume_page(page) && page != HUB_LIST &&
        page != HUB_TEXT_READ && page != HUB_MANGA_READ &&
        s_open_guard != OPEN_GUARD_MAGIC) {
        scan_apps();
        bool opened = false;
        for (int i = 0; i < s_app_count && s_resume_app[0]; i++) {
            if (strcmp(s_apps[i].path, s_resume_app) == 0 ||
                strcmp(s_apps[i].type, s_resume_app) == 0) {
                s_apps_focus = i;
                opened = open_app(i, false); /* resume is not a use */
                break;
            }
        }
        if (!opened && page == HUB_COMICS) { open_comics(); opened = true; }
        if (!opened && page == HUB_PET) { pet_load(); enter_page(HUB_PET); opened = true; }
        if (!opened && page == HUB_APPS) { open_apps_store(); opened = true; }
        if (opened) s_resume_page = s_page;
    }
}

/* A Muse token built in from devices/sdkconfig.picco-local goes into NVS once,
 * so flashing a generic cloud build afterwards doesn't lose it. */
static void keep_built_in_muse_token(void)
{
    const char *tok = CONFIG_GADGET_SDK_TOKEN;
    if (!tok[0] || !identity_sdk_token_valid(tok)) return;
    uint32_t h = 2166136261u;
    for (const char *p = tok; *p; ++p) { h ^= (uint8_t)*p; h *= 16777619u; }
    nvs_handle_t nh;
    uint32_t kept = 0;
    if (nvs_open("picco_ui", NVS_READWRITE, &nh) != ESP_OK) return;
    nvs_get_u32(nh, "muse_tok", &kept);
    if (kept != h && identity_set_sdk_token(tok)) {
        nvs_set_u32(nh, "muse_tok", h);
        nvs_commit(nh);
        ESP_LOGI("picco.hub", "built-in Muse token kept in NVS");
    }
    nvs_close(nh);
}

/* An SDK token in /sdcard/muse_token.txt (just the mgst_... text) is stored like
 * the console's >sdk_token= command, then the file is deleted and the Picco
 * restarts with it: no rebuild or serial cable needed to pair with Muse. */
static void import_sd_token(void)
{
    static const char *const PATH = "/sdcard/muse_token.txt";
    if (!picco_sd_mounted()) return;
    FILE *f = fopen(PATH, "rb");
    if (!f) return;
    char buf[160] = {0};
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    char *p = buf;
    while (*p && isspace((unsigned char)*p)) p++;
    if (strncmp(p, ">sdk_token=", 11) == 0) p += 11;
    else if (strncmp(p, "sdk_token=", 10) == 0) p += 10;
    char *e = p + strlen(p);
    while (e > p && isspace((unsigned char)e[-1])) *--e = '\0';
    if (!identity_sdk_token_valid(p)) {
        ESP_LOGW("picco.hub", "muse_token.txt doesn't hold a valid mgst_ token; left on the card");
        return;
    }
    remove(PATH);   /* don't leave the token on the card */
    const char *cur = identity_sdk_token();
    if (cur && strcmp(cur, p) == 0) return;
    if (identity_set_sdk_token(p)) {
        ESP_LOGI("picco.hub", "SDK token stored from the microSD card; restarting to use it");
        muse_restart_soon(MUSE_RESTART_SETUP);
    } else {
        ESP_LOGE("picco.hub", "couldn't store the SDK token");
    }
}

/* The slide switch is the light switch: on restores the last level, off turns it off. */
static void apply_light_switch(bool on)
{
    uint8_t bri = 0, warm = 0;
    picco_frontlight_get(&bri, &warm);
    ESP_LOGI("picco.hub", "slide switch: light %s", on ? "on" : "off");
    if (on) {
        /* Restore Harry's saved level (board NVS), not a default.
         * Inside night hours (and no manual override) restore the
         * dim, not full brightness: flipping the switch at 2 a.m.
         * used to defeat the schedule until the next night. */
        uint8_t level = bri ? bri : (s_fl_level ? s_fl_level : 50);
        if (night_active_now() && !s_night_override) {
            s_night_dim_bri = (uint8_t)picco_night_brightness(level);
            s_night_dimmed = true;
            picco_frontlight_apply_temp(s_night_dim_bri, warm);
        } else {
            picco_frontlight_apply_temp(level, warm);
        }
    } else {
        if (bri > 0) s_fl_level = bri;
        picco_frontlight_apply_temp(0, warm);   /* never persist 0 over his level */
    }
}


static void open_library(picco_lib_t lib, const char *dir)
{
    s_cur_lib = lib;
    strlcpy(s_cur_dir, dir, sizeof(s_cur_dir));
    strlcpy(s_list_title,
            lib == PICCO_LIB_BOOKS ? "Books" : lib == PICCO_LIB_MANGA ? "Manga" : "Today - News",
            sizeof(s_list_title));
    memset(s_item_fav, 0, sizeof(s_item_fav));
    clear_thumbs();
    s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
    manga_compute_read_states();
    s_list_offset = 0;
    s_lane_offset = 0;   /* a deep lane page in one series/shelf must
                          * not open the next list mid-lane */
    s_del_armed = -1;    /* armed deletes belong to the old list:
                          * the same row index is a different book here */
    s_del_read_armed_until_us = 0;
    s_list_focus = list_visible_idx(0);   /* not a hidden read row */
    enter_page(HUB_LIST);
    int total = picco_reader_last_total();
    if (total > s_item_count) {
        char msg[80];
        snprintf(msg, sizeof(msg), "Showing %d of %d - Search finds all",
                 s_item_count, total);
        toast(msg);
    }
}

/* Recent: newest books + manga merged by added-time, current read pinned
 * first. Interim view until the library index slice lands. */
static int load_recent_items(picco_item_t *out, int cap)
{
    if (!out || cap <= 0) return 0;
    /* Recent means newest even when Books is set A-to-Z: listing
     * under the shelf order took the alphabetical first cap and
     * called it recent. */
    picco_reader_set_sort(PICCO_SORT_NEWEST);
    int n = picco_reader_list("/sdcard/books", out, cap);
    picco_reader_set_sort((picco_sort_t)s_sort);
    if (n > cap) n = cap;
    if (n < 0) n = 0;
    picco_item_t *tmp = (picco_item_t *)heap_caps_calloc(PICCO_LIST_MAX, sizeof(picco_item_t),
                                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (tmp) {
        int m = picco_reader_list("/sdcard/manga", tmp, PICCO_LIST_MAX);
        for (int i = 0; i < m; ++i) {
            if (n < cap) out[n++] = tmp[i];
            else {   /* keep the newest cap */
                int oldest = 0;
                for (int j = 1; j < n; ++j) if (out[j].mtime < out[oldest].mtime) oldest = j;
                if (tmp[i].mtime > out[oldest].mtime) out[oldest] = tmp[i];
            }
        }
        free(tmp);
    }
    for (int i = 1; i < n; ++i) {   /* insertion sort, newest first */
        picco_item_t v = out[i];
        int j = i - 1;
        while (j >= 0 && out[j].mtime < v.mtime) { out[j + 1] = out[j]; --j; }
        out[j + 1] = v;
    }
    if (s_doc_path[0]) {   /* pin what Harry is reading to the top */
        for (int i = 1; i < n; ++i) {
            if (strcmp(out[i].path, s_doc_path) == 0) {
                picco_item_t v = out[i];
                memmove(&out[1], &out[0], (size_t)i * sizeof(picco_item_t));
                out[0] = v;
                break;
            }
        }
    }
    return n;
}

/* Favorites + Recent, one merged page (Harry: "Favorites and recents
 * combine"): favorites first, starred, in pin order, then the newest
 * books/manga with duplicates removed. Favorites are paths pinned in
 * /sdcard/.picco_state/favorites.txt (one per line; the library-index
 * slice will add pinning UI). No favorites = just Recent, no toast. */
static int build_recent_favorites(void)
{
    s_cur_lib = PICCO_LIB_RECENT;
    strlcpy(s_cur_dir, "/sdcard", sizeof(s_cur_dir));
    strlcpy(s_list_title, "Favorites + Recent", sizeof(s_list_title));
    memset(s_item_fav, 0, sizeof(s_item_fav));
    int n = 0;
    if (index_load()) {
        /* Index-driven Fav/Recent: journal favorites starred first,
         * then newest by open_seq/added_ts. favorites.txt pins are
         * merged below as before (deduped). */
        /* Order scratch sized to the index: a fixed cap silently
         * dropped to the card scan (losing journal favs) once the
         * library passed it. Sorting indices once replaces the
         * repeated best-remaining scan (O(picks x records), a
         * freeze when many index rows were deleted since sync). */
        static uint32_t *order;
        static size_t order_cap;
        if (order_cap < s_idx_n) {
            free(order);
            order = (uint32_t *)heap_caps_malloc(
                (s_idx_n ? s_idx_n : 1) * sizeof(uint32_t),
                MALLOC_CAP_SPIRAM);
            order_cap = order ? s_idx_n : 0;
        }
        if (order) picco_libidx_recent_order(s_idx_recs, s_idx_n, order);
        int recent_n = 0;
        for (int pass = 0; pass < 2 && n < PICCO_LIST_MAX; pass++) {
            if (!order) break;
            for (size_t oi = 0; oi < s_idx_n && n < PICCO_LIST_MAX; oi++) {
                const picco_libidx_rec_t *r = &s_idx_recs[order[oi]];
                bool fav = (r->flags & PICCO_LIBIDX_F_FAV) != 0;
                if ((pass == 0) != fav) continue;
                char path[192];
                /* A clipped path stats/opens the wrong item: skip
                 * records that don't fit whole. */
                if (snprintf(path, sizeof(path), "/sdcard/%s",
                             s_idx_view.pool + r->path_off) >=
                    (int)sizeof(path))
                    continue;
                bool dup = false;
                for (int i = 0; i < n; i++)
                    if (strcmp(s_items[i].path, path) == 0) dup = true;
                if (dup) continue;
                struct stat st;
                if (stat(path, &st) != 0) continue;   /* deleted since index */
                picco_item_t *it = &s_items[n];
                memset(it, 0, sizeof(*it));
                strlcpy(it->path, path, sizeof(it->path));
                const char *title = s_idx_view.pool + r->title_off;
                const char *series = s_idx_view.pool + r->series_off;
                if (series[0])
                    snprintf(it->name, sizeof(it->name), "%.40s - %.50s", series, title);
                else
                    strlcpy(it->name, title, sizeof(it->name));
                trim_utf8_tail(it->name);   /* byte cuts split CJK */
                it->is_dir = S_ISDIR(st.st_mode);
                it->size = r->size;
                it->mtime = r->added_ts ? r->added_ts : (uint32_t)st.st_mtime;
                s_item_fav[n] = pass == 0;
                n++;
                /* Recent stays a short list: 96 recent rows, not 96
                 * total (90 favorites used to leave only 6 recent). */
                if (pass == 1 && ++recent_n >= 96) break;
            }
        }
        /* Pins the index doesn't know (pinned chapter folder, book
         * added since sync) must still show: insert them after the
         * starred block instead of returning without them. */
        {
            FILE *pf = fopen("/sdcard/.picco_state/favorites.txt", "rb");
            if (pf) {
                char line[192];
                int fav_end = 0;
                while (fav_end < n && s_item_fav[fav_end]) fav_end++;
                while (fav_line_read(pf, line, sizeof(line))) {
                    if (!picco_fav_path_valid(line)) continue;
                    /* Trailing slash: same folder, one row. */
                    size_t ln = strlen(line);
                    while (ln > 14 && line[ln - 1] == '/') line[--ln] = '\0';
                    bool dup = false;
                    for (int i = 0; i < n; i++)
                        if (strcmp(s_items[i].path, line) == 0) dup = true;
                    if (dup) continue;
                    struct stat st;
                    if (stat(line, &st) != 0) continue;
                    if (n >= PICCO_LIST_MAX) {
                        if (fav_end >= n) continue;  /* all favs: keep them */
                        n--;   /* drop the oldest recent row for the pin */
                    }
                    memmove(&s_items[fav_end + 1], &s_items[fav_end],
                            (size_t)(n - fav_end) * sizeof(picco_item_t));
                    memmove(&s_item_fav[fav_end + 1], &s_item_fav[fav_end],
                            (size_t)(n - fav_end) * sizeof(bool));
                    picco_item_t *it = &s_items[fav_end];
                    memset(it, 0, sizeof(*it));
                    strlcpy(it->path, line, sizeof(it->path));
                    const char *slash = strrchr(line, '/');
                    strlcpy(it->name, slash ? slash + 1 : line,
                            sizeof(it->name));
                    trim_utf8_tail(it->name);
                    it->is_dir = S_ISDIR(st.st_mode);
                    it->size = (size_t)st.st_size;
                    it->mtime = (uint32_t)st.st_mtime;
                    s_item_fav[fav_end] = true;
                    fav_end++;
                    n++;
                }
                fclose(pf);
            }
        }
        if (n > 0) {
            s_item_count = n;
            ESP_LOGI("picco.hub", "fav/recent from index: %d rows (fav=%d finished=%d)",
                     n, s_idx_fav, s_idx_finished);
            return n;
        }
    }
    FILE *f = fopen("/sdcard/.picco_state/favorites.txt", "rb");
    if (f) {
        char line[192];
        while (n < PICCO_LIST_MAX && fav_line_read(f, line, sizeof(line))) {
            struct stat st;
            if (!picco_fav_path_valid(line)) continue;
            size_t ln = strlen(line);
            while (ln > 14 && line[ln - 1] == '/') line[--ln] = '\0';
            if (stat(line, &st) != 0) continue;
            bool dup = false;
            for (int i = 0; i < n; ++i) if (strcmp(s_items[i].path, line) == 0) dup = true;
            if (dup) continue;
            picco_item_t *it = &s_items[n];
            memset(it, 0, sizeof(*it));
            strlcpy(it->path, line, sizeof(it->path));
            const char *slash = strrchr(line, '/');
            strlcpy(it->name, slash ? slash + 1 : line, sizeof(it->name));
            trim_utf8_tail(it->name);
            it->is_dir = S_ISDIR(st.st_mode);
            it->size = (size_t)st.st_size;
            it->mtime = (uint32_t)st.st_mtime;
            s_item_fav[n] = true;   /* starred/pinned first */
            n++;
        }
        fclose(f);
    }
    if (n < PICCO_LIST_MAX) {
        picco_item_t *tmp = (picco_item_t *)heap_caps_calloc(PICCO_LIST_MAX, sizeof(picco_item_t),
                                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (tmp) {
            int m = load_recent_items(tmp, PICCO_LIST_MAX);
            for (int i = 0; i < m && n < PICCO_LIST_MAX; ++i) {
                bool dup = false;
                for (int j = 0; j < n; ++j) if (strcmp(s_items[j].path, tmp[i].path) == 0) dup = true;
                if (!dup) s_items[n++] = tmp[i];
            }
            free(tmp);
        }
    }
    s_item_count = n;
    return n;
}

static void open_recent_favorites(void)
{
    clear_thumbs();
    int n = build_recent_favorites();
    s_list_offset = 0;
    s_lane_offset = 0;
    s_del_armed = -1;
    s_del_read_armed_until_us = 0;
    s_list_focus = n > 0 ? 0 : -1;
    enter_page(HUB_LIST);
}

/* Search ALL of books + manga + news (Harry: "search bar did
 * nothing" -- it only filtered Favorites+Recent, capped at 96, with
 * no live feedback and an empty query silently returning). The card
 * is scanned once when Search opens into a PSRAM index; every
 * keystroke filters it live, top matches tappable on the keyboard
 * page, OK opens the full tappable results list. */
#define SEARCH_INDEX_MAX 4096
struct SearchEntry { char path[192]; char name[96]; bool is_dir; };
static SearchEntry *s_search_idx;
static int s_search_n;
static int s_search_hits;          /* live match count for s_kb_buf */
static int s_search_top[4];        /* index rows shown on keyboard */
static bool s_search_truncated;    /* library past the index cap */
static EXT_RAM_BSS_ATTR int8_t s_search_scores[SEARCH_INDEX_MAX];
/* Drop a trailing partial UTF-8 sequence left by a byte-wise cut. */
static void trim_utf8_tail(char *s)
{
    size_t n = strlen(s);
    /* Walk back over continuations to the final lead byte; cut only
     * when fewer bytes remain than that lead needs. */
    size_t i = n;
    while (i > 0 && n - i < 3 && ((unsigned char)s[i - 1] & 0xC0) == 0x80)
        i--;
    if (i == 0) return;
    unsigned char c = (unsigned char)s[i - 1];
    if (c < 0xC2) return;               /* ASCII or stray continuation */
    size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
    if (n - (i - 1) < need) s[i - 1] = '\0';
}
static void search_scan_dir(const char *dir, int depth)
{
    if (s_search_n >= SEARCH_INDEX_MAX) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        if (s_search_n >= SEARCH_INDEX_MAX) {
            /* Say the index is capped instead of silently never
             * finding whatever sorted past the cap. */
            s_search_truncated = true;
            break;
        }
        size_t nl = strlen(e->d_name);
        if (nl > 5 && strcmp(e->d_name + nl - 5, ".part") == 0) continue;
        SearchEntry *en = &s_search_idx[s_search_n];
        /* A truncated path opens the wrong file (or nothing): skip
         * entries that don't fit whole instead of storing a cut one. */
        if (snprintf(en->path, sizeof(en->path), "%s/%s", dir, e->d_name) >=
            (int)sizeof(en->path))
            continue;
        struct stat st;
        if (stat(en->path, &st) != 0) continue;
        en->is_dir = S_ISDIR(st.st_mode);
        if (!picco_lib_listable(e->d_name, en->is_dir)) continue;
        strlcpy(en->name, e->d_name, sizeof(en->name));
        trim_utf8_tail(en->name);
        s_search_n++;
        if (en->is_dir && depth > 0) search_scan_dir(en->path, depth - 1);
    }
    closedir(d);
}
static void search_build_index(void)
{
    if (!s_search_idx)
        s_search_idx = (SearchEntry *)heap_caps_calloc(SEARCH_INDEX_MAX, sizeof(SearchEntry),
                                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_search_n = 0;
    s_search_hits = 0;
    s_search_truncated = false;
    for (int i = 0; i < 4; i++) s_search_top[i] = -1;
    if (!s_search_idx || !picco_sd_mounted()) return;
    if (index_load()) {
        /* Books+manga from the index (series + title searchable);
         * only news still needs a card scan. */
        for (size_t i = 0; i < s_idx_n && s_search_n < SEARCH_INDEX_MAX; i++) {
            const picco_libidx_rec_t *r = &s_idx_recs[i];
            SearchEntry *en = &s_search_idx[s_search_n];
            if (snprintf(en->path, sizeof(en->path), "/sdcard/%s",
                         s_idx_view.pool + r->path_off) >=
                (int)sizeof(en->path))
                continue;   /* truncated path would open the wrong file */
            const char *title = s_idx_view.pool + r->title_off;
            const char *series = s_idx_view.pool + r->series_off;
            if (!title[0]) {
                /* A blank row is untappable-looking: name it by file. */
                const char *base = strrchr(en->path, '/');
                strlcpy(en->name, base ? base + 1 : en->path,
                        sizeof(en->name));
            } else if (series[0]) {
                /* Trim each half whole: a byte cut mid-character
                 * left invalid UTF-8 in the middle of the name. */
                char sb[47], tb[47];
                snprintf(sb, sizeof(sb), "%.44s", series);
                trim_utf8_tail(sb);
                snprintf(tb, sizeof(tb), "%.44s", title);
                trim_utf8_tail(tb);
                snprintf(en->name, sizeof(en->name), "%s - %s", sb, tb);
            } else
                strlcpy(en->name, title, sizeof(en->name));
            trim_utf8_tail(en->name);
            en->is_dir = r->kind == PICCO_LIB_KIND_MANGA &&
                         (r->flags & PICCO_LIBIDX_F_PAGES);
            s_search_n++;
        }
        if (s_search_n >= SEARCH_INDEX_MAX && s_idx_n > (size_t)s_search_n)
            s_search_truncated = true;
    } else {
        search_scan_dir("/sdcard/books", 2);
        search_scan_dir("/sdcard/manga", 2);
    }
    ESP_LOGI("picco.hub", "search index: %d entries (books+manga)", s_search_n);
}
static void search_filter_live(void)
{
    s_search_hits = 0;
    int top_score[4] = {-1, -1, -1, -1};
    for (int i = 0; i < 4; i++) s_search_top[i] = -1;
    if (!s_kb_buf[0]) return;
    for (int i = 0; i < s_search_n; i++) {
        int score = picco_search_score(s_search_idx[i].name,
                                       s_search_idx[i].path, s_kb_buf);
        if (score < 0) continue;
        s_search_hits++;
        /* Best four, stable within a score: the exact title beats
         * chapter 200 of the same series to the keyboard rows. */
        int at = 0;
        while (at < 4 && top_score[at] >= score) at++;
        if (at < 4) {
            for (int k = 3; k > at; k--) {
                s_search_top[k] = s_search_top[k - 1];
                top_score[k] = top_score[k - 1];
            }
            s_search_top[at] = i;
            top_score[at] = score;
        }
    }
}
static void open_search_results(const char *query)
{
    clear_thumbs();
    s_cur_lib = PICCO_LIB_RECENT;   /* row-open handles dirs/files/news */
    strlcpy(s_cur_dir, "/sdcard", sizeof(s_cur_dir));
    memset(s_item_fav, 0, sizeof(s_item_fav));
    int n = 0;
    /* Score once, then bucket by score: four passes rescored every
     * row (name+path scans) four times on the UI task. The recount
     * is authoritative for the toast, not the live-filter count. */
    s_search_hits = 0;
    for (int i = 0; i < s_search_n; i++) {
        int sc = picco_search_score(s_search_idx[i].name,
                                    s_search_idx[i].path, query);
        s_search_scores[i] = (int8_t)sc;
        if (sc >= 0) s_search_hits++;
    }
    /* Best matches first, so the 384-row cap keeps the exact title
     * instead of whichever chapters the index listed first. */
    for (int want = 3; want >= 0 && n < PICCO_LIST_MAX; want--)
    for (int i = 0; i < s_search_n && n < PICCO_LIST_MAX; i++) {
        if (s_search_scores[i] != want) continue;
        picco_item_t *it = &s_items[n++];
        memset(it, 0, sizeof(*it));
        strlcpy(it->path, s_search_idx[i].path, sizeof(it->path));
        strlcpy(it->name, s_search_idx[i].name, sizeof(it->name));
        it->is_dir = s_search_idx[i].is_dir;
    }
    s_item_count = n;
    s_lane_offset = 0;
    s_del_armed = -1;
    s_del_read_armed_until_us = 0;
    snprintf(s_list_title, sizeof(s_list_title), "Search: %.20s", query);
    trim_utf8_tail(s_list_title);
    s_list_offset = 0;
    s_list_focus = n > 0 ? 0 : -1;
    enter_page(HUB_LIST);
    char msg[80];
    if (n == 0)
        snprintf(msg, sizeof(msg), "No matches for %.24s - try fewer letters", query);
    else
        snprintf(msg, sizeof(msg), "%d result%s for %.24s%s", s_search_hits,
                 s_search_hits == 1 ? "" : "s", query,
                 s_search_hits > n ? " (first 384 shown)"
                 : s_search_truncated ? " (index capped)" : "");
    trim_utf8_tail(msg);
    toast(msg);
    ESP_LOGI("picco.hub", "search '%s': %d hits, %d listed", query, s_search_hits, n);
}
static void open_search_entry(int idx)
{
    if (idx < 0 || idx >= s_search_n) return;
    /* Route through the results list so Back/open logic is shared. */
    s_search_hits = 1;
    clear_thumbs();
    s_cur_lib = PICCO_LIB_RECENT;
    strlcpy(s_cur_dir, "/sdcard", sizeof(s_cur_dir));
    memset(s_item_fav, 0, sizeof(s_item_fav));
    memset(&s_items[0], 0, sizeof(s_items[0]));
    strlcpy(s_items[0].path, s_search_idx[idx].path, sizeof(s_items[0].path));
    strlcpy(s_items[0].name, s_search_idx[idx].name, sizeof(s_items[0].name));
    s_items[0].is_dir = s_search_idx[idx].is_dir;
    s_item_count = 1;
    strlcpy(s_list_title, "Search", sizeof(s_list_title));
    open_list_item(0);
}

static void open_keyboard(KbTarget target, HubPage ret_page)
{
    if (s_page == HUB_KEYBOARD) kb_save_draft();  /* never wipe in place */
    s_kb_target = target;
    s_kb_return = ret_page;
    s_kb_draft_restored = s_kb_draft_target == target && s_kb_draft[0];
    strlcpy(s_kb_buf, s_kb_draft_restored ? s_kb_draft : "",
            sizeof(s_kb_buf));
    /* Questions start capitalised; searches and links don't. */
    bool sentence = target == KB_MUSE_PROMPT || target == KB_AI_ASK ||
                    target == KB_AI_FOLLOW || target == KB_AI_APP;
    s_kb_entry.attach(s_kb_buf, kb_limit(target) + 1,
                      sentence && !s_kb_buf[0]);
    if (target == KB_LIBRARY_SEARCH) {
        search_build_index();
        search_filter_live();   /* a restored draft filters at once */
    }
    enter_page(HUB_KEYBOARD);
}

struct OpdsJob {
    bool is_search;
    bool is_download;
    int srv_idx;
    char query[256];  /* server URLs are 192, entry hrefs 224: a
                       * 128-char query silently truncated both */
    picco_opds_entry_t entry;
};

static void opds_worker(void *arg)
{
    OpdsJob *job = static_cast<OpdsJob *>(arg);
    if (job->is_download) {
        char saved[160] = {0};
        bool already = false;
        if (picco_opds_download(&job->entry, saved, sizeof(saved),
                                &already) == ESP_OK) {
            const char *base = strrchr(saved, '/');
            snprintf(s_opds_status, sizeof(s_opds_status), "%s: %.60s",
                     already ? "Already have it" : "Saved",
                     base ? base + 1 : saved);
            if (!already) s_counts_dirty = true;
        } else {
            strlcpy(s_opds_status, "Download failed (check Wi-Fi/SD)", sizeof(s_opds_status));
        }
    } else {
        int n = 0;
        picco_opds_entry_t *fill = s_opds_scratch ? s_opds_scratch
                                                  : s_opds_entries;
        esp_err_t err = job->is_search
                            ? picco_opds_search(job->srv_idx, job->query, fill, PICCO_OPDS_MAX_ENTRIES, &n)
                            : picco_opds_fetch(job->query, fill, PICCO_OPDS_MAX_ENTRIES, &n);
        if (err == ESP_OK) {
            if (fill == s_opds_scratch) {   /* publish whole list at once;
                a failed fetch keeps the previous list on screen */
                picco_opds_entry_t *tmp = s_opds_entries;
                s_opds_entries = s_opds_scratch;
                s_opds_scratch = tmp;
            }
            s_opds_count = n;
            if (n == 0)
                strlcpy(s_opds_status, "No results - tap a chip or Search",
                        sizeof(s_opds_status));
            else if (n >= PICCO_OPDS_MAX_ENTRIES)
                snprintf(s_opds_status, sizeof(s_opds_status),
                         "First %d results", n);
            else
                snprintf(s_opds_status, sizeof(s_opds_status),
                         "%d result%s", n, n == 1 ? "" : "s");
        } else {
            snprintf(s_opds_status, sizeof(s_opds_status),
                     err == ESP_ERR_NOT_ALLOWED ? "This catalog needs a membership/login"
                                                : "Catalog fetch failed (check Wi-Fi)");
        }
    }
    delete job;
    picco_heavy_release(PICCO_HEAVY_CATALOG);
    s_opds_busy = false;
    request_draw();
    picco_task_exit();
}

static bool start_opds_job(OpdsJob *job, const char *status_msg)
{
    if (s_opds_busy) {
        delete job;
        return false;
    }
    if (!heavy_gate("Catalog")) {
        delete job;
        strlcpy(s_opds_status, "Busy - another download is running, try again",
                sizeof(s_opds_status));
        request_draw();
        return false;
    }
    if (!picco_heavy_claim(PICCO_HEAVY_CATALOG)) {
        delete job;
        strlcpy(s_opds_status, "Busy - another download is running, try again",
                sizeof(s_opds_status));
        request_draw();
        return false;
    }
    if (!job->is_download) s_opds_offset = 0;  /* new list, first page:
        a stale offset past a shorter result showed a blank page */
    s_opds_busy = true;
    strlcpy(s_opds_status, status_msg, sizeof(s_opds_status));
    request_draw();
    if (!picco_task_spawn(opds_worker, "picco_opds", 10240, job, 3)) {   /* PSRAM stack when internal RAM is short */
        delete job;
        picco_heavy_release(PICCO_HEAVY_CATALOG);
        s_opds_busy = false;
        strlcpy(s_opds_status, "Out of memory", sizeof(s_opds_status));
        request_draw();
        return false;
    }
    return true;
}

struct MdJob {
    bool chapters;          /* false: search, true: one series' feed */
    bool download;          /* true: download job->chapter, then open it */
    char query[128];        /* search text */
    char browse_order[24];  /* preset browse order, "" = search */
    char browse_tag[PICCO_MD_UUID_LEN + 1];
    bool follows;
    char series_id[PICCO_MD_UUID_LEN + 1];
    char series_title[96];  /* chapters mode header / download folder */
    picco_md_chapter_t chapter;  /* download only (copied at tap time) */
};

/* Download progress: status line "Downloading Vol.1 Ch.2 - 7/24 pages".
 * Called per chunk (and per resumed page), so redraws are throttled:
 * at most ~1.4/s, plus the final count. */
static bool md_progress(void *, int done, int total)
{
    if (s_md_cancel) return false;
    static int s_last_done = -1;
    static int64_t s_last_us = 0;
    int64_t now = esp_timer_get_time();
    if (done == total || (done != s_last_done && now - s_last_us > 700000)) {
        s_last_done = done;
        s_last_us = now;
        snprintf(s_md_status, sizeof(s_md_status),
                 "Downloading %.40s - %d/%d pages", s_md_dl_label, done, total);
        request_draw();
    }
    return true;
}

static void md_worker(void *arg)
{
    MdJob *job = static_cast<MdJob *>(arg);
    char err[96] = {0};
    if (job->download) {
        picco_md_dl_result_t res = {};
        int rc = picco_md_download_chapter(job->series_title, &job->chapter,
                                           md_progress, nullptr, &res,
                                           err, sizeof(err));
        int have = res.saved + res.resumed;
        if (rc == 0 && have > 0) {
            if (res.skipped > 0) {
                snprintf(s_md_status, sizeof(s_md_status),
                         "Saved %d pages, skipped %d undecodable - opening",
                         have, res.skipped);
                toast(s_md_status);   /* still visible once the reader opens */
            }
            else
                snprintf(s_md_status, sizeof(s_md_status),
                         "Saved %d pages - opening", have);
            /* The hub tick opens it (UI work stays off this task). */
            strlcpy(s_md_open_dir, res.dir, sizeof(s_md_open_dir));
            s_md_open_pending = true;
        } else if (res.cancelled) {
            snprintf(s_md_status, sizeof(s_md_status),
                     "Cancelled - %d/%d pages saved, tap to resume",
                     have, res.total);
        } else if (rc == 0) {
            snprintf(s_md_status, sizeof(s_md_status),
                     "No readable pages (%d skipped)", res.skipped);
        } else if (res.total > 0) {
            snprintf(s_md_status, sizeof(s_md_status), "%.72s (%d/%d saved)",
                     err[0] ? err : "Download stopped", have, res.total);
        } else {
            strlcpy(s_md_status,
                    err[0] ? err : "Download failed (check Wi-Fi)",
                    sizeof(s_md_status));
        }
        s_md_downloading = false;
    } else if (job->chapters) {
        int n = picco_md_chapters(job->series_id, s_md_chapters,
                                  MD_CHAPTERS_MAX, err, sizeof(err));
        if (n < 0) {
            strlcpy(s_md_status, err[0] ? err : "MangaDex fetch failed (check Wi-Fi)",
                    sizeof(s_md_status));
        } else {
            s_md_chapter_count = n;   /* publish only after the fill */
            if (err[0]) strlcpy(s_md_status, err, sizeof(s_md_status));
            else if (n == 0) strlcpy(s_md_status, "No English chapters", sizeof(s_md_status));
            else snprintf(s_md_status, sizeof(s_md_status),
                          "%d English chapter%s - tap one to download + read",
                          n, n == 1 ? "" : "s");
        }
    } else {
        int n = job->follows
                    ? picco_md_follows(s_md_series, MD_SERIES_MAX, err, sizeof(err))
                    : job->browse_order[0]
                    ? picco_md_browse(job->browse_order,
                                      job->browse_tag[0] ? job->browse_tag
                                                         : nullptr,
                                      s_md_series, MD_SERIES_MAX,
                                      err, sizeof(err))
                    : picco_md_search(job->query, s_md_series,
                                      MD_SERIES_MAX, err, sizeof(err));
        if (n < 0) {
            strlcpy(s_md_status, err[0] ? err : "MangaDex search failed (check Wi-Fi)",
                    sizeof(s_md_status));
        } else {
            s_md_series_count = n;
            if (n == 0)
                strlcpy(s_md_status,
                        job->follows
                            ? "No followed series with recent English chapters"
                            : "No series found (English chapters only)",
                        sizeof(s_md_status));
            else snprintf(s_md_status, sizeof(s_md_status),
                          "%d series - tap one for its English chapters", n);
        }
    }
    delete job;
    picco_heavy_release(PICCO_HEAVY_MANGADEX);
    s_md_busy = false;   /* last: handlers/renders trust count+status once clear */
    request_draw();
    picco_task_exit();
}

static void start_md_job(MdJob *job, const char *status_msg)
{
    if (s_md_busy) {
        delete job;
        return;
    }
    if (!heavy_gate("MangaDex")) {
        delete job;
        strlcpy(s_md_status, "Busy - another download is running, try again",
                sizeof(s_md_status));
        request_draw();
        return;
    }
    if (!s_md_series)
        s_md_series = (picco_md_series_t *)heap_caps_calloc(
            MD_SERIES_MAX, sizeof(picco_md_series_t),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_md_chapters)
        s_md_chapters = (picco_md_chapter_t *)heap_caps_calloc(
            MD_CHAPTERS_MAX, sizeof(picco_md_chapter_t),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    /* Alloc + claim BEFORE touching mode/counts/flags: a refused job
     * must leave the list on screen exactly as it was. */
    if (!s_md_series || !s_md_chapters) {
        delete job;
        strlcpy(s_md_status, "Out of memory", sizeof(s_md_status));
        request_draw();
        return;
    }
    if (!picco_heavy_claim(PICCO_HEAVY_MANGADEX)) {
        delete job;
        strlcpy(s_md_status, "Busy - another download is running, try again",
                sizeof(s_md_status));
        request_draw();
        return;
    }
    if (job->download) {
        /* The chapter list stays exactly as it is behind the progress
         * status; only the cancel/download flags flip. */
        s_md_cancel = false;
        s_md_downloading = true;
        s_md_open_pending = false;
    } else {
        /* Mode + zeroed target count BEFORE spawning: a redraw mid-fetch
         * (clock tick, tap) shows the status, never the previous list
         * read through the other mode's array. */
        s_md_chapters_mode = job->chapters;
        s_md_offset = 0;
        if (job->chapters) {
            s_md_chapter_count = 0;
            strlcpy(s_md_series_title, job->series_title,
                    sizeof(s_md_series_title));
        } else {
            s_md_series_count = 0;
        }
    }
    s_md_busy = true;
    strlcpy(s_md_status, status_msg, sizeof(s_md_status));
    request_draw();
    if (!picco_task_spawn(md_worker, "picco_mangadex", 10240, job, 3)) {
        delete job;
        picco_heavy_release(PICCO_HEAVY_MANGADEX);
        s_md_busy = false;
        s_md_downloading = false;
        strlcpy(s_md_status, "Out of memory", sizeof(s_md_status));
        request_draw();
    }
}

/* Comics worker: load (cache or live xkcd) + decode off the UI task.
 * Publishes by flipping s_comic_slot after the inactive slot is whole.
 * s_comic_busy stays set through the best-effort prefetch of the next
 * older comic and clears only after the heavy slot is released:
 * clearing it early let a tap spawn a second worker (heavy_gate's
 * "Comics" self-match + re-entrant claim), and whichever finished
 * first released the slot while the other still ran TLS. */
struct ComicJob { int num; int dir; int skips; int src; bool zoom_only; };  /* xkcd num 0 = latest; SMBC num = index */

static void comic_worker(void *arg)
{
    ComicJob *job = static_cast<ComicJob *>(arg);
    int target = job->num;
    int dir = job->dir ? job->dir : 1;
    int skips = job->skips;
    int src = job->src;
    bool zoom_only = job->zoom_only;
    delete job;
    picco_comic_t meta = {};
    char img_path[160] = {0};
    char err[128] = {0};
    int rc;
    if (zoom_only) {
        /* Re-render the published strip at 2x / fit, finger-centred. */
        meta = s_comic_meta[s_comic_slot];
        strlcpy(img_path, s_comic_img_path, sizeof(img_path));
        rc = img_path[0] ? 0 : -1;
        if (rc != 0) strlcpy(err, "No comic to zoom", sizeof(err));
    } else if (src == 1) {
        rc = picco_smbc_load(target, &meta, img_path, sizeof(img_path),
                             err, sizeof(err));
        if (rc == 1) rc = -1;   /* empty/oldest: keep previous, show err */
    } else {
        rc = picco_comics_load(target, &meta, img_path, sizeof(img_path),
                               err, sizeof(err));
    }
    int prefetch = 0;
    if (rc == 0 || rc == 1) {
        int slot = 1 - s_comic_slot;
        bool img_ok = false;
        if (rc == 0) {
            if (!s_comic_bw1[slot])
                s_comic_bw1[slot] = (uint8_t *)heap_caps_malloc(
                    60 * COMIC_H, MALLOC_CAP_SPIRAM);
            /* Tri-state: only an undecodable image is negative-cached.
             * OOM (slot or render buffers) / a short SD read is
             * transient: the cached image stays, a revisit retries. */
            picco_comic_render_t rr = !s_comic_bw1[slot]
                ? PICCO_COMIC_RENDER_TRANSIENT
                : (s_comic_zoom
                    ? picco_comics_render_bw1_zoom(img_path, s_comic_bw1[slot],
                                                   COMIC_W, COMIC_H,
                                                   s_comic_zoom_cx, s_comic_zoom_cy)
                    : picco_comics_render_bw1(img_path, s_comic_bw1[slot],
                                              COMIC_W, COMIC_H));
            img_ok = rr == PICCO_COMIC_RENDER_OK;
            if (rr == PICCO_COMIC_RENDER_UNDECODABLE) {
                if (!err[0])
                    strlcpy(err, "This comic didn't decode", sizeof(err));
                /* Negative-cache it: no re-download/re-decode loop. */
                if (src == 0 && !zoom_only) picco_comics_mark_bad(meta.num, err);
                if (!zoom_only && skips < 2 &&
                    (src == 1 || meta.num > 1)) {
                    /* Auto-skip to the neighbouring comic with a note,
                     * instead of leaving Harry on a bad screen. SMBC
                     * steps by folder index (dir > 0 = older). */
                    int next = src == 1 ? target + dir
                                        : picco_comics_neighbor_num(meta.num, dir);
                    if (next >= (src == 1 ? 0 : 1)) {
                        char note[96];
                        if (src == 1)
                            snprintf(note, sizeof(note),
                                     "That SMBC didn't decode - skipping it");
                        else
                            snprintf(note, sizeof(note),
                                     "xkcd #%d didn't decode - showing #%d",
                                     meta.num, next);
                        auto *nj = new ComicJob{next, dir, skips + 1, src, false};
                        s_comic_started_us = esp_timer_get_time();
                        strlcpy(s_comic_status, note, sizeof(s_comic_status));
                        request_draw();
                        if (!picco_task_spawn(comic_worker, "picco_comics",
                                              10240, nj, 3)) {
                            delete nj;
                            picco_heavy_release(PICCO_HEAVY_COMICS);
                            s_comic_busy = false;
                            strlcpy(s_comic_status,
                                    "Out of memory - try again",
                                    sizeof(s_comic_status));
                            request_draw();
                        }
                        picco_task_exit();
                        return;
                    }
                }
            } else if (rr == PICCO_COMIC_RENDER_TRANSIENT && !err[0]) {
                strlcpy(err, "Couldn't show it just now - try again",
                        sizeof(err));
            }
        }
        s_comic_meta[slot] = meta;
        s_comic_img_ok[slot] = img_ok;
        if (img_ok) strlcpy(s_comic_img_path, img_path, sizeof(s_comic_img_path));
        else if (!zoom_only)
            /* Placeholder comic: the previous strip's path must not
             * be zoomable under this comic's title. A failed zoom
             * render keeps its path so double-tap can retry fit. */
            s_comic_img_path[0] = '\0';
        if (src == 1) {
            if (!zoom_only) {
                s_smbc_at = target;
                const char *base = strrchr(img_path, '/');
                strlcpy(s_smbc_name, base ? base + 1 : img_path,
                        sizeof(s_smbc_name));
            }
        } else {
            s_comic_prev_at = s_comic_at;
            s_comic_at = meta.num;
            if (target == 0 && meta.num > s_comic_latest &&
                !strstr(err, "newest saved comic"))
                s_comic_latest = meta.num;
        }
        if (err[0]) strlcpy(s_comic_status, err, sizeof(s_comic_status));
        else if (src == 0 && target == 0 && !zoom_only && s_comic_have &&
                 meta.num == s_comic_prev_at)
            /* Newer at the known latest re-checks for today's comic
             * (see comic_turn); same number back = already newest. */
            strlcpy(s_comic_status, "That's the newest xkcd",
                    sizeof(s_comic_status));
        else if (zoom_only)
            strlcpy(s_comic_status, s_comic_zoom
                        ? "Zoom 2x - drag to pan, double-tap out"
                        : "Fit comic - double-tap to zoom",
                    sizeof(s_comic_status));
        else if (src == 1 && meta.total > 0)
            snprintf(s_comic_status, sizeof(s_comic_status),
                     "SMBC %d of %d - Older to doomscroll",
                     target + 1, meta.total);
        else if (src == 1)
            snprintf(s_comic_status, sizeof(s_comic_status),
                     "SMBC - Older to doomscroll");
        else snprintf(s_comic_status, sizeof(s_comic_status),
                      "xkcd #%d - Older to doomscroll", meta.num);
        s_comic_have = true;
        s_comic_slot = slot;   /* publish last */
        /* Warm the direction Harry is scrolling: prefetching the
         * older comic while he taps Newer held busy+heavy for a
         * strip he wasn't heading to. */
        prefetch = (src == 0 && !zoom_only)
                       ? picco_comics_prefetch_num(meta.num, dir,
                                                   s_comic_latest)
                       : 0;
    } else {
        /* Missing (404) or failed: keep the previous comic on screen,
         * but step from the attempted number so Older/Newer escape. */
        if (src == 0 && target > 0 && !zoom_only) s_comic_at = target;
        strlcpy(s_comic_status,
                err[0] ? err : "Comic failed (check Wi-Fi)",
                sizeof(s_comic_status));
    }
    request_draw();
    if (prefetch) picco_comics_prefetch(prefetch);
    picco_heavy_release(PICCO_HEAVY_COMICS);
    s_comic_busy = false;
    request_draw();
    picco_task_exit();
}

static bool start_comic_job(int num, int dir = 1, bool zoom_only = false)
{
    if (s_comic_busy) {
        toast("Still loading the comic");
        return false;
    }
    /* No self-match: busy is checked above, so a "Comics" busy report
     * here means another comics job (e.g. offline prefetch) owns it. */
    if (!heavy_gate(nullptr)) return false;
    if (!picco_sd_mounted() ||
        picco_usbdrive_state() != PICCO_USBDRIVE_OFF) {
        strlcpy(s_comic_status,
                "Comics cache on the microSD - insert it / turn USB drive off",
                sizeof(s_comic_status));
        request_draw();
        return false;
    }
    if (!picco_heavy_claim(PICCO_HEAVY_COMICS)) {
        toast("Busy: try again in a bit");
        return false;
    }
    picco_comics_init();
    auto *job = new ComicJob{num, dir, 0, s_comic_src, zoom_only};
    s_comic_busy = true;
    s_comic_started_us = esp_timer_get_time();
    s_comic_shown_s = -1;
    if (zoom_only)
        strlcpy(s_comic_status, "Zooming...", sizeof(s_comic_status));
    else if (s_comic_src == 1)
        strlcpy(s_comic_status, "Loading SMBC...", sizeof(s_comic_status));
    else if (num > 0)
        snprintf(s_comic_status, sizeof(s_comic_status),
                 "Loading xkcd #%d...", num);
    else
        strlcpy(s_comic_status, "Loading today's comic...",
                sizeof(s_comic_status));
    request_draw();
    if (!picco_task_spawn(comic_worker, "picco_comics", 10240, job, 3)) {
        delete job;
        picco_heavy_release(PICCO_HEAVY_COMICS);
        s_comic_busy = false;
        strlcpy(s_comic_status, "Out of memory", sizeof(s_comic_status));
        request_draw();
        return false;
    }
    return true;
}

/* SMBC positions are folder indices: a sync adding a newer strip
 * shifts them all, so re-resolve the shown strip by name or Older
 * reloads the same strip and Newer dead-ends at a stale 0. */
static void resolve_smbc_at(void)
{
    if (s_comic_src != 1 || !s_smbc_name[0] || s_comic_busy) return;
    int idx = picco_smbc_index_of(s_smbc_name);
    if (idx >= 0) s_smbc_at = idx;
}

static void open_comics(void)
{
    enter_page(HUB_COMICS);
    if (!s_comic_src_loaded) {
        s_comic_src_loaded = true;
        nvs_handle_t h;
        if (nvs_open("picco_ui", NVS_READONLY, &h) == ESP_OK) {
            uint8_t v = 0;
            if (nvs_get_u8(h, "comic_src", &v) == ESP_OK && v <= 1)
                s_comic_src = v;
            nvs_close(h);
        }
    }
    /* First thing seen is a comic: latest xkcd / newest SMBC.
     * Re-entering keeps the doomscroll spot. */
    resolve_smbc_at();
    if (!s_comic_have && !s_comic_busy)
        start_comic_job(s_comic_src == 1 ? s_smbc_at : 0);
}

/* ROW_BASE rows on Comics: 0 = source toggle, 1 = strip (double-tap
 * zoom, finger-centred like manga). Zero new handler ids. */
static void comics_action(int row)
{
    if (row == 0) {
        if (s_comic_busy) { toast("Still loading the comic"); return; }
        s_comic_src = s_comic_src == 1 ? 0 : 1;
        s_comic_have = false;
        s_comic_zoom = false;
        s_comic_img_path[0] = '\0';
        bool saved = false;
        nvs_handle_t h;
        if (nvs_open("picco_ui", NVS_READWRITE, &h) == ESP_OK) {
            saved = nvs_set_u8(h, "comic_src",
                               (uint8_t)s_comic_src) == ESP_OK &&
                    nvs_commit(h) == ESP_OK;
            nvs_close(h);
        }
        toast(saved ? (s_comic_src == 1 ? "SMBC" : "xkcd")
                    : (s_comic_src == 1 ? "SMBC (not remembered)"
                                         : "xkcd (not remembered)"));
        resolve_smbc_at();
        start_comic_job(s_comic_src == 1 ? s_smbc_at : 0);
        return;
    }
    if (row == 1) {
        static int64_t s_strip_tap_us = 0;
        int64_t now = esp_timer_get_time();
        if (now - s_strip_tap_us >= 700000) {
            s_strip_tap_us = now;   /* first tap: wait for the second */
            return;
        }
        s_strip_tap_us = 0;
        if (!s_comic_have) return;
        if (!s_comic_img_path[0]) {
            /* Placeholder (undecodable/transient): double-tap retries
             * the shown comic instead of doing nothing. */
            s_comic_zoom = false;
            start_comic_job(s_comic_src == 1 ? s_smbc_at : s_comic_at);
            return;
        }
        s_comic_zoom = !s_comic_zoom;
        if (s_comic_zoom)
            picco_qol_zoom_centre(s_last_tap_x, s_last_tap_y - 62,
                                  COMIC_W, COMIC_H,
                                  &s_comic_zoom_cx, &s_comic_zoom_cy);
        /* A refused job (busy/SD) must not flip the flag under the
         * unchanged strip: drag-pan keys off it. */
        if (!start_comic_job(0, 1, true)) s_comic_zoom = !s_comic_zoom;
    }
}

/* dir > 0 doomscrolls older, dir < 0 back toward the latest. */
static void comic_turn(int dir)
{
    note_reading_today();
    if (s_comic_busy) {
        toast("Still loading the comic");
        return;
    }
    /* Validate first: a refused turn (newest/first) must not clear
     * zoom while the zoomed strip stays on screen. */
    bool was_zoom = s_comic_zoom;
    if (s_comic_src == 1) {
        resolve_smbc_at();
        int target = s_smbc_at + dir;
        if (target < 0) {
            toast("That's the newest SMBC");
            return;
        }
        if (dir > 0 && s_smbc_at >= PICCO_COMICS_CACHE_KEEP) {
            /* Shown strip was pushed past the loadable window by
             * newer syncs: Older is a dead end, Newer steps back in. */
            toast("That's the oldest SMBC on the card");
            return;
        }
        s_comic_zoom = false;   /* a new strip starts fitted */
        if (!start_comic_job(target, dir)) s_comic_zoom = was_zoom;
        return;
    }
    if (s_comic_at <= 0) {
        s_comic_zoom = false;
        if (!start_comic_job(0)) s_comic_zoom = was_zoom;
        return;
    }
    int target = picco_comics_neighbor_num(s_comic_at, dir);
    if (target < 1) {
        toast("First xkcd");
        return;
    }
    if (s_comic_latest > 0 && target > s_comic_latest) {
        /* At the known latest: Newer re-checks xkcd for today's
         * comic instead of dead-ending (yesterday's latest would
         * otherwise stick until a source toggle). The worker
         * reports "newest" when the same number comes back. */
        s_comic_zoom = false;
        if (!start_comic_job(0, dir)) s_comic_zoom = was_zoom;
        return;
    }
    s_comic_zoom = false;
    if (!start_comic_job(target, dir)) s_comic_zoom = was_zoom;
}


/* Reddit doomscroll worker: one job at a time (heavy-gated start),
 * fetch list (or reuse it) then, for r/pics, download + decode the
 * shown image. Turning pages within the list never refetches it. */
struct RedditJob { int mode; bool fetch_list; bool append;
                   int comments_offset; };  /* >=0: More-comments batch */
static void reddit_worker(void *arg)
{
    RedditJob *job = static_cast<RedditJob *>(arg);
    int mode = job->mode;
    bool fetch_list = job->fetch_list;
    bool append = job->append;
    int comments_offset = job->comments_offset;
    delete job;
    char err[128] = {0};
    static EXT_RAM_BSS_ATTR picco_reddit_post_t more[20];
    ESP_LOGI("picco.reddit", "worker mode=%d fetch_list=%d", mode,
             (int)fetch_list);
    if (comments_offset >= 0 && s_reddit_at < s_reddit_count &&
        s_reddit_detail_at == s_reddit_at) {
        /* More comments (Harry: all of them): append next batch. */
        int room = REDDIT_DETAIL_MAX_COMMENTS - s_reddit_detail_count;
        if (room > PICCO_REDDIT_MAX_COMMENTS)
            room = PICCO_REDDIT_MAX_COMMENTS;
        bool more = false;
        int consumed = 0;
        int pages_before = reddit_comment_pages();
        int n = room > 0 ? picco_reddit_fetch_comments_page(
                               &s_reddit_posts[s_reddit_at],
                               &s_reddit_detail_comments
                                   [s_reddit_detail_count],
                               room, comments_offset, &more, &consumed)
                         : 0;
        /* Advance past the raw batch, incl. link-only/dup
         * comments that parsed away. */
        if (consumed > 0)
            s_reddit_detail_offset = comments_offset + consumed;
        else if (n > 0) s_reddit_detail_offset = comments_offset + n;
        if (n > 0 && comments_offset > 0) {
            /* Offset paging over a live sort can repeat the tail
             * of the previous batch: drop dupes already shown. */
            int base = s_reddit_detail_count, w = 0;
            for (int i = 0; i < n; i++) {
                bool dup = false;
                for (int j = 0; j < base && !dup; j++)
                    dup = strcmp(s_reddit_detail_comments[base + i].author,
                                 s_reddit_detail_comments[j].author) == 0 &&
                          strcmp(s_reddit_detail_comments[base + i].text,
                                 s_reddit_detail_comments[j].text) == 0;
                if (!dup)
                    s_reddit_detail_comments[base + w++] =
                        s_reddit_detail_comments[base + i];
            }
            n = w;
        }
        if (n > 0) {
            s_reddit_detail_count += n;
            s_reddit_detail_more = more &&
                s_reddit_detail_count < REDDIT_DETAIL_MAX_COMMENTS;
            if (comments_offset == 0) {
                /* Cache first batch on the post too. */
                picco_reddit_post_t &post = s_reddit_posts[s_reddit_at];
                int c = n < PICCO_REDDIT_MAX_COMMENTS
                            ? n : PICCO_REDDIT_MAX_COMMENTS;
                for (int i = 0; i < c; i++) post.top[i] =
                    s_reddit_detail_comments[i];
                post.top_count = c;
                post.top_loaded = true;
            } else {
                s_reddit_sub = pages_before + 1;  /* first new page */
            }
            snprintf(s_reddit_status, sizeof(s_reddit_status),
                     "%d comments loaded%s", s_reddit_detail_count,
                     s_reddit_detail_more ? " - More for all" : "");
            err[0] = '\0';
        } else if (n < 0) {
            /* Transport/error reply: keep More alive for a retry
             * instead of declaring the thread exhausted. */
            s_reddit_detail_more =
                s_reddit_detail_count < REDDIT_DETAIL_MAX_COMMENTS;
            strlcpy(s_reddit_status,
                    "Comments didn't load - More to retry",
                    sizeof(s_reddit_status));
            err[0] = '\0';
        } else if (more) {
            /* Whole batch was dupes/link-only: More again
             * fetches past them (offset already advanced). */
            s_reddit_detail_more =
                s_reddit_detail_count < REDDIT_DETAIL_MAX_COMMENTS;
            strlcpy(s_reddit_status, "More comments below",
                    sizeof(s_reddit_status));
            err[0] = '\0';
        } else {
            s_reddit_detail_more = false;
            strlcpy(s_reddit_status, "No more comments",
                    sizeof(s_reddit_status));
            err[0] = '\0';
        }
    } else if (fetch_list && append) {
        /* Endless: next page appended, read/dupes never repeat. */
        bool from_reddit = false;
        char next_after[24] = "";
        int n = picco_reddit_fetch_page(mode, more, 20, err,
                                        sizeof(err), &from_reddit,
                                        s_reddit_after, next_after,
                                        sizeof(next_after));
        if (n != 0 && next_after[0])
            /* Valid page (even no usable posts): advance cursor.
             * A failed page (n==0, no cursor) keeps the old one. */
            strlcpy(s_reddit_after, next_after, sizeof(s_reddit_after));
        if (n > 0) {
            int added = 0;
            if (s_reddit_count > 40) {   /* slide window, keep place */
                int drop = 30;
                /* Anchor the headline page to its first unread
                 * post: sliding without this skipped ~5 pages. */
                int anchor = -1, unread_dropped = 0;
                if (!s_reddit_detail) {
                    int rank = s_reddit_list_page * REDDIT_LIST_PER_PAGE;
                    for (int i = 0; i < s_reddit_count; i++) {
                        if (reddit_is_read(s_reddit_posts[i])) continue;
                        if (rank-- == 0) { anchor = i; break; }
                    }
                }
                for (int i = 0; i < drop && i < s_reddit_count; i++)
                    if (!reddit_is_read(s_reddit_posts[i]))
                        unread_dropped++;
                memmove(&s_reddit_posts[0], &s_reddit_posts[drop],
                        (s_reddit_count - drop) *
                            sizeof(picco_reddit_post_t));
                s_reddit_count -= drop;
                s_reddit_at -= drop;
                if (s_reddit_at < 0) s_reddit_at = 0;
                s_reddit_detail_at -= drop;
                if (s_reddit_detail_at < 0) s_reddit_detail_at = -1;
                if (!s_reddit_detail) {
                    if (anchor >= drop) {
                        int rank = 0;
                        for (int i = 0; i < anchor - drop; i++)
                            if (!reddit_is_read(s_reddit_posts[i]))
                                rank++;
                        s_reddit_list_page =
                            rank / REDDIT_LIST_PER_PAGE;
                    } else if (anchor >= 0) {
                        s_reddit_list_page -=
                            unread_dropped / REDDIT_LIST_PER_PAGE;
                        if (s_reddit_list_page < 0)
                            s_reddit_list_page = 0;
                    }
                }
            }
            for (int i = 0; i < n &&
                            s_reddit_count < PICCO_REDDIT_MAX_POSTS; i++) {
                if (reddit_is_read(more[i])) continue;
                bool dup = false;
                char k1[24], k2[24];
                reddit_post_key(more[i], k1, sizeof(k1));
                for (int j = 0; j < s_reddit_count && !dup; j++) {
                    reddit_post_key(s_reddit_posts[j], k2, sizeof(k2));
                    dup = strcmp(k1, k2) == 0;
                }
                if (!dup) {
                    s_reddit_posts[s_reddit_count++] = more[i];
                    added++;
                }
            }
            if (!added) s_reddit_list_advance = false;
            s_reddit_from_reddit = from_reddit;
            err[0] = '\0';
        } else {
            s_reddit_list_advance = false;
            if (n < 0 && s_reddit_after[0]) err[0] = '\0';
            else if (err[0])
                strlcpy(s_reddit_status, err, sizeof(s_reddit_status));
        }
    } else if (fetch_list) {
        strlcpy(s_reddit_status, "Loading posts...",
                sizeof(s_reddit_status));
        request_draw();
        s_reddit_after[0] = '\0';
        bool from_reddit = false;
        int n = 0;
        for (int page = 0; page < 3 && n < 20; page++) {
            char next_after[24] = "";
            /* Accumulate unread across pages: fetching page 2 over
             * page 1 threw its unread headlines away. */
            int got = picco_reddit_fetch_page(
                mode, more, 20, err, sizeof(err),
                &from_reddit, s_reddit_after, next_after,
                sizeof(next_after));
            if (got < 0) {
                /* Valid reply, nothing usable (empty / all-video
                 * pics page): advance and try the next page. */
                strlcpy(s_reddit_after, next_after,
                        sizeof(s_reddit_after));
                if (s_reddit_after[0] && page < 2) continue;
                if (n > 0) err[0] = '\0';
                break;
            }
            if (got == 0) break;
            strlcpy(s_reddit_after, next_after,
                    sizeof(s_reddit_after));
            err[0] = '\0';
            for (int i = 0; i < got && n < 20; i++) {
                if (reddit_is_read(more[i])) continue;
                char k1[24], k2[24];
                reddit_post_key(more[i], k1, sizeof(k1));
                bool dup = false;
                for (int j = 0; j < n && !dup; j++) {
                    reddit_post_key(s_reddit_posts[j], k2, sizeof(k2));
                    dup = strcmp(k1, k2) == 0;
                }
                if (!dup) s_reddit_posts[n++] = more[i];
            }
            if (n >= 5 || !s_reddit_after[0]) break;
            /* mostly read already: pull the next page at once */
        }
        if (n > 0) s_reddit_from_reddit = from_reddit;
        if (n > 0) {
            s_reddit_count = n;
            s_reddit_at = 0;
            s_reddit_sub = 0;
        } else if (err[0] && strncmp(err, "No ", 3) == 0) {
            /* Valid empty reply: old headlines are not this sub's
             * current truth. (Failure keeps them, labelled.) */
            s_reddit_count = 0;
            s_reddit_at = 0;
            s_reddit_sub = 0;
        }
        if (err[0]) strlcpy(s_reddit_status, err, sizeof(s_reddit_status));
    }
    if (comments_offset < 0) s_reddit_img_ok = false;
    if (comments_offset < 0 && s_reddit_detail &&
        mode == PICCO_REDDIT_ASK && s_reddit_count > 0 &&
        s_reddit_at < s_reddit_count &&
        !s_reddit_posts[s_reddit_at].top_loaded) {
        if (!picco_reddit_fetch_comments(&s_reddit_posts[s_reddit_at]) &&
            !err[0])
            strlcpy(err, "Top comments didn't load - Next >",
                    sizeof(err));
    }
    if (comments_offset < 0 && s_reddit_detail &&
        mode == PICCO_REDDIT_PICS && s_reddit_count > 0) {
        /* Hard budget (Harry: over a minute, doesn't work): 20 s
         * total across auto-skips, visible skip count. */
        int64_t img_t0 = esp_timer_get_time();
        int skipped = 0;
        for (int tries = 0; tries < 10 && !s_reddit_img_ok &&
                            s_reddit_detail &&
                            !s_reddit_pending_turn &&
                            s_reddit_at < s_reddit_count; tries++) {
            if (esp_timer_get_time() - img_t0 > 20000000LL) {
                snprintf(s_reddit_status, sizeof(s_reddit_status),
                         "Image budget hit - skipped %d, Next >",
                         skipped);
                break;
            }
            snprintf(s_reddit_status, sizeof(s_reddit_status),
                     "Loading image %d/%d (skipped %d, %llds)...",
                     s_reddit_at + 1, s_reddit_count, skipped,
                     (long long)((esp_timer_get_time() - img_t0) /
                                 1000000));
            request_draw();
            char img_path[160] = {0};
            bool dl = picco_reddit_image(
                &s_reddit_posts[s_reddit_at], img_path,
                sizeof(img_path));
            ESP_LOGI("picco.reddit", "pics at=%d download=%d",
                     s_reddit_at, (int)dl);
            if (dl) {
                if (!s_reddit_bw1)
                    s_reddit_bw1 = (uint8_t *)heap_caps_malloc(
                        60 * COMIC_H, MALLOC_CAP_SPIRAM);
                int rc = s_reddit_bw1
                    ? picco_comics_render_bw1(img_path, s_reddit_bw1,
                                              COMIC_W, COMIC_H)
                    : -1;
                ESP_LOGI("picco.reddit", "pics decode rc=%d", rc);
                s_reddit_img_ok = rc == PICCO_COMIC_RENDER_OK;
            }
            s_reddit_posts[s_reddit_at].img_failed = !s_reddit_img_ok;
            if (!s_reddit_img_ok &&
                s_reddit_at + 1 < s_reddit_count) {
                s_reddit_at++;
                s_reddit_detail_at = s_reddit_at;
                skipped++;
            } else
                break;
        }
        if (!s_reddit_img_ok && !err[0])
            strlcpy(s_reddit_status,
                    "Images didn't load - Next > or Refresh",
                    sizeof(s_reddit_status));
    }
    if (append && s_reddit_list_advance) {
        s_reddit_list_advance = false;
        s_reddit_list_page++;
    }
    if (comments_offset < 0 && !err[0] && s_reddit_count > 0)
        snprintf(s_reddit_status, sizeof(s_reddit_status),
                 "r/%.23s via %s - %d/%d%s",
                 reddit_sub_name(),
                 s_reddit_from_reddit ? "Reddit" : "Lemmy",
                 s_reddit_at + 1, s_reddit_count,
                 s_reddit_detail ? "" : ", tap a headline");
    picco_heavy_release(PICCO_HEAVY_REDDIT);
    s_reddit_busy = false;
    request_draw();
    if (s_reddit_pending_turn) {
        int dir = s_reddit_pending_turn;
        s_reddit_pending_turn = 0;
        reddit_turn(dir);   /* Next/Prev tapped during the fetch */
    }
    picco_task_exit();
}

static void start_reddit_job(bool fetch_list, bool append = false,
                             int comments_offset = -1)
{
    if (s_reddit_busy) { toast("Still loading posts"); return; }
    if (!heavy_gate("Reddit")) return;
    if (!picco_sd_mounted() ||
        picco_usbdrive_state() != PICCO_USBDRIVE_OFF) {
        strlcpy(s_reddit_status,
                "Posts cache on the microSD - insert it / turn USB drive off",
                sizeof(s_reddit_status));
        request_draw();
        return;
    }
    if (!picco_heavy_claim(PICCO_HEAVY_REDDIT)) {
        toast("Busy: try again in a bit");
        return;
    }
    reddit_read_load();   /* complete before worker reads the lane */
    s_reddit_job_mode = s_reddit_mode;
    strlcpy(s_reddit_job_sub, reddit_sub_name(),
            sizeof(s_reddit_job_sub));
    auto *job = new RedditJob{s_reddit_mode, fetch_list, append,
                              comments_offset};
    s_reddit_busy = true;
    strlcpy(s_reddit_status,
            comments_offset >= 0 ? "Loading comments..."
            : fetch_list ? "Loading posts..." : "Loading image...",
            sizeof(s_reddit_status));
    request_draw();
    if (!picco_task_spawn(reddit_worker, "picco_reddit", 10240, job, 3)) {
        delete job;
        picco_heavy_release(PICCO_HEAVY_REDDIT);
        s_reddit_busy = false;
        strlcpy(s_reddit_status, "Out of memory", sizeof(s_reddit_status));
        request_draw();
    }
}

static void open_reddit(int mode)
{
    if (s_page != HUB_REDDIT && s_page != HUB_KEYBOARD)
        s_reddit_return = s_page;   /* Back from picker returns here */
    int target_cat = reddit_cat_mode() != mode
                         ? (mode == PICCO_REDDIT_PICS ? 1 : 0)
                         : s_reddit_cat;
    const char *target_sub = target_cat == REDDIT_CAT_CUSTOM
                                 ? s_reddit_custom
                                 : REDDIT_CATS[target_cat].sub;
    if (s_reddit_busy &&
        (mode != s_reddit_job_mode ||
         strcmp(target_sub, s_reddit_job_sub) != 0)) {
        /* A fetch for another sub is in flight (tile tap): do not
         * relabel its results under this sub. Tap again after. */
        enter_page(HUB_REDDIT);
        toast("Still loading posts");
        request_draw();
        return;
    }
    bool same = s_page == HUB_REDDIT && s_reddit_mode == mode;
    if (strcmp(target_sub, s_reddit_shown_sub) != 0 ||
        mode != s_reddit_shown_mode) {
        /* List belongs to another sub/mode: never show it under
         * this header if the fetch fails. Same-sub Refresh keeps
         * the stale list, labelled by the error status. */
        s_reddit_count = 0;
        s_reddit_at = 0;
        s_reddit_after[0] = '\0';
        strlcpy(s_reddit_shown_sub, target_sub,
                sizeof(s_reddit_shown_sub));
        s_reddit_shown_mode = mode;
    }
    s_reddit_mode = mode;
    s_reddit_pick = false;
    s_reddit_detail = false;
    s_reddit_list_page = 0;
    s_reddit_detail_at = -1;
    s_reddit_detail_count = 0;
    s_reddit_detail_offset = 0;
    if (reddit_cat_mode() != mode)
        s_reddit_cat = mode == PICCO_REDDIT_PICS ? 1 : 0;
    picco_reddit_set_sub(reddit_sub_name());
    reddit_recent_push(reddit_sub_name(), mode);
    enter_page(HUB_REDDIT);
    /* Fresh list on every open (manual tap only, never background);
     * the Refresh button re-enters here too. */
    if (!s_reddit_busy) start_reddit_job(true);
    else if (!same) toast("Still loading posts");
}

/* Tap headline -> full-screen post/comments (Harry). */
static void reddit_open_detail(int idx)
{
    if (idx < 0 || idx >= s_reddit_count || s_reddit_busy) return;
    s_reddit_at = idx;
    s_reddit_sub = 0;
    s_reddit_detail = true;
    s_reddit_detail_at = idx;
    s_reddit_detail_count = 0;
    s_reddit_detail_offset = 0;
    s_reddit_detail_more = false;
    s_reddit_img_ok = false;   /* never show the previous post's pic */
    picco_reddit_post_t &post = s_reddit_posts[idx];
    if (s_reddit_mode == PICCO_REDDIT_ASK) {
        if (post.top_loaded && post.top_count > 0) {
            int c = post.top_count;
            if (c > PICCO_REDDIT_MAX_COMMENTS)
                c = PICCO_REDDIT_MAX_COMMENTS;
            for (int i = 0; i < c; i++)
                s_reddit_detail_comments[i] = post.top[i];
            s_reddit_detail_count = c;
            s_reddit_detail_offset = c;
            /* Link-only comments parse away, so a short cached
             * batch can still have more behind it. */
            s_reddit_detail_more =
                post.comments == 0 || post.comments > c;
        } else {
            start_reddit_job(false, false, 0);
        }
    } else {
        start_reddit_job(false);   /* fetch/decode the pic */
    }
    request_draw();
}
/* Back/Next from detail: read -> right column (Harry). */
static void reddit_close_detail(void)
{
    picco_reddit_image_cancel();  /* don't keep skipping behind list */
    if (s_reddit_at >= 0 && s_reddit_at < s_reddit_count)
        reddit_mark_read(s_reddit_posts[s_reddit_at]);
    s_reddit_detail = false;
    s_reddit_sub = 0;
    request_draw();
}
static void reddit_more_comments(void)
{
    if (!s_reddit_detail || s_reddit_busy ||
        s_reddit_mode != PICCO_REDDIT_ASK) return;
    if (s_reddit_detail_count >= REDDIT_DETAIL_MAX_COMMENTS) {
        toast("Comment limit reached");
        return;
    }
    start_reddit_job(false, false,
                     s_reddit_detail_offset > s_reddit_detail_count
                         ? s_reddit_detail_offset
                         : s_reddit_detail_count);
}

struct RedditSearchJob { char query[48]; };
static void reddit_search_worker(void *arg)
{
    RedditSearchJob *job = static_cast<RedditSearchJob *>(arg);
    char query[48];
    strlcpy(query, job->query, sizeof(query));
    delete job;
    /* Render fits 10 rows: never fetch unreachable results. */
    int n = picco_reddit_search_subs(query, s_reddit_sub_results, 10);
    if (n < 0) {
        /* Valid reply, no matches: not a redeploy problem. */
        snprintf(s_reddit_status, sizeof(s_reddit_status),
                 "No subreddits for \"%s\"", query);
        n = 0;
    } else if (n == 0) {
        /* Fallback (Code.gs not redeployed / offline): filter the
         * built-in list locally, case-insensitive substring. */
        n = 0;
        for (int i = 0; i < REDDIT_CAT_COUNT && n < 10; i++) {
            const char *hay[2] = {REDDIT_CATS[i].label,
                                  REDDIT_CATS[i].sub};
            bool hit = false;
            for (int h = 0; h < 2 && !hit; h++) {
                size_t ql = strlen(query), hl = strlen(hay[h]);
                for (size_t a = 0; a + ql <= hl && !hit; a++) {
                    hit = true;
                    for (size_t b = 0; b < ql; b++) {
                        char x = hay[h][a + b], y = query[b];
                        if (x >= 'A' && x <= 'Z') x += 32;
                        if (y >= 'A' && y <= 'Z') y += 32;
                        if (x != y) { hit = false; break; }
                    }
                }
            }
            if (!hit) continue;
            memset(&s_reddit_sub_results[n], 0,
                   sizeof(s_reddit_sub_results[n]));
            strlcpy(s_reddit_sub_results[n].name, REDDIT_CATS[i].sub,
                    sizeof(s_reddit_sub_results[n].name));
            strlcpy(s_reddit_sub_results[n].desc, "Built-in",
                    sizeof(s_reddit_sub_results[n].desc));
            n++;
        }
        for (auto &e : REDDIT_SUGG) {
            if (n >= 10) break;
            const char *hay[2] = {e.label, e.sub};
            bool hit = false;
            for (int h = 0; h < 2 && !hit; h++) {
                size_t ql = strlen(query), hl = strlen(hay[h]);
                for (size_t a = 0; a + ql <= hl && !hit; a++) {
                    hit = true;
                    for (size_t b = 0; b < ql; b++) {
                        char x = hay[h][a + b], y = query[b];
                        if (x >= 'A' && x <= 'Z') x += 32;
                        if (y >= 'A' && y <= 'Z') y += 32;
                        if (x != y) { hit = false; break; }
                    }
                }
            }
            if (!hit) continue;
            bool dup = false;
            for (int i = 0; i < n && !dup; i++)
                dup = strcasecmp(s_reddit_sub_results[i].name,
                                 e.sub) == 0;
            if (dup) continue;
            memset(&s_reddit_sub_results[n], 0,
                   sizeof(s_reddit_sub_results[n]));
            strlcpy(s_reddit_sub_results[n].name, e.sub,
                    sizeof(s_reddit_sub_results[n].name));
            strlcpy(s_reddit_sub_results[n].desc, "Suggested",
                    sizeof(s_reddit_sub_results[n].desc));
            n++;
        }
        strlcpy(s_reddit_status,
                n ? "Built-in matches (redeploy Code.gs for full search)"
                  : "No matches - redeploy Code.gs for full search",
                sizeof(s_reddit_status));
    } else {
        snprintf(s_reddit_status, sizeof(s_reddit_status),
                 "%d subreddits for \"%s\"", n, query);
    }
    s_reddit_sub_result_count = n;
    picco_heavy_release(PICCO_HEAVY_REDDIT);
    s_reddit_busy = false;
    request_draw();
    picco_task_exit();
}

static void start_reddit_search(const char *query)
{
    if (s_reddit_busy) { toast("Still loading"); return; }
    if (!heavy_gate("Reddit")) return;
    if (!picco_heavy_claim(PICCO_HEAVY_REDDIT)) {
        toast("Busy: try again in a bit");
        return;
    }
    s_reddit_job_mode = -2;   /* search: tile taps must not switch */
    s_reddit_job_sub[0] = '\0';
    auto *job = new RedditSearchJob{};
    strlcpy(job->query, query, sizeof(job->query));
    s_reddit_busy = true;
    s_reddit_sub_result_count = 0;
    strlcpy(s_reddit_status, "Searching subreddits...",
            sizeof(s_reddit_status));
    request_draw();
    if (!picco_task_spawn(reddit_search_worker, "picco_rsearch",
                          10240, job, 3)) {
        delete job;
        picco_heavy_release(PICCO_HEAVY_REDDIT);
        s_reddit_busy = false;
        toast("Out of memory");
        request_draw();
    }
}


static int reddit_unread_count(void)
{
    int n = 0;
    for (int i = 0; i < s_reddit_count; i++)
        if (!reddit_is_read(s_reddit_posts[i])) n++;
    return n;
}
static void reddit_turn(int dir)
{
    if (s_reddit_pick) {
        if (s_reddit_show_results) return;  /* don't page behind results */
        int pages = (sugg_count() + 15) / 16;
        if (pages < 1) pages = 1;
        s_sugg_page += dir;
        if (s_sugg_page < 0) s_sugg_page = 0;
        if (s_sugg_page >= pages) s_sugg_page = pages - 1;
        request_draw();
        return;
    }
    if (s_reddit_busy) {
        /* Next/Prev cancels the in-flight image fetch at once and
         * applies as soon as the worker unwinds. */
        picco_reddit_image_cancel();
        s_reddit_pending_turn = dir;
        toast("Skipping...");
        return;
    }
    if (s_reddit_count <= 0) { start_reddit_job(true); return; }
    bool ask = s_reddit_mode == PICCO_REDDIT_ASK;
    if (!s_reddit_detail) {
        /* Headline list paging; endless append at the end. */
        int pages = (reddit_unread_count() +
                     REDDIT_LIST_PER_PAGE - 1) / REDDIT_LIST_PER_PAGE;
        if (pages < 1) pages = 1;
        if (dir > 0) {
            if (s_reddit_list_page + 1 < pages) {
                s_reddit_list_page++;
                if (s_reddit_list_page + 1 >= pages &&
                    s_reddit_after[0])
                    start_reddit_job(true, true);  /* endless prefetch */
            } else if (s_reddit_after[0]) {
                s_reddit_list_advance = true;
                toast("Loading more headlines...");
                start_reddit_job(true, true);
                return;
            } else {
                toast("End of the list - Refresh for more");
            }
        } else if (s_reddit_list_page > 0) {
            s_reddit_list_page--;
        } else {
            toast("That's the top headline");
        }
        request_draw();
        return;
    }
    /* Full-screen detail: post -> packed comment pages -> end prompt
     * (More comments / Next post / Back to headlines). */
    int pages = ask ? reddit_comment_pages() : 0;
    if (dir > 0) {
        if (ask && s_reddit_sub < pages) {
            s_reddit_sub++;
            request_draw();
            return;
        }
        if (ask && s_reddit_sub == pages) {
            s_reddit_sub = pages + 1;   /* end-of-comments prompt */
            request_draw();
            return;
        }
        /* Next post: read -> right column, stay full screen. */
        if (s_reddit_at < 0 || s_reddit_at >= s_reddit_count) {
            s_reddit_detail = false;
            request_draw();
            return;
        }
        reddit_mark_read(s_reddit_posts[s_reddit_at]);
        int next = s_reddit_at + 1;
        while (next < s_reddit_count &&
               reddit_is_read(s_reddit_posts[next]))
            next++;
        if (next >= s_reddit_count) {
            if (s_reddit_after[0]) {
                toast("Loading more posts...");
                start_reddit_job(true, true);
            } else {
                toast("End of the list - Back to headlines");
                s_reddit_detail = false;
            }
            request_draw();
            return;
        }
        reddit_open_detail(next);
        if (s_reddit_count - next <= 4 && s_reddit_after[0] &&
            !s_reddit_busy)
            start_reddit_job(true, true);   /* endless prefetch */
        return;
    }
    if (s_reddit_sub > 0) {
        s_reddit_sub--;
        request_draw();
        return;
    }
    if (s_reddit_at > 0) {
        int prev = s_reddit_at - 1;
        if (!ask)  /* pics: skip posts whose image already failed,
                    * or Prev re-fails and auto-skips forward */
            while (prev > 0 && s_reddit_posts[prev].img_failed)
                prev--;
        if (ask || !s_reddit_posts[prev].img_failed) {
            reddit_open_detail(prev);   /* previous post */
            return;
        }
    }
    toast("Back returns to headlines");
}

/* " charging" / " full" / " plugged" suffix: USB present is not
 * the same as charging (full, or a charger fault), and the sleep
 * footer/Stats used to claim charging for any cable. */
static const char *power_suffix(const muse_power_t &pw)
{
    if (pw.charge_done) return " full";
    if (pw.charging) return " charging";
    if (pw.usb) return " plugged";
    return "";
}

/* Battery % always at top (Harry): compact chip, bolt when plugged
 * in/charging, "?" when the gauge is implausible (never fake 0%).
 * Drawn right-aligned ending at `right`; returns its left edge. */
static int draw_battery_chip(Screen &screen, int right, int y)
{
    auto &t = screen.frame().target();
    muse_power_t pw = muse_state_power();
    char bat[16];
    if (pw.battery_pct < 0) strlcpy(bat, "?", sizeof(bat));
    else snprintf(bat, sizeof(bat), "%d%%", pw.battery_pct > 100 ? 100 : pw.battery_pct);
    bool bolt = pw.usb || pw.charging;
    int tw = text_width(FONT_M14, bat);
    int x = right - tw;
    draw_text(x, y + 2, FONT_M14, bat);
    x -= 32;
    Rect b{(int16_t)x, (int16_t)(y + 4), 24, 14};
    t.fill(Rect{(int16_t)(x - 2), (int16_t)(y + 2), 32, 18},
           Paint::solid(Color::White));
    t.stroke(b, Paint::solid(Color::Black), 2, 2);
    t.fill(Rect{(int16_t)(x + 24), (int16_t)(y + 8), 3, 6},
           Paint::solid(Color::Black));
    if (pw.battery_pct > 0) {
        int fillw = 20 * (pw.battery_pct > 100 ? 100 : pw.battery_pct) / 100;
        if (fillw > 0)
            t.fill(Rect{(int16_t)(x + 2), (int16_t)(y + 6),
                        (int16_t)fillw, 10}, Paint::solid(Color::Black));
    }
    if (bolt) draw_text(x + 6, y, FONT_M14, LV_SYMBOL_CHARGE, Color::White);
    return x - 6;
}

/* Clock pinned beside the battery (Harry): HH:MM Vancouver time,
 * "~HH:MM" when NTP is stale (>48 h / never this boot, RTC only),
 * "--:--" before the clock is ever set. Right-aligned at `right`. */
static int draw_clock_chip(Screen &screen, int right, int y)
{
    char clk[16];
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    if (lt.tm_year + 1900 < 2025) {
        strlcpy(clk, "--:--", sizeof(clk));
    } else {
        int64_t last = picco_ntp_last_sync();
        bool stale = picco_clock_stale((int64_t)now, last);
        snprintf(clk, sizeof(clk), "%s%02d:%02d", stale ? "~" : "",
                 lt.tm_hour, lt.tm_min);
    }
    int w = text_width(FONT_M14, clk);
    draw_text(right - w, y + 2, FONT_M14, clk);
    return right - w - 8;
}

/* Anime/3D tile: drop shadow, bevelled edges, inner panel line and a
 * corner sparkle that walks the grid with the pet frame, so Home and
 * Apps read as chunky manga panels instead of flat outlines. */
static void draw_tile3d(Screen &screen, Rect r, bool pressed, int seed)
{
    auto &t = screen.frame().target();
    picco_tile3d_t plan = picco_tile3d_plan(r.width, r.height, pressed);
    Rect shadow{(int16_t)(r.x + plan.shadow_dx), (int16_t)(r.y + plan.shadow_dy),
                r.width, r.height};
    t.fill(shadow, Paint::solid(pressed ? Color::DarkGray : Color::LightGray), 18);
    if (pressed) {
        t.fill(r, Paint::solid(Color::Black), 18);
        return;
    }
    t.fill(r, Paint::solid(Color::White), 18);
    t.stroke(r, Paint::solid(Color::Black), 3, 18);
    /* bevel: light top/left, dark bottom/right */
    t.fill(Rect{(int16_t)(r.x + 14), (int16_t)(r.y + 3), (int16_t)(r.width - 28), (int16_t)plan.bevel},
           Paint::solid(Color::LightGray));
    t.fill(Rect{(int16_t)(r.x + 3), (int16_t)(r.y + 14), (int16_t)plan.bevel, (int16_t)(r.height - 28)},
           Paint::solid(Color::LightGray));
    t.fill(Rect{(int16_t)(r.x + 14), (int16_t)(r.y + r.height - 3 - plan.bevel),
                (int16_t)(r.width - 28), (int16_t)plan.bevel}, Paint::solid(Color::DarkGray));
    t.fill(Rect{(int16_t)(r.x + r.width - 3 - plan.bevel), (int16_t)(r.y + 14),
                (int16_t)plan.bevel, (int16_t)(r.height - 28)}, Paint::solid(Color::DarkGray));
    Rect inner{(int16_t)(r.x + plan.inner_inset), (int16_t)(r.y + plan.inner_inset),
               (int16_t)(r.width - 2 * plan.inner_inset),
               (int16_t)(r.height - 2 * plan.inner_inset)};
    t.stroke(inner, Paint::solid(Color::LightGray), 1, 14);
    if (((seed + s_pet_frame) & 7) == 0) {   /* sparkle visits one tile at a time */
        int sx = r.x + r.width - 20, sy = r.y + 10;
        t.fill(Rect{(int16_t)(sx + 3), (int16_t)sy, 2, 9}, Paint::solid(Color::Black));
        t.fill(Rect{(int16_t)sx, (int16_t)(sy + 3), 9, 2}, Paint::solid(Color::Black));
    }
}

/* Copy `src` into buf, ellipsizing with "..." until it fits max_w px at
 * `font` (UTF-8 aware: never cut mid-codepoint). Long titles/labels used
 * to run under neighbouring header buttons / past button edges. */
static void ellipsize_to(char *buf, size_t cap, int font, const char *src, int max_w)
{
    if (!buf || cap == 0) return;
    strlcpy(buf, src ? src : "", cap);
    /* strlcpy may have cut mid-codepoint: drop a split tail sequence
     * instead of drawing it as tofu when the rest happens to fit. */
    size_t n = strlen(buf);
    size_t i = n;
    while (i > 0 && ((unsigned char)buf[i - 1] & 0xC0) == 0x80) i--;
    if (i < n) {
        if (i == 0) buf[0] = '\0';
        else {
            unsigned char lead = (unsigned char)buf[i - 1];
            size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
            if (n - (i - 1) < need) buf[i - 1] = '\0';
        }
    } else if (n > 0 && (unsigned char)buf[n - 1] >= 0xC0) {
        buf[n - 1] = '\0';   /* lone lead byte at the cut */
    }
    if (max_w <= 0 || text_width(font, buf) <= max_w) return;
    int dots_w = text_width(font, "...");
    if (dots_w > max_w) { buf[0] = '\0'; return; }
    n = strlen(buf);
    while (n > 0) {
        do n--; while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80);
        buf[n] = '\0';
        /* Width-check in place: the old 128-byte probe truncated
         * longer buffers (possibly mid-codepoint) and copied the
         * truncation back as if it were the ellipsized text. */
        if (n + 4 <= cap && text_width(font, buf) + dots_w <= max_w) {
            memcpy(buf + n, "...", 4);
            return;
        }
    }
    strlcpy(buf, "...", cap);
}

/* Consistency (Harry): Back/Home drawn + hit geometry is identical
 * on every page that shows them. */
static void draw_back_home(Screen &screen)
{
    auto &t = screen.frame().target();
    Rect back_r{8, 6, 76, 44};
    t.stroke(back_r, Paint::solid(Color::Black), 2, 10);
    draw_text_centered(back_r.x + back_r.width / 2, back_r.y + 12,
                       FONT_M16, LV_SYMBOL_LEFT " Back");
    screen.frame().hit(Rect{0, 0, 96, 60}, ACT_PICCO_BACK);
    Rect home_r{(int16_t)(g_w - 84), 6, 76, 44};
    t.stroke(home_r, Paint::solid(Color::Black), 2, 10);
    draw_text_centered(home_r.x + home_r.width / 2, home_r.y + 12,
                       FONT_M16, "Home");
    screen.frame().hit(Rect{(int16_t)(g_w - 96), 0, 96, 60},
                       ACT_PICCO_HOME);
}

static void draw_header(Screen &screen, const char *title, bool show_back)
{
    auto &t = screen.frame().target();
    t.fill(Rect{0, 0, (int16_t)g_w, 56}, Paint::solid(Color::White));
    t.fill(Rect{0, 55, (int16_t)g_w, 2}, Paint::solid(Color::Black));

    if (show_back) {
        draw_back_home(screen);
        draw_pet(screen, 96, 12, 3, PET_IDLE);
        screen.frame().hit(Rect{90, 4, 44, 48}, ACT_PICCO_ASSIST);
        /* Clock + battery pinned top on every page (Harry), left
         * of the Home button so text never runs under it. */
        int bat_left = draw_battery_chip(screen, g_w - 96, 18);
        int clk_left = draw_clock_chip(screen, bat_left, 18);
        {
            picco_sync_status_t sy = {};
            picco_sync_get_status(&sy);
            if (sy.running)
                draw_text(clk_left - 24, 18, FONT_M16, LV_SYMBOL_REFRESH,
                          Color::DarkGray);
        }
        /* ellipsize into the span between the pet and Home: a long
         * news/book title used to run under Back/pet/Home (Harry 21:31). */
        {
            const int span_l = 140, span_r = g_w - 272, span_w = span_r - span_l;
            char tbuf[96];
            ellipsize_to(tbuf, sizeof(tbuf), FONT_M20, title, span_w);
            draw_text_centered((span_l + span_r) / 2, 16, FONT_M20, tbuf);
        }
        /* Header tap: quick settings (id 7, page-checked in
         * on_reader_menu; swipe down from the top does the same). */
        screen.frame().hit(Rect{140, 0, (int16_t)(g_w - 372), 60},
                           (freeink::ui::ActionId)(ACT_PICCO_RMENU_BASE + 7));
        return;
    }

    if (!show_back) {
        draw_dash_hero(screen, 8, 5, 4, pet_mood());
        screen.frame().hit(Rect{4, 2, 56, 52}, ACT_PICCO_ASSIST);
        int title_l = 64;
        if (effective_streak() > 1) {
            char st[16];
            snprintf(st, sizeof(st), "%d days", effective_streak());
            draw_text(64, 20, FONT_M14, st, Color::DarkGray);
            title_l = 64 + text_width(FONT_M14, st) + 10;
        }
        int left = draw_status(screen, g_w - 14);
        time_t now = time(nullptr);
        struct tm lt = {};
        localtime_r(&now, &lt);
        {
            char clk[16];
            if (lt.tm_year + 1900 >= 2025) {   /* pre-NTP: no 1970 clock */
                int64_t last = picco_ntp_last_sync();
                bool stale = picco_clock_stale((int64_t)now, last);
                snprintf(clk, sizeof(clk), "%s%02d:%02d", stale ? "~" : "",
                         lt.tm_hour, lt.tm_min);
            } else {
                strlcpy(clk, "--:--", sizeof(clk));   /* same as other pages */
            }
            draw_text(left - text_width(FONT_M16, clk) - 4, 18, FONT_M16, clk);
            /* Home title was passed in but never drawn. Centre it
             * in the free span; skip it rather than collide with
             * the streak or the clock/status cluster. */
            int span_r = left - text_width(FONT_M16, clk) - 12;
            char tbuf[48];
            ellipsize_to(tbuf, sizeof(tbuf), FONT_M20, title,
                         span_r - title_l);
            if (tbuf[0])
                draw_text_centered((title_l + span_r) / 2, 16,
                                   FONT_M20, tbuf);
        }
    }
}

static void draw_button(Screen &screen, Rect r, const char *label, freeink::ui::ActionId id, bool filled = false)
{
    auto &t = screen.frame().target();
    if (filled) {
        t.fill(r, Paint::solid(Color::Black), 12);
    } else {
        t.stroke(r, Paint::solid(Color::Black), 2, 12);
    }
    int ty = r.y + (r.height - line_height(FONT_M16)) / 2;
    char lbuf[96];
    ellipsize_to(lbuf, sizeof(lbuf), FONT_M16, label, r.width - 16);
    draw_text_centered(r.x + r.width / 2, ty, FONT_M16, lbuf, filled ? Color::White : Color::Black);
    /* The touch target is bigger than the drawn button: fingers land low on
     * the bottom-row buttons (a log showed repeated taps at y=793 on a Next
     * button ending at y=788, all "nothing there"). Grow by 10 px a side,
     * and to the screen edge when the button sits near it. */
    int hx = r.x - 10, hy = r.y - 10, hw = r.width + 20, hh = r.height + 20;
    if (hx < 0) { hw += hx; hx = 0; }
    if (hy < 0) { hh += hy; hy = 0; }
    if (hx + hw > g_w) hw = g_w - hx;
    if (r.y + r.height > g_h - 24) hh = g_h - hy;   /* bottom row: to the edge */
    else if (hy + hh > g_h) hh = g_h - hy;
    screen.frame().hit(Rect{(int16_t)hx, (int16_t)hy, (int16_t)hw, (int16_t)hh}, id);
}

/* ─── Screens ───────────────────────────────────────────────────────────── */

static const char *const HOME_LABELS[HI_COUNT] = {
    "Continue",
    "MangaDex", "Books", "Manga", "Fav/Recent",
    "Dash News", "Ask", "Dash", "Comics",
    "Catalog", "Apps", "Search", "Reddit",
    "AskReddit", "Timer", "Light", "Weather",
    "Connect", "Settings", "Sync", "Updates", "Sleep",
};

/* Version display (Harry): date-time name primary
 * ("2026-12-18-951"), commit hash small beside it for support. */
static void version_display(const char *version, char *out, size_t cap)
{
    char name[32], hash[16];
    picco_version_label(version, name, sizeof(name), hash, sizeof(hash));
    if (hash[0] && strcmp(name, version) != 0)
        snprintf(out, cap, "%.24s  (%.12s)", name, hash);
    else if (hash[0])
        snprintf(out, cap, "%.31s", name);   /* old format already shows hash */
    else
        snprintf(out, cap, "%.31s", name);
}
static void current_version_display(char *out, size_t cap)
{
    version_display(esp_app_get_description()->version, out, cap);
}

static void render_home(Screen &screen)
{
    draw_header(screen, "Picco", false);
    auto &t = screen.frame().target();
    const bool keys = s_keys_used;

    /* Continue card */
    Rect card{14, 66, (int16_t)(g_w - 28), 88};
    bool cf = keys && s_home_focus == HI_CONTINUE;
    draw_tile3d(screen, card, cf, 0);
    Color ink = cf ? Color::White : Color::Black;
    int tx = card.x + 16;
    /* Cover probe failed with the card out (state 2): retry when a
     * card lands, or the card stayed coverless until the next book. */
    static bool cont_was_mounted = false;
    bool cont_mounted = picco_sd_mounted();
    if (cont_mounted && !cont_was_mounted && s_cont_cover_state == 2)
        s_cont_cover_state = 0;
    cont_was_mounted = cont_mounted;
    if (s_doc_path[0] && s_cont_cover_state == 0) {
        if (!s_cont_cover) s_cont_cover = (uint8_t *)heap_caps_malloc((size_t)(72 / 8) * 96, MALLOC_CAP_SPIRAM);
        struct stat st;
        bool exists = stat(s_doc_path, &st) == 0;
        /* Only forget when the parent folder is there but the book
         * isn't: a swapped-in card missing the whole series mustn't
         * erase Harry's place on the card that has it. */
        bool parent_there = false;
        if (!exists) {
            char parent[192];
            strlcpy(parent, s_doc_path, sizeof(parent));
            char *sl = strrchr(parent, '/');
            if (sl && sl != parent) {
                *sl = '\0';
                struct stat pst;
                parent_there = stat(parent, &pst) == 0 && S_ISDIR(pst.st_mode);
            }
        }
        if (picco_home_doc_gone(true, picco_sd_mounted() && parent_there,
                                exists)) {
            /* Deleted over USB / mirror-synced away / read-news
             * cleanup: the card kept offering a book that isn't
             * there, and tapping it silently landed in Books. */
            ESP_LOGW("picco.hub", "continue doc gone: %s", s_doc_path);
            forget_continue_doc();
            save_ui_state();
        } else {
            bool is_dir = exists && S_ISDIR(st.st_mode);
            s_cont_cover_state = (s_cont_cover && guarded_cover(s_doc_path, is_dir, s_cont_cover, 72, 96) == ESP_OK) ? 1 : 2;
        }
    }
    if (s_doc_path[0] && s_cont_cover_state == 1) {
        freeink::ui::BitmapRef bmp;
        bmp.data = s_cont_cover;
        bmp.width = 72;
        bmp.height = 96;
        bmp.format = freeink::ui::BitmapFormat::BW1;
        bmp.progmem = false;
        Rect cr{(int16_t)(card.x + 10), (int16_t)(card.y + 8), 54, 72};
        if (cf) t.fill(cr, Paint::solid(Color::White));
        t.bitmap(cr, bmp, freeink::ui::BitmapMode::Stretch);
        tx = card.x + 78;
    }
    char sub[48];
    int cont_mins = s_doc_manga ? 0 : picco_home_continue_mins(s_doc_left_chars);
    if (s_doc_path[0] && s_doc_pct >= 100) {
        strlcpy(sub, "Last page  ·  pick what's next", sizeof(sub));
    } else if (s_doc_path[0] && cont_mins > 0) {
        if (cont_mins >= 120) snprintf(sub, sizeof(sub), "Continue  ·  about %d h left", picco_home_continue_hours(cont_mins));
        else snprintf(sub, sizeof(sub), "Continue  ·  about %d min left", cont_mins);
    } else if (s_doc_path[0] && s_doc_manga) {
        snprintf(sub, sizeof(sub), "Continue  ·  pg %d", s_manga_page_saved + 1);
    } else {
        strlcpy(sub, s_doc_path[0] ? "Continue reading" : "Start reading", sizeof(sub));
    }
    {   /* One Continue stack (Harry): book/manga + article count. */
        char stack[96];
        int unread = news_unread_badge();
        if (unread > 0)
            snprintf(stack, sizeof(stack), "%s  ·  %d unread articles",
                     sub, unread);
        else
            strlcpy(stack, sub, sizeof(stack));
        char fit[96];
        ellipsize_to(fit, sizeof(fit), FONT_M14, stack,
                     card.x + card.width - tx - 16);
        draw_text(tx, card.y + 8, FONT_M14, fit,
                  cf ? Color::White : Color::DarkGray);
    }
    char line[80];
    char nm[64];
    name_without_ext(s_doc_title[0] ? s_doc_title : "Open a book from Books", nm, sizeof(nm));
    ellipsize_to(line, sizeof(line), FONT_M20, nm,
                 card.x + card.width - tx - 16);
    draw_text(tx, card.y + 30, FONT_M20, line, ink);
    if (s_doc_path[0] && s_doc_pct >= 0) {
        Rect bar{(int16_t)tx, (int16_t)(card.y + 64), (int16_t)(card.x + card.width - tx - 74), 12};
        t.stroke(bar, Paint::solid(cf ? Color::White : Color::Black), 2, 6);
        Rect fill{bar.x, bar.y, (int16_t)(bar.width * (s_doc_pct > 100 ? 100 : s_doc_pct) / 100), bar.height};
        if (fill.width > 0) t.fill(fill, Paint::solid(cf ? Color::White : Color::Black), 6);
        snprintf(line, sizeof(line), "%d%%", s_doc_pct > 100 ? 100 : s_doc_pct);
        draw_text(card.x + card.width - 62, card.y + 60, FONT_M14, line, ink);
    }
    screen.frame().hit(Rect{(int16_t)(card.x - 4), (int16_t)(card.y - 5),
                            (int16_t)(card.width + 8), (int16_t)(card.height + 10)},
                       (freeink::ui::ActionId)((int)ACT_PICCO_TILE_BASE + (int)HI_CONTINUE));

    /* App-icon grid, phone home-screen style: 4 columns x 4 rows of
     * rounded tiles, glyph over label, count badge top-right. */
    {
        static const uint8_t *const APP_ICONS[16] = {
            PICCO_ICON_MANGA, PICCO_ICON_BOOK, PICCO_ICON_MANGA, PICCO_ICON_STAR,
            PICCO_ICON_FACE, PICCO_ICON_MUSE, PICCO_ICON_FACE, PICCO_ICON_COMICS,
            PICCO_ICON_CATALOG, PICCO_ICON_APPS, PICCO_ICON_SEARCH, PICCO_ICON_REDDIT,
            PICCO_ICON_ASKREDDIT, PICCO_ICON_MOON, PICCO_ICON_LIGHT, PICCO_ICON_WEATHER,
        };
        const int cols = 4, gap = 8, top = 164;
        const int tw = (g_w - 28 - (cols - 1) * gap) / cols;   /* 107 */
        const int th = 108;
        for (int k = 0; k < 16; ++k) {
            int i = HI_MANGADEX + k;
            Rect r{(int16_t)(14 + (k % cols) * (tw + gap)), (int16_t)(top + (k / cols) * (th + gap)),
                   (int16_t)tw, (int16_t)th};
            bool f = keys && s_home_focus == i;
            draw_tile3d(screen, r, f, k);
            if (i == HI_FACE || i == HI_DASH_NEWS) {
                /* dash himself is the icon, animated like the header pet;
                 * Dash News gets the thinking dash, Dash the tamagotchi */
                draw_dash_hero(screen, r.x + tw / 2 - 30, r.y + 8, 5,
                               i == HI_DASH_NEWS ? PET_THINK : pet_mood());
            } else {
                int bob = ((k + s_pet_frame) & 7) == 0 ? -2 : 0;   /* pose wave */
                draw_icon_big(screen, r.x + (tw - 44) / 2, r.y + 12 + bob, 44, APP_ICONS[k], f);
            }
            char lab[32];
            ellipsize_to(lab, sizeof(lab), FONT_M14, HOME_LABELS[i], tw - 12);
            draw_text_centered(r.x + tw / 2, r.y + th - 30, FONT_M14, lab,
                               f ? Color::White : Color::Black);
            int badge_n = i == HI_DASH_NEWS ? news_unread_badge()
                          : i == HI_BOOKS ? s_counts[1]
                          : i == HI_MANGA ? s_counts[2] : 0;
            if (picco_home_badge_visible(badge_n)) {
                char cnt[16];
                picco_home_badge(cnt, sizeof(cnt), badge_n);
                int bw2 = text_width(FONT_M14, cnt) + 12;
                Rect badge{(int16_t)(r.x + tw - bw2 - 6), (int16_t)(r.y + 6), (int16_t)bw2, 22};
                t.fill(badge, Paint::solid(f ? Color::White : Color::Black), 11);
                draw_text_centered(badge.x + bw2 / 2, badge.y + 2, FONT_M14, cnt,
                                   f ? Color::Black : Color::White);
            }
            /* Tap target grows 3 px into the 8 px gaps: gap taps
             * used to land on nothing between tiles. */
            screen.frame().hit(Rect{(int16_t)(r.x - 3), (int16_t)(r.y - 3),
                                    (int16_t)(r.width + 6), (int16_t)(r.height + 6)},
                               (freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + i));
        }
    }

    /* dash's daily note, rotating by day */
    {
        static const char *const NOTES[] = {
            "dash: one chapter, then the world.",
            "dash: read fast, sleep slow.",
            "dash: the briefing can wait. this page can't.",
            "dash: new pages smell like rain in Vancouver.",
            "dash: you + a book = a good day.",
            "dash: I synced everything. you're welcome.",
            "dash: five more minutes of reading. deal?",
            "dash: I updated myself. no cables were harmed.",
            "dash: Gantz won't read itself. sadly.",
            "dash: full brightness, full heart.",
        };
        time_t now = time(NULL);
        struct tm tmv;
        localtime_r(&now, &tmv);
        /* Pre-NTP the RTC sits in 1970: its day-of-year rotated the
         * note by a meaningless date. Pin the first note instead. */
        int note = tmv.tm_year + 1900 >= 2025
                       ? ((tmv.tm_yday % 10) + 10) % 10 : 0;
        char nbuf[64];
        ellipsize_to(nbuf, sizeof(nbuf), FONT_M14, NOTES[note], g_w - 28);
        draw_text_centered(g_w / 2, 630, FONT_M14, nbuf, Color::DarkGray);
    }

    /* Bottom strip (Harry): Connect Settings Sync Updates Sleep,
     * five compact tappable buttons; freed grid spots went to
     * Reddit / AskReddit / r/pics / Weather. */
    {
        static const uint8_t *const STRIP_ICONS[5] = {
            PICCO_ICON_WIFI, PICCO_ICON_GEAR, PICCO_ICON_SYNC,
            PICCO_ICON_RECENT, PICCO_ICON_MOON,
        };
        const int gap = 6;
        const int bw = (g_w - 28 - 4 * gap) / 5;   /* 85 */
        picco_sync_status_t sy = {};
        picco_sync_get_status(&sy);
        picco_update_status_t up = {};
        picco_update_get_status(&up);
        for (int k = 0; k < 5; k++) {
            int i = HI_CONNECT + k;
            /* 66 tall (656..722): at 56 the M14 label (y+38, ~18px line)
             * sat exactly on the bottom border and clipped (Harry photo).
             * Icon 32px at y+2, label y+40 ends ~y+58, 8px clear inside. */
            Rect r{(int16_t)(14 + k * (bw + gap)), 656,
                   (int16_t)bw, 66};
            bool f = keys && s_home_focus == i;
            draw_tile3d(screen, r, f, k + 3);
            draw_icon(screen, r.x + (bw - 32) / 2, r.y + 2,
                      STRIP_ICONS[k], f);
            char lab[32];
            /* Live strip: Sync says when it's running, Updates
             * carries a dot when a build is waiting. */
            const char *label = i == HI_SYNC && sy.running ? "Syncing"
                                                          : HOME_LABELS[i];
            ellipsize_to(lab, sizeof(lab), FONT_M14, label, bw - 8);
            draw_text_centered(r.x + bw / 2, r.y + 40, FONT_M14, lab,
                               f ? Color::White : Color::Black);
            if (i == HI_UPDATES && up.update_available)
                t.fill(Rect{(int16_t)(r.x + bw - 18), (int16_t)(r.y + 8),
                            10, 10},
                       Paint::solid(f ? Color::White : Color::Black), 5);
            screen.frame().hit(
                Rect{(int16_t)(r.x - 2), (int16_t)(r.y - 4),
                     (int16_t)(r.width + 4), (int16_t)(r.height + 8)},
                (freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + i));
        }
    }

    {
        char ver[48];
        current_version_display(ver, sizeof(ver));
        draw_text_centered(g_w / 2, g_h - 64, FONT_M14, ver, Color::DarkGray);
    }
    draw_text_centered(g_w / 2, g_h - 36, FONT_M14,
                       picco_sd_mounted() ? "Side: pages - hold: Fav/Recent / Continue" : "Insert a microSD card", Color::DarkGray);
}

/* Original boot art: three pages fan open, then the name settles in. */
static void render_boot(Screen &screen)
{
    auto &t = screen.frame().target();
    const int f = s_boot_frame;
    const int cx = g_w / 2, cy = g_h / 2 - 60;
    const int pw = 84, ph = 120;
    int spread = f < 3 ? f * 26 : 78;
    for (int i = 0; i < 3; ++i) {
        int dx = (i - 1) * spread;
        int dy = (i == 1) ? 0 : 10;
        Rect pg{(int16_t)(cx - pw / 2 + dx), (int16_t)(cy - ph / 2 + dy), (int16_t)pw, (int16_t)ph};
        if (i == 1 && f >= 2) t.fill(pg, Paint::solid(Color::Black), 10);
        else {
            t.fill(pg, Paint::solid(Color::White), 10);
            t.stroke(pg, Paint::solid(Color::Black), 3, 10);
        }
        if (i == 1 && f >= 2) {
            for (int l = 0; l < 4; ++l) {
                t.fill(Rect{(int16_t)(pg.x + 14), (int16_t)(pg.y + 22 + l * 20), (int16_t)(pw - 28), 4}, Paint::solid(Color::White));
            }
        }
    }
    if (f >= 3) draw_text_centered(cx, cy + ph / 2 + 40, FONT_M20, s_waking ? "Welcome back" : "PICCO");
    if (f >= 4) draw_text_centered(cx, cy + ph / 2 + 80, FONT_M14, s_waking ? "Picking up where you left off" : "Muse reader", Color::DarkGray);
    if (f >= 4) {
        char ver[48];
        current_version_display(ver, sizeof(ver));
        draw_text_centered(cx, cy + ph / 2 + 108, FONT_M14, ver, Color::DarkGray);
    }
    for (int d = 0; d < s_boot_frames; ++d) {
        Rect dot{(int16_t)(cx - s_boot_frames * 10 + d * 20), (int16_t)(g_h - 120), 10, 10};
        if (d <= f) t.fill(dot, Paint::solid(Color::Black), 5);
        else t.stroke(dot, Paint::solid(Color::Black), 2, 5);
    }
}

static int64_t s_net_hint_at_us = 0;   /* when to say "no Wi-Fi" if it's still off */

static void finish_boot(void)
{
    s_page = s_resume_page;
    s_waking = false;
    navigation_changed();
    s_net_hint_at_us = esp_timer_get_time() + 30000000LL;
    if (!picco_sync_configured()) toast("Drive sync isn't linked: Connect > Google Drive");
    if (s_page == HUB_MANGA_READ && s_restore_manga_page >= 0) {
        show_manga_page(s_restore_manga_page);
        s_restore_manga_page = -1;
    } else {
        request_draw();
    }
}

static const char *const CONNECT_LABELS[4] = {"Wi-Fi and Muse", "Google Drive", "USB drive", "Updates"};

static const char *muse_status_text(void)
{
    if (!identity_sdk_token()) return "No SDK token. Put muse_token.txt on the card";
    if (muse_link_state() == MUSE_LINK_CONFIRM) return "Muse app is asking: press Power to confirm";
    return "Muse app: Settings > Devices > Add device";
}

static void render_connect(Screen &screen)
{
    draw_header(screen, "Connect", true);
    auto &t = screen.frame().target();
    picco_update_status_t up = {};
    picco_update_get_status(&up);
    char status[4][128];
    {
        /* The real state, not a blanket "Offline": joining, failed
         * (wrong password), off, and not-nearby each need a
         * different next tap, and Harry shouldn't have to open
         * Wi-Fi settings to learn which one it is. */
        muse_wifi_status_t w = {};
        muse_wifi_status(&w);
        char wifi_line[72];
        picco_qol_wifi_line((int)w.state, w.ssid, w.detail, w.rssi,
                            wifi_line, sizeof(wifi_line));
        snprintf(status[0], sizeof(status[0]), "%s. %s", wifi_line,
                 muse_status_text());
    }
    picco_pair_status_t ps = {};
    picco_pair_get_status(&ps);
    if (ps.busy && ps.status[0])
        strlcpy(status[1], ps.status, sizeof(status[1]));
    else
        strlcpy(status[1], ps.linked ? "Linked: sync and AI are on" : "Not linked. Press to sign in with Google", sizeof(status[1]));
    {
        picco_usbdrive_state_t usb = picco_usbdrive_state();
        strlcpy(status[2],
                usb == PICCO_USBDRIVE_CONNECTED
                    ? "Connected. Eject on the computer before unplugging"
                    : usb == PICCO_USBDRIVE_WAITING
                          ? "On: plug into a computer. No serial/flashing while on"
                          : "Off: show the card on a computer",
                sizeof(status[2]));
    }
    if (up.running && up.progress > 0)
        snprintf(status[3], sizeof(status[3]), "Installing... %d%%", up.progress);
    else {
        char ver[48];
        current_version_display(ver, sizeof(ver));
        snprintf(status[3], sizeof(status[3]), "%.24s  %.40s", ver,
                 up.status[0] ? up.status : "Press to check");
    }
    for (int i = 0; i < 4; ++i) {
        Rect r{14, (int16_t)(72 + i * 104), (int16_t)(g_w - 28), 94};
        bool f = s_keys_used && s_connect_focus == i;
        if (f) t.fill(r, Paint::solid(Color::Black), 12);
        else t.stroke(r, Paint::solid(Color::Black), 2, 12);
        draw_text(r.x + 16, r.y + 14, FONT_M16, CONNECT_LABELS[i], f ? Color::White : Color::Black);
        draw_wrapped(r.x + 16, r.y + 44, r.width - 32, FONT_M14, status[i], 2, 4, false,
                     f ? Color::White : Color::DarkGray);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_CONN_BASE + i));
    }
}

static void activate_connect(int idx)
{
    if (idx < 0 || idx > 3) return;
    s_connect_focus = idx;
    switch (idx) {
    case 0:
        if (s_open_settings_cb) s_open_settings_cb();
        else toast("Wi-Fi settings unavailable");
        break;
    case 1:
        picco_pair_start();
        enter_page(HUB_PAIR);
        break;
    case 2: {
        bool turn_on = picco_usbdrive_state() == PICCO_USBDRIVE_OFF;
        if (turn_on) save_ui_state();   /* reader state before the card leaves */
        const char *why = NULL;
        if (picco_usbdrive_set(turn_on, &why) != ESP_OK) {
            toast(why ? why : "USB drive couldn't change");
        } else if (turn_on) {
            toast("USB drive on: plug into your computer");
        } else {
            refresh_counts(true);   /* the computer may have changed files */
            toast(picco_sd_mounted() ? "USB drive off: card back" : "Card didn't remount: reinsert it");
        }
        request_draw();
        break;
    }
    case 3:
        s_updates_return = HUB_CONNECT;
        s_upd_ver_off = 0;
        picco_update_check_start();
        enter_page(HUB_UPDATES);
        break;
    default: break;
    }
}

static void on_connect(const freeink::ui::ActionEvent &ev, void *)
{
    s_connect_focus = (int)(ev.action - ACT_PICCO_CONN_BASE);
    activate_connect(s_connect_focus);
}

/* Updates: current version, check/install, revert to the previous slot,
 * pin/unpin, and the downloadable version list (versions.json). */
static void render_updates(Screen &screen)
{
    draw_header(screen, "Updates", true);
    auto &t = screen.frame().target();
    picco_update_status_t up = {};
    picco_update_get_status(&up);
    char line[128];
    { char ver[48]; current_version_display(ver, sizeof(ver));
      snprintf(line, sizeof(line), "Running %s", ver); }
    { char fit[128]; ellipsize_to(fit, sizeof(fit), FONT_M16, line, g_w - 32);
      draw_text(16, 66, FONT_M16, fit, Color::Black); }
    if (up.pin_version[0]) {
        char ver[48]; version_display(up.pin_version, ver, sizeof(ver));
        snprintf(line, sizeof(line), "Pinned: %s (auto-update held)", ver);
        char fit[128]; ellipsize_to(fit, sizeof(fit), FONT_M14, line, g_w - 32);
        draw_text(16, 92, FONT_M14, fit, Color::DarkGray);
    }
    struct Row { char label[64]; char sub[96]; bool enabled; };
    Row rows[8];
    int n = 0;
    if (up.running && up.progress > 0)
        snprintf(rows[n].label, sizeof(rows[n].label), "Installing... %d%%", up.progress);
    else if (up.running)
        strlcpy(rows[n].label, "Working...", sizeof(rows[n].label));
    else if (up.update_available && up.ota_ready)
        strlcpy(rows[n].label, "Install update", sizeof(rows[n].label));
    else if (up.update_available)
        /* Tap rechecks (on_updates); don't promise an install the
         * one-slot table can't do. Status line says what's needed. */
        strlcpy(rows[n].label, "Update needs two-slot table", sizeof(rows[n].label));
    else
        strlcpy(rows[n].label, "Check for updates", sizeof(rows[n].label));
    { char ver[48]; version_display(up.latest_version[0] ? up.latest_version : "?", ver, sizeof(ver));
      snprintf(rows[n].sub, sizeof(rows[n].sub), "Latest %.24s  %.60s", ver, up.status); }
    rows[n].enabled = !up.running;
    n++;
    strlcpy(rows[n].label, "Revert to previous", sizeof(rows[n].label));
    if (up.prev_available)
        { char ver[48]; version_display(up.prev_version, ver, sizeof(ver));
          snprintf(rows[n].sub, sizeof(rows[n].sub), "%.24s is in the other slot. No download; pins to it", ver); }
    else
        strlcpy(rows[n].sub, "No previous build in the other slot", sizeof(rows[n].sub));
    rows[n].enabled = up.prev_available && !up.running;
    n++;
    if (up.pin_version[0]) {
        strlcpy(rows[n].label, "Unpin (follow latest)", sizeof(rows[n].label));
        strlcpy(rows[n].sub, "Hourly auto-update resumes", sizeof(rows[n].sub));
    } else {
        strlcpy(rows[n].label, "Pin this version", sizeof(rows[n].label));
        strlcpy(rows[n].sub, "Stay here; auto-update held until unpinned", sizeof(rows[n].sub));
    }
    rows[n].enabled = !up.running;
    n++;
    /* 8 downloadable builds, 5 version rows: page 4 + Older/Newer
     * instead of silently hiding builds 6-8. */
    if (s_upd_ver_off >= up.version_count) s_upd_ver_off = 0;
    int ver_show = up.version_count - s_upd_ver_off;
    bool ver_more = up.version_count > 5;
    if (ver_more && ver_show > 4) ver_show = 4;
    for (int i = 0; i < ver_show && n < 8; ++i) {
        int vi = s_upd_ver_off + i;
        char ver[48]; version_display(up.versions[vi].version, ver, sizeof(ver));
        snprintf(rows[n].label, sizeof(rows[n].label), "%.30s%s%s", ver,
                 up.versions[vi].is_running ? "  (running)" : "",
                 up.versions[vi].is_pinned ? "  (pinned)" : "");
        strlcpy(rows[n].sub, up.versions[vi].is_running ? "This build" : "Tap to install and pin", sizeof(rows[n].sub));
        rows[n].enabled = !up.versions[vi].is_running && !up.running;
        n++;
    }
    if (ver_more && n < 8) {
        bool last_page = s_upd_ver_off + 4 >= up.version_count;
        strlcpy(rows[n].label, last_page ? "Newer versions" : "Older versions",
                sizeof(rows[n].label));
        snprintf(rows[n].sub, sizeof(rows[n].sub), "Showing %d-%d of %d builds",
                 s_upd_ver_off + 1, s_upd_ver_off + ver_show, up.version_count);
        rows[n].enabled = !up.running;
        n++;
    }
    if (up.version_count == 0) {
        draw_wrapped(16, 122, g_w - 32, FONT_M14,
                     "Version list appears after a check, once CI publishes versions.json.", 2, 4, false);
    }
    for (int i = 0; i < n; ++i) {
        Rect r{14, (int16_t)(150 + i * 78), (int16_t)(g_w - 28), 70};
        if (r.y + r.height > g_h - 8) break;
        t.stroke(r, Paint::solid(rows[i].enabled ? Color::Black : Color::DarkGray),
                 (s_keys_used && s_upd_focus == i) ? 5 : 2, 12);
        char lab[64], sub[96];
        ellipsize_to(lab, sizeof(lab), FONT_M16, rows[i].label, r.width - 32);
        ellipsize_to(sub, sizeof(sub), FONT_M14, rows[i].sub, r.width - 32);
        draw_text(r.x + 16, r.y + 10, FONT_M16, lab, rows[i].enabled ? Color::Black : Color::DarkGray);
        draw_text(r.x + 16, r.y + 42, FONT_M14, sub, rows[i].enabled ? Color::Black : Color::DarkGray);
        if (rows[i].enabled)
            screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_UPD_BASE + i));
        if (i == 0 && up.running && up.progress > 0) {
            Rect bar{(int16_t)(r.x + 16), (int16_t)(r.y + r.height - 12),
                     (int16_t)((r.width - 32) * up.progress / 100), 6};
            if (bar.width > 0) t.fill(bar, Paint::solid(Color::Black), 3);
        }
    }
}

static void on_updates(const freeink::ui::ActionEvent &ev, void *)
{
    int row = (int)(ev.action - ACT_PICCO_UPD_BASE);
    picco_update_status_t up = {};
    picco_update_get_status(&up);
    if (picco_usbdrive_state() != PICCO_USBDRIVE_OFF && row != 2) {
        toast("USB drive is on: turn it off first");
        request_draw();
        return;
    }
    if (row == 0) {
        if (up.update_available && up.ota_ready) {
            toast(picco_update_install_start(false) == ESP_OK
                      ? "Installing the update" : "Can't install right now");
        } else {
            toast(picco_update_check_start() == ESP_OK
                      ? "Checking for updates" : "Busy - try again in a bit");
        }
    } else if (row == 1) {
        if (picco_update_revert_previous_start() == ESP_OK) toast("Reverting to previous build");
        else toast("Can't revert right now");
    } else if (row == 2) {
        esp_err_t e = up.pin_version[0]
            ? picco_update_set_pin(nullptr)
            : picco_update_set_pin(esp_app_get_description()->version);
        if (e != ESP_OK) toast("Couldn't save the pin");
        else {
            toast(up.pin_version[0] ? "Unpinned: following latest"
                                    : "Pinned to this version");
            picco_update_check_start();
        }
    } else if (row == 7 && up.version_count > 5) {
        s_upd_ver_off = (s_upd_ver_off + 4 >= up.version_count)
                            ? 0 : s_upd_ver_off + 4;
    } else if (row >= 3) {
        int idx = s_upd_ver_off + row - 3;
        if (idx < up.version_count &&
            picco_update_install_version_start(idx) == ESP_OK)
            toast("Installing that version");
        else
            toast("Can't install that version");
    }
    request_draw();
}

/* Safe mode: the boot-loop escape page. Static dash (no animation), big
 * rows, nothing automatic behind it. Side buttons move, Power/tap picks. */
static const int SAFE_ROWS = 6;
static void render_safe(Screen &screen)
{
    auto &t = screen.frame().target();
    picco_update_status_t up = {};
    picco_update_get_status(&up);
    picco_sync_status_t sy = {};
    picco_sync_get_status(&sy);
    draw_pet(screen, g_w / 2 - 30, 18, 6, PET_IDLE);
    draw_text_centered(g_w / 2, 96, FONT_M28, "Safe mode");
    char line[128];
    snprintf(line, sizeof(line), "%s", picco_safemode_reason());
    draw_text_centered(g_w / 2, 136, FONT_M16, line, Color::DarkGray);
    { char ver[48]; current_version_display(ver, sizeof(ver));
      snprintf(line, sizeof(line), "Running %s", ver); }
    draw_text_centered(g_w / 2, 160, FONT_M14, line, Color::DarkGray);
    draw_text_centered(g_w / 2, 182, FONT_M14,
                       "Auto-sync, auto-update and apps are off.", Color::DarkGray);
    struct Row { char label[64]; char sub[96]; bool enabled; };
    Row rows[SAFE_ROWS];
    strlcpy(rows[0].label, "Revert to previous version", sizeof(rows[0].label));
    if (up.prev_available)
        { char ver[48]; version_display(up.prev_version, ver, sizeof(ver));
          snprintf(rows[0].sub, sizeof(rows[0].sub), "%s, no download; pins to it", ver); }
    else
        strlcpy(rows[0].sub, "No previous build in the other slot", sizeof(rows[0].sub));
    rows[0].enabled = up.prev_available && !up.running;
    strlcpy(rows[1].label, up.pin_version[0] ? "Pinned to this version" : "Pin current version",
            sizeof(rows[1].label));
    strlcpy(rows[1].sub, "Auto-update held until unpinned", sizeof(rows[1].sub));
    rows[1].enabled = !up.running && !up.pin_version[0];
    strlcpy(rows[2].label, up.running ? "Checking..." : "Check updates (manual)", sizeof(rows[2].label));
    { char ver[48]; version_display(up.latest_version[0] ? up.latest_version : "?", ver, sizeof(ver));
      snprintf(rows[2].sub, sizeof(rows[2].sub), "Latest %.24s  %.30s", ver, up.status); }
    rows[2].enabled = !up.running;
    strlcpy(rows[3].label, "Clear safe mode & reboot", sizeof(rows[3].label));
    strlcpy(rows[3].sub, "Try a normal start again", sizeof(rows[3].sub));
    rows[3].enabled = !up.running && !sy.running;
    strlcpy(rows[4].label, sy.running ? "Stop sync" : "Sync now", sizeof(rows[4].label));
    snprintf(rows[4].sub, sizeof(rows[4].sub), "%.90s", sy.status[0] ? sy.status : "Manual only in safe mode");
    rows[4].enabled = true;   /* Stop while running */
    strlcpy(rows[5].label, "Sleep", sizeof(rows[5].label));
    strlcpy(rows[5].sub, "Wakes back into safe mode", sizeof(rows[5].sub));
    rows[5].enabled = true;
    for (int i = 0; i < SAFE_ROWS; ++i) {
        Rect r{14, (int16_t)(214 + i * 92), (int16_t)(g_w - 28), 82};
        bool f = s_keys_used && s_safe_focus == i;
        if (f) t.fill(r, Paint::solid(Color::Black), 12);
        else t.stroke(r, Paint::solid(rows[i].enabled ? Color::Black : Color::DarkGray), 2, 12);
        draw_text(r.x + 16, r.y + 12, FONT_M16, rows[i].label,
                  f ? Color::White : rows[i].enabled ? Color::Black : Color::DarkGray);
        draw_wrapped(r.x + 16, r.y + 42, r.width - 32, FONT_M14, rows[i].sub, 1, 4, false,
                     f ? Color::White : Color::DarkGray);
        if (rows[i].enabled)
            screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_SAFE_BASE + i));
    }
}

static void activate_safe(int row)
{
    s_safe_focus = row;
    picco_update_status_t up = {};
    picco_update_get_status(&up);
    switch (row) {
    case 0:
        if (picco_usbdrive_state() != PICCO_USBDRIVE_OFF)
            toast("USB drive is on: turn it off first");
        else if (picco_update_revert_previous_start() == ESP_OK) toast("Reverting to previous build");
        else toast("Can't revert right now");
        break;
    case 1:
        toast(picco_update_set_pin(esp_app_get_description()->version) == ESP_OK
                  ? "Pinned to this version" : "Couldn't save the pin");
        break;
    case 2:
        /* Manual check only: installing is a deliberate tap on Updates,
         * never something safe mode does by itself. */
        if (up.update_available && up.ota_ready) {
            toast("Update ready: see Connect > Updates");
            enter_page(HUB_UPDATES);
            return;
        }
        toast(picco_update_check_start() == ESP_OK
                  ? "Checking for updates" : "Busy - try again in a bit");
        break;
    case 3:
        toast("Clearing safe mode");
        picco_safemode_clear_and_reboot();
        break;
    case 4: {
        picco_sync_status_t sy = {};
        picco_sync_get_status(&sy);
        if (sy.running) { picco_sync_stop(); toast("Stopping sync..."); }
        else start_sync_toast("Syncing");
        break;
    }
    case 5:
        begin_sleep();
        return;
    default:
        break;
    }
    request_draw();
}

static void on_safe(const freeink::ui::ActionEvent &ev, void *)
{
    activate_safe((int)(ev.action - ACT_PICCO_SAFE_BASE));
}

static void draw_icon(Screen &screen, int x, int y, const uint8_t *icon, bool white)
{
    freeink::ui::BitmapRef bmp;
    bmp.data = icon;
    bmp.width = PICCO_ICON_SIZE;
    bmp.height = PICCO_ICON_SIZE;
    bmp.format = freeink::ui::BitmapFormat::BW1;
    bmp.progmem = false;
    screen.frame().target().bitmap(Rect{(int16_t)x, (int16_t)y, PICCO_ICON_SIZE, PICCO_ICON_SIZE}, bmp,
                                   freeink::ui::BitmapMode::Stretch,
                                   Paint::solid(white ? Color::White : Color::Black));
}

/* App-icon glyph at a larger size (nearest-neighbour stretch of the 32px art). */
static void draw_icon_big(Screen &screen, int x, int y, int size, const uint8_t *icon, bool white)
{
    freeink::ui::BitmapRef bmp;
    bmp.data = icon;
    bmp.width = PICCO_ICON_SIZE;
    bmp.height = PICCO_ICON_SIZE;
    bmp.format = freeink::ui::BitmapFormat::BW1;
    bmp.progmem = false;
    screen.frame().target().bitmap(Rect{(int16_t)x, (int16_t)y, (int16_t)size, (int16_t)size}, bmp,
                                   freeink::ui::BitmapMode::Stretch,
                                   Paint::solid(white ? Color::White : Color::Black));
}

/* Right side of the top bar: update badge, sync dot, Wi-Fi, battery. Returns its left edge. */
static int draw_status(Screen &screen, int right)
{
    auto &t = screen.frame().target();
    int x = right;
    muse_power_t pw = muse_state_power();
    char bat[12];
    if (pw.battery_pct < 0) {
        /* Unknown/implausible gauge: "?" never a fake 0% (Harry). */
        x -= text_width(FONT_M14, "?");
        draw_text(x, 20, FONT_M14, "?");
        x -= 30;
        Rect b{(int16_t)x, 20, 24, 14};
        t.stroke(b, Paint::solid(Color::Black), 2, 2);
        t.fill(Rect{(int16_t)(x + 24), 24, 3, 6}, Paint::solid(Color::Black));
        if (pw.usb || pw.charging) draw_text(x + 6, 16, FONT_M14, LV_SYMBOL_CHARGE);
        x -= 8;
    } else {
        snprintf(bat, sizeof(bat), "%d%%", pw.battery_pct > 100 ? 100 : pw.battery_pct);
        int w = text_width(FONT_M14, bat);
        x -= w;
        draw_text(x, 20, FONT_M14, bat);
        /* a small battery outline with its level */
        x -= 30;
        Rect b{(int16_t)x, 20, 24, 14};
        t.stroke(b, Paint::solid(Color::Black), 2, 2);
        t.fill(Rect{(int16_t)(x + 24), 24, 3, 6}, Paint::solid(Color::Black));
        int fillw = 20 * (pw.battery_pct > 100 ? 100 : pw.battery_pct) / 100;
        if (fillw > 0) t.fill(Rect{(int16_t)(x + 2), 22, (int16_t)fillw, 10}, Paint::solid(Color::Black));
        if (pw.usb || pw.charging) draw_text(x + 6, 16, FONT_M14, LV_SYMBOL_CHARGE, Color::White);
        x -= 8;
    }
    if (wifi_online(nullptr, 0)) {
        x -= 24;
        draw_text(x, 18, FONT_M16, LV_SYMBOL_WIFI);
        x -= 6;
    }
    picco_sync_status_t ss = {};
    picco_sync_get_status(&ss);
    if (ss.running) {
        x -= 14;
        t.fill(Rect{(int16_t)x, 24, 10, 10}, Paint::solid(Color::Black), 5);
        x -= 6;
    }
    picco_update_status_t us = {};
    picco_update_get_status(&us);
    if (us.update_available) {
        x -= 44;
        Rect u{(int16_t)x, 16, 40, 22};
        t.fill(u, Paint::solid(Color::Black), 11);
        draw_text_centered(u.x + 20, 18, FONT_M14, "New", Color::White);
        x -= 6;
    }
    return x;
}

static uint32_t today_ymd(void)
{
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    if (lt.tm_year + 1900 < 2025) return 0;   /* clock not set yet */
    return (uint32_t)((lt.tm_year + 1900) * 10000 + (lt.tm_mon + 1) * 100 + lt.tm_mday);
}

/* Days since civil 1970-01-01 for a YYYYMMDD int (Hinnant's algorithm), so
 * month/year boundaries compare correctly (Dec 31 -> Jan 1 is one day). */
static int32_t ymd_day_number(uint32_t ymd)
{
    int32_t y = (int32_t)(ymd / 10000);
    uint32_t m = (ymd / 100) % 100, d = ymd % 100;
    y -= m <= 2;
    int32_t era = (y >= 0 ? y : y - 399) / 400;
    uint32_t yoe = (uint32_t)(y - era * 400);
    uint32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int32_t)doe - 719468;
}

/* The streak to show: the stored value only while it is still alive (read
 * today or yesterday). Clock unset keeps showing the stored value. */
static int effective_streak(void)
{
    uint32_t d = today_ymd();
    if (!d || !s_last_read_day) return s_streak;
    int32_t diff = ymd_day_number(d) - ymd_day_number(s_last_read_day);
    return diff >= 0 && diff <= 1 ? s_streak : 0;   /* future lastday (TZ/clock step) shows 0 */
}

static void note_reading_today(void)
{
    uint32_t d = today_ymd();
    if (!d || d == s_last_read_day) return;
    if (s_last_read_day && d < s_last_read_day) return;   /* clock stepped back */
    bool consecutive = s_last_read_day &&
                       ymd_day_number(d) - ymd_day_number(s_last_read_day) == 1;
    /* Stored as i16: cap instead of truncating a huge streak. */
    s_streak = consecutive ? (s_streak >= 32767 ? 32767 : s_streak + 1) : 1;
    s_last_read_day = d;
    nvs_handle_t h;
    if (nvs_open("picco_ui", NVS_READWRITE, &h) == ESP_OK) {
        bool ok = nvs_set_i16(h, "streak", (int16_t)s_streak) == ESP_OK;
        ok = ok && nvs_set_u32(h, "lastday", s_last_read_day) == ESP_OK;
        ok = ok && nvs_commit(h) == ESP_OK;
        nvs_close(h);
        if (!ok) ESP_LOGW("picco.hub", "streak save failed");
    }
    dash_award_read_day();   /* dash grows by reading: +XP once a day */
}

static bool night_active_now(void);   /* night schedule, below */

static PetMood pet_mood(void)
{
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    if (ms.busy) return PET_THINK;
    if (night_active_now()) return PET_SLEEPY;   /* moon dash at night */
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    if (lt.tm_year + 1900 >= 2025 && (lt.tm_hour >= 23 || lt.tm_hour < 6)) return PET_SLEEPY;
    if (s_last_read_day && s_last_read_day == today_ymd()) return (s_pet_frame % 3 == 2) ? PET_BLINK : PET_HAPPY;
    return (s_pet_frame % 3 == 2) ? PET_BLINK : PET_IDLE;
}

/* Dash transforms: the ink drop is the resting form, and Dash takes other
 * shapes with the moment -- a rocket while thinking/syncing, a moon when
 * sleepy or dreaming, a star when happy, and on Home it cycles drop -> book
 * -> newspaper as the pet frame ticks. Same ~10u x 10u footprint and face in
 * every form, so headers and sleep screens need no layout changes. */
enum DashForm { DASH_DROP, DASH_BOOK, DASH_NEWS, DASH_ROCKET, DASH_MOON, DASH_STAR };
static DashForm dash_form(PetMood m)
{
    switch (m) {
    case PET_THINK: return DASH_ROCKET;
    case PET_SLEEPY:
    case PET_DREAM: return DASH_MOON;
    case PET_HAPPY: return DASH_STAR;
    default: break;
    }
    static const DashForm cycle[3] = {DASH_DROP, DASH_BOOK, DASH_NEWS};
    return cycle[(s_pet_frame / 2) % 3];
}

/* dash: a round ink drop with a pointed top, little feet and a face.
 * u = pixel unit. Other forms are drawn by the transform block below. */
static bool s_dash_cute_only = false;   /* games: original dash, no transforms */

static void draw_dash_cute(Screen &screen, int x, int y, int u, PetMood m)
{
    /* Harry: "dash needs to be original dash remember? the cute
     * one. on all the games" — the early Ask-menu ink drop with
     * point, feet and face, never the book/rocket/moon/star forms. */
    s_dash_cute_only = true;
    draw_pet(screen, x, y, u, m);
    s_dash_cute_only = false;
}

static void draw_pet(Screen &screen, int x, int y, int u, PetMood m)
{
    if (u < 1) return;
    auto &t = screen.frame().target();
    const Paint ink = Paint::solid(Color::Black), paper = Paint::solid(Color::White);
    const DashForm form = s_dash_cute_only ? DASH_DROP : dash_form(m);
    const int fr = s_pet_frame;
    if (m != PET_SLEEPY && m != PET_DREAM && (fr & 1)) y += u / 2 > 0 ? u / 2 : 1;   /* bob */
    /* sparkles that swap sides each frame, around the lively forms */
    if (form == DASH_STAR || form == DASH_BOOK || form == DASH_NEWS) {
        int sx = (fr & 1) ? x - u : x + 10 * u, sy = y + ((fr >> 1) & 1) * 4 * u;
        t.fill(Rect{(int16_t)(sx + u / 2), (int16_t)sy, (int16_t)(u / 2 > 0 ? u / 2 : 1), (int16_t)(2 * u)}, ink);
        t.fill(Rect{(int16_t)sx, (int16_t)(sy + u / 2), (int16_t)(2 * u), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, ink);
    }
    if (form != DASH_DROP) {
        auto box = [&](int dx, int dy, int w, int h, Paint c, int r = 0) {
            t.fill(Rect{(int16_t)(x + dx * u), (int16_t)(y + dy * u), (int16_t)(w * u), (int16_t)(h * u)}, c, (uint8_t)(r * u));
        };
        auto eyes = [&](int ex, int ey, Paint c) {   /* the same face, two eyes + mouth */
            int e = u / 2 > 0 ? u / 2 : 1;
            if (m == PET_BLINK || m == PET_SLEEPY || m == PET_DREAM) {
                t.fill(Rect{(int16_t)(x + ex * u), (int16_t)(y + ey * u + u / 2), (int16_t)u, (int16_t)e}, c);
                t.fill(Rect{(int16_t)(x + (ex + 3) * u), (int16_t)(y + ey * u + u / 2), (int16_t)u, (int16_t)e}, c);
            } else {
                t.fill(Rect{(int16_t)(x + ex * u), (int16_t)(y + ey * u), (int16_t)u, (int16_t)u}, c);
                t.fill(Rect{(int16_t)(x + (ex + 3) * u), (int16_t)(y + ey * u), (int16_t)u, (int16_t)u}, c);
                t.fill(Rect{(int16_t)(x + (ex + 1) * u + u / 2), (int16_t)(y + (ey + 2) * u), (int16_t)u, (int16_t)e}, c);
            }
        };
        switch (form) {
        case DASH_BOOK:   /* an open book, face on the right page */
            box(0, 2, 10, 7, ink, 1);
            box(1, 3, 3, 5, paper);
            box(6, 3, 3, 5, paper);
            box(1, 4 + (fr & 1), 3, 1, ink); box(1, 6, 3, 1, ink);   /* lines drift as if reading */
            eyes(6, 4, ink);
            box(2, 9, 2, 1, ink); box(6, 9, 2, 1, ink);   /* feet */
            break;
        case DASH_NEWS:   /* a newspaper with a masthead */
            box(1, 1, 8, 8, ink, 1);
            box(2, 2, 6, 2, paper);
            box(2, 5, 2, 3, paper);
            if (fr & 1) box(2, 6, 2, 1, ink);   /* a column line blinks in */
            eyes(5, 5, paper);
            box(2, 9, 2, 1, ink); box(6, 9, 2, 1, ink);
            break;
        case DASH_ROCKET:   /* thinking: nose, window face, fins, flame */
            box(4, 0, 2, 1, ink); box(3, 1, 4, 1, ink);
            box(3, 2, 4, 5, ink, 1);
            box(4, 3, 2, 2, paper, 1);
            box(1, 6, 2, 3, ink); box(7, 6, 2, 3, ink);   /* fins */
            box(4, 7, 2, 1, ink); box(4, 8, 2, 1, ink);
            if (fr & 1) box(5, 9, 1, 1, ink); else box(4, 9, 2, 1, ink);   /* flame flickers */
            for (int i = 0; i < 1 + (fr % 3); ++i)   /* thought dots grow */
                t.fill(Rect{(int16_t)(x + (10 + i) * u), (int16_t)(y + u), (int16_t)u, (int16_t)u}, ink, (uint8_t)(u / 2));
            break;
        case DASH_MOON:   /* a crescent: ink disc with a paper disc over it */
            box(1, 0, 8, 9, ink, 4);
            box(4, 0, 7, 8, paper, 4);
            eyes(1, 4, paper);
            box(9, 1, 1, 1, ink); box(9, 3, 1, 1, ink);
            if (fr & 1) { box(8, 2, 1, 1, ink); box(10, 2, 1, 1, ink); }   /* star twinkles */
            break;
        case DASH_STAR:   /* happy: a stepped star with the face in the middle */
            box(4, 0, 2, 2, ink);
            box(1, 2, 8, 3, ink);
            if (fr & 1) { box(0, 3, 1, 1, ink); box(9, 3, 1, 1, ink); }   /* points pulse */
            box(2, 5, 6, 2, ink);
            box(1, 7, 3, 3, ink); box(6, 7, 3, 3, ink);
            eyes(3, 3, paper);
            break;
        default:
            break;
        }
        return;
    }
    /* the drop's tip, stepped up to a point */
    t.fill(Rect{(int16_t)(x + 4 * u), (int16_t)(y), (int16_t)(2 * u), (int16_t)u}, ink);
    t.fill(Rect{(int16_t)(x + 3 * u), (int16_t)(y + u), (int16_t)(4 * u), (int16_t)u}, ink);
    /* body */
    t.fill(Rect{(int16_t)(x + u), (int16_t)(y + 2 * u), (int16_t)(8 * u), (int16_t)(7 * u)}, ink, (uint8_t)(3 * u));
    /* feet, alternating like little steps */
    t.fill(Rect{(int16_t)(x + 2 * u), (int16_t)(y + 9 * u - ((fr & 1) ? u / 2 : 0)), (int16_t)(2 * u), (int16_t)u}, ink);
    t.fill(Rect{(int16_t)(x + 6 * u), (int16_t)(y + 9 * u - ((fr & 1) ? 0 : u / 2)), (int16_t)(2 * u), (int16_t)u}, ink);
    /* eyes */
    const int ex1 = x + 3 * u, ex2 = x + 6 * u, ey = y + 4 * u;
    switch (m) {
    case PET_BLINK:
    case PET_SLEEPY:
    case PET_DREAM:
        t.fill(Rect{(int16_t)ex1, (int16_t)(ey + u / 2), (int16_t)u, (int16_t)(u / 2 > 0 ? u / 2 : 1)}, paper);
        t.fill(Rect{(int16_t)ex2, (int16_t)(ey + u / 2), (int16_t)u, (int16_t)(u / 2 > 0 ? u / 2 : 1)}, paper);
        break;
    case PET_HAPPY:   /* ^ ^ */
        t.fill(Rect{(int16_t)ex1, (int16_t)(ey + u / 2), (int16_t)(u / 2 > 0 ? u / 2 : 1), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, paper);
        t.fill(Rect{(int16_t)(ex1 + u / 2), (int16_t)ey, (int16_t)(u / 2 > 0 ? u / 2 : 1), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, paper);
        t.fill(Rect{(int16_t)ex2, (int16_t)(ey + u / 2), (int16_t)(u / 2 > 0 ? u / 2 : 1), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, paper);
        t.fill(Rect{(int16_t)(ex2 + u / 2), (int16_t)ey, (int16_t)(u / 2 > 0 ? u / 2 : 1), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, paper);
        break;
    default:
        t.fill(Rect{(int16_t)ex1, (int16_t)ey, (int16_t)u, (int16_t)u}, paper);
        t.fill(Rect{(int16_t)ex2, (int16_t)ey, (int16_t)u, (int16_t)u}, paper);
        break;
    }
    /* mouth */
    if (m == PET_HAPPY) t.fill(Rect{(int16_t)(x + 4 * u), (int16_t)(y + 6 * u), (int16_t)(2 * u), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, paper);
    else if (m != PET_SLEEPY && m != PET_DREAM) t.fill(Rect{(int16_t)(x + 4 * u + u / 2), (int16_t)(y + 6 * u), (int16_t)u, (int16_t)(u / 3 > 0 ? u / 3 : 1)}, paper);
    /* extras beside the head */
    if (m == PET_THINK) {
        for (int i = 0; i < 3; ++i)
            t.fill(Rect{(int16_t)(x + 10 * u + i * u * 3 / 2), (int16_t)(y + 2 * u), (int16_t)u, (int16_t)u}, ink, (uint8_t)(u / 2));
    } else if (m == PET_SLEEPY || m == PET_DREAM) {
        FontId f = u >= 6 ? FONT_M28 : (u >= 3 ? FONT_M20 : FONT_M14);
        draw_text(x + 10 * u, y - u, f, "z");
        if (u >= 3) draw_text(x + 12 * u, y - 4 * u, f, "z");
    }
}


/* ─── Dash animation packs + anime hero ─────────────────────────────
 * Harry: anime-style UI, dash as hero, longer animations stored on
 * the SD card so they don't kill memory. A pack is
 * /sdcard/dash-anim/<pack>/NNN.png (+ optional pack.txt fps=/loop=);
 * frames stream one at a time into a single PSRAM bitmap. No pack
 * (or a bad frame) falls back to the vector anime dash below, which
 * keeps the original cute ink-drop identity: same drop, same face,
 * plus headband, scarf, cape, speed lines and sparkles. */

static void anim_scan_packs(void)
{
    /* SD out (USB drive mode) is "unknown", not "no packs": leave the
     * count at -1 so Settings rescans once the card is back instead
     * of claiming no packs until reboot. */
    if (!picco_sd_mounted()) { s_anim_pack_count = -1; return; }
    s_anim_pack_count = 0;
    DIR *d = opendir(PICCO_ANIM_DIR);
    if (!d) return;
    struct dirent *e;
    int scanned = 0;
    while ((e = readdir(d)) != NULL && scanned < 512 &&
           s_anim_pack_count < PICCO_ANIM_MAX_PACKS) {
        scanned++;
        if (!picco_anim_pack_name_ok(e->d_name)) continue;
        char path[96];
        snprintf(path, sizeof(path), PICCO_ANIM_DIR "/%.31s", e->d_name);
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        /* only offer packs that actually hold a frame */
        DIR *pd = opendir(path);
        if (!pd) continue;
        bool has = false;
        struct dirent *pe;
        int pscan = 0;
        while ((pe = readdir(pd)) != NULL && pscan < 2048) {
            pscan++;
            /* Same name bound the loader enforces: a pack of only
             * over-long frame names was offered, then loaded zero
             * frames and silently stayed vector. */
            if (picco_anim_frame_number(pe->d_name) >= 0 &&
                strlen(pe->d_name) < ANIM_FRAME_NAME_MAX) { has = true; break; }
        }
        closedir(pd);
        if (has) strlcpy(s_anim_packs[s_anim_pack_count++], e->d_name,
                         PICCO_ANIM_NAME_MAX);
    }
    closedir(d);
    /* alphabetical, so the picker order is stable */
    for (int i = 1; i < s_anim_pack_count; i++) {
        char tmp[PICCO_ANIM_NAME_MAX];
        strlcpy(tmp, s_anim_packs[i], sizeof(tmp));
        int j = i - 1;
        while (j >= 0 && strcmp(s_anim_packs[j], tmp) > 0) {
            strlcpy(s_anim_packs[j + 1], s_anim_packs[j], PICCO_ANIM_NAME_MAX);
            j--;
        }
        strlcpy(s_anim_packs[j + 1], tmp, PICCO_ANIM_NAME_MAX);
    }
}

static bool anim_load_pack(void)
{
    if (!s_anim_pack[0]) { s_anim_frame_count = 0; s_anim_loaded[0] = '\0'; return false; }
    /* Card out (USB drive mode / pulled): vector dash for now, and
     * drop the loaded-pack cache so remount reloads it — keeping
     * it meant frames added/replaced on the computer (or a whole
     * swapped card) never showed until reselection/reboot. The
     * selected pack name itself is kept, so hero dash resumes. */
    if (!picco_sd_mounted()) {
        s_anim_loaded[0] = '\0';
        s_anim_pack_count = -1;   /* Settings rescans on remount */
        return false;
    }
    if (strcmp(s_anim_loaded, s_anim_pack) == 0) return s_anim_frame_count > 0;
    strlcpy(s_anim_loaded, s_anim_pack, sizeof(s_anim_loaded));
    s_anim_frame_count = 0;
    s_anim_cfg = picco_anim_parse_cfg(nullptr);
    s_anim_start_us = esp_timer_get_time();
    s_anim_bw1_frame = -1;
    s_anim_failed_frame = -1;   /* retry frames when pack (re)loads */
    if (!s_anim_frames)
        s_anim_frames = (AnimFrame *)heap_caps_malloc(
            sizeof(AnimFrame) * PICCO_ANIM_MAX_FRAMES, MALLOC_CAP_SPIRAM);
    if (!s_anim_frames) return false;
    char dir[96];
    snprintf(dir, sizeof(dir), PICCO_ANIM_DIR "/%.31s", s_anim_pack);
    DIR *d = opendir(dir);
    if (!d) return false;
    struct dirent *e;
    int scanned = 0;
    while ((e = readdir(d)) != NULL && scanned < 4096) {
        scanned++;
        int n = picco_anim_frame_number(e->d_name);
        if (n < 0 || strlen(e->d_name) >= sizeof(s_anim_frames[0].name)) continue;
        /* sorted insert by number, keeping the actual filename;
         * earliest PICCO_ANIM_MAX_FRAMES win regardless of readdir order */
        int i = 0;
        while (i < s_anim_frame_count && s_anim_frames[i].no < n) i++;
        if (i < s_anim_frame_count && s_anim_frames[i].no == n) continue;
        if (s_anim_frame_count >= PICCO_ANIM_MAX_FRAMES) {
            if (n >= s_anim_frames[PICCO_ANIM_MAX_FRAMES - 1].no) continue;
            s_anim_frame_count--;
        }
        for (int j = s_anim_frame_count; j > i; j--) s_anim_frames[j] = s_anim_frames[j - 1];
        s_anim_frames[i].no = n;
        strlcpy(s_anim_frames[i].name, e->d_name, sizeof(s_anim_frames[i].name));
        s_anim_frame_count++;
    }
    closedir(d);
    char cfgpath[112];
    snprintf(cfgpath, sizeof(cfgpath), "%.80s/pack.txt", dir);
    FILE *f = fopen(cfgpath, "rb");
    if (f) {
        char text[256];
        size_t got = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
        text[got] = '\0';
        s_anim_cfg = picco_anim_parse_cfg(text);
    }
    ESP_LOGI("picco.anim", "pack %s: %d frames, %d fps", s_anim_pack,
             s_anim_frame_count, s_anim_cfg.fps);
    return s_anim_frame_count > 0;
}

/* Current pack frame as a w x h BW1 bitmap, or nullptr to fall back.
 * One frame in memory; redecoded only when frame or size changes. */
static const uint8_t *anim_frame_bw1(int w, int h)
{
    if (w < 8 || h < 8 || w > 1024 || h > 1024 || !anim_load_pack()) return nullptr;
    uint32_t elapsed = (uint32_t)((esp_timer_get_time() - s_anim_start_us) / 1000);
    int idx = picco_anim_frame_at(s_anim_frame_count, &s_anim_cfg, elapsed);
    if (idx < 0) return nullptr;
    int frame_no = s_anim_frames[idx].no;
    if (frame_no == s_anim_failed_frame &&
        strcmp(s_anim_bw1_pack, s_anim_pack) == 0) return nullptr;
    if (s_anim_bw1 && s_anim_bw1_frame == frame_no && s_anim_bw1_w == w &&
        s_anim_bw1_h == h && strcmp(s_anim_bw1_pack, s_anim_pack) == 0)
        return s_anim_bw1;
    char path[128];
    snprintf(path, sizeof(path), PICCO_ANIM_DIR "/%.31s/%.23s",
             s_anim_pack, s_anim_frames[idx].name);
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= 0 || st.st_size > 1024 * 1024) {
        s_anim_failed_frame = frame_no;
        strlcpy(s_anim_bw1_pack, s_anim_pack, sizeof(s_anim_bw1_pack));
        return nullptr;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {   /* mark it like a bad frame: no fopen retry every tick */
        s_anim_failed_frame = frame_no;
        strlcpy(s_anim_bw1_pack, s_anim_pack, sizeof(s_anim_bw1_pack));
        return nullptr;
    }
    uint8_t *img = (uint8_t *)heap_caps_malloc((size_t)st.st_size, MALLOC_CAP_SPIRAM);
    uint8_t *gray = (uint8_t *)heap_caps_malloc((size_t)w * h, MALLOC_CAP_SPIRAM);
    size_t got = img ? fread(img, 1, (size_t)st.st_size, f) : 0;
    fclose(f);
    bool ok = img && gray && got == (size_t)st.st_size &&
              picco_fmt_image_sized(img, got, gray, w, h) == ESP_OK;
    free(img);
    if (!ok) {
        free(gray);
        s_anim_failed_frame = frame_no;   /* vector fallback, no retry storm */
        strlcpy(s_anim_bw1_pack, s_anim_pack, sizeof(s_anim_bw1_pack));
        return nullptr;
    }
    size_t bytes = (size_t)((w + 7) / 8) * h;
    uint8_t *bw1 = (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    if (!bw1) {   /* don't re-decode the frame every tick under OOM */
        free(gray);
        s_anim_failed_frame = frame_no;
        strlcpy(s_anim_bw1_pack, s_anim_pack, sizeof(s_anim_bw1_pack));
        return nullptr;
    }
    memset(bw1, 0, bytes);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (gray[y * w + x] < 160)
                bw1[y * ((w + 7) / 8) + x / 8] |= (uint8_t)(0x80 >> (x & 7));
    free(gray);
    free(s_anim_bw1);
    s_anim_bw1 = bw1;
    s_anim_bw1_frame = frame_no;
    s_anim_bw1_w = w;
    s_anim_bw1_h = h;
    strlcpy(s_anim_bw1_pack, s_anim_pack, sizeof(s_anim_bw1_pack));
    return s_anim_bw1;
}

/* Vector anime dash: the cute drop with headband + fluttering tails,
 * scarf, cape, speed lines, sparkles and an 8-beat idle pose cycle
 * (bob, blink, wave, hop, look, sparkle, settle). Footprint 12u. */
static void draw_dash_anime(Screen &screen, int x, int y, int u, PetMood m)
{
    if (u < 1) return;
    auto &t = screen.frame().target();
    const Paint ink = Paint::solid(Color::Black);
    const Paint gray = Paint::solid(Color::DarkGray);
    const Paint lgray = Paint::solid(Color::LightGray);
    int pose = picco_anim_idle_pose((uint32_t)s_pet_frame);
    int hop = (pose == 3) ? -u : 0;
    int lean = (pose == 4) ? u / 2 : 0;
    /* speed lines behind, lengths cycle with the pose */
    for (int i = 0; i < 3; i++) {
        int len = (2 + ((pose + i) % 3)) * u;
        t.fill(Rect{(int16_t)(x - len), (int16_t)(y + (3 + i * 3) * u + hop),
                    (int16_t)len, (int16_t)(u / 2 > 0 ? u / 2 : 1)}, lgray);
    }
    /* cape: stepped gray triangle flowing left, flutter by pose */
    for (int i = 0; i < 5; i++) {
        int cw = (5 - i) * u + ((pose + i) & 1) * u;
        t.fill(Rect{(int16_t)(x + 2 * u - cw), (int16_t)(y + (5 + i) * u + hop),
                    (int16_t)cw, (int16_t)u}, i & 1 ? lgray : gray);
    }
    /* the original cute drop, centre stage */
    PetMood mood = m;
    if (pose == 1 && m == PET_IDLE) mood = PET_BLINK;
    if (pose == 3 && m == PET_IDLE) mood = PET_HAPPY;
    draw_dash_cute(screen, x + u + lean, y + hop, u, mood);
    /* draw_pet bobs the drop on odd frames; the worn bits follow it
     * instead of hovering a half-unit off his head every other beat. */
    const int bob = (mood != PET_SLEEPY && mood != PET_DREAM &&
                     (s_pet_frame & 1)) ? (u / 2 > 0 ? u / 2 : 1) : 0;
    /* headband across the tip + tails fluttering right */
    t.fill(Rect{(int16_t)(x + 3 * u + lean), (int16_t)(y + 2 * u + hop + bob),
                (int16_t)(7 * u), (int16_t)u}, ink);
    t.fill(Rect{(int16_t)(x + 6 * u + lean), (int16_t)(y + 2 * u + hop + bob),
                (int16_t)u, (int16_t)u}, Paint::solid(Color::White));
    int tail = (pose & 1) ? u : 0;
    t.fill(Rect{(int16_t)(x + 10 * u + lean), (int16_t)(y + 2 * u + hop + bob + tail),
                (int16_t)(2 * u), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, ink);
    t.fill(Rect{(int16_t)(x + 10 * u + lean), (int16_t)(y + 3 * u + hop + bob - tail),
                (int16_t)(2 * u), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, gray);
    /* scarf knot + wave arm on the wave beat */
    t.fill(Rect{(int16_t)(x + 4 * u + lean), (int16_t)(y + 8 * u + hop + bob),
                (int16_t)(5 * u), (int16_t)(u / 2 > 0 ? u / 2 : 1)}, gray);
    if (pose == 2) {
        t.fill(Rect{(int16_t)(x + 10 * u), (int16_t)(y + 4 * u + hop + bob),
                    (int16_t)u, (int16_t)(3 * u)}, ink);
        t.fill(Rect{(int16_t)(x + 10 * u), (int16_t)(y + 3 * u + hop + bob),
                    (int16_t)(2 * u), (int16_t)u}, ink);
    }
    /* sparkles on the sparkle beat, star glint otherwise */
    if (pose == 5 || pose == 0) {
        int sx = x + 11 * u, sy = y + u + hop;
        t.fill(Rect{(int16_t)(sx + u / 2), (int16_t)sy, (int16_t)(u / 2 > 0 ? u / 2 : 1),
                    (int16_t)(2 * u)}, ink);
        t.fill(Rect{(int16_t)sx, (int16_t)(sy + u / 2), (int16_t)(2 * u),
                    (int16_t)(u / 2 > 0 ? u / 2 : 1)}, ink);
    }
    /* ground shadow ellipse (stepped) */
    t.fill(Rect{(int16_t)(x + 2 * u), (int16_t)(y + 11 * u), (int16_t)(8 * u),
                (int16_t)(u / 2 > 0 ? u / 2 : 1)}, lgray);
}

/* Hero dash: SD pack frame when one is picked and decodes, else the
 * vector anime dash. Footprint 12u square. */
static void draw_dash_hero(Screen &screen, int x, int y, int u, PetMood m)
{
    if (u < 1) return;
    int w = 12 * u, h = 12 * u;
    const uint8_t *bw1 = anim_frame_bw1(w, h);
    if (bw1) {
        freeink::ui::BitmapRef bmp;
        bmp.data = bw1;
        bmp.width = (int16_t)w;
        bmp.height = (int16_t)h;
        bmp.format = freeink::ui::BitmapFormat::BW1;
        bmp.progmem = false;
        screen.frame().target().bitmap(
            Rect{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h}, bmp,
            freeink::ui::BitmapMode::Stretch);
        return;
    }
    draw_dash_anime(screen, x, y, u, m);
}

static void render_opening(Screen &screen)
{
    /* A book opening: closed cover, then pages fanning from the spine. */
    auto &t = screen.frame().target();
    const int cx = g_w / 2, cy = g_h / 2 - 40, bw = 150, bh = 210;
    if (s_open_frame == 0) {
        t.fill(Rect{(int16_t)(cx - bw / 2), (int16_t)(cy - bh / 2), (int16_t)bw, (int16_t)bh}, Paint::solid(Color::Black), 8);
        t.fill(Rect{(int16_t)(cx - bw / 2 + 14), (int16_t)(cy - 30), (int16_t)(bw - 28), 6}, Paint::solid(Color::White));
    } else {
        int spread = s_open_frame == 1 ? bw / 2 : bw;
        Rect left{(int16_t)(cx - spread), (int16_t)(cy - bh / 2), (int16_t)spread, (int16_t)bh};
        Rect right{(int16_t)cx, (int16_t)(cy - bh / 2), (int16_t)spread, (int16_t)bh};
        t.stroke(left, Paint::solid(Color::Black), 3, 6);
        t.stroke(right, Paint::solid(Color::Black), 3, 6);
        for (int l = 0; l < 6; ++l) {
            int ly = cy - bh / 2 + 30 + l * 26;
            t.fill(Rect{(int16_t)(left.x + 16), (int16_t)ly, (int16_t)(spread - 32), 3}, Paint::solid(Color::Black));
            t.fill(Rect{(int16_t)(right.x + 16), (int16_t)ly, (int16_t)(spread - 32), 3}, Paint::solid(Color::Black));
        }
    }
    char title[64];
    name_without_ext(s_doc_title, title, sizeof(title));
    draw_wrapped(30, cy + bh / 2 + 40, g_w - 60, FONT_M20, title, 2, 6, true);
    if (s_open_loading) {
        draw_pet(screen, cx - 50, cy + bh / 2 + 110, 10, PET_THINK);
        char msg[48];
        unsigned secs = (unsigned)((esp_timer_get_time() - s_open_started_us) / 1000000LL);
        snprintf(msg, sizeof(msg), "Opening... %us", secs);
        draw_text_centered(cx, cy + bh / 2 + 230, FONT_M16, msg, Color::DarkGray);
    }
}

static void draw_toast(Screen &screen)
{
    if (!s_toast[0] || esp_timer_get_time() > s_toast_until_us) return;
    auto &t = screen.frame().target();
    /* Same spot/style everywhere, above the bottom menus, and the
     * text ellipsizes inside the pill: a long toast used to draw
     * past the pill over the menu underneath (Harry). */
    char fit[64];
    ellipsize_to(fit, sizeof(fit), FONT_M16, s_toast, g_w - 80);
    int w = text_width(FONT_M16, fit) + 40;
    if (w > g_w - 40) w = g_w - 40;
    Rect r{(int16_t)((g_w - w) / 2), (int16_t)(g_h - 176), (int16_t)w, 48};
    t.fill(r, Paint::solid(Color::Black), 24);
    draw_text_centered(g_w / 2, r.y + 13, FONT_M16, fit, Color::White);
}

/* ─── Apps ──────────────────────────────────────────────────────────────── */

static char *read_small_file(const char *path, size_t max)
{
    FILE *f = fopen(path, "rb");
    if (!f) return nullptr;
    long sz = -1;
    if (fseek(f, 0, SEEK_END) == 0) sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return nullptr; }
    char *b = nullptr;
    if ((size_t)sz <= max) {
        b = (char *)heap_caps_malloc((size_t)sz + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (b) {
            size_t got = fread(b, 1, (size_t)sz, f);
            if (got != (size_t)sz) { free(b); b = nullptr; }  /* torn read */
            else b[got] = '\0';
        }
    }
    fclose(f);
    return b;
}

static void open_dash_prompt(const char *title, const char *choice);

/* Most-used Apps order (Harry): counts per app identity (builtin
 * type / JSON basename), NVS blob, sorted only on Apps open so
 * tiles never reshuffle while viewing. Snapshot order is reapplied
 * after rescans (Back from a JSON app) until next Apps open. */
struct AppUse { uint32_t hash; uint16_t count; uint16_t pad; };
static AppUse s_app_uses[PICCO_APP_MAX];
static int s_app_use_n = 0;
static bool s_app_uses_loaded = false;
static uint32_t s_apps_order[PICCO_APP_MAX];
static int s_apps_order_n = 0;
static uint32_t app_identity_hash(const AppEntry &a)
{
    const char *id = a.path[0] ? strrchr(a.path, '/') : nullptr;
    id = a.path[0] ? (id ? id + 1 : a.path) : a.type;
    uint32_t h = 2166136261u ^ (a.path[0] ? 0x6a6a6a6au : 0x62626262u);
    for (const unsigned char *t = (const unsigned char *)id; *t; t++) {
        h ^= *t; h *= 16777619u;
    }
    return h ? h : 1;
}
static void app_uses_load(void)
{
    if (s_app_uses_loaded) return;
    s_app_uses_loaded = true;
    nvs_handle_t h;
    if (nvs_open("picco_ui", NVS_READONLY, &h) != ESP_OK) return;
    size_t len = sizeof(s_app_uses);
    if (nvs_get_blob(h, "appuse", s_app_uses, &len) == ESP_OK)
        s_app_use_n = (int)(len / sizeof(AppUse));
    if (s_app_use_n > PICCO_APP_MAX) s_app_use_n = PICCO_APP_MAX;
    nvs_close(h);
}
static uint16_t app_uses_get(uint32_t hash)
{
    app_uses_load();
    for (int i = 0; i < s_app_use_n; i++)
        if (s_app_uses[i].hash == hash) return s_app_uses[i].count;
    return 0;
}
static void app_uses_bump(uint32_t hash)
{
    app_uses_load();
    int slot = -1;
    for (int i = 0; i < s_app_use_n; i++)
        if (s_app_uses[i].hash == hash) slot = i;
    if (slot < 0) {
        if (s_app_use_n < PICCO_APP_MAX) slot = s_app_use_n++;
        else { /* evict least-used stale entry */
            slot = 0;
            for (int i = 1; i < s_app_use_n; i++)
                if (s_app_uses[i].count < s_app_uses[slot].count) slot = i;
        }
        s_app_uses[slot] = {hash, 0, 0};
    }
    if (s_app_uses[slot].count < 0xffff) s_app_uses[slot].count++;
    nvs_handle_t h;
    if (nvs_open("picco_ui", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_blob(h, "appuse", s_app_uses,
                     (size_t)s_app_use_n * sizeof(AppUse));
        nvs_commit(h);
        nvs_close(h);
    }
}
static void apps_attach_uses_and_order(void)
{
    for (int i = 0; i < s_app_count; i++)
        s_apps[i].uses = app_uses_get(app_identity_hash(s_apps[i]));
    if (!s_apps_order_n) return;
    /* Stable reapply of the Apps-open snapshot order. */
    for (int i = 1; i < s_app_count; i++) {
        AppEntry tmp = s_apps[i];
        uint32_t th = app_identity_hash(tmp);
        int tr = s_apps_order_n;
        for (int k = 0; k < s_apps_order_n; k++)
            if (s_apps_order[k] == th) { tr = k; break; }
        int j = i - 1;
        while (j >= 0) {
            uint32_t jh = app_identity_hash(s_apps[j]);
            int jr = s_apps_order_n;
            for (int k = 0; k < s_apps_order_n; k++)
                if (s_apps_order[k] == jh) { jr = k; break; }
            if (jr <= tr) break;
            s_apps[j + 1] = s_apps[j];
            j--;
        }
        s_apps[j + 1] = tmp;
    }
}
static void scan_apps_inner(void);
static void scan_apps(void)
{
    scan_apps_inner();
    apps_attach_uses_and_order();
}
static void scan_apps_inner(void)
{
    /* Tetris, Words, Cantonese, Lock cards, Stocks and Story are firmware,
     * not card files: synthetic first tiles, so they are always in
     * Apps (even with no card) and can't be deleted. */
    s_app_count = 0;
    AppEntry &tet = s_apps[s_app_count++];
    tet.path[0] = '\0';
    strlcpy(tet.name, "Tetris", sizeof(tet.name));
    strlcpy(tet.type, "tetris", sizeof(tet.type));
    AppEntry &wrd = s_apps[s_app_count++];
    wrd.path[0] = '\0';
    strlcpy(wrd.name, "Words", sizeof(wrd.name));
    strlcpy(wrd.type, "words", sizeof(wrd.type));
    AppEntry &can = s_apps[s_app_count++];
    can.path[0] = '\0';
    strlcpy(can.name, "Cantonese", sizeof(can.name));
    strlcpy(can.type, "cantonese", sizeof(can.type));
    AppEntry &lok = s_apps[s_app_count++];
    lok.path[0] = '\0';
    strlcpy(lok.name, "Lock cards", sizeof(lok.name));
    strlcpy(lok.type, "lock", sizeof(lok.type));
    AppEntry &stk = s_apps[s_app_count++];
    stk.path[0] = '\0';
    strlcpy(stk.name, "Stocks", sizeof(stk.name));
    strlcpy(stk.type, "stocks", sizeof(stk.type));
    AppEntry &sty = s_apps[s_app_count++];
    sty.path[0] = '\0';
    strlcpy(sty.name, "Story", sizeof(sty.name));
    strlcpy(sty.type, "story", sizeof(sty.type));
    AppEntry &aim = s_apps[s_app_count++];
    aim.path[0] = '\0';
    strlcpy(aim.name, "AI Manga", sizeof(aim.name));
    strlcpy(aim.type, "aimanga", sizeof(aim.type));
    /* BT Remote removed (Harry: memory/stability, pairing BLE only) */
    /* Timer hub replaces Dash World (Harry): Timer/Stopwatch/Focus tabs */
    AppEntry &dw = s_apps[s_app_count++];
    dw.path[0] = '\0';
    strlcpy(dw.name, "Timer", sizeof(dw.name));
    strlcpy(dw.type, "timerhub", sizeof(dw.type));
    AppEntry &dsy = s_apps[s_app_count++];
    dsy.path[0] = '\0';
    strlcpy(dsy.name, "Dash Says", sizeof(dsy.name));
    strlcpy(dsy.type, "says", sizeof(dsy.type));
    AppEntry &puz = s_apps[s_app_count++];
    puz.path[0] = '\0';
    strlcpy(puz.name, "Daily Puzzle", sizeof(puz.name));
    strlcpy(puz.type, "puzzle", sizeof(puz.type));
    AppEntry &drw = s_apps[s_app_count++];
    drw.path[0] = '\0';
    strlcpy(drw.name, "Draw", sizeof(drw.name));
    strlcpy(drw.type, "draw", sizeof(drw.type));
    AppEntry &hil = s_apps[s_app_count++];
    hil.path[0] = '\0';
    strlcpy(hil.name, "Highlights", sizeof(hil.name));
    strlcpy(hil.type, "highlights", sizeof(hil.type));
    AppEntry &sta = s_apps[s_app_count++];
    sta.path[0] = '\0';
    strlcpy(sta.name, "Stats", sizeof(sta.name));
    strlcpy(sta.type, "stats", sizeof(sta.type));
    /* Maps/Glasses tiles removed (Harry: dead ends) */
    AppEntry &ask = s_apps[s_app_count++];
    ask.path[0] = '\0';
    strlcpy(ask.name, "AskReddit", sizeof(ask.name));
    strlcpy(ask.type, "askreddit", sizeof(ask.type));
    /* r/pics app removed (Harry); Reddit/AskReddit stay */
    AppEntry &red = s_apps[s_app_count++];
    red.path[0] = '\0';
    strlcpy(red.name, "Reddit", sizeof(red.name));
    strlcpy(red.type, "reddit", sizeof(red.type));
    /* Muse-generated doomscroll tiles (same engine as Dash News:
     * resume, Back history, early prefetch all apply). */
    AppEntry &trv = s_apps[s_app_count++];
    trv.path[0] = '\0';
    strlcpy(trv.name, "Trivia", sizeof(trv.name));
    strlcpy(trv.type, "trivia", sizeof(trv.type));
    AppEntry &adv = s_apps[s_app_count++];
    adv.path[0] = '\0';
    strlcpy(adv.name, "Adventure", sizeof(adv.name));
    strlcpy(adv.type, "adventure", sizeof(adv.type));
    AppEntry &his = s_apps[s_app_count++];
    his.path[0] = '\0';
    strlcpy(his.name, "History", sizeof(his.name));
    strlcpy(his.type, "history", sizeof(his.type));
    /* Glasses removed (Harry: memory/stability, pairing BLE only) */
    const int builtins = s_app_count;
    s_apps_hidden = 0;
    DIR *d = opendir(PICCO_APPS_DIR);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!picco_app_file_name(e->d_name)) continue;
        if (s_app_count >= PICCO_APP_MAX) { s_apps_hidden++; continue; }
        AppEntry &a = s_apps[s_app_count];
        memset(&a, 0, sizeof(a));   /* never stale name/type from a prior scan */
        if (snprintf(a.path, sizeof(a.path), PICCO_APPS_DIR "/%s", e->d_name) >=
            (int)sizeof(a.path)) {
            s_apps_hidden++;   /* truncated path would open a different app */
            continue;
        }
        struct stat st;
        if (stat(a.path, &st) != 0 || !S_ISREG(st.st_mode))
            continue;   /* a folder named x.json is not an app */
        /* Stem only, cut whole: truncating the full name first let
         * strrchr find a dot inside a long stem and chop the tile
         * name at the wrong place. */
        size_t stem = strlen(e->d_name) - 5;   /* ".json" */
        if (stem >= sizeof(a.name)) stem = sizeof(a.name) - 1;
        memcpy(a.name, e->d_name, stem);
        a.name[stem] = '\0';
        trim_utf8_tail(a.name);
        /* Head only (8 KB in PSRAM): name/type after a long desc
         * used to fall past a 2 KB head, listing by filename with
         * no type and opening as "unsupported". A huge or damaged
         * file still lists and reports on tap. */
        FILE *f = fopen(a.path, "rb");
        if (f) {
            /* Static, not stack: Back from a game rescanned Apps with
             * this on the 16 KB UI stack (Words Back reboot). */
            static EXT_RAM_BSS_ATTR char head[8192];
            size_t got = fread(head, 1, sizeof(head) - 1, f);
            fclose(f);
            head[got] = '\0';
            char buf[48];
            if (picco_app_json_string(head, "name", buf, sizeof(buf)))
                strlcpy(a.name, buf, sizeof(a.name));
            /* Straight into the 16-byte field: an over-long type is
             * refused whole instead of truncating into a lookalike. */
            picco_app_json_string(head, "type", a.type, sizeof(a.type));
        }
        /* Dashboard merged into Weather, Briefing is lock-only
         * (Harry): their JSON files stay harmless on the card but
         * no longer list as tiles. */
        if (strcmp(a.type, "dashboard") == 0 ||
            strcmp(a.type, "briefing") == 0 ||
            picco_app_name_cmp(a.name, "Briefing") == 0 ||
            picco_app_name_cmp(a.name, "Dashboard") == 0)
            continue;
        s_app_count++;
    }
    closedir(d);
    /* Stable tile order (builtins keep their fixed front spots):
     * readdir order made tiles jump between scans, so the focus
     * ring and pages pointed at different apps after Back. */
    for (int i = builtins + 1; i < s_app_count; i++) {
        AppEntry tmp = s_apps[i];
        int j = i - 1;
        while (j >= builtins &&
               (picco_app_name_cmp(s_apps[j].name, tmp.name) > 0 ||
                (picco_app_name_cmp(s_apps[j].name, tmp.name) == 0 &&
                 strcmp(s_apps[j].path, tmp.path) > 0))) {
            s_apps[j + 1] = s_apps[j];
            j--;
        }
        s_apps[j + 1] = tmp;
    }
    /* Identical tile names are indistinguishable: number the later
     * ones so Harry can tell them apart -- including a JSON app
     * named like a builtin tile ("Tetris" twice), which the old
     * JSON-only run never numbered. The suffix always fits: a
     * full-length name is trimmed whole to make room, or the
     * duplicates stayed identical. */
    char base[48] = "";
    for (int i = builtins, run = 1; i < s_app_count; i++) {
        if (i > builtins && picco_app_name_cmp(s_apps[i].name, base) == 0)
            run++;
        else {
            run = 1;
            strlcpy(base, s_apps[i].name, sizeof(base));
        }
        int eff = run;
        for (int b = 0; b < builtins; b++)
            if (picco_app_name_cmp(s_apps[b].name, base) == 0) { eff++; break; }
        if (eff > 1) {
            char suffix[16];
            snprintf(suffix, sizeof(suffix), " %d", eff);
            size_t sl = strlen(suffix);
            size_t nl = strlen(s_apps[i].name);
            if (nl + sl >= sizeof(s_apps[i].name)) {
                nl = sizeof(s_apps[i].name) - 1 - sl;
                s_apps[i].name[nl] = '\0';
                trim_utf8_tail(s_apps[i].name);
                nl = strlen(s_apps[i].name);
            }
            memcpy(s_apps[i].name + nl, suffix, sl + 1);
        }
    }
}

/* Rescan without losing Harry's place: keep the focus ring on the
 * same app (by path, or builtin type) even if a new app sorted in
 * before it, and keep the page that app is on. */
static void scan_apps_preserving(void)
{
    char keep[96] = "";
    if (s_apps_focus >= 0 && s_apps_focus < s_app_count)
        strlcpy(keep, s_apps[s_apps_focus].path[0]
                          ? s_apps[s_apps_focus].path
                          : s_apps[s_apps_focus].type,
                sizeof(keep));
    scan_apps();
    if (keep[0]) {
        for (int i = 0; i < s_app_count; i++) {
            const char *id = s_apps[i].path[0] ? s_apps[i].path
                                               : s_apps[i].type;
            if (strcmp(id, keep) == 0) { s_apps_focus = i; break; }
        }
    }
    if (s_apps_focus >= s_app_count)
        s_apps_focus = s_app_count > 0 ? s_app_count - 1 : -1;
    if (s_apps_focus >= 0) s_apps_page = s_apps_focus / APPS_PER_PAGE;
}

static const char *app_type(void)
{
    const cJSON *t = s_app ? cJSON_GetObjectItem(s_app, "type") : nullptr;
    return cJSON_IsString(t) ? t->valuestring : "";
}

static const cJSON *app_list(const char *key) { return s_app ? cJSON_GetObjectItem(s_app, key) : nullptr; }
/* cJSON_GetArraySize also counts object children; app lists must be
 * real arrays or a malformed app renders its object's values. */
static int app_array_size(const char *key)
{
    const cJSON *a = app_list(key);
    return cJSON_IsArray(a) ? cJSON_GetArraySize(a) : 0;
}

static bool save_app_state(void)
{
    if (!s_app_state_path[0]) return true;   /* known no-state app */
    /* tmp + .bak swap: truncating in place lost the only copy of the
     * checklist/index on a power cut mid-write (FAT rename doesn't
     * overwrite, so the old file moves aside first, restored on fail). */
    char tmp[120], bak[120];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", s_app_state_path) >= (int)sizeof(tmp) ||
        snprintf(bak, sizeof(bak), "%s.bak", s_app_state_path) >= (int)sizeof(bak))
        return false;
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fprintf(f, "%llu %d\n", (unsigned long long)s_app_checks, s_app_idx) > 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp); return false; }
    remove(bak);
    bool had = rename(s_app_state_path, bak) == 0;
    if (rename(tmp, s_app_state_path) != 0) {
        if (had) rename(bak, s_app_state_path);
        remove(tmp);
        return false;
    }
    if (had) remove(bak);
    return true;
}

static bool open_app_inner(int i);
static bool open_app(int i, bool count_use)
{
    uint32_t hash = (i >= 0 && i < s_app_count)
                        ? app_identity_hash(s_apps[i]) : 0;
    bool ok = open_app_inner(i);
    if (ok && count_use && hash) app_uses_bump(hash);
    return ok;
}
static bool open_app_inner(int i)
{
    if (i < 0 || i >= s_app_count) return false;
    if (s_page == HUB_HOME || s_page == HUB_APPS) s_app_return = s_page;
    s_apps_focus = i;   /* resume records the app actually opened */
    /* Builtin tiles have no file; a JSON app that happens to use a
     * builtin type name (trivia/story/...) must open its own file,
     * not be hijacked by the tile dispatch below. */
    bool builtin = s_apps[i].path[0] == '\0';
    if (builtin && strcmp(s_apps[i].type, "tetris") == 0) { open_tetris(); return true; }
    if (builtin && strcmp(s_apps[i].type, "words") == 0) { open_words(); return true; }
    if (builtin && strcmp(s_apps[i].type, "cantonese") == 0) { open_cantonese(); return true; }
    if (builtin && strcmp(s_apps[i].type, "lock") == 0) { open_lock(); return true; }
    if (builtin && strcmp(s_apps[i].type, "stocks") == 0) { open_stocks(); return true; }
    if (builtin && strcmp(s_apps[i].type, "story") == 0) {
        open_story(PICCO_STORY_MODE_STORY); return true;
    }
    if (builtin && strcmp(s_apps[i].type, "aimanga") == 0) {
        open_story(PICCO_STORY_MODE_MANGA); return true;
    }
    if (builtin && strcmp(s_apps[i].type, "timerhub") == 0) { open_pomo(); return true; }
    if (builtin && strcmp(s_apps[i].type, "says") == 0) { open_says(false); return true; }
    if (builtin && strcmp(s_apps[i].type, "puzzle") == 0) { open_puzzle(true); return true; }
    if (builtin && strcmp(s_apps[i].type, "draw") == 0) { open_draw(); return true; }
    if (builtin && strcmp(s_apps[i].type, "highlights") == 0) { open_highlights(); return true; }
    if (builtin && strcmp(s_apps[i].type, "stats") == 0) { open_stats(); return true; }
    if (builtin && strcmp(s_apps[i].type, "maps") == 0) { open_maps(); return true; }
    if (builtin && strcmp(s_apps[i].type, "askreddit") == 0) { open_reddit(PICCO_REDDIT_ASK); return true; }
    if (builtin && strcmp(s_apps[i].type, "rpics") == 0) { open_reddit(PICCO_REDDIT_PICS); return true; }
    if (builtin && strcmp(s_apps[i].type, "reddit") == 0) {
        s_reddit_return = HUB_APPS;
        s_reddit_pick = true; enter_page(HUB_REDDIT); return true;
    }
    if (builtin && strcmp(s_apps[i].type, "trivia") == 0) {
        open_dash_prompt("Trivia", "Trivia topics doomscroll - each article is "
                         "one trivia question as the headline, bullets "
                         "are clues, the answer is the last bullet");
        return true;
    }
    if (builtin && strcmp(s_apps[i].type, "adventure") == 0) {
        open_dash_prompt("Adventure", "Choose your adventure - each article is one "
                         "story scene, bullets tell the scene, "
                         "SUGGESTIONS are the choices for what dash "
                         "does next");
        return true;
    }
    if (builtin && strcmp(s_apps[i].type, "history") == 0) {
        open_dash_prompt("History", "History doomscroll - fascinating true "
                         "history stories, each article one event or "
                         "person, exact dates in the bullets");
        return true;
    }
    if (s_app) { cJSON_Delete(s_app); s_app = nullptr; }
    struct stat ast;
    if (stat(s_apps[i].path, &ast) != 0 || !S_ISREG(ast.st_mode)) {
        toast("That app file is missing - reopen Apps");
        return false;
    }
    if (ast.st_size > 64 * 1024) {
        toast("That app file is too large");
        return false;
    }
    char *js = read_small_file(s_apps[i].path, 64 * 1024);
    /* A BOM from a Windows editor is not damage. */
    const char *body = js;
    if (body && (unsigned char)body[0] == 0xEF &&
        (unsigned char)body[1] == 0xBB && (unsigned char)body[2] == 0xBF)
        body += 3;
    s_app = body ? cJSON_Parse(body) : nullptr;
    free(js);
    if (!s_app || !cJSON_IsObject(s_app)) {
        if (s_app) { cJSON_Delete(s_app); s_app = nullptr; }
        toast("That app's file is damaged");
        return false;
    }
    if (snprintf(s_app_state_path, sizeof(s_app_state_path), "%s.st",
                 s_apps[i].path) >= (int)sizeof(s_app_state_path))
        s_app_state_path[0] = '\0';   /* no state rather than a shared one */
    s_app_idx = 0;
    s_app_flag = false;
    s_app_checks = 0;
    s_timer_end_us = 0;
    s_timer_left_drawn = -1;
    for (int attempt = 0; attempt < 2; attempt++) {
        char spath[120];
        if (!s_app_state_path[0]) break;
        if (snprintf(spath, sizeof(spath), "%s%s", s_app_state_path,
                     attempt ? ".bak" : "") >= (int)sizeof(spath))
            break;
        FILE *f = fopen(spath, "rb");
        if (!f) continue;
        char line[64] = "";
        bool got = fgets(line, sizeof(line), f) != nullptr;
        fclose(f);
        if (!got) continue;
        uint64_t c = 0;
        int idx = 0;
        /* Strict: a torn state falls through to the .bak instead
         * of inventing marks. Old 32-bit-mark files parse the same. */
        if (!picco_app_state_parse(line, &c, &idx)) continue;
        s_app_checks = c;
        s_app_idx = idx;
        break;
    }
    if (strcmp(app_type(), "quotes") == 0) {
        int n = app_array_size("lines");
        time_t now = time(nullptr);
        struct tm lt = {};
        localtime_r(&now, &lt);
        if (n > 0 && lt.tm_year + 1900 >= 2025)
            /* One a day, Harry's day: UTC flipped the quote at 4 pm. */
            s_app_idx = picco_app_quote_idx(
                picco_lock_local_day((int64_t)now, lt.tm_hour,
                                     lt.tm_min, lt.tm_sec), n);
    }
    if (strcmp(app_type(), "dashboard") == 0) {
        picco_store_load_cached_text("dashboard");
        const cJSON *u = app_list("url");
        if (cJSON_IsString(u) && heavy_gate("Dashboard") &&
            picco_store_fetch_text_start(u->valuestring) != ESP_OK)
            toast("Couldn't start dashboard - check Wi-Fi/SD");
    }
    if (strcmp(app_type(), "timer") == 0) {
        const cJSON *mins = app_list("minutes");
        if (cJSON_IsArray(mins) && cJSON_GetArraySize(mins) > 0) {
            int m0 = cJSON_GetArrayItem(mins, 0)->valueint;
            s_timer_min = m0 < 1 ? 1 : (m0 > 180 ? 180 : m0);
        }
        if (s_app_idx > 0 && s_app_idx <= 180) s_timer_min = s_app_idx;   /* the last one you set */
    }
    if (strcmp(app_type(), "weather") == 0) {   /* through your Apps Script (it asks Open-Meteo) */
        bool have_saved = picco_store_load_cached_text("weather");
        char gas[256] = {0}, token[128] = {0};
        picco_sync_get_credentials(gas, sizeof(gas), token, sizeof(token));
        const cJSON *la = app_list("lat"), *lo = app_list("lon"), *city = app_list("city");
        s_weather_url[0] = '\0';
        if (gas[0] && token[0]) {
            /* Coordinates are a pair: one missing/absurd value must
             * not mix Vancouver's latitude with somewhere else's
             * longitude. No pair at all means Vancouver. */
            double lat = 49.28, lon = -123.12;
            if (cJSON_IsNumber(la) && cJSON_IsNumber(lo) &&
                la->valuedouble >= -90 && la->valuedouble <= 90 &&
                lo->valuedouble >= -180 && lo->valuedouble <= 180) {
                lat = la->valuedouble;
                lon = lo->valuedouble;
            }
            char city_q[128]; size_t ci = 0;
            const char *city_s = cJSON_IsString(city) && city->valuestring[0]
                                     ? city->valuestring : "Vancouver";
            bool city_ok = true;
            for (const char *q = city_s; *q; q++) {
                unsigned char ch = (unsigned char)*q;
                size_t need = ((ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||
                               (ch>='0'&&ch<='9')||ch=='-'||ch=='_') ? 1 : 3;
                if (ci + need >= sizeof(city_q)) { city_ok = false; break; }
                if (need == 1) city_q[ci++] = (char)ch;
                else { snprintf(city_q+ci, sizeof(city_q)-ci, "%%%02X", ch); ci += 3; }
            }
            if (!city_ok) strlcpy(city_q, "Vancouver", sizeof(city_q));
            else city_q[ci] = '\0';
            /* Token encoded too: a raw & or # in it would split the
             * query and the script would see a different token. */
            char token_q[128 * 3]; size_t ti = 0;
            for (const char *q = token; *q && ti + 4 < sizeof(token_q); q++) {
                unsigned char ch = (unsigned char)*q;
                if ((ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||
                    ch=='-'||ch=='_'||ch=='.'||ch=='~')
                    token_q[ti++] = (char)ch;
                else { snprintf(token_q+ti, sizeof(token_q)-ti, "%%%02X", ch); ti += 3; }
            }
            token_q[ti] = '\0';
            int wn = snprintf(s_weather_url, sizeof(s_weather_url), "%s%saction=weather&token=%s&lat=%.3f&lon=%.3f&city=%s", gas, strchr(gas, '?') ? "&" : "?", token_q,
                     lat, lon, city_q);
            if (wn < 0 || wn >= (int)sizeof(s_weather_url)) {
                s_weather_url[0] = '\0';
                toast("Weather link too long");
            } else if (heavy_gate("Weather") &&
                       picco_store_fetch_text_start_as(s_weather_url, "weather") != ESP_OK)
                toast("Couldn't start weather - check Connect/SD");
        } else if (!have_saved) {
            /* Saved weather on screen needs no nag every open. */
            toast("Weather needs Drive sync linked (Connect)");
        }
    }
    enter_page(HUB_APP);
    return true;
}

static void row_box(Screen &screen, Rect r, bool focused, const char *title, const char *sub, int hit_row)
{
    auto &t = screen.frame().target();
    if (focused) t.fill(r, Paint::solid(Color::Black), 12);
    else t.stroke(r, Paint::solid(Color::Black), 2, 12);
    char tbuf[96], sbuf[128];
    ellipsize_to(tbuf, sizeof(tbuf), FONT_M16, title, r.width - 32);
    draw_text(r.x + 16, r.y + 10, FONT_M16, tbuf, focused ? Color::White : Color::Black);
    if (sub && sub[0]) {
        ellipsize_to(sbuf, sizeof(sbuf), FONT_M14, sub, r.width - 32);
        draw_text(r.x + 16, r.y + 38, FONT_M14, sbuf, focused ? Color::White : Color::DarkGray);
    }
    if (hit_row >= 0) screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + hit_row));
}

static const uint8_t *app_icon_for(const char *type)
{
    if (!type) return PICCO_ICON_APPS;
    if (strcmp(type, "timer") == 0 || strcmp(type, "stopwatch") == 0 || strcmp(type, "countdown") == 0)
        return PICCO_ICON_RECENT;
    if (strcmp(type, "checklist") == 0) return PICCO_ICON_BOOK;
    if (strcmp(type, "quotes") == 0) return PICCO_ICON_MUSE;
    if (strcmp(type, "flashcards") == 0) return PICCO_ICON_CATALOG;
    if (strcmp(type, "weather") == 0) return PICCO_ICON_WEATHER;
    if (strcmp(type, "dashboard") == 0) return PICCO_ICON_NEWS;
    if (strcmp(type, "tetris") == 0) return PICCO_ICON_COMICS;
    if (strcmp(type, "words") == 0) return PICCO_ICON_STAR;
    if (strcmp(type, "cantonese") == 0) return PICCO_ICON_FACE;
    if (strcmp(type, "lock") == 0) return PICCO_ICON_MOON;
    if (strcmp(type, "stocks") == 0) return PICCO_ICON_STORE;
    if (strcmp(type, "story") == 0) return PICCO_ICON_BOOK;
    if (strcmp(type, "aimanga") == 0) return PICCO_ICON_COMICS;
    if (strcmp(type, "btremote") == 0) return PICCO_ICON_RECENT;
    if (strcmp(type, "timerhub") == 0) return PICCO_ICON_FACE;
    if (strcmp(type, "says") == 0) return PICCO_ICON_FACE;
    if (strcmp(type, "puzzle") == 0) return PICCO_ICON_STAR;
    if (strcmp(type, "draw") == 0) return PICCO_ICON_COMICS;
    if (strcmp(type, "askreddit") == 0) return PICCO_ICON_ASKREDDIT;
    if (strcmp(type, "rpics") == 0) return PICCO_ICON_PICS;
    if (strcmp(type, "reddit") == 0) return PICCO_ICON_REDDIT;
    if (strcmp(type, "trivia") == 0) return PICCO_ICON_STAR;
    if (strcmp(type, "adventure") == 0) return PICCO_ICON_BOOK;
    if (strcmp(type, "history") == 0) return PICCO_ICON_CATALOG;
    return PICCO_ICON_APPS;
}

/* Apps: full-page 4x4 grid, swipe/Prev/Next/side paging.
 * No app store (Harry): just more app pages. */
static void render_apps(Screen &screen)
{
    draw_header(screen, "Apps", true);
    if (s_app_count < 0) s_app_count = 0;
    if (s_app_count > PICCO_APP_MAX) s_app_count = PICCO_APP_MAX;
    const int pages = s_app_count > 0 ? (s_app_count + APPS_PER_PAGE - 1) / APPS_PER_PAGE : 1;
    if (s_apps_page >= pages) s_apps_page = pages - 1;
    if (s_apps_page < 0) s_apps_page = 0;
    if (s_apps_focus >= s_app_count) s_apps_focus = s_app_count > 0 ? s_app_count - 1 : -1;
    const int cols = 4, gap = 8, top = 76;
    const int tw = (g_w - 28 - (cols - 1) * gap) / cols;
    const int th = 150;
    for (int k = 0; k < APPS_PER_PAGE; ++k) {
        int g = s_apps_page * APPS_PER_PAGE + k;
        if (g >= s_app_count) break;
        Rect r{(int16_t)(14 + (k % cols) * (tw + gap)), (int16_t)(top + (k / cols) * (th + gap)),
               (int16_t)tw, (int16_t)th};
        bool f = s_keys_used && s_apps_focus == g;
        draw_tile3d(screen, r, f, g);
        int bob = ((g + s_pet_frame) & 7) == 0 ? -2 : 0;
        draw_icon_big(screen, r.x + (tw - 44) / 2, r.y + 30 + bob, 44, app_icon_for(s_apps[g].type), f);
        char label[48];
        ellipsize_to(label, sizeof(label), FONT_M14, s_apps[g].name, tw - 12);
        draw_text_centered(r.x + tw / 2, r.y + th - 40, FONT_M14, label, f ? Color::White : Color::Black);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_APP_GRID_BASE + k));
    }
    if (s_app_count == 0)
        draw_wrapped(30, 220, g_w - 60, FONT_M14, "No apps yet. Ask Muse to make one.", 3, 4, true, Color::DarkGray);
    if (pages > 1) {
        char pg[48];
        if (s_apps_hidden > 0)
            snprintf(pg, sizeof(pg), "%d / %d  (+%d more on card)",
                     s_apps_page + 1, pages, s_apps_hidden);
        else
            snprintf(pg, sizeof(pg), "%d / %d", s_apps_page + 1, pages);
        draw_button(screen, Rect{14, 714, 130, 54}, "< Prev", ACT_PICCO_APPS_PREV, s_apps_page > 0);
        draw_text_centered(g_w / 2, 732, FONT_M16, pg, Color::DarkGray);
        draw_button(screen, Rect{(int16_t)(g_w - 144), 714, 130, 54}, "Next >",
                    ACT_PICCO_APPS_NEXT, s_apps_page + 1 < pages);
    }
}

static void render_store(Screen &screen)
{
    draw_header(screen, "Picco Store", true);
    picco_store_status_t st = {}, own = {};
    picco_store_get_status(&st);
    picco_store_get_status_for("store", &own);
    draw_text(16, 66, FONT_M14, own.status[0] ? own.status : "Press Power to install", Color::DarkGray);
    if (!s_store_items) return;
    int first = s_store_focus >= 7 ? s_store_focus - 6 : 0;
    for (int k = 0; k < 7 && first + k < s_store_count; ++k) {
        int i = first + k;
        const picco_store_item_t &it = s_store_items[i];
        char title[80], sub[120];
        snprintf(title, sizeof(title), "%.40s%s", it.name, it.installed ? "   (installed)" : "");
        snprintf(sub, sizeof(sub), "%.10s  ·  %.70s", it.kind, it.desc);
        row_box(screen, Rect{14, (int16_t)(94 + k * 96), (int16_t)(g_w - 28), 88}, s_keys_used && s_store_focus == i, title, sub, k);
    }
    if (s_store_count == 0 && !st.busy)
        draw_wrapped(30, 200, g_w - 60, FONT_M14, "The catalog is empty. Tap Refresh catalog (needs Wi-Fi).", 3, 4, true, Color::DarkGray);
    draw_button(screen, Rect{(int16_t)(g_w / 2 - 110), (int16_t)(g_h - 60), 220, 48},
                own.busy ? "Refreshing..." : st.busy ? "Busy..." : "Refresh catalog",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 7), !st.busy);
}

static void store_reload(void)
{
    if (!s_store_items)
        s_store_items = (picco_store_item_t *)heap_caps_calloc(PICCO_STORE_MAX, sizeof(picco_store_item_t), MALLOC_CAP_SPIRAM);
    s_store_count = s_store_items ? picco_store_items(s_store_items, PICCO_STORE_MAX) : 0;
    if (s_store_count < 0) s_store_count = 0;
    if (s_store_count > PICCO_STORE_MAX) s_store_count = PICCO_STORE_MAX;
    if (s_store_focus >= s_store_count) s_store_focus = s_store_count ? s_store_count - 1 : 0;
}

static void open_apps_store(void)
{
    /* Most-used first across the 4x4 pages (Harry), stable ties in
     * canonical order; resort only here, never while viewing. */
    s_apps_order_n = 0;
    scan_apps();
    for (int i = 1; i < s_app_count; i++) {
        AppEntry tmp = s_apps[i];
        int j = i - 1;
        while (j >= 0 && s_apps[j].uses < tmp.uses) {
            s_apps[j + 1] = s_apps[j];
            j--;
        }
        s_apps[j + 1] = tmp;
    }
    s_apps_order_n = s_app_count;
    for (int i = 0; i < s_app_count; i++)
        s_apps_order[i] = app_identity_hash(s_apps[i]);
    s_apps_focus = s_app_count > 0 ? 0 : -1;
    s_apps_page = 0;
    enter_page(HUB_APPS);
}

/* Tap/Select on a store item, from the full catalog or the Get-more
 * preview rows: install it, or open it if it's an installed app. */
static void store_activate(int idx)
{
    if (idx < 0 || idx >= s_store_count || !s_store_items) return;
    const picco_store_item_t &it = s_store_items[idx];
    if (!it.installed) { if (heavy_gate("Store")) picco_store_install_start(idx); }
    else if (strcmp(it.kind, "app") == 0) {
        scan_apps();
        char want[48];
        snprintf(want, sizeof(want), "%s.json", it.id);
        for (int i = 0; i < s_app_count; ++i) {
            const char *base = strrchr(s_apps[i].path, '/');
            if (base && strcmp(base + 1, want) == 0) { open_app(i); return; }
        }
    } else toast("Already installed");
}

/* ─── Built-in apps (on the card the first time; delete any you don't want) ── */
struct BuiltinApp { const char *file; const char *json; };
static const BuiltinApp BUILTIN_APPS[] = {
    {"timer.json", "{\"type\":\"timer\",\"name\":\"Timer\",\"minutes\":[5,10,15,25,45,60]}"},
    {"stopwatch.json", "{\"type\":\"stopwatch\",\"name\":\"Stopwatch\"}"},
    {"weather.json", "{\"type\":\"weather\",\"name\":\"Vancouver weather\",\"city\":\"Vancouver\",\"lat\":49.28,\"lon\":-123.12}"},
    {"focus-timer.json", "{\"type\":\"timer\",\"name\":\"Focus timer\",\"minutes\":[25,5,15,45]}"},
    {"morning-routine.json", "{\"type\":\"checklist\",\"name\":\"Morning routine\",\"items\":[\"Glass of water\",\"Stretch for 5 minutes\",\"Make the bed\",\"Plan the top 3 tasks\",\"Read 10 pages\"]}"},
    {"spanish-verbs.json", "{\"type\":\"flashcards\",\"name\":\"Spanish verbs\",\"cards\":[[\"ser\",\"to be (permanent)\"],[\"estar\",\"to be (state, place)\"],[\"tener\",\"to have\"],[\"hacer\",\"to do, to make\"],[\"ir\",\"to go\"],[\"poder\",\"to be able to\"],[\"decir\",\"to say\"],[\"querer\",\"to want\"],[\"saber\",\"to know (facts)\"],[\"ver\",\"to see\"],[\"dar\",\"to give\"],[\"venir\",\"to come\"]]}"},
    {"dash-notes.json", "{\"type\":\"quotes\",\"name\":\"Dash notes\",\"lines\":[\"Briefing first, doomscroll never.\",\"One chapter is a whole win.\",\"Dash saved your place.\",\"News can wait until the page is done.\",\"Small screen, big library.\",\"Transform: drop, book, rocket, moon.\",\"Read a little, every day.\"]}"},
    {"french-basics.json", "{\"type\":\"flashcards\",\"name\":\"French basics\",\"cards\":[[\"bonjour\",\"hello\"],[\"merci\",\"thank you\"],[\"s'il vous plait\",\"please\"],[\"oui / non\",\"yes / no\"],[\"au revoir\",\"goodbye\"],[\"excusez-moi\",\"excuse me\"],[\"combien\",\"how much\"],[\"ou sont les toilettes\",\"where is the bathroom\"],[\"je ne comprends pas\",\"I do not understand\"],[\"a demain\",\"see you tomorrow\"]]}"},
    {"reading-reset.json", "{\"type\":\"checklist\",\"name\":\"Reading reset\",\"items\":[\"Sync fresh news\",\"Read the briefing\",\"Pick one long article\",\"Read 10 pages of a book\",\"Check tomorrow's weather\"]}"},
    {"new-year.json", "{\"type\":\"countdown\",\"name\":\"New Year countdown\",\"date\":\"2027-01-01\",\"label\":\"until the new year\"}"},
};
#define BUILTIN_APPS_VERSION 2

static void ensure_builtin_apps(void)
{
    if (!picco_sd_mounted()) return;
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open("picco_cfg", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_get_u8(h, "apps_v", &v);
    if (v < BUILTIN_APPS_VERSION) {
        mkdir(PICCO_APPS_DIR, 0775);
        bool all = true;
        for (const BuiltinApp &a : BUILTIN_APPS) {
            char path[96], tmp[104];
            snprintf(path, sizeof(path), PICCO_APPS_DIR "/%s", a.file);
            struct stat st;
            if (stat(path, &st) == 0 && S_ISREG(st.st_mode) &&
                st.st_size > 0) {
                /* Installed - unless it is torn (not JSON at all), in
                 * which case it would list as a damaged tile forever.
                 * A user-edited builtin still starts with { (or BOM)
                 * and is left alone. */
                FILE *chk = fopen(path, "rb");
                int c0 = chk ? fgetc(chk) : EOF;
                if (chk) fclose(chk);
                if (c0 == '{' || c0 == 0xEF) continue;
            }
            /* tmp+rename, checked: a partial builtin used to count as
             * installed forever, and the version bumped even when the
             * card write failed outright. */
            snprintf(tmp, sizeof(tmp), "%s.tmp", path);
            FILE *f = fopen(tmp, "wb");
            bool ok = f && fputs(a.json, f) >= 0;
            if (f && fclose(f) != 0) ok = false;
            if (ok) { remove(path); ok = rename(tmp, path) == 0; }
            if (!ok) { remove(tmp); all = false; }
        }
        if (all && nvs_set_u8(h, "apps_v", BUILTIN_APPS_VERSION) == ESP_OK &&
            nvs_commit(h) == ESP_OK) {
            ESP_LOGI("picco.hub", "built-in apps put on the card");
        } else {
            ESP_LOGW("picco.hub", "built-in apps incomplete; retry next boot");
        }
    }
    nvs_close(h);
}

/* Big seven-segment digits, laid out for the Picco held sideways (landscape):
 * (u, v) is landscape, u along the long side (portrait y), v down (portrait x reversed). */
static void fill_landscape(Screen &screen, int u, int v, int w, int h)
{
    screen.frame().target().fill(Rect{(int16_t)(g_w - (v + h)), (int16_t)u, (int16_t)h, (int16_t)w}, Paint::solid(Color::Black));
}

static void draw_seg_digit(Screen &screen, int u, int v, int W, int H, int digit)
{
    static const uint8_t SEGS[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};   /* gfedcba */
    const int T = W / 6;
    uint8_t m = SEGS[digit % 10];
    if (m & 0x01) fill_landscape(screen, u + T, v, W - 2 * T, T);                    /* a */
    if (m & 0x02) fill_landscape(screen, u + W - T, v + T, T, H / 2 - T);            /* b */
    if (m & 0x04) fill_landscape(screen, u + W - T, v + H / 2, T, H / 2 - T);        /* c */
    if (m & 0x08) fill_landscape(screen, u + T, v + H - T, W - 2 * T, T);            /* d */
    if (m & 0x10) fill_landscape(screen, u, v + H / 2, T, H / 2 - T);                /* e */
    if (m & 0x20) fill_landscape(screen, u, v + T, T, H / 2 - T);                    /* f */
    if (m & 0x40) fill_landscape(screen, u + T, v + H / 2 - T / 2, W - 2 * T, T);    /* g */
}

/* The whole screen as a clock face, sideways: MM:SS (or H:MM:SS past an hour). */
static void draw_fullscreen_time(Screen &screen, int secs, const char *caption)
{
    if (secs < 0) secs = 0;
    int hh = secs / 3600, mm = (secs / 60) % 60, ss = secs % 60;
    const int H = 300, v = 70;
    int W = 150, gap = 24, colon = 40;
    int digits[6], n = 0;
    int hour_digits = hh >= 10 ? 2 : hh > 0 ? 1 : 0;
    if (hh > 0) {
        W = 108; gap = 14; colon = 28;
        if (hh >= 10) digits[n++] = (hh / 10) % 10;
        digits[n++] = hh % 10;
    }
    digits[n++] = mm / 10; digits[n++] = mm % 10; digits[n++] = ss / 10; digits[n++] = ss % 10;
    int colons = hh > 0 ? 2 : 1;
    int total = n * W + (n - 1) * gap + colons * colon;
    int u = (800 - total) / 2;
    for (int i = 0; i < n; ++i) {
        draw_seg_digit(screen, u, v, W, H, digits[i]);
        u += W + gap;
        bool colon_here = (hh > 0) ? (i == hour_digits - 1 || i == hour_digits + 1) : (i == 1);
        if (colon_here) {
            int cs = W / 6;
            fill_landscape(screen, u + (colon - cs) / 2 - gap / 2, v + H / 3 - cs / 2, cs, cs);
            fill_landscape(screen, u + (colon - cs) / 2 - gap / 2, v + 2 * H / 3 - cs / 2, cs, cs);
            u += colon;
        }
    }
    /* the caption runs along the bottom edge (upright in portrait: it's small) */
    if (caption) draw_text_centered(g_w / 2, g_h - 40, FONT_M14, caption, Color::DarkGray);
    screen.frame().hit(Rect{0, 0, (int16_t)g_w, (int16_t)g_h}, (freeink::ui::ActionId)(ACT_PICCO_APPX_BASE + 34));
}

static int64_t stopwatch_us(void)
{
    return s_sw_accum_us + (s_sw_start_us ? esp_timer_get_time() - s_sw_start_us : 0);
}

/* Whole seconds left, rounded up: 0.9 s left still shows 0:01 and
 * the timer never fires early (truncation used to shave a second). */
static int timer_left_s(void)
{
    if (!s_timer_end_us) return 0;
    int64_t left_us = s_timer_end_us - esp_timer_get_time();
    if (left_us <= 0) return 0;
    return (int)((left_us + 999999) / 1000000);
}
static int timer_min_clamped(void)
{
    return s_timer_min < 1 ? 1 : s_timer_min > 180 ? 180 : s_timer_min;
}

static void render_app(Screen &screen)
{
    const cJSON *nm = app_list("name");
    draw_header(screen, cJSON_IsString(nm) ? nm->valuestring : "App", true);
    auto &t = screen.frame().target();
    const char *type = app_type();

    if (strcmp(type, "checklist") == 0) {
        const cJSON *items = app_list("items");
        int n = app_array_size("items");
        int done = picco_app_checks_done(s_app_checks, n);
        char prog[64];
        if (n > PICCO_APP_CHECK_MAX)
            snprintf(prog, sizeof(prog), "%d of %d done (first %d checkable)",
                     done, n, PICCO_APP_CHECK_MAX);
        else
            snprintf(prog, sizeof(prog), "%d of %d done", done, n);
        draw_text(18, 66, FONT_M14, prog, Color::DarkGray);
        if (s_app_idx < 0 || n == 0) s_app_idx = 0;
        int first = s_app_idx >= 9 ? s_app_idx - 8 : 0;
        if (s_app_idx >= n && n > 0) s_app_idx = n - 1;
        first = s_app_idx >= 9 ? s_app_idx - 8 : 0;
        if (n == 0)
            draw_wrapped(30, 220, g_w - 60, FONT_M16,
                         "This checklist has no items yet.", 3, 6, true,
                         Color::DarkGray);
        for (int k = 0; k < 9 && first + k < n; ++k) {
            int i = first + k;
            const cJSON *it = cJSON_GetArrayItem(items, i);
            Rect r{14, (int16_t)(94 + k * 72), (int16_t)(g_w - 28), 64};
            bool f = s_app_idx == i;
            if (f) t.fill(r, Paint::solid(Color::Black), 10);
            else t.stroke(r, Paint::solid(Color::Black), 2, 10);
            Color c = f ? Color::White : Color::Black;
            Rect box{(int16_t)(r.x + 14), (int16_t)(r.y + 18), 28, 28};
            t.stroke(box, Paint::solid(c), 3, 4);
            if (i < PICCO_APP_CHECK_MAX && (s_app_checks & (1ull << i))) t.fill(Rect{(int16_t)(box.x + 6), (int16_t)(box.y + 6), 16, 16}, Paint::solid(c), 2);
            char ibuf[96];
            ellipsize_to(ibuf, sizeof(ibuf), FONT_M16, cJSON_IsString(it) ? it->valuestring : "", r.width - 74);
            draw_text(r.x + 58, r.y + 20, FONT_M16, ibuf, c);
            screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + k));
        }
        if (n > 0 && n <= PICCO_APP_CHECK_MAX && done == n)
            draw_pet(screen, g_w - 90, g_h - 110, 6, PET_HAPPY);
    } else if (strcmp(type, "flashcards") == 0) {
        const cJSON *cards = app_list("cards");
        int n = app_array_size("cards");
        if (n == 0) {
            draw_wrapped(30, 220, g_w - 60, FONT_M16,
                         "This flashcard deck has no cards yet.", 3, 6,
                         true, Color::DarkGray);
            return;
        }
        s_app_idx = ((s_app_idx % n) + n) % n;   /* deck shrank: wrap, don't restart */
        const cJSON *card = cJSON_GetArrayItem(cards, s_app_idx);
        const cJSON *front = cJSON_GetArrayItem(card, 0), *back = cJSON_GetArrayItem(card, 1);
        char pos[24];
        snprintf(pos, sizeof(pos), "%d / %d", s_app_idx + 1, n);
        draw_text_centered(g_w / 2, 70, FONT_M14, pos, Color::DarkGray);
        Rect cr{24, 110, (int16_t)(g_w - 48), 520};
        t.stroke(cr, Paint::solid(Color::Black), 3, 18);
        const char *front_s = cJSON_IsString(front) && front->valuestring[0]
                                  ? front->valuestring : "(blank card)";
        draw_wrapped(cr.x + 20, cr.y + 120, cr.width - 40, FONT_M28, front_s, 4, 8, true);
        if (s_app_flag) {
            t.fill(Rect{(int16_t)(cr.x + 40), (int16_t)(cr.y + 300), (int16_t)(cr.width - 80), 2}, Paint::solid(Color::Black));
            draw_wrapped(cr.x + 20, cr.y + 330, cr.width - 40, FONT_M20,
                         cJSON_IsString(back) && back->valuestring[0]
                             ? back->valuestring : "(blank answer)",
                         5, 6, true);
        }
        screen.frame().hit(cr, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0));
        draw_text_centered(g_w / 2, g_h - 50, FONT_M14, s_app_flag ? "Down: next card" : "Power or tap: flip", Color::DarkGray);
    } else if (strcmp(type, "timer") == 0) {
        if (s_timer_end_us) {   /* running: the whole screen, sideways */
            screen.frame().target().fill(Rect{0, 0, (int16_t)g_w, (int16_t)g_h}, Paint::solid(Color::White));
            draw_fullscreen_time(screen, timer_left_s(), "Tap to stop");
            return;
        }
        char big[16];
        snprintf(big, sizeof(big), "%d:00", timer_min_clamped());
        draw_text_centered(g_w / 2, 120, FONT_M28, big);
        draw_text_centered(g_w / 2, 170, FONT_M14, "minutes", Color::DarkGray);
        /* the slider: 5 to 120 minutes in 5s; Up/Down change it by one */
        const int x0 = 40, w = g_w - 80, y = 220;
        Rect bar{(int16_t)x0, (int16_t)(y + 20), (int16_t)w, 22};
        t.stroke(bar, Paint::solid(Color::Black), 2, 11);
        int tmin = s_timer_min < 0 ? 0 : (s_timer_min > 120 ? 120 : s_timer_min);
        int fill = w * tmin / 120;
        if (fill > 4) t.fill(Rect{bar.x, bar.y, (int16_t)fill, 22}, Paint::solid(Color::Black), 11);
        Rect knob{(int16_t)(x0 + fill - 16), (int16_t)(y + 7), 32, 48};
        t.fill(knob, Paint::solid(Color::White), 10);
        t.stroke(knob, Paint::solid(Color::Black), 3, 10);
        for (int i = 0; i < 24; ++i) {
            int cx = x0 + w * (i + 1) / 24, half = w / 48 + 1;
            int xa = i == 0 ? 0 : cx - half, xb = i == 23 ? g_w : cx + half;
            screen.frame().hit(Rect{(int16_t)xa, (int16_t)(y - 4), (int16_t)(xb - xa), 70},
                               (freeink::ui::ActionId)(ACT_PICCO_APPX_BASE + i));
        }
        draw_text(x0, y + 66, FONT_M14, "5", Color::DarkGray);
        draw_text(g_w - x0 - 30, y + 66, FONT_M14, "120", Color::DarkGray);
        /* presets */
        const cJSON *mins = app_list("minutes");
        int n = app_array_size("minutes");
        if (n > 6) n = 6;
        const int pw = (g_w - 28 - 5 * 8) / 6;
        for (int i = 0; i < n; ++i) {
            char lbl[8];
            int pm = cJSON_GetArrayItem(mins, i)->valueint;
            snprintf(lbl, sizeof(lbl), "%d", pm < 1 ? 1 : (pm > 180 ? 180 : pm));
            draw_button(screen, Rect{(int16_t)(14 + i * (pw + 8)), 330, (int16_t)pw, 48}, lbl,
                        (freeink::ui::ActionId)(ACT_PICCO_APPX_BASE + 24 + i));
        }
        draw_button(screen, Rect{40, 420, (int16_t)(g_w - 80), 64}, "Start", (freeink::ui::ActionId)(ACT_PICCO_APPX_BASE + 30), true);
        draw_pet(screen, g_w / 2 - 50, 520, 10, PET_IDLE);
        draw_text_centered(g_w / 2, g_h - 40, FONT_M14, "Hold the Picco sideways while it runs", Color::DarkGray);
    } else if (strcmp(type, "stopwatch") == 0) {
        int64_t us = stopwatch_us();
        if (s_sw_start_us) {   /* running: the whole screen, sideways */
            screen.frame().target().fill(Rect{0, 0, (int16_t)g_w, (int16_t)g_h}, Paint::solid(Color::White));
            draw_fullscreen_time(screen, (int)(us / 1000000), "Tap to pause  -  Up: lap");
            return;
        }
        char big[24];
        int secs = (int)(us / 1000000);
        snprintf(big, sizeof(big), "%d:%02d:%02d.%d", secs / 3600, (secs / 60) % 60, secs % 60, (int)(us / 100000 % 10));
        draw_text_centered(g_w / 2, 130, FONT_M28, big);
        const int bw = (g_w - 28 - 16) / 3;
        draw_button(screen, Rect{14, 200, (int16_t)bw, 60}, us ? "Resume" : "Start", (freeink::ui::ActionId)(ACT_PICCO_APPX_BASE + 31), true);
        draw_button(screen, Rect{(int16_t)(14 + bw + 8), 200, (int16_t)bw, 60}, "Lap", (freeink::ui::ActionId)(ACT_PICCO_APPX_BASE + 32));
        draw_button(screen, Rect{(int16_t)(14 + 2 * (bw + 8)), 200, (int16_t)bw, 60}, "Reset", (freeink::ui::ActionId)(ACT_PICCO_APPX_BASE + 33));
        for (int i = 0; i < s_sw_lap_n; ++i) {
            int ls = (int)(s_sw_laps[i] / 1000000);
            char lap[40];
            snprintf(lap, sizeof(lap), "Lap %d    %d:%02d:%02d.%d", i + 1, ls / 3600, (ls / 60) % 60, ls % 60,
                     (int)(s_sw_laps[i] / 100000 % 10));
            draw_text(40, 300 + i * 40, FONT_M16, lap);
        }
    } else if (strcmp(type, "quotes") == 0) {
        const cJSON *lines = app_list("lines");
        int n = app_array_size("lines");
        if (n == 0) {
            draw_wrapped(30, 220, g_w - 60, FONT_M16,
                         "This quote app has no lines yet.", 3, 6, true,
                         Color::DarkGray);
            return;
        }
        s_app_idx = ((s_app_idx % n) + n) % n;
        const cJSON *l = cJSON_GetArrayItem(lines, s_app_idx);
        char pos[24];
        snprintf(pos, sizeof(pos), "%d / %d", s_app_idx + 1, n);
        draw_text_centered(g_w / 2, 100, FONT_M14, pos, Color::DarkGray);
        /* Blank/non-string lines are a card, not an empty page. */
        draw_wrapped(40, 220, g_w - 80, FONT_M20,
                     cJSON_IsString(l) && l->valuestring[0]
                         ? l->valuestring : "(blank quote)",
                     9, 10, true);
        /* Tap-only (Harry): the quote itself is the next button,
         * like the flashcard - side buttons alone stranded it. */
        screen.frame().hit(Rect{14, 140, (int16_t)(g_w - 28), 420},
                           (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0));
        draw_pet(screen, g_w / 2 - 30, g_h - 170, 6, PET_HAPPY);
        draw_text_centered(g_w / 2, g_h - 50, FONT_M14,
                           "Tap or Down: another - Up: back", Color::DarkGray);
    } else if (strcmp(type, "countdown") == 0) {
        const cJSON *date = app_list("date"), *label = app_list("label");
        int y = 0, m = 0, d = 0;
        char extra = 0;
        static const int dim[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
        bool date_ok = cJSON_IsString(date) &&
            sscanf(date->valuestring, "%4d-%2d-%2d%c", &y, &m, &d, &extra) == 3 &&
            y >= 1970 && y <= 2100 && m >= 1 && m <= 12 && d >= 1 &&
            d <= dim[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0) ? 1 : 0);
        if (date_ok) {
            struct tm target = {};
            target.tm_year = y - 1900;
            target.tm_mon = m - 1;
            target.tm_mday = d;
            target.tm_isdst = -1;   /* let mktime apply the TZ rule */
            time_t tt = mktime(&target), now = time(nullptr);
            /* Unset clock: unknown, not ~20,000 days from 1970. */
            long days = picco_clock_countdown_days((int64_t)tt, (int64_t)now);
            char big[24];
            if (days < 0) strlcpy(big, "--", sizeof(big));
            else snprintf(big, sizeof(big), "%ld", days);
            draw_text_centered(g_w / 2, 230, FONT_M28, big);
            draw_text_centered(g_w / 2, 290, FONT_M20,
                               days < 0 ? "clock not set yet"
                                        : days == 1 ? "day to go" : "days to go");
        }
        if (!date_ok)
            draw_wrapped(30, 220, g_w - 60, FONT_M16,
                         "This countdown's date isn't readable "
                         "(want YYYY-MM-DD).", 3, 6, true, Color::DarkGray);
        if (cJSON_IsString(label)) draw_wrapped(30, 360, g_w - 60, FONT_M20, label->valuestring, 3, 6, true);
    } else if (strcmp(type, "dashboard") == 0 || strcmp(type, "weather") == 0) {
        /* One tile (Harry): Weather page carries the saved
         * Dashboard text under the forecast. Dashboard JSON apps
         * no longer list; opening one by old state lands here. */
        picco_store_status_t st = {};
        picco_store_get_status_for("weather", &st);
        draw_text(18, 66, FONT_M14, st.busy ? "Loading..."
                  : st.status[0] ? st.status : "Tap or Select: refresh", Color::DarkGray);
        screen.frame().hit(Rect{0, 60, (int16_t)g_w, (int16_t)(g_h - 60)}, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0));
        const char *text = picco_store_text_for("weather");
        const int wy = 392;   /* weather above, dashboard below */
        if (text[0]) draw_page(18, 96, g_w - 36, FONT_M16, text, 12, 6);
        else if (!st.busy)
            draw_wrapped(30, 140, g_w - 60, FONT_M16,
                         "No saved weather yet. Tap to load it.",
                         3, 6, true, Color::DarkGray);
        /* Saved dashboard (merged): read its file directly, the
         * store text buffer is kind-owned by weather now. */
        static EXT_RAM_BSS_ATTR char dash_buf[2048];
        dash_buf[0] = '\0';
        for (int att = 0; att < 2 && !dash_buf[0]; att++) {
            FILE *df = fopen(att ? "/sdcard/store/dashboard.txt.bak"
                                 : "/sdcard/store/dashboard.txt", "rb");
            if (!df) continue;
            size_t got = fread(dash_buf, 1, sizeof(dash_buf) - 1, df);
            fclose(df);
            dash_buf[got] = '\0';
            trim_utf8_tail(dash_buf);
        }
        if (dash_buf[0]) {
            auto &t = screen.frame().target();
            t.fill(Rect{18, (int16_t)(wy + 8), (int16_t)(g_w - 36), 2},
                   Paint::solid(Color::Black));
            draw_text(18, wy + 16, FONT_M14, "Dashboard", Color::DarkGray);
            draw_page(18, wy + 42, g_w - 36, FONT_M16, dash_buf, 8, 6);
        }
    } else {
        draw_wrapped(30, 200, g_w - 60, FONT_M16, "This app type isn't supported by this firmware yet. Check for an update.", 4, 6, true);
    }
}

/* Keys inside the Apps, Store and app screens. */
static void apps_key(int key)
{
    if (s_page == HUB_APPS) {
        if (s_apps_focus < 0 || s_apps_focus >= s_app_count)
            s_apps_focus = s_app_count > 0 ? 0 : -1;
        if (key == PICCO_KEY_UP) { if (s_apps_focus >= 4) s_apps_focus -= 4; }
        else if (key == PICCO_KEY_DOWN) { if (s_apps_focus + 4 < s_app_count) s_apps_focus += 4; }
        else if (s_apps_focus >= 0 && s_apps_focus < s_app_count) {
            open_app(s_apps_focus);   /* installed apps are the grid; Store is below */
            return;
        }
        s_apps_page = s_apps_focus / APPS_PER_PAGE;
        request_draw();
        return;
    }
    if (s_page == HUB_STORE) {
        if (key == PICCO_KEY_UP) { if (s_store_focus > 0) s_store_focus--; }
        else if (key == PICCO_KEY_DOWN) { if (s_store_focus + 1 < s_store_count) s_store_focus++; }
        else store_activate(s_store_focus);
        request_draw();
        return;
    }
    /* HUB_APP */
    const char *type = app_type();
    if (strcmp(type, "checklist") == 0) {
        int n = app_array_size("items");
        if (key == PICCO_KEY_UP) { if (s_app_idx > 0) s_app_idx--; }
        else if (key == PICCO_KEY_DOWN) { if (s_app_idx + 1 < n) s_app_idx++; }
        else if (s_app_idx >= 0 && s_app_idx < n &&
                 s_app_idx < PICCO_APP_CHECK_MAX) {
            s_app_checks ^= 1ull << s_app_idx;
            if (!save_app_state())
                toast("Couldn't save - check SD");
            else if (n <= PICCO_APP_CHECK_MAX &&
                     picco_app_checks_done(s_app_checks, n) == n && n > 0)
                toast("All done! dash is proud of you");
            request_draw();
            return;
        } else if (s_app_idx >= PICCO_APP_CHECK_MAX && s_app_idx < n) {
            toast("Only the first 64 items can be checked");
        }
        save_app_state();
    } else if (strcmp(type, "flashcards") == 0) {
        int n = app_array_size("cards");
        if (key == PICCO_KEY_SELECT) s_app_flag = !s_app_flag;
        else if (n > 0) {
            s_app_idx = ((s_app_idx % n) + n) % n;
            s_app_idx = (s_app_idx + (key == PICCO_KEY_UP ? n - 1 : 1)) % n;
            s_app_flag = false;
        }
        if (!save_app_state()) toast("Couldn't save - check SD");
    } else if (strcmp(type, "timer") == 0) {
        if (key == PICCO_KEY_SELECT) {
            if (s_timer_end_us) s_timer_end_us = 0;
            else s_timer_end_us = esp_timer_get_time() + (int64_t)timer_min_clamped() * 60 * 1000000;
        } else if (!s_timer_end_us) {
            s_timer_min += key == PICCO_KEY_UP ? 1 : -1;
            if (s_timer_min < 1) s_timer_min = 1;
            if (s_timer_min > 180) s_timer_min = 180;
        }
        s_timer_left_drawn = -1;
    } else if (strcmp(type, "stopwatch") == 0) {
        if (key == PICCO_KEY_SELECT) {   /* start / pause */
            if (s_sw_start_us) { s_sw_accum_us = stopwatch_us(); s_sw_start_us = 0; }
            else s_sw_start_us = esp_timer_get_time();
        } else if (key == PICCO_KEY_UP && s_sw_start_us) {
            if (s_sw_lap_n < 6) {
                s_sw_laps[s_sw_lap_n++] = stopwatch_us();
                toast("Lap");
            } else toast("Lap list full - Reset clears");
        }
        s_timer_left_drawn = -1;
    } else if (strcmp(type, "quotes") == 0) {
        int n = app_array_size("lines");
        if (n > 0) {   /* wrap in range, never grow unbounded */
            s_app_idx = ((s_app_idx % n) + n) % n;
            s_app_idx = (s_app_idx + (key == PICCO_KEY_UP ? n - 1 : 1)) % n;
        } else s_app_idx = 0;
    } else if (strcmp(type, "dashboard") == 0 || strcmp(type, "weather") == 0) {
        if (key == PICCO_KEY_SELECT &&
            heavy_gate(strcmp(type, "weather") == 0 ? "Weather" : "Dashboard")) {
            if (strcmp(type, "weather") == 0) {
                if (!s_weather_url[0])
                    toast("Weather needs Drive sync linked (Connect)");
                else if (picco_store_fetch_text_start_as(s_weather_url, "weather") != ESP_OK)
                    toast("Couldn't start weather - check Connect/SD");
            } else {
                const cJSON *u = app_list("url");
                if (!cJSON_IsString(u) ||
                    picco_store_fetch_text_start(u->valuestring) != ESP_OK)
                    toast("Couldn't start dashboard - check Wi-Fi/SD");
            }
        }
    }
    request_draw();
}

struct AssistAction;
static const AssistAction *assist_actions(int *n);
static int assist_suggestions(char out[4][72]);
static void ask_shuffle_prompts(bool followup);
static bool s_assist_answering = false;
static bool assist_send(const char *task, const char *question);
static void translate_page(bool to_cantonese);


/* Preset chips (MangaDex + Gutenberg): index 0..14, first 10 via
 * ROW_BASE, last 5 via NEWS_OPT_BASE. No typing (Harry). */
static void md_preset_tap(int i)
{
    if (i < 0 || i >= 15 || s_md_busy || s_md_chapters_mode) return;
    const MdPreset &pr = MD_PRESETS[i];
    auto *job = new MdJob{};
    job->follows = pr.follows;
    if (pr.query) strlcpy(job->query, pr.query, sizeof(job->query));
    else if (pr.order) {
        strlcpy(job->browse_order, pr.order, sizeof(job->browse_order));
        if (pr.tag) strlcpy(job->browse_tag, pr.tag, sizeof(job->browse_tag));
    }
    char msg[64];
    snprintf(msg, sizeof(msg), "Loading %s...", pr.label);
    start_md_job(job, msg);
}
static void opds_preset_tap(int i)
{
    if (i < 0 || i >= 15 || s_opds_busy) return;
    const OpdsPreset &pr = OPDS_PRESETS[i];
    auto *job = new OpdsJob{};
    job->srv_idx = 0;  /* Gutenberg presets */
    job->is_search = pr.kind == 1;
    strlcpy(job->query, pr.query, sizeof(job->query));
    char msg[64];
    snprintf(msg, sizeof(msg), "Loading %s...", pr.label);
    if (start_opds_job(job, msg)) {   /* refused job must not relabel
                                         the previous server's list */
        s_opds_srv = 0;
        s_opds_offset = 0;
    }
}
static void draw_preset_chips(Screen &screen, const char *const labels[15], int y)
{
    for (int i = 0; i < 15; i++) {
        int col = i % 5, row = i / 5;
        Rect r{(int16_t)(14 + col * 92), (int16_t)(y + row * 48), 86, 42};
        freeink::ui::ActionId id = i < 10
            ? (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i)
            : (freeink::ui::ActionId)(ACT_PICCO_NEWS_OPT_BASE + i - 10);
        draw_button(screen, r, labels[i], id);
    }
}

static void on_row(const freeink::ui::ActionEvent &ev, void *)
{
    int row = (int)(ev.action - ACT_PICCO_ROW_BASE);
    if (s_endcard) { endcard_action(row); return; }   /* before manga seek rows: star 5 is row 5 */
    if (row == 10) return;   /* overlay tap-blocker, no card up */
    if (s_page == HUB_MANGADEX && !s_md_chapters_mode) { md_preset_tap(row); return; }
    if (s_page == HUB_OPDS) { opds_preset_tap(row); return; }
    if (s_page == HUB_KEYBOARD && s_kb_target == KB_LIBRARY_SEARCH) {
        if (row >= 0 && row < 4 && s_search_top[row] >= 0)
            open_search_entry(s_search_top[row]);
        return;
    }
    if (s_page == HUB_MANGA_READ && row >= 5 && row <= 8) {
        int count = picco_manga_page_count();
        int page = picco_manga_current_page();
        if (row == 5) manga_seek_to(picco_manga_jump(page, -10, count));
        else if (row == 6)
            manga_seek_to(picco_manga_jump(page, 10, count));
        else if (row == 7) manga_seek_to(0);
        else manga_seek_to(count - 1);
        return;
    }
    if (s_page == HUB_MUSE_CHAT && s_news_mode && row >= 0 && row < 10) {
        news_grid_action(row);
        return;
    }
    if (s_page == HUB_TETRIS) { tetris_action(row); return; }
    if (s_page == HUB_WORDS) { words_action(row); return; }
    if (s_page == HUB_CANTONESE) { cantonese_action(row); return; }
    if (s_page == HUB_LOCK) { lock_action(row); return; }
    if (s_page == HUB_STOCKS) { stocks_action(row); return; }
    if (s_page == HUB_STORY) { story_action(row); return; }
    if (s_page == HUB_BTREMOTE) { btremote_action(row); return; }
    if (s_page == HUB_SAYS) { says_action(row); return; }
    if (s_page == HUB_PUZZLE) { puzzle_action(row); return; }
    if (s_page == HUB_DRAW) { draw_action(row); return; }
    if (s_page == HUB_POMO) { pomo_action(row); return; }
    if (s_page == HUB_HIGHLIGHTS) { highlights_action(row); return; }
    if (s_page == HUB_STATS) { stats_action(row); return; }
    if (s_page == HUB_MAPS) { maps_action(row); return; }
    if (s_page == HUB_GLASSES) { glasses_action(row); return; }
    if (s_page == HUB_COMICS) { comics_action(row); return; }
    if (s_page == HUB_REDDIT) {
        if (s_reddit_pick && row >= 0 && row < 6) {
            s_sugg_cat = row; s_sugg_page = 0;
            s_reddit_show_results = false;
            request_draw();
        } else if (!s_reddit_pick && row == 0) {
            if (s_reddit_busy) toast("Still loading posts");
            else open_reddit(s_reddit_mode);
        }
        else if (!s_reddit_pick && row == 1) reddit_clear_read();
        else if (!s_reddit_pick && row == 5 && s_reddit_detail)
            reddit_close_detail();   /* read -> right column */
        else if (!s_reddit_pick && row == 6 && s_reddit_detail)
            reddit_more_comments();
        else if (!s_reddit_pick && row >= 2 && row <= 4) {
            if (s_reddit_busy) { toast("Still loading posts"); return; }
            if (s_reddit_sort == row - 2) return;  /* no refetch */
            s_reddit_sort = row - 2;
            s_reddit_shown_sub[0] = '\0';  /* old sort != current */
            picco_reddit_set_sort(s_reddit_sort);
            nvs_handle_t h;
            if (nvs_open("picco_cfg", NVS_READWRITE, &h) == ESP_OK) {
                nvs_set_u8(h, "reddit_sort", (uint8_t)s_reddit_sort);
                nvs_commit(h);
                nvs_close(h);
            }
            open_reddit(s_reddit_mode);   /* refetch in new sort */
        }
        return;
    }
    if ((s_page == HUB_TEXT_READ || s_page == HUB_MANGA_READ) && !s_rmenu && row == 2) {
        /* Double-tap middle on manga: zoom in/out centred (Harry).
         * Tap coordinates aren't in the action system, so the centre
         * starts top-right (manga order) and taps pan from there. */
        static int64_t s_mid_tap_us = 0;
        int64_t now_us = esp_timer_get_time();
        if (s_page == HUB_MANGA_READ && now_us - s_mid_tap_us < 700000) {
            s_mid_tap_us = 0;
            s_manga_zoom = !s_manga_zoom;
            s_zoom_q = 0;
            /* True finger-centre zoom (Harry): centre on the tapped
             * panel, coords noted by the touch layer before routing. */
            picco_qol_zoom_centre(s_last_tap_x, s_last_tap_y, g_w, g_h,
                                  &s_zoom_cx, &s_zoom_cy);
            zoom_remember_series();
            show_manga_page(picco_manga_current_page());
            toast(s_manga_zoom ? "Zoom 2x - drag to pan, double-tap out" : "Fit page");
            return;
        }
        s_mid_tap_us = now_us;
        s_rmenu = true;   /* middle-third tap: reader menu */
        apply_orientation();
        request_draw();
        return;
    }
    if (s_page == HUB_TEXT_READ && s_rmenu) {   /* reader menu extra rows */
        if (row == 0) highlight_current_page();
        else if (row == 1) open_highlights();
        else if (row == 2) translate_page(true);
        else if (row == 3) translate_page(false);
        return;
    }
    if (s_page == HUB_PET) { pet_scene_action(row); return; }
    if (s_page == HUB_ASSIST) {
        int n;
        assist_actions(&n);
        if (picco_ai_busy() && !picco_ai_suggest_pending()) {
            /* Action rows too: a tap mid-think used to flip to the
             * old answer as if it replied to the new question. */
            toast("One moment: still thinking");
            return;
        }
        if (row == n + 4) {   /* Refresh: new random set */
            ask_shuffle_prompts(s_assist_answering);
            request_draw();
            return;
        }
        if (row >= n) {   /* a prompt / follow-up chip */
            char sugg[4][72];
            int k = assist_suggestions(sugg);
            if (row - n < k) {
                assist_send(s_assist_answering ? "follow" : "ask", sugg[row - n]);
                request_draw();
            }
            return;
        }
        s_assist_focus = row;
        run_assist(row);
        return;
    }
    if (s_page == HUB_APPS) return;  /* grid tiles only, no Store rows */
    if (s_page == HUB_STORE) {
        if (row == 7) {   /* explicit catalog refresh, gated */
            if (heavy_gate("Store")) picco_store_refresh_start();
            request_draw();
            return;
        }
        s_store_focus = (s_store_focus >= 7 ? s_store_focus - 6 : 0) + row;
    }
    else if (s_page == HUB_APP && strcmp(app_type(), "checklist") == 0) {
        int at = (s_app_idx >= 9 ? s_app_idx - 8 : 0) + row;
        if (row < 0 || at >= app_array_size("items")) return;
        s_app_idx = at;
    }
    apps_key(PICCO_KEY_SELECT);
}

static void on_app_grid(const freeink::ui::ActionEvent &ev, void *)
{
    if (s_page == HUB_MUSE_CHAT && s_news_mode) {
        news_grid_action(10 + (int)(ev.action - ACT_PICCO_APP_GRID_BASE));
        return;
    }
    if (s_page == HUB_BTREMOTE) {   /* 0 on/off, 1 Media/Keys view */
        btremote_action(10 + (int)(ev.action - ACT_PICCO_APP_GRID_BASE));
        return;
    }
    if (s_page == HUB_REDDIT) {
        int idx = (int)(ev.action - ACT_PICCO_APP_GRID_BASE);
        if (s_reddit_busy) { toast("Still loading posts"); return; }
        if (!s_reddit_pick) {  /* top row: first 5 subs + Subs picker */
            if (idx == 5) { s_reddit_pick = true; request_draw(); return; }
            if (idx < 0 || idx > 4) return;
        } else if (s_reddit_show_results) {
            if (idx == 16) {  /* Suggested: back to picker */
                s_reddit_show_results = false;
                request_draw();
            } else if (idx == 18) {  /* Search again */
                open_keyboard(KB_REDDIT_SEARCH, HUB_REDDIT);
            } else if (idx >= 0 && idx < s_reddit_sub_result_count &&
                       idx < 10) {
                const char *name = s_reddit_sub_results[idx].name;
                int mode = PICCO_REDDIT_ASK;
                for (auto &e : REDDIT_SUGG)
                    if (strcasecmp(name, e.sub) == 0) {
                        mode = e.mode;
                        break;
                    }
                strlcpy(s_reddit_custom, name, sizeof(s_reddit_custom));
                s_reddit_cat = REDDIT_CAT_CUSTOM;
                s_reddit_show_results = false;
                s_reddit_count = 0; s_reddit_at = 0; s_reddit_sub = 0;
                s_reddit_detail = false; s_reddit_list_page = 0;
                open_reddit(mode);
            }
            return;
        } else if (idx == 18) {  /* Search subs: secondary, just in case */
            open_keyboard(KB_REDDIT_SEARCH, HUB_REDDIT); return;
        } else if (idx == 16 || idx == 17) {  /* Prev / More suggestions */
            reddit_turn(idx == 17 ? 1 : -1);
            return;
        } else {
            RedditSugg e;
            if (idx < 0 || idx > 15 ||
                !sugg_at(s_sugg_page * 16 + idx, &e)) return;
            strlcpy(s_reddit_custom, e.sub, sizeof(s_reddit_custom));
            s_reddit_cat = REDDIT_CAT_CUSTOM;
            s_reddit_show_results = false;
            s_reddit_count = 0; s_reddit_at = 0; s_reddit_sub = 0;
                s_reddit_detail = false; s_reddit_list_page = 0;
            open_reddit(e.mode);
            return;
        }
        s_reddit_cat = idx;
        s_reddit_count = 0; s_reddit_at = 0; s_reddit_sub = 0;
                s_reddit_detail = false; s_reddit_list_page = 0;
        open_reddit(reddit_cat_mode());
        return;
    }
    if (s_page != HUB_APPS) return;
    int focus = s_apps_page * APPS_PER_PAGE + (int)(ev.action - ACT_PICCO_APP_GRID_BASE);
    if (focus < 0 || focus >= s_app_count) return;
    s_apps_focus = focus;
    if (ev.longPress) {   /* tooltip: name it, don't open it */
        char msg[72];
        snprintf(msg, sizeof(msg), "%.40s - tap to open", s_apps[focus].name);
        toast(msg);
        request_draw();
        return;
    }
    apps_key(PICCO_KEY_SELECT);
}

/* ─── The assistant ─────────────────────────────────────────────────────── */

/* Ask: Gemini, through your Apps Script (the key stays in the script). */
struct AssistAction { const char *label; const char *task; bool keyboard; };
static const AssistAction READER_ACTIONS[] = {
    {"Explain this page", "explain", false},
    {"Recap the story so far", "recap", false},
    {"Define the hard words", "define", false},
    {"Quiz me on this book", "ask", false},
};
static const AssistAction GENERAL_ACTIONS[] = {
    {"Today's news, briefly", "news", false},
    {"What should I read next?", "next", false},
    {"Surprise me", "ask", false},
    {"Tell me a short story", "ask", false},
};
static char s_last_q[160];   /* the last question asked, for a follow-up */
static uint32_t s_sugg_seen = 0;

/* Random tap-only prompts (Harry: all random, no typing). Refresh
 * shuffles a new set; they also rotate every 15 s on the Ask page.
 * After an answer the same slots become follow-up chips. */
static const char *const ASK_PROMPTS[] = {
    "What's the news in Richmond today?",
    "What manga should I read next?",
    "Tell me something interesting",
    "Plan a cozy reading evening",
    "Explain quantum computing simply",
    "What's a good book for a rainy day?",
    "Tell me a weird history fact",
    "How do airplanes stay up?",
    "What's happening in Vancouver this week?",
    "Recommend a manga like Gantz",
    "Why is the sky blue, really?",
    "Teach me a Cantonese phrase",
    "What's the best way to focus?",
    "Tell me about black holes",
    "What should I cook tonight?",
    "How does the stock market work?",
    "Give me a 5-minute workout",
    "What's a fun fact about octopuses?",
    "Explain AI like I'm five",
    "What book changed people's lives?",
    "How do I sleep better?",
    "Tell me about ancient Rome",
    "What's new in space this year?",
    "Give me a riddle to solve",
    "Why do we dream?",
    "What's the tallest mountain story?",
    "Recommend a short story collection",
    "How does coffee actually work?",
    "Tell me about the deep ocean",
    "What's a good habit to start?",
    "Explain how GPS knows where I am",
    "What manga has the best art?",
};
static const char *const ASK_PROMPTS_READER[] = {
    "What just happened in this chapter?",
    "Who are the main characters so far?",
    "Explain the hardest idea on this page",
    "What should I watch for next?",
    "Summarize this page in 3 lines",
    "Why did the character do that?",
    "What does this scene mean?",
    "Quiz me on what I read",
    "Define the hard words here",
    "What might happen next chapter?",
    "Who is the most interesting character?",
    "Explain this like I'm five",
};
static const char *const ASK_FOLLOWUPS[] = {
    "Tell me more about that",
    "Why does that matter?",
    "Give me an example",
    "What happens next?",
    "Explain it more simply",
    "What's the other side?",
    "How does that affect me?",
    "Give me the short version",
    "What should I do with that?",
    "Tell me a story about it",
    "What are the pros and cons?",
    "Quiz me on that answer",
    "Go deeper on the details",
    "Connect it to Vancouver",
    "What would dash do?",
    "Surprise me with a related fact",
};
static char s_ask_prompts[4][72];
static bool s_ask_prompts_set = false;
static int64_t s_ask_rotate_us = 0;

static void ask_shuffle_prompts(bool followup)
{
    const char *const *pool = followup ? ASK_FOLLOWUPS
        : s_assist_reader ? ASK_PROMPTS_READER : ASK_PROMPTS;
    int n = followup ? (int)(sizeof(ASK_FOLLOWUPS) / sizeof(char *))
        : s_assist_reader ? (int)(sizeof(ASK_PROMPTS_READER) / sizeof(char *))
                          : (int)(sizeof(ASK_PROMPTS) / sizeof(char *));
    int picked[4] = {-1, -1, -1, -1};
    for (int i = 0; i < 4; i++) {
        int idx;
        bool dup;
        do {
            idx = (int)(esp_random() % (uint32_t)n);
            dup = false;
            for (int j = 0; j < i; j++) if (picked[j] == idx) dup = true;
        } while (dup);
        picked[i] = idx;
        strlcpy(s_ask_prompts[i], pool[idx], 72);
    }
    s_ask_prompts_set = true;
    s_ask_rotate_us = esp_timer_get_time();
}

static int assist_suggestions(char out[4][72])
{
    if (!s_ask_prompts_set) ask_shuffle_prompts(s_assist_answering);
    for (int i = 0; i < 4; i++) strlcpy(out[i], s_ask_prompts[i], 72);
    return 4;
}

/* The actions, with "Follow up" first once there's an answer to follow up on. */
static const AssistAction *assist_actions(int *n)
{
    static AssistAction list[5];
    const AssistAction *base = s_assist_reader ? READER_ACTIONS : GENERAL_ACTIONS;
    int k = 0;
    for (int i = 0; i < 4; ++i) list[k++] = base[i];
    *n = k;
    return list;
}

/* A tap while the quiet suggestions fetch runs is queued, not dropped:
 * hub_tick sends it the moment the fetch ends (12 s cap in picco_ai). */
static char s_assist_pend_task[12];
static char s_assist_pend_q[400];
static bool s_assist_pend = false;

static bool assist_send_now(const char *task, const char *question)
{
    /* Remember the question only once it is really sent: a dropped
     * tap (busy / no memory) must not rewrite the follow-up context
     * or leave the old answer looking like its reply. */
    if (strcmp(task, "follow") != 0) {
        esp_err_t e = picco_ai_start(task, question, s_assist_ctx);
        if (e == ESP_OK)
            picco_ai_copy_utf8(s_last_q, sizeof(s_last_q),
                               question && question[0] ? question : task);
        else if (e == ESP_ERR_INVALID_STATE && picco_ai_configured()) {
            /* Heavy-slot refusal names the job; only our own job is
             * "still thinking". */
            picco_heavy_t owner = picco_heavy_owner();
            if (owner != PICCO_HEAVY_NONE && owner != PICCO_HEAVY_AI) {
                char m[80];
                snprintf(m, sizeof(m), "Busy: %s running - try again in a bit",
                         picco_heavy_name(owner));
                toast(m);
            } else toast("One moment: still thinking");
        }
        else if (e == ESP_ERR_NO_MEM)
            toast("Out of memory - try again");
        else if (!picco_ai_configured())
            toast("Set up your Apps Script first (Connect)");
        return e == ESP_OK;
    }
    char *ctx = (char *)heap_caps_malloc(1300, MALLOC_CAP_SPIRAM);
    if (!ctx) { toast("Out of memory - try again"); return false; }
    /* Piecewise UTF-8-safe cuts: %.650s could split a character in
     * the answer and send tofu back as the follow-up context. */
    size_t len = (size_t)snprintf(ctx, 1300, "Earlier question: ");
    auto add_piece = [&](const char *src, size_t cap, const char *sep) {
        if (len >= 1299) return;
        size_t room = 1300 - len;
        if (room > cap) room = cap;
        picco_ai_copy_utf8(ctx + len, room, src ? src : "");
        len += strlen(ctx + len);
        if (sep && len < 1299) len += (size_t)snprintf(ctx + len, 1300 - len, "%s", sep);
    };
    add_piece(s_last_q, 151, "\nYour answer: ");
    add_piece(picco_ai_text(), 651, "\n");
    add_piece(s_assist_ctx, 401, nullptr);
    esp_err_t e = picco_ai_start("follow", question ? question : "", ctx);
    if (e == ESP_OK)
        picco_ai_copy_utf8(s_last_q, sizeof(s_last_q), question ? question : "");
    else if (picco_ai_busy()) toast("One moment: still thinking");
    else {
        picco_heavy_t owner = picco_heavy_owner();
        if (owner != PICCO_HEAVY_NONE && owner != PICCO_HEAVY_AI) {
            char m[80];
            snprintf(m, sizeof(m), "Busy: %s running - try again in a bit",
                     picco_heavy_name(owner));
            toast(m);
        } else toast("Couldn't send - try again");
    }
    free(ctx);
    return e == ESP_OK;
}

/* Sends a question; a follow-up carries the last question and answer. */
static bool assist_send(const char *task, const char *question)
{
    if (picco_ai_suggest_pending()) {
        strlcpy(s_assist_pend_task, task, sizeof(s_assist_pend_task));
        picco_ai_copy_utf8(s_assist_pend_q, sizeof(s_assist_pend_q),
                           question ? question : "");
        s_assist_pend = true;
        s_assist_scroll = 0;
        s_assist_next = 0;   /* stale page offset into the old answer */
        s_assist_hist_n = 0;
        s_assist_answering = true;
        s_ask_prompts_set = false;
        toast("One moment: queued");
        request_draw();
        return true;
    }
    /* Only flip to the answer view once the question is really
     * sent: a refused send (heavy busy / OOM / unconfigured) left
     * the previous answer on screen as this question's reply. */
    if (!assist_send_now(task, question)) return false;
    s_assist_scroll = 0;
    s_assist_next = 0;
    s_assist_hist_n = 0;
    s_assist_answering = true;
    s_ask_prompts_set = false;   /* follow-up chips after the answer */
    return true;
}

static bool open_assistant(void)
{
    if (md_cancel_if_downloading()) return false;
    if (s_page == HUB_ASSIST) return true;
    s_assist_return = (s_page == HUB_BOOT || s_page == HUB_SLEEP || s_page == HUB_OPENING) ? HUB_HOME : s_page;
    s_assist_reader = s_page == HUB_TEXT_READ;
    if (!s_assist_ctx) s_assist_ctx = (char *)heap_caps_malloc(1400, MALLOC_CAP_SPIRAM);
    if (s_assist_ctx) {
        char title[64];
        name_without_ext(s_doc_title[0] ? s_doc_title : "", title, sizeof(title));
        if (s_assist_reader) {
            size_t off = 0, total = 0;
            const char *txt = picco_reader_page_text(&off, &total);
            /* Piecewise UTF-8-safe: %.1150s split CJK page text
             * into tofu sent as the question context. */
            size_t len = (size_t)snprintf(s_assist_ctx, 1400,
                                          "Book: %s (%d%% read)\nPage:\n",
                                          title,
                                          total ? (int)(off * 100 / total) : 0);
            if (len < 1399)
                picco_ai_copy_utf8(s_assist_ctx + len, 1400 - len,
                                   txt ? txt : "");
        } else {
            snprintf(s_assist_ctx, 1400, "Reading now: %s. Library: %d books, %d manga, %d news items. Reading streak: %d days.",
                     title[0] ? title : "nothing yet", s_counts[1], s_counts[2], s_counts[0], effective_streak());
        }
    }
    s_assist_focus = 0;
    /* Reopening while a question is still in flight (or queued) goes
     * back to Thinking/its answer, not fresh prompts that would hide
     * the reply when it lands. */
    /* A quiet suggestions fetch is not a question in flight:
     * treating it as one hid the prompts behind a stale answer. */
    bool inflight = (picco_ai_busy() && !picco_ai_suggest_pending()) ||
                    s_assist_pend;
    if (!inflight) {
        s_assist_scroll = 0;
        s_assist_next = 0;   /* stale page offset into the old answer */
        s_assist_hist_n = 0;
        s_assist_answering = false;
        ask_shuffle_prompts(false);   /* random tap prompts, instant */
    } else {
        s_assist_answering = true;
    }
    enter_page(HUB_ASSIST);
    return true;
}

static void translate_page(bool to_cantonese)
{
    /* Translate tap (Harry): this page via Gemini Ask, Cantonese with
     * Jyutping or plain English. Uses the ask task + page context, so
     * it works with the deployed Code.gs as-is. */
    s_rmenu = false;
    if (!open_assistant()) return;   /* e.g. chapter download: no stale-context send */
    assist_send("ask", to_cantonese
        ? "Translate this page into Cantonese. Traditional characters first, then Jyutping with tone numbers, line by line. Plain text."
        : "Translate this page into plain English. If it is already English, rewrite it simply. Plain text.");
    request_draw();
}
static void run_assist(int i)
{
    int n;
    const AssistAction *acts = assist_actions(&n);
    if (i < 0 || i >= n) return;
    if (!picco_ai_configured()) {
        toast("Set up your Apps Script and Gemini key first");
        return;
    }
    if (acts[i].keyboard) {
        KbTarget kt = strcmp(acts[i].task, "app") == 0 ? KB_AI_APP : strcmp(acts[i].task, "follow") == 0 ? KB_AI_FOLLOW : KB_AI_ASK;
        open_keyboard(kt, HUB_ASSIST);
        return;
    }
    const char *q = "";
    if (strcmp(acts[i].label, "Surprise me") == 0)
        q = "Surprise me with one interesting thing I probably don't know. Short.";
    else if (strcmp(acts[i].label, "Tell me a short story") == 0)
        q = "Tell me a short original story, about 200 words, with dash the ink drop in it.";
    else if (strcmp(acts[i].label, "Quiz me on this book") == 0)
        q = "Quiz me on this book so far: ask one question, wait for my tap choices.";
    assist_send(acts[i].task, q);
    request_draw();
}


/* ─── dash the tamagotchi ─────────────────────────────────────────────────── */
typedef struct { uint8_t hunger, happy, energy; int64_t last; } PetStats;  /* hunger = fullness */
static PetStats s_pet = {70, 70, 80, 0};
static bool s_pet_loaded = false;
static bool s_pet_no_save = false;   /* load hiccup: RAM stand-in,
                                      * never overwrite stored pet */
static int64_t s_pet_retry_us = 0;   /* next load retry (render
                                      * calls pet_load every frame) */
static char s_pet_say[64] = "hi Harry!";
static PetMood s_pet_react = PET_IDLE;
static int64_t s_pet_react_until = 0;
static int s_pet_taps = 0;
static int64_t s_pet_tap_at = 0;
/* Dash World: XP/level + chosen scene, persisted with the pet stats.
 * Growth (plants/fish/stars/books/floors) derives from the reading
 * streak + level in picco_dashworld.c — reading grows the worlds. */
static int32_t s_dash_xp = 0;
static int s_dash_scene = PICCO_WORLD_GARDEN;
static uint8_t s_scene_xp_mask = 0;   /* worlds already XP'd this visit */
/* Tap XP/stats are RAM-first: a commit per tap made rapid tapping
 * pay an NVS write every time. Throttled awards mark dirty and
 * flush within 30 s (render tick), on leaving the page, Home, or
 * sleep; level-ups and care actions still save at once. */
static bool s_pet_dirty = false;
static int64_t s_pet_saved_us = 0;

static void pet_save(void)
{
    if (s_pet_no_save) { s_pet_dirty = true;
                         s_pet_saved_us = esp_timer_get_time();
                         return; }
    /* Persist only sane values, and say so in the log when NVS
     * refuses: a silent failure used to lose stats/XP/scene at the
     * next reboot with no trace. Short-circuit so a partial save
     * never commits. */
    s_pet_saved_us = esp_timer_get_time();   /* attempt stamp: no retry storm */
    if (s_pet.hunger > 100) s_pet.hunger = 100;
    if (s_pet.happy > 100) s_pet.happy = 100;
    if (s_pet.energy > 100) s_pet.energy = 100;
    if (s_pet.last < 0) s_pet.last = 0;
    if (s_dash_xp < 0) s_dash_xp = 0;
    if (s_dash_xp > PICCO_DASH_XP_MAX) s_dash_xp = PICCO_DASH_XP_MAX;
    s_dash_scene = picco_world_clamp(s_dash_scene);
    nvs_handle_t h;
    if (nvs_open("picco_pet", NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW("picco.pet", "pet save: NVS open failed");
        s_pet_dirty = true;   /* flush retries later */
        return;
    }
    bool ok = nvs_set_blob(h, "stats", &s_pet, sizeof(s_pet)) == ESP_OK;
    ok = ok && nvs_set_i32(h, "xp", s_dash_xp) == ESP_OK;
    ok = ok && nvs_set_u8(h, "scene", (uint8_t)s_dash_scene) == ESP_OK;
    ok = ok && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok) { ESP_LOGW("picco.pet", "pet save failed");
               s_pet_dirty = true; return; }
    s_pet_dirty = false;
    s_pet_saved_us = esp_timer_get_time();
}
static void pet_flush(void)
{
    if (s_pet_dirty) pet_save();
}
static void pet_flush_due(void)
{
    if (s_pet_dirty &&
        esp_timer_get_time() - s_pet_saved_us >= 30000000LL)
        pet_save();
}
static void pet_load(void)
{
    /* Load once; a transient NVS error (anything but NOT_FOUND,
     * which is a fresh pet) leaves defaults in RAM as a stand-in
     * with saving blocked, and retries at most every 30 s — the
     * old code marked loaded before opening, so one hiccup let
     * the decay save overwrite stored stats/XP/scene with
     * defaults. On a successful retry the stored pet wins; XP
     * earned meanwhile (RAM XP started from 0) is added back. */
    if (!s_pet_loaded ||
        (s_pet_no_save && esp_timer_get_time() >= s_pet_retry_us)) {
        bool retrying = s_pet_loaded && s_pet_no_save;
        int32_t ram_xp = retrying ? s_dash_xp : 0;
        PetStats loaded = s_pet;
        bool have_stats = false, have_xp = false, have_scene = false;
        int32_t xp = 0;
        uint8_t scene = 0;
        bool ok = true;
        nvs_handle_t h;
        esp_err_t err = nvs_open("picco_pet", NVS_READONLY, &h);
        if (err == ESP_OK) {
            size_t len = sizeof(loaded);
            err = nvs_get_blob(h, "stats", &loaded, &len);
            if (err == ESP_OK && len == sizeof(loaded))
                have_stats = true;
            else if (err != ESP_ERR_NVS_NOT_FOUND)
                ok = false;
            err = nvs_get_i32(h, "xp", &xp);
            if (err == ESP_OK) have_xp = true;
            else if (err != ESP_ERR_NVS_NOT_FOUND) ok = false;
            err = nvs_get_u8(h, "scene", &scene);
            if (err == ESP_OK) have_scene = true;
            else if (err != ESP_ERR_NVS_NOT_FOUND) ok = false;
            nvs_close(h);
        } else if (err != ESP_ERR_NVS_NOT_FOUND) {
            ok = false;
        }
        s_pet_loaded = true;
        if (ok) {
            if (have_stats) s_pet = loaded;
            if (s_pet.hunger > 100) s_pet.hunger = 100;
            if (s_pet.happy > 100) s_pet.happy = 100;
            if (s_pet.energy > 100) s_pet.energy = 100;
            if (s_pet.last < 0) s_pet.last = 0;
            int64_t total = (have_xp && xp > 0 ? xp : 0) + ram_xp;
            if (have_xp || retrying)
                s_dash_xp = total > PICCO_DASH_XP_MAX
                                ? PICCO_DASH_XP_MAX : (int32_t)total;
            if (have_scene) s_dash_scene = picco_world_clamp(scene);
            s_pet_no_save = false;
            if (ram_xp > 0) { s_pet_dirty = true;
                              s_pet_saved_us = 0; }
        } else {
            if (!s_pet_no_save)
                ESP_LOGW("picco.pet", "pet load error: not saving "
                         "over the stored pet");
            s_pet_no_save = true;
            s_pet_retry_us = esp_timer_get_time() + 30000000LL;
        }
    }
    /* Decay runs on every peek, not just the first load per boot:
     * a Picco left awake (or living-wake cycling) for a day used to
     * keep yesterday's stats until reboot. Whole-hour steps mean a
     * peek inside the same hour writes nothing. */
    int64_t now = (int64_t)time(NULL);
    /* Only trust a sane clock (2025..2099, host-tested): stamping
     * an unsynced or bogus time would make the next load see a
     * huge elapsed span and floor dash's stats, and a stamp far
     * in the future froze decay for up to a week. Advance by
     * whole hours so the sub-hour remainder isn't discarded on
     * every peek. */
    int64_t hours = 0;
    switch (picco_pet_stamp_action(now, s_pet.last, &hours)) {
    case PICCO_PET_STAMP_RESET:
        s_pet.last = now;
        pet_save();
        break;
    case PICCO_PET_STAMP_DECAY: {
        int hu = s_pet.hunger, ha = s_pet.happy, en = s_pet.energy;
        picco_pet_decay(hours, &hu, &ha, &en);
        s_pet.hunger = (uint8_t)hu;
        s_pet.happy = (uint8_t)ha;
        s_pet.energy = (uint8_t)en;
        s_pet.last += hours * 3600;
        pet_save();   /* also flushes any throttled tap XP */
        break;
    }
    default:
        break;   /* a plain peek writes nothing */
    }
}
static void pet_react(const char *say, PetMood mood, int64_t secs)
{
    strlcpy(s_pet_say, say ? say : "", sizeof(s_pet_say));
    s_pet_react = mood;
    s_pet_react_until = esp_timer_get_time() + secs * 1000000;
    request_draw();
}
static void pet_bump(int full, int happy, int energy, const char *say, PetMood mood)
{
    pet_load();
    int f = s_pet.hunger + full, ha = s_pet.happy + happy, e = s_pet.energy + energy;
    s_pet.hunger = (uint8_t)(f < 0 ? 0 : f > 100 ? 100 : f);
    s_pet.happy = (uint8_t)(ha < 0 ? 0 : ha > 100 ? 100 : ha);
    s_pet.energy = (uint8_t)(e < 0 ? 0 : e > 100 ? 100 : e);
    int64_t now = (int64_t)time(NULL);
    if (picco_pet_clock_sane(now) && now > s_pet.last) s_pet.last = now;   /* sane clock only, never backwards */
    /* No pet_save here: every caller awards XP right after, and
     * dash_award_xp's save persists stats+xp+scene in one commit
     * (was two NVS commits per tap). */
    pet_react(say, mood, 4);
}
/* Award Dash World XP; on level-up dash celebrates in the say line.
 * Returns true when a level was gained. */
static bool dash_award_xp(int award, bool throttle_save = false)
{
    pet_load();
    bool up = picco_dash_levels_up(s_dash_xp, award);
    s_dash_xp = picco_dash_xp_add(s_dash_xp, award);
    if (throttle_save && !up) {
        s_pet_dirty = true;
        pet_flush_due();
    } else {
        pet_save();
    }
    if (up) {
        int level = picco_dash_level(s_dash_xp);
        const char *acc = picco_dash_accessory(level);
        if (acc[0])
            snprintf(s_pet_say, sizeof(s_pet_say), "LEVEL UP! Lv %d - %s!", level, acc);
        else
            snprintf(s_pet_say, sizeof(s_pet_say), "LEVEL UP! Lv %d!", level);
        s_pet_react = PET_HAPPY;
        s_pet_react_until = esp_timer_get_time() + 5000000;
    }
    request_draw();
    return up;
}
static void dash_award_read_day(void) { dash_award_xp(PICCO_XP_READ_DAY); }
static void pet_scene_action(int row)
{
    if (row < 0 || row >= PICCO_WORLD_COUNT) return;
    pet_load();
    if (row != s_dash_scene) {
        s_dash_scene = row;
        /* XP once per world per visit (the header always promised
         * this): flipping Garden<->Stars used to farm +1 forever.
         * award's pet_save persists scene+xp together (one NVS
         * commit); don't overwrite its LEVEL UP say-line. */
        bool up = false;
        if (!(s_scene_xp_mask & (1u << row))) {
            s_scene_xp_mask |= (uint8_t)(1u << row);
            up = dash_award_xp(PICCO_XP_SCENE);
        } else {
            pet_save();   /* scene choice still persists */
        }
        if (!up) {
            char say[32];
            snprintf(say, sizeof(say), "my %s!", picco_world_name(row));
            pet_react(say, PET_HAPPY, 3);
        }
    } else {
        /* Tapping the world he's already in still gets a reaction
         * (it used to look like a dead button). */
        char say[40];
        snprintf(say, sizeof(say), "my %s! best one", picco_world_name(row));
        pet_react(say, PET_HAPPY, 3);
    }
    request_draw();
}
static PetMood pet_current_mood(void)
{
    if (esp_timer_get_time() < s_pet_react_until) return s_pet_react;
    if (s_pet.energy < 25) return PET_SLEEPY;
    if (s_pet.hunger < 30) return PET_THINK;
    if (s_pet.happy > 75) return PET_HAPPY;
    return PET_IDLE;
}
static void pet_bar(Screen &screen, int y, const char *label, int v)
{
    auto &t = screen.frame().target();
    draw_text(40, y, FONT_M14, label, Color::DarkGray);
    Rect bar{150, (int16_t)y, (int16_t)(g_w - 190), 18};
    t.stroke(bar, Paint::solid(Color::Black), 2, 9);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    char pct[8]; snprintf(pct, sizeof(pct), "%d%%", v);
    draw_text(g_w - 36, y, FONT_M14, pct, Color::DarkGray);
    int fill = bar.width * v / 100;
    if (v > 0 && fill < 10) fill = 10;   /* 1-3% still shows a nub */
    if (fill > 0) t.fill(Rect{bar.x, bar.y, (int16_t)fill, bar.height}, Paint::solid(Color::Black), 9);
}

/* Dash World scenes: vector doodles behind dash, grown by streak +
 * level. Deterministic positions (no RNG state), s_pet_frame animates
 * fish/bubbles/twinkle on the existing 3 s pet tick — partial-refresh
 * friendly, one redraw per tick like the rest of the page. */
static void draw_world_scene(Screen &screen, Rect box)
{
    auto &t = screen.frame().target();
    const Paint ink = Paint::solid(Color::Black), paper = Paint::solid(Color::White);
    const Paint gray = Paint::solid(Color::DarkGray);
    t.stroke(box, ink, 2, 18);
    const int fr = s_pet_frame;
    picco_world_growth_t g = picco_world_growth(effective_streak(),
                                                picco_dash_level(s_dash_xp));
    auto px = [&](int x, int y, int w, int h, Paint c, int r = 0) {
        t.fill(Rect{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h}, c, (uint8_t)r);
    };
    const int x0 = box.x + 12, x1 = box.x + box.width - 12;
    const int ground = box.y + box.height - 34;
    switch (s_dash_scene) {
    case PICCO_WORLD_GARDEN: {
        px(box.x + 30, box.y + 22, 34, 34, ink, 17);          /* sun */
        px(box.x + 38, box.y + 30, 18, 18, paper, 9);
        px(x0, ground, x1 - x0, 4, ink);                      /* soil */
        for (int i = 0; i < g.plants; i++) {
            int x = x0 + 14 + i * ((x1 - x0 - 28) / 11);
            int h = 34 + (i * 13) % 40;
            px(x, ground - h, 4, h, ink);                     /* stem */
            px(x - 8, ground - h - 16, 20, 20, i & 1 ? gray : ink, 10);  /* bloom */
            px(x - 2, ground - h - 10, 8, 8, paper, 4);
            px(x - 12, ground - h / 2, 12, 6, gray, 3);       /* leaf */
        }
        break;
    }
    case PICCO_WORLD_AQUARIUM: {
        for (int i = 0; i < 7; i++) {                         /* bubbles rise */
            int x = x0 + 20 + (i * 61) % (x1 - x0 - 40);
            int y = ground - 20 - ((fr * 18 + i * 47) % 170);
            t.stroke(Rect{(int16_t)x, (int16_t)y, 12, 12}, gray, 2, 6);
        }
        for (int i = 0; i < g.fish; i++) {
            int dir = (i & 1) ? -1 : 1;
            int span = x1 - x0 - 90;
            int travel = (fr * 22 + i * 83) % (2 * span);
            int x = x0 + 16 + (travel < span ? travel : 2 * span - travel);
            int y = box.y + 36 + (i * 53) % 150;
            px(x, y, 34, 16, i & 1 ? gray : ink, 8);          /* body */
            px(dir > 0 ? x - 12 : x + 34, y + 2, 12, 12, ink, 3);  /* tail */
            px(dir > 0 ? x + 24 : x + 4, y + 5, 5, 5, paper, 2);   /* eye */
        }
        for (int i = 0; i < 5; i++) {                         /* seaweed */
            int x = x0 + 24 + i * ((x1 - x0 - 48) / 4);
            px(x + ((fr + i) & 1) * 4, ground - 52, 6, 52, gray, 3);
        }
        px(x0, ground + 18, x1 - x0, 4, gray);                /* sand */
        break;
    }
    case PICCO_WORLD_STARS: {
        px(box.x + box.width - 86, box.y + 20, 44, 44, ink, 22);  /* moon */
        px(box.x + box.width - 70, box.y + 16, 40, 40, paper, 20);
        int prevx = -1, prevy = -1;
        for (int i = 0; i < g.stars; i++) {
            int x = x0 + 16 + (i * 97 + 31) % (x1 - x0 - 32);
            int y = box.y + 22 + (i * 61 + 17) % (box.height - 90);
            int r = ((fr + i) % 3 == 0) ? 5 : 3;             /* twinkle */
            px(x - r, y - 1, 2 * r, 3, ink);
            px(x - 1, y - r, 3, 2 * r, ink);
            if (i < 8 && prevx >= 0) {                        /* constellation line */
                int steps = 8;
                for (int k = 1; k < steps; k++)
                    px(prevx + (x - prevx) * k / steps,
                       prevy + (y - prevy) * k / steps, 3, 3, gray, 1);
            }
            if (i < 8) { prevx = x; prevy = y; }
        }
        break;
    }
    case PICCO_WORLD_SHELF: {
        for (int shelf = 0; shelf < 3; shelf++) {
            int y = box.y + 78 + shelf * 72;
            px(x0, y, x1 - x0, 6, ink);                       /* shelf board */
            int per = (g.books + 2) / 3;
            for (int i = 0; i < per; i++) {
                int idx = shelf * per + i;
                if (idx >= g.books) break;
                int bw = 20 + (idx * 7) % 12, bh = 46 + (idx * 11) % 18;
                int x = x0 + 12 + i * 46;
                if (x + bw > x1 - 8) break;
                px(x, y - bh, bw, bh, idx & 1 ? gray : ink, 2);
                px(x + 4, y - bh + 8, bw - 8, 4, paper);
            }
        }
        break;
    }
    default: {   /* treehouse */
        int trunk_x = box.x + box.width / 2 - 16;
        px(trunk_x, box.y + 90, 32, ground - box.y - 90, ink);   /* trunk */
        for (int i = 0; i < g.leaves; i++) {                     /* canopy */
            int x = box.x + 40 + (i * 71 + 23) % (box.width - 110);
            int y = box.y + 16 + (i * 37 + 11) % 74;
            px(x, y, 26, 18, i & 1 ? gray : ink, 9);
        }
        for (int f = 0; f < g.floors; f++) {                     /* house floors */
            /* 46px pitch: 4 floors used to poke above the scene box
             * into the world-picker buttons. */
            int w = 150 - f * 18, x = box.x + box.width / 2 - w / 2;
            int y = ground - 58 - f * 46;
            px(x, y, w, 44, paper, 6);
            t.stroke(Rect{(int16_t)x, (int16_t)y, (int16_t)w, 44}, ink, 3, 6);
            px(x + w / 2 - 13, y + 10, 26, 24, ink, 4);          /* window */
            px(x + w / 2 - 8, y + 15, 16, 14, paper, 3);
        }
        px(x0, ground + 18, x1 - x0, 4, ink);                    /* grass */
        break;
    }
    }
}

/* The cooler thing dash wears at this level, drawn over the pet at
 * (x, y) with unit u (same footprint as draw_pet). */
static void draw_dash_accessory(Screen &screen, int x, int y, int u)
{
    if (u < 1) return;
    auto &t = screen.frame().target();
    const Paint ink = Paint::solid(Color::Black), paper = Paint::solid(Color::White);
    const Paint gray = Paint::solid(Color::DarkGray);
    auto px = [&](int dx, int dy, int w, int h, Paint c, int r = 0) {
        t.fill(Rect{(int16_t)(x + dx * u), (int16_t)(y + dy * u),
                    (int16_t)(w * u), (int16_t)(h * u)}, c, (uint8_t)(r * u));
    };
    switch (picco_dash_accessory_id(picco_dash_level(s_dash_xp))) {
    case 1:   /* scarf */
        px(2, 7, 6, 1, gray); px(7, 8, 1, 2, gray);
        break;
    case 2:   /* star pin */
        px(7, 5, 1, 2, paper); px(6, 6, 3, 1, paper);
        break;
    case 3:   /* cap */
        px(3, 0, 4, 1, ink); px(2, 1, 7, 1, ink);
        break;
    case 4:   /* cape */
        px(0, 3, 1, 6, gray); px(9, 3, 1, 6, gray);
        break;
    case 5:   /* rocket fins */
        px(0, 6, 2, 3, ink); px(8, 6, 2, 3, ink);
        break;
    case 6:   /* crown */
        px(3, 0, 1, 1, ink); px(5, 0, 1, 1, ink); px(7, 0, 1, 1, ink);
        px(3, 1, 5, 1, ink);
        break;
    case 7:   /* halo */
        t.stroke(Rect{(int16_t)(x + 3 * u), (int16_t)(y - u),
                       (int16_t)(4 * u), (int16_t)u}, ink, 3, (uint8_t)(u / 2));
        break;
    case 8:   /* galaxy swirl */
        px(1, 2, 1, 1, paper); px(8, 3, 1, 1, paper);
        px(2, 6, 1, 1, paper); px(7, 7, 1, 1, paper);
        break;
    case 9:   /* legend aura */
        t.stroke(Rect{(int16_t)(x - u), (int16_t)(y - u),
                       (int16_t)(12 * u), (int16_t)(12 * u)}, ink, 3, (uint8_t)(3 * u));
        px(4, 0, 2, 1, ink); px(3, 1, 4, 1, ink);
        break;
    default:
        break;
    }
}

static void render_pet(Screen &screen)
{
    pet_load();
    pet_flush_due();   /* throttled tap XP lands within 30 s */
    draw_header(screen, "Dash World", true);
    /* Scene picker: five worlds, current one filled. ROW_BASE rows,
     * page-checked in on_row — zero new handler ids. */
    const int cw = (g_w - 28 - 4 * 5) / 5;
    for (int i = 0; i < PICCO_WORLD_COUNT; i++) {
        Rect r{(int16_t)(14 + i * (cw + 5)), 64, (int16_t)cw, 40};
        draw_button(screen, r, picco_world_name(i),
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i),
                    i == s_dash_scene);
    }
    Rect box{14, 114, (int16_t)(g_w - 28), 248};
    draw_world_scene(screen, box);
    /* dash himself, tappable (no text button for dash) */
    const int du = 13, dx = g_w / 2 - 5 * du, dy = 176;
    PetMood mood = pet_current_mood();
    draw_dash_cute(screen, dx, dy, du, mood);
    /* Accessory follows draw_pet's odd-frame bob, like the anime
     * headband, instead of floating off his head every other beat. */
    int bob = (mood != PET_SLEEPY && mood != PET_DREAM &&
               (s_pet_frame & 1)) ? du / 2 : 0;
    draw_dash_accessory(screen, dx, dy + bob, du);
    screen.frame().hit(Rect{(int16_t)(g_w / 2 - 90), 130, 180, 210}, ACT_PICCO_PET_TAP);
    const char *say = s_pet_say;
    if (esp_timer_get_time() >= s_pet_react_until) {
        if (s_pet.hunger < 30) say = "my tummy is rumbling...";
        else if (s_pet.energy < 25) say = "so sleepy... nap time?";
        else if (s_pet.happy < 35) say = "play with me?";
        else if (s_pet.happy > 85) say = "best day ever!";
        else say = "hi Harry!";   /* not yesterday's LEVEL UP forever */
    }
    char saybuf[64];
    ellipsize_to(saybuf, sizeof(saybuf), FONT_M20, say, g_w - 40);
    draw_text_centered(g_w / 2, 372, FONT_M20, saybuf);
    /* Level + XP: dash grows cooler as Harry reads and plays. */
    int level = picco_dash_level(s_dash_xp);
    const char *acc = picco_dash_accessory(level);
    char lvl[72];
    if (level >= PICCO_DASH_MAX_LEVEL)
        snprintf(lvl, sizeof(lvl), "Lv %d LEGEND - %s", level, acc);
    else if (acc[0])
        snprintf(lvl, sizeof(lvl), "Lv %d - %s - %d XP to Lv %d",
                 level, acc, (int)picco_dash_xp_to_next(s_dash_xp), level + 1);
    else
        snprintf(lvl, sizeof(lvl), "Lv %d - %d XP to Lv %d",
                 level, (int)picco_dash_xp_to_next(s_dash_xp), level + 1);
    char lvlbuf[80];
    ellipsize_to(lvlbuf, sizeof(lvlbuf), FONT_M16, lvl, g_w - 28);
    draw_text_centered(g_w / 2, 404, FONT_M16, lvlbuf);
    pet_bar(screen, 432, "XP", picco_dash_level_pct(s_dash_xp));
    pet_bar(screen, 460, "Tummy", s_pet.hunger);
    pet_bar(screen, 488, "Happy", s_pet.happy);
    pet_bar(screen, 516, "Energy", s_pet.energy);
    const int bw = (g_w - 44) / 3;
    /* The care dash needs most calls out (same thresholds as the
     * say line), so tap-only Harry sees where to tap. */
    draw_button(screen, Rect{14, 548, (int16_t)bw, 56},
                s_pet.hunger < 30 ? "Feed!" : "Feed", ACT_PICCO_PET_FEED,
                s_pet.hunger < 30);
    draw_button(screen, Rect{(int16_t)(22 + bw), 548, (int16_t)bw, 56},
                s_pet.happy < 35 ? "Play!" : "Play", ACT_PICCO_PET_PLAY,
                s_pet.happy < 35);
    draw_button(screen, Rect{(int16_t)(30 + 2 * bw), 548, (int16_t)bw, 56},
                s_pet.energy < 25 ? "Nap!" : "Nap", ACT_PICCO_PET_NAP,
                s_pet.energy < 25);
    /* The true-agent path: dash researches fresh news live (picco_muse_text). */
    draw_button(screen, Rect{14, 616, (int16_t)(g_w - 28), 52}, "Fresh news from dash",
                ACT_PICCO_DASH_NEWS, true);
    draw_wrapped(30, 680, g_w - 60, FONT_M14,
                 "Tap dash (double/triple too). Swipe up feed, down nap, sideways play. Side buttons switch worlds, Select taps dash. Reading grows his worlds.",
                 3, 4, true, Color::DarkGray);
}
static void pet_action(int id)
{
    if (s_page != HUB_PET) return;   /* stale hit from another page */
    pet_load();   /* decay first: a hungry dash accepts the feed */
    if (id == ACT_PICCO_PET_FEED) {
        if (!picco_pet_action_useful(PICCO_PET_FEED, s_pet.hunger, s_pet.happy, s_pet.energy))
            pet_react("I'm full! no more, thanks", PET_HAPPY, 3);
        else { pet_bump(25, 5, 0, "nom nom nom! thank you!", PET_HAPPY); dash_award_xp(PICCO_XP_FEED); }
    }
    else if (id == ACT_PICCO_PET_PLAY) {
        if (!picco_pet_action_useful(PICCO_PET_PLAY, s_pet.hunger, s_pet.happy, s_pet.energy))
            pet_react("so happy already!", PET_HAPPY, 3);
        else { pet_bump(-5, 15, -10, "wheee! again again!", PET_HAPPY); dash_award_xp(PICCO_XP_PLAY); }
    }
    else if (id == ACT_PICCO_PET_NAP) {
        if (!picco_pet_action_useful(PICCO_PET_NAP, s_pet.hunger, s_pet.happy, s_pet.energy))
            pet_react("wide awake! let's read", PET_HAPPY, 3);
        else { pet_bump(-5, 5, 30, "zzz... dream of books...", PET_DREAM); dash_award_xp(PICCO_XP_NAP); }
    }
    else if (id == ACT_PICCO_PET_TAP) {
        int64_t now = esp_timer_get_time();
        s_pet_taps = (now - s_pet_tap_at < 700000) ? s_pet_taps + 1 : 1;
        s_pet_tap_at = now;
        if (s_pet_taps >= 3) { s_pet_taps = 0; pet_bump(0, 10, -5, "TRIPLE TAP! rocket dash!", PET_THINK); dash_award_xp(PICCO_XP_TRIPLE_TAP, true); }
        else if (s_pet_taps == 2) { pet_bump(0, 6, 0, "double tap! star dash!", PET_HAPPY); dash_award_xp(PICCO_XP_DOUBLE_TAP, true); }
        else { pet_bump(0, 2, 0, "hehe, that tickles", PET_HAPPY); dash_award_xp(PICCO_XP_TAP, true); }
    }
}

static void render_assist(Screen &screen)
{
    draw_header(screen, "Ask", true);
    int n;
    const AssistAction *acts = assist_actions(&n);
    for (int i = 0; i < n; ++i) {
        row_box(screen, Rect{14, (int16_t)(66 + i * 60), (int16_t)(g_w - 28), 52}, s_keys_used && s_assist_focus == i,
                acts[i].label, "", i);
    }
    picco_ai_status_t st = {};
    picco_ai_get_status(&st);
    const int top = 66 + n * 60 + 10;
    auto &t = screen.frame().target();
    t.fill(Rect{14, (int16_t)top, (int16_t)(g_w - 28), 2}, Paint::solid(Color::Black));
    if (st.busy || s_assist_pend) {
        draw_pet(screen, g_w / 2 - 50, top + 60, 10, PET_THINK);
        char think[40];
        if (s_assist_pend && !st.busy)
            strlcpy(think, "Queued...", sizeof(think));
        else if (st.elapsed_s >= 5) {
            char el[16];
            fmt_elapsed(el, sizeof(el), st.elapsed_s);
            snprintf(think, sizeof(think), "Thinking... %s", el);
        } else
            strlcpy(think, "Thinking...", sizeof(think));
        draw_text_centered(g_w / 2, top + 190, FONT_M16, think,
                           Color::DarkGray);
        const char *q = s_assist_pend ? s_assist_pend_q : s_last_q;
        if (q[0]) {
            char fit[96];
            ellipsize_to(fit, sizeof(fit), FONT_M14, q, g_w - 56);
            draw_text_centered(g_w / 2, top + 222, FONT_M14, fit, Color::DarkGray);
        }
        return;
    }
    const char *ans = picco_ai_text();
    if (!s_assist_answering) {   /* just opened: questions to tap, written for now */
        if (!picco_ai_configured()) {
            draw_wrapped(30, top + 40, g_w - 60, FONT_M14,
                         "Add your Apps Script URL and token, and a Gemini key in the script, to turn this on.", 4, 4, true,
                         Color::DarkGray);
            return;
        }
        char sugg[4][72];
        int k = assist_suggestions(sugg);
        draw_text(22, top + 12, FONT_M14, "Try asking - tap one", Color::DarkGray);
        for (int i = 0; i < k; ++i) {
            Rect r{14, (int16_t)(top + 38 + i * 56), (int16_t)(g_w - 28), 48};
            t.stroke(r, Paint::solid(Color::Black), 1, 24);
            char fit[96];
            ellipsize_to(fit, sizeof(fit), FONT_M14, sugg[i], r.width - 36);
            draw_text(r.x + 18, r.y + 15, FONT_M14, fit);
            screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + n + i));
        }
        draw_button(screen, Rect{14, (int16_t)(top + 38 + k * 56), (int16_t)(g_w - 28), 48},
                    "Refresh prompts", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + n + 4), true);
        return;
    }
    if (!st.ok || !ans[0]) {
        draw_wrapped(30, top + 30, g_w - 60, FONT_M14,
                     st.status[0] ? st.status : (picco_ai_configured() ? "Pick an action, or ask anything."
                                                                       : "Add your Apps Script URL and token, and a Gemini key in the script, to turn this on."),
                     4, 4, true, Color::DarkGray);
        return;
    }
    if (s_assist_scroll >= strlen(ans)) { s_assist_scroll = 0; s_assist_next = 0; s_assist_hist_n = 0; }
    const char *from = ans + s_assist_scroll;
    /* Reserve bottom for 4 follow-up chips + refresh (tap-only). */
    const int chips_top = g_h - 4 * 52 - 56;
    const char *end = draw_page(22, top + 16, g_w - 44, FONT_M16, from,
                                (chips_top - top - 40) / (line_height(FONT_M16) + 6), 6);
    s_assist_next = (size_t)(end - ans);
    if (*end) draw_text_centered(g_w / 2, chips_top - 26, FONT_M14,
                                 s_assist_hist_n ? "Down: more - Up: back" : "Down: more",
                                 Color::DarkGray);
    char sugg[4][72];
    int k = assist_suggestions(sugg);
    for (int i = 0; i < k; ++i) {
        Rect r{14, (int16_t)(chips_top + i * 52), (int16_t)(g_w - 28), 46};
        t.fill(r, Paint::solid(Color::Black), 23);
        char fit[96];
        ellipsize_to(fit, sizeof(fit), FONT_M14, sugg[i], r.width - 36);
        draw_text(r.x + 18, r.y + 14, FONT_M14, fit, Color::White);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + n + i));
    }
    draw_button(screen, Rect{14, (int16_t)(chips_top + 4 * 52), (int16_t)(g_w - 28), 48},
                "Refresh follow-ups", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + n + 4));
}

static void assist_key(int key)
{
    int n;
    assist_actions(&n);
    const char *ans = picco_ai_text();
    if (s_assist_focus < 0) s_assist_focus = 0;
    if (s_assist_focus >= n) s_assist_focus = n - 1;
    if (key == PICCO_KEY_UP) {
        if (s_assist_hist_n > 0) s_assist_scroll = s_assist_hist[--s_assist_hist_n];
        else if (s_assist_scroll > 0) s_assist_scroll = 0;
        else if (s_assist_focus > 0) s_assist_focus--;
    } else if (key == PICCO_KEY_DOWN) {
        /* "Down: more" must page the answer first: it used to walk
         * the action focus (invisible until a key press) and only
         * page once focus reached the last action. */
        if (s_assist_answering && ans[0] &&
            s_assist_next > s_assist_scroll &&
            s_assist_next < strlen(ans) && ans[s_assist_next]) {
            if (s_assist_hist_n < 16) s_assist_hist[s_assist_hist_n++] = s_assist_scroll;
            s_assist_scroll = s_assist_next;
        } else if (s_assist_focus < n - 1) s_assist_focus++;
    } else {
        if (picco_ai_busy() && !picco_ai_suggest_pending())
            toast("One moment: still thinking");
        else
            run_assist(s_assist_focus);
        return;
    }
    request_draw();
}

/* An "app" answer: JSON (maybe in a code fence) saved into Apps if it parses. */
static void save_ai_app(const char *text)
{
    const char *a = strchr(text, '{'), *b = strrchr(text, '}');
    if (!a || !b || b < a) { toast("dash couldn't make that app"); return; }
    size_t len = (size_t)(b - a + 1);
    char *js = (char *)heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM);
    if (!js) return;
    memcpy(js, a, len);
    js[len] = '\0';
    cJSON *r = cJSON_Parse(js);
    const cJSON *type = r ? cJSON_GetObjectItem(r, "type") : nullptr;
    /* Only types the Apps renderer actually runs; anything else would
     * save a dead tile. */
    static const char *const KNOWN[] = {
        "checklist", "flashcards", "timer", "stopwatch", "countdown",
        "quotes", "weather",  /* dashboard merged into Weather */
    };
    bool known = false;
    if (cJSON_IsString(type))
        for (const char *k : KNOWN)
            if (strcmp(type->valuestring, k) == 0) known = true;
    if (known) {
        /* The fields the renderer needs, or the tile opens blank. */
        const char *t = type->valuestring;
        auto str_array = [&](const char *key) {
            const cJSON *a = cJSON_GetObjectItem(r, key);
            if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) == 0)
                return false;
            for (int i = 0; i < cJSON_GetArraySize(a); i++)
                if (cJSON_IsString(cJSON_GetArrayItem(a, i)))
                    return true;
            return false;
        };
        if (strcmp(t, "checklist") == 0) known = str_array("items");
        else if (strcmp(t, "quotes") == 0) known = str_array("lines");
        else if (strcmp(t, "flashcards") == 0) {
            const cJSON *a = cJSON_GetObjectItem(r, "cards");
            known = false;
            if (cJSON_IsArray(a))
                for (int i = 0; i < cJSON_GetArraySize(a) && !known; i++) {
                    const cJSON *c = cJSON_GetArrayItem(a, i);
                    known = cJSON_IsArray(c) &&
                            cJSON_IsString(cJSON_GetArrayItem(c, 0)) &&
                            cJSON_IsString(cJSON_GetArrayItem(c, 1));
                }
        } else if (strcmp(t, "countdown") == 0)
            known = cJSON_IsString(cJSON_GetObjectItem(r, "date"));
        else if (strcmp(t, "dashboard") == 0)
            known = cJSON_IsString(cJSON_GetObjectItem(r, "url"));
    }
    if (known && picco_sd_mounted()) {
        mkdir(PICCO_APPS_DIR, 0775);
        char path[96], part[112];
        /* time() alone collides for two apps made in one second (or a
         * pre-NTP clock): walk to a free name instead of clobbering. */
        for (int i = 0; ; i++) {
            snprintf(path, sizeof(path), PICCO_APPS_DIR "/ai-%lu-%d.json",
                     (unsigned long)time(nullptr), i);
            struct stat st;
            if (stat(path, &st) != 0 || i > 99) break;
        }
        snprintf(part, sizeof(part), "%s.part", path);
        FILE *f = fopen(part, "wb");
        bool ok = f && fwrite(js, 1, len, f) == len;
        if (f && fclose(f) != 0) ok = false;
        if (ok && rename(part, path) == 0) toast("New app added to Apps");
        else { remove(part); toast("Couldn't save that app"); }
    } else {
        toast("dash couldn't make that app");
    }
    cJSON_Delete(r);
    free(js);
}

static void open_dash_news(bool force);
static void open_dash_prompt(const char *title, const char *choice);
static void on_assist(const freeink::ui::ActionEvent &, void *)
{
    /* Double-tap dash = fresh news (Harry); single tap = Ask. */
    static int64_t s_last_dash_tap_us = 0;
    int64_t now = esp_timer_get_time();
    if (now - s_last_dash_tap_us < 700000) {
        s_last_dash_tap_us = 0;
        open_dash_news(false);
        return;
    }
    s_last_dash_tap_us = now;
    open_assistant();
}

/* ─── Google sign-in ───────────────────────────────────────────────────── */

static void qr_capture(esp_qrcode_handle_t qrcode)
{
    int n = esp_qrcode_get_size(qrcode);
    if (n <= 0 || n > 120) return;
    if (!s_qr) s_qr = (uint8_t *)heap_caps_malloc(120 * 120, MALLOC_CAP_SPIRAM);
    if (!s_qr) return;
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) s_qr[y * n + x] = esp_qrcode_get_module(qrcode, x, y) ? 1 : 0;
    s_qr_size = n;
}

static void make_qr(const char *text)
{
    if (!text[0] || (strcmp(text, s_qr_text) == 0 && s_qr_size > 0)) return;
    strlcpy(s_qr_text, text, sizeof(s_qr_text));
    s_qr_size = 0;
    esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
    cfg.display_func = qr_capture;
    cfg.max_qrcode_version = 15;
    cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
    esp_qrcode_generate(&cfg, text);
}

static void render_pair(Screen &screen)
{
    draw_header(screen, "Sign in", true);
    auto &t = screen.frame().target();
    picco_pair_status_t st = {};
    picco_pair_get_status(&st);
    if (st.url[0] && s_qr_size > 0) {
        int px = 300 / (s_qr_size + 8);
        if (px < 2) px = 2;
        int side = px * (s_qr_size + 8);
        int ox = (g_w - side) / 2 + 4 * px, oy = 76 + 4 * px;
        for (int y = 0; y < s_qr_size; ++y)
            for (int x = 0; x < s_qr_size; ++x)
                if (s_qr[y * s_qr_size + x]) t.fill(Rect{(int16_t)(ox + x * px), (int16_t)(oy + y * px), (int16_t)px, (int16_t)px}, Paint::solid(Color::Black));
        int y = 76 + side + 18;
        char code[24];
        if (strlen(st.code) == 6)
            snprintf(code, sizeof(code), "%c%c%c-%c%c%c", st.code[0], st.code[1], st.code[2], st.code[3], st.code[4], st.code[5]);
        else
            strlcpy(code, st.code, sizeof(code));
        draw_text_centered(g_w / 2, y, FONT_M28, code);
        y += 52;
        draw_text_centered(g_w / 2, y, FONT_M14, "1. Scan with your phone's camera");
        draw_text_centered(g_w / 2, y + 26, FONT_M14, "2. Sign in with Google");
        draw_text_centered(g_w / 2, y + 52, FONT_M14, "3. Tap Approve");
    } else if (st.linked && !st.busy) {
        draw_pet(screen, g_w / 2 - 60, 180, 12, PET_HAPPY);
        draw_text_centered(g_w / 2, 340, FONT_M20, "This Picco is linked");
        draw_wrapped(40, 380, g_w - 80, FONT_M14, "Drive sync and AI use its own key. Press Power to link again.", 3, 4, true, Color::DarkGray);
    }
    draw_wrapped(30, g_h - 110, g_w - 60, FONT_M16, st.status[0] ? st.status : "Press Power to get a sign-in code", 3, 4, true,
                 Color::DarkGray);
}

static FontId reader_font(void)
{
    /* Large-print beyond the old max: M36/M48 are the same bundled
     * Montserrat TTF at bigger em sizes (slots 6/7 of 8). */
    static const FontId SIZES[6] = {FONT_M14, FONT_M16, FONT_M20,
                                    FONT_M28, FONT_M36, FONT_M48};
    return s_cfg.font == 1 ? FONT_UNSCII16
                           : SIZES[s_cfg.size > 5 ? 3 : s_cfg.size];
}

static const int REFRESH_PAGES[5] = {1, 5, 10, 20, 0};

static void apply_cfg(void)
{
    int pages = REFRESH_PAGES[s_cfg.refresh % 5];
    picco_eink_set_clean_interval(pages > 0 ? pages : 1000000);   /* 0 = never: effectively off */
}

/* One sanitizer for load/save/activate: a corrupt blob or RAM value
 * falls back to Harry's defaults (Extra large, tight, narrow), never
 * to a size/font the reader then has to guess at. */
static void sanitize_cfg(void)
{
    if (s_cfg.font > 1) s_cfg.font = 0;
    if (s_cfg.size > 5) s_cfg.size = 3;
    if (s_cfg.zones > 2) s_cfg.zones = 0;
    if (s_cfg.refresh > 4) s_cfg.refresh = 2;
    if (s_cfg.sleep > 4) s_cfg.sleep = 0;
    if (s_cfg.spacing > 2) s_cfg.spacing = 0;
    if (s_cfg.margins > 2) s_cfg.margins = 0;
    if (s_cfg.dark > 1) s_cfg.dark = 0;
    if (s_autosync > 3) s_autosync = 1;
    if (s_sort >= PICCO_SORT_COUNT) s_sort = PICCO_SORT_NEWEST;
    if (s_night_start < 0 || s_night_start >= 1440) s_night_start = 22 * 60;
    if (s_night_end < 0 || s_night_end >= 1440) s_night_end = 7 * 60;
}

/* A transient NVS failure at boot must not let defaults overwrite
 * Harry's stored settings on the next save (same class as the pet /
 * games / stocks guards): RAM keeps whatever read OK, saving is
 * blocked, and each save retries the read and merges - fields Harry
 * changed since the failed load win, the rest take stored values. */
struct CfgSet {
    PiccoCfg cfg;
    uint8_t autosync, sort;
    bool landscape, night_on, diag_on;
    int night_start, night_end;
    char anim[PICCO_ANIM_NAME_MAX];
};
static bool s_cfg_no_save = false;
static CfgSet s_cfg_snap;
static void night_apply(void);

/* Reads the whole set into o (defaults first). Returns false with
 * *transient set when the store couldn't be read reliably; a fresh
 * namespace / missing key is a reliable default, and a corrupt or
 * over-long value is a reliable "use the default" too. */
static bool cfg_read(CfgSet &o, bool &transient)
{
    o = {{0, 3, 0, 2, 0, 0, 0, 0}, 1, PICCO_SORT_NEWEST,
         false, false, true, 22 * 60, 7 * 60, ""};
    transient = false;
    nvs_handle_t h;
    esp_err_t err = nvs_open("picco_cfg", NVS_READONLY, &h);
    if (err != ESP_OK) {
        transient = err != ESP_ERR_NVS_NOT_FOUND;
        return !transient;
    }
    auto note = [&](esp_err_t e) {
        if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND &&
            e != ESP_ERR_NVS_INVALID_LENGTH)
            transient = true;
    };
    size_t len = sizeof(o.cfg);
    PiccoCfg c;
    err = nvs_get_blob(h, "cfg", &c, &len);
    if (err == ESP_OK && len == sizeof(c)) o.cfg = c;
    else note(err);
    uint8_t v = 0;
    err = nvs_get_u8(h, "autosync", &v);
    if (err == ESP_OK && v <= 3) o.autosync = v; else note(err);
    err = nvs_get_u8(h, "sort", &v);
    if (err == ESP_OK && v < PICCO_SORT_COUNT) o.sort = v; else note(err);
    err = nvs_get_u8(h, "landscape", &v);
    if (err == ESP_OK) o.landscape = v != 0; else note(err);
    err = nvs_get_u8(h, "night_on", &v);
    if (err == ESP_OK) o.night_on = v != 0; else note(err);
    err = nvs_get_u8(h, "diag_on", &v);
    if (err == ESP_OK) o.diag_on = v != 0; else note(err);
    int16_t nm = 0;
    err = nvs_get_i16(h, "night_start", &nm);
    if (err == ESP_OK && nm >= 0 && nm < 1440) o.night_start = nm; else note(err);
    err = nvs_get_i16(h, "night_end", &nm);
    if (err == ESP_OK && nm >= 0 && nm < 1440) o.night_end = nm; else note(err);
    size_t plen = sizeof(o.anim);
    err = nvs_get_str(h, "anim_pack", o.anim, &plen);
    if (err != ESP_OK || !picco_anim_pack_name_ok(o.anim)) {
        o.anim[0] = '\0';
        note(err);
    }
    nvs_close(h);
    return !transient;
}

static void cfg_apply(const CfgSet &o)
{
    s_cfg = o.cfg;
    s_autosync = o.autosync;
    s_sort = o.sort;
    s_landscape_read = o.landscape;
    s_night_on = o.night_on;
    s_diag_on = o.diag_on;
    s_night_start = o.night_start;
    s_night_end = o.night_end;
    strlcpy(s_anim_pack, o.anim, sizeof(s_anim_pack));
}

static CfgSet cfg_current(void)
{
    CfgSet o;
    o.cfg = s_cfg;
    o.autosync = s_autosync;
    o.sort = s_sort;
    o.landscape = s_landscape_read;
    o.night_on = s_night_on;
    o.diag_on = s_diag_on;
    o.night_start = s_night_start;
    o.night_end = s_night_end;
    strlcpy(o.anim, s_anim_pack, sizeof(o.anim));
    return o;
}

static void load_cfg(void)
{
    CfgSet o;
    bool transient = false;
    cfg_read(o, transient);
    cfg_apply(o);
    sanitize_cfg();
    s_cfg_no_save = transient;
    if (transient) {
        s_cfg_snap = cfg_current();
        ESP_LOGW("picco.cfg", "settings read failed; saving blocked until it reads back");
    } else {   /* once: Harry wants way bigger + tighter by default:
         * Extra large (28), tight spacing, narrow margins. Smaller
         * options stay in Settings/reader menu. Only a genuinely
         * absent marker migrates - a transient read error used to
         * force the defaults over Harry's chosen size and save. */
        nvs_handle_t h2;
        uint8_t done = 0;
        if (nvs_open("picco_cfg", NVS_READWRITE, &h2) == ESP_OK) {
            if (nvs_get_u8(h2, "sz3", &done) == ESP_ERR_NVS_NOT_FOUND) {
                if (s_cfg.size < 3) s_cfg.size = 3;
                s_cfg.spacing = 0;
                s_cfg.margins = 0;
                if (nvs_set_blob(h2, "cfg", &s_cfg, sizeof(s_cfg)) == ESP_OK &&
                    nvs_set_u8(h2, "sz3", 1) == ESP_OK)
                    nvs_commit(h2);   /* else retry next boot */
            }
            nvs_close(h2);
        }
    }
    picco_reader_set_sort((picco_sort_t)s_sort);
}

static bool save_cfg(void)
{
    /* Persist only valid values (font switch crash-proofing): a bad
     * blob must never come back at boot. Returns false on any NVS
     * failure so callers don't toast "Saved" over a lost setting. */
    sanitize_cfg();
    if (s_cfg_no_save) {
        CfgSet stored;
        bool transient = false;
        if (!cfg_read(stored, transient)) {
            ESP_LOGW("picco.cfg", "settings still unreadable; not saving over them");
            return false;
        }
        CfgSet ram = cfg_current();
        picco_settings_merge_bytes((unsigned char *)&ram.cfg,
                                   (const unsigned char *)&s_cfg_snap.cfg,
                                   (const unsigned char *)&stored.cfg,
                                   sizeof(ram.cfg));
        if (ram.autosync == s_cfg_snap.autosync) ram.autosync = stored.autosync;
        if (ram.sort == s_cfg_snap.sort) ram.sort = stored.sort;
        if (ram.landscape == s_cfg_snap.landscape) ram.landscape = stored.landscape;
        if (ram.night_on == s_cfg_snap.night_on) ram.night_on = stored.night_on;
        if (ram.diag_on == s_cfg_snap.diag_on) ram.diag_on = stored.diag_on;
        if (ram.night_start == s_cfg_snap.night_start) ram.night_start = stored.night_start;
        if (ram.night_end == s_cfg_snap.night_end) ram.night_end = stored.night_end;
        if (strcmp(ram.anim, s_cfg_snap.anim) == 0)
            strlcpy(ram.anim, stored.anim, sizeof(ram.anim));
        cfg_apply(ram);
        sanitize_cfg();
        s_cfg_no_save = false;
        s_last_page_valid = false;   /* stored font/size may be back */
        picco_reader_set_sort((picco_sort_t)s_sort);
        apply_cfg();
        night_apply();
        ESP_LOGI("picco.cfg", "settings read back; merged and saving again");
    }
    nvs_handle_t h;
    if (nvs_open("picco_cfg", NVS_READWRITE, &h) != ESP_OK) return false;
    /* Attempt every key and always commit what landed: the old
     * short-circuit left earlier sets uncommitted in the handle, to
     * be silently persisted by some later unrelated commit while
     * the toast said the save failed. */
    bool ok = nvs_set_blob(h, "cfg", &s_cfg, sizeof(s_cfg)) == ESP_OK;
    ok = (nvs_set_u8(h, "autosync", s_autosync) == ESP_OK) && ok;
    ok = (nvs_set_u8(h, "sort", s_sort) == ESP_OK) && ok;
    ok = (nvs_set_u8(h, "landscape", s_landscape_read ? 1 : 0) == ESP_OK) && ok;
    ok = (nvs_set_u8(h, "night_on", s_night_on ? 1 : 0) == ESP_OK) && ok;
    ok = (nvs_set_u8(h, "diag_on", s_diag_on ? 1 : 0) == ESP_OK) && ok;
    ok = (nvs_set_i16(h, "night_start", (int16_t)s_night_start) == ESP_OK) && ok;
    ok = (nvs_set_i16(h, "night_end", (int16_t)s_night_end) == ESP_OK) && ok;
    ok = (nvs_set_str(h, "anim_pack", s_anim_pack) == ESP_OK) && ok;
    ok = (nvs_commit(h) == ESP_OK) && ok;
    nvs_close(h);
    if (!ok) ESP_LOGW("picco.cfg", "settings save failed");
    return ok;
}
/* For settings changed outside the Settings page (reader menu,
 * auto-sync, books order): a failed save must not toast success. */
static bool save_cfg_toast(void)
{
    bool ok = save_cfg();
    if (!ok) toast("Couldn't save - try again");
    return ok;
}

/* Night schedule: inside quiet hours (and the clock is set) dash
 * goes moon, the light dims via apply_temp (Harry's saved level is
 * never overwritten), and quiet wakes skip sync/OTA unless charging. */
static bool night_active_now(void)
{
    if (!s_night_on) return false;
    time_t now = time(nullptr);
    if (now < 1700000000) return false;   /* clock unset: never guess */
    struct tm lt = {};
    localtime_r(&now, &lt);
    return picco_night_active(true, s_night_start, s_night_end,
                              lt.tm_hour * 60 + lt.tm_min);
}
static bool night_blocks_quiet(void)
{
    if (!night_active_now()) return false;
    muse_power_t pw = muse_state_power();
    return !pw.usb && !pw.charging;   /* charging: sync/OTA as usual */
}
/* Apply/restore the night dim. Called from the tick (cheap check)
 * and after settings changes. Only touches the light when the
 * state flips, and only if the slide switch has it on. */
/* Day key of the window we're in (its start date), -1 if the clock
 * is unset. Compared against the override stamp. */
static long night_window_day(void)
{
    time_t now = time(nullptr);
    if (now < 1700000000) return -1;
    struct tm lt = {};
    localtime_r(&now, &lt);
    return picco_settings_days_from_civil(lt.tm_year + 1900, lt.tm_mon + 1,
                                          lt.tm_mday) +
           picco_settings_night_window_day_offset(lt.tm_hour * 60 + lt.tm_min,
                                                  s_night_start, s_night_end);
}
static void night_apply(void)
{
    bool active = night_active_now();
    if (active && s_night_override &&
        s_night_override_day != night_window_day())
        s_night_override = false;   /* a previous night's override */
    uint8_t bri = 0, warm = 0;
    picco_frontlight_get(&bri, &warm);
    if (!active) {
        s_night_override = false;   /* tonight's manual level expires */
        if (!s_night_dimmed) return;
        if (bri > 0 && s_fl_level > 0)
            picco_frontlight_apply_temp(s_fl_level, warm);
        s_night_dimmed = false;
        return;
    }
    if (s_night_override || s_night_dimmed) return;
    s_night_dim_bri = (uint8_t)picco_night_brightness(bri);
    if (bri > 0) picco_frontlight_apply_temp(s_night_dim_bri, warm);
    s_night_dimmed = true;
}
/* A brightness Harry set by hand: persists as his level and, inside
 * night hours, overrides the dim until the window ends (the old
 * code let the tap jump to the saved level, then never re-dimmed,
 * with no sign why). A warmth-only change keeps the dim applied. */
static void frontlight_user_set(uint8_t bri, uint8_t warm, bool bri_explicit)
{
    if (s_night_dimmed && !bri_explicit) {
        uint8_t saved = 0, w0 = 0;
        picco_frontlight_get(&saved, &w0);
        picco_frontlight_set(saved, warm);   /* persist warmth + saved level */
        picco_frontlight_apply_temp(s_night_dim_bri, warm);
        return;
    }
    if (s_night_dimmed) {
        s_night_dimmed = false;
        s_night_override = true;
        s_night_override_day = night_window_day();
    }
    picco_frontlight_set(bri, warm);
    if (bri > 0) s_fl_level = bri;
}

/* Tap zones over a reading page: prev/next by halves (left third / right two
 * thirds, or top / bottom). A long tap jumps a chapter. */
static void add_reader_zones(Screen &screen, int top, int bottom)
{
    if (s_cfg.zones == 2) return;
    int h = bottom - top;
    if (s_cfg.zones == 0) {
        /* Big tap thirds (Harry): left prev, middle menu, right next. */
        screen.frame().hit(Rect{0, (int16_t)top, (int16_t)(g_w / 3), (int16_t)h}, ACT_PICCO_READ_PREV);
        screen.frame().hit(Rect{(int16_t)(g_w / 3), (int16_t)top, (int16_t)(g_w / 3), (int16_t)h},
                           (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 2));
        screen.frame().hit(Rect{(int16_t)(2 * g_w / 3), (int16_t)top, (int16_t)(g_w - 2 * g_w / 3), (int16_t)h}, ACT_PICCO_READ_NEXT);
    } else {
        screen.frame().hit(Rect{0, (int16_t)top, (int16_t)g_w, (int16_t)(h / 2)}, ACT_PICCO_READ_PREV);
        screen.frame().hit(Rect{0, (int16_t)(top + h / 2), (int16_t)g_w, (int16_t)(h - h / 2)}, ACT_PICCO_READ_NEXT);
    }
}

static void name_without_ext(const char *name, char *out, size_t cap)
{
    /* Strip only a known file extension: chapter folders are named
     * "Vol.01 Ch.0001" / "Ch.0041", and cutting at the last dot
     * blanked everything after it (Harry's Drive screenshot). */
    static const char *const exts[] = {
        ".epub", ".cbz", ".cbr", ".pdf", ".txt", ".md", ".zip",
        ".mobi", ".azw3", ".azw", ".fb2", ".json", ".jpg", ".jpeg",
        ".png", ".webp", ".gif", ".bmp", ".html", ".htm",
    };
    strlcpy(out, name, cap);
    size_t len = strlen(out);
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); ++i) {
        size_t el = strlen(exts[i]);
        if (len > el && strcasecmp(out + len - el, exts[i]) == 0) {
            out[len - el] = '\0';
            break;
        }
    }
    for (char *p = out; *p; ++p) if (*p == '_') *p = ' ';
}

static bool make_visible_thumbs(int budget)
{
    if (s_page != HUB_LIST || s_cur_lib == PICCO_LIB_NEWS || !picco_sd_mounted()) return false;
    bool made = false;
    for (int o = s_list_offset; o < s_list_offset + 9 && budget > 0; ++o) {
        int i = list_visible_idx(o);
        if (i < 0) break;
        if (s_thumb_state[i]) continue;
        const picco_item_t &it = s_items[i];
        bool manga_dir = it.is_dir && s_cur_lib == PICCO_LIB_MANGA;
        if (it.is_dir && !manga_dir) {
            s_thumb_state[i] = 2;
            continue;
        }
        uint8_t *b = (uint8_t *)heap_caps_malloc(THUMB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (b && guarded_cover(it.path, it.is_dir, b, THUMB_W, THUMB_H) == ESP_OK) {
            s_thumb[i] = b;
            s_thumb_state[i] = 1;
        } else {
            free(b);
            s_thumb_state[i] = 2;
        }
        budget--;
        made = true;
    }
    return made;
}

/* Deletes a folder and everything in it. */
static bool remove_tree(const char *path)
{
    DIR *d = opendir(path);
    if (!d) return remove(path) == 0;
    char *child = (char *)heap_caps_malloc(320, MALLOC_CAP_SPIRAM);
    if (!child) { closedir(d); return false; }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(child, 320, "%.200s/%.110s", path, e->d_name);
        struct stat st;
        if (stat(child, &st) == 0 && S_ISDIR(st.st_mode)) remove_tree(child);
        else remove(child);
    }
    closedir(d);
    free(child);
    return rmdir(path) == 0;
}

/* After a relist (delete/refresh) keep focus on a visible row and
 * offsets page-aligned for the current view: the old clamp used
 * 9-per-page over s_item_count, so a compact list landed mid-page
 * (Prev then jumped to a non-page) and a lane offset past the end
 * relied on render to fix it. */
static void list_clamp_after_relist(void)
{
    if (!list_item_visible(s_list_focus))
        s_list_focus = list_visible_idx(0);
    int per = list_per_page();
    int bound = lane_view() && !compact_view() ? lane_page_count()
                                               : list_page_bound();
    if (s_lane_offset < 0) s_lane_offset = 0;
    if (s_lane_offset >= bound)
        s_lane_offset = bound > 0 ? picco_lib_page_latest(bound, 9) : 0;
    if (s_list_offset < 0) s_list_offset = 0;
    if (s_list_offset >= bound)
        s_list_offset = bound > 0 ? picco_lib_page_latest(bound, per) : 0;
    else if (s_list_offset % per != 0)
        s_list_offset = (s_list_offset / per) * per;
}

static void delete_library_item(int idx)
{
    if (idx < 0 || idx >= s_item_count) return;
    picco_item_t it = s_items[idx];   /* a copy: the list is rebuilt below */
    /* The Continue card mustn't point at it (or into it). */
    size_t pl = strlen(it.path);
    if (s_doc_path[0] && strncmp(s_doc_path, it.path, pl) == 0 && (s_doc_path[pl] == '\0' || s_doc_path[pl] == '/'))
        forget_continue_doc();
    picco_fmt_forget(it.path);
    picco_reader_forget(it.path);
    bool ok = it.is_dir ? remove_tree(it.path) : remove(it.path) == 0;
    if (ok) picco_lib_note_deleted(it.path, it.is_dir);
    ESP_LOGI("picco.hub", "deleted %s: %s", it.path, ok ? "ok" : "failed");
    clear_thumbs();
    /* The merged list isn't a folder: rebuild it (a Search filter is
     * dropped, honestly retitled) instead of listing /sdcard itself. */
    if (s_cur_lib == PICCO_LIB_RECENT) build_recent_favorites();
    else {
        memset(s_item_fav, 0, sizeof(s_item_fav));
        s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
    manga_compute_read_states();
    }
    list_clamp_after_relist();
    refresh_counts(true);   /* deleted here: the index still counts it */
    save_ui_state();
    char msg[64];
    snprintf(msg, sizeof(msg), ok ? "Deleted %.40s" : "Couldn't delete %.34s", it.name);
    toast(msg);
}

static void on_trash_tile(const freeink::ui::ActionEvent &ev, void *)
{
    int row = (int)(ev.action - ACT_PICCO_DEL_BASE);
    if (s_page == HUB_MUSE_CHAT && s_news_lanes_view) {
        if (row >= 0 && row < 9 && s_news_lane_map[9 + row] >= 0) {
            s_news_lanes_view = false;
            news_set_page(s_news_lane_map[9 + row]);
        }
        request_draw();
        return;
    }
    if (s_page == HUB_LIST && lane_view()) {
        /* Right (Read) lane rows reuse these ids to open, not delete. */
        if (row >= 0 && row < 9 && s_lane_map[9 + row] >= 0)
            open_list_item(s_lane_map[9 + row]);
        return;
    }
    int idx = list_visible_idx(s_list_offset + row);
    if (idx < 0) return;
    if (s_del_job.active) { toast("Deleting... hang on"); return; }
    int64_t now = esp_timer_get_time();
    if (s_del_armed == idx && now < s_del_until_us) {
        s_del_armed = -1;
        delete_library_item(idx);
        return;
    }
    s_del_armed = idx;
    s_del_until_us = now + 4000000;
    char msg[64];
    snprintf(msg, sizeof(msg), "Tap again to delete");
    toast(msg);
}

/* Visible manga menu bar (Harry: "a menu like the news menu"):
 * sort order, jump to earliest/latest, search, read-lane toggle. */
static void draw_manga_menu(Screen &screen)
{
    const int y = 60, h = 44;
    draw_button(screen, Rect{8, (int16_t)y, 88, (int16_t)h},
                picco_reader_manga_latest() ? "New first" : "Old first",
                ACT_PICCO_MANGA_SORT, true);
    draw_button(screen, Rect{102, (int16_t)y, 60, (int16_t)h}, "First",
                ACT_PICCO_LIST_FIRST);
    draw_button(screen, Rect{168, (int16_t)y, 68, (int16_t)h}, "Latest",
                ACT_PICCO_LIST_LATEST);
    draw_button(screen, Rect{242, (int16_t)y, 68, (int16_t)h}, "Search",
                ACT_PICCO_OPDS_SEARCH);
    draw_button(screen, Rect{316, (int16_t)y, 76, (int16_t)h},
                s_manga_hide_read ? "Show read" : "Hide read",
                ACT_PICCO_MANGA_HIDE_READ);
    draw_button(screen, Rect{398, (int16_t)y, 74, (int16_t)h},
                s_manga_compact ? "Grid" : "List",
                ACT_PICCO_MANGA_COMPACT, s_manga_compact);
}

/* Books menu bar, same shape as manga's: order, search, read-lane
 * toggle, view cycle Split -> List -> Grid. Reuses the manga menu
 * action ids; handlers branch on the library. */
static void draw_books_menu(Screen &screen)
{
    const int y = 60, h = 44;
    draw_button(screen, Rect{8, (int16_t)y, 88, (int16_t)h},
                s_sort == PICCO_SORT_AZ ? "A to Z" : "Recent",
                ACT_PICCO_MANGA_SORT, true);
    draw_button(screen, Rect{102, (int16_t)y, 76, (int16_t)h}, "Search",
                ACT_PICCO_OPDS_SEARCH);
    draw_button(screen, Rect{184, (int16_t)y, 92, (int16_t)h},
                s_books_hide_read ? "Show read" : "Hide read",
                ACT_PICCO_MANGA_HIDE_READ);
    static const char *const NEXT_VIEW[3] = {"List", "Grid", "Split"};
    draw_button(screen, Rect{282, (int16_t)y, 84, (int16_t)h},
                NEXT_VIEW[s_books_view % 3],
                ACT_PICCO_MANGA_COMPACT, s_books_view != 0);
    draw_button(screen, Rect{372, (int16_t)y, 100, (int16_t)h}, "Refresh",
                ACT_PICCO_LIB_REFRESH);
}

/* Books/Manga footer. Manga gets First/Latest jumps flanking paging
 * (one tap to Ch.1 or the newest, however many chapters). */
static void draw_list_footer(Screen &screen, int offset, int count, int per)
{
    const int y = g_h - 60;
    if (s_cur_lib == PICCO_LIB_MANGA) {
        picco_sync_status_t sy = {};
        picco_sync_get_status(&sy);
        if (offset > 0) {
            draw_button(screen, Rect{12, (int16_t)y, 64, 48}, "First",
                        ACT_PICCO_LIST_FIRST);
            draw_button(screen, Rect{82, (int16_t)y, 64, 48}, "Prev",
                        ACT_PICCO_LIST_PREV);
        }
        draw_button(screen, Rect{152, (int16_t)y, 80, 48}, "Refresh",
                    ACT_PICCO_LIB_REFRESH);
        draw_button(screen, Rect{238, (int16_t)y, 88, 48},
                    sy.running ? "Stop" : "Download",
                    ACT_PICCO_SYNC_NOW, sy.running);
        if (offset + per < count) {
            draw_button(screen, Rect{332, (int16_t)y, 64, 48}, "Next",
                        ACT_PICCO_LIST_NEXT);
            draw_button(screen, Rect{402, (int16_t)y, 64, 48}, "Latest",
                        ACT_PICCO_LIST_LATEST);
        }
        return;
    }
    if (offset > 0)
        draw_button(screen, Rect{18, (int16_t)y, 104, 48}, "Prev",
                    ACT_PICCO_LIST_PREV);
    if (s_cur_lib == PICCO_LIB_BOOKS) {
        picco_sync_status_t sy = {};
        picco_sync_get_status(&sy);
        draw_button(screen, Rect{142, (int16_t)y, 88, 48}, "Refresh",
                    ACT_PICCO_LIB_REFRESH);
        draw_button(screen, Rect{250, (int16_t)y, 88, 48},
                    sy.running ? "Stop" : "Download",
                    ACT_PICCO_SYNC_NOW, sy.running);
    }
    if (offset + per < count)
        draw_button(screen, Rect{358, (int16_t)y, 104, 48}, "Next",
                    ACT_PICCO_LIST_NEXT);
}

static void manga_state_label(int idx, char *out, size_t cap)
{
    if (s_cur_lib == PICCO_LIB_BOOKS) {
        if (s_items[idx].is_dir) strlcpy(out, "Folder >", cap);
        else if (s_item_read[idx] == 2) strlcpy(out, "Read", cap);
        else if (s_item_read[idx] == 1 && s_item_page[idx] >= 0)
            snprintf(out, cap, "%d%% read", s_item_page[idx]);
        else if (s_item_read[idx] == 1) strlcpy(out, "Reading", cap);
        else strlcpy(out, "Unread", cap);
        return;
    }
    if (s_item_read[idx] == 2) {
        strlcpy(out, "Read", cap);
    } else if (s_item_read[idx] == 1) {
        if (s_item_pages[idx] > 0) {
            int pg = s_item_page[idx];
            if (pg > s_item_pages[idx]) pg = s_item_pages[idx];
            if (pg < 0) pg = 0;
            snprintf(out, cap, "p. %d/%d - %d%%", pg,
                     s_item_pages[idx],
                     pg * 100 / s_item_pages[idx]);
        }
        else
            snprintf(out, cap, "p. %d", s_item_page[idx]);
    } else {
        strlcpy(out, "Unread", cap);
    }
}

/* Chapter list, News-style split screen (Harry): Unread left, Read
 * right as the manual deletion queue (Delete-all-read under it,
 * never auto-delete). Earliest first in both lanes. Hide-read
 * collapses to one full-width unread lane. */
static void render_manga_lanes(Screen &screen, const char *title)
{
    draw_header(screen, title, true);
    if (s_cur_lib == PICCO_LIB_BOOKS) draw_books_menu(screen);
    else draw_manga_menu(screen);
    auto &t = screen.frame().target();
    int left_idx[PICCO_LIST_MAX], right_idx[PICCO_LIST_MAX];
    int nl = 0, nr = 0;
    for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; i++) {
        if (s_item_read[i] == 2) right_idx[nr++] = i;
        else left_idx[nl++] = i;
    }
    const int per = 9;
    int lane_count = lane_page_count();
    if (s_lane_offset > 0 && s_lane_offset >= lane_count)
        s_lane_offset = picco_lib_page_latest(lane_count, per);
    for (int i = 0; i < 18; i++) s_lane_map[i] = -1;
    const bool split = !(s_cur_lib == PICCO_LIB_BOOKS ? s_books_hide_read : s_manga_hide_read);
    const int lx = 12, lw = split ? 218 : g_w - 24;
    const int rx = 248, rw = 218;
    char hdr[40];
    snprintf(hdr, sizeof(hdr), "UNREAD (%d)", nl);
    draw_text(lx + 2, 112, FONT_M14, hdr, Color::DarkGray);
    if (split) {
        snprintf(hdr, sizeof(hdr), "READ (%d)", nr);
        draw_text(rx + 2, 112, FONT_M14, hdr, Color::DarkGray);
        t.fill(Rect{239, 108, 2, 570}, Paint::solid(Color::DarkGray));
    }
    const int top = 138, row_h = 56, gap = 4;
    auto draw_lane = [&](const int *idxs, int n, int x, int w, int base) {
        for (int r = 0; r < per; r++) {
            int at = s_lane_offset + r;
            if (at >= n) break;
            int idx = idxs[at];
            s_lane_map[base + r] = idx;
            Rect rr{(int16_t)x, (int16_t)(top + r * (row_h + gap)),
                    (int16_t)w, (int16_t)row_h};
            bool read = s_item_read[idx] == 2;
            if (read) t.fill(rr, Paint::solid(Color::LightGray), 10);
            else t.stroke(rr, Paint::solid(Color::Black), 2, 10);
            if (s_keys_used && idx == s_list_focus)
                t.stroke(Rect{(int16_t)(rr.x - 3), (int16_t)(rr.y - 3),
                              (int16_t)(rr.width + 6), (int16_t)(rr.height + 6)},
                         Paint::solid(Color::Black), 4, 12);
            char plain[64];
            name_without_ext(s_items[idx].name, plain, sizeof(plain));
            draw_wrapped(rr.x + 10, rr.y + 6, w - 20, FONT_M16, plain,
                         1, 0, false);
            char st[40];
            manga_state_label(idx, st, sizeof(st));
            draw_text(rr.x + 10, rr.y + 34, FONT_M14, st,
                      read ? Color::Black : Color::DarkGray);
            auto act = (freeink::ui::ActionId)(
                (base == 0 ? ACT_PICCO_ITEM_BASE : ACT_PICCO_DEL_BASE) + r);
            screen.frame().hit(rr, act);
        }
    };
    draw_lane(left_idx, nl, lx, lw, 0);
    if (split) {
        draw_lane(right_idx, nr, rx, rw, 9);
        bool armed = esp_timer_get_time() < s_del_read_armed_until_us;
        draw_button(screen, Rect{(int16_t)rx, 684, (int16_t)rw, 44},
                    armed ? "Tap again to delete" : "Delete all read",
                    ACT_PICCO_NEWS_CLEAR_READ, armed);
    }
    if (nl == 0 && nr == 0)
        draw_text_centered(g_w / 2, 300, FONT_M20, s_cur_lib == PICCO_LIB_BOOKS ? "No books here yet" : "No chapters here yet");
    else if (nl == 0)
        draw_text(lx + 2, top + 8, FONT_M16, "All caught up", Color::DarkGray);
    else if (split && nr == 0)
        draw_text(rx + 2, top + 8, FONT_M16, "Nothing read yet", Color::DarkGray);
    draw_list_footer(screen, s_lane_offset, lane_count, per);
}

/* Compact small-row list (Harry: "specific mangas and chapters on a
 * list format that is small"): 18 dense rows/page for shelf and
 * chapters alike, earliest-first, read state on the right. Rows reuse
 * the news-item ids as row numbers (on_news_item page-checks). */
static void render_manga_compact(Screen &screen, const char *title)
{
    char titled[48];
    snprintf(titled, sizeof(titled), "%s (%d)", title,
             list_visible_count());
    draw_header(screen, titled, true);
    if (s_cur_lib == PICCO_LIB_BOOKS) draw_books_menu(screen);
    else draw_manga_menu(screen);
    auto &t = screen.frame().target();
    const bool chapters = manga_lane_view();
    const bool books = s_cur_lib == PICCO_LIB_BOOKS;
    const int per = (chapters || books) ? 16 : 18;
    const int visible = list_visible_count();
    if (s_list_offset >= visible && visible > 0)
        s_list_offset = picco_lib_page_latest(visible, per);
    if (s_list_offset < 0) s_list_offset = 0;
    for (int r = 0; r < per; r++) {
        int idx = list_visible_idx(s_list_offset + r);
        if (idx < 0) break;
        Rect rr{12, (int16_t)(112 + r * 34), (int16_t)(g_w - 24), 32};
        bool read = (chapters || books) && s_item_read[idx] == 2;
        if (read) t.fill(rr, Paint::solid(Color::LightGray), 6);
        else t.stroke(rr, Paint::solid(Color::Black), 1, 6);
        if (s_keys_used && idx == s_list_focus)
            t.stroke(Rect{(int16_t)(rr.x - 3), (int16_t)(rr.y - 3),
                          (int16_t)(rr.width + 6), (int16_t)(rr.height + 6)},
                     Paint::solid(Color::Black), 3, 8);
        char plain[64];
        name_without_ext(s_items[idx].name, plain, sizeof(plain));
        draw_wrapped(rr.x + 10, rr.y + 7, g_w - 150, FONT_M16, plain, 1, 0, false);
        if (chapters || books) {
            char st[40];
            manga_state_label(idx, st, sizeof(st));
            draw_text(g_w - 130, rr.y + 8, FONT_M14, st, Color::DarkGray);
        } else if (s_cur_lib == PICCO_LIB_MANGA && s_series_pct[idx] >= 0) {
            char st[32];
            snprintf(st, sizeof(st), "%s%d%% read",
                     s_series_new[idx] ? "NEW - " : "", s_series_pct[idx]);
            draw_text(g_w - 150, rr.y + 8, FONT_M14, st, Color::DarkGray);
        } else if (s_items[idx].is_dir) {
            draw_text(g_w - 60, rr.y + 8, FONT_M14, ">", Color::DarkGray);
        }
        screen.frame().hit(rr, (freeink::ui::ActionId)(ACT_PICCO_NEWS_ITEM_BASE + r));
    }
    if (s_item_count == 0)
        draw_text_centered(g_w / 2, 300, FONT_M20, "Nothing here yet");
    else if (visible == 0)
        draw_text_centered(g_w / 2, 300, FONT_M20, "All read - Show read to see them");
    if ((chapters && !s_manga_hide_read) || (books && !s_books_hide_read)) {
        bool armed = esp_timer_get_time() < s_del_read_armed_until_us;
        draw_button(screen, Rect{248, 660, 218, 44},
                    armed ? "Tap again to delete" : "Delete all read",
                    ACT_PICCO_NEWS_CLEAR_READ, armed);
    }
    draw_list_footer(screen, s_list_offset, visible, per);
}

static void render_grid(Screen &screen, const char *title)
{
    if (compact_view()) {
        render_manga_compact(screen, title);
        return;
    }
    if (lane_view()) { render_manga_lanes(screen, title); return; }
    char titled[48];
    snprintf(titled, sizeof(titled), "%s (%d)", title,
             list_visible_count());
    draw_header(screen, titled, true);
    const bool manga = s_cur_lib == PICCO_LIB_MANGA;
    const bool books = s_cur_lib == PICCO_LIB_BOOKS;
    if (manga) draw_manga_menu(screen);
    if (books) draw_books_menu(screen);
    auto &t = screen.frame().target();
    if (s_keys_used && s_list_focus == -1) {
        Rect back_r{8, 6, 76, 44};
        t.fill(back_r, Paint::solid(Color::Black), 10);
        draw_text_centered(back_r.x + back_r.width / 2, back_r.y + 12, FONT_M16, LV_SYMBOL_LEFT " Back", Color::White);
    }
    /* Footer: Prev | Refresh | Download | Next on Books/Manga (Harry:
     * refresh + download buttons there); merged/search lists keep just
     * Prev/Next in the same slots. 20px gaps so draw_button's 10px hit
     * growth never overlaps a neighbour. */
    const int visible = list_visible_count();
    auto draw_grid_footer = [&]() {
        draw_list_footer(screen, s_list_offset, visible, 9);
    };
    if (s_item_count == 0) {
        if (s_cur_lib == PICCO_LIB_RECENT) {
            draw_text_centered(g_w / 2, 260, FONT_M20, "No favorites yet");
            draw_text_centered(g_w / 2, 300, FONT_M14,
                               "Finish a book or chapter, then tap * Add to favorites",
                               Color::DarkGray);
        } else {
            draw_text_centered(g_w / 2, 260, FONT_M20, "Nothing here yet");
            draw_text_centered(g_w / 2, 300, FONT_M14, "Sync Drive, use the Catalog, or copy files over USB", Color::DarkGray);
        }
        draw_grid_footer();   /* Download is exactly what an empty shelf needs */
        return;
    }
    if (visible == 0) {
        draw_text_centered(g_w / 2, 300, FONT_M20, "All read - Show read to see them");
        draw_grid_footer();
        return;
    }
    if (s_list_offset >= visible)
        s_list_offset = picco_lib_page_latest(visible, 9);
    if (s_list_offset < 0) s_list_offset = 0;
    const int cell_w = 146, gap_x = 9;
    const int top = (manga || books) ? 112 : 66;
    const int cell_h = (manga || books) ? 201 : 212;
    const int cover_h = (manga || books) ? 140 : THUMB_H;
    for (int i = 0; i < 9 && s_list_offset + i < visible; ++i) {
        const int idx = list_visible_idx(s_list_offset + i);
        if (idx < 0) break;
        const picco_item_t &it = s_items[idx];
        const int x = 14 + (i % 3) * (cell_w + gap_x);
        const int y = top + (i / 3) * (cell_h + 8);
        Rect cover{(int16_t)(x + (cell_w - THUMB_W) / 2), (int16_t)y, (int16_t)THUMB_W, (int16_t)cover_h};
        char plain[64], label[72];
        name_without_ext(it.name, plain, sizeof(plain));
        snprintf(label, sizeof(label), s_item_fav[idx] ? "* %.60s" : "%.63s", plain);   /* starred favorite */
        trim_utf8_tail(label);
        if ((manga || books) && s_item_read[idx] == 2)
            strlcat(label, " - Read", sizeof(label));
        else if (manga && s_item_read[idx] == 1) {
            char pg[40];
            snprintf(pg, sizeof(pg), " - p.%d", s_item_page[idx]);
            strlcat(label, pg, sizeof(label));
        } else if (books && s_item_read[idx] == 1 && s_item_page[idx] >= 0) {
            char pg[40];
            snprintf(pg, sizeof(pg), " - %d%%", s_item_page[idx]);
            strlcat(label, pg, sizeof(label));
        }
        if (s_thumb_state[idx] == 1 && s_thumb[idx]) {
            freeink::ui::BitmapRef bmp;
            bmp.data = s_thumb[idx];
            bmp.width = THUMB_W;
            bmp.height = THUMB_H;
            bmp.format = freeink::ui::BitmapFormat::BW1;
            bmp.progmem = false;
            t.bitmap(cover, bmp, freeink::ui::BitmapMode::Stretch);
            t.stroke(cover, Paint::solid(Color::Black), 1, 0);
        } else {
            /* No cover image: a typeset placeholder with the title. */
            t.stroke(cover, Paint::solid(Color::Black), 2, 6);
            const char *kind = it.is_dir ? "Folder" : (picco_fmt_is_pdf(it.path) ? "PDF" : (picco_fmt_is_epub(it.path) ? "EPUB" : (picco_fmt_is_cbz(it.path) ? "CBZ" : "Text")));
            draw_text_centered(cover.x + cover.width / 2, cover.y + 14, FONT_M14, kind, Color::DarkGray);
            draw_wrapped(cover.x + 8, cover.y + 50, THUMB_W - 16, FONT_M16, label, 5, 4, true);
        }
        /* Series progress bar + NEW badge (manga shelf cover grid). */
        if (manga && s_series_pct[idx] >= 0) {
            Rect bar{(int16_t)cover.x, (int16_t)(cover.y + cover_h - 10),
                     (int16_t)THUMB_W, 8};
            t.fill(bar, Paint::solid(Color::White));
            t.stroke(bar, Paint::solid(Color::Black), 1, 0);
            int fw = THUMB_W * s_series_pct[idx] / 100;
            if (fw > 0) t.fill(Rect{bar.x, bar.y, (int16_t)fw, 8},
                               Paint::solid(Color::Black));
            char pc[16];
            snprintf(pc, sizeof(pc), "%d%%", s_series_pct[idx]);
            draw_text(cover.x + THUMB_W - text_width(FONT_M14, pc) - 2,
                      cover.y + cover_h - 30, FONT_M14, pc);
        }
        if (manga && s_series_new[idx]) {
            Rect nb{(int16_t)(cover.x + THUMB_W - 52), (int16_t)(cover.y + 4), 48, 24};
            t.fill(nb, Paint::solid(Color::Black), 8);
            draw_text_centered(nb.x + 24, nb.y + 4, FONT_M14, "NEW", Color::White);
        }
        if (s_keys_used && idx == s_list_focus) {
            Rect fr{(int16_t)(cover.x - 5), (int16_t)(cover.y - 5), (int16_t)(THUMB_W + 10), (int16_t)(cover_h + 10)};
            t.stroke(fr, Paint::solid(Color::Black), 4, 8);
        }
        /* The title, and a trash can beside it (tap twice: once to arm, once to delete). */
        const int trash_w = 36;
        draw_wrapped(x, y + cover_h + 6, cell_w - trash_w - 4, FONT_M14, label, 2, 0, true);
        Rect tr{(int16_t)(x + cell_w - trash_w), (int16_t)(y + cover_h + 4), (int16_t)trash_w, 34};
        bool armed = s_del_armed == idx && esp_timer_get_time() < s_del_until_us;
        if (armed) t.fill(tr, Paint::solid(Color::Black), 6);
        else t.stroke(tr, Paint::solid(Color::Black), 2, 6);
        const Color tc = armed ? Color::White : Color::Black;
        int tcx = tr.x + trash_w / 2, ty = tr.y;
        t.fill(Rect{(int16_t)(tcx - 3), (int16_t)(ty + 5), 6, 2}, Paint::solid(tc));       /* handle */
        t.fill(Rect{(int16_t)(tcx - 9), (int16_t)(ty + 8), 18, 2}, Paint::solid(tc));      /* lid */
        t.stroke(Rect{(int16_t)(tcx - 7), (int16_t)(ty + 12), 14, 17}, Paint::solid(tc), 2, 2);   /* can */
        t.fill(Rect{(int16_t)(tcx - 1), (int16_t)(ty + 15), 2, 11}, Paint::solid(tc));
        screen.frame().hit(Rect{(int16_t)(x + cell_w - trash_w - 4), (int16_t)(y + cover_h), (int16_t)(trash_w + 4),
                                (int16_t)(cell_h - cover_h)},
                           (freeink::ui::ActionId)(ACT_PICCO_DEL_BASE + i));
        screen.frame().hit(Rect{(int16_t)x, (int16_t)y, (int16_t)cell_w, (int16_t)cover_h},
                           (freeink::ui::ActionId)(ACT_PICCO_ITEM_BASE + i));
        screen.frame().hit(Rect{(int16_t)x, (int16_t)(y + cover_h), (int16_t)(cell_w - trash_w - 4), (int16_t)(cell_h - cover_h)},
                           (freeink::ui::ActionId)(ACT_PICCO_ITEM_BASE + i));
    }
    draw_grid_footer();
}

static const char *const SET_LABELS[SET_ROWS] = {"Font", "Text size", "Line spacing", "Margins", "Dark reading",
                                                 "Horizontal reading", "Touch zones", "Full refresh", "Sleep screen",
                                                 "Library order", "Night schedule", "Night starts", "Night ends",
                                                 "Dash animation", "Diagnostics to dash", "Device settings"};

static const char *setting_value(int row)
{
    static const char *const FONTS[] = {"Sans", "Pixel"};
    static const char *const SIZES[] = {"Small", "Medium", "Large", "Extra large", "Huge", "Giant (large print)"};
    static const char *const ZONES[] = {"Left / right", "Top / bottom", "Off: buttons only"};
    static const char *const REFRESH[] = {"Every page", "Every 5 pages", "Every 10 pages", "Every 20 pages", "Never"};
    static const char *const SLEEP[] = {"Book cover", "Clock", "Keep the page", "Dash + cards (updates asleep)", "Photo frame (drawings)"};
    switch (row) {
    case SET_FONT: return FONTS[s_cfg.font > 1 ? 0 : s_cfg.font];
    case SET_SIZE: return s_cfg.font == 1 ? "Fixed (pixel font)" : SIZES[s_cfg.size > 5 ? 3 : s_cfg.size];
    case SET_LANDSCAPE: return s_landscape_read ? "On: hold sideways to read" : "Off: upright";
    case SET_SPACING: { static const char *const V[] = {"Tight", "Normal", "Relaxed"}; return V[s_cfg.spacing % 3]; }
    case SET_MARGINS: { static const char *const V[] = {"Narrow", "Normal", "Wide"}; return V[s_cfg.margins % 3]; }
    case SET_DARK: return s_cfg.dark ? "On: white text on black" : "Off";
    case SET_ZONES: return ZONES[s_cfg.zones % 3];
    case SET_REFRESH: return REFRESH[s_cfg.refresh % 5];
    case SET_SLEEP: return SLEEP[s_cfg.sleep > 4 ? 0 : s_cfg.sleep];
    case SET_ORDER: return s_sort == PICCO_SORT_AZ ? "A to Z (series in order)" : "Recent / newest first";
    case SET_NIGHT: {
        static char buf[64];
        if (!s_night_on) return "Off";
        if (s_night_start == s_night_end)
            return "On, but start = end: never dims";
        snprintf(buf, sizeof(buf), "On: dim + quiet %02d:%02d-%02d:%02d",
                 s_night_start / 60, s_night_start % 60,
                 s_night_end / 60, s_night_end % 60);
        return buf;
    }
    case SET_NIGHT_START: {
        static char buf[56];
        snprintf(buf, sizeof(buf), "%02d:%02d (tap +1h, hold -1h)%s", s_night_start / 60, s_night_start % 60,
                 s_night_on ? "" : " - schedule off");
        return buf;
    }
    case SET_NIGHT_END: {
        static char buf[56];
        snprintf(buf, sizeof(buf), "%02d:%02d (tap +1h, hold -1h)%s", s_night_end / 60, s_night_end % 60,
                 s_night_on ? "" : " - schedule off");
        return buf;
    }
    case SET_DIAG:
        return s_diag_on ? "On: crash log auto-sent to dash"
                         : "Off";
    case SET_ANIM: {
        static char buf[72];
        if (s_anim_pack[0] && s_anim_pack_count < 0)
            snprintf(buf, sizeof(buf), "SD pack: %.31s (card out)", s_anim_pack);
        else if (s_anim_pack[0]) {
            bool found = false;
            for (int i = 0; i < s_anim_pack_count; i++)
                if (strcmp(s_anim_packs[i], s_anim_pack) == 0) found = true;
            snprintf(buf, sizeof(buf), found ? "SD pack: %.31s"
                                             : "Pack missing: %.31s - tap",
                     s_anim_pack);
        }
        else if (s_anim_pack_count > 0)
            snprintf(buf, sizeof(buf), "Vector dash - %d pack(s) on card", s_anim_pack_count);
        else
            strlcpy(buf, "Vector dash - add /dash-anim/<pack>/NNN.png", sizeof(buf));
        return buf;
    }
    default: {
        static char buf[72];
        char ver[48];
        current_version_display(ver, sizeof(ver));
        struct statvfs vfs;
        if (statvfs("/sdcard", &vfs) == 0 && vfs.f_blocks) {
            double free_gb = (double)vfs.f_bfree * vfs.f_frsize / 1073741824.0;
            snprintf(buf, sizeof(buf), "%s - %.1f GB free on card", ver, free_gb);
        } else if (picco_sd_state_now() == PICCO_SD_UNMOUNTABLE) {
            snprintf(buf, sizeof(buf), "%.40s - microSD needs FAT32", ver);
        } else if (picco_sd_state_now() == PICCO_SD_USB_DRIVE) {
            snprintf(buf, sizeof(buf), "%.40s - microSD is a USB drive", ver);
        } else if (picco_sd_state_now() == PICCO_SD_MOUNTING) {
            snprintf(buf, sizeof(buf), "%.40s - microSD mounting...", ver);
        } else {
            snprintf(buf, sizeof(buf), "%.40s - no microSD card", ver);
        }
        return buf;
    }
    }
}

static void render_settings(Screen &screen)
{
    draw_header(screen, "Settings", true);
    auto &t = screen.frame().target();
    if (s_anim_pack_count < 0) anim_scan_packs();
    if (s_set_focus < 0 || s_set_focus >= SET_ROWS) s_set_focus = 0;
    /* Weekly settings up top, rest below, About last (Harry). */
    static const int ORDER[SET_ROWS] = {
        SET_SIZE, SET_NIGHT, SET_SLEEP, SET_FONT, SET_DARK,
        SET_LANDSCAPE, SET_SPACING, SET_MARGINS, SET_ORDER,
        SET_ZONES, SET_REFRESH, SET_NIGHT_START, SET_NIGHT_END,
        SET_ANIM, SET_DIAG, SET_DEVICE};
    for (int k = 0; k < SET_ROWS; ++k) {
        int i = ORDER[k];
        Rect r{14, (int16_t)(58 + k * 46), (int16_t)(g_w - 28), 43};   /* 16 rows fit 800 px */
        bool f = s_keys_used && s_set_focus == i;
        if (f) t.fill(r, Paint::solid(Color::Black), 12);
        else t.stroke(r, Paint::solid(Color::Black), 2, 12);
        char lab[64], val[80];
        ellipsize_to(lab, sizeof(lab), FONT_M16, SET_LABELS[i], r.width - 32);
        ellipsize_to(val, sizeof(val), FONT_M14, setting_value(i), r.width - 32);
        draw_text(r.x + 16, r.y + 4, FONT_M16, lab, f ? Color::White : Color::Black);
        draw_text(r.x + 16, r.y + 26, FONT_M14, val, f ? Color::White : Color::DarkGray);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_SET_BASE + i));
    }
}

static void activate_setting(int row, bool reverse)
{
    if (row < 0 || row >= SET_ROWS) return;
    sanitize_cfg();   /* corrupt RAM can't wedge a toggle (font 7 + size) */
    s_set_focus = row;
    bool own_toast = false;   /* row already said what happened */
    switch (row) {
    case SET_FONT: s_cfg.font = (uint8_t)((s_cfg.font + 1) % 2); s_last_page_valid = false; break;
    case SET_SIZE:
        if (s_cfg.font == 1) { toast("Pixel font is fixed size"); return; }
        s_cfg.size = (uint8_t)((s_cfg.size + (reverse ? 5 : 1)) % 6);
        s_last_page_valid = false;
        break;
    case SET_LANDSCAPE: s_landscape_read = !s_landscape_read; s_last_page_valid = false; break;
    case SET_SPACING: s_cfg.spacing = (uint8_t)((s_cfg.spacing + (reverse ? 2 : 1)) % 3); s_last_page_valid = false; break;
    case SET_MARGINS: s_cfg.margins = (uint8_t)((s_cfg.margins + (reverse ? 2 : 1)) % 3); s_last_page_valid = false; break;
    case SET_DARK: s_cfg.dark = (uint8_t)!s_cfg.dark; break;
    case SET_ZONES: s_cfg.zones = (uint8_t)((s_cfg.zones + (reverse ? 2 : 1)) % 3); s_last_page_valid = false; break;
    case SET_REFRESH: s_cfg.refresh = (uint8_t)((s_cfg.refresh + (reverse ? 4 : 1)) % 5); break;
    case SET_SLEEP: s_cfg.sleep = (uint8_t)((s_cfg.sleep + (reverse ? 4 : 1)) % 5); break;
    case SET_ORDER:
        s_sort = (uint8_t)((s_sort + (reverse ? PICCO_SORT_COUNT - 1 : 1)) % PICCO_SORT_COUNT);
        picco_reader_set_sort((picco_sort_t)s_sort);
        break;
    case SET_NIGHT: s_night_on = !s_night_on; break;
    case SET_DIAG: s_diag_on = !s_diag_on; break;
    case SET_NIGHT_START: s_night_start = (s_night_start + (reverse ? 1380 : 60)) % 1440; break;
    case SET_NIGHT_END: s_night_end = (s_night_end + (reverse ? 1380 : 60)) % 1440; break;
    case SET_ANIM: {
        if (!picco_sd_mounted()) {
            /* Card out is unknown, not "no packs": the old cycle
             * cleared the selected pack and saved the clearing. */
            toast("SD card is out - pack kept");
            return;
        }
        anim_scan_packs();
        int cur = -1;   /* -1 = vector dash */
        for (int i = 0; i < s_anim_pack_count; i++)
            if (strcmp(s_anim_packs[i], s_anim_pack) == 0) cur = i;
        if (s_anim_pack[0] && cur < 0) {
            s_anim_pack[0] = '\0';
            toast("That pack is gone - vector dash");
            own_toast = true;
            s_anim_loaded[0] = '\0';
            s_anim_bw1_frame = -1;
            s_anim_failed_frame = -1;
            break;
        }
        int next = reverse ? cur - 1 : cur + 1;
        if (next < -1) next = s_anim_pack_count - 1;
        if (next >= s_anim_pack_count || next < 0) {
            s_anim_pack[0] = '\0';
            toast(s_anim_pack_count ? "Vector dash" : "No packs: /dash-anim/<pack>/NNN.png");
        } else {
            strlcpy(s_anim_pack, s_anim_packs[next], sizeof(s_anim_pack));
            char msg[64];
            snprintf(msg, sizeof(msg), "Dash pack: %.31s", s_anim_pack);
            toast(msg);
        }
        own_toast = true;
        s_anim_loaded[0] = '\0';   /* force reload */
        s_anim_bw1_frame = -1;
        s_anim_failed_frame = -1;
        break;
    }
    case SET_DEVICE:
        if (s_open_settings_cb) s_open_settings_cb();
        else toast("Device settings unavailable");
        return;
    default: return;
    }
    bool saved = save_cfg();
    apply_cfg();
    night_apply();
    if (!saved) toast("Couldn't save - try again");
    else if (!own_toast && picco_settings_night_never(s_night_on, s_night_start, s_night_end) &&
             (row == SET_NIGHT || row == SET_NIGHT_START || row == SET_NIGHT_END))
        toast("Saved - but start = end, so it never dims");
    else if (!own_toast) toast("Saved");
}

static void on_setting(const freeink::ui::ActionEvent &ev, void *)
{
    /* Hold a row to cycle backwards (night times: -1 hour instead
     * of 23 taps forward). */
    activate_setting((int)(ev.action - ACT_PICCO_SET_BASE), ev.longPress);
}

/* ─── Lock cards: dash + clock + rotating cached cards ──────────────────
 * Harry: dash in the lockscreen, cards rotate every 15 s, scrollable,
 * useful offline, always updating while awake-idle. Offline-first by
 * construction: the list is built only from cached/local data (the
 * briefing cache, news filenames on the card, quote/fortune tables,
 * the computed moon, streak/continue, the newest cached xkcd title,
 * dash's note) — no network, no heavy jobs, bounded SD scans. Sources
 * without a cache yet (stocks/gas/sports/tides/transit/weather) get
 * no placeholder card; their fetchers come with the API slice. */

static picco_lock_card_t *lock_add(picco_lock_kind_t kind, const char *title)
{
    if (s_lock_count >= PICCO_LOCK_MAX_CARDS) return nullptr;
    picco_lock_card_t *c = &s_lock_cards[s_lock_count++];
    memset(c, 0, sizeof(*c));
    c->kind = kind;
    strlcpy(c->title, title, sizeof(c->title));
    return c;
}

/* One headline from the news folder, picked by day so it changes
 * daily (the random-news card). Two bounded passes, no allocation. */
static bool lock_news_headline(uint32_t day, char *out, size_t cap)
{
    int count = 0;
    DIR *d = opendir("/sdcard/news");
    if (!d) return false;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && count < 512) {
        size_t l = strlen(e->d_name);
        if (e->d_name[0] != '.' && l > 4 && strcasecmp(e->d_name + l - 4, ".txt") == 0) count++;
    }
    closedir(d);
    if (!count) return false;
    int target = (int)(day % (uint32_t)count), seen = 0;
    d = opendir("/sdcard/news");
    if (!d) return false;
    bool ok = false;
    /* From the day's pick onward, take the first name that actually
     * reads as a headline - a lone "a.txt" must not blank the card.
     * Wrap to the first usable name when the pick lands past the
     * last readable one, instead of dropping the card that day. */
    char first[192] = "";
    while ((e = readdir(d)) != NULL && !ok) {
        size_t l = strlen(e->d_name);
        if (e->d_name[0] == '.' || l <= 4 || strcasecmp(e->d_name + l - 4, ".txt") != 0) continue;
        int at = seen++;
        if (at < target && first[0]) continue;
        /* A folder named *.txt or an empty torn file is not a
         * headline: stat only the candidates we'd actually show. */
        char path[192];
        struct stat st;
        if (snprintf(path, sizeof(path), "/sdcard/news/%s", e->d_name) >=
                (int)sizeof(path) ||
            stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0)
            continue;
        if (at >= target) ok = picco_lock_news_name(e->d_name, out, cap);
        else picco_lock_news_name(e->d_name, first, sizeof(first));
    }
    closedir(d);
    if (!ok && first[0]) {
        strlcpy(out, first, cap);
        ok = true;
    }
    return ok;
}

/* Newest cached xkcd that can actually be shown: highest
 * <num>.json sidecar with a decodable image beside it (a .bad /
 * sidecar-only newest promoted a comic Comics can't display),
 * stepping down past torn sidecars. Title from safe_title: it
 * sits before the transcript in xkcd's JSON, while "title" sits
 * after it and fell outside the head read on long transcripts. */
static bool lock_comic_title(char *out, size_t cap, int *num_out)
{
    int limit = 1000001;
    for (int tries = 0; tries < 8; tries++) {
        DIR *d = opendir(PICCO_COMICS_DIR);
        if (!d) return false;
        int best = 0;
        struct dirent *e;
        int scanned = 0;
        while ((e = readdir(d)) != NULL && scanned < 4096) {
            scanned++;
            int num = 0;
            bool is_image = false;
            if (picco_comics_cache_name(e->d_name, &num, &is_image) &&
                !is_image && num < limit && num > best &&
                strstr(e->d_name, ".json"))
                best = num;
            else {
                /* Crash-parked sidecar "<num>.json.bak": still the
                 * newest comic, title readable from the .bak. */
                const char *nm = e->d_name;
                long v = 0;
                int nd = 0;
                while (nm[nd] >= '0' && nm[nd] <= '9' && nd < 7) {
                    v = v * 10 + (nm[nd] - '0');
                    nd++;
                }
                if (nd && v > 0 && v < limit && v > best &&
                    strcmp(nm + nd, ".json.bak") == 0)
                    best = (int)v;
            }
        }
        closedir(d);
        if (!best) return false;
        limit = best;
        bool have_img = false;
        static const char *const exts[3] = {"png", "jpg", "jpeg"};
        for (int i = 0; i < 3 && !have_img; i++) {
            char ipath[96];
            snprintf(ipath, sizeof(ipath), PICCO_COMICS_DIR "/%d.%s",
                     best, exts[i]);
            struct stat st;
            have_img = stat(ipath, &st) == 0 && S_ISREG(st.st_mode) &&
                       st.st_size > 0;
        }
        if (!have_img) continue;
        char path[96];
        snprintf(path, sizeof(path), PICCO_COMICS_DIR "/%d.json", best);
        FILE *f = fopen(path, "rb");
        if (!f) {
            snprintf(path, sizeof(path), PICCO_COMICS_DIR "/%d.json.bak",
                     best);
            f = fopen(path, "rb");
        }
        if (!f) continue;
        char head[1024];
        size_t got = fread(head, 1, sizeof(head) - 1, f);
        fclose(f);
        head[got] = '\0';
        if ((!picco_app_json_string(head, "safe_title", out, cap) ||
             !out[0]) &&
            (!picco_app_json_string(head, "title", out, cap) || !out[0]))
            continue;
        for (char *c = out; *c; c++)
            if ((unsigned char)*c < 0x20 || *c == 0x7f) *c = ' ';
        *num_out = best;
        return true;
    }
    return false;
}

static void build_lock_cards(void)
{
    s_lock_count = 0;
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    bool clock_set = lt.tm_year + 1900 >= 2025;
    uint32_t day = clock_set ? picco_lock_local_day((int64_t)now, lt.tm_hour,
                                                    lt.tm_min, lt.tm_sec) : 0;

    char body[192];
    if (picco_lock_headline(picco_briefing_text(), body, sizeof(body))) {
        picco_lock_card_t *c = lock_add(PICCO_LOCK_HEADLINE, "HEADLINE");
        if (c) {
            strlcpy(c->body, body, sizeof(c->body));
            strlcpy(c->sub, "From your briefing - Dash News has more", sizeof(c->sub));
        }
    } else if (picco_sd_mounted() && lock_news_headline(day, body, sizeof(body))) {
        picco_lock_card_t *c = lock_add(PICCO_LOCK_HEADLINE, "HEADLINE");
        if (c) {
            strlcpy(c->body, body, sizeof(c->body));
            strlcpy(c->sub, "From Today - News on the card", sizeof(c->sub));
        }
    }
    /* Cached API cards (weather/air/markets): only when a cache
     * exists, staleness in the sub line. Fetching happens elsewhere
     * (quiet sync / awake idle), never here. */
    if (picco_sd_mounted()) {
        /* max_age_s: date-bound cards drop when too old to be
         * today's - an old tide table, alert, or (after a week
         * asleep at <=50%) temperature reads as current at a
         * glance, age label or not. 0 = keep, labelled. */
        static const struct { picco_api_kind_t api; picco_lock_kind_t kind;
                              const char *title; int64_t max_age_s; } API_CARDS[] = {
            {PICCO_API_WEATHER, PICCO_LOCK_WEATHER, "VANCOUVER WEATHER", 48 * 3600},
            {PICCO_API_AIR, PICCO_LOCK_AIR, "AIR OVER VANCOUVER", 48 * 3600},
            {PICCO_API_MARKETS, PICCO_LOCK_MARKETS, "MARKETS", 0},
            {PICCO_API_ALERTS, PICCO_LOCK_ALERTS, "WEATHER ALERTS", 48 * 3600},
            {PICCO_API_TIDES, PICCO_LOCK_TIDES, "VANCOUVER TIDES", 36 * 3600},
            {PICCO_API_LEMMY, PICCO_LOCK_LEMMY, "ASKLEMMY", 0},
            {PICCO_API_WIKI, PICCO_LOCK_WIKI, "WIKIPEDIA", 0},
            {PICCO_API_NASA, PICCO_LOCK_NASA, "NASA TODAY", 0},
        };
        for (const auto &ac : API_CARDS) {
            char sub[80];
            int64_t epoch = 0;
            if (!picco_apicards_read(ac.api, body, sizeof(body), sub, sizeof(sub), &epoch))
                continue;
            if (!picco_lock_card_fresh(epoch, (int64_t)now, ac.max_age_s))
                continue;   /* incl. clock unset: old tides/alerts drop */
            /* Cache text is SD data: control bytes / split UTF-8 in
             * a torn cache drew tofu. Clean like dash's note; a
             * body that cleans to nothing is no card at all. */
            char clean_body[192], clean_sub[80];
            if (!picco_lock_clean_note(body, clean_body, sizeof(clean_body)))
                continue;
            if (!picco_lock_clean_note(sub, clean_sub, sizeof(clean_sub)))
                clean_sub[0] = '\0';
            picco_lock_card_t *c = lock_add(ac.kind, ac.title);
            if (!c) break;
            char age[24];
            picco_api_age_label(epoch, (int64_t)now, age, sizeof(age));
            strlcpy(c->body, clean_body, sizeof(c->body));
            if (clean_sub[0])
                snprintf(c->sub, sizeof(c->sub), "%.48s - %.20s", clean_sub, age);
            else
                strlcpy(c->sub, age, sizeof(c->sub));
            picco_lock_utf8_trim(c->sub);
        }
    }
    if (picco_lock_card_t *c = lock_add(PICCO_LOCK_QUOTE, "QUOTE OF THE DAY")) {
        strlcpy(c->body, picco_lock_quote(day), sizeof(c->body));
        snprintf(c->sub, sizeof(c->sub), "- %.60s", picco_lock_quote_author(day));
    }
    if (picco_lock_card_t *c = lock_add(PICCO_LOCK_FORTUNE, "DASH FORTUNE"))
        strlcpy(c->body, picco_lock_fortune(day), sizeof(c->body));
    if (clock_set) {
        int illum = 0;
        const char *name = "";
        picco_lock_moon((int64_t)now, &illum, &name);
        if (picco_lock_card_t *c = lock_add(PICCO_LOCK_MOON, "MOON OVER VANCOUVER")) {
            snprintf(c->body, sizeof(c->body), "%.40s, %d%% lit", name, illum);
            strlcpy(c->sub, "Computed on the Picco - no network needed", sizeof(c->sub));
        }
    }
    int streak = effective_streak();
    if (streak > 0 || s_doc_title[0]) {
        if (picco_lock_card_t *c = lock_add(PICCO_LOCK_STREAK, "YOUR READING")) {
            if (streak > 1)
                snprintf(c->body, sizeof(c->body), "%d-day reading streak. Dash is proud.", streak);
            else if (streak == 1)
                strlcpy(c->body, "Reading streak started today. One more page?", sizeof(c->body));
            else
                strlcpy(c->body, "Your place is saved, right where you left it.", sizeof(c->body));
            if (s_doc_title[0]) {
                char title[64];
                name_without_ext(s_doc_title, title, sizeof(title));
                snprintf(c->sub, sizeof(c->sub), "Continue: %.60s", title);
                picco_lock_utf8_trim(c->sub);
            }
        }
    }
    int comic_num = 0;
    if (picco_sd_mounted() && lock_comic_title(body, sizeof(body), &comic_num)) {
        if (picco_lock_card_t *c = lock_add(PICCO_LOCK_COMIC, "MINI COMIC")) {
            strlcpy(c->body, body, sizeof(c->body));
            picco_lock_utf8_trim(c->body);
            snprintf(c->sub, sizeof(c->sub), "xkcd #%d - tap Comics to read it", comic_num);
        }
    }
    if (picco_sd_mounted()) {
        /* Crash mid-swap parks the only note in .bak. */
        FILE *nf = fopen("/sdcard/.picco_state/note.txt", "rb");
        if (!nf) nf = fopen("/sdcard/.picco_state/note.txt.bak", "rb");
        if (nf) {
            char note[160];
            size_t got = fread(note, 1, sizeof(note) - 1, nf);
            fclose(nf);
            note[got] = '\0';
            char clean[160];
            if (picco_lock_clean_note(note, clean, sizeof(clean))) {
                if (picco_lock_card_t *c = lock_add(PICCO_LOCK_NOTE, "DASH SAYS")) {
                    strlcpy(c->body, clean, sizeof(c->body));
                    strlcpy(c->sub, "Left for you while you were away", sizeof(c->sub));
                }
            }
        }
    }
    if (s_lock_idx >= s_lock_count) s_lock_idx = 0;
    if (s_lock_idx < 0) s_lock_idx = 0;
    s_lock_built_us = esp_timer_get_time();
}

static void open_lock(void)
{
    build_lock_cards();
    s_lock_idx = 0;
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    s_lock_minute = lt.tm_year + 1900 >= 2025
                        ? lt.tm_hour * 60 + lt.tm_min : -1;
    s_lock_next_us = esp_timer_get_time() + 15000000LL;
    enter_page(HUB_LOCK);
}

/* ROW_BASE rows on the lock page: 0 = card (next), 1 = Prev, 2 = Next.
 * A manual cycle restarts the 15 s rotation clock. */
static void lock_action(int row)
{
    if (row == 3) {   /* lock-screen Continue: straight back to the book */
        if (s_doc_path[0] && !picco_sd_mounted()) {
            toast("Insert a microSD card to keep reading");
        } else if (s_doc_path[0]) {
            char path[192];
            strlcpy(path, s_doc_path, sizeof(path));
            struct stat st;
            if (stat(path, &st) != 0)
                /* Swapped card: keep the doc, the other card may
                 * hold it (same wording as Home Continue). */
                toast("That book isn't on this card");
            else if (!open_document(path, s_doc_manga, -1, true))
                toast("Couldn't reopen that book");
        } else toast("Nothing to continue yet");
        return;
    }
    if (s_lock_count <= 0) build_lock_cards();
    int dir = row == 1 ? -1 : 1;
    s_lock_idx = picco_lock_next(s_lock_idx, s_lock_count, dir);
    pet_frame_advance();   /* dash reacts: form/blink advance with the card */
    s_lock_next_us = esp_timer_get_time() + 15000000LL;
    request_draw();
}

/* Awake-idle rotation + clock minute. Partial-refresh friendly: one
 * redraw per card change or minute change, never per tick. Battery:
 * the page does no network/heavy work, and the normal idle auto-sleep
 * still takes the device down (begin_sleep via muse_state_asleep). */
static bool lock_tick(void)
{
    int64_t now_us = esp_timer_get_time();
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    int minute = lt.tm_year + 1900 >= 2025 ? lt.tm_hour * 60 + lt.tm_min : -1;
    bool redraw = false;
    if (picco_lock_rebuild_due(s_lock_built_us, now_us, minute,
                               s_lock_minute)) {
        s_lock_minute = minute;
        /* Once a minute, pick up what changed under the page (a
         * synced briefing, a new note, midnight's quote) - the
         * list used to freeze at open for as long as it stayed up,
         * forever when the clock was unset. Keep showing the
         * same kind of card across the rebuild. */
        picco_lock_kind_t kind = s_lock_count > 0 &&
            s_lock_idx >= 0 && s_lock_idx < s_lock_count
            ? s_lock_cards[s_lock_idx].kind : PICCO_LOCK_QUOTE;
        build_lock_cards();
        for (int i = 0; i < s_lock_count; i++)
            if (s_lock_cards[i].kind == kind) { s_lock_idx = i; break; }
        redraw = true;
    }
    if (now_us >= s_lock_next_us) {
        s_lock_idx = picco_lock_next(s_lock_idx, s_lock_count, 1);
        pet_frame_advance();
        s_lock_next_us = now_us + 15000000LL;
        redraw = true;   /* rotation must not suppress the rebuild */
    }
    return redraw;
}

/* Entering the sleep screen (or a quiet timer wake): start from the
 * time-slot card and arm the 15 s awake rotation from there. */
static void lock_sleep_arm(void)
{
    build_lock_cards();
    time_t now = time(nullptr);
    s_lock_idx = now > 1700000000
                     ? picco_lock_slot_index((int64_t)now, 900, s_lock_count) : 0;
    s_lock_next_us = esp_timer_get_time() + 15000000LL;
}

/* One card in a rounded box; shared by the lock page and the Dash
 * sleep screen. Geometry is the caller's; text stays inside. */
static void draw_lock_card(Screen &screen, Rect r, const picco_lock_card_t *c, bool tappable)
{
    auto &t = screen.frame().target();
    t.stroke(r, Paint::solid(Color::Black), 3, 18);
    char title_fit[48];
    ellipsize_to(title_fit, sizeof(title_fit), FONT_M14, c->title, r.width - 48);
    draw_text_centered(r.x + r.width / 2, r.y + 22, FONT_M14, title_fit, Color::DarkGray);
    /* Body lines that fit above the sub line: the sleep card is
     * shorter, and 5 lines there drew over the sub text. */
    int body_lines = (r.height - 58 - 64) / (line_height(FONT_M20) + 8);
    if (body_lines > 5) body_lines = 5;
    if (body_lines < 1) body_lines = 1;
    draw_wrapped(r.x + 24, r.y + 64, r.width - 48, FONT_M20, c->body,
                 body_lines, 8, true);
    if (c->sub[0])
        draw_wrapped(r.x + 24, r.y + r.height - 58, r.width - 48, FONT_M14, c->sub, 2, 4, true,
                     Color::DarkGray);
    if (tappable)
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0));
}

/* Lock/sleep clock with the header's stale marker: "~HH:MM"
 * when NTP is stale, so an RTC-only time never reads as exact. */
static void lock_clock_str(char *out, size_t cap, const struct tm &lt,
                           time_t now)
{
    bool stale = picco_clock_stale((int64_t)now, picco_ntp_last_sync());
    snprintf(out, cap, "%s%02d:%02d", stale ? "~" : "",
             lt.tm_hour, lt.tm_min);
}

static void render_lock(Screen &screen)
{
    auto &t = screen.frame().target();
    draw_header(screen, "Lock cards", true);
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    bool clock_set = lt.tm_year + 1900 >= 2025;
    if (clock_set) {
        char clk[16], date[48];
        lock_clock_str(clk, sizeof(clk), lt, now);
        strftime(date, sizeof(date), "%A, %B %d", &lt);
        draw_text_centered(g_w / 2, 72, FONT_M28, clk);
        draw_text_centered(g_w / 2, 116, FONT_M16, date, Color::DarkGray);
    } else {
        draw_text_centered(g_w / 2, 84, FONT_M20, "Dash is keeping watch");
    }
    /* Dash large, transforming with the card (form cycles on rotation). */
    draw_dash_hero(screen, (g_w - 156) / 2, 148, 13, pet_mood());
    if (s_lock_count <= 0) build_lock_cards();
    if (s_lock_count > 0) {
        if (s_lock_idx < 0 || s_lock_idx >= s_lock_count) s_lock_idx = 0;
        draw_lock_card(screen, Rect{24, 336, (int16_t)(g_w - 48), 300},
                       &s_lock_cards[s_lock_idx], true);
        /* Dots: where you are in the rotation. */
        int step = s_lock_count > 12 ? 14 : 18;   /* 18 cards must fit */
        int dots_w = s_lock_count * step - (step - 12);
        for (int i = 0; i < s_lock_count; ++i) {
            Rect dot{(int16_t)((g_w - dots_w) / 2 + i * step), 652, 12, 12};
            if (i == s_lock_idx) t.fill(dot, Paint::solid(Color::Black), 6);
            else t.stroke(dot, Paint::solid(Color::Black), 2, 6);
        }
    }
    draw_button(screen, Rect{24, 680, 140, 52}, "< Prev",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1));
    draw_button(screen, Rect{(int16_t)(g_w - 164), 680, 140, 52}, "Next >",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 2));
    if (s_doc_path[0]) {
        char cont[96], nm[64], fit[96];
        name_without_ext(s_doc_title, nm, sizeof(nm));
        snprintf(cont, sizeof(cont), "Continue: %s", nm);
        ellipsize_to(fit, sizeof(fit), FONT_M16, cont, g_w - 80);
        strlcpy(cont, fit, sizeof(cont));
        draw_button(screen, Rect{24, 740, (int16_t)(g_w - 48), 48}, cont,
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 3), true);
    } else {
    draw_text_centered(g_w / 2, 748, FONT_M14, "Swipe or tap the card - rotates every 15s",
                       Color::DarkGray);
    }
}


/* ─── BT Remote, BLE HID keyboard / media remote ────────────────────
 * Harry: "Do it" (Bluetooth remote, no ring). The HID service rides
 * the shared NimBLE host beside phone setup, hidden until this page
 * turns it on; then the Picco advertises as "Picco Remote" (HID
 * UUID + appearance) and pairs with the passkey shown here (the
 * host's display-passkey bond; bonds persist in NVS). Turning it
 * on is heavy-gated (the BLE stack is ~37 KB of internal RAM, the
 * same pool TLS fights over) and leaving/sleeping turns it off.
 * Rows: 0..8 keys (view-dependent), 10 on/off, 11 Media/Keys. */

static const picco_bt_key_t BT_MEDIA_KEYS[9] = {
    PICCO_BT_KEY_PLAY_PAUSE, PICCO_BT_KEY_PREV_TRACK,
    PICCO_BT_KEY_NEXT_TRACK, PICCO_BT_KEY_VOL_DOWN,
    PICCO_BT_KEY_VOL_UP, PICCO_BT_KEY_MUTE, PICCO_BT_KEY_CAMERA,
    PICCO_BT_KEY_HOME, PICCO_BT_KEY_BACK,
};
static const picco_bt_key_t BT_KEYS_KEYS[9] = {
    PICCO_BT_KEY_PAGE_UP, PICCO_BT_KEY_PAGE_DOWN, PICCO_BT_KEY_UP,
    PICCO_BT_KEY_DOWN, PICCO_BT_KEY_LEFT, PICCO_BT_KEY_RIGHT,
    PICCO_BT_KEY_ENTER, PICCO_BT_KEY_SPACE, PICCO_BT_KEY_TAB,
};

static int btremote_status_code(void)
{
    muse_ble_status_t st = {};
    muse_ble_status(&st);
    if (!muse_ble_remote_on()) return 0;
    if (st.passkey) return 1000000 + (int)(st.passkey % 900000);
    if (picco_btremote_ready()) return 3;
    if (picco_btremote_connected()) return 2;
    return 1;   /* advertising / starting */
}

static void btremote_action(int row)
{
    if (s_page != HUB_BTREMOTE) return;
    if (row == 10) {                       /* on/off */
        if (muse_ble_remote_on()) {
            muse_ble_remote_set(false);
            toast("BT Remote off");
        } else if (heavy_gate("BT Remote")) {
            muse_ble_remote_set(true);
            toast("Pair with Picco Remote");
        }
        request_draw();
        return;
    }
    if (row == 11) {                       /* Media <-> Keys */
        s_bt_view = s_bt_view ? 0 : 1;
        request_draw();
        return;
    }
    if (row < 0 || row > 8) return;
    picco_bt_key_t key = s_bt_view ? BT_KEYS_KEYS[row]
                                   : BT_MEDIA_KEYS[row];
    if (!muse_ble_remote_on()) {
        toast("Turn BT Remote on first");
    } else if (!picco_btremote_send(key)) {
        toast(picco_btremote_connected()
                  ? "Pairing... enter the code on the host"
                  : "Not connected: pair Picco Remote");
    }
    request_draw();
}

/* Redraw when pairing/connection state changes (1 s poll). */
static bool btremote_tick(void)
{
    int64_t now = esp_timer_get_time();
    if (now < s_bt_poll_us) return false;
    s_bt_poll_us = now + 1000000;
    int code = btremote_status_code();
    if (code == s_bt_status_seen) return false;
    s_bt_status_seen = code;
    return true;
}

static void render_btremote(Screen &screen)
{
    auto &t = screen.frame().target();
    draw_header(screen, "BT Remote", true);
    muse_ble_status_t st = {};
    muse_ble_status(&st);
    bool on = muse_ble_remote_on();

    Rect card{14, 64, (int16_t)(g_w - 28), 104};
    t.stroke(card, Paint::solid(Color::Black), 3, 16);
    const char *state = !on ? "Off"
                        : st.passkey ? "Pairing code"
                        : picco_btremote_ready() ? "Connected"
                        : picco_btremote_connected() ? "Connected, pairing"
                                                     : "Advertising";
    draw_text(card.x + 16, card.y + 10, FONT_M20, state);
    char line[96];
    if (!on)
        strlcpy(line, "Tap Turn on, then pair Picco Remote",
                sizeof(line));
    else if (st.passkey)
        snprintf(line, sizeof(line), "Enter %06u on the host",
                 (unsigned)st.passkey);
    else if (picco_btremote_ready())
        strlcpy(line, "Taps land on the host now", sizeof(line));
    else
        strlcpy(line, "On the host: Bluetooth > Picco Remote",
                sizeof(line));
    draw_text(card.x + 16, card.y + 42, FONT_M16, line,
              Color::DarkGray);
    draw_text(card.x + 16, card.y + 68, FONT_M14,
              "Phone, TV or laptop. Bonds are remembered.",
              Color::DarkGray);

    draw_button(screen, Rect{14, 180, 220, 56},
                on ? "Turn off" : "Turn on",
                (freeink::ui::ActionId)(ACT_PICCO_APP_GRID_BASE + 0), on);
    draw_button(screen, Rect{(int16_t)(g_w - 234), 180, 220, 56},
                s_bt_view ? "< Media" : "Keys >",
                (freeink::ui::ActionId)(ACT_PICCO_APP_GRID_BASE + 1));

    /* Big tap targets: 2 columns, Play/Pause (or Page Up) wide. */
    const picco_bt_key_t *keys = s_bt_view ? BT_KEYS_KEYS
                                           : BT_MEDIA_KEYS;
    draw_button(screen, Rect{14, 252, (int16_t)(g_w - 28), 84},
                picco_bt_key_label(keys[0]),
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0), true);
    for (int i = 1; i < 9; i++) {
        int col = (i - 1) % 2, row = (i - 1) / 2;
        Rect r{(int16_t)(14 + col * ((g_w - 28 + 12) / 2)),
               (int16_t)(348 + row * 104),
               (int16_t)((g_w - 28 - 12) / 2), 92};
        draw_button(screen, r, picco_bt_key_label(keys[i]),
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
    }
}

/* ─── Stocks, the paper-trading game ───────────────────────────────────
 * Harry: "Imagine you had a stock buy sell button based on real
 * life pricing / Lets make it a game tho / Read real stocks /
 * Buy sell hold starter cash" ($5,000). Paper only. Logic in
 * picco_stocks.c; this page owns views, NVS and the price cache.
 * No verified keyless quote source exists (Stooq keyed, Yahoo
 * unofficial), so prices are the labelled starter snapshot until
 * /sdcard/.picco_state/stocks.txt supplies real quotes
 * ("SYMBOL,price,epoch" lines, a future Apps Script fetcher).
 * The file is re-read on entry, on the Prices button, and when
 * its mtime changes (checked once a minute while the page is up).
 * No network here at all, so no heavy-gate dance. ROW_BASE rows:
 *   watchlist: 0..7 stocks, 8 Reset, 9 Prices (re-read cache)
 *   trade:     0..3 qty 1/5/10/Max, 4 Buy, 5 Sell, 6 Hold,
 *              7 All stocks
 *   reset?:    0 confirm, 1 cancel                              */

static const char *STK_CACHE_PATH = "/sdcard/.picco_state/stocks.txt";

/* Cache file to read: main, else the .bak a crash mid-swap
 * parked (rename_over) — without it one crash lost live prices
 * until the next fetch, unlike every other cache here. */
static bool stocks_cache_stat(char *path, size_t cap, struct stat *st)
{
    if (!picco_sd_mounted()) return false;
    if (stat(STK_CACHE_PATH, st) == 0 && S_ISREG(st->st_mode)) {
        strlcpy(path, STK_CACHE_PATH, cap);
        return true;
    }
    if (snprintf(path, cap, "%s.bak", STK_CACHE_PATH) >= (int)cap)
        return false;
    return stat(path, st) == 0 && S_ISREG(st->st_mode);
}

static void stocks_load_prices(void)
{
    picco_stocks_snapshot(&s_stk_prices);
    s_stk_cache_mtime = -1;
    s_stk_cache_size = -1;
    s_stk_cache_exists = false;
    s_stk_cache_read = false;
    char path[64];
    struct stat st;
    if (!stocks_cache_stat(path, sizeof(path), &st)) return;
    s_stk_cache_exists = true;
    FILE *f = fopen(path, "rb");
    if (!f) return;   /* mtime unrecorded: the tick retries */
    char buf[2048];
    size_t got = fread(buf, 1, sizeof(buf) - 1, f);
    bool read_ok = !ferror(f);
    /* More data than the buffer (oversize, or the file grew
     * between stat and read): the tail line is clipped. */
    bool clipped = read_ok && got == sizeof(buf) - 1 &&
                   fgetc(f) != EOF;
    fclose(f);
    if (!read_ok || (got == 0 && st.st_size > 0)) return;
    s_stk_cache_read = true;
    /* Recorded only after a good read: recording first meant one
     * failed open (SD hiccup) pinned starter prices until the
     * file's mtime happened to change. */
    s_stk_cache_mtime = (int64_t)st.st_mtime;
    s_stk_cache_size = (int64_t)st.st_size;
    if (clipped) {
        /* Drop the clipped tail line whole rather than parse
         * half a quote (a cut epoch still looks plausible). */
        while (got > 0 && buf[got - 1] != '\n') got--;
    }
    buf[got] = '\0';
    picco_stocks_apply_cache(&s_stk_prices, buf,
                             (int64_t)time(nullptr));
}

static bool stocks_save(void)
{
    if (!s_stk_started) return false;
    /* Load hiccup: the RAM game is a stand-in, and Back/Home/
     * sleep call this unconditionally — saving would wipe the
     * stored portfolio the load was protecting. An explicit
     * Reset clears the flag. */
    if (s_stk_no_save) return false;
    if (!s_stk_dirty) return true;   /* no NVS commit per exit */
    nvs_handle_t h;
    esp_err_t e = nvs_open("picco_cfg", NVS_READWRITE, &h);
    if (e == ESP_OK) {
        e = nvs_set_blob(h, "stk_game", &s_stk, sizeof(s_stk));
        if (e == ESP_OK) e = nvs_commit(h);
        nvs_close(h);
    }
    if (e != ESP_OK)
        ESP_LOGW("picco.ui", "stocks save failed: %s", esp_err_to_name(e));
    else
        s_stk_dirty = false;
    return e == ESP_OK;
}

static void stocks_load_game(void)
{
    bool ok = false;
    bool clobber_ok = true;   /* missing/corrupt blob: safe to replace */
    nvs_handle_t h;
    esp_err_t e = nvs_open("picco_cfg", NVS_READONLY, &h);
    if (e == ESP_OK) {
        size_t len = sizeof(s_stk);
        e = nvs_get_blob(h, "stk_game", &s_stk, &len);
        ok = e == ESP_OK && len == sizeof(s_stk) &&
             picco_stocks_validate(&s_stk);
        /* A read error that is not "no game yet" may be transient:
         * play a fresh game in RAM, but do not overwrite what
         * might be Harry's real portfolio on a hiccup. A blob
         * that read fine but fails validate is corrupt; replacing
         * it is the recovery. */
        if (!ok && e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND)
            clobber_ok = false;
        nvs_close(h);
    } else if (e != ESP_ERR_NVS_NOT_FOUND) {
        clobber_ok = false;
    }
    if (!ok) {
        time_t now = time(nullptr);
        picco_stocks_reset(&s_stk, &s_stk_prices,
                           now > 1700000000 ? (int64_t)now : 0);
        if (!clobber_ok)
            ESP_LOGW("picco.ui", "stocks load error %s: not saving "
                     "over the stored game", esp_err_to_name(e));
    }
    s_stk_started = true;
    s_stk_no_save = !ok && !clobber_ok;
    s_stk_dirty = !ok && clobber_ok;
    if (s_stk_dirty) stocks_save();
}

static void open_stocks(void)
{
    stocks_load_prices();
    if (!s_stk_started) stocks_load_game();
    s_stk_view = 0;
    if (s_stk_sel < 0 || s_stk_sel >= PICCO_STOCK_COUNT) s_stk_sel = 0;
    if (s_stk_qty_idx < 0 || s_stk_qty_idx > 3) s_stk_qty_idx = 0;
    s_stk_blink_next_us = esp_timer_get_time() + 2800000;
    s_stk_cache_check_us = esp_timer_get_time() + 60000000LL;
    enter_page(HUB_STOCKS);
}

/* Shares the qty selector means right now (Max differs by side). */
static int stocks_qty(bool buying)
{
    static const int QTYS[3] = {1, 5, 10};
    if (s_stk_qty_idx >= 0 && s_stk_qty_idx < 3) return QTYS[s_stk_qty_idx];
    return buying ? picco_stocks_max_buy(&s_stk, &s_stk_prices, s_stk_sel)
                  : (int)s_stk.shares[s_stk_sel];
}

static void stocks_trade(bool buying)
{
    int qty = stocks_qty(buying);
    const char *sym = picco_stocks_symbol(s_stk_sel);
    char msg[64], money[24];
    if (qty <= 0) {
        snprintf(msg, sizeof(msg), buying
                     ? "No cash for even 1 %s" : "You hold no %s", sym);
        toast(msg);
        return;
    }
    int rc = buying ? picco_stocks_buy(&s_stk, &s_stk_prices, s_stk_sel, qty)
                    : picco_stocks_sell(&s_stk, &s_stk_prices, s_stk_sel, qty);
    if (rc == PICCO_STOCKS_OK) {
        s_stk_dirty = true;
        picco_stocks_format_cents(
            (int64_t)s_stk_prices.price_cents[s_stk_sel] * qty,
            money, sizeof(money));
        snprintf(msg, sizeof(msg), "%s %d %s for %s%s",
                 buying ? "Bought" : "Sold", qty, sym, money,
                 stocks_save() ? "" : " - SAVE FAILED");
    } else if (rc == PICCO_STOCKS_NO_CASH) {
        snprintf(msg, sizeof(msg), "Not enough cash for %d %s", qty, sym);
    } else if (rc == PICCO_STOCKS_NO_SHARES) {
        snprintf(msg, sizeof(msg), "You only hold %d %s",
                 (int)s_stk.shares[s_stk_sel], sym);
    } else {
        strlcpy(msg, "That trade doesn't work", sizeof(msg));
    }
    toast(msg);
}

static void stocks_action(int row)
{
    if (s_page != HUB_STOCKS || !s_stk_started) return;
    if (s_stk_view == 2) {                    /* reset confirm */
        if (row == 0) {
            time_t now = time(nullptr);
            picco_stocks_reset(&s_stk, &s_stk_prices,
                               now > 1700000000 ? (int64_t)now : 0);
            s_stk_no_save = false;   /* explicit wipe: saving ok */
            s_stk_dirty = true;
            bool saved = stocks_save();
            s_stk_view = 0;
            toast(saved ? "New game: $5,000 paper cash"
                        : "New game - SAVE FAILED");
        } else if (row == 1) {
            s_stk_view = 0;
        }
        request_draw();
        return;
    }
    if (s_stk_view == 1) {                    /* trade */
        if (row >= 0 && row <= 3) s_stk_qty_idx = row;
        else if (row == 4) stocks_trade(true);
        else if (row == 5) stocks_trade(false);
        else if (row == 6) {
            picco_stocks_hold(&s_stk);
            s_stk_dirty = true;
            char msg[80];
            snprintf(msg, sizeof(msg), "Holding %s. Dash approves patience%s",
                     picco_stocks_symbol(s_stk_sel),
                     stocks_save() ? "" : " - SAVE FAILED");
            toast(msg);
        } else if (row == 7) s_stk_view = 0;
        request_draw();
        return;
    }
    /* Watchlist. */
    if (row >= 0 && row < PICCO_STOCK_COUNT) {
        s_stk_sel = row;
        s_stk_view = 1;
    } else if (row == 8) {
        s_stk_view = 2;
    } else if (row == 9) {
        stocks_load_prices();
        char msg[80];
        if (s_stk_prices.source == PICCO_STOCKS_SRC_CACHE)
            snprintf(msg, sizeof(msg), "Prices re-read: %d/%d live",
                     s_stk_prices.applied, PICCO_STOCK_COUNT);
        else if (s_stk_cache_read)
            strlcpy(msg, "Price file has no usable quotes: starter",
                    sizeof(msg));
        else if (s_stk_cache_exists)
            strlcpy(msg, "Price file unreadable: starter prices",
                    sizeof(msg));
        else
            strlcpy(msg, "No price cache yet: starter prices",
                    sizeof(msg));
        toast(msg);
    }
    request_draw();
}

/* Dash blink + a once-a-minute cache-mtime check. No network. */
static bool stocks_tick(void)
{
    if (!s_stk_started) return false;
    int64_t now = esp_timer_get_time();
    if (now >= s_stk_cache_check_us) {
        s_stk_cache_check_us = now + 60000000LL;
        struct stat st;
        char path[64];
        bool have = stocks_cache_stat(path, sizeof(path), &st);
        int64_t mtime = have ? (int64_t)st.st_mtime : -1;
        int64_t size = have ? (int64_t)st.st_size : -1;
        if (mtime != s_stk_cache_mtime || size != s_stk_cache_size) {
            stocks_load_prices();
            return true;
        }
    }
    if (now > s_stk_blink_next_us) {
        s_stk_blink_next_us = now + 2800000;
        pet_frame_advance();
        return true;
    }
    return false;
}

static void stocks_source_label(char *out, size_t cap)
{
    if (s_stk_prices.source == PICCO_STOCKS_SRC_CACHE) {
        char age[24];
        picco_api_age_label(s_stk_prices.epoch, (int64_t)time(nullptr),
                            age, sizeof(age));
        int64_t now = (int64_t)time(nullptr);
        bool old = now >= 1700000000LL &&
                   now - s_stk_prices.epoch > 86400;
        if (s_stk_prices.applied > 0 &&
            s_stk_prices.applied < PICCO_STOCK_COUNT)
            snprintf(out, cap,
                     "%d/%d live, rest starter, updated %s - paper",
                     s_stk_prices.applied, PICCO_STOCK_COUNT, age);
        else if (old)
            snprintf(out, cap, "Cached prices, updated %s - paper only",
                     age);
        else
            snprintf(out, cap, "Live prices, updated %s - paper only",
                     age);
    } else {
        snprintf(out, cap, "Starter prices (%s) - not live - paper only",
                 picco_stocks_snapshot_date());
    }
}

/* "+3.2%" of the $5,000 starter, integer tenths. */
static void stocks_pct_label(int64_t pnl_cents, char *out, size_t cap)
{
    int64_t t = pnl_cents * 1000 / PICCO_STOCKS_STARTER_CENTS;
    if (t > 99999) t = 99999;
    if (t < -99999) t = -99999;
    int tenths = (int)t;
    snprintf(out, cap, "%s%d.%d%%", tenths < 0 ? "-" : "+",
             (tenths < 0 ? -tenths : tenths) / 10,
             (tenths < 0 ? -tenths : tenths) % 10);
}

static void stocks_coach_bubble(Screen &screen, int y)
{
    auto &t = screen.frame().target();
    int64_t pnl = picco_stocks_pnl_cents(&s_stk, &s_stk_prices);
    PetMood mood = pnl > 0 ? PET_HAPPY : pnl < -25000 ? PET_THINK
                                                       : PET_IDLE;
    draw_dash_cute(screen, 16, y + 4, 6, mood);
    Rect bubble{96, (int16_t)y, (int16_t)(g_w - 96 - 14), 62};
    t.stroke(bubble, Paint::solid(Color::Black), 3, 16);
    t.fill(Rect{84, (int16_t)(y + 24), 14, 10}, Paint::solid(Color::Black));
    draw_wrapped(bubble.x + 14, bubble.y + 10, bubble.width - 28,
                 FONT_M16, picco_stocks_coach(&s_stk, &s_stk_prices),
                 2, 4, false);
}

static void render_stocks_list(Screen &screen)
{
    auto &t = screen.frame().target();
    draw_header(screen, "Stocks", true);
    char total[24], cash[24], held[24], bench[24], pnl[24], pct[16];
    int64_t pnl_c = picco_stocks_pnl_cents(&s_stk, &s_stk_prices);
    int64_t bench_c = picco_stocks_bench_cents(&s_stk, &s_stk_prices);
    picco_stocks_format_cents(
        picco_stocks_total_cents(&s_stk, &s_stk_prices),
        total, sizeof(total));
    picco_stocks_format_cents(s_stk.cash_cents, cash, sizeof(cash));
    picco_stocks_format_cents(
        picco_stocks_holdings_cents(&s_stk, &s_stk_prices),
        held, sizeof(held));
    picco_stocks_format_cents(bench_c, bench, sizeof(bench));
    picco_stocks_format_cents(pnl_c, pnl, sizeof(pnl));
    stocks_pct_label(pnl_c, pct, sizeof(pct));

    Rect card{14, 64, (int16_t)(g_w - 28), 110};
    t.stroke(card, Paint::solid(Color::Black), 3, 16);
    draw_text(card.x + 16, card.y + 10, FONT_M14, "PORTFOLIO (PAPER)",
              Color::DarkGray);
    char line[96];
    snprintf(line, sizeof(line), "%s  %s", pnl, pct);
    draw_text(g_w - 30 - text_width(FONT_M16, line), card.y + 8,
              FONT_M16, line);
    { char fit[64];
      ellipsize_to(fit, sizeof(fit), FONT_M28, total, card.width - 32);
      draw_text(card.x + 16, card.y + 32, FONT_M28, fit); }
    snprintf(line, sizeof(line), "Cash %s - Stocks %s", cash, held);
    { char fit[128];
      ellipsize_to(fit, sizeof(fit), FONT_M14, line, card.width - 32);
      draw_text(card.x + 16, card.y + 72, FONT_M14, fit, Color::DarkGray); }
    snprintf(line, sizeof(line), "Do-nothing basket %s - you are %s",
             bench,
             picco_stocks_total_cents(&s_stk, &s_stk_prices) >= bench_c
                 ? "ahead" : "behind");
    { char fit[128];
      ellipsize_to(fit, sizeof(fit), FONT_M14, line, card.width - 32);
      draw_text(card.x + 16, card.y + 90, FONT_M14, fit, Color::DarkGray); }

    stocks_coach_bubble(screen, 182);

    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        Rect r{14, (int16_t)(252 + i * 54), (int16_t)(g_w - 28), 50};
        t.stroke(r, Paint::solid(Color::Black), i == s_stk_sel ? 3 : 2, 12);
        draw_text(r.x + 14, r.y + 5, FONT_M20, picco_stocks_symbol(i));
        draw_text(r.x + 14, r.y + 29, FONT_M14, picco_stocks_name(i),
                  Color::DarkGray);
        char price[24];
        picco_stocks_format_cents(s_stk_prices.price_cents[i],
                                  price, sizeof(price));
        draw_text(r.x + r.width - 14 - text_width(FONT_M20, price),
                  r.y + 5, FONT_M20, price);
        if (s_stk.shares[i] > 0) {
            char val[24], pp[24], sub[80];
            picco_stocks_format_cents(
                picco_stocks_position_cents(&s_stk, &s_stk_prices, i),
                val, sizeof(val));
            picco_stocks_format_cents(
                picco_stocks_position_pnl_cents(&s_stk, &s_stk_prices, i),
                pp, sizeof(pp));
            snprintf(sub, sizeof(sub), "%d sh - %s (%s)",
                     (int)s_stk.shares[i], val, pp);
            /* A huge position line must not run over the name. */
            char fit[96];
            ellipsize_to(fit, sizeof(fit), FONT_M14, sub,
                         r.width - 28 -
                             text_width(FONT_M14, picco_stocks_name(i)) - 12);
            draw_text(r.x + r.width - 14 - text_width(FONT_M14, fit),
                      r.y + 29, FONT_M14, fit);
        } else {
            /* Not held: how it has moved since the game began is
             * the useful number (the basket opponent's engine). */
            int32_t start = s_stk.start_price_cents[i];
            char sub[48];
            if (start > 0) {
                int64_t t = ((int64_t)s_stk_prices.price_cents[i] - start) *
                            1000 / start;
                if (t > 99999) t = 99999;
                if (t < -99999) t = -99999;
                int tenths = (int)t;
                snprintf(sub, sizeof(sub), "%s%d.%d%% since start",
                         tenths < 0 ? "-" : "+",
                         (tenths < 0 ? -tenths : tenths) / 10,
                         (tenths < 0 ? -tenths : tenths) % 10);
            } else {
                strlcpy(sub, "not held", sizeof(sub));
            }
            draw_text(r.x + r.width - 14 - text_width(FONT_M14, sub),
                      r.y + 29, FONT_M14, sub, Color::DarkGray);
        }
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
    }

    char src[96];
    stocks_source_label(src, sizeof(src));
    { char fit[128];
       ellipsize_to(fit, sizeof(fit), FONT_M14, src, g_w - 28);
       draw_text_centered(g_w / 2, 690, FONT_M14, fit, Color::DarkGray); }
    draw_button(screen, Rect{14, 716, 140, 52}, "Reset game",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 8));
    draw_button(screen, Rect{(int16_t)(g_w - 154), 716, 140, 52}, "Prices",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 9));
}

static void render_stocks_trade(Screen &screen)
{
    auto &t = screen.frame().target();
    int i = s_stk_sel;
    draw_header(screen, picco_stocks_symbol(i), true);
    char price[24], line[128];
    picco_stocks_format_cents(s_stk_prices.price_cents[i],
                              price, sizeof(price));
    draw_text_centered(g_w / 2, 72, FONT_M28, picco_stocks_symbol(i));
    draw_text_centered(g_w / 2, 110, FONT_M16, picco_stocks_name(i),
                       Color::DarkGray);
    draw_text_centered(g_w / 2, 136, FONT_M28, price);

    Rect card{14, 188, (int16_t)(g_w - 28), 124};
    t.stroke(card, Paint::solid(Color::Black), 3, 16);
    char cash[24], avg[24], val[24], pp[24];
    picco_stocks_format_cents(s_stk.cash_cents, cash, sizeof(cash));
    picco_stocks_format_cents(s_stk.avg_cost_cents[i], avg, sizeof(avg));
    picco_stocks_format_cents(
        picco_stocks_position_cents(&s_stk, &s_stk_prices, i),
        val, sizeof(val));
    picco_stocks_format_cents(
        picco_stocks_position_pnl_cents(&s_stk, &s_stk_prices, i),
        pp, sizeof(pp));
    snprintf(line, sizeof(line), "You hold %d shares", (int)s_stk.shares[i]);
    { char fit[128];
      ellipsize_to(fit, sizeof(fit), FONT_M20, line, card.width - 32);
      draw_text(card.x + 16, card.y + 12, FONT_M20, fit); }
    if (s_stk.shares[i] > 0)
        snprintf(line, sizeof(line), "Avg cost %s - value %s (%s)",
                 avg, val, pp);
    else
        snprintf(line, sizeof(line), "No position yet - cash %s", cash);
    { char fit[128];
      ellipsize_to(fit, sizeof(fit), FONT_M16, line, card.width - 32);
      draw_text(card.x + 16, card.y + 46, FONT_M16, fit, Color::DarkGray); }
    snprintf(line, sizeof(line), "Cash %s - trades %d - holds %d",
             cash, (int)s_stk.trades, (int)s_stk.holds);
    { char fit[128];
      ellipsize_to(fit, sizeof(fit), FONT_M16, line, card.width - 32);
      draw_text(card.x + 16, card.y + 76, FONT_M16, fit, Color::DarkGray); }
    if (s_stk.realized_cents != 0) {
        char rz[24];
        picco_stocks_format_cents(s_stk.realized_cents, rz, sizeof(rz));
        snprintf(line, sizeof(line), "Locked-in P&L so far %s", rz);
        char fit[128];
        ellipsize_to(fit, sizeof(fit), FONT_M14, line, card.width - 32);
        draw_text(card.x + 16, card.y + 100, FONT_M14, fit,
                  Color::DarkGray);
    }

    stocks_coach_bubble(screen, 324);

    draw_text(14, 398, FONT_M14, "HOW MANY SHARES?", Color::DarkGray);
    static const char *const QTY_LABELS[4] = {"1", "5", "10", "Max"};
    const int qw = (g_w - 28 - 3 * 8) / 4;
    for (int q = 0; q < 4; q++)
        draw_button(screen,
                    Rect{(int16_t)(14 + q * (qw + 8)), 422, (int16_t)qw, 52},
                    QTY_LABELS[q],
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + q),
                    q == s_stk_qty_idx);

    const int bw = (g_w - 28 - 2 * 8) / 3;
    draw_button(screen, Rect{14, 490, (int16_t)bw, 64}, "Buy",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 4), true);
    draw_button(screen, Rect{(int16_t)(14 + bw + 8), 490, (int16_t)bw, 64},
                "Sell", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 5));
    draw_button(screen,
                Rect{(int16_t)(14 + 2 * (bw + 8)), 490, (int16_t)bw, 64},
                "Hold", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 6));

    if (s_stk_qty_idx == 3) {
        snprintf(line, sizeof(line), "Max buy %d - max sell %d",
                 stocks_qty(true), stocks_qty(false));
    } else {
        char cost[24];
        picco_stocks_format_cents(
            (int64_t)s_stk_prices.price_cents[i] * stocks_qty(true),
            cost, sizeof(cost));
        snprintf(line, sizeof(line), "%d shares = %s",
                 stocks_qty(true), cost);
    }
    draw_text_centered(g_w / 2, 568, FONT_M16, line, Color::DarkGray);

    draw_button(screen, Rect{14, 604, (int16_t)(g_w - 28), 52},
                "All stocks",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 7));
    char src[96];
    stocks_source_label(src, sizeof(src));
    { char fit[128];
       ellipsize_to(fit, sizeof(fit), FONT_M14, src, g_w - 28);
       draw_text_centered(g_w / 2, 676, FONT_M14, fit, Color::DarkGray); }
    draw_text_centered(g_w / 2, 716, FONT_M14,
                       "Side buttons pick a stock", Color::DarkGray);
}

static void render_stocks_reset(Screen &screen)
{
    draw_header(screen, "Stocks", true);
    draw_dash_cute(screen, (g_w - 120) / 2, 110, 12, PET_THINK);
    char total[24], pnl[24], ask[160];
    picco_stocks_format_cents(
        picco_stocks_total_cents(&s_stk, &s_stk_prices),
        total, sizeof(total));
    picco_stocks_format_cents(
        picco_stocks_pnl_cents(&s_stk, &s_stk_prices), pnl, sizeof(pnl));
    snprintf(ask, sizeof(ask),
             "Start over with $5,000 paper cash? Your %s portfolio "
             "(%s, %d trades) is wiped.",
             total, pnl, (int)s_stk.trades);
    draw_wrapped(40, 270, g_w - 80, FONT_M20, ask, 4, 6, true);
    draw_button(screen, Rect{40, 420, (int16_t)(g_w - 80), 64},
                "Yes, reset the game",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0), true);
    draw_button(screen, Rect{40, 500, (int16_t)(g_w - 80), 64},
                "Keep my portfolio",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1));
}

static void render_stocks(Screen &screen)
{
    if (!s_stk_started) {           /* render before open: load once */
        stocks_load_prices();
        stocks_load_game();
    }
    if (s_stk_sel < 0 || s_stk_sel >= PICCO_STOCK_COUNT) s_stk_sel = 0;
    if (s_stk_view < 0 || s_stk_view > 2) s_stk_view = 0;
    if (s_stk_view == 2) render_stocks_reset(screen);
    else if (s_stk_view == 1) render_stocks_trade(screen);
    else render_stocks_list(screen);
}


/* ─── AI Story + AI Manga generator ──────────────────────────────────
 * Harry: "Ai story generator / Ai manga generator / And needs to
 * load fast / Without crashing / Without freezing". One engine
 * (picco_story.c), two Apps tiles. Tap-choice only: hero/setting/
 * tone cycle on setup, Start shows a bundled offline chapter
 * INSTANTLY, each choice tap asks dash live (picco_muse_text, its
 * 45 s no-reply timeout + Stop) for the next chapter/scene while
 * the current one stays readable; link down / busy / timeout falls
 * back to an offline continuation, never a blank or a hang.
 * Chapters cache to /sdcard/stories/ (.part + rename) so re-reading
 * and Continue are instant. Zero new handler ids: ROW_BASE rows,
 * page-checked in on_row. Chapter buffer is PSRAM, allocated once. */
static picco_story_chapter_t *s_story_ch;   /* PSRAM */
static bool s_story_waiting = false;        /* our live turn is out */
static uint32_t s_story_seq_drawn = 0;
static bool s_story_saved = false;          /* a Continue exists */
static picco_story_state_t s_story_saved_state = {};  /* its exact picks */
static int64_t s_story_start_armed_until_us = 0;      /* Start-over arm */
static int s_story_page = 0;                /* body page (story mode) */
static size_t s_story_offsets[16] = {0};    /* byte offset per page */
static bool s_story_has_next = false;
static char s_story_status[96] = "";

static bool story_ensure(void)
{
    if (!s_story_ch)
        s_story_ch = (picco_story_chapter_t *)heap_caps_calloc(
            1, sizeof(picco_story_chapter_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_story_ch != nullptr;
}

static void story_state_path(char *out, size_t cap)
{
    snprintf(out, cap, "/sdcard/stories/state-%s.txt",
             s_story.mode == PICCO_STORY_MODE_MANGA ? "manga" : "story");
}

/* .part + .bak swap (FAT rename does not overwrite): the old
 * remove-then-rename lost the only state/cache copy when the second
 * rename failed, and unchecked writes claimed success anyway. */
static bool story_write_file(const char *path, const char *data, size_t len)
{
    char tmp[192], bak[192];
    if (snprintf(tmp, sizeof(tmp), "%s.part", path) >= (int)sizeof(tmp) ||
        snprintf(bak, sizeof(bak), "%s.bak", path) >= (int)sizeof(bak))
        return false;
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp); return false; }
    remove(bak);
    bool had_old = rename(path, bak) == 0;
    if (rename(tmp, path) != 0) {
        remove(tmp);
        if (had_old) rename(bak, path);   /* restore the good copy */
        return false;
    }
    if (had_old) remove(bak);
    return true;
}

/* Persist setup+chapter+title+last choice so Continue survives
 * sleep/reboot. Bounded, atomic, silent without a card. */
static void story_save_state(void)
{
    if (!picco_sd_mounted()) return;
    mkdir("/sdcard/stories", 0775);
    char path[96], buf[256];
    story_state_path(path, sizeof(path));
    picco_story_clamp(&s_story);   /* one-line title/choice for the file */
    int n = snprintf(buf, sizeof(buf), "%u %u %u %u\n%s\n%s\n",
                     s_story.hero, s_story.setting, s_story.tone,
                     s_story.chapter, s_story.title, s_story.last_choice);
    if (n > 0 && n < (int)sizeof(buf) &&
        story_write_file(path, buf, (size_t)n)) {
        s_story_saved = true;   /* only when it really landed */
        s_story_saved_state = s_story;
    }
}

static bool story_load_state(picco_story_state_t *out)
{
    if (!picco_sd_mounted()) return false;
    char path[96];
    story_state_path(path, sizeof(path));
    char *txt = read_small_file(path, 1024);
    if (!txt) {   /* crash mid-swap parks the good copy in .bak */
        char bak[112];
        snprintf(bak, sizeof(bak), "%s.bak", path);
        txt = read_small_file(bak, 1024);
    }
    if (!txt) return false;
    /* Bounded manual parse: sscanf %u wraps "-1" huge and overflows on
     * a long digit run, and the uint8/uint16 casts then truncated
     * e.g. hero 261 -> 5, chapter 65537 -> 1 before clamp ever ran. */
    unsigned v[4] = {0, 0, 0, 0};
    const char *p = txt;
    bool ok = true;
    for (int i = 0; i < 4 && ok; i++) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p < '0' || *p > '9') { ok = false; break; }
        unsigned n = 0;
        while (*p >= '0' && *p <= '9') {
            n = n * 10 + (unsigned)(*p++ - '0');
            if (n > 9999) { ok = false; break; }
        }
        v[i] = n;
    }
    ok = ok && v[0] < PICCO_STORY_HEROES && v[1] < PICCO_STORY_SETTINGS &&
         v[2] < PICCO_STORY_TONES && v[3] >= 1 &&
         v[3] <= PICCO_STORY_CHAPTER_MAX;
    if (ok) {
        picco_story_init(out, s_story.mode);
        out->hero = (uint8_t)v[0];
        out->setting = (uint8_t)v[1];
        out->tone = (uint8_t)v[2];
        out->chapter = (uint16_t)v[3];
        const char *nl = strchr(p, '\n');
        if (nl) {
            const char *t2 = nl + 1;
            const char *e2 = strchr(t2, '\n');
            size_t n = e2 ? (size_t)(e2 - t2) : strlen(t2);
            if (n >= sizeof(out->title)) n = sizeof(out->title) - 1;
            memcpy(out->title, t2, n);
            out->title[n] = '\0';
            trim_utf8_tail(out->title);
            if (e2) {
                const char *c2 = e2 + 1;
                const char *e3 = strchr(c2, '\n');
                size_t m = e3 ? (size_t)(e3 - c2) : strlen(c2);
                if (m >= sizeof(out->last_choice))
                    m = sizeof(out->last_choice) - 1;
                memcpy(out->last_choice, c2, m);
                out->last_choice[m] = '\0';
                trim_utf8_tail(out->last_choice);
            }
        }
        picco_story_clamp(out);   /* strips \r / controls too */
    }
    free(txt);
    return ok;
}

/* Cache the shown chapter in the same format the parser reads. */
static void story_cache_chapter(void)
{
    if (!picco_sd_mounted() || !s_story_ch) return;
    char name[64];
    if (!picco_story_cache_name(&s_story, name, sizeof(name))) return;
    mkdir("/sdcard/stories", 0775);
    char path[160];
    snprintf(path, sizeof(path), "/sdcard/stories/%s", name);
    char *buf = (char *)heap_caps_malloc(6144, MALLOC_CAP_SPIRAM);
    if (!buf) return;
    size_t used = 0;
    bool ok = true;
    auto add = [&](const char *fmt, ...) {
        if (!ok) return;
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(buf + used, 6144 - used, fmt, ap);
        va_end(ap);
        if (n < 0 || (size_t)n >= 6144 - used) ok = false;
        else used += (size_t)n;
    };
    int panels = s_story_ch->panel_count;
    if (panels > PICCO_STORY_MAX_PANELS) panels = PICCO_STORY_MAX_PANELS;
    int choices = s_story_ch->choice_count;
    if (choices > PICCO_STORY_MAX_CHOICES) choices = PICCO_STORY_MAX_CHOICES;
    add("TITLE: %s\n", s_story_ch->title);
    if (panels > 0) {   /* keep panels across Continue */
        for (int i = 0; i < panels; i++)
            if (s_story_ch->panels[i][0])
                add("PANEL %d: %s\n", i + 1, s_story_ch->panels[i]);
    } else {
        add("%s\n", s_story_ch->body);
    }
    add("OPTIONS:\n");
    for (int i = 0; i < choices; i++)
        add("%d. %s\n", i + 1, s_story_ch->choices[i]);
    if (ok) story_write_file(path, buf, used);
    free(buf);
}

static bool story_load_cached(void)
{
    if (!picco_sd_mounted() || !story_ensure()) return false;
    char name[64];
    if (!picco_story_cache_name(&s_story, name, sizeof(name))) return false;
    char path[160];
    snprintf(path, sizeof(path), "/sdcard/stories/%s", name);
    char *txt = read_small_file(path, 8192);
    if (!txt) {
        char bak[176];
        snprintf(bak, sizeof(bak), "%s.bak", path);
        txt = read_small_file(bak, 8192);
    }
    if (!txt) return false;
    bool ok = picco_story_parse(&s_story, txt, s_story_ch);
    free(txt);
    return ok;
}

static void story_show(const char *status)
{
    if (!story_ensure()) { toast("Out of memory for Story"); return; }
    strlcpy(s_story.title, s_story_ch->title, sizeof(s_story.title));
    strlcpy(s_story_status, status, sizeof(s_story_status));
    s_story_view = 1;
    s_story_page = 0;
    s_story_offsets[0] = 0;
    s_story_has_next = false;
    story_cache_chapter();
    story_save_state();
    request_draw();
}

static void story_show_offline(const char *status)
{
    if (!story_ensure()) { toast("Out of memory for Story"); return; }
    picco_story_offline(&s_story, s_story_ch);
    story_show(status);
}

static void open_story(int mode)
{
    if (s_story_waiting && mode == s_story.mode) {
        s_story_view = 1;   /* dash still writing: back to the page */
        enter_page(HUB_STORY);
        return;
    }
    if (s_story_waiting) { picco_muse_cancel(); s_story_waiting = false; }
    s_story_start_armed_until_us = 0;
    picco_story_state_t keep = s_story;
    picco_story_init(&s_story, mode);
    if (keep.mode == s_story.mode) {   /* same tile again: keep setup */
        s_story.hero = keep.hero;
        s_story.setting = keep.setting;
        s_story.tone = keep.tone;
    }
    picco_story_state_t saved;
    s_story_saved = story_load_state(&saved);
    if (s_story_saved) s_story_saved_state = saved;
    if (s_story_saved) {   /* setup rows show the saved story's picks */
        s_story.hero = saved.hero;
        s_story.setting = saved.setting;
        s_story.tone = saved.tone;
        s_story.chapter = saved.chapter;
        strlcpy(s_story.title, saved.title, sizeof(s_story.title));
        strlcpy(s_story.last_choice, saved.last_choice,
                sizeof(s_story.last_choice));
    }
    s_story_view = 0;
    s_story_status[0] = '\0';
    enter_page(HUB_STORY);
}

static void story_start(bool cont)
{
    if (!story_ensure()) { toast("Out of memory for Story"); return; }
    if (s_story_waiting) { toast("dash is writing - Stop to cancel"); return; }
    if (cont && s_story_saved) {
        /* Continue is the saved story exactly, even if setup rows
         * were cycled since: mixing new picks with the saved
         * chapter cached under the wrong setup and overwrote it. */
        s_story = s_story_saved_state;
    }
    if (!cont) {
        if (s_story_saved &&
            esp_timer_get_time() > s_story_start_armed_until_us) {
            s_story_start_armed_until_us = esp_timer_get_time() + 4000000LL;
            toast("Tap again to start over");
            request_draw();
            return;
        }
        s_story_start_armed_until_us = 0;
        s_story.chapter = 1;
        s_story.title[0] = '\0';
        s_story.last_choice[0] = '\0';
        story_show_offline("Instant start - tap a choice, dash writes next");
        return;
    }
    if (story_load_cached()) {
        story_show("From your card - instant");
    } else {
        story_show_offline("Offline chapter - tap a choice for dash");
    }
}

static void story_choose(int i)
{
    if (!s_story_ch || i < 0 || i >= s_story_ch->choice_count) return;
    if (s_story_waiting) { toast("dash is writing - Stop to cancel"); return; }
    char choice[PICCO_STORY_CHOICE_MAX];
    strlcpy(choice, s_story_ch->choices[i], sizeof(choice));
    picco_story_advance(&s_story, choice);
    story_save_state();   /* cancel/leave: Continue = this chapter */
    /* Live dash if the heavy-job gate is free; anything else (sync,
     * store, comics...) or a dead link = offline chapter at once,
     * so a tap never hangs. */
    char prompt[1200];
    int n = picco_story_prompt(&s_story, choice, prompt, sizeof(prompt));
    if (n > 0 && heavy_gate("dash") &&
        picco_muse_send_text(prompt) == ESP_OK) {
        s_story_waiting = true;
        picco_muse_state_t ms = {};
        picco_muse_get_state(&ms);
        s_story_seq_drawn = ms.seq;
        snprintf(s_story_status, sizeof(s_story_status),
                 "dash is writing %s %u...",
                 s_story.mode == PICCO_STORY_MODE_MANGA ? "scene" : "chapter",
                 s_story.chapter);
        request_draw();
        return;
    }
    story_show_offline("Offline chapter - dash busy or unreachable");
}

/* Called from hub_tick after picco_muse_tick: land the live reply,
 * or fall back offline on timeout/failure. Redraws only on change
 * (seq bumps each elapsed second while busy: the progress clock). */
static bool story_tick(void)
{
    if (!s_story_waiting) return false;
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    if (ms.busy) {
        if (ms.seq != s_story_seq_drawn) {
            s_story_seq_drawn = ms.seq;
            return s_page == HUB_STORY;
        }
        return false;
    }
    s_story_waiting = false;
    if (s_page != HUB_STORY) {
        /* Left mid-turn: still land + cache the chapter so Continue
         * opens it instantly; never hijack the screen. */
        if (ms.ok && story_ensure() &&
            picco_story_parse(&s_story, picco_muse_reply(), s_story_ch)) {
            strlcpy(s_story.title, s_story_ch->title, sizeof(s_story.title));
            story_cache_chapter();
            story_save_state();
            toast("New chapter saved in Story");
        }
        return false;
    }
    if (ms.ok && story_ensure() &&
        picco_story_parse(&s_story, picco_muse_reply(), s_story_ch)) {
        story_show("Fresh from dash");
    } else {
        story_show_offline("dash timed out - offline chapter instead");
    }
    return true;
}

static void story_action(int row)
{
    if (s_page != HUB_STORY) return;
    if (s_story_view == 0) {          /* setup: cycle picks, Start, Continue */
        if (s_story_waiting && row != 5) {
            /* Cycling/starting mid-turn rewrote the state the reply
             * would land in (wrong cache name, hijacked chapter). */
            toast("dash is writing - Stop to cancel");
            return;
        }
        if (row == 0) s_story.hero = (s_story.hero + 1) % PICCO_STORY_HEROES;
        else if (row == 1)
            s_story.setting = (s_story.setting + 1) % PICCO_STORY_SETTINGS;
        else if (row == 2) s_story.tone = (s_story.tone + 1) % PICCO_STORY_TONES;
        else if (row == 3) { story_start(false); return; }
        else if (row == 4 && s_story_saved) { story_start(true); return; }
        else if (row == 5) {
            open_story(s_story.mode == PICCO_STORY_MODE_MANGA
                           ? PICCO_STORY_MODE_STORY : PICCO_STORY_MODE_MANGA);
            return;
        } else return;
        request_draw();
        return;
    }
    if (row >= 0 && row < PICCO_STORY_MAX_CHOICES) { story_choose(row); return; }
    if (row == 5) {                   /* body Prev page */
        if (s_story_page > 0) { s_story_page--; request_draw(); }
        return;
    }
    if (row == 6) {                   /* body Next page */
        if (s_story_has_next && s_story_page + 1 < 16) {
            s_story_page++;
            request_draw();
        }
        return;
    }
    if (row == 4) {                   /* Stop while writing, else setup */
        if (s_story_waiting) {
            s_story_waiting = false;
            picco_muse_cancel();
            /* The tap already advanced the chapter: show its offline
             * version so Stop never strands Harry on a stale page. */
            story_show_offline("Stopped - offline chapter instead");
        } else {
            s_story_view = 0;
            request_draw();
        }
    }
}

static void render_story_setup(Screen &screen)
{
    bool manga = s_story.mode == PICCO_STORY_MODE_MANGA;
    draw_dash_cute(screen, g_w / 2 - 50, 66, 9, PET_HAPPY);
    draw_wrapped(30, 190, g_w - 60, FONT_M16,
                 manga ? "Tap your hero, place and tone. Start is instant; "
                         "dash draws each next scene from your choices."
                       : "Tap your hero, place and tone. Start is instant; "
                         "dash writes each next chapter from your choices.",
                 3, 5, true, Color::DarkGray);
    char sub[96];
    snprintf(sub, sizeof(sub), "Hero: %s", picco_story_hero(s_story.hero));
    row_box(screen, Rect{14, 262, (int16_t)(g_w - 28), 62}, false, sub,
            "tap to change", 0);
    snprintf(sub, sizeof(sub), "Setting: %s", picco_story_setting(s_story.setting));
    row_box(screen, Rect{14, 334, (int16_t)(g_w - 28), 62}, false, sub,
            "tap to change", 1);
    snprintf(sub, sizeof(sub), "Tone: %s", picco_story_tone(s_story.tone));
    row_box(screen, Rect{14, 406, (int16_t)(g_w - 28), 62}, false, sub,
            "tap to change", 2);
    bool armed = s_story_saved &&
                 esp_timer_get_time() <= s_story_start_armed_until_us;
    draw_button(screen, Rect{14, 484, (int16_t)(g_w - 28), 64},
                armed ? "Tap again to start over"
                      : manga ? "Start scene 1 (instant)"
                              : "Start chapter 1 (instant)",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 3), true);
    if (s_story_saved) {
        char lbl[128];
        snprintf(lbl, sizeof(lbl), "Continue %s %u%s%s",
                 manga ? "scene" : "chapter", s_story_saved_state.chapter,
                 s_story_saved_state.title[0] ? " - " : "",
                 s_story_saved_state.title);
        draw_button(screen, Rect{14, 562, (int16_t)(g_w - 28), 56}, lbl,
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 4));
    }
    draw_button(screen, Rect{14, 632, (int16_t)(g_w - 28), 52},
                manga ? "Switch to Story" : "Switch to AI Manga",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 5));
    draw_text_centered(g_w / 2, 700, FONT_M14,
                       s_story_waiting
                           ? "dash is writing - reopen Story to watch / Stop"
                           : "No typing. Works offline; dash makes it live.",
                       Color::DarkGray);
}

static void render_story_read(Screen &screen)
{
    auto &t = screen.frame().target();
    bool manga = s_story.mode == PICCO_STORY_MODE_MANGA;
    if (!story_ensure()) {
        draw_text_centered(g_w / 2, 300, FONT_M16, "Out of memory",
                           Color::DarkGray);
        return;
    }
    char head[128];
    snprintf(head, sizeof(head), "%s %u - %s", manga ? "Scene" : "Chapter",
             s_story.chapter, s_story_ch->title);
    draw_wrapped(16, 64, g_w - 32, FONT_M20, head, 2, 4, false);
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    char stat[128];
    if (s_story_waiting) {
        char el[16];
        fmt_elapsed(el, sizeof(el), ms.elapsed_s);
        snprintf(stat, sizeof(stat), "%.90s (%.8s) - keep reading, or Stop",
                 s_story_status, el);
    }
    else
        strlcpy(stat, s_story_status, sizeof(stat));
    char stat_fit[160];
    ellipsize_to(stat_fit, sizeof(stat_fit), FONT_M14, stat, g_w - 32);
    draw_text(16, 116, FONT_M14, stat_fit, Color::DarkGray);

    const int opt_h = 52, opt_gap = 8;
    int n_opt = s_story_ch->choice_count;
    if (n_opt > PICCO_STORY_MAX_CHOICES) n_opt = PICCO_STORY_MAX_CHOICES;
    int opt_top = g_h - 64 - n_opt * (opt_h + opt_gap);
    if (manga) {
        /* 2x2 panel frames: dash art + dialogue caption per panel. */
        static const PetMood MOODS[4] = {PET_IDLE, PET_HAPPY, PET_THINK,
                                         PET_HAPPY};
        int pw = (g_w - 28 - 10) / 2, ph = (opt_top - 148 - 10) / 2;
        for (int i = 0; i < PICCO_STORY_MAX_PANELS; i++) {
            Rect r{(int16_t)(14 + (i % 2) * (pw + 10)),
                   (int16_t)(146 + (i / 2) * (ph + 10)),
                   (int16_t)pw, (int16_t)ph};
            t.stroke(r, Paint::solid(Color::Black), 3, 8);
            if (i < s_story_ch->panel_count) {
                draw_dash_cute(screen, r.x + pw / 2 - 30, r.y + 8, 6,
                         s_story_waiting && i == 3 ? PET_THINK : MOODS[i]);
                int cap_lines = (ph - 84) / (line_height(FONT_M14) + 4);
                if (cap_lines < 2) cap_lines = 2;
                if (cap_lines > 5) cap_lines = 5;
                draw_wrapped(r.x + 10, r.y + 76, pw - 20, FONT_M14,
                             s_story_ch->panels[i], cap_lines, 4, false);
            }
        }
    } else {
        /* Paged body: a 130-180 word chapter is ~2 pages at
         * FONT_M20; draw_page returns exactly where the next page
         * starts, so nothing is hidden or repeated. */
        int lines = (opt_top - 160) / (line_height(FONT_M20) + 8);
        if (lines < 4) lines = 4;
        if (s_story_page < 0) s_story_page = 0;
        if (s_story_page > 15) s_story_page = 15;
        size_t off = s_story_offsets[s_story_page];
        if (off > strlen(s_story_ch->body)) off = 0;
        const char *next = draw_page(18, 148, g_w - 36, FONT_M20,
                                     s_story_ch->body + off, lines, 8);
        s_story_has_next = next && *next;
        if (s_story_has_next && s_story_page + 1 < 16)
            s_story_offsets[s_story_page + 1] =
                (size_t)(next - s_story_ch->body);
        if (s_story_page > 0 || s_story_has_next) {
            char pg[40];
            snprintf(pg, sizeof(pg), "page %d%s", s_story_page + 1,
                     s_story_has_next ? " - more >" : "");
            draw_text(g_w - 16 - text_width(FONT_M14, pg), 116,
                      FONT_M14, pg, Color::DarkGray);
        }
    }
    for (int i = 0; i < n_opt; i++) {
        Rect r{14, (int16_t)(opt_top + i * (opt_h + opt_gap)),
               (int16_t)(g_w - 28), (int16_t)opt_h};
        t.stroke(r, Paint::solid(Color::Black), 2, 14);
        draw_wrapped(r.x + 16, r.y + 8, r.width - 32, FONT_M16,
                     s_story_ch->choices[i], 2, 2, false,
                     s_story_waiting ? Color::DarkGray : Color::Black);
        if (!s_story_waiting)
            screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
    }
    char lbl[48];
    if (s_story_waiting) {
        char el[16];
        fmt_elapsed(el, sizeof(el), ms.elapsed_s);
        snprintf(lbl, sizeof(lbl), "Stop (%s)", el);
    }
    else
        strlcpy(lbl, "New / setup", sizeof(lbl));
    if (!manga && s_story_page > 0)
        draw_button(screen, Rect{14, (int16_t)(g_h - 56), 100, 48},
                    "< Prev", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 5));
    draw_button(screen, Rect{(int16_t)(g_w / 2 - 110), (int16_t)(g_h - 56),
                             220, 48},
                lbl, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 4),
                s_story_waiting);
    if (!manga && s_story_has_next)
        draw_button(screen, Rect{(int16_t)(g_w - 114), (int16_t)(g_h - 56),
                                 100, 48},
                    "Next >", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 6));
}

static void render_story(Screen &screen)
{
    draw_header(screen, picco_story_mode_name(s_story.mode), true);
    if (s_story_view == 1) render_story_read(screen);
    else render_story_setup(screen);
}

static uint8_t *s_sleep_cover;   /* 300 x 400 BW1, made when the sleep screen is drawn */

/* ─── Dash Says + Daily Puzzle + Drawing pad (Harry approved all) ────
 * Synthetic Apps tiles, original cute dash, zero new handler ids
 * (ROW_BASE rows page-checked in on_row). Pure logic in picco_play.c
 * (host-tested); here: rendering, NVS best/streak, SD drawings. */
static picco_says_t s_says;
static int s_says_best;
static int s_says_flash;        /* pad lit now, -1 none */
static int s_says_show_at;      /* next sequence index to flash */
static int64_t s_says_next_us;
static bool s_says_showing;
static char s_says_msg[64] = "Watch dash, then tap it back";
static picco_puzzle_t s_puzzle;
static bool s_puzzle_daily;
static int s_puzzle_picked, s_puzzle_focus = 0;
static int s_puzzle_streak;
static uint32_t s_puzzle_done_day;
static uint32_t s_puzzle_try_day;   /* day of a wrong daily guess */
static bool s_play_loaded;          /* RAM mirrors NVS; saves are safe */
static uint8_t *s_draw_bits;    /* PSRAM canvas */
static int s_draw_pen = 3;      /* brush radius */
static bool s_draw_erase;
static bool s_draw_gallery;
static char s_draw_names[9][64];   /* rows 0-8; Back is row 9 */
static int s_draw_count;
static int s_draw_last_x = -1, s_draw_last_y = -1;
static bool s_draw_dirty;       /* canvas changed since save/load */
static int64_t s_draw_clear_armed_until_us;
static char s_draw_load_armed[64];
static int64_t s_draw_load_armed_until_us;
#define DRAW_X 20
#define DRAW_Y 150

static void play_nvs_load(void)
{
    nvs_handle_t h;
    if (nvs_open("picco_cfg", NVS_READONLY, &h) != ESP_OK) return;
    int32_t v = 0;
    if (nvs_get_i32(h, "says_best", &v) == ESP_OK) {
        int best = v < 0 ? 0 : (v > 100000000 ? 100000000 : (int)v);
        if (best > s_says_best) s_says_best = best;
    }
    if (nvs_get_i32(h, "puz_streak", &v) == ESP_OK)
        s_puzzle_streak = v < 0 ? 0 : (v > 36500 ? 36500 : (int)v);
    uint32_t d = 0;
    if (nvs_get_u32(h, "puz_day", &d) == ESP_OK) s_puzzle_done_day = d;
    if (nvs_get_u32(h, "puz_try", &d) == ESP_OK) s_puzzle_try_day = d;
    nvs_close(h);
    s_play_loaded = true;
}
static void play_nvs_save(void)
{
    if (s_says_best < 0) s_says_best = 0;
    if (s_says_best > 100000000) s_says_best = 100000000;
    if (s_puzzle_streak < 0) s_puzzle_streak = 0;
    if (s_puzzle_streak > 36500) s_puzzle_streak = 36500;
    nvs_handle_t h;
    esp_err_t err = nvs_open("picco_cfg", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        /* Short-circuit: a partial save never commits. */
        err = nvs_set_i32(h, "says_best", s_says_best);
        if (err == ESP_OK) err = nvs_set_i32(h, "puz_streak", s_puzzle_streak);
        if (err == ESP_OK) err = nvs_set_u32(h, "puz_day", s_puzzle_done_day);
        if (err == ESP_OK) err = nvs_set_u32(h, "puz_try", s_puzzle_try_day);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK)
        ESP_LOGW("picco.hub", "play save failed: %s", esp_err_to_name(err));
}
/* Bank a mid-level best before it can be thrown away (Restart,
 * Back/Home, sleep): the level-complete/game-over saves never ran
 * for a run abandoned while ahead. No write unless it is a best,
 * and never save over a puzzle streak this boot hasn't loaded. */
static void says_save_best(void)
{
    if (s_says.score <= s_says_best) return;
    if (!s_play_loaded) play_nvs_load();
    s_says_best = s_says.score;
    if (s_play_loaded) play_nvs_save();
}
static void open_says(bool restart)
{
    play_nvs_load();
    if (restart) says_save_best();
    /* Backing out mid-game (or sleep) used to throw the run away:
     * reopening resumes it, replaying the sequence from the top.
     * Only the Restart button (or a finished game) starts fresh. */
    bool resume = !restart && s_says.len > 0 && !s_says.over;
    if (resume) {
        s_says.pos = 0;
        strlcpy(s_says_msg, "Watch again...", sizeof(s_says_msg));
    } else {
        picco_says_init(&s_says, (uint32_t)esp_timer_get_time() ^ 0xDA51u);
        picco_says_next_level(&s_says);
        strlcpy(s_says_msg, "Watch dash...", sizeof(s_says_msg));
    }
    s_says_showing = true;
    s_says_show_at = 0;
    s_says_flash = -1;
    s_says_next_us = esp_timer_get_time() + 700000;
    enter_page(HUB_SAYS);
}
static void says_action(int row)
{
    if (row == 9) { open_says(true); return; }      /* restart */
    if (s_says_showing || s_says.over || row < 0 || row > 3) return;
    int r = picco_says_tap(&s_says, row);
    if (r < 0) return;
    s_says_flash = row;
    s_says_next_us = esp_timer_get_time() + 250000;
    if (r == 0) {
        if (s_says.score > s_says_best) { s_says_best = s_says.score; play_nvs_save(); }
        snprintf(s_says_msg, sizeof(s_says_msg), "Oops! Level %d, score %d - tap Restart",
                 s_says.level, s_says.score);
    } else if (r == 2) {
        if (s_says.score > s_says_best) { s_says_best = s_says.score; play_nvs_save(); }
        picco_says_next_level(&s_says);
        s_says_showing = true;
        s_says_show_at = 0;
        s_says_next_us = esp_timer_get_time() + 900000;
        snprintf(s_says_msg, sizeof(s_says_msg), "Yes! Level %d - watch...", s_says.level);
    } else {
        snprintf(s_says_msg, sizeof(s_says_msg), "Your turn: %d of %d",
                 s_says.pos, s_says.len);
    }
    request_draw();
}
static void render_says(Screen &screen)
{
    draw_header(screen, "Dash Says", true);
    auto &t = screen.frame().target();
    draw_dash_cute(screen, 24, 76, 7, s_says.over ? PET_SLEEPY : PET_HAPPY);
    char lbl[80], msg[80];
    snprintf(lbl, sizeof(lbl), "Level %d   Score %d   Best %d",
             s_says.level, s_says.score, s_says_best);
    ellipsize_to(lbl, sizeof(lbl), FONT_M20, lbl, g_w - 130 - 24);
    draw_text(130, 92, FONT_M20, lbl);
    ellipsize_to(msg, sizeof(msg), FONT_M16, s_says_msg, g_w - 130 - 24);
    draw_text(130, 126, FONT_M16, msg, Color::DarkGray);
    static const char *const POSE[4] = {"STAR", "MOON", "ROCKET", "BOOK"};
    for (int i = 0; i < 4; i++) {
        int x = 24 + (i % 2) * 224, y = 210 + (i / 2) * 224;
        Rect r{(int16_t)x, (int16_t)y, 208, 208};
        bool lit = s_says_flash == i;
        if (lit) t.fill(r, Paint::solid(Color::Black), 24);
        else t.stroke(r, Paint::solid(Color::Black), 3, 24);
        draw_text_centered(x + 104, y + 88, FONT_M28, POSE[i],
                           lit ? Color::White : Color::Black);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
    }
    draw_button(screen, Rect{24, 682, 208, 60}, "Restart",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 9));
    draw_text(248, 702, FONT_M14,
              s_says_showing || s_says.over ? "Repeat dash's sequence"
                                            : "Side keys replay it",
              Color::DarkGray);
}
static void open_puzzle(bool daily)
{
    play_nvs_load();
    s_puzzle_daily = daily;
    s_puzzle_picked = -1;
    s_puzzle_focus = 0;
    uint32_t seed = daily ? today_ymd()
                          : (uint32_t)esp_timer_get_time() ^ 0x9E37u;
    if (daily && (today_ymd() == 0 || s_puzzle_done_day == today_ymd())) {
        /* solved today (or clock unset): practice, honestly labelled */
        s_puzzle_daily = false;
        seed = (uint32_t)esp_timer_get_time() ^ 0x9E37u;
    }
    picco_puzzle_make(&s_puzzle, seed);
    enter_page(HUB_PUZZLE);
}
static void puzzle_action(int row)
{
    if (row == 8) { open_puzzle(false); return; }   /* practice */
    if (row == 9) { open_puzzle(true); return; }    /* daily */
    if (row < 0 || row > 3 || s_puzzle_picked >= 0) return;
    s_puzzle_picked = row;
    if (picco_puzzle_check(&s_puzzle, row)) {
        bool credit = picco_puzzle_streak_credit(
            s_puzzle_daily, today_ymd(), s_puzzle_done_day,
            s_puzzle_try_day);
        if (s_puzzle_daily && today_ymd() != 0 &&
            s_puzzle_done_day != today_ymd()) {
            uint32_t today = today_ymd();
            if (credit) {
                /* streak: yesterday counts, a gap restarts at 1 */
                struct tm lt = {};
                time_t now = time(nullptr) - 86400;
                localtime_r(&now, &lt);
                uint32_t yday = (uint32_t)((lt.tm_year + 1900) * 10000 +
                                           (lt.tm_mon + 1) * 100 + lt.tm_mday);
                s_puzzle_streak = s_puzzle_done_day == yday
                    ? (s_puzzle_streak < 36500 ? s_puzzle_streak + 1 : 36500)
                    : 1;
            }
            s_puzzle_done_day = today;
            play_nvs_save();
        }
        toast(s_puzzle_daily && !credit && s_puzzle_try_day == today_ymd()
                  ? "Yes! Streak needs a first try"
                  : "Yes! Dash is proud of you");
    } else {
        /* A wrong daily guess breaks the streak and is remembered:
         * tapping Daily again re-deals the same puzzle with the
         * answer revealed, so a retry solve must not earn it back. */
        if (s_puzzle_daily && today_ymd() != 0 &&
            s_puzzle_try_day != today_ymd()) {
            s_puzzle_try_day = today_ymd();
            s_puzzle_streak = 0;
            play_nvs_save();
            toast("Not that one - streak needs a first try");
        } else {
            toast("Not that one - dash believes in you");
        }
    }
    request_draw();
}
static void render_puzzle(Screen &screen)
{
    draw_header(screen, s_puzzle_daily ? "Daily Puzzle" : "Puzzle Practice", true);
    auto &t = screen.frame().target();
    draw_dash_cute(screen, 24, 76, 7,
                   s_puzzle_picked >= 0 && picco_puzzle_check(&s_puzzle, s_puzzle_picked)
                       ? PET_HAPPY : PET_THINK);
    char lbl[80];
    snprintf(lbl, sizeof(lbl), "Unscramble it!  Streak: %d day%s",
             s_puzzle_streak, s_puzzle_streak == 1 ? "" : "s");
    ellipsize_to(lbl, sizeof(lbl), FONT_M16, lbl, g_w - 130 - 24);
    draw_text(130, 92, FONT_M16, lbl, Color::DarkGray);
    char up[16];
    strlcpy(up, s_puzzle.scrambled, sizeof(up));
    for (char *p = up; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    draw_text_centered(g_w / 2, 196, FONT_M48, up);
    for (int i = 0; i < 4; i++) {
        Rect r{24, (int16_t)(300 + i * 86), (int16_t)(g_w - 48), 72};
        bool picked = s_puzzle_picked == i;
        bool right = picco_puzzle_check(&s_puzzle, i);
        if (s_puzzle_picked >= 0 && right) t.fill(r, Paint::solid(Color::Black), 14);
        else t.stroke(r, Paint::solid(Color::Black),
                      (picked || (s_keys_used && s_puzzle_focus == i)) ? 5 : 2, 14);
        char w[16];
        strlcpy(w, s_puzzle.choices[i], sizeof(w));
        for (char *p = w; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
        draw_text_centered(g_w / 2, 300 + i * 86 + 22, FONT_M28, w,
                           (s_puzzle_picked >= 0 && right) ? Color::White : Color::Black);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
    }
    draw_button(screen, Rect{24, 662, 208, 60}, "Practice",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 8));
    draw_button(screen, Rect{248, 662, 208, 60}, "Daily",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 9));
}
static bool draw_ensure(void)
{
    if (!s_draw_bits)
        s_draw_bits = (uint8_t *)heap_caps_calloc(1, PICCO_DRAW_BYTES,
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_draw_bits != nullptr;
}
static void draw_scan_gallery(void)
{
    /* Newest 9, name-descending (saved names are timestamped, so
     * that is newest-first). The old scan kept the first 12 in
     * readdir order: past a dozen drawings the newest save could
     * be invisible in the gallery and never reach the photo frame.
     * Whole folder scanned; only exact-size regular files listed,
     * so a torn save or a folder named *.pdr never shows. */
    s_draw_count = 0;
    if (!picco_sd_mounted()) return;
    DIR *d = opendir("/sdcard/drawings");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!picco_draw_name_valid(e->d_name)) continue;
        char path[96];
        if (snprintf(path, sizeof(path), "/sdcard/drawings/%s",
                     e->d_name) >= (int)sizeof(path)) continue;
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) ||
            st.st_size != PICCO_DRAW_HEADER + PICCO_DRAW_BYTES) continue;
        int pos = 0;
        while (pos < s_draw_count &&
               strcmp(s_draw_names[pos], e->d_name) > 0) pos++;
        if (pos >= 9) continue;
        int last = s_draw_count < 9 ? s_draw_count : 8;
        for (int i = last; i > pos; i--)
            memcpy(s_draw_names[i], s_draw_names[i - 1], 64);
        strlcpy(s_draw_names[pos], e->d_name, 64);
        if (s_draw_count < 9) s_draw_count++;
    }
    closedir(d);
}
static void open_draw(void)
{
    if (!draw_ensure()) { toast("No memory for the drawing pad"); return; }
    s_draw_gallery = false;
    s_draw_last_x = -1;
    s_draw_clear_armed_until_us = 0;
    s_draw_load_armed[0] = '\0';
    enter_page(HUB_DRAW);
}
static void draw_save(void)
{
    if (!s_draw_bits) { toast("No memory for the drawing pad"); return; }
    if (picco_draw_ink_count(s_draw_bits) == 0) {
        toast("Draw something first");
        return;
    }
    if (!picco_sd_mounted()) { toast(picco_sd_unavailable_toast(picco_sd_state_now())); return; }
    mkdir("/sdcard/drawings", 0777);
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    /* Unique name: two saves in one second (or every save while the
     * clock is unset) used to collide on the timestamped name and
     * the FAT rename onto an existing file failed. */
    char path[128] = "", part[140];
    for (int k = 0; k < 1000 && !path[0]; k++) {
        char cand[128];
        int w = k == 0
            ? snprintf(cand, sizeof(cand),
                       "/sdcard/drawings/draw-%04d%02d%02d-%02d%02d%02d.pdr",
                       lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday,
                       lt.tm_hour, lt.tm_min, lt.tm_sec)
            : snprintf(cand, sizeof(cand),
                       "/sdcard/drawings/draw-%04d%02d%02d-%02d%02d%02d-%d.pdr",
                       lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday,
                       lt.tm_hour, lt.tm_min, lt.tm_sec, k + 1);
        if (w < 0 || w >= (int)sizeof(cand)) break;
        struct stat st;
        if (stat(cand, &st) != 0) strlcpy(path, cand, sizeof(path));
    }
    if (!path[0] ||
        snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part)) {
        toast("Couldn't save the drawing");
        return;
    }
    uint8_t *out = (uint8_t *)heap_caps_malloc(PICCO_DRAW_HEADER + PICCO_DRAW_BYTES,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!out) { toast("No memory to save"); return; }
    size_t n = picco_draw_serialize(s_draw_bits, out, PICCO_DRAW_HEADER + PICCO_DRAW_BYTES);
    FILE *f = n ? fopen(part, "wb") : nullptr;
    bool ok = f && fwrite(out, 1, n, f) == n;
    /* Checked fclose: a card-full failure at flush used to rename a
     * truncated .part in and still toast "Saved". */
    if (f) ok = fclose(f) == 0 && ok;
    free(out);
    if (ok && rename(part, path) == 0) {
        s_draw_dirty = false;
        toast("Saved! Dash loves it");
    } else { remove(part); toast("Couldn't save the drawing"); }
}
static void draw_load(const char *name)
{
    if (!s_draw_bits || !picco_draw_name_valid(name)) {
        toast("Couldn't open that drawing");
        return;
    }
    char path[96];
    if (snprintf(path, sizeof(path), "/sdcard/drawings/%s", name) >=
        (int)sizeof(path)) { toast("Couldn't open that drawing"); return; }
    FILE *f = fopen(path, "rb");
    if (!f) { toast("Couldn't open that drawing"); return; }
    /* One byte past the format: trailing junk is damage too. */
    uint8_t *buf = (uint8_t *)heap_caps_malloc(PICCO_DRAW_HEADER + PICCO_DRAW_BYTES + 1,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { fclose(f); toast("No memory to load"); return; }
    size_t got = fread(buf, 1, PICCO_DRAW_HEADER + PICCO_DRAW_BYTES + 1, f);
    bool read_ok = !ferror(f);
    fclose(f);
    if (read_ok && picco_draw_parse(buf, got, s_draw_bits)) {
        s_draw_gallery = false;
        s_draw_dirty = false;
        s_draw_last_x = -1;
        s_draw_load_armed[0] = '\0';
        toast("Loaded - keep drawing!");
    } else toast("That drawing file is damaged");
    free(buf);
    request_draw();
}
static void draw_action(int row)
{
    int64_t now = esp_timer_get_time();
    if (s_draw_gallery) {
        if (row >= 0 && row < s_draw_count) {
            /* Loading replaces the canvas: an unsaved drawing gets
             * the same two-tap protection as the delete buttons. */
            if (s_draw_dirty && s_draw_bits &&
                picco_draw_ink_count(s_draw_bits) > 0 &&
                !(strcmp(s_draw_load_armed, s_draw_names[row]) == 0 &&
                  now < s_draw_load_armed_until_us)) {
                strlcpy(s_draw_load_armed, s_draw_names[row],
                        sizeof(s_draw_load_armed));
                s_draw_load_armed_until_us = now + 4000000;
                toast("Tap again to load - unsaved drawing");
                request_draw();
                return;
            }
            draw_load(s_draw_names[row]);
        } else if (row == 9) {
            s_draw_gallery = false;
            s_draw_load_armed[0] = '\0';
            request_draw();
        }
        return;
    }
    if (row != 4) s_draw_clear_armed_until_us = 0;
    switch (row) {
    case 0: s_draw_pen = 1; s_draw_erase = false; break;
    case 1: s_draw_pen = 3; s_draw_erase = false; break;
    case 2: s_draw_pen = 7; s_draw_erase = false; break;
    case 3: s_draw_erase = !s_draw_erase; break;
    case 4:   /* Clear: two-tap, an accidental tap lost the drawing */
        if (!s_draw_bits || picco_draw_ink_count(s_draw_bits) == 0) {
            s_draw_dirty = false;
            toast("Already a fresh page");
        } else if (now >= s_draw_clear_armed_until_us) {
            s_draw_clear_armed_until_us = now + 4000000;
            toast("Tap again to clear drawing");
        } else {
            s_draw_clear_armed_until_us = 0;
            picco_draw_clear(s_draw_bits);
            s_draw_dirty = false;
            s_draw_last_x = -1;
            toast("Fresh page!");
        }
        break;
    case 5: draw_save(); break;
    case 6:
        draw_scan_gallery();
        s_draw_gallery = true;
        s_draw_load_armed[0] = '\0';
        break;
    default: return;
    }
    request_draw();
}
static void render_draw(Screen &screen)
{
    draw_header(screen, "Drawing Pad", true);
    auto &t = screen.frame().target();
    int ink = s_draw_bits ? picco_draw_ink_count(s_draw_bits) : 0;
    draw_dash_cute(screen, 24, 70, 5, ink > 4000 ? PET_HAPPY : PET_IDLE);
    char status[96], fit[96];
    snprintf(status, sizeof(status), "%s%s",
             ink == 0 ? "Draw something for dash!" :
             ink < 2000 ? "Dash is watching..." :
             ink < 8000 ? "Ooh, dash likes it!" : "A masterpiece, says dash",
             s_draw_dirty ? " - unsaved" : "");
    ellipsize_to(fit, sizeof(fit), FONT_M16, status, g_w - 120);
    draw_text(104, 84, FONT_M16, fit, Color::DarkGray);
    if (s_draw_gallery) {
        draw_text(24, 138, FONT_M14, "Saved drawings - newest first",
                  Color::DarkGray);
        if (s_draw_count == 0) {
            draw_text_centered(g_w / 2, 300, FONT_M20, "No saved drawings yet");
            draw_text_centered(g_w / 2, 340, FONT_M14,
                               "Draw on the pad and tap Save",
                               Color::DarkGray);
        }
        for (int i = 0; i < s_draw_count; i++) {
            Rect r{24, (int16_t)(170 + i * 56), (int16_t)(g_w - 48), 48};
            bool armed = s_draw_dirty && ink > 0 &&
                strcmp(s_draw_load_armed, s_draw_names[i]) == 0 &&
                esp_timer_get_time() < s_draw_load_armed_until_us;
            if (armed) t.fill(r, Paint::solid(Color::Black), 10);
            else t.stroke(r, Paint::solid(Color::Black), 2, 10);
            char name[64];
            ellipsize_to(name, sizeof(name), FONT_M16, s_draw_names[i],
                         g_w - 80);
            draw_text(40, 170 + i * 56 + 14, FONT_M16, name,
                      armed ? Color::White : Color::Black);
            screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
        }
        draw_button(screen, Rect{24, 700, 208, 56}, "Back to pad",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 9));
        return;
    }
    Rect canvas{DRAW_X, DRAW_Y, PICCO_DRAW_W, PICCO_DRAW_H};
    t.fill(canvas, Paint::solid(Color::White));
    if (s_draw_bits) {
        freeink::ui::BitmapRef bmp;
        bmp.data = s_draw_bits;
        bmp.width = PICCO_DRAW_W;
        bmp.height = PICCO_DRAW_H;
        bmp.format = freeink::ui::BitmapFormat::BW1;
        bmp.progmem = false;
        t.bitmap(canvas, bmp, freeink::ui::BitmapMode::Stretch);
    }
    t.stroke(canvas, Paint::solid(Color::Black), 2, 0);
    bool clear_armed = esp_timer_get_time() < s_draw_clear_armed_until_us;
    const char *const BTN[7] = {"Thin", "Pen", "Fat", "Erase",
                                clear_armed ? "Again" : "Clear",
                                "Save", "Gallery"};
    for (int i = 0; i < 7; i++) {
        int bw = (g_w - 48 - 6 * 8) / 7;
        Rect r{(int16_t)(24 + i * (bw + 8)), 692, (int16_t)bw, 56};
        bool on = (i == 0 && s_draw_pen == 1 && !s_draw_erase) ||
                  (i == 1 && s_draw_pen == 3 && !s_draw_erase) ||
                  (i == 2 && s_draw_pen == 7 && !s_draw_erase) ||
                  (i == 3 && s_draw_erase) ||
                  (i == 4 && clear_armed) ||
                  (i == 5 && s_draw_dirty);
        draw_button(screen, r, BTN[i],
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i), on);
    }
}
static bool hub_wants_drag_impl(void)
{
    if (!s_active) return false;
    if (s_page == HUB_DRAW && !s_draw_gallery) return true;
    /* Zoomed manga/comic: drag pans the panel (Harry). */
    if (s_page == HUB_COMICS && s_comic_zoom && !s_quick) return true;
    return s_page == HUB_MANGA_READ && s_manga_zoom && !s_rmenu && !s_quick;
}
static void hub_drag_impl(int x, int y, bool down)
{
    if (s_page == HUB_COMICS && s_comic_zoom) {
        static int sx = -1, sy = -1, lx = 0, ly = 0;
        static int64_t last_tap_us = 0;
        if (down && sx < 0) { sx = lx = x; sy = ly = y; return; }
        if (down) {
            picco_qol_zoom_pan(&s_comic_zoom_cx, &s_comic_zoom_cy,
                               x - lx, y - ly, COMIC_W, COMIC_H);
            lx = x; ly = y;
            return;
        }
        int moved = abs(x - sx) + abs(y - sy);
        sx = -1;
        if (moved < 24) {   /* tap: double-tap zooms back out */
            int64_t now = esp_timer_get_time();
            if (now - last_tap_us < 700000) {
                last_tap_us = 0;
                s_comic_zoom = false;
                if (!start_comic_job(0, 1, true)) s_comic_zoom = true;
            } else last_tap_us = now;
            return;
        }
        start_comic_job(0, 1, true);   /* render the panned window */
        return;
    }
    if (s_page == HUB_MANGA_READ && s_manga_zoom) {
        static int sx = -1, sy = -1, lx = 0, ly = 0;
        static int64_t last_tap_us = 0;
        if (down && sx < 0) { sx = lx = x; sy = ly = y; return; }
        if (down) {
            picco_qol_zoom_pan(&s_zoom_cx, &s_zoom_cy, x - lx, y - ly, g_w, g_h);
            lx = x; ly = y;
            return;   /* render on release: e-ink can't chase the finger */
        }
        int moved = abs(x - sx) + abs(y - sy);
        sx = -1;
        if (moved < 24) {   /* a tap: double-tap zooms back out */
            int64_t now = esp_timer_get_time();
            if (now - last_tap_us < 700000) {
                last_tap_us = 0;
                s_manga_zoom = false;
                zoom_remember_series();
                show_manga_page(picco_manga_current_page());
                toast("Fit page");
            } else last_tap_us = now;
            return;
        }
        show_manga_page(picco_manga_current_page());
        return;
    }
    if (s_page != HUB_DRAW || s_draw_gallery || !s_draw_bits) return;
    int cx = x - DRAW_X, cy = y - DRAW_Y;
    if (!down) { s_draw_last_x = -1; return; }
    if (cx < 0 || cy < 0 || cx >= PICCO_DRAW_W || cy >= PICCO_DRAW_H) {
        s_draw_last_x = -1;
        return;
    }
    if (s_draw_last_x >= 0)
        picco_draw_line(s_draw_bits, s_draw_last_x, s_draw_last_y, cx, cy,
                        s_draw_pen, !s_draw_erase);
    else
        picco_draw_stamp(s_draw_bits, cx, cy, s_draw_pen, !s_draw_erase);
    s_draw_last_x = cx;
    s_draw_last_y = cy;
    s_draw_dirty = true;
    s_draw_clear_armed_until_us = 0;
    request_draw();
}
/* Photo-frame sleep: cycle saved drawings (then photos) by time slot
 * so quiet wakes advance the frame. False = nothing to show. */
static bool draw_photo_frame(Screen &screen, time_t now)
{
    if (!picco_sd_mounted()) return false;
    /* The sleep screen redraws every ~10 s while sync/OTA runs:
     * rescanning the folder (a stat per drawing) and re-reading
     * the framed file each time fought the sync for the card.
     * Scan at most once a minute; keep the framed pixels. */
    static int64_t scan_us = 0;
    static char framed_name[64] = "";
    static int64_t framed_mtime = 0;
    /* Throttle even an empty gallery: rescanning on every sleep
     * redraw fought the sync for the card. scan_us 0 = never. */
    if (!scan_us || esp_timer_get_time() - scan_us >= 60000000LL) {
        draw_scan_gallery();
        scan_us = esp_timer_get_time();
    }
    if (s_draw_count == 0) { framed_name[0] = '\0'; return false; }
    /* Its own canvas: parsing into s_draw_bits used to destroy an
     * unsaved drawing in RAM every time the sleep frame showed. */
    static uint8_t *frame_bits;
    if (!frame_bits)
        frame_bits = (uint8_t *)heap_caps_calloc(
            1, PICCO_DRAW_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!frame_bits) { framed_name[0] = '\0'; return false; }
    int idx = picco_lock_slot_index((int64_t)now, 900, s_draw_count);
    /* Same name, replaced file (USB/sync): mtime catches it, the
     * name alone showed the old drawing indefinitely. */
    bool ok = false;
    if (framed_name[0] && strcmp(framed_name, s_draw_names[idx]) == 0) {
        char path[96];
        struct stat st;
        ok = snprintf(path, sizeof(path), "/sdcard/drawings/%s",
                      framed_name) < (int)sizeof(path) &&
             stat(path, &st) == 0 && (int64_t)st.st_mtime == framed_mtime;
    }
    /* All damaged: don't re-read every file on every redraw.
     * Retry after a minute, or sooner if the gallery changed. */
    static int64_t frame_fail_us = 0;
    static uint32_t frame_fail_sig = 0;
    uint32_t sig = (uint32_t)s_draw_count;
    for (int i = 0; i < s_draw_count; i++)
        sig = sig * 31u + picco_news_hash(s_draw_names[i]);
    if (!ok && frame_fail_us && sig == frame_fail_sig &&
        esp_timer_get_time() - frame_fail_us < 60000000LL)
        return false;
    /* One damaged file must not blank the frame: try the rest. */
    for (int k = 0; k < s_draw_count && !ok; k++) {
        const char *name = s_draw_names[(idx + k) % s_draw_count];
        char path[96];
        if (snprintf(path, sizeof(path), "/sdcard/drawings/%s", name) >=
            (int)sizeof(path)) continue;
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        uint8_t *buf = (uint8_t *)heap_caps_malloc(
            PICCO_DRAW_HEADER + PICCO_DRAW_BYTES + 1,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        size_t got = buf ? fread(buf, 1,
                                 PICCO_DRAW_HEADER + PICCO_DRAW_BYTES + 1,
                                 f) : 0;
        bool read_ok = buf && !ferror(f);
        fclose(f);
        ok = read_ok && picco_draw_parse(buf, got, frame_bits);
        if (ok) {
            strlcpy(framed_name, name, sizeof(framed_name));
            struct stat st;
            framed_mtime = stat(path, &st) == 0 ? (int64_t)st.st_mtime : 0;
        }
        free(buf);
    }
    if (!ok) {
        framed_name[0] = '\0';
        frame_fail_us = esp_timer_get_time();
        frame_fail_sig = sig;
        return false;
    }
    frame_fail_us = 0;
    auto &t = screen.frame().target();
    freeink::ui::BitmapRef bmp;
    bmp.data = frame_bits;
    bmp.width = PICCO_DRAW_W;
    bmp.height = PICCO_DRAW_H;
    bmp.format = freeink::ui::BitmapFormat::BW1;
    bmp.progmem = false;
    Rect r{(int16_t)((g_w - PICCO_DRAW_W) / 2), 90, PICCO_DRAW_W, PICCO_DRAW_H};
    t.bitmap(r, bmp, freeink::ui::BitmapMode::Stretch);
    t.stroke(r, Paint::solid(Color::Black), 2, 0);
    draw_dash_cute(screen, 24, 640, 6, PET_DREAM);
    draw_text(120, 660, FONT_M16, "Your drawing, framed by dash", Color::DarkGray);
    return true;
}

/* ─── Pomodoro: 25/5 focus timer with cute dash ─────────────────────
 * Logic in picco_focus.c; this page owns rendering, the tick, XP and
 * the day streak (NVS). Side buttons pause/resume (handle_key
 * bypass, like the games). ROW_BASE rows, zero new handler ids. */
static picco_pomo_t s_pomo;
static int s_timer_mode = 0;   /* Timer hub tabs: 0 Timer, 1 Stopwatch, 2 Focus */
static bool s_pomo_loaded = false;
static int s_pomo_streak = 0;
static uint32_t s_pomo_last_day = 0;
static int64_t s_pomo_last_us = 0;
static int s_pomo_shown_s = -1;

static void pomo_load(void)
{
    if (s_pomo_loaded) return;
    s_pomo_loaded = true;
    picco_pomo_init(&s_pomo);
    nvs_handle_t h;
    if (nvs_open("picco_cfg", NVS_READONLY, &h) == ESP_OK) {
        int32_t v = 0;
        if (nvs_get_i32(h, "pomo_streak", &v) == ESP_OK)
            s_pomo_streak = v < 0 ? 0 : v > 36500 ? 36500 : (int)v;
        if (nvs_get_u32(h, "pomo_day", &s_pomo_last_day) == ESP_OK) {
            uint32_t y = s_pomo_last_day / 10000;
            uint32_t m = s_pomo_last_day / 100 % 100;
            uint32_t d = s_pomo_last_day % 100;
            if (y < 2025 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31)
                s_pomo_last_day = 0;   /* corrupt day would freeze the streak */
        }
        nvs_close(h);
    }
}
static void pomo_save(void)
{
    nvs_handle_t h;
    if (nvs_open("picco_cfg", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_i32(h, "pomo_streak", s_pomo_streak) != ESP_OK ||
        nvs_set_u32(h, "pomo_day", s_pomo_last_day) != ESP_OK ||
        nvs_commit(h) != ESP_OK)
        ESP_LOGW("picco.hub", "pomo streak save failed");
    nvs_close(h);
}
static void open_pomo(void)
{
    pomo_load();
    /* A running Focus keeps counting while you're elsewhere (like
     * Timer/Stopwatch); reopening must not discard the away time. */
    if (!s_pomo.running || !s_pomo_last_us)
        s_pomo_last_us = esp_timer_get_time();
    s_pomo_shown_s = -1;
    s_timer_left_drawn = -1;
    enter_page(HUB_POMO);
}
static void pomo_action(int row)
{
    pomo_load();
    if (row >= 0 && row <= 2) {
        s_timer_mode = row;
        s_timer_left_drawn = -1;
        s_pomo_shown_s = -1;
        request_draw();
        return;
    }
    if (s_timer_mode == 0) {   /* Timer */
        static const int PRESETS[6] = {5, 10, 15, 25, 45, 60};
        if (row >= 5 && row <= 10) s_timer_min = PRESETS[row - 5];
        else if (row == 3) {
            if (s_timer_end_us) s_timer_end_us = 0;
            else s_timer_end_us = esp_timer_get_time() +
                                  (int64_t)timer_min_clamped() * 60 * 1000000;
            s_timer_left_drawn = -1;
        } else if (row == 4) { s_timer_end_us = 0; s_timer_left_drawn = -1; }
    } else if (s_timer_mode == 1) {   /* Stopwatch */
        if (row == 3) {
            if (s_sw_start_us) { s_sw_accum_us = stopwatch_us(); s_sw_start_us = 0; }
            else s_sw_start_us = esp_timer_get_time();
        } else if (row == 4) {
            if (s_sw_start_us && s_sw_lap_n < 6)
                s_sw_laps[s_sw_lap_n++] = stopwatch_us();
            else if (s_sw_start_us) toast("Lap list full - Reset clears");
        } else if (row == 5) {
            s_sw_start_us = 0; s_sw_accum_us = 0; s_sw_lap_n = 0;
        }
        s_timer_left_drawn = -1;
    } else {   /* Focus (Pomodoro) */
        if (row == 3) {
            bool running = picco_pomo_toggle(&s_pomo);
            s_pomo_last_us = esp_timer_get_time();
            toast(running ? (s_pomo.phase == PICCO_POMO_BREAK
                                 ? "Break time - dash stretches"
                                 : "Focus! Dash is with you")
                          : "Paused - dash waits");
        } else if (row == 4) {
            picco_pomo_reset(&s_pomo);
            toast("Reset - fresh tomato");
        }
    }
    request_draw();
}
static bool pomo_tick(void)
{
    if (!s_pomo.running) return false;
    int64_t now = esp_timer_get_time();
    int elapsed = (int)((now - s_pomo_last_us) / 1000000);
    if (elapsed <= 0) return false;
    s_pomo_last_us += (int64_t)elapsed * 1000000;
    int ev = picco_pomo_tick(&s_pomo, elapsed);
    if (ev == 1) {   /* focus done: XP + streak */
        dash_award_xp(picco_pomo_xp(s_pomo.cycles));
        uint32_t today = today_ymd();
        if (today && today != s_pomo_last_day) {
            struct tm lt = {};
            time_t t = time(nullptr) - 86400;
            localtime_r(&t, &lt);
            uint32_t yday = (uint32_t)((lt.tm_year + 1900) * 10000 +
                                       (lt.tm_mon + 1) * 100 + lt.tm_mday);
            s_pomo_streak = (s_pomo_last_day == yday && s_pomo_streak < 36500)
                                ? s_pomo_streak + 1 : 1;
            s_pomo_last_day = today;
            pomo_save();
        }
        toast("Focus done! Break with dash");
    } else if (ev == 2) {
        toast("Break over - focus again?");
    }
    /* Advance wherever Harry is; only repaint when the Focus clock
     * is actually on screen (not every second over a book). A phase
     * change toasts, and that toast does repaint. */
    bool visible = s_page == HUB_POMO && s_timer_mode == 2;
    if (s_pomo.remaining_s != s_pomo_shown_s) {
        s_pomo_shown_s = s_pomo.remaining_s;
        if (visible) { request_draw(); return true; }
    }
    return ev != 0;
}
static void render_pomo(Screen &screen)
{
    pomo_load();
    /* Running timer/stopwatch: full-screen sideways clock, tap stops. */
    if (s_timer_mode == 0 && s_timer_end_us) {
        screen.frame().target().fill(Rect{0, 0, (int16_t)g_w, (int16_t)g_h},
                                     Paint::solid(Color::White));
        draw_fullscreen_time(screen, timer_left_s(), "Tap to stop");
        screen.frame().hit(Rect{0, 0, (int16_t)g_w, (int16_t)g_h},
                           (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 3));
        return;
    }
    if (s_timer_mode == 1 && s_sw_start_us) {
        screen.frame().target().fill(Rect{0, 0, (int16_t)g_w, (int16_t)g_h},
                                     Paint::solid(Color::White));
        draw_fullscreen_time(screen, (int)(stopwatch_us() / 1000000),
                             "Tap to pause");
        screen.frame().hit(Rect{0, 0, (int16_t)g_w, (int16_t)g_h},
                           (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 3));
        return;
    }
    draw_header(screen, "Timer", true);
    auto &t = screen.frame().target();
    {
        static const char *TABS[3] = {"Timer", "Stopwatch", "Focus"};
        const int tw = (g_w - 28 - 16) / 3;
        for (int i = 0; i < 3; i++)
            draw_button(screen, Rect{(int16_t)(14 + i * (tw + 8)), 66,
                                     (int16_t)tw, 52},
                        TABS[i], (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i),
                        s_timer_mode == i);
    }
    if (s_timer_mode == 0) {
        char big[16];
        snprintf(big, sizeof(big), "%d:00", timer_min_clamped());
        draw_text_centered(g_w / 2, 170, FONT_M48, big);
        draw_text_centered(g_w / 2, 240, FONT_M16, "minutes", Color::DarkGray);
        static const int PRESETS[6] = {5, 10, 15, 25, 45, 60};
        const int pw = (g_w - 28 - 5 * 8) / 6;
        for (int i = 0; i < 6; i++) {
            char lbl[8];
            snprintf(lbl, sizeof(lbl), "%d", PRESETS[i]);
            draw_button(screen, Rect{(int16_t)(14 + i * (pw + 8)), 300,
                                     (int16_t)pw, 56}, lbl,
                        (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 5 + i),
                        s_timer_min == PRESETS[i]);
        }
        draw_button(screen, Rect{24, 400, (int16_t)(g_w - 48), 72}, "Start",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 3), true);
        draw_dash_cute(screen, g_w / 2 - 50, 520, 10, PET_IDLE);
        draw_text_centered(g_w / 2, g_h - 72, FONT_M14,
                           "Side button: start / stop", Color::DarkGray);
        draw_text_centered(g_w / 2, g_h - 40, FONT_M14,
                           "Hold the Picco sideways while it runs",
                           Color::DarkGray);
        return;
    }
    if (s_timer_mode == 1) {
        int64_t us = stopwatch_us();
        int secs = (int)(us / 1000000);
        char big[24];
        snprintf(big, sizeof(big), "%d:%02d:%02d.%d", secs / 3600,
                 (secs / 60) % 60, secs % 60, (int)(us / 100000 % 10));
        draw_text_centered(g_w / 2, 180, FONT_M48, big);
        const int bw = (g_w - 28 - 16) / 3;
        draw_button(screen, Rect{14, 290, (int16_t)bw, 64},
                    us ? "Resume" : "Start",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 3), true);
        draw_button(screen, Rect{(int16_t)(14 + bw + 8), 290, (int16_t)bw, 64},
                    "Lap", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 4));
        draw_button(screen, Rect{(int16_t)(14 + 2 * (bw + 8)), 290,
                                 (int16_t)bw, 64}, "Reset",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 5));
        for (int i = 0; i < s_sw_lap_n; ++i) {
            int ls = (int)(s_sw_laps[i] / 1000000);
            char lap[40];
            snprintf(lap, sizeof(lap), "Lap %d    %d:%02d:%02d.%d", i + 1,
                     ls / 3600, (ls / 60) % 60, ls % 60,
                     (int)(s_sw_laps[i] / 100000 % 10));
            draw_text(40, 400 + i * 44, FONT_M20, lap);
        }
        draw_text_centered(g_w / 2, g_h - 40, FONT_M14,
                           s_sw_lap_n >= 6 ? "Lap list full - Reset clears"
                           : us ? "Resume, then Lap while it runs"
                                : "Side button: start / pause",
                           Color::DarkGray);
        return;
    }
    bool focus = s_pomo.phase == PICCO_POMO_FOCUS;
    bool brk = s_pomo.phase == PICCO_POMO_BREAK;
    draw_dash_cute(screen, g_w / 2 - 60, 140, 10,
                   brk ? PET_HAPPY : focus && s_pomo.running ? PET_THINK
                                                             : PET_IDLE);
    draw_text_centered(g_w / 2, 286, FONT_M28,
                       brk ? "Break" : focus ? "Focus" : "Ready?");
    int shown_s = s_pomo.remaining_s < 0 ? 0
                  : s_pomo.remaining_s > 3599 ? 3599 : s_pomo.remaining_s;
    char clock[16];
    snprintf(clock, sizeof(clock), "%d:%02d", shown_s / 60, shown_s % 60);
    draw_text_centered(g_w / 2, 330, FONT_M48, clock);
    /* Progress bar for this phase. */
    int total = brk ? (s_pomo.cycles % 4 == 0 && s_pomo.cycles > 0
                           ? PICCO_POMO_LONG_BREAK_S : PICCO_POMO_BREAK_S)
                    : PICCO_POMO_FOCUS_S;
    int done = total - shown_s;
    if (done < 0) done = 0;
    if (done > total) done = total;
    Rect bar{40, 412, (int16_t)(g_w - 80), 18};
    t.stroke(bar, Paint::solid(Color::Black), 2, 9);
    if (done > 0)
        t.fill(Rect{bar.x, bar.y, (int16_t)(bar.width * done / total), 18},
               Paint::solid(Color::Black), 9);
    char line[80];
    snprintf(line, sizeof(line), "Tomatoes: %d   Streak: %d day%s",
             s_pomo.cycles, s_pomo_streak, s_pomo_streak == 1 ? "" : "s");
    draw_text_centered(g_w / 2, 448, FONT_M16, line, Color::DarkGray);
    draw_text_centered(g_w / 2, 476, FONT_M14,
                       "25 focus / 5 break - side buttons pause",
                       Color::DarkGray);
    draw_button(screen, Rect{24, 530, (int16_t)(g_w - 48), 72},
                s_pomo.phase == PICCO_POMO_IDLE ? "Start focus"
                : s_pomo.running ? "Pause" : "Resume",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 3), true);
    draw_button(screen, Rect{24, 618, (int16_t)(g_w - 48), 60}, "Reset",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 4));
}

/* ─── Highlights: quote shelf ───────────────────────────────────────
 * Reader menu "* Highlight page" saves this page's opening lines to
 * /sdcard/.picco_state/highlights.txt (and a USB-visible copy at
 * /sdcard/Highlights.txt); sync POSTs it to Drive Picco/highlights.txt.
 * This page lists them newest first, tap deletes (two-tap). */
#define HIGHLIGHTS_FILE "/sdcard/.picco_state/highlights.txt"
static char s_hl_lines[10][192];
static int s_hl_count = 0;
static int s_hl_total = 0;
static int s_hl_offset = 0;    /* from the newest */
static int s_hl_del_arm = -1;  /* row armed for delete */
static int64_t s_hl_del_arm_until_us = 0;

static void highlight_current_page(void)
{
    if (!picco_sd_mounted()) { toast(picco_sd_unavailable_toast(picco_sd_state_now())); return; }
    size_t off = 0, total = 0;
    const char *txt = picco_reader_page_text(&off, &total);
    char quote[280];
    if (!txt || picco_highlight_clean(txt, quote, sizeof(quote)) < 12) {
        toast("Nothing to highlight on this page");
        return;
    }
    char title[64];
    name_without_ext(picco_reader_title(), title, sizeof(title));
    int pct = total > 0 ? (int)(off * 100 / total) : -1;
    char rec[400];
    if (!picco_highlight_format(title, pct, quote, rec, sizeof(rec))) {
        toast("Couldn't save highlight");
        return;
    }
    mkdir("/sdcard/.picco_state", 0775);
    /* Same page tapped twice used to append the same record twice. */
    {
        FILE *f = fopen(HIGHLIGHTS_FILE, "rb");
        char line[400];
        bool dup = false;
        if (f) {
            while (fgets(line, sizeof(line), f)) {
                line[strcspn(line, "\r\n")] = '\0';
                if (strcmp(line, rec) == 0) { dup = true; break; }
            }
            fclose(f);
        }
        if (dup) {
            s_rmenu = false;
            toast("Already highlighted");
            request_draw();
            return;
        }
    }
    /* Checked append: buffered fprintf + unchecked fclose claimed
     * success on a full card and left a truncated record behind. */
    bool ok = false;
    FILE *f = fopen(HIGHLIGHTS_FILE, "ab");
    if (f) {
        ok = fprintf(f, "%s\n", rec) >= 0;
        if (fclose(f) != 0) ok = false;
    }
    if (ok) {   /* USB-visible copy, best effort */
        FILE *u = fopen("/sdcard/Highlights.txt", "ab");
        if (u) {
            if (fprintf(u, "%s\n", rec) < 0) { /* primary is authoritative */ }
            fclose(u);
        }
    }
    s_rmenu = false;
    toast(ok ? "Highlighted! In Apps > Highlights" : "Couldn't save highlight");
    request_draw();
}

/* One logical line into buf (newline stripped). An over-long line
 * is consumed whole and reported truncated, so its tail can never
 * parse as a second record (count/delete indices stay aligned).
 * Returns false at EOF with nothing read. */
static bool hl_read_line(FILE *f, char *buf, size_t cap, bool *truncated)
{
    *truncated = false;
    if (!fgets(buf, (int)cap, f)) return false;
    size_t len = strlen(buf);
    if (len && buf[len - 1] == '\n') {
        buf[--len] = '\0';
        if (len && buf[len - 1] == '\r') buf[--len] = '\0';
        return true;
    }
    if (feof(f)) return true;   /* last line, no newline */
    *truncated = true;
    int ch;
    while ((ch = fgetc(f)) != EOF && ch != '\n') { }
    return true;
}
static bool hl_blank(const char *line)
{
    for (; *line; line++)
        if (*line != ' ' && *line != '\t' && *line != '\r') return false;
    return true;
}

/* Load a window of highlights, newest first. */
static void highlights_load(void)
{
    s_hl_count = 0;
    s_hl_total = 0;
    s_hl_del_arm = -1;
    s_hl_del_arm_until_us = 0;
    FILE *f = fopen(HIGHLIGHTS_FILE, "rb");
    if (!f) return;
    /* Count, then read the window [total-offset-10, total-offset). */
    char line[400];
    bool trunc;
    while (hl_read_line(f, line, sizeof(line), &trunc))
        if (!hl_blank(line)) s_hl_total++;
    /* Clamp to the last page (deleting its last row used to bounce
     * back to the newest page). */
    if (s_hl_total == 0) s_hl_offset = 0;
    else if (s_hl_offset >= s_hl_total)
        s_hl_offset = (s_hl_total - 1) / 10 * 10;
    if (s_hl_offset < 0) s_hl_offset = 0;
    int want_from = s_hl_total - s_hl_offset - 10;
    if (want_from < 0) want_from = 0;
    rewind(f);
    int idx = 0;
    char keep[10][192];
    int kept = 0;
    while (hl_read_line(f, line, sizeof(line), &trunc)) {
        if (hl_blank(line)) continue;
        if (idx >= want_from && kept < 10) {
            /* Display copy: ellipsize by width, UTF-8-safe, instead
             * of a byte chop that split CJK into tofu. */
            ellipsize_to(keep[kept], sizeof(keep[0]), FONT_M14, line,
                         (g_w - 28 - 24) * 2);   /* rows wrap to 2 lines */
            kept++;
        }
        idx++;
        if (idx >= s_hl_total - s_hl_offset) break;
    }
    fclose(f);
    for (int i = 0; i < kept; i++)
        strlcpy(s_hl_lines[i], keep[kept - 1 - i], sizeof(s_hl_lines[0]));
    s_hl_count = kept;
}

/* ─── Reading stats + battery ETA + undo delete (Harry QOL) ─────── */
static uint32_t s_pages_today = 0, s_pages_total = 0;
static int32_t s_pages_day = 0;
static bool s_stats_loaded = false, s_stats_dirty = false;
/* Local calendar day (Harry's midnight, not UTC's 4 p.m. flip);
 * 0 while the clock is unset. */
static int32_t stats_today_day(void)
{
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    if (lt.tm_year + 1900 < 2025) return 0;
    return (int32_t)picco_lock_local_day((int64_t)now, lt.tm_hour,
                                         lt.tm_min, lt.tm_sec);
}
static void stats_roll_day(void)
{
    int32_t today = stats_today_day();
    if (picco_stats_roll_day(s_pages_day, today, today > 0)) {
        s_pages_today = 0;
        s_pages_day = today;
        s_stats_dirty = true;
    }
}
static void stats_load(void)
{
    if (s_stats_loaded) return;   /* reopening Stats must not reload
                                   * stale NVS over unsaved turns */
    s_stats_loaded = true;
    nvs_handle_t h;
    if (nvs_open("picco_stats", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, "today", &s_pages_today);
        nvs_get_u32(h, "total", &s_pages_total);
        nvs_get_i32(h, "day", &s_pages_day);
        nvs_close(h);
    }
    picco_stats_sanitize(&s_pages_today, &s_pages_total);
    stats_roll_day();
}
static void stats_save(void)
{
    nvs_handle_t h;
    if (nvs_open("picco_stats", NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW("picco.hub", "stats save failed (open)");
        return;
    }
    bool ok = nvs_set_u32(h, "today", s_pages_today) == ESP_OK;
    ok = ok && nvs_set_u32(h, "total", s_pages_total) == ESP_OK;
    ok = ok && nvs_set_i32(h, "day", s_pages_day) == ESP_OK;
    ok = ok && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (ok) s_stats_dirty = false;
    else ESP_LOGW("picco.hub", "stats save failed");
}
static void stats_flush_if_dirty(void)
{
    if (s_stats_loaded && s_stats_dirty) stats_save();
}
static void note_page_turn(void)
{
    stats_load();
    stats_roll_day();   /* crossed local midnight mid-book */
    s_pages_today = picco_stats_bump(s_pages_today);
    s_pages_total = picco_stats_bump(s_pages_total);
    s_stats_dirty = true;
    if (s_pages_total % 10 == 0) stats_save();   /* NVS wear: every 10 */
    /* Crash recovery same page: resume state refreshed on turns too,
     * throttled to 30 s (reader .pos/.mpos save every turn already). */
    static int64_t s_state_us = 0;
    int64_t now = esp_timer_get_time();
    if (now - s_state_us > 30000000LL) { s_state_us = now; save_ui_state(); }
}
static char s_stats_note[256] = "";
static void stats_action(int row)
{
    if (!picco_sd_mounted()) { toast("SD card is out"); return; }
    if (row == 0) {   /* undo delete: restore newest trash file */
        DIR *d = opendir("/sdcard/trash");
        struct dirent *e;
        char newest[256] = "";
        int64_t best = 0;
        if (d) {
            while ((e = readdir(d)) != NULL) {
                if (e->d_name[0] == '.') continue;
                /* Only names we wrote restore: a foreign file in
                 * trash must never land in a library, and a name
                 * too long to hold whole would rename the wrong
                 * file. Newest by deletion epoch in the name. */
                if (strlen(e->d_name) >= sizeof(newest)) continue;
                char lib[16];
                const char *rest = nullptr;
                int64_t epoch = 0;
                if (!picco_stats_trash_parse(e->d_name, lib, sizeof(lib),
                                             &rest, &epoch))
                    continue;
                if (epoch > best) {
                    best = epoch;
                    strlcpy(newest, e->d_name, sizeof(newest));
                }
            }
            closedir(d);
        }
        if (!newest[0]) { toast("Trash is empty"); return; }
        char lib[16];
        const char *rest = nullptr;
        if (!picco_stats_trash_parse(newest, lib, sizeof(lib), &rest, nullptr)) {
            toast("Trash is empty");
            return;
        }
        char from[320], to[320], rel[320], dir[64];
        if (snprintf(from, sizeof(from), "/sdcard/trash/%s", newest) >= (int)sizeof(from) ||
            snprintf(to, sizeof(to), "/sdcard/%s/%s", lib, rest) >= (int)sizeof(to) ||
            snprintf(rel, sizeof(rel), "%s/%s", lib, rest) >= (int)sizeof(rel)) {
            toast("Name too long to restore");
            return;
        }
        struct stat st;
        if (stat(to, &st) == 0) {
            toast("Already there - not restored");
            return;
        }
        snprintf(dir, sizeof(dir), "/sdcard/%s", lib);
        mkdir(dir, 0777);   /* library folder may have been removed */
        if (rename(from, to) == 0) {
            picco_undelete(rel);   /* else sync re-deletes it */
            char msg[128];
            snprintf(msg, sizeof(msg), "Restored %.100s", rest);
            trim_utf8_tail(msg);
            toast(msg);
        }
        else toast("Restore failed");
        request_draw();
    } else if (row == 1) {   /* duplicate + broken finder (bounded scan) */
        /* Duplicate chapters: same parsed series+vol+chapter twice.
         * Broken: zero-byte or .part leftovers. Books/manga only,
         * first 384 files, names only — report, never auto-delete. */
        char (*paths)[160] = (char (*)[160])heap_caps_malloc(384 * 160, MALLOC_CAP_SPIRAM);
        picco_manga_order_t *keys = (picco_manga_order_t *)heap_caps_malloc(
            384 * sizeof(picco_manga_order_t), MALLOC_CAP_SPIRAM);
        if (!paths || !keys) {
            free(paths); free(keys);
            toast("Out of memory");
            return;
        }
        int n = 0, skipped = 0;
        bool capped = false;
        const char *roots[2] = {"/sdcard/manga", "/sdcard/books"};
        for (int r = 0; r < 2; r++) {
            DIR *d = opendir(roots[r]);
            if (!d) continue;
            struct dirent *e;
            while ((e = readdir(d)) != NULL) {
                if (e->d_name[0] == '.') continue;
                if (n >= 384) { capped = true; break; }
                /* Whole path or skip: a clipped path stats/keys
                 * the wrong item. */
                if (snprintf(paths[n], 160, "%s/%s", roots[r], e->d_name) >= 160) {
                    skipped++;
                    continue;
                }
                n++;
            }
            closedir(d);
        }
        for (int i = 0; i < n; i++) picco_manga_order_key(paths[i], &keys[i]);
        int dup = 0, broken = 0;
        char first_dup[64] = "", first_bad[64] = "";
        for (int i = 0; i < n; i++) {
            struct stat st;
            const char *base = strrchr(paths[i], '/');
            base = base ? base + 1 : paths[i];
            size_t ln = strlen(base);
            bool is_part = ln > 5 && strcasecmp(base + ln - 5, ".part") == 0;
            if (stat(paths[i], &st) == 0 && S_ISREG(st.st_mode) &&
                (st.st_size == 0 || is_part)) {
                broken++;
                if (!first_bad[0]) {
                    strlcpy(first_bad, base, sizeof(first_bad));
                    trim_utf8_tail(first_bad);
                }
            }
            if (keys[i].chap_x100 < 0 || !keys[i].series[0]) continue;
            for (int j = i + 1; j < n; j++) {
                if (keys[i].chap_x100 == keys[j].chap_x100 &&
                    keys[i].vol_x100 == keys[j].vol_x100 &&
                    strcasecmp(keys[i].series, keys[j].series) == 0) {
                    dup++;
                    if (!first_dup[0]) {
                        strlcpy(first_dup, base, sizeof(first_dup));
                        trim_utf8_tail(first_dup);
                    }
                    break;
                }
            }
        }
        free(paths);
        free(keys);
        snprintf(s_stats_note, sizeof(s_stats_note),
                 "Scanned %d%s top-level items. Duplicates: %d%s%s. Broken/empty/.part: %d%s%s.%s Nothing deleted.",
                 n, capped ? " (first 384)" : "", dup, dup ? " e.g. " : "",
                 first_dup, broken, broken ? " e.g. " : "", first_bad,
                 skipped ? " Long names skipped." : "");
        request_draw();
    }
}
static void open_stats(void)
{
    stats_load();
    stats_roll_day();   /* opened after local midnight: today is new */
    s_stats_note[0] = '\0';
    enter_page(HUB_STATS);
}
static void render_stats(Screen &screen)
{
    draw_header(screen, "Reading stats", true);
    draw_dash_cute(screen, 24, 84, 6, pet_mood());
    char line[96];
    int y = 96;
    snprintf(line, sizeof(line), "Pages today: %u", (unsigned)s_pages_today);
    draw_text(140, y, FONT_M20, line); y += 36;
    snprintf(line, sizeof(line), "Pages all time: %u", (unsigned)s_pages_total);
    draw_text(140, y, FONT_M20, line); y += 36;
    snprintf(line, sizeof(line), "Streak: %d day%s", effective_streak(),
             effective_streak() == 1 ? "" : "s");
    draw_text(140, y, FONT_M20, line); y += 48;
    if (s_doc_path[0]) {
        char nm[48];
        name_without_ext(s_doc_title, nm, sizeof(nm));
        trim_utf8_tail(nm);   /* byte cut must not split CJK */
        if (s_doc_pct >= 0)
            snprintf(line, sizeof(line), "Now: %s - %d%%", nm,
                     s_doc_pct > 100 ? 100 : s_doc_pct);
        else
            snprintf(line, sizeof(line), "Now: %s", nm);
        draw_wrapped(24, y, g_w - 48, FONT_M16, line, 2, 4, false); y += 52;
        if (s_doc_left_chars > 0 && !s_doc_manga) {
            int mins = (s_doc_left_chars + 899) / 900;   /* ~900 chars/min */
            if (mins < 60)
                snprintf(line, sizeof(line), "About %dm left in this book", mins);
            else
                snprintf(line, sizeof(line), "About %dh %02dm left in this book",
                         mins / 60, mins % 60);
            draw_text(24, y, FONT_M16, line, Color::DarkGray); y += 36;
        }
    }
    muse_power_t pw = muse_state_power();
    int pct = pw.battery_pct > 100 ? 100 : pw.battery_pct;
    if (pct >= 0) {
        if (pw.usb || pw.charging)
            snprintf(line, sizeof(line), "Battery %d%% -%s", pct,
                     power_suffix(pw));
        else
            /* Rough ETA at a typical 12%/day reading drain; labelled. */
            snprintf(line, sizeof(line), "Battery %d%% - roughly %.1f days of reading",
                     pct, pct / 12.0);
        draw_wrapped(24, y, g_w - 48, FONT_M16, line, 2, 4, false); y += 52;
    }
    /* Storage meter */
    struct statvfs vfs;
    if (statvfs("/sdcard", &vfs) == 0 && vfs.f_blocks && vfs.f_frsize) {
        uint64_t total = (uint64_t)vfs.f_blocks * vfs.f_frsize;
        uint64_t freeb = (uint64_t)vfs.f_bfree * vfs.f_frsize;
        if (freeb > total) freeb = total;   /* corrupt vfs: no negative meter */
        int used_pct = (int)((total - freeb) * 100 / total);
        snprintf(line, sizeof(line), "microSD: %.1f GB free of %.1f GB (%d%% used)",
                 freeb / 1073741824.0, total / 1073741824.0, used_pct);
        draw_wrapped(24, y, g_w - 48, FONT_M16, line, 2, 4, false); y += 40;
        auto &t = screen.frame().target();
        t.stroke(Rect{24, (int16_t)y, (int16_t)(g_w - 48), 18},
                 Paint::solid(Color::Black), 2, 8);
        t.fill(Rect{26, (int16_t)(y + 2),
                    (int16_t)((g_w - 52) * used_pct / 100), 14},
               Paint::solid(Color::Black), 6);
        y += 40;
    } else if (const char *sd_line = picco_sd_state_line(picco_sd_state_now())) {
        /* No meter: say why (empty slot vs exFAT card vs USB drive)
         * instead of silently omitting storage. */
        draw_wrapped(24, y, g_w - 48, FONT_M16, sd_line, 2, 4, false);
        y += 52;
    }
    draw_button(screen, Rect{24, (int16_t)y, (int16_t)(g_w - 48), 56},
                "Undo delete (restore from trash)",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0),
                s_keys_used && s_stats_focus == 0);
    y += 68;
    draw_button(screen, Rect{24, (int16_t)y, (int16_t)(g_w - 48), 56},
                "Find duplicates + broken files",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1),
                s_keys_used && s_stats_focus == 1);
    y += 68;
    if (s_stats_note[0])
        draw_wrapped(24, y, g_w - 48, FONT_M14, s_stats_note, 5, 4, false,
                     Color::DarkGray);
}


/* ─── Maps packs (Harry: Google Maps via send-from-app) ───────────
 * /sdcard/maps/<name>.txt directions + <name>.png/.jpg static map,
 * synced from Drive Picco/Maps. Companion route documented in
 * Code.gs. No transit (Harry). */
static char s_map_names[24][64];
static int s_map_count = 0, s_map_at = -1;
static uint8_t *s_map_bw1 = nullptr;
static bool s_map_img_ok = false;
static void maps_scan(void)
{
    s_map_count = 0;
    DIR *d = opendir("/sdcard/maps");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && s_map_count < 24) {
        size_t n = strlen(e->d_name);
        if (n > 4 && strcasecmp(e->d_name + n - 4, ".txt") == 0) {
            strlcpy(s_map_names[s_map_count], e->d_name, 64);
            s_map_names[s_map_count][n - 4] = '\0';
            s_map_count++;
        }
    }
    closedir(d);
}
static void maps_show(int at)
{
    s_map_at = at;
    s_map_img_ok = false;
    if (at < 0 || at >= s_map_count) return;
    if (!s_map_bw1)
        s_map_bw1 = (uint8_t *)heap_caps_malloc(60 * 500, MALLOC_CAP_SPIRAM);
    if (!s_map_bw1) return;
    const char *exts[3] = {".png", ".jpg", ".jpeg"};
    for (int i = 0; i < 3 && !s_map_img_ok; i++) {
        char path[160];
        snprintf(path, sizeof(path), "/sdcard/maps/%s%s",
                 s_map_names[at], exts[i]);
        struct stat st;
        if (stat(path, &st) != 0) continue;
        s_map_img_ok =
            picco_comics_render_bw1(path, s_map_bw1, 480, 500) ==
            PICCO_COMIC_RENDER_OK;
    }
}
static void open_maps(void)
{
    maps_scan();
    maps_show(s_map_count ? 0 : -1);
    enter_page(HUB_MAPS);
}
static void maps_action(int row)
{
    if (row < 20 && row < s_map_count) maps_show(row);
    else if (row == 20 && s_map_at > 0) maps_show(s_map_at - 1);
    else if (row == 21 && s_map_at + 1 < s_map_count) maps_show(s_map_at + 1);
    request_draw();
}
static void render_maps(Screen &screen)
{
    draw_header(screen, "Maps", true);
    if (s_map_count == 0) {
        draw_dash_cute(screen, g_w / 2 - 50, 180, 10, PET_IDLE);
        draw_wrapped(30, 360, g_w - 60, FONT_M16,
                     "No map packs yet. Send one from the app: it lands "
                     "in Drive Picco/Maps as a map image + directions, "
                     "and sync brings it here for offline use.",
                     6, 6, true, Color::DarkGray);
        return;
    }
    int y = 66;
    for (int i = 0; i < s_map_count && i < 4; i++) {
        draw_button(screen, Rect{14, (int16_t)y, (int16_t)(g_w - 28), 44},
                    s_map_names[i],
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i),
                    i == s_map_at);
        y += 52;
    }
    if (s_map_img_ok && s_map_bw1) {
        auto &t = screen.frame().target();
        freeink::ui::BitmapRef bmp;
        bmp.data = s_map_bw1;
        bmp.width = 480;
        bmp.height = 500;
        bmp.format = freeink::ui::BitmapFormat::BW1;
        bmp.progmem = false;
        int mh = g_h - y - 240;
        if (mh > 500) mh = 500;
        if (mh < 120) mh = 120;
        t.bitmap(Rect{0, (int16_t)y, 480, (int16_t)mh}, bmp,
                 freeink::ui::BitmapMode::Stretch);
        y += mh;
    }
    /* Directions steps (first ~1200 chars) */
    char path[160];
    snprintf(path, sizeof(path), "/sdcard/maps/%s.txt",
             s_map_names[s_map_at]);
    FILE *f = fopen(path, "r");
    if (f) {
        static char steps[1200];
        size_t n = fread(steps, 1, sizeof(steps) - 1, f);
        steps[n] = '\0';
        fclose(f);
        int room = g_h - y - 70;
        if (room > 40)
            draw_wrapped(20, y + 8, g_w - 40, FONT_M14, steps,
                         room / 20, 4, false);
    }
    draw_button(screen, Rect{14, (int16_t)(g_h - 60), 140, 48}, "< Prev",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 20));
    draw_button(screen, Rect{(int16_t)(g_w - 154), (int16_t)(g_h - 60), 140, 48},
                "Next >", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 21));
}


static void glasses_action(int row)
{
    if (row == 0) {
        if (heavy_gate("Glasses") &&
            !picco_glasses_send_text("dash here, Harry! Picco HUD test."))
            toast("Glasses busy");
    } else if (row == 1) {
        if (heavy_gate("Glasses") &&
            !picco_glasses_send_text("News: headlines from Picco land here."))
            toast("Glasses busy");
    } else if (row == 2) {
        if (heavy_gate("Glasses") &&
            !picco_glasses_send_text("Cantonese: nei5 hou2 = hello"))
            toast("Glasses busy");
    } else if (row == 3) {
        picco_glasses_share_set(!picco_glasses_share_on());
        toast(picco_glasses_share_on() ? "Share receiver on" : "Share receiver off");
    } else if (row == 4) {
        char pend[256];
        if (!picco_glasses_pending(pend, sizeof(pend)))
            toast("No shared destination yet");
        else start_sync_toast("Fetching map pack on Wi-Fi");
    }
    request_draw();
}
static void render_glasses(Screen &screen)
{
    draw_header(screen, "Glasses", true);
    draw_dash_cute(screen, 24, 76, 8, PET_IDLE);
    draw_wrapped(130, 84, g_w - 154, FONT_M16, picco_glasses_status(), 4, 4, false);
    char pend[256];
    if (picco_glasses_pending(pend, sizeof(pend))) {
        char line[300];
        snprintf(line, sizeof(line), "Pending: %.240s", pend);
        draw_wrapped(24, 196, g_w - 48, FONT_M14, line, 3, 4, false, Color::DarkGray);
    }
    const char *labels[5] = {"Send HUD test", "Send news card",
        "Send Cantonese",
        picco_glasses_share_on() ? "Share receiver: ON" : "Share receiver: off",
        "Fetch shared map (Wi-Fi)"};
    for (int i = 0; i < 5; i++)
        draw_button(screen, Rect{14, (int16_t)(268 + i * 92),
                                 (int16_t)(g_w - 28), 80}, labels[i],
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i),
                    i == 3 && picco_glasses_share_on());
}

static void open_highlights(void)
{
    s_hl_offset = 0;
    highlights_load();
    enter_page(HUB_HIGHLIGHTS);
}
static void highlights_delete(int row)
{
    /* Rewrite without the tapped record (newest-first row -> file idx).
     * tmp + .bak swap with checked writes: remove-then-rename lost
     * every highlight when the rename failed, and the toast claimed
     * success either way. */
    int file_idx = s_hl_total - s_hl_offset - 1 - row;
    if (file_idx < 0 || file_idx >= s_hl_total) return;
    FILE *in = fopen(HIGHLIGHTS_FILE, "rb");
    if (!in) { toast("Couldn't delete highlight"); return; }
    char tmp_path[64], bak_path[64];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", HIGHLIGHTS_FILE);
    snprintf(bak_path, sizeof(bak_path), "%s.bak", HIGHLIGHTS_FILE);
    FILE *out = fopen(tmp_path, "wb");
    if (!out) { fclose(in); toast("Couldn't delete highlight"); return; }
    char line[400];
    bool trunc;
    int idx = 0;
    bool ok = true;
    while (hl_read_line(in, line, sizeof(line), &trunc)) {
        if (hl_blank(line)) continue;
        if (idx++ == file_idx) continue;
        /* Over-long lines were consumed whole; their kept prefix is
         * what the shelf showed, so that is what survives. */
        if (fprintf(out, "%s\n", line) < 0) { ok = false; break; }
    }
    if (ferror(in)) ok = false;
    fclose(in);
    if (fclose(out) != 0) ok = false;
    if (!ok) {
        remove(tmp_path);
        toast("Couldn't delete highlight");
        highlights_load();
        return;
    }
    remove(bak_path);
    bool parked = rename(HIGHLIGHTS_FILE, bak_path) == 0;
    if (rename(tmp_path, HIGHLIGHTS_FILE) != 0) {
        remove(tmp_path);
        if (parked) rename(bak_path, HIGHLIGHTS_FILE);
        toast("Couldn't delete highlight");
        highlights_load();
        return;
    }
    if (parked) remove(bak_path);
    /* Refresh the USB-visible copy from the primary, via the same
     * swap; the old code truncated it even when the source was
     * missing, wiping the copy. */
    {
        FILE *src = fopen(HIGHLIGHTS_FILE, "rb");
        if (src) {
            char utmp[64], ubak[64];
            snprintf(utmp, sizeof(utmp), "/sdcard/Highlights.txt.tmp");
            snprintf(ubak, sizeof(ubak), "/sdcard/Highlights.txt.bak");
            FILE *dst = fopen(utmp, "wb");
            bool cok = dst != nullptr;
            if (dst) {
                char buf[512];
                size_t n;
                while ((n = fread(buf, 1, sizeof(buf), src)) > 0)
                    if (fwrite(buf, 1, n, dst) != n) { cok = false; break; }
                if (ferror(src)) cok = false;
                if (fclose(dst) != 0) cok = false;
            }
            fclose(src);
            if (cok) {
                remove(ubak);
                bool uparked = rename("/sdcard/Highlights.txt", ubak) == 0;
                if (rename(utmp, "/sdcard/Highlights.txt") == 0) {
                    if (uparked) remove(ubak);
                } else {
                    remove(utmp);
                    if (uparked) rename(ubak, "/sdcard/Highlights.txt");
                }
            } else remove(utmp);
        }
    }
    toast("Highlight deleted");
    highlights_load();
}
static void highlights_action(int row)
{
    if (row == 8) {   /* Older */
        if (s_hl_offset + 10 < s_hl_total) s_hl_offset += 10;
        highlights_load();
    } else if (row == 9) {   /* Newer */
        s_hl_offset = s_hl_offset >= 10 ? s_hl_offset - 10 : 0;
        highlights_load();
    } else if (row >= 0 && row < s_hl_count) {
        int64_t now = esp_timer_get_time();
        if (s_hl_del_arm == row && now < s_hl_del_arm_until_us)
            highlights_delete(row);
        else {
            s_hl_del_arm = row;
            s_hl_del_arm_until_us = now + 4000000;   /* 4 s, like the rest */
            toast("Tap again to delete");
        }
    }
    request_draw();
}
static void render_highlights(Screen &screen)
{
    draw_header(screen, "Highlights", true);
    auto &t = screen.frame().target();
    draw_dash_cute(screen, 24, 70, 5, PET_HAPPY);
    char line[96];
    if (s_hl_total > 0)
        snprintf(line, sizeof(line), "%d-%d of %d saved - tap one twice to delete",
                 s_hl_offset + 1, s_hl_offset + s_hl_count, s_hl_total);
    else
        snprintf(line, sizeof(line), "Syncs to Drive highlights.txt");
    draw_text(96, 86, FONT_M14, line, Color::DarkGray);
    if (s_hl_count == 0) {
        draw_wrapped(24, 220, g_w - 48, FONT_M16,
                     picco_sd_mounted()
                         ? "No highlights yet. In a book, swipe down for the "
                           "menu and tap \"* Highlight page\"."
                         : "No microSD card - highlights live on the card.",
                     4, 6, true, Color::DarkGray);
        return;
    }
    for (int i = 0; i < s_hl_count; i++) {
        Rect r{14, (int16_t)(140 + i * 56), (int16_t)(g_w - 28), 50};
        bool armed = s_hl_del_arm == i &&
                     esp_timer_get_time() < s_hl_del_arm_until_us;
        if (armed) t.fill(r, Paint::solid(Color::Black), 10);
        else t.stroke(r, Paint::solid(Color::Black), 2, 10);
        draw_wrapped(r.x + 12, r.y + 6, r.width - 24, FONT_M14,
                     s_hl_lines[i], 2, 2, false,
                     armed ? Color::White : Color::Black);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
    }
    if (s_hl_offset + 10 < s_hl_total)
        draw_button(screen, Rect{14, 716, 140, 52}, "Older",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 8));
    if (s_hl_offset > 0)
        draw_button(screen, Rect{(int16_t)(g_w - 154), 716, 140, 52}, "Newer",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 9));
}

static void render_sleep(Screen &screen)
{
    auto &t = screen.frame().target();
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    char clk[16], date[48];
    lock_clock_str(clk, sizeof(clk), lt, now);
    strftime(date, sizeof(date), "%A, %B %d", &lt);
    bool clock_set = lt.tm_year + 1900 >= 2025;   /* pre-NTP: no 1970 clock/date */

    if (s_cfg.sleep == 4 && draw_photo_frame(screen, now)) {
        if (clock_set) draw_text_centered(g_w / 2, 716, FONT_M20, clk);
        muse_power_t pw = muse_state_power();
        char foot[64];
        if (pw.battery_pct >= 0)
            snprintf(foot, sizeof(foot), "Press Power to wake - %d%%%s",
                     pw.battery_pct > 100 ? 100 : pw.battery_pct,
                     power_suffix(pw));
        else
            strlcpy(foot, "Press Power to wake", sizeof(foot));
        draw_text_centered(g_w / 2, g_h - 36, FONT_M14, foot, Color::DarkGray);
        return;
    }
    if (s_cfg.sleep == 3) {
        /* Dash asleep + lock cards: dash large, clock, date, and one
         * rotating card from cached/local data. The card index comes
         * from the time slot, so each quiet timer wake (30 min dream
         * cadence) shows the next card; while the device is awake on
         * this screen (sync/OTA wait) the tick rotates it every 15 s.
         * Rebuilt at most once a minute (below): a just-synced
         * briefing shows without a reboot, without rescanning the
         * card on every progress redraw. */
        static const char *const NOTES[] = {
            "Dash is dreaming about your next chapter",
            "Shh. Dash is saving your page",
            "Dash counts pages instead of sheep",
            "Back soon. Your book is right where you left it",
        };
        uint32_t n = now > 0 ? (uint32_t)(now / 1800) : 0;
        /* Rebuilt at most once a minute: every redraw scanned the
         * news/comics folders and re-read 8 cache files, fighting
         * the quiet sync for the card. A just-synced briefing
         * still lands within the minute. */
        if (s_lock_count <= 0 ||
            esp_timer_get_time() - s_lock_built_us >= 60000000LL)
            build_lock_cards();
        int u = 14;
        int px = (g_w - 12 * u) / 2 + (int)(n % 3) * 16 - 16;
        draw_dash_hero(screen, px, 56, 12, PET_DREAM);
        if (n % 2 == 0) {
            /* a dream bubble with a little book */
            Rect bub{(int16_t)(px + 13 * u), 40, 96, 70};
            t.stroke(bub, Paint::solid(Color::Black), 3, 30);
            t.fill(Rect{(int16_t)(bub.x + 30), (int16_t)(bub.y + 18), 36, 34}, Paint::solid(Color::Black), 3);
        }
        draw_wrapped(30, 238, g_w - 60, FONT_M16, NOTES[n % 4], 2, 6, true);
        if (clock_set) {
            draw_text_centered(g_w / 2, 296, FONT_M28, clk);
            draw_text_centered(g_w / 2, 344, FONT_M16, date, Color::DarkGray);
        }
        if (s_lock_count > 0) {
            int idx = clock_set ? picco_lock_slot_index((int64_t)now, 900, s_lock_count)
                            : s_lock_idx;
            if (s_lock_next_us && esp_timer_get_time() < s_lock_next_us)
                idx = s_lock_idx;   /* awake rotation owns the index */
            /* Cards rebuild per draw: the list may have shrunk under
             * s_lock_idx (briefing expired, card removed). */
            if (idx < 0 || idx >= s_lock_count) idx = s_lock_idx = 0;
            draw_lock_card(screen, Rect{24, 392, (int16_t)(g_w - 48), 264},
                           &s_lock_cards[idx], false);
        }
        muse_power_t pw = muse_state_power();
        char foot[64];
        if (pw.battery_pct >= 0)
            snprintf(foot, sizeof(foot), "Press Power to wake - %d%%%s",
                     pw.battery_pct > 100 ? 100 : pw.battery_pct,
                     power_suffix(pw));
        else
            strlcpy(foot, "Press Power to wake", sizeof(foot));
        draw_text_centered(g_w / 2, g_h - 60, FONT_M14, foot, Color::DarkGray);
        return;
    }
    bool drew_cover = false;
    if (s_cfg.sleep == 0 && s_doc_path[0]) {
        const int cw = 300, ch = 400;
        if (!s_sleep_cover) s_sleep_cover = (uint8_t *)heap_caps_malloc((size_t)((cw + 7) / 8) * ch, MALLOC_CAP_SPIRAM);
        struct stat st;
        bool have_stat = stat(s_doc_path, &st) == 0;
        bool is_dir = have_stat && S_ISDIR(st.st_mode);
        /* Cache the decoded cover: the sleep screen redraws every
         * ~10 s while sync/OTA runs, and re-decoding an EPUB cover
         * each time fought the sync for the card (the photo frame
         * already caches this way). Keyed by path+mtime+size, so a
         * synced replacement re-decodes; failures retry after a
         * minute instead of on every redraw. */
        static char cover_key[192] = "";
        static int64_t cover_mtime = 0, cover_size = -1, cover_try_us = 0;
        static bool cover_ok = false;
        bool same = have_stat && strcmp(cover_key, s_doc_path) == 0 &&
                    cover_mtime == (int64_t)st.st_mtime &&
                    cover_size == (int64_t)st.st_size;
        if (s_sleep_cover && have_stat &&
            (!same || (!cover_ok && cover_try_us &&
                       esp_timer_get_time() - cover_try_us >= 60000000LL))) {
            cover_try_us = esp_timer_get_time();
            cover_ok = guarded_cover(s_doc_path, is_dir, s_sleep_cover,
                                     cw, ch) == ESP_OK;
            strlcpy(cover_key, s_doc_path, sizeof(cover_key));
            cover_mtime = (int64_t)st.st_mtime;
            cover_size = (int64_t)st.st_size;
            same = true;   /* the pixels (or the failure) are this doc's */
        }
        if (s_sleep_cover && same && cover_ok) {
            freeink::ui::BitmapRef bmp;
            bmp.data = s_sleep_cover;
            bmp.width = cw;
            bmp.height = ch;
            bmp.format = freeink::ui::BitmapFormat::BW1;
            bmp.progmem = false;
            Rect r{(int16_t)((g_w - cw) / 2), 110, (int16_t)cw, (int16_t)ch};
            t.bitmap(r, bmp, freeink::ui::BitmapMode::Stretch);
            t.stroke(r, Paint::solid(Color::Black), 2, 0);
            drew_cover = true;
        }
        char title[64];
        name_without_ext(s_doc_title, title, sizeof(title));
        draw_wrapped(30, drew_cover ? 540 : 360, g_w - 60, FONT_M20, title, 2, 6, true);
    }
    if (!drew_cover && clock_set) {
        draw_text_centered(g_w / 2, s_doc_path[0] && s_cfg.sleep == 0 ? 220 : 280, FONT_M28, clk);
        draw_text_centered(g_w / 2, s_doc_path[0] && s_cfg.sleep == 0 ? 270 : 330, FONT_M16, date, Color::DarkGray);
    } else if (!drew_cover) {
        /* Clock unset (pre-NTP): dash keeps watch instead of a
         * bare "Sleeping" on an otherwise empty screen. */
        draw_dash_hero(screen, (g_w - 156) / 2, 110, 13, PET_DREAM);
        draw_text_centered(g_w / 2, 292, FONT_M20, "Dash is keeping watch");
    }
    picco_sync_status_t sync_st = {};
    picco_sync_get_status(&sync_st);
    if (s_md_downloading || sync_st.running) {
        char line[96], fit[96];
        strlcpy(line, "Sleeping - ", sizeof(line));
        strlcat(line, s_md_downloading ? s_md_status : sync_st.status, sizeof(line));
        ellipsize_to(fit, sizeof(fit), FONT_M16, line, g_w - 32);
        draw_text_centered(g_w / 2, g_h - 90, FONT_M16, fit);
    } else {
        draw_text_centered(g_w / 2, g_h - 90, FONT_M16, "Sleeping");
    }
    {
        muse_power_t pw = muse_state_power();
        char foot[64];
        if (pw.battery_pct >= 0)
            snprintf(foot, sizeof(foot), "Press Power to wake - %d%%%s",
                     pw.battery_pct > 100 ? 100 : pw.battery_pct,
                     power_suffix(pw));
        else
            strlcpy(foot, "Press Power to wake", sizeof(foot));
        draw_text_centered(g_w / 2, g_h - 60, FONT_M14, foot, Color::DarkGray);
    }
}

static void begin_sleep(void)
{
    if (picco_usbdrive_state() != PICCO_USBDRIVE_OFF) {
        /* Refused: clear the latch, or every later power-off request
         * this boot would be ignored and the panel left frozen. */
        s_sleeping = false;
        toast("USB drive is on: eject before sleeping");
        return;
    }
    s_quick = false;
    s_endcard = false;
    tetris_pause();   /* gravity never runs under the sleep screen */
    if (muse_ble_remote_on()) muse_ble_remote_set(false);   /* no advertising asleep */
    words_save_stars();  /* stars since the last multiple of 10 */
    says_save_best();    /* a mid-level best survives the night */
    cantonese_save(); /* XP/streak survive the night */
    stocks_save();    /* portfolio survives the night */
    pet_flush();      /* throttled tap XP survives the night */
    save_ui_state();
    if (s_cfg.sleep == 2 && !picco_ui_sleep_blocked()) {   /* keep the page: e-ink holds it */
        picco_safemode_clean_sleep();   /* clean sleep proves the boot (no-op in safe mode) */
        picco_sleep_set_timer(0);   /* "keep the page" isn't woken: only Power wakes it */
        picco_enter_deep_sleep();
        return;
    }
    s_page = HUB_SLEEP;
    apply_orientation();   /* sideways reading must not clip sleep */
    s_sleep_ticks = 0;
    if (s_cfg.sleep == 3 || s_cfg.sleep == 4) lock_sleep_arm();
    s_ota_wait_until_us = 0;   /* fresh OTA wait cap for this sleep attempt */
    s_writer_wait_since = 0;   /* fresh writer cap too */
    picco_eink_force_clean_next();   /* a crisp full refresh for the sleep screen */
    navigation_changed();
    request_draw();
}

/* Next/previous chapter in the series: a folder or a .cbz file,
 * same parent only (from Fav/Recent/Search the next folder is a
 * different series). Empty/unopenable chapters are skipped; if none
 * that way opens, the current chapter is restored.
 * Returns 1 moved, 0 no chapter that way, -1 current not in list. */
static int manga_sibling(int dir)
{
    char src[192];
    strlcpy(src, picco_manga_source(), sizeof(src));
    if (!src[0]) return -1;
    int cur = -1;
    for (int i = 0; i < s_item_count; ++i) {
        if (strcmp(s_items[i].path, src) == 0) { cur = i; break; }
    }
    if (cur < 0) return -1;
    int page = picco_manga_current_page();
    bool was_cbz = picco_manga_is_cbz();
    bool tried = false;
    for (int i = cur + dir; i >= 0 && i < s_item_count; i += dir) {
        if (!s_items[i].is_dir && !picco_fmt_is_cbz(s_items[i].path))
            continue;
        if (!picco_manga_same_parent(src, s_items[i].path)) continue;
        char path[192];
        strlcpy(path, s_items[i].path, sizeof(path));
        bool is_dir = s_items[i].is_dir;
        tried = true;
        /* Resume, never page 0: explicit 0 rendered (and saved)
         * page 1, wiping a partially-read next chapter's place. */
        if (open_document(path, is_dir, -1, true)) {
            s_list_focus = i;
            return 1;
        }
        /* Empty/damaged chapter: keep looking that way. */
    }
    if (tried) {
        /* Failed opens cleared the reader state: put this chapter
         * back so the page on screen stays turnable. */
        open_document(src, !was_cbz, page, true);
    }
    return 0;
}

/* News reads like a feed: swipe up for the next article, down for the one before.
 * The order is the News list's own (newest first). */

static bool doc_is_news(void) { return strncmp(s_doc_path, "/sdcard/news/", 13) == 0; }

/* Finds the open article in its folder; with dir != 0, copies the neighbour's path to next. */
static void feed_locate(int dir, char *next, size_t cap)
{
    if (next) next[0] = '\0';
    s_feed_pos = s_feed_count = 0;
    char dirp[192];
    strlcpy(dirp, s_doc_path, sizeof(dirp));
    char *sl = strrchr(dirp, '/');
    if (!sl) return;
    *sl = '\0';
    picco_item_t *items = (picco_item_t *)heap_caps_malloc(sizeof(picco_item_t) * PICCO_LIST_MAX, MALLOC_CAP_SPIRAM);
    if (!items) return;
    int n = picco_reader_list(dirp, items, PICCO_LIST_MAX);
    int cur = -1;
    for (int i = 0; i < n; ++i) {
        if (items[i].is_dir) continue;
        s_feed_count++;
        if (strcmp(items[i].path, s_doc_path) == 0) { cur = i; s_feed_pos = s_feed_count; }
    }
    for (int i = cur + dir; next && dir && cur >= 0 && i >= 0 && i < n; i += dir) {
        if (items[i].is_dir) continue;
        strlcpy(next, items[i].path, cap);
        break;
    }
    free(items);
}

static bool open_article(const char *next)
{
    if (!open_document(next, false, 0, true)) return false;
    if (s_page == HUB_OPENING) s_page = HUB_TEXT_READ;   /* a feed flips; it doesn't open a book */
    save_ui_state();
    feed_locate(0, NULL, 0);
    for (int i = 0; i < s_item_count; ++i) {   /* Back lands on this article in the list */
        if (strcmp(s_items[i].path, s_doc_path) == 0) {
            s_list_focus = i;
            if (s_cur_lib == PICCO_LIB_NEWS) {
                bool read = picco_news_is_read(s_items[i].path);
                int col_pos = 0;
                for (int j = 0; j < i; j++)
                    if (!s_items[j].is_dir &&
                        picco_news_is_read(s_items[j].path) == read)
                        col_pos++;
                s_list_offset = (col_pos / 7) * 7;
            } else {
                s_list_offset = (i / 9) * 9;
            }
            break;
        }
    }
    request_draw();
    return true;
}

static bool open_neighbor_article(int dir)
{
    char next[192];
    feed_locate(dir, next, sizeof(next));
    if (!next[0]) {
        toast(dir > 0 ? "That was the last article" : "This is the newest article");
        return false;
    }
    if (!open_article(next)) {
        toast("Couldn't open that article");
        return false;
    }
    return true;
}

/* The news list again, after articles went away (focus kept in range). */
static void relist_news(void)
{
    if (s_cur_lib != PICCO_LIB_NEWS) return;
    s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
    manga_compute_read_states();
    if (s_list_focus >= s_item_count) s_list_focus = s_item_count - 1;
    int bound = news_page_count();
    if (s_list_offset >= bound)
        s_list_offset = bound > 0 ? ((bound - 1) / 7) * 7 : 0;
}

/* The trash can: this article goes now, and the next one (or the one before) comes up. */
static void trash_article(void)
{
    if (!doc_is_news()) return;
    char gone[192], next[192];
    strlcpy(gone, s_doc_path, sizeof(gone));
    feed_locate(1, next, sizeof(next));
    if (!next[0]) feed_locate(-1, next, sizeof(next));
    picco_reader_close_text();
    picco_news_delete_now(gone);
    relist_news();
    struct stat gst;
    if (stat(gone, &gst) == 0) {
        /* Trash move + remove both failed: say so and put the
         * article back instead of claiming a delete. */
        if (open_article(gone)) {
            toast("Couldn't delete - still there");
            return;
        }
        enter_page(HUB_LIST);
        toast("Couldn't delete that article");
        return;
    }
    if (next[0] && open_article(next)) {
        toast("Deleted");
        return;
    }
    s_doc_path[0] = '\0';
    s_doc_title[0] = '\0';
    save_ui_state();
    enter_page(HUB_LIST);
    toast(next[0] ? "Deleted - next article wouldn't open"
                  : "Deleted. No more articles");
}

static void draw_trash_button(Screen &screen)
{
    auto &t = screen.frame().target();
    Rect r{(int16_t)(g_w - 242), 6, 42, 44};   /* clear of clock/battery/Home */
    t.stroke(r, Paint::solid(Color::Black), 2, 10);
    int cx = r.x + r.width / 2;
    t.fill(Rect{(int16_t)(cx - 4), 11, 8, 3}, Paint::solid(Color::Black));      /* handle */
    t.fill(Rect{(int16_t)(cx - 12), 14, 24, 3}, Paint::solid(Color::Black));    /* lid */
    t.stroke(Rect{(int16_t)(cx - 9), 19, 18, 24}, Paint::solid(Color::Black), 2, 2);   /* can */
    t.fill(Rect{(int16_t)(cx - 4), 23, 2, 16}, Paint::solid(Color::Black));
    t.fill(Rect{(int16_t)(cx + 2), 23, 2, 16}, Paint::solid(Color::Black));
    screen.frame().hit(Rect{(int16_t)(r.x - 8), 0, (int16_t)(r.width + 12), 60}, ACT_PICCO_READ_TRASH);
}

/* A page turn; in News, turning past the end (or before the start) moves to the next article. */
static void reader_turn(int dir)
{
    note_reading_today();
    if (!picco_reader_is_open()) { toast("No book open"); return; }
    if (!s_last_page_valid) { request_draw(); return; }   /* render first */
    if (dir < 0 && !doc_is_news()) {
        size_t off = 0, total = 0;
        picco_reader_page_text(&off, &total);
        if (off == 0) { toast("First page"); return; }   /* no phantom turn */
    }
    if (doc_is_news()) {
        size_t off = 0, total = 0;
        picco_reader_page_text(&off, &total);
        if (dir > 0 && off + s_last_page_chars >= total) {
            if (open_neighbor_article(1)) note_page_turn();
            return;
        }
        if (dir < 0 && off == 0) {
            if (open_neighbor_article(-1)) note_page_turn();
            return;
        }
    }
    note_page_turn();   /* actual turns only: keys, swipes, side buttons */
    if (dir > 0) {
        size_t off = 0, total = 0;
        picco_reader_page_text(&off, &total);
        picco_reader_next_page(s_last_page_chars);   /* marks finished */
        if (total > 0 && off + s_last_page_chars >= total) {
            if (picco_reader_truncated())
                toast("End of the first 4 MB - the rest isn't loaded");
            else
                endcard_show(false);
            return;
        }
    } else picco_reader_prev_page(s_last_page_chars);
    s_turn_dir = dir; s_turn_frame = 0; s_turn_next_us = 0;
    request_draw();
}

static void render_list(Screen &screen)
{
    if (s_cur_lib != PICCO_LIB_NEWS) {
        render_grid(screen, s_list_title);
        return;
    }
    draw_header(screen, "Today - News", true);
    /* dash's briefing card: live fresh news, cached briefing until it lands. */
    {
        auto &t = screen.frame().target();
        Rect card{14, 64, (int16_t)(g_w - 28), 72};
        t.fill(card, Paint::solid(Color::LightGray), 14);
        t.stroke(card, Paint::solid(Color::Black), 3, 14);
        draw_pet(screen, 30, 80, 4, PET_IDLE);
        draw_text(86, 76, FONT_M20, "Fresh news from dash");
        draw_text(86, 106, FONT_M14, "dash researches it live - tap", Color::DarkGray);
        screen.frame().hit(card, ACT_PICCO_DASH_NEWS);
    }
    if (s_item_count == 0) {
        draw_text_centered(g_w / 2, 260, FONT_M20,
                           picco_sd_mounted() ? "No news yet"
                                              : "SD card is out");
        draw_text_centered(g_w / 2, 300, FONT_M14,
                           picco_sd_mounted()
                               ? "Sync brings the day's articles here"
                               : "Insert the card to see articles",
                           Color::DarkGray);
        return;
    }
    /* Split screen: unread on the left, read cleared into the right column
     * (kept half a day, then deleted for good). */
    const int col_w = (g_w - 36) / 2, row_h = 72, top = 176, per_page = 7;
    bool read_flags[PICCO_LIST_MAX];
    int n_read = 0, n_unread = 0;
    for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; ++i) {
        read_flags[i] = !s_items[i].is_dir &&
                        picco_news_is_read(s_items[i].path);
        if (!s_items[i].is_dir) (read_flags[i] ? n_read : n_unread)++;
    }
    int n_dir = 0;
    for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; ++i)
        if (s_items[i].is_dir) n_dir++;
    int bound = n_unread + n_dir > n_read ? n_unread + n_dir : n_read;
    if (s_list_offset < 0) s_list_offset = 0;
    if (s_list_offset >= bound && bound > 0)
        s_list_offset = ((bound - 1) / per_page) * per_page;
    for (int i = 0; i < 14; i++) s_news_map[i] = -1;
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "UNREAD  %d", n_unread);
    draw_text(14, 148, FONT_M14, hdr, Color::DarkGray);
    snprintf(hdr, sizeof(hdr), "READ  %d", n_read);
    draw_text(22 + col_w, 148, FONT_M14, hdr, Color::DarkGray);
    screen.frame().target().fill(Rect{(int16_t)(g_w / 2), 144, 2, (int16_t)(g_h - 212)},
                                 Paint::solid(Color::DarkGray));
    int shown[2] = {0, 0}, total[2] = {0, 0};
    for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; ++i) {
        const picco_item_t &it = s_items[i];
        bool read = read_flags[i];
        int col = read ? 1 : 0;
        if (total[col]++ < s_list_offset) continue;
        if (shown[col] >= per_page) continue;
        int x = col ? 22 + col_w : 14;
        Rect r{(int16_t)x, (int16_t)(top + shown[col] * (row_h + 6)), (int16_t)col_w, (int16_t)row_h};
        auto &t = screen.frame().target();
        if (read) t.fill(r, Paint::solid(Color::LightGray), 10);
        else t.stroke(r, Paint::solid(Color::Black), 2, 10);
        if (s_keys_used && i == s_list_focus)
            t.stroke(Rect{(int16_t)(r.x - 3), (int16_t)(r.y - 3),
                          (int16_t)(r.width + 6), (int16_t)(r.height + 6)},
                     Paint::solid(Color::Black), 4, 12);
        char label[72];
        name_without_ext(it.name, label, sizeof(label));
        draw_wrapped(r.x + 10, r.y + 8, col_w - 20, FONT_M14, label, 3, 2, false,
                     read ? Color::DarkGray : Color::Black);
        int slot = col * per_page + shown[col];
        s_news_map[slot] = i;
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_NEWS_ITEM_BASE + slot));
        shown[col]++;
    }
    if (shown[0] == 0 && n_unread == 0 && n_dir == 0)
        draw_wrapped(14, top + 8, col_w - 8, FONT_M14, "All caught up.", 2, 2, false, Color::DarkGray);
    if (shown[1] == 0 && n_read == 0)
        draw_wrapped(22 + col_w, top + 8, col_w - 8, FONT_M14,
                     "Nothing read yet.", 2, 2, false, Color::DarkGray);
    if (s_list_offset > 0)
        draw_button(screen, Rect{14, (int16_t)(g_h - 60), 104, 48}, "Prev", ACT_PICCO_LIST_PREV);
    if (total[0] > s_list_offset + per_page || total[1] > s_list_offset + per_page)
        draw_button(screen, Rect{126, (int16_t)(g_h - 60), 104, 48}, "Next", ACT_PICCO_LIST_NEXT);
    if (total[1] > 0) {
        bool armed = esp_timer_get_time() < s_del_read_armed_until_us;
        draw_button(screen, Rect{(int16_t)(22 + col_w), (int16_t)(g_h - 60), (int16_t)col_w, 48},
                    armed ? "Tap again to delete" : "Delete all read",
                    ACT_PICCO_NEWS_CLEAR_READ, armed);
    }
}

/* How to get around a book, for the hint and the menu. */
static const char *reader_help(bool manga)
{
    if (s_cfg.zones == 2) return "Prev / Next buttons turn pages. Hold: chapter.";
    if (s_cfg.zones == 1)
        return manga ? "Tap the bottom half: next page. Top half: back. Hold: chapter."
                     : "Tap the bottom half: next page. Top half: back. Hold: next or previous chapter.";
    return manga ? "Tap right third: next. Left third: back. Middle: menu."
                 : "Tap right third: next. Left third: back. Middle: menu. Hold: chapter.";
}

static void draw_reader_hint(Screen &screen, bool manga)
{
    if (!s_hint_until_us) return;
    auto &t = screen.frame().target();
    Rect r{16, (int16_t)(g_h - 240), (int16_t)(g_w - 32), 170};
    t.fill(r, Paint::solid(Color::White), 14);
    t.stroke(r, Paint::solid(Color::Black), 3, 14);
    draw_wrapped(r.x + 18, r.y + 16, r.width - 36, FONT_M16, reader_help(manga), 3, 4, false);
    draw_text(r.x + 18, r.y + 134, FONT_M14, "Swipe down from the top: menu", Color::DarkGray);
}

static void draw_slider(Screen &screen, int y, int level, int act_base, const char *lo, const char *hi);
static void reader_menu_button(Screen &screen, int col, int row, const char *label, int id)
{
    const int w = (g_w - 44) / 2, h = 52;
    Rect r{(int16_t)(14 + col * (w + 16)), (int16_t)(60 + row * (h + 10)), (int16_t)w, (int16_t)h};
    draw_button(screen, r, label, (freeink::ui::ActionId)(ACT_PICCO_RMENU_BASE + id));
}

/* The in-book menu: text size, spacing, margins, chapters, dark (books); zoom (manga). */
static void draw_reader_menu(Screen &screen, bool manga)
{
    auto &t = screen.frame().target();
    const int panel_h = 60 + (manga ? 2 : 6) * 62 + 150;   /* manga: 2 button rows, not 4 rows of air */
    screen.frame().hit(Rect{0, 0, (int16_t)g_w, (int16_t)panel_h},
                       (freeink::ui::ActionId)(ACT_PICCO_RMENU_BASE + 10));   /* blocker: gaps don't turn pages */
    t.fill(Rect{0, 0, (int16_t)g_w, (int16_t)panel_h}, Paint::solid(Color::White));
    t.fill(Rect{0, (int16_t)(panel_h - 3), (int16_t)g_w, 3}, Paint::solid(Color::Black));
    char title[96], title_fit[96];
    name_without_ext(manga ? s_doc_title : picco_reader_title(), title, sizeof(title));
    ellipsize_to(title_fit, sizeof(title_fit), FONT_M16, title, g_w - 32);
    draw_text(16, 18, FONT_M16, title_fit);
    static const char *const SIZES[6] = {"Small", "Medium", "Large", "Extra large", "Huge", "Giant"};
    static const char *const SPC[3] = {"Tight", "Normal", "Relaxed"};
    char a[40], b[40];
    if (manga) {
        reader_menu_button(screen, 0, 0, s_manga_zoom ? "Zoom: 2x (on)" : "Zoom: fit page", 6);
        reader_menu_button(screen, 1, 0, "Close", 7);
        reader_menu_button(screen, 0, 1, "< Chapter", 4);
        reader_menu_button(screen, 1, 1, "Chapter >", 5);
    } else {
        snprintf(a, sizeof(a), "A-   %s", SIZES[s_cfg.size > 5 ? 3 : s_cfg.size]);
        reader_menu_button(screen, 0, 0, a, 0);
        reader_menu_button(screen, 1, 0, "A+   Bigger", 1);
        snprintf(a, sizeof(a), "Spacing: %s", SPC[s_cfg.spacing % 3]);
        snprintf(b, sizeof(b), "Margins: %s", SPC[s_cfg.margins % 3]);
        reader_menu_button(screen, 0, 1, a, 2);
        reader_menu_button(screen, 1, 1, b, 3);
        reader_menu_button(screen, 0, 2, doc_is_news() ? "< Article" : "< Chapter", 4);
        reader_menu_button(screen, 1, 2, doc_is_news() ? "Article >" : "Chapter >", 5);
        reader_menu_button(screen, 0, 3, s_cfg.dark ? "Dark: on" : "Dark: off", 6);
        reader_menu_button(screen, 1, 3,
                           s_landscape_read ? "Sideways: on" : "Sideways: off", 9);
        /* Highlights: ROW_BASE ids, page-checked in on_row (zero new
         * handler ids). Save this page's opening as a quote. */
        {
            const int w = (g_w - 44) / 2, h = 52;
            Rect r0{14, (int16_t)(60 + 4 * 62), (int16_t)w, (int16_t)h};
            Rect r1{(int16_t)(14 + w + 16), (int16_t)(60 + 4 * 62),
                    (int16_t)w, (int16_t)h};
            draw_button(screen, r0, "* Highlight page",
                        (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0), true);
            draw_button(screen, r1, "Highlights",
                        (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1));
            Rect r2{14, (int16_t)(60 + 5 * 62), (int16_t)w, (int16_t)h};
            Rect r3{(int16_t)(14 + w + 16), (int16_t)(60 + 5 * 62),
                    (int16_t)w, (int16_t)h};
            draw_button(screen, r2, "Translate: Cantonese",
                        (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 2), true);
            draw_button(screen, r3, "Translate: English",
                        (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 3));
        }
    }
    {
        uint8_t bri = 0, warm = 0;
        picco_frontlight_get(&bri, &warm);
        char bl[40];
        snprintf(bl, sizeof(bl), "Brightness: %u%%%s",
                 (unsigned)frontlight_shown_bri(bri),
                 s_night_dimmed ? " (night)" : "");
        draw_text(16, panel_h - 138, FONT_M14, bl, Color::DarkGray);
        draw_slider(screen, panel_h - 118, frontlight_shown_bri(bri),
                    ACT_PICCO_FL_BRI_BASE, "Dim", "Bright");
    }
    draw_wrapped(16, panel_h - 40, g_w - 32, FONT_M14, reader_help(manga), 2, 2, false, Color::DarkGray);
    /* Tapping below the menu closes it. */
    screen.frame().hit(Rect{0, (int16_t)panel_h, (int16_t)g_w, (int16_t)(g_h - panel_h)},
                       (freeink::ui::ActionId)(ACT_PICCO_RMENU_BASE + 8));
}


/* ─── Quick settings + chapter-end card (overlays) ───────────────────
 * Quick settings: swipe down from the top (non-reader pages) or tap
 * the header title anywhere. Brightness slider, Wi-Fi, Sync now,
 * wake/sync timer, font size, sideways toggle, Sleep now. Every
 * control reuses an existing action id/handler (slider, Connect,
 * Sync, Settings rows, Home Sleep tile); tap below closes.
 * Chapter-end card: turning past the last page of a book/manga
 * chapter. Next chapter, star rating, favorite, Home. ROW_BASE ids,
 * page-checked in on_row before any page handler. */
static bool quick_allowed(void)
{
    switch (s_page) {
    case HUB_BOOT: case HUB_SLEEP: case HUB_SAFE: case HUB_KEYBOARD:
    case HUB_TETRIS: case HUB_WORDS: case HUB_CANTONESE: case HUB_LOCK:
    case HUB_SAYS: case HUB_PUZZLE: case HUB_DRAW:
    case HUB_OPENING: /* games/typing/boot only: CC everywhere else */
        return false;
    default:
        return true;
    }
}
static void quick_toggle(void)
{
    if (!quick_allowed()) return;
    s_quick = !s_quick;
    if (s_quick) s_rmenu = false;
    apply_orientation();
    request_draw();
}
static void draw_quick_settings(Screen &screen)
{
    auto &t = screen.frame().target();
    const int panel_h = 696; /* Control Center (Harry) */
    screen.frame().hit(Rect{0, 0, (int16_t)g_w, (int16_t)panel_h},
                       (freeink::ui::ActionId)(ACT_PICCO_RMENU_BASE + 10));   /* blocker: gaps don't tap the page below */
    t.fill(Rect{0, 0, (int16_t)g_w, (int16_t)panel_h}, Paint::solid(Color::White));
    t.fill(Rect{0, (int16_t)(panel_h - 3), (int16_t)g_w, 3}, Paint::solid(Color::Black));
    draw_dash_cute(screen, 14, 10, 4, PET_IDLE);
    draw_text(66, 18, FONT_M20, "Control Center");
    draw_clock_chip(screen, draw_battery_chip(screen, g_w - 14, 16), 16);
    uint8_t bri = 0, warm = 0;
    picco_frontlight_get(&bri, &warm);
    char lbl[64];
    snprintf(lbl, sizeof(lbl), "Brightness: %u%%%s",
             (unsigned)frontlight_shown_bri(bri),
             s_night_dimmed ? " (night dim)" : "");
    draw_text(16, 66, FONT_M14, lbl, Color::DarkGray);
    draw_slider(screen, 86, frontlight_shown_bri(bri),
                ACT_PICCO_FL_BRI_BASE, "Dim", "Bright");
    snprintf(lbl, sizeof(lbl), "Warmth: %u%%", (unsigned)warm);
    draw_text(16, 150, FONT_M14, lbl, Color::DarkGray);
    draw_slider(screen, 170, warm, ACT_PICCO_FL_WARM_BASE, "Cool", "Warm");
    {
        /* Full SSID: draw_button ellipsizes by width. The old %.24s
         * byte-cut split CJK names into tofu. */
        muse_wifi_status_t w = {};
        muse_wifi_status(&w);
        if (w.state == MUSE_WIFI_CONNECTED)
            snprintf(lbl, sizeof(lbl), "Wi-Fi: %s", w.ssid[0] ? w.ssid : "online");
        else if (w.state == MUSE_WIFI_CONNECTING)
            snprintf(lbl, sizeof(lbl), "Wi-Fi: joining %s",
                     w.ssid[0] ? w.ssid : "...");
        else if (w.state == MUSE_WIFI_OFF)
            strlcpy(lbl, "Wi-Fi: off", sizeof(lbl));
        else if (w.state == MUSE_WIFI_FAILED)
            strlcpy(lbl, "Wi-Fi: couldn't join", sizeof(lbl));
        else if (w.state == MUSE_WIFI_NO_NETWORK)
            strlcpy(lbl, "Wi-Fi: no saved networks", sizeof(lbl));
        else if (w.state == MUSE_WIFI_NOT_NEARBY)
            strlcpy(lbl, "Wi-Fi: none nearby", sizeof(lbl));
        else
            strlcpy(lbl, "Wi-Fi: offline", sizeof(lbl));
    }
    const int bw = (g_w - 44) / 2, bh = 54;
    auto qbtn = [&](int col, int row, const char *label,
                    freeink::ui::ActionId id, bool filled = false) {
        Rect r{(int16_t)(14 + col * (bw + 16)), (int16_t)(252 + row * (bh + 12)),
               (int16_t)bw, (int16_t)bh};
        draw_button(screen, r, label, id, filled);
    };
    qbtn(0, 0, lbl, (freeink::ui::ActionId)(ACT_PICCO_CONN_BASE + 0));
    picco_sync_status_t sy = {};
    picco_sync_get_status(&sy);
    qbtn(1, 0, sy.running ? "Stop sync" : "Sync now", ACT_PICCO_SYNC_NOW,
         sy.running);
    static const char *const WAKE[4] = {"Wake+sync: off", "Wake+sync: hourly",
                                        "Wake+sync: 3 h", "Wake+sync: 6 h"};
    qbtn(0, 1, WAKE[s_autosync & 3], ACT_PICCO_SYNC_AUTO);
    qbtn(1, 1, "Lock / Sleep",
         (freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + (int)HI_SLEEP));
    static const char *const SIZES[6] = {"Small", "Medium", "Large",
                                         "Extra large", "Huge", "Giant"};
    if (s_cfg.font == 1) strlcpy(lbl, "Text: pixel (fixed)", sizeof(lbl));
    else snprintf(lbl, sizeof(lbl), "Text: %s", SIZES[s_cfg.size > 5 ? 3 : s_cfg.size]);
    qbtn(0, 2, lbl, (freeink::ui::ActionId)(ACT_PICCO_SET_BASE + (int)SET_SIZE));
    qbtn(1, 2, s_landscape_read ? "Sideways: on" : "Sideways: off",
         (freeink::ui::ActionId)(ACT_PICCO_SET_BASE + (int)SET_LANDSCAPE),
         s_landscape_read);
    qbtn(0, 3, s_night_on ? "Night: on" : "Night: off",
         (freeink::ui::ActionId)(ACT_PICCO_SET_BASE + (int)SET_NIGHT),
         s_night_on);
    qbtn(1, 3, "Updates",
         (freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + (int)HI_UPDATES));
    qbtn(0, 4, "All settings", (freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + (int)HI_SETTINGS));
    qbtn(1, 4, "Close", (freeink::ui::ActionId)(ACT_PICCO_RMENU_BASE + 7));
    draw_text_centered(g_w / 2, panel_h - 34, FONT_M14,
                       "Tap below to close", Color::DarkGray);
    screen.frame().hit(Rect{0, (int16_t)panel_h, (int16_t)g_w,
                            (int16_t)(g_h - panel_h)},
                       (freeink::ui::ActionId)(ACT_PICCO_RMENU_BASE + 8));
}

static bool endcard_is_favorite(void)
{
    if (!picco_fav_path_valid(s_doc_path) || !picco_sd_mounted())
        return false;
    FILE *f = fopen("/sdcard/.picco_state/favorites.txt", "rb");
    if (!f) return false;
    char line[192];
    bool found = false;
    while (fav_line_read(f, line, sizeof(line))) {
        if (picco_fav_line_matches(line, s_doc_path)) {
            found = true;
            break;
        }
    }
    fclose(f);
    return found;
}
/* Remove this doc's pin (tap "* In favorites" again): favorites
 * could be added on-device but never removed, so a finished series
 * starred Fav/Recent forever unless Harry edited the file over
 * USB. Rewrite via tmp+bak swap, other pins preserved; any failure
 * leaves the original file untouched. */
static bool endcard_unfavorite(void)
{
    if (!picco_fav_path_valid(s_doc_path) || !picco_sd_mounted())
        return false;
    FILE *f = fopen("/sdcard/.picco_state/favorites.txt", "rb");
    if (!f) return false;
    FILE *t = fopen("/sdcard/.picco_state/favorites.txt.tmp", "wb");
    bool ok = t != nullptr;
    bool removed = false;
    char line[192];
    while (ok && fav_line_read(f, line, sizeof(line))) {
        if (!line[0]) continue;   /* blank / over-long junk line */
        if (picco_fav_line_matches(line, s_doc_path)) {
            removed = true;
            continue;
        }
        ok = fprintf(t, "%s\n", line) >= 0;
    }
    fclose(f);
    if (t && fclose(t) != 0) ok = false;
    if (!ok || !removed) {
        remove("/sdcard/.picco_state/favorites.txt.tmp");
        return false;
    }
    remove("/sdcard/.picco_state/favorites.txt.bak");
    if (rename("/sdcard/.picco_state/favorites.txt",
               "/sdcard/.picco_state/favorites.txt.bak") != 0) {
        remove("/sdcard/.picco_state/favorites.txt.tmp");
        return false;
    }
    if (rename("/sdcard/.picco_state/favorites.txt.tmp",
               "/sdcard/.picco_state/favorites.txt") != 0) {
        rename("/sdcard/.picco_state/favorites.txt.bak",
               "/sdcard/.picco_state/favorites.txt");
        remove("/sdcard/.picco_state/favorites.txt.tmp");
        return false;
    }
    remove("/sdcard/.picco_state/favorites.txt.bak");
    return true;
}
static void endcard_show(bool manga)
{
    s_endcard = true;
    s_endcard_manga = manga;
    s_endcard_stars = 0;
    s_endcard_fav = endcard_is_favorite();
    s_endcard_until_us = manga ? esp_timer_get_time() + 15000000LL : 0;
    s_rmenu = false;
    s_quick = false;
    apply_orientation();
    request_draw();
}
/* Append path to favorites.txt once (the Fav/Recent pin list).
 * 0 = failed, 1 = added, 2 = already pinned (honest toast). */
static int endcard_favorite(void)
{
    if (!picco_fav_path_valid(s_doc_path) || !picco_sd_mounted())
        return 0;
    if (endcard_is_favorite()) return 2;
    mkdir("/sdcard/.picco_state", 0775);
    /* A torn last line (crash mid-append, USB edit without final
     * newline) would merge with the new pin and corrupt both. */
    bool need_nl = false;
    FILE *rf = fopen("/sdcard/.picco_state/favorites.txt", "rb");
    if (rf) {
        if (fseek(rf, -1, SEEK_END) == 0) need_nl = fgetc(rf) != '\n';
        fclose(rf);
    }
    FILE *f = fopen("/sdcard/.picco_state/favorites.txt", "ab");
    if (!f) return 0;
    bool ok = fprintf(f, "%s%s\n", need_nl ? "\n" : "", s_doc_path) >= 0;
    if (fclose(f) != 0) ok = false;
    return ok ? 1 : 0;
}
static void endcard_rate(int stars)
{
    s_endcard_stars = stars;
    if (s_doc_path[0] && picco_sd_mounted()) {
        mkdir("/sdcard/.picco_state", 0775);
        FILE *f = fopen("/sdcard/.picco_state/ratings.txt", "ab");
        if (f) {
            fprintf(f, "%d\t%s\n", stars, s_doc_path);
            fclose(f);
        }
    }
    char msg[48];
    snprintf(msg, sizeof(msg), "Rated %d star%s", stars, stars == 1 ? "" : "s");
    toast(msg);
    request_draw();
}
static void endcard_action(int row)
{
    if (row != 0) s_endcard_until_us = 0;   /* any tap cancels auto-next */
    switch (row) {
    case 0:   /* Next chapter */
        s_endcard = false;
        apply_orientation();
        if (s_endcard_manga) {
            if (manga_sibling(1) != 1) {
                toast("No next chapter on the card");
                request_draw();
            }
        } else {
            /* Next book in the shelf list the reader came from. */
            bool opened = false;
            for (int i = 0; i < s_item_count && !opened; i++) {
                if (strcmp(s_items[i].path, s_doc_path) != 0) continue;
                for (int j = i + 1; j < s_item_count; j++) {
                    if (s_items[j].is_dir) continue;
                    char path[192];
                    strlcpy(path, s_items[j].path, sizeof(path));
                    s_list_focus = j;
                    opened = open_document(path, false, 0, true);
                    break;
                }
            }
            if (!opened) { toast("No next book on the shelf"); request_draw(); }
        }
        break;
    case 1: case 2: case 3: case 4: case 5:
        endcard_rate(row);
        break;
    case 6:
        if (s_endcard_fav) {
            /* Toggle: tapping "* In favorites" unpins. */
            if (endcard_unfavorite()) {
                s_endcard_fav = false;
                toast("Removed from favorites");
            } else {
                toast("Couldn't remove favorite");
            }
        } else {
            int fav_rc = endcard_favorite();
            if (fav_rc) s_endcard_fav = true;
            toast(fav_rc == 1 ? "Added to favorites"
                  : fav_rc == 2 ? "Already in favorites"
                                : "Couldn't save favorite");
        }
        request_draw();
        break;
    case 7:
        s_endcard = false;
        go_home();
        break;
    case 10:  /* tap-blocker gap: stay, auto-next already cancelled */
        request_draw();
        break;
    case 9:   /* sleep timer after chapter: sleep now */
        s_endcard = false;
        begin_sleep();
        break;
    default:   /* Keep reading */
        s_endcard = false;
        apply_orientation();
        request_draw();
        break;
    }
}
static void draw_end_card(Screen &screen)
{
    auto &t = screen.frame().target();
    screen.frame().hit(Rect{0, 0, (int16_t)g_w, (int16_t)g_h},
                       (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 10));   /* blocker: gaps don't turn the last page */
    t.fill(Rect{0, 0, (int16_t)g_w, (int16_t)g_h}, Paint::solid(Color::White));
    draw_dash_cute(screen, g_w / 2 - 50, 70, 10, PET_HAPPY);
    draw_text_centered(g_w / 2, 210, FONT_M28,
                       s_endcard_manga ? "Chapter finished!" : "Book finished!");
    char title[64];
    name_without_ext(s_doc_title, title, sizeof(title));
    draw_wrapped(30, 258, g_w - 60, FONT_M16, title, 2, 4, true,
                 Color::DarkGray);
    const int bw = g_w - 56, bh = 58;
    auto ebtn = [&](int row, const char *label, int id, bool filled = false) {
        Rect r{28, (int16_t)(330 + row * (bh + 12)), (int16_t)bw, (int16_t)bh};
        draw_button(screen, r, label,
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + id), filled);
    };
    ebtn(0, s_endcard_manga ? "Next chapter >" : "Next book >",
         0, true);
    /* Stars 1..5 as five tap targets in one row. */
    draw_text(28, 414, FONT_M16, "Rate it:");
    for (int i = 1; i <= 5; i++) {
        Rect r{(int16_t)(120 + (i - 1) * 68), 400, 60, 54};
        bool on = i <= s_endcard_stars;
        if (on) t.fill(r, Paint::solid(Color::Black), 10);
        else t.stroke(r, Paint::solid(Color::Black), 2, 10);
        char num[4];
        snprintf(num, sizeof(num), "%d", i);
        draw_text_centered(r.x + r.width / 2, r.y + 16, FONT_M20, num,
                           on ? Color::White : Color::Black);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
    }
    ebtn(2, s_endcard_fav ? "* In favorites" : "* Add to favorites", 6,
         s_endcard_fav);
    ebtn(3, "Home", 7);
    /* Keep reading + Sleep after chapter, side by side */
    draw_button(screen, Rect{28, (int16_t)(330 + 4 * (bh + 12)),
                             (int16_t)((bw - 12) / 2), (int16_t)bh},
                "Keep reading", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 8));
    draw_button(screen, Rect{(int16_t)(28 + (bw + 12) / 2),
                             (int16_t)(330 + 4 * (bh + 12)),
                             (int16_t)((bw - 12) / 2), (int16_t)bh},
                "Sleep now", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 9));
    if (s_endcard_until_us) {
        int left = (int)((s_endcard_until_us - esp_timer_get_time()) / 1000000);
        if (left < 0) left = 0;
        char cd[64];
        snprintf(cd, sizeof(cd), "Next chapter in %ds - tap anything to stay", left);
        draw_text_centered(g_w / 2, 330 + 5 * (bh + 12) + 4, FONT_M14, cd,
                           Color::DarkGray);
    }
}

/* A manga page turn; zoomed, the next quarter first (manga order), then the next page. */
static void manga_turn(int dir)
{
    note_reading_today();
    /* Stats count page turns, not zoom pans or first/last-page
     * bumps: note_page_turn fires on the paths that move. */
    int p = picco_manga_current_page();
    if (s_manga_zoom) {
        /* Pan in manga order: right-top -> left-top -> right-bottom
         * -> left-bottom, then turn. Drag-pan approximation: taps. */
        static const int pan[4][2] = {{750,250},{250,250},{750,750},{250,750}};
        if (dir > 0 && s_zoom_q < 3) {
            s_zoom_q++;
            s_zoom_cx = pan[s_zoom_q][0]; s_zoom_cy = pan[s_zoom_q][1];
            show_manga_page(p); return;
        }
        if (dir < 0 && s_zoom_q > 0) {
            s_zoom_q--;
            s_zoom_cx = pan[s_zoom_q][0]; s_zoom_cy = pan[s_zoom_q][1];
            show_manga_page(p); return;
        }
    }
    int np = p + dir;
    if (np < 0 || np >= picco_manga_page_count()) {
        if (dir > 0 && picco_manga_page_count() > 0) {
            note_page_turn();   /* turned past the last page: finished */
            if (picco_manga_truncated())
                toast("More pages than fit here - not finished yet");
            else
                endcard_show(true);
        }
        else toast(picco_manga_page_count() > 0 ? "First page"
                                                : "No pages in this chapter");
        return;
    }
    note_page_turn();
    s_zoom_q = dir > 0 ? 0 : 3;
    if (s_manga_zoom) {
        static const int pan[4][2] = {{750,250},{250,250},{750,750},{250,750}};
        s_zoom_cx = pan[s_zoom_q][0]; s_zoom_cy = pan[s_zoom_q][1];
    }
    show_manga_page(np);
    s_manga_page_saved = np;
    s_turn_dir = dir; s_turn_frame = 0; s_turn_next_us = 0;
}

/* The manga footer slider: 40 tap steps across the whole chapter. */
static void manga_seek_to(int page)
{
    int count = picco_manga_page_count();
    if (count <= 0) return;
    page = picco_manga_jump(page, 0, count);   /* clamp */
    ESP_LOGI("picco.hub", "manga seek page %d/%d", page + 1, count);
    /* Seeking is not un-zooming: the old code silently dropped 2x
     * (but left the per-series pref on, so it came back next open).
     * Keep zoom, restart the pan at the first quarter. */
    s_zoom_q = 0;
    if (s_manga_zoom) { s_zoom_cx = 750; s_zoom_cy = 250; }
    picco_manga_set_current(page);   /* save .mpos even if decode fails */
    char msg[48];
    snprintf(msg, sizeof(msg), "pg %d/%d %d%%", page + 1, count,
             picco_manga_pct(page, count));
    toast(msg);
    show_manga_page(page);
    s_manga_page_saved = page;
    request_draw();
}
static void on_manga_slider(const freeink::ui::ActionEvent &ev, void *)
{
    int count = picco_manga_page_count();
    if (count <= 0) return;
    int step = (int)(ev.action - ACT_PICCO_MANGA_SLIDER_BASE);
    manga_seek_to(picco_manga_page_for_step(step, count));
}

/* Manga stats bar: <  slider  > on one row, file name and page x of y below.
 * Drawn over the bottom of the page; the page itself is fit whole above it
 * in the bitmap, so nothing is cropped by the bar except its lowest strip. */
static void draw_manga_footer(Screen &screen)
{
    auto &t = screen.frame().target();
    const int bar_y = g_h - 108;
    t.fill(Rect{0, (int16_t)bar_y, (int16_t)g_w, 108},
           Paint::solid(Color::White));
    t.fill(Rect{0, (int16_t)bar_y, (int16_t)g_w, 2},
           Paint::solid(Color::Black));
    /* Jump row, centered for thumbs (Harry): |<  -10  +10  >| */
    draw_button(screen, Rect{64, (int16_t)(bar_y + 6), 56, 44},
                "|<", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 7));
    draw_button(screen, Rect{128, (int16_t)(bar_y + 6), 104, 44},
                "-10", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 5),
                true);
    draw_button(screen, Rect{248, (int16_t)(bar_y + 6), 104, 44},
                "+10", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 6),
                true);
    draw_button(screen, Rect{360, (int16_t)(bar_y + 6), 56, 44},
                ">|", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 8));
    /* Slider row: < slider > with exact-partition tap steps. */
    draw_button(screen, Rect{8, (int16_t)(bar_y + 56), 56, 44},
                "<", ACT_PICCO_READ_PREV);
    draw_button(screen, Rect{(int16_t)(g_w - 64),
                             (int16_t)(bar_y + 56), 56, 44},
                ">", ACT_PICCO_READ_NEXT);
    int count = picco_manga_page_count();
    int page = picco_manga_current_page();
    if (page < 0) page = 0;
    if (count > 0 && page >= count) page = count - 1;   /* stale idx: knob/stats stay in range */
    const int sx = 76, sw = g_w - 152;
    t.fill(Rect{(int16_t)sx, (int16_t)(bar_y + 72), (int16_t)sw, 4},
           Paint::solid(Color::DarkGray));
    /* Gauge ticks every 10% (1000-page chapters: pg 440/1024 43%). */
    for (int pc = 0; pc <= 100; pc += 10) {
        int tx = sx + sw * pc / 100;
        t.fill(Rect{(int16_t)tx, (int16_t)(bar_y + 66), 2,
                    (int16_t)(pc % 50 == 0 ? 16 : 10)},
               Paint::solid(Color::Black));
    }
    int knob = count > 1 ? sx + sw * page / (count - 1) : sx;
    t.fill(Rect{(int16_t)(knob - 7), (int16_t)(bar_y + 64), 14, 20},
           Paint::solid(Color::Black), 6);
    for (int i = 0; i < PICCO_MANGA_SLIDER_STEPS; ++i) {
        int x0 = sx + sw * i / PICCO_MANGA_SLIDER_STEPS;
        int x1 = sx + sw * (i + 1) / PICCO_MANGA_SLIDER_STEPS;
        screen.frame().hit(
            Rect{(int16_t)x0, (int16_t)(bar_y + 52),
                 (int16_t)(x1 - x0), 44},
            (freeink::ui::ActionId)(ACT_PICCO_MANGA_SLIDER_BASE + i));
    }
    char stats[40];
    snprintf(stats, sizeof(stats), "%spg %d/%d%s %d%%",
             s_manga_zoom ? "2x " : "",
             count > 0 ? page + 1 : 0, count,
             picco_manga_truncated() ? "+" : "",
             picco_manga_pct(page, count));
    int stats_w = text_width(FONT_M14, stats);
    char name[96], name_fit[96];
    strlcpy(name, picco_manga_page_name(), sizeof(name));
    /* Name ellipsizes clear of the stats, however wide they get
     * (pg 1024/1024 100% overlapped the old fixed reserve). */
    int name_w = sw - stats_w - 12;
    if (name_w < 40) name_w = 40;
    ellipsize_to(name_fit, sizeof(name_fit), FONT_M14, name, name_w);
    draw_text(sx, bar_y + 88, FONT_M14, name_fit, Color::DarkGray);
    draw_text(sx + sw - stats_w, bar_y + 88, FONT_M14, stats);
}

static void on_reader_menu(const freeink::ui::ActionEvent &ev, void *)
{
    int id = (int)(ev.action - ACT_PICCO_RMENU_BASE);
    if (id == 7 && !s_rmenu) { quick_toggle(); return; }   /* header tap / Close */
    if (id == 8 && s_quick) { s_quick = false; apply_orientation(); request_draw(); return; }
    if (id == 10) { request_draw(); return; }   /* overlay tap-blocker gap */
    bool manga = s_page == HUB_MANGA_READ;
    switch (id) {
    case 0:
    case 1: {
        sanitize_cfg();
        /* Leaving the fixed 16 px pixel font: step from Medium (its
         * size), not from whatever sans size was stored before it --
         * A+ used to jump pixel 16 straight to Huge 36. */
        if (s_cfg.font == 1) s_cfg.size = 1;
        if (id == 0 && s_cfg.size == 0) { toast("Smallest text"); break; }
        if (id == 1 && s_cfg.size >= 5) { toast("Largest text"); break; }
        s_cfg.size = (uint8_t)(s_cfg.size + (id == 0 ? -1 : 1));
        s_cfg.font = 0;
        s_last_page_valid = false;
        save_cfg_toast(); fontmap_save(s_doc_path);
        break;
    }
    case 2: sanitize_cfg(); s_cfg.spacing = (uint8_t)((s_cfg.spacing + 1) % 3); s_last_page_valid = false; save_cfg_toast(); break;
    case 3: sanitize_cfg(); s_cfg.margins = (uint8_t)((s_cfg.margins + 1) % 3); s_last_page_valid = false; save_cfg_toast(); break;
    case 4: case 5:
        s_rmenu = false;
        apply_key(id == 5 ? PICCO_KEY_NEXT_CHAPTER : PICCO_KEY_PREV_CHAPTER);
        return;
    case 6:
        if (manga) {
            s_manga_zoom = !s_manga_zoom;
            s_zoom_q = 0;
            s_zoom_cx = 750; s_zoom_cy = 250;
            zoom_remember_series();
            s_rmenu = false;
            show_manga_page(picco_manga_current_page());
            return;
        }
        sanitize_cfg();
        s_cfg.dark = !s_cfg.dark;
        save_cfg_toast();
        break;
    case 9: {   /* horizontal reading on/off; menu closes into it */
        s_landscape_read = !s_landscape_read;
        s_last_page_valid = false;
        bool saved = save_cfg();
        s_rmenu = false;
        apply_orientation();
        toast(!saved ? "Couldn't save - try again"
                     : s_landscape_read ? "Hold the Picco sideways"
                                        : "Upright reading");
        break;
    }
    default:   /* Close, or a tap below the menu */
        s_rmenu = false;
        break;
    }
    apply_orientation();
    request_draw();
}

static void render_text_reader(Screen &screen)
{
    char title[64];
    name_without_ext(picco_reader_title(), title, sizeof(title));
    if (!s_rmenu) {
        draw_header(screen, title, true);
        if (doc_is_news()) draw_trash_button(screen);
    }

    const FontId font = reader_font();
    size_t off = 0, total = 0;
    const char *txt = picco_reader_page_text(&off, &total);
    if (doc_is_news() && txt) {   /* no links on the Picco (Harry) */
        char *m = (char *)txt;
        for (size_t i = 0; m[i] && i < 16384; i++) {
            if (i == 0 || m[i - 1] == '\n') {
                const char *l = m + i;
                while (*l == ' ') l++;
                if (!strncmp(l, "http://", 7) ||
                    !strncmp(l, "https://", 8) ||
                    !strncmp(l, "www.", 4)) {
                    for (char *q = m + i; *q && *q != '\n'; q++)
                        *q = ' ';
                }
            }
        }
    }
    static const int SPACING[3] = {0, 4, 10}, MARGIN[3] = {8, 14, 28};
    const int body_y = 68, line_sp = SPACING[s_cfg.spacing % 3], mx = MARGIN[s_cfg.margins % 3];
    const int foot_h = s_cfg.zones == 2 ? 68 : 34;
    const int body_h = g_h - body_y - foot_h;
    int lh = line_height(font);
    if (lh < 8) lh = 16;   /* never divide by a broken metric */
    const int max_lines = body_h / (lh + line_sp);
    const Color ink = s_cfg.dark ? Color::White : Color::Black;
    if (s_cfg.dark) screen.frame().target().fill(Rect{0, 58, (int16_t)g_w, (int16_t)(g_h - 58)}, Paint::solid(Color::Black));
    const char *lead = txt;
    while (*lead == '\n' || *lead == ' ') lead++;
    if (strncmp(lead, "\x01IMG ", 5) == 0) {
        /* An EPUB picture: a page of its own. */
        const char *nl = strchr(lead, '\n');
        size_t plen = nl ? (size_t)(nl - lead - 5) : strlen(lead + 5);
        char ipath[96];
        if (plen >= sizeof(ipath)) plen = sizeof(ipath) - 1;
        memcpy(ipath, lead + 5, plen);
        ipath[plen] = '\0';
        static uint8_t *s_pic;
        static int s_pic_w, s_pic_h;
        static char s_pic_path[96];
        static int64_t s_pic_mtime;
        static int64_t s_pic_size;
        /* Key by mtime+size too: reconverting a book rewrites the
         * same .pim path, and the cached bitmap showed the old
         * picture until a different one replaced it. */
        struct stat pst;
        bool have_stat = stat(ipath, &pst) == 0;
        if (strcmp(s_pic_path, ipath) != 0 || !have_stat ||
            (int64_t)pst.st_mtime != s_pic_mtime ||
            (int64_t)pst.st_size != s_pic_size) {
            free(s_pic);
            s_pic = nullptr;
            s_pic_path[0] = '\0';
            if (picco_fmt_load_picture(ipath, &s_pic, &s_pic_w, &s_pic_h)) {
                strlcpy(s_pic_path, ipath, sizeof(s_pic_path));
                s_pic_mtime = have_stat ? (int64_t)pst.st_mtime : 0;
                s_pic_size = have_stat ? (int64_t)pst.st_size : 0;
            }
        }
        if (s_pic) {
            freeink::ui::BitmapRef bmp;
            bmp.data = s_pic;
            bmp.width = (uint16_t)s_pic_w;
            bmp.height = (uint16_t)s_pic_h;
            bmp.format = freeink::ui::BitmapFormat::BW1;
            bmp.progmem = false;
            /* Fit the body area: sideways the frame is 800x480 and
             * a 660 px picture overflowed header and footer. */
            int dw, dh, ox, oy;
            picco_bmp_fit_dims(s_pic_w, s_pic_h, g_w - 2 * mx, body_h,
                               &dw, &dh, &ox, &oy);
            Rect pr{(int16_t)(mx + ox), (int16_t)(body_y + oy),
                    (int16_t)dw, (int16_t)dh};
            screen.frame().target().fill(pr, Paint::solid(Color::White));
            screen.frame().target().bitmap(pr, bmp, freeink::ui::BitmapMode::Stretch);
        } else {
            draw_text_centered(g_w / 2, body_y + body_h / 2, FONT_M16, "(picture)", Color::DarkGray);
        }
        const char *end = nl ? nl + 1 : lead + strlen(lead);
        while (*end == '\n') end++;
        s_last_page_chars = (size_t)(end - txt);
        s_last_page_valid = true;
    } else {
        /* Text stops before the next picture: it starts a page of its own. */
        char *pic = nullptr;
        for (char *q = (char *)txt; *q && q < txt + 4096; ++q) {
            if (q[0] == '\n' && q[1] == '\x01' && strncmp(q + 1, "\x01IMG ", 5) == 0) { pic = q + 1; break; }
        }
        char saved = 0;
        if (pic) { saved = *pic; *pic = '\0'; }
        const char *end = draw_page(mx, body_y, g_w - 2 * mx, font, txt, max_lines, line_sp, ink);
        if (pic) *pic = saved;
        s_last_page_chars = end > txt ? (size_t)(end - txt) : 1;
        s_last_page_valid = true;
    }

    int pct = (total > 0) ? (int)((off * 100) / total) : 100;
    char foot[64];
    if (doc_is_news()) {
        if (!s_feed_count) feed_locate(0, NULL, 0);
        if (off == 0 && s_feed_pos > 0)
            snprintf(foot, sizeof(foot), "%d of %d  -  swipe up for the next story", s_feed_pos, s_feed_count);
        else if (s_feed_pos > 0)
            snprintf(foot, sizeof(foot), "%d of %d  -  %d%%", s_feed_pos, s_feed_count, pct);
        else
            snprintf(foot, sizeof(foot), "%d%%", pct);
    } else if (picco_reader_truncated()) {
        /* % of the loaded first 4 MB, not of the whole book. */
        snprintf(foot, sizeof(foot), "%d%% of first 4 MB", pct);
    } else {
        snprintf(foot, sizeof(foot), "%d%%", pct);
    }
    if (s_rmenu) {
        draw_text_centered(g_w / 2, g_h - 26, FONT_M14, foot, s_cfg.dark ? Color::White : Color::DarkGray);
        draw_reader_menu(screen, false);
        return;
    }
    if (s_cfg.zones == 2) {
        draw_text_centered(g_w / 2, g_h - 42, FONT_M14, foot,
                           s_cfg.dark ? Color::White : Color::DarkGray);
        draw_button(screen, Rect{14, (int16_t)(g_h - 58), 110, 46}, "< Prev", ACT_PICCO_READ_PREV);
        draw_button(screen, Rect{(int16_t)(g_w - 124), (int16_t)(g_h - 58), 110, 46}, "Next >", ACT_PICCO_READ_NEXT);
    } else {
        draw_text_centered(g_w / 2, g_h - 26, FONT_M14, foot, s_cfg.dark ? Color::White : Color::DarkGray);
        add_reader_zones(screen, 60, g_h - foot_h);
    }
    draw_reader_hint(screen, false);
}

/* Fresh news (live dash briefing) and Ask dash share this page.
 * Tap-driven protocol (Harry: NO typing): dash replies with bullet items
 * then an "OPTIONS:" block of numbered choices; the firmware renders the
 * bullets paged on top and the choices as big tap rows below. Tapping a
 * choice sends it back to dash as the next turn, same format again.
 * Live reply wins; before it lands (or link down) the cached briefing
 * shows, so the page is never blank. */

/* ---- Dash News resume / history / persistence ---- */
static bool news_ensure_archive(void)
{
    if (!s_news_archive)
        s_news_archive = (char *)heap_caps_calloc(
            1, NEWS_ARCHIVE_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_news_archive != nullptr;
}

static bool news_write_file(const char *path, const char *data)
{
    char tmp[128];
    snprintf(tmp, sizeof(tmp), "%s.part", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    size_t len = strlen(data);
    bool ok = fwrite(data, 1, len, f) == len;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp); return false; }
    /* .bak swap: FAT rename won't overwrite, and remove-first loses
     * the only archive/position/prefs copy if the rename fails. */
    char bak[128];
    snprintf(bak, sizeof(bak), "%s.bak", path);
    remove(bak);
    bool parked = rename(path, bak) == 0;
    if (rename(tmp, path) == 0) {
        if (parked) remove(bak);
        return true;
    }
    if (parked) rename(bak, path);
    remove(tmp);
    return false;
}

static void news_hist_path(int i, char *out, size_t cap)
{
    snprintf(out, cap, "/sdcard/.picco_state/dash-news-hist%d.txt", i);
}

/* Position only (every page turn): tiny write, hash-keyed so a
 * stale save can never resurrect a page in a different batch. */
static void news_save_pos(void)
{
    if (!picco_sd_mounted() || !s_news_archive || !s_news_archive[0]) return;
    mkdir("/sdcard/.picco_state", 0777);
    char buf[192];
    int n = snprintf(buf, sizeof(buf), "v2 %08lx %d %d %lld",
                     (unsigned long)picco_news_hash(s_news_archive),
                     s_news_resume_page, s_news_hist_count,
                     (long long)s_news_archive_epoch);
    for (int i = 0; i < s_news_hist_count && n > 0 &&
         n < (int)sizeof(buf) - 8; i++)
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, " %d",
                      s_news_hist[i].page);
    news_write_file("/sdcard/.picco_state/dash-news-pos.txt", buf);
}

/* Full state (batch adopted / appended / history changed). */
static void news_save_state(void)
{
    if (!picco_sd_mounted()) return;
    mkdir("/sdcard/.picco_state", 0777);
    if (s_news_archive && s_news_archive[0])
        news_write_file("/sdcard/.picco_state/dash-news-archive.txt",
                        s_news_archive);
    else {
        /* Remove the .bak too: news_read_file falls back to it,
         * so a crash-parked copy would resurrect a cleared batch. */
        remove("/sdcard/.picco_state/dash-news-archive.txt");
        remove("/sdcard/.picco_state/dash-news-archive.txt.bak");
    }
    for (int i = 0; i < NEWS_HISTORY_MAX; i++) {
        char path[96];
        news_hist_path(i, path, sizeof(path));
        if (i < s_news_hist_count && s_news_hist[i].body)
            news_write_file(path, s_news_hist[i].body);
        else {
            remove(path);
            char bak[104];
            snprintf(bak, sizeof(bak), "%s.bak", path);
            remove(bak);
        }
    }
    news_save_pos();
}

static char *news_read_one(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return nullptr;
    char *buf = (char *)heap_caps_calloc(1, NEWS_ARCHIVE_MAX,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { fclose(f); return nullptr; }
    /* Torn or oversize state must not load as a truncated batch
     * (its hash then mismatches and resume is discarded anyway,
     * but a truncated history body would adopt as-is). */
    if (fseek(f, 0, SEEK_END) != 0) { free(buf); fclose(f); return nullptr; }
    long sz = ftell(f);
    if (sz <= 0 || sz >= NEWS_ARCHIVE_MAX ||
        fseek(f, 0, SEEK_SET) != 0) {
        free(buf); fclose(f); return nullptr;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) { free(buf); return nullptr; }
    buf[rd] = '\0';
    return buf;
}

/* Crash mid-swap parks the only copy in .bak (main renamed away,
 * .part not yet in): fall back to it instead of losing the
 * archive/history/position/prefs until the next batch. */
static char *news_read_file(const char *path)
{
    char *buf = news_read_one(path);
    if (buf) return buf;
    char bak[128];
    snprintf(bak, sizeof(bak), "%s.bak", path);
    return news_read_one(bak);
}

/* Once per boot: restore archive + page + history from SD so
 * reopening Dash News (even after sleep/reboot) resumes. */
static void news_load_state(void)
{
    if (s_news_state_loaded) return;
    if (!picco_sd_mounted() || !news_ensure_archive()) return;
    /* Don't latch "loaded" yet: SD out (USB drive mode) or a torn
     * save must retry on remount, else a later save_state removes
     * the saved archive/history it never read. */
    if (s_news_archive[0]) {   /* live batch already in memory */
        s_news_state_loaded = true;
        return;
    }
    char *arch = news_read_file("/sdcard/.picco_state/dash-news-archive.txt");
    if (!arch) return;
    char *pos = news_read_file("/sdcard/.picco_state/dash-news-pos.txt");
    unsigned long saved_hash = 0;
    int saved_page = 0, hist_count = 0;
    int hist_pages[NEWS_HISTORY_MAX] = {0, 0, 0, 0};
    /* Strict bounded parse: sscanf %d/%lx on a torn huge digit run
     * is overflow UB, and a huge saved page pinned resume past the
     * end of every batch. */
    bool parsed = false;
    int64_t saved_epoch = 0;
    bool pos_v2 = pos && strncmp(pos, "v2 ", 3) == 0;
    if (pos && (pos_v2 || strncmp(pos, "v1 ", 3) == 0)) {
        const char *p = pos + 3;
        auto hexval = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        int ndig = 0;
        while (hexval(*p) >= 0 && ndig < 8) {
            saved_hash = (saved_hash << 4) | (unsigned long)hexval(*p);
            p++; ndig++;
        }
        auto num = [&p](int *out) -> bool {
            if (*p != ' ') return false;
            p++;
            if (*p < '0' || *p > '9') return false;
            long v = 0;
            while (*p >= '0' && *p <= '9') {
                v = v * 10 + (*p - '0');
                if (v > 100000) return false;
                p++;
            }
            *out = (int)v;
            return true;
        };
        parsed = ndig == 8 && num(&saved_page) && num(&hist_count);
        if (parsed && pos_v2) {
            /* Archive epoch (preload staleness): bounded digits. */
            if (*p == ' ') {
                p++;
                long long v = 0;
                int nd = 0;
                while (*p >= '0' && *p <= '9' && nd < 12) {
                    v = v * 10 + (*p - '0');
                    p++; nd++;
                }
                if (nd && v <= 4102444800LL) saved_epoch = v;
            }
        }
        if (parsed && saved_page > 99) saved_page = 99;
        if (parsed) {
            if (hist_count > NEWS_HISTORY_MAX) hist_count = NEWS_HISTORY_MAX;
            for (int i = 0; i < hist_count; i++)
                if (!num(&hist_pages[i])) hist_pages[i] = 0;
                else if (hist_pages[i] > 99) hist_pages[i] = 99;
        }
    }
    if (!parsed || (uint32_t)saved_hash != picco_news_hash(arch) ||
        saved_page < 0) {
        /* Torn/mismatched position (crash between the archive and
         * pos writes in save_state): the archive itself is whole
         * (.part swap), so salvage it at page 1 and probe the
         * history files instead of discarding the batch — the
         * next save_state then overwrote what was never read. */
        saved_page = 0;
        saved_epoch = 0;   /* unknown age: refresh on next open */
        hist_count = NEWS_HISTORY_MAX;
        for (int i = 0; i < NEWS_HISTORY_MAX; i++) hist_pages[i] = 0;
    }
    s_news_state_loaded = true;
    strlcpy(s_news_archive, arch, NEWS_ARCHIVE_MAX);
    free(arch);
    free(pos);
    s_news_resume_page = saved_page;
    s_news_page = saved_page;
    s_news_archive_epoch = saved_epoch;
    for (int i = 0; i < hist_count; i++) {
        char path[96];
        news_hist_path(i, path, sizeof(path));
        char *body = news_read_file(path);
        if (!body) continue;   /* one torn hist file, keep the rest */
        s_news_hist[s_news_hist_count].body = body;
        s_news_hist[s_news_hist_count].page = hist_pages[i];
        s_news_hist_count++;
    }
}

static void news_set_page(int page)
{
    if (page < 0) page = 0;
    s_news_page = page;
    s_news_resume_page = page;
    news_save_pos();
}

static void news_push_history(void)
{
    if (!s_news_archive || !s_news_archive[0]) return;
    /* No duplicate snapshot when a jump fails and Harry retries. */
    if (s_news_hist_count > 0) {
        NewsHist &top = s_news_hist[s_news_hist_count - 1];
        if (top.page == s_news_resume_page && top.body &&
            strcmp(top.body, s_news_archive) == 0)
            return;
    }
    if (s_news_hist_count == NEWS_HISTORY_MAX) {
        free(s_news_hist[0].body);
        memmove(&s_news_hist[0], &s_news_hist[1],
                (NEWS_HISTORY_MAX - 1) * sizeof(NewsHist));
        s_news_hist_count--;
    }
    char *copy = (char *)heap_caps_calloc(1, strlen(s_news_archive) + 1,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!copy) return;
    strcpy(copy, s_news_archive);
    s_news_hist[s_news_hist_count].body = copy;
    s_news_hist[s_news_hist_count].page = s_news_resume_page;
    s_news_hist_count++;
}

/* A jump (Fresh / grid topic / option / past-the-end): remember
 * where Harry was, clear the position for the new batch. The old
 * batch stays on screen until the new body actually arrives. */
static void news_begin_new_batch(void)
{
    news_load_state();
    news_push_history();
    s_news_old_hash = picco_news_hash(s_news_archive);
    s_news_expect_new = true;
    s_news_adopting = false;
    s_news_append_pending = false;
    s_news_prepend_pending = false;
    s_news_retry_prepend = false;
    s_news_retry_append = false;
    news_save_state();
}

static void news_prefs_load(void);

static int news_archive_count(void)
{
    return s_news_archive ? picco_news_article_count(s_news_archive) : 0;
}

static void news_read_save(void)
{
    if (!picco_sd_mounted()) return;
    mkdir("/sdcard/.picco_state", 0777);
    char buf[128 * 10];
    buf[0] = '\0';
    for (int i = 0; i < s_news_read_count; i++) {
        char line[16];
        snprintf(line, sizeof(line), "%08lx\n",
                 (unsigned long)s_news_read_hashes[i]);
        strlcat(buf, line, sizeof(buf));
    }
    news_write_file("/sdcard/.picco_state/dash-news-read.txt", buf);
}

static void news_read_load(void)
{
    if (s_news_read_loaded || !picco_sd_mounted()) return;
    s_news_read_loaded = true;
    char *txt = news_read_file("/sdcard/.picco_state/dash-news-read.txt");
    if (!txt) return;
    const char *p = txt;
    while (*p && s_news_read_count < 128) {
        unsigned long v = 0;
        int nd = 0;
        while (nd < 8) {
            char c = p[nd];
            int d = (c >= '0' && c <= '9') ? c - '0'
                  : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                  : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
            if (d < 0) break;
            v = (v << 4) | (unsigned long)d;
            nd++;
        }
        if (nd == 8 && v &&
            !picco_news_hash_is_read(s_news_read_hashes, s_news_read_count,
                                (uint32_t)v))
            s_news_read_hashes[s_news_read_count++] = (uint32_t)v;
        while (*p && *p != '\n') p++;
        if (*p == '\n') p++;
    }
    free(txt);
}

static int news_unread_count(void)
{
    news_read_load();
    if (!s_news_archive || !s_news_archive[0]) return 0;
    return picco_news_unread_count(s_news_archive, s_news_read_hashes,
                                   s_news_read_count);
}

static int news_unread_badge(void)
{
    news_load_state();
    /* Home redraws for the pet animation: cache on the tuple that
     * changes when articles land or get read/trimmed/deleted. */
    static int cached = -1, c_count = -1, c_read = -1;
    static int64_t c_epoch = -1;
    int count = news_archive_count();
    if (cached >= 0 && count == c_count &&
        s_news_read_count == c_read && s_news_archive_epoch == c_epoch)
        return cached;
    cached = news_unread_count();
    c_count = count;
    c_read = s_news_read_count;
    c_epoch = s_news_archive_epoch;
    return cached;
}

/* Drop the oldest-read articles past the 25 keep (Harry): the
 * read lane is a deletion queue, not a second archive. */
static void news_trim_read(void)
{
    if (!s_news_archive || !s_news_archive[0]) return;
    for (;;) {
        uint32_t hashes[PICCO_NEWS_MAX_ARTICLES];
        int nh = picco_news_article_hashes(s_news_archive, hashes,
                                           PICCO_NEWS_MAX_ARTICLES);
        int present = 0, oldest = -1, oldest_at = -1;
        for (int i = 0; i < s_news_read_count; i++) {
            for (int j = 0; j < nh; j++)
                if (hashes[j] == s_news_read_hashes[i]) {
                    present++;
                    if (oldest < 0) { oldest = i; oldest_at = j; }
                    break;
                }
        }
        if (present <= PICCO_NEWS_READ_KEEP || oldest < 0) return;
        uint32_t drop = s_news_read_hashes[oldest];
        char *tmp = (char *)heap_caps_calloc(
            1, NEWS_ARCHIVE_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!tmp) return;
        int kept = picco_news_drop_articles(tmp, NEWS_ARCHIVE_MAX,
                                            s_news_archive, &drop, 1);
        if (kept > 0 || !tmp[0]) memcpy(s_news_archive, tmp,
                                         NEWS_ARCHIVE_MAX);
        free(tmp);
        memmove(&s_news_read_hashes[oldest],
                &s_news_read_hashes[oldest + 1],
                (size_t)(s_news_read_count - oldest - 1) * sizeof(uint32_t));
        s_news_read_count--;
        /* Only a drop before the article on screen shifts it;
         * trimming a later read article moved Harry back one. */
        if (oldest_at >= 0 && oldest_at < s_news_page) s_news_page--;
        s_news_resume_page = s_news_page;
        news_read_save();
        news_save_state();
    }
}

/* The article on screen moves to the READ lane (Next / leaving /
 * Back). Fresh news only: themed batches keep no read lane. */
static void news_mark_current_read(void)
{
    if (!s_news_mode || news_themed() || !s_news_archive ||
        !s_news_archive[0])
        return;
    news_read_load();
    uint32_t hashes[PICCO_NEWS_MAX_ARTICLES];
    int nh = picco_news_article_hashes(s_news_archive, hashes,
                                       PICCO_NEWS_MAX_ARTICLES);
    if (s_news_page < 0 || s_news_page >= nh) return;
    uint32_t h = hashes[s_news_page];
    if (picco_news_hash_is_read(s_news_read_hashes, s_news_read_count, h))
        return;
    if (s_news_read_count >= 128) {
        memmove(&s_news_read_hashes[0], &s_news_read_hashes[1],
                127 * sizeof(uint32_t));
        s_news_read_count = 127;
    }
    s_news_read_hashes[s_news_read_count++] = h;
    news_read_save();
    news_trim_read();
}

/* 2-minute mode (Harry): top 5 unread, big text, no grid.
 * Sequence is dynamic (next unread matching the topic filter),
 * so a background prepend shifting indices cannot break it. */
static void news_2min_enter(void)
{
    if (!s_news_mode || news_themed() || !news_ensure_archive() ||
        !s_news_archive[0]) {
        toast("No articles yet");
        return;
    }
    news_read_load();
    int first = picco_news_next_unread_topic(
        s_news_archive, s_news_read_hashes, s_news_read_count, -1,
        s_news_topic_filter);
    if (first < 0) {
        toast(s_news_topic_filter == PICCO_NEWS_TOPIC_ALL
                  ? "All caught up!"
                  : "None unread in this topic");
        return;
    }
    s_news_2min = true;
    s_news_2min_left = 5;
    s_news_lanes_view = false;
    news_set_page(first);
    toast("2-minute: top 5 unread");
    request_draw();
}

static void news_2min_exit(const char *msg)
{
    s_news_2min = false;
    s_news_2min_left = 0;
    if (msg) toast(msg);
    request_draw();
}

static void news_delete_all_read(void)
{
    news_read_load();
    if (!s_news_archive || !s_news_archive[0] || s_news_read_count == 0) {
        toast("Nothing read yet");
        return;
    }
    char *tmp = (char *)heap_caps_calloc(
        1, NEWS_ARCHIVE_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tmp) { toast("Out of memory"); return; }
    int before = news_archive_count();
    int kept = picco_news_drop_articles(tmp, NEWS_ARCHIVE_MAX,
                                        s_news_archive,
                                        s_news_read_hashes,
                                        s_news_read_count);
    memcpy(s_news_archive, tmp, NEWS_ARCHIVE_MAX);
    free(tmp);
    s_news_read_count = 0;
    news_read_save();
    int first = picco_news_first_unread(s_news_archive,
                                        s_news_read_hashes, 0);
    news_set_page(first >= 0 ? first : 0);
    news_save_state();
    char msg[48];
    snprintf(msg, sizeof(msg), "Deleted %d read article%s",
             before - kept, before - kept == 1 ? "" : "s");
    toast(msg);
    request_draw();
}

/* Land a fetched batch in the archive. Prepend: newest first,
 * cached articles shift down toward the 100 cap (tap New /
 * sleep preload / stale refresh). Append: continuation behind
 * the cached articles, rolling the oldest front off at the cap
 * (top-up while reading). Deduped by headline either way.
 * Page: jump to #1 when asked (or still on #1), else shift so
 * the article on screen stays on screen. False when the body
 * holds no bullet articles (caller falls back to raw adopt). */
static bool news_merge_into_archive(const char *body, bool prepend,
                                    bool jump)
{
    if (!news_ensure_archive() || !body || !body[0]) return false;
    char *tmp = (char *)heap_caps_calloc(1, NEWS_ARCHIVE_MAX,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tmp) return false;
    int first_included = 0, dropped = 0, added = 0, total = 0;
    if (prepend)
        total = picco_news_merge(tmp, NEWS_ARCHIVE_MAX, body,
                                 s_news_archive,
                                 PICCO_NEWS_MAX_ARTICLES, &first_included);
    else if (news_archive_count() >= PICCO_NEWS_MAX_ARTICLES)
        total = picco_news_merge_roll_append(
            tmp, NEWS_ARCHIVE_MAX, s_news_archive, body,
            PICCO_NEWS_MAX_ARTICLES, &dropped, &added);
    else
        total = picco_news_merge(tmp, NEWS_ARCHIVE_MAX, s_news_archive,
                                 body, PICCO_NEWS_MAX_ARTICLES, NULL);
    if (total <= 0 || !tmp[0]) { free(tmp); return false; }
    memcpy(s_news_archive, tmp, NEWS_ARCHIVE_MAX);
    free(tmp);
    /* Epoch is the Fresh-news preload stamp: a themed top-up
     * must not make a Trivia archive look like fresh news. */
    time_t now = time(nullptr);
    if (!news_themed() && now > 1700000000)
        s_news_archive_epoch = (int64_t)now;
    s_news_total = total;
    if (prepend) {
        if (jump || s_news_page <= 0) news_set_page(0);
        else news_set_page(s_news_page + first_included > 99
                               ? 99 : s_news_page + first_included);
    } else if (dropped > 0) {
        news_set_page(s_news_page > dropped ? s_news_page - dropped : 0);
    }
    news_save_state();
    ESP_LOGI("picco.hub", "dash news %s: %d articles ready",
             prepend ? "prepend" : "top-up", total);
    return true;
}

/* Prompt dash for a fresh batch on our own (Harry: automatic):
 * it prepends as the new #1.. when it lands; the cached archive
 * stays on screen meanwhile, never a blank fetching page. */
static bool news_start_prepend(bool jump)
{
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    if (ms.busy || s_news_prepend_pending || s_news_append_pending)
        return false;
    news_load_state();
    news_prefs_load();
    s_news_old_hash = picco_news_hash(s_news_body);
    s_news_prepend_pending = true;
    s_news_prepend_jump = jump;
    s_news_retry_prepend = true;
    s_news_retry_append = false;
    if (picco_muse_fresh_news() != ESP_OK) {
        s_news_prepend_pending = false;
        return false;
    }
    return true;
}

/* Sleep preload due? Empty archive, fewer than 100 ready, or
 * the newest batch is over an hour old. Themed archives are
 * left alone (a Trivia batch must not fill with news). */
static bool news_preload_due(void)
{
    if (news_themed()) return false;
    news_load_state();
    if (!s_news_archive || !s_news_archive[0]) return true;
    if (news_archive_count() < PICCO_NEWS_MAX_ARTICLES) return true;
    return picco_news_stale((int64_t)time(nullptr),
                            s_news_archive_epoch, 3600);
}

/* Land a sleep-preload batch (no render happened to adopt it).
 * Returns articles ready, 0 when nothing landed. */
static int news_preload_adopt(void)
{
    if (!s_news_prepend_pending) return news_archive_count();
    s_news_prepend_pending = false;
    const char *body = news_body_and_options(picco_muse_reply(), true);
    if (!picco_news_has_text(body) ||
        picco_news_hash(body) == s_news_old_hash)
        return 0;
    s_news_live_seen_hash = picco_news_hash(body);
    if (!news_merge_into_archive(body, true, true)) {
        if (!news_ensure_archive()) return 0;
        /* No bullet articles in the reply (dash asked a question
         * back, error text): never replace up to 100 ready
         * articles with it. Raw-adopt only into an empty archive. */
        if (s_news_archive[0]) {
            ESP_LOGW("picco.hub",
                     "quiet news preload: no articles in reply, keeping %d",
                     news_archive_count());
            return news_archive_count();
        }
        strlcpy(s_news_archive, body, NEWS_ARCHIVE_MAX);
        time_t now = time(nullptr);
        if (now > 1700000000) s_news_archive_epoch = (int64_t)now;
        news_set_page(0);
        news_save_state();
    }
    return news_archive_count();
}

/* Next-batch prompt, on-theme: a Trivia/Adventure/History batch
 * must not prefetch (or end-load) into Fresh news. */
static void news_more_prompt(char *out, size_t cap)
{
    if (news_themed())
        snprintf(out, cap,
                 "More %s - next 25 article doomscroll batch, same "
                 "theme and format, do not switch to news",
                 s_news_theme);
    else
        strlcpy(out, "More articles - next 25 article doomscroll batch",
                cap);
}

/* Keep loading them (Harry): top the archive up toward 100 in
 * the background while reading, then roll-append near the end.
 * Themed batches keep the old near-the-end prefetch only. The
 * attempt cap stops a duplicate/short reply chain-fetching. */
static bool news_start_topup(void)
{
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    if (ms.busy || s_news_append_pending || s_news_prepend_pending)
        return false;
    s_news_old_hash = picco_news_hash(s_news_body);
    s_news_append_pending = true;
    s_news_retry_append = true;
    s_news_retry_prepend = false;
    char more[160];
    news_more_prompt(more, sizeof(more));
    if (picco_muse_tap_option(more, !news_themed()) != ESP_OK) {
        s_news_append_pending = false;
        return false;
    }
    s_news_topup_attempts++;
    return true;
}

static void news_maybe_prefetch(void)
{
    if (!s_news_mode || !news_ensure_archive() || !s_news_archive[0]) return;
    if (s_news_topup_attempts >= 4) return;
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    int total = news_archive_count();
    if (news_themed() && total - (s_news_page + 1) > 11) return;
    if (!picco_news_should_prefetch(
            s_news_page, total,
            s_news_append_pending || s_news_prepend_pending, ms.busy))
        return;
    news_start_topup();
}

/* Next article; at the end the same swipe/button loads more
 * automatically (Harry: doomscroll never dead-ends). */
static void news_next_action(void)
{
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    if (s_news_lanes_view) {   /* lane paging, not article turn */
        s_news_lane_offset += 9;
        request_draw();
        return;
    }
    if (s_news_2min && s_news_mode && !news_themed()) {
        int cur = s_news_page;
        news_mark_current_read();
        if (--s_news_2min_left <= 0) {
            s_news_lanes_view = true;
            s_news_lane_offset = 0;
            news_2min_exit("2-minute done - nice");
            return;
        }
        int next = picco_news_next_unread_topic(
            s_news_archive, s_news_read_hashes, s_news_read_count,
            cur, s_news_topic_filter);
        if (next < 0) {   /* ran out before 5: finish line */
            s_news_lanes_view = true;
            s_news_lane_offset = 0;
            news_2min_exit("All caught up!");
            if (!ms.busy && !s_news_append_pending &&
                !s_news_prepend_pending) {
                s_news_topup_attempts = 0;
                news_start_prepend(true);
            }
            return;
        }
        news_set_page(next);
        request_draw();
        return;
    }
    news_mark_current_read();   /* read -> right lane */
    if (s_news_mode && !news_themed() && news_archive_count() > 0 &&
        news_unread_count() == 0 && !ms.busy &&
        !s_news_append_pending && !s_news_prepend_pending) {
        /* Finish line (Harry): unread zero, dash celebrates and
         * the next batch loads itself. */
        toast("All caught up! dash is fetching more");
        s_news_topup_attempts = 0;
        if (!news_start_prepend(true) && !news_start_topup())
            toast("All caught up!");
        request_draw();
        return;
    }
    if (s_news_has_next && s_news_page + 1 < PICCO_NEWS_MAX_ARTICLES) {
        if (s_news_mode) {
            news_set_page(s_news_page + 1);
            news_maybe_prefetch();
        } else {
            s_news_page++;
        }
    } else if (ms.busy && s_news_mode) {
        toast("dash is fetching - one moment");
    } else if (!ms.busy && s_news_mode && !s_news_append_pending &&
               !s_news_prepend_pending) {
        if (news_archive_count() >= 20) {
            /* End of the cached run: load more behind it (roll
             * at the cap) instead of replacing the archive, so
             * reading flows on with no fetching screen. */
            s_news_topup_attempts = 0;
            if (news_start_topup())
                toast("Loading more articles...");
        } else {
            news_begin_new_batch();
            char more[160];
            news_more_prompt(more, sizeof(more));
            if (picco_muse_tap_option(more, !news_themed()) != ESP_OK)
                s_news_expect_new = false;
            toast("Loading more articles...");
        }
    }
    request_draw();
}

/* Back: previous batch at the article Harry left it. Cancels a
 * still-loading jump so its reply can't replace what he went
 * back to. Returns false when there is no history. */
static bool news_go_back(void)
{
    news_mark_current_read();
    while (s_news_hist_count > 0) {
        NewsHist top = s_news_hist[s_news_hist_count - 1];
        bool same_as_current = s_news_archive && top.body &&
                               strcmp(top.body, s_news_archive) == 0 &&
                               top.page == s_news_resume_page &&
                               !s_news_expect_new;
        s_news_hist_count--;
        if (same_as_current || !top.body || !top.body[0]) {
            free(top.body);
            continue;
        }
        if (s_news_expect_new || s_news_adopting || s_news_append_pending ||
            s_news_prepend_pending) {
            picco_muse_cancel();
            const char *partial =
                news_body_and_options(picco_muse_reply(), false);
            if (partial[0])
                s_news_live_seen_hash = picco_news_hash(partial);
            s_news_expect_new = false;
            s_news_adopting = false;
            s_news_append_pending = false;
            s_news_prepend_pending = false;
        }
        if (!news_ensure_archive()) { free(top.body); return false; }
        strlcpy(s_news_archive, top.body ? top.body : "", NEWS_ARCHIVE_MAX);
        s_news_archive_epoch = 0;   /* restored batch: age unknown */
        free(top.body);
        news_set_page(top.page);
        news_save_state();
        toast("Back to previous articles");
        return true;
    }
    return false;
}


/* Thumbs up/down topic preferences (Dash News / History / Trivia /
 * Adventure): persisted on SD, fed into every doomscroll prompt. */
#define NEWS_PREF_MAX 40
struct NewsPref { char topic[48]; int score; };
static EXT_RAM_BSS_ATTR NewsPref s_news_prefs[NEWS_PREF_MAX];
static int s_news_pref_count = 0;
static bool s_news_prefs_loaded = false;

static void news_prefs_publish(void)
{
    char more[256] = "", less[256] = "";
    for (int i = 0; i < s_news_pref_count; i++) {
        char *dst = s_news_prefs[i].score > 0 ? more
                    : s_news_prefs[i].score < 0 ? less : nullptr;
        if (!dst) continue;
        /* Whole topics only: a byte-truncated tail topic (or split
         * UTF-8) in the prompt teaches dash a topic Harry never
         * thumbed. */
        size_t need = strlen(dst) + (dst[0] ? 2 : 0) +
                      strlen(s_news_prefs[i].topic);
        if (need >= 256) continue;
        if (dst[0]) strlcat(dst, ", ", 256);
        strlcat(dst, s_news_prefs[i].topic, 256);
    }
    char buf[512];
    snprintf(buf, sizeof(buf), "more of: %s. less of: %s.",
             more[0] ? more : "(nothing yet)",
             less[0] ? less : "(nothing yet)");
    picco_muse_set_prefs(buf);
}

static void news_prefs_load(void)
{
    if (s_news_prefs_loaded) return;
    if (picco_sd_mounted()) {
        /* Latch only with the card in: SD-out load published empty
         * prefs and a later thumb overwrote the file with just
         * the in-memory subset. */
        s_news_prefs_loaded = true;
        FILE *f = fopen("/sdcard/.picco_state/dash-news-prefs.txt", "rb");
        if (!f)   /* crash mid-swap parked the only copy in .bak */
            f = fopen("/sdcard/.picco_state/dash-news-prefs.txt.bak", "rb");
        if (f) {
            char line[96];
            while (s_news_pref_count < NEWS_PREF_MAX &&
                   fgets(line, sizeof(line), f)) {
                size_t ll = strlen(line);
                if (ll == sizeof(line) - 1 && line[ll - 1] != '\n') {
                    int ch;   /* over-long: skip tail, don't parse it */
                    while ((ch = fgetc(f)) != EOF && ch != '\n') {}
                    continue;
                }
                char *tab = strchr(line, '\t');
                if (!tab || tab == line) continue;
                *tab = '\0';
                /* Strict score: atoi on a torn huge run is UB. */
                const char *sp = tab + 1;
                bool neg = *sp == '-';
                if (neg) sp++;
                if (*sp < '1' || *sp > '9') continue;
                int score = 0;
                bool bad = false;
                for (; *sp && *sp != '\n' && *sp != '\r'; sp++) {
                    if (*sp < '0' || *sp > '9' || score > 100) { bad = true; break; }
                    score = score * 10 + (*sp - '0');
                }
                if (bad || !score) continue;
                if (neg) score = -score;
                size_t tl = picco_news_utf8_fit(line, 47);
                if (!tl) continue;
                bool dup = false;
                for (int i = 0; i < s_news_pref_count && !dup; i++)
                    dup = strlen(s_news_prefs[i].topic) == tl &&
                          strncasecmp(s_news_prefs[i].topic, line, tl) == 0;
                if (dup) continue;
                memcpy(s_news_prefs[s_news_pref_count].topic, line, tl);
                s_news_prefs[s_news_pref_count].topic[tl] = '\0';
                s_news_prefs[s_news_pref_count].score =
                    picco_news_pref_apply(0, score);
                s_news_pref_count++;
            }
            fclose(f);
        }
    }
    news_prefs_publish();
}

static void news_thumb(int delta)
{
    news_prefs_load();
    if (!s_news_prefs_loaded) {
        toast("SD card out - topic not saved");
        return;
    }
    const char *raw_topic = s_news_sugg_count > 0 ? s_news_sugg[0]
                                                  : s_news_headline;
    /* A tab/control in the topic split the prefs file record
     * (topic<TAB>score) and the pref vanished on reboot. */
    char topic_buf[72];
    strlcpy(topic_buf, raw_topic, sizeof(topic_buf));
    for (char *c = topic_buf; *c; c++)
        if ((unsigned char)*c < ' ') *c = ' ';
    char *topic = topic_buf;
    while (*topic == ' ') topic++;
    /* Stored topics cap at 47: truncate BEFORE the lookup, else a
     * long headline never matched its stored copy and every thumb
     * added a duplicate entry, splitting the score. */
    topic[picco_news_utf8_fit(topic, 47)] = '\0';
    size_t tn = strlen(topic);
    while (tn && topic[tn - 1] == ' ') topic[--tn] = '\0';
    if (!topic[0]) { toast("No topic yet"); return; }
    int idx = -1;
    for (int i = 0; i < s_news_pref_count; i++)
        if (!strcasecmp(s_news_prefs[i].topic, topic)) idx = i;
    if (idx < 0) {
        if (s_news_pref_count == NEWS_PREF_MAX) {
            memmove(&s_news_prefs[0], &s_news_prefs[1],
                    (NEWS_PREF_MAX - 1) * sizeof(NewsPref));
            s_news_pref_count--;
        }
        idx = s_news_pref_count++;
        size_t tl = picco_news_utf8_fit(topic, 47);
        memcpy(s_news_prefs[idx].topic, topic, tl);
        s_news_prefs[idx].topic[tl] = '\0';
        s_news_prefs[idx].score = 0;
    }
    s_news_prefs[idx].score =
        picco_news_pref_apply(s_news_prefs[idx].score, delta);
    if (picco_sd_mounted()) {
        mkdir("/sdcard/.picco_state", 0777);
        char buf[NEWS_PREF_MAX * 56];
        buf[0] = '\0';
        for (int i = 0; i < s_news_pref_count; i++) {
            char line[64];
            snprintf(line, sizeof(line), "%.47s\t%d\n",
                     s_news_prefs[i].topic, s_news_prefs[i].score);
            strlcat(buf, line, sizeof(buf));
        }
        news_write_file("/sdcard/.picco_state/dash-news-prefs.txt", buf);
    }
    news_prefs_publish();
    char msg[80];
    snprintf(msg, sizeof(msg), "%s %.*s",
             delta > 0 ? "More" : "Less",
             (int)picco_news_utf8_fit(s_news_prefs[idx].topic, 40),
             s_news_prefs[idx].topic);
    toast(msg);
    request_draw();
}

static void open_dash_news(bool force)
{
    s_news_mode = true;
    s_news_2min = false;
    bool was_themed = news_themed();
    char prev_theme[16], prev_prompt[160];
    strlcpy(prev_theme, s_news_theme, sizeof(prev_theme));
    strlcpy(prev_prompt, s_news_theme_prompt, sizeof(prev_prompt));
    news_load_state();
    news_prefs_load();
    s_news_offsets[0] = 0;
    s_news_topup_attempts = 0;
    picco_muse_state_t st = {};
    picco_muse_get_state(&st);
    if (was_themed && st.busy) {
        /* A themed turn is still in flight: clearing the theme
         * here adopted its reply as Fresh news, and the next
         * open topped the Trivia archive up with news. Stay on
         * the themed page until it lands. */
        toast("dash is fetching - one moment");
        enter_page(HUB_MUSE_CHAT);
        return;
    }
    strlcpy(s_news_theme, "Fresh news", sizeof(s_news_theme));
    s_news_theme_prompt[0] = '\0';
    bool have_batch = s_news_archive && s_news_archive[0] && !was_themed;
    if (was_themed && s_news_archive && s_news_archive[0]) {
        /* Archive holds a Trivia/Adventure/History batch: push it
         * to Back history and fetch news, never top it up with
         * news articles or show it as Fresh news. */
        news_begin_new_batch();
        if (picco_muse_fresh_news() != ESP_OK) {
            s_news_expect_new = false;
            /* Fetch never started: the archive is still the themed
             * batch, so the theme must say so again. */
            strlcpy(s_news_theme, prev_theme, sizeof(s_news_theme));
            strlcpy(s_news_theme_prompt, prev_prompt,
                    sizeof(s_news_theme_prompt));
            toast("dash is busy or offline");
        }
        enter_page(HUB_MUSE_CHAT);
        return;
    }
    /* Latest on 1 (Harry): the preloaded archive renders
     * instantly at the newest article, never a fetching screen
     * when a batch exists - a 2-minute session just reads.
     * Two-lane: land on the newest UNREAD article. */
    s_news_lanes_view = false;
    if (have_batch) {
        news_read_load();
        int first = picco_news_first_unread(s_news_archive,
                                            s_news_read_hashes,
                                            s_news_read_count);
        news_set_page(first >= 0 ? first : 0);
    }
    if (!st.busy && force) {
        /* New: fresh batch prepends as the new #1.., cached
         * articles shift down toward 100, jump to newest. */
        if (!news_start_prepend(true))
            toast("dash is busy or offline");
    } else if (!st.busy && have_batch) {
        /* Refresh in the background only if stale; otherwise
         * keep topping up toward 100 ready. */
        if (picco_news_stale((int64_t)time(nullptr),
                             s_news_archive_epoch, 3600))
            news_start_prepend(false);
        else
            news_maybe_prefetch();
    } else if (!st.busy && !have_batch) {
        /* Sync pauses / cards finish first: the turn queues inside
         * picco_muse_text instead of silently showing cache. */
        s_news_expect_new = true;
        s_news_old_hash = 0;
        if (picco_muse_fresh_news() != ESP_OK && !heavy_busy_what()) {
            s_news_expect_new = false;
            picco_briefing_refresh_start();   /* fallback: cron briefing.txt */
        }
    }
    enter_page(HUB_MUSE_CHAT);
}

/* Trivia / Adventure / History tiles: a Muse doomscroll batch on
 * that theme, in the Dash News page (resume/Back/prefetch apply;
 * Back returns to the batch Harry was reading before). */
static void open_dash_prompt(const char *title, const char *choice)
{
    s_news_mode = true;
    s_news_2min = false;
    char prev_theme[16], prev_prompt[160];
    strlcpy(prev_theme, s_news_theme, sizeof(prev_theme));
    strlcpy(prev_prompt, s_news_theme_prompt, sizeof(prev_prompt));
    char want_theme[16], want_prompt[160];
    strlcpy(want_theme, title, sizeof(want_theme));
    strlcpy(want_prompt, choice, sizeof(want_prompt));
    news_load_state();
    news_prefs_load();   /* thumbs prefs feed themed batches too */
    s_news_offsets[0] = 0;
    picco_muse_state_t st = {};
    picco_muse_get_state(&st);
    if (st.busy) {
        /* Switching theme mid-turn relabelled the in-flight
         * reply (and the archive) with the new theme. */
        if (strcmp(want_theme, prev_theme) != 0 ||
            strcmp(want_prompt, prev_prompt) != 0)
            toast("dash is fetching - one moment");
        enter_page(HUB_MUSE_CHAT);
        return;
    }
    strlcpy(s_news_theme, want_theme, sizeof(s_news_theme));
    strlcpy(s_news_theme_prompt, want_prompt,
            sizeof(s_news_theme_prompt));
    news_begin_new_batch();
    if (picco_muse_tap_option(want_prompt, !news_themed()) != ESP_OK) {
        s_news_expect_new = false;
        /* Fetch never started: archive is still the previous
         * batch, restore its theme instead of mislabelling it. */
        strlcpy(s_news_theme, prev_theme, sizeof(s_news_theme));
        strlcpy(s_news_theme_prompt, prev_prompt,
                sizeof(s_news_theme_prompt));
        toast("dash is busy or offline");
    }
    enter_page(HUB_MUSE_CHAT);
}

/* A protocol marker at a line start: "OPTIONS:", "Options",
 * "**SUGGESTIONS:**" and friends (dash sometimes bolds it or drops
 * the colon; a missed marker renders the block as article text).
 * Returns bytes consumed including an optional colon, else 0. The
 * word must not continue (an article starting "OPTIONS trading..."
 * is a headline, not the block). */
static size_t news_marker_len(const char *p, const char *word)
{
    const char *t = p;
    while (*t == ' ' || *t == '\t') t++;
    if (t[0] == '*' && t[1] == '*') t += 2;
    size_t wl = strlen(word);
    if (strncasecmp(t, word, wl) != 0) return 0;
    t += wl;
    if (t[0] == '*' && t[1] == '*') t += 2;   /* t[1] is NUL at worst */
    if (*t == ':') t++;
    else if (*t && *t != ' ' && *t != '\t' && *t != '\r' && *t != '\n')
        return 0;
    return (size_t)(t - p);
}

/* Split reply into body (bullets) + options. Tolerant: OPTIONS:/Options:
 * header, "1." / "1)" / "- " items. No block + turn done = default choices. */
static const char *news_body_and_options(const char *reply, bool done,
                                         bool ask_defaults)
{
    if (!s_news_body)
        s_news_body = (char *)heap_caps_calloc(1, 16384, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_news_option_count = 0;
    if (!s_news_body) return reply;
    const char *opt = nullptr;
    for (const char *p = reply; *p; p++) {
        if ((p == reply || p[-1] == '\n') && news_marker_len(p, "OPTIONS")) {
            opt = p;
            break;
        }
    }
    size_t body_len = opt ? (size_t)(opt - reply) : strlen(reply);
    if (body_len > 16383) body_len = picco_news_utf8_fit(reply, 16383);
    memcpy(s_news_body, reply, body_len);
    s_news_body[body_len] = '\0';
    if (opt) {
        const char *p = strchr(opt, '\n');
        while (p && s_news_option_count < 5) {
            p++;   /* start of a line */
            while (*p == ' ' || *p == '\t') p++;
            const char *line_end = strchr(p, '\n');
            size_t len = line_end ? (size_t)(line_end - p) : strlen(p);
            /* Strip "1." / "1)" / "- " / "* " only when it really is
             * a list marker: "2026 budget..." and "-5 degrees..."
             * are option text, not numbering. */
            const char *t = p;
            if (isdigit((unsigned char)*t)) {
                const char *d = t;
                while (isdigit((unsigned char)*d)) d++;
                if (*d == '.' || *d == ')') t = d + 1;
            } else if ((*t == '-' || *t == '*') &&
                       (t[1] == ' ' || t[1] == '\t')) {
                t++;
            }
            while (*t == ' ' || *t == '\t') t++;
            size_t tlen = (size_t)((p + len) - t);
            while (tlen && (t[tlen - 1] == ' ' || t[tlen - 1] == '\r')) tlen--;
            if (picco_news_option_ok(t, tlen)) {
                if (tlen > 95) tlen = picco_news_utf8_fit(t, 95);
                memcpy(s_news_options[s_news_option_count], t, tlen);
                s_news_options[s_news_option_count][tlen] = '\0';
                s_news_option_count++;
            }
            p = line_end;
        }
    }
    if (!s_news_option_count && done && reply[0]) {
        /* Ask mode defaults are follow-ups, not news actions:
         * "New items / Categories" under a typed answer sent
         * Harry into a briefing he never asked for. */
        const char *def[3] = {ask_defaults ? "Tell me more about that" : "New items",
                              ask_defaults ? "Explain it more simply" : "Categories",
                              ask_defaults ? "Give me an example" : "Read more: top story"};
        for (int i = 0; i < 3; i++)
            strlcpy(s_news_options[s_news_option_count++], def[i], 96);
    }
    return s_news_body;
}

/* Dash News grid (Harry): 8 fixed buttons, then dynamic
 * categories filling the last 3 rows. No Numbers/Compare.
 *   Row0: Read more | Timeline | Why? | Who? | What next
 *   Row1: Explain | Other opinions | Local angle | dyn | dyn
 *   Row2-3: dynamic categories (SUGGESTIONS, then fallbacks)
 * Buttons 0-9 ride ROW ids, 10-19 APP_GRID ids: no new handlers. */
static const char *const NEWS_FIXED[8] = {
    "Read more", "Timeline", "Why?", "Who?",
    "What next", "Explain", "Other opinions", "Local angle",
};
/* Themed tiles get their own first row: "Timeline / Local angle"
 * on a trivia question or adventure scene only confused. */
static const char *const TRIVIA_FIXED[8] = {
    "More clues", "Answer", "Why?", "Who?",
    "Next question", "Explain", "Harder", "Easier",
};
static const char *const ADVENTURE_FIXED[8] = {
    "Look closer", "Map", "Why?", "Who is here?",
    "What next", "Explain", "Other path", "Rest",
};
static const char *const HISTORY_FIXED[8] = {
    "Read more", "Timeline", "Why?", "Who?",
    "What next", "Explain", "Other view", "BC link",
};
static const char *const *news_fixed_labels(void)
{
    if (strcmp(s_news_theme, "Trivia") == 0) return TRIVIA_FIXED;
    if (strcmp(s_news_theme, "Adventure") == 0) return ADVENTURE_FIXED;
    if (strcmp(s_news_theme, "History") == 0) return HISTORY_FIXED;
    return NEWS_FIXED;
}
static void news_dyn_label(int k, char *out, size_t cap)
{
    if (k < s_news_sugg_count) {
        strlcpy(out, s_news_sugg[k], cap);
        return;
    }
    static const char *const news_pool[] = {
        "Local", "Canada", "World", "Tech", "Manga", "Anime",
        "Sports", "Stocks", "Science", "Weather", "Comics",
        "Games", "Movies", "Music", "Travel", "Health",
    };
    static const char *const trivia_pool[] = {
        "Science", "Movies", "Music", "Sports", "Geography",
        "Animals", "Space", "Food", "Books", "Games", "Canada",
        "World", "Tech", "Nature", "Art", "History",
    };
    static const char *const adventure_pool[] = {
        "Forest", "Cave", "Castle", "Ocean", "Dragon", "Treasure",
        "Village", "Mountain", "Magic", "Robot", "Space", "Island",
        "Desert", "River", "Secret door", "Old map",
    };
    static const char *const history_pool[] = {
        "Ancient", "Rome", "Egypt", "Vikings", "WW2", "Canada",
        "BC", "Explorers", "Inventions", "Kings", "Queens", "Ships",
        "Gold rush", "Space race", "Medieval", "Dinosaurs",
    };
    const char *const *pool = news_pool;
    if (strcmp(s_news_theme, "Trivia") == 0) pool = trivia_pool;
    else if (strcmp(s_news_theme, "Adventure") == 0) pool = adventure_pool;
    else if (strcmp(s_news_theme, "History") == 0) pool = history_pool;
    int want = k - s_news_sugg_count;
    for (size_t i = 0; i < 16; i++) {
        bool dup = false;
        for (int j = 0; j < s_news_sugg_count; j++)
            if (!strcasecmp(s_news_sugg[j], pool[i])) dup = true;
        if (dup) continue;
        if (want-- == 0) { strlcpy(out, pool[i], cap); return; }
    }
    strlcpy(out, "Categories", cap);
}

static void news_grid_label(int idx, char *out, size_t cap)
{
    if (idx < 8) { strlcpy(out, news_fixed_labels()[idx], cap); return; }
    news_dyn_label(idx - 8, out, cap);
}

static void news_grid_action(int idx)
{
    if (idx < 0 || idx >= 20) return;
    picco_muse_state_t ms = {};
    picco_muse_get_state(&ms);
    if (ms.busy) {
        /* A tap mid-fetch (prefetch/manual overlap) used to clear
         * append_pending via begin_new_batch, fail to send, and
         * orphan the in-flight reply: fetched, then nothing. */
        toast("dash is fetching - one moment");
        return;
    }
    char label[48];
    news_grid_label(idx, label, sizeof(label));
    if (!news_themed() &&
        (strcmp(label, "New") == 0 || strcmp(label, "New items") == 0)) {
        /* New adds to the newest: prepend, jump to #1. */
        toast("New items");
        if (!news_start_prepend(true))
            toast("dash is busy or offline");
        request_draw();
        return;
    }
    char q[224];
    if (news_themed() && idx < 8) {
        /* e.g. "Trivia - Answer: <question>", "Adventure - Other
         * path: <scene>" - dash keeps the theme and format. */
        snprintf(q, sizeof(q), "%s - %s: %s", s_news_theme, label,
                 s_news_headline);
    } else switch (idx) {
    case 0: snprintf(q, sizeof(q), "Read more: %s", s_news_headline); break;
    case 1: snprintf(q, sizeof(q), "Timeline of: %s", s_news_headline); break;
    case 2: snprintf(q, sizeof(q), "Why it matters: %s", s_news_headline); break;
    case 3: snprintf(q, sizeof(q), "Who is affected by: %s", s_news_headline); break;
    case 4: snprintf(q, sizeof(q), "What happens next: %s", s_news_headline); break;
    case 5: snprintf(q, sizeof(q), "Explain simply: %s", s_news_headline); break;
    case 6: snprintf(q, sizeof(q), "Other opinions on: %s", s_news_headline); break;
    case 7: snprintf(q, sizeof(q),
                     "Richmond/Vancouver BC local angle on: %s",
                     s_news_headline); break;
    default:
        if (strcmp(label, "Categories") == 0)
            strlcpy(q, "Categories", sizeof(q));
        else if (strcmp(s_news_theme, "Adventure") == 0)
            /* Adventure suggestions are choices, not categories. */
            snprintf(q, sizeof(q),
                     "I choose: %s - continue the adventure from: %s",
                     label, s_news_headline);
        else if (news_themed())
            snprintf(q, sizeof(q), "More %s about %s - related to: %s",
                     s_news_theme, label, s_news_headline);
        else
            snprintf(q, sizeof(q),
                     "More %s news - category related to: %s",
                     label, s_news_headline);
        break;
    }
    toast(label);
    news_begin_new_batch();
    /* Queues/pauses sync inside picco_muse_text when TLS is busy. */
    if (picco_muse_tap_option(q, !news_themed()) != ESP_OK) {
        s_news_expect_new = false;
        toast("dash is busy or offline");
    }
    request_draw();
}

/* Elapsed as 45s / 2:05, not 125s (research turns run minutes). */
static void fmt_elapsed(char *out, size_t cap, uint32_t s)
{
    if (s < 60) snprintf(out, cap, "%us", (unsigned)s);
    else snprintf(out, cap, "%u:%02u", (unsigned)(s / 60),
                  (unsigned)(s % 60));
}

/* Two-lane Dash News (Harry: RSS read/not-read format): unread
 * latest-first left, read right as the manual deletion queue. */
static void render_news_lanes(Screen &screen)
{
    draw_header(screen, "Dash News", true);
    news_read_load();
    uint32_t hashes[PICCO_NEWS_MAX_ARTICLES];
    int nh = s_news_archive
                 ? picco_news_article_hashes(s_news_archive, hashes,
                                             PICCO_NEWS_MAX_ARTICLES)
                 : 0;
    int left_idx[PICCO_NEWS_MAX_ARTICLES], right_idx[PICCO_NEWS_MAX_ARTICLES];
    int nl = 0, nr = 0, unread_total = 0;
    for (int i = 0; i < nh; i++) {
        if (picco_news_hash_is_read(s_news_read_hashes, s_news_read_count,
                               hashes[i]))
            right_idx[nr++] = i;
        else {
            unread_total++;
            /* Topic chips filter the unread lane only; the read
             * deletion queue always shows everything. */
            if (s_news_topic_filter == PICCO_NEWS_TOPIC_ALL ||
                picco_news_topic_at(s_news_archive, i) ==
                    s_news_topic_filter)
                left_idx[nl++] = i;
        }
    }
    const int per = 9;
    int lane_count = nl > nr ? nl : nr;
    if (s_news_lane_offset < 0) s_news_lane_offset = 0;
    if (lane_count > 0 && s_news_lane_offset >= lane_count)
        s_news_lane_offset = ((lane_count - 1) / per) * per;
    for (int i = 0; i < 18; i++) s_news_lane_map[i] = -1;
    auto &t = screen.frame().target();
    /* Topic chips + 2-minute entry (Harry): All/Canada/World/Manga
     * filter unread; 2-min reads the top 5 unread big. */
    static const char *const CHIPS[4] = {"All", "Canada", "World",
                                         "Manga"};
    for (int i = 0; i < 4; i++)
        draw_button(screen, Rect{(int16_t)(12 + i * 86), 64, 80, 40},
                    CHIPS[i],
                    (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + i),
                    s_news_topic_filter == i);
    draw_button(screen, Rect{356, 64, 112, 40}, "2-min >",
                ACT_PICCO_NEWS_2MIN, true);
    char hdr[40];
    if (s_news_topic_filter == PICCO_NEWS_TOPIC_ALL)
        snprintf(hdr, sizeof(hdr), "UNREAD (%d)", nl);
    else
        snprintf(hdr, sizeof(hdr), "%s (%d/%d)", CHIPS[s_news_topic_filter],
                 nl, unread_total);
    draw_text(14, 116, FONT_M14, hdr, Color::DarkGray);
    snprintf(hdr, sizeof(hdr), "READ (%d)", nr);
    draw_text(250, 116, FONT_M14, hdr, Color::DarkGray);
    t.fill(Rect{239, 112, 2, 566}, Paint::solid(Color::DarkGray));
    const int top = 142, row_h = 56, gap = 4;
    auto draw_lane = [&](const int *idxs, int n, int x, int base,
                         bool read) {
        for (int r = 0; r < per; r++) {
            int at = s_news_lane_offset + r;
            if (at >= n) break;
            int idx = idxs[at];
            s_news_lane_map[base + r] = idx;
            Rect rr{(int16_t)x, (int16_t)(top + r * (row_h + gap)), 218,
                    (int16_t)row_h};
            if (read) t.fill(rr, Paint::solid(Color::LightGray), 10);
            else t.stroke(rr, Paint::solid(Color::Black), 2, 10);
            char head[72], fit[72];
            if (!picco_news_headline_at(s_news_archive, idx, head,
                                        sizeof(head)))
                strlcpy(head, "Article", sizeof(head));
            ellipsize_to(fit, sizeof(fit), FONT_M16, head, 198);
            draw_wrapped(rr.x + 10, rr.y + 6, 198, FONT_M16, fit, 2, 0,
                         false);
            auto act = (freeink::ui::ActionId)(
                (base == 0 ? ACT_PICCO_NEWS_ITEM_BASE
                           : ACT_PICCO_DEL_BASE) + r);
            screen.frame().hit(rr, act);
        }
    };
    draw_lane(left_idx, nl, 12, 0, false);
    draw_lane(right_idx, nr, 248, 9, true);
    if (nl == 0)
        draw_text(14, top + 8, FONT_M16,
                  unread_total > 0 ? "None in this topic"
                                   : "All caught up!",
                  Color::DarkGray);
    if (nr == 0)
        draw_text(258, top + 8, FONT_M16, "Nothing read yet",
                  Color::DarkGray);
    bool armed = esp_timer_get_time() < s_del_read_armed_until_us;
    draw_button(screen, Rect{248, 684, 218, 44},
                armed ? "Tap again to delete" : "Delete all read",
                ACT_PICCO_NEWS_CLEAR_READ, armed);
    draw_button(screen, Rect{12, 684, 100, 44}, "< Article",
                ACT_PICCO_NEWS_LANES);
    if (s_news_lane_offset > 0)
        draw_button(screen, Rect{120, 684, 52, 44}, "Prev",
                    ACT_PICCO_NEWS_PREV);
    if (s_news_lane_offset + per < lane_count)
        draw_button(screen, Rect{176, 684, 52, 44}, "Next",
                    ACT_PICCO_NEWS_NEXT);
}

static void render_muse_chat(Screen &screen)
{
    if (s_news_mode && s_news_lanes_view && !news_themed()) {
        render_news_lanes(screen);
        return;
    }
    draw_header(screen, s_news_mode ? s_news_theme : "Ask dash", true);
    picco_muse_state_t st = {};
    picco_muse_get_state(&st);
    const char *reply = picco_muse_reply();
    bool live = reply[0] != '\0';
    /* Ask mode: the cached briefing is not dash's answer to a typed
     * question — showing it under "Ask dash" while fetching (or
     * after a failure) read as a reply Harry never asked for. */
    /* Briefing is lock-screen only (Harry): Dash News shows its
     * own archive/live reply, never the briefing text. */
    const char *raw = live ? reply : "";
    const char *body = news_body_and_options(raw, !st.busy, !s_news_mode);
    bool body_has_text = picco_news_has_text(body);
    if (s_news_mode && news_ensure_archive()) {
        if (s_news_prepend_pending && !st.busy && live &&
            body_has_text &&
            picco_news_hash(body) != s_news_old_hash) {
            /* Fresh batch landed: prepend as the new #1.., cached
             * articles shift down toward 100. Tap New jumps to
             * #1; a background refresh keeps Harry's article. */
            bool jump = s_news_prepend_jump;
            s_news_prepend_pending = false;
            s_news_live_seen_hash = picco_news_hash(body);
            if (news_merge_into_archive(body, true, jump)) {
                toast(jump ? "Newest articles" : "Newest added at top");
            } else if (!s_news_archive[0]) {
                strlcpy(s_news_archive, body, NEWS_ARCHIVE_MAX);
                time_t now = time(nullptr);
                if (now > 1700000000) s_news_archive_epoch = (int64_t)now;
                news_set_page(0);
                news_save_state();
                toast(jump ? "Newest articles" : "Newest added at top");
            } else {
                /* Reply held no bullet articles: keep the ready
                 * archive instead of replacing it with junk. */
                toast("No new articles - keeping cached");
            }
            /* Top-up chain resumes on the next page advance, so
             * the grid is not dead while batches chain-fetch. */
        } else if (s_news_append_pending && !st.busy && live &&
            s_news_archive[0] && body_has_text &&
            picco_news_hash(body) != s_news_old_hash) {
            /* Top-up batch arrived: append behind the cached
             * articles (roll the oldest front off at 100), keep
             * the place, keep loading toward 100. */
            s_news_append_pending = false;
            s_news_live_seen_hash = picco_news_hash(body);
            if (!news_merge_into_archive(body, false, false) &&
                picco_news_article_count(body) > 0) {
                /* Merge only failed on allocation: raw-append the
                 * real articles. A no-article reply is dropped,
                 * not glued onto the archive as a junk page. */
                size_t used = strlen(s_news_archive);
                if (picco_news_append_fits(used, strlen(body),
                                           NEWS_ARCHIVE_MAX)) {
                    snprintf(s_news_archive + used,
                             NEWS_ARCHIVE_MAX - used, "\n\n%s", body);
                    news_save_state();
                }
            }
        } else if (s_news_expect_new && live && body_has_text &&
                   picco_news_hash(body) != s_news_old_hash) {
            /* New batch streaming in: position clears, page 1. */
            strlcpy(s_news_archive, body, NEWS_ARCHIVE_MAX);
            s_news_expect_new = false;
            s_news_adopting = true;
            s_news_live_seen_hash = picco_news_hash(body);
            if (!news_themed()) {
                time_t now = time(nullptr);
                if (now > 1700000000) s_news_archive_epoch = (int64_t)now;
            }
            news_set_page(0);
            news_save_state();
        } else if (s_news_adopting && live && body_has_text) {
            strlcpy(s_news_archive, body, NEWS_ARCHIVE_MAX);
            s_news_live_seen_hash = picco_news_hash(body);
            if (!st.busy) {
                s_news_adopting = false;
                news_save_state();
            }
        } else if (!s_news_archive[0] && body_has_text && !s_news_expect_new &&
                   !s_news_prepend_pending) {
            /* First open: adopt live reply / cached briefing.
             * Briefing fallback keeps epoch 0 (stale: refresh
             * prepends on the next open). */
            strlcpy(s_news_archive, body, NEWS_ARCHIVE_MAX);
            if (live && !news_themed()) {
                time_t now = time(nullptr);
                if (now > 1700000000) s_news_archive_epoch = (int64_t)now;
            }
            s_news_page = s_news_resume_page;
            s_news_adopting = st.busy;
            s_news_live_seen_hash = picco_news_hash(body);
            news_save_state();
        } else if (!news_themed() &&
                   picco_news_orphan_rescue(st.busy, st.ok && st.news && live,
                                            picco_news_hash(body),
                                            picco_news_hash(s_news_archive),
                                            s_news_live_seen_hash) &&
                   body_has_text) {
            /* Late/orphaned reply (flags cleared by an overlap tap
             * or a timeout the reply beat): adopt it, once. Fresh
             * news merges over the cached archive instead of
             * replacing up to 100 ready articles. Never into a
             * themed archive: that relabelled news as Trivia. */
            s_news_live_seen_hash = picco_news_hash(body);
            if (news_merge_into_archive(body, true, false)) {
                toast("dash reply arrived");
            } else if (!s_news_archive[0]) {
                strlcpy(s_news_archive, body, NEWS_ARCHIVE_MAX);
                news_set_page(0);
                news_save_state();
                toast("dash reply arrived");
            }
        }
        if (!st.busy && s_news_expect_new &&
            (!live || !body_has_text ||
             picco_news_hash(body) == s_news_old_hash))
            s_news_expect_new = false;   /* failed/dup/blank: keep old */
        if (!st.busy && !live) s_news_adopting = false;
        if (!st.busy && s_news_append_pending &&
            (!live || !body_has_text ||
             picco_news_hash(body) == s_news_old_hash))
            /* Failed prefetch (no reply) or duplicate batch: clear,
             * else prefetch never fires again and Next at the end
             * dead-ends instead of loading more. */
            s_news_append_pending = false;
        if (!st.busy && s_news_prepend_pending &&
            (!live || !body_has_text ||
             picco_news_hash(body) == s_news_old_hash))
            s_news_prepend_pending = false;   /* keep cached archive */
        if (s_news_archive[0]) body = s_news_archive;
        body_has_text = picco_news_has_text(body);
    }
    int n_opt = s_news_option_count;
    char stat[112];
    if (st.busy) {
        char el[16];
        fmt_elapsed(el, sizeof(el), st.elapsed_s);
        snprintf(stat, sizeof(stat), "%s (%s)", st.status, el);
    }
    else if (live)
        snprintf(stat, sizeof(stat), "%s", st.status[0] ? st.status : "From dash");
    else if (body_has_text)
        snprintf(stat, sizeof(stat), "%s", st.status[0] ? st.status : "Cached articles");
    else if (st.status[0])
        snprintf(stat, sizeof(stat), "%s", st.status);
    else
        snprintf(stat, sizeof(stat), "Tap %s",
                 s_news_mode ? s_news_theme : "Fresh news");
    {
        char stat_fit[112];
        ellipsize_to(stat_fit, sizeof(stat_fit), FONT_M14, stat,
                     g_w - 130);
        draw_text(16, 66, FONT_M14, stat_fit, Color::DarkGray);
    }

    /* Options are big tap rows pinned above the page buttons; bullets page
     * in whatever space is left. */
    const int opt_h = 40, opt_gap = 6;
    /* Dash News: 5x4 grid of 20 small buttons (topics + per-article
     * actions) in the options area; Ask keeps big option rows. */
    const bool two_min = s_news_mode && s_news_2min && !news_themed();
    int opt_top = two_min ? g_h - 56
                  : s_news_mode ? g_h - 56 - 4 * 62
                              : g_h - 56 - (n_opt ? n_opt * (opt_h + opt_gap) + 4 : 0);
    const int top = 96, bottom = two_min ? g_h - 124
                                 : s_news_mode ? opt_top - 62 : opt_top - 8;   /* thumbs row reserved */
    if (body_has_text) {
        /* One article per page (Harry loses his place in a wall of text):
         * articles start at a blank line or a '- ' bullet; headline big,
         * 2-3 bullets under it, page counter so he knows where he is. */
        const char *starts[PICCO_NEWS_MAX_ARTICLES]; int n_art = 0;
        const char *q = body;
        while (*q == '\n' || *q == '\r' || *q == ' ') q++;
        if (*q) starts[n_art++] = q;
        for (const char *r = body; *r && n_art < PICCO_NEWS_MAX_ARTICLES; r++) {
            if ((r == body || r[-1] == '\n') &&
                news_marker_len(r, "SUGGESTIONS")) {
                /* Next headline after SUGGESTIONS starts an article
                 * even without a blank line (batch showed 18/25). */
                const char *nl = strchr(r, '\n');
                if (nl) {
                    const char *t = nl + 1;
                    while (*t == '\n' || *t == '\r' || *t == ' ') t++;
                    if (*t && n_art && n_art < PICCO_NEWS_MAX_ARTICLES &&
                        t != starts[n_art - 1] &&
                        !news_marker_len(t, "SUGGESTIONS"))
                        starts[n_art++] = t;
                }
            }
            /* Blank line, LF or CRLF (cached briefing may be CRLF:
             * "\r\n\r\n" used to merge every article into one). */
            const char *blank = nullptr;
            if (r[0] == '\n' && r[1] == '\n') blank = r + 2;
            else if (r[0] == '\n' && r[1] == '\r' && r[2] == '\n')
                blank = r + 3;
            if (blank) {
                const char *t = blank;
                while (*t == '\n' || *t == '\r' || *t == ' ') t++;
                if (*t && n_art < PICCO_NEWS_MAX_ARTICLES && t != starts[n_art - 1])
                    starts[n_art++] = t;
            } else if (r[0] == '\n' && r[1] == '-' && r[2] == ' ' && r + 1 != starts[n_art - 1]) {
                /* a bullet right after the intro/headline starts its article */
                /* Old format only: an article that itself starts with a
                 * bullet; headline+bullets stays one page. */
                if (n_art < PICCO_NEWS_MAX_ARTICLES && starts[n_art - 1][0] == '-')
                    starts[n_art++] = r + 1;
            }
        }
        /* No title-only page: drop leading articles with no bullets
         * (intro lines) so page 1 starts with headline + bullets. */
        while (n_art > 1) {
            const char *a0 = starts[0];
            const char *a1 = starts[1];
            bool has_bullet = false;
            for (const char *r = a0; r < a1; r++)
                if (r[0] == '\n' && r[1] == '-' && r[2] == ' ') has_bullet = true;
            if (has_bullet) break;
            memmove(&starts[0], &starts[1], (size_t)(n_art - 1) * sizeof(starts[0]));
            n_art--;
        }
        s_news_total = n_art;
        if (n_art == 0) {   /* whitespace/markers only: no article */
            s_news_page = 0;
            s_news_has_next = false;
            s_news_headline[0] = '\0';
            s_news_sugg_count = 0;
        }
        if (s_news_page < 0) s_news_page = 0;
        if (n_art > 0 && s_news_page >= n_art) s_news_page = n_art - 1;
        s_news_has_next = s_news_page + 1 < n_art;
        /* Per-article suggestions (Harry: orcas page showed Massey
         * options): generated from THIS article's headline. */
        if (s_news_mode && n_art > 0) {
            char head[72];
            const char *a = starts[s_news_page];
            size_t hl = strcspn(a, "\r\n");
            if (hl >= sizeof(head))
                hl = picco_news_utf8_fit(a, sizeof(head) - 1);
            memcpy(head, a, hl); head[hl] = '\0';
            /* Briefing articles start "- VANCOUVER: ...", dash
             * sometimes bolds/headings the headline: the grid
             * prompts read "Read more: - **VANCOUVER..." verbatim. */
            {
                char *h = head;
                while (*h == ' ' || *h == '#') h++;
                if (h[0] == '-' && h[1] == ' ') h += 2;
                while (*h == ' ') h++;
                if (h[0] == '*' && h[1] == '*') h += 2;
                size_t hn = strlen(h);
                if (hn >= 2 && h[hn - 2] == '*' && h[hn - 1] == '*')
                    h[hn - 2] = '\0';
                if (h != head) memmove(head, h, strlen(h) + 1);
            }
            strlcpy(s_news_headline, head, sizeof(s_news_headline));
            s_news_sugg_count = 0;
            const char *art_end0 = s_news_page + 1 < n_art
                ? starts[s_news_page + 1] : body + strlen(body);
            const char *sg = nullptr;
            for (const char *r = a; r + 11 < art_end0; r++) {
                size_t ml = (r == a || r[-1] == '\n')
                                ? news_marker_len(r, "SUGGESTIONS") : 0;
                if (ml) sg = r + ml;
            }
            if (sg) {
                const char *eol = strchr(sg, '\n');
                if (!eol || eol > art_end0) eol = art_end0;
                while (sg < eol && s_news_sugg_count < 8) {
                    while (sg < eol && (*sg == ' ' || *sg == '|')) sg++;
                    const char *bar = sg;
                    while (bar < eol && *bar != '|') bar++;
                    size_t tl = (size_t)(bar - sg);
                    while (tl && (sg[tl - 1] == ' ' || sg[tl - 1] == '\r'))
                        tl--;
                    if (tl >= 2) {   /* BC / AI are real topics */
                        if (tl > 47) tl = picco_news_utf8_fit(sg, 47);
                        bool dup = false;
                        for (int i = 0; i < s_news_sugg_count && !dup; i++)
                            dup = strlen(s_news_sugg[i]) == tl &&
                                  strncasecmp(s_news_sugg[i], sg, tl) == 0;
                        /* A suggestion equal to a fixed grid button
                         * ("Timeline") showed the same button twice. */
                        for (int i = 0; i < 8 && !dup; i++)
                            dup = strlen(news_fixed_labels()[i]) == tl &&
                                  strncasecmp(news_fixed_labels()[i],
                                              sg, tl) == 0;
                        if (!dup) {
                            memcpy(s_news_sugg[s_news_sugg_count], sg, tl);
                            s_news_sugg[s_news_sugg_count][tl] = '\0';
                            s_news_sugg_count++;
                        }
                    }
                    sg = bar;
                }
            }
            if (!s_news_sugg_count) {
                char tmp[72]; strlcpy(tmp, head, sizeof(tmp));
                for (char *w = strtok(tmp, " ,:;()"); w &&
                     s_news_sugg_count < 8; w = strtok(nullptr, " ,:;()")) {
                    if (strlen(w) < 5) continue;
                    bool dup = false;
                    for (int i = 0; i < s_news_sugg_count; i++)
                        if (!strcasecmp(s_news_sugg[i], w)) dup = true;
                    if (!dup) strlcpy(s_news_sugg[s_news_sugg_count++], w, 48);
                }
            }
            if (news_marker_len(head, "SUGGESTIONS") ||
                !picco_news_has_text(head))
                strlcpy(head, s_news_sugg_count > 0 ? s_news_sugg[0]
                                                    : s_news_theme,
                        sizeof(head));
            strlcpy(s_news_headline, head, sizeof(s_news_headline));
            snprintf(s_news_options[0], 96, "Read more: %.*s",
                     (int)picco_news_utf8_fit(head, 70), head);
            snprintf(s_news_options[1], 96, "Related to: %.*s",
                     (int)picco_news_utf8_fit(head, 68), head);
            strlcpy(s_news_options[2], "New items", 96);
            strlcpy(s_news_options[3], "Categories", 96);
            s_news_option_count = 4;
            n_opt = 4;
        }
        const char *art = n_art > 0 ? starts[s_news_page] : "";
        const char *art_end = n_art == 0 ? art
            : s_news_has_next ? starts[s_news_page + 1]
                              : body + strlen(body);
        static EXT_RAM_BSS_ATTR char buf[4096];   /* long articles
            * lost their last bullets at 1800; PSRAM, render-only */
        size_t alen = (size_t)(art_end - art);
        bool art_truncated = alen >= sizeof(buf);
        if (art_truncated)
            alen = picco_news_utf8_fit(art, sizeof(buf) - 32);
        memcpy(buf, art, alen); buf[alen] = '\0';
        while (alen && (buf[alen - 1] == '\n' || buf[alen - 1] == '\r' ||
                        buf[alen - 1] == ' '))
            buf[--alen] = '\0';
        for (char *r = buf; *r; r++) {
            if ((r == buf || r[-1] == '\n') &&
                news_marker_len(r, "SUGGESTIONS")) {
                *r = '\0';
                alen = strlen(buf);
                while (alen && (buf[alen - 1] == '\n' ||
                                buf[alen - 1] == '\r'))
                    buf[--alen] = '\0';
                break;
            }
        }
        {   /* accented names -> no tofu (Mathias with accent) */
            static EXT_RAM_BSS_ATTR char norm[4096];   /* not internal BSS */
            picco_textnorm_utf8(buf, alen, norm, sizeof(norm));
            strlcpy(buf, norm, sizeof(buf));
        }
        if (art_truncated)   /* say so instead of silently dropping bullets */
            strlcat(buf, "\n- (more - tap Read more)", sizeof(buf));
        if (n_art > 0) {
            char counter[32];
            if (two_min)
                snprintf(counter, sizeof(counter), "%d left",
                         s_news_2min_left);
            else
                snprintf(counter, sizeof(counter), "%d / %d",
                         s_news_page + 1, n_art);
            draw_text(s_news_mode ? g_w - 70 : g_w - 190, 66,
                      FONT_M14, counter, Color::DarkGray);
        }
        int y = top;
        if (!picco_news_has_text(buf))
            draw_wrapped(30, top + 40, g_w - 60, FONT_M16,
                         "No article text in this batch - tap a "
                         "topic below, or Refresh.",
                         4, 6, true, Color::DarkGray);
        char *line = buf;
        bool first = true;
        while (line && *line && y < bottom - 30) {
            char *nl = strchr(line, '\n');
            if (nl) *nl = '\0';
            if (line[0]) {
                if (first && line[0] != '-') {
                    FontId hf = two_min ? FONT_M36 : FONT_M28;
                    int remaining = (bottom - y) / (line_height(hf) + 6);
                    if (remaining <= 0) break;
                    int lines = draw_wrapped(18, y, g_w - 36, hf, line,
                                             remaining < 3 ? remaining : 3, 6, false);
                    y += lines * (line_height(hf) + 6) + 14;
                } else {
                    const char *txt = (line[0] == '-' && line[1] == ' ') ? line + 2 : line;
                    /* A long bullet wraps only into the space left above the
                     * option rows (draw_wrapped dots the overflow).
                     * 2-minute mode: big bullets, grid hidden. */
                    FontId bf = two_min ? FONT_M28 : FONT_M20;
                    int remaining = (bottom - y) / (line_height(bf) + 3);
                    if (remaining <= 0) break;
                    draw_text(18, y, bf, "-");
                    int lines = draw_wrapped(48, y, g_w - 66, bf, txt,
                                             remaining < 6 ? remaining : 6, 3, false);
                    y += lines * (line_height(bf) + 3) + 8;
                }
                first = false;
            }
            line = nl ? nl + 1 : NULL;
        }
    } else if (!st.busy) {
        if (s_news_mode) {
            s_news_total = 0;
            s_news_has_next = false;
            s_news_headline[0] = '\0';
            s_news_sugg_count = 0;
        }
        char empty_msg[192];
        if (!s_news_mode)
            strlcpy(empty_msg,
                    "No answer yet. Tap Type below to ask dash, or "
                    "Fresh news for a live briefing.",
                    sizeof(empty_msg));
        else if (news_themed())
            snprintf(empty_msg, sizeof(empty_msg),
                     "No %s yet. Tap %s below and dash will fetch a "
                     "fresh batch.", s_news_theme, s_news_theme);
        else
            strlcpy(empty_msg,
                    "No briefing yet. Fresh news asks dash to research "
                    "Richmond/Vancouver, Canada, world, tech and manga "
                    "right now.", sizeof(empty_msg));
        draw_wrapped(30, 200, g_w - 60, FONT_M16, empty_msg,
                     6, 6, true, Color::DarkGray);
    }
    if (!s_news_mode)
        /* Ask had a keyboard target + handler but no button ever
         * rendered it: typed questions were unreachable from here. */
        draw_button(screen, Rect{(int16_t)(g_w - 114), 58, 100, 36},
                    "Type", ACT_PICCO_MUSE_TYPE);
    if (s_news_mode && st.busy) {
        /* Loading: cute dash + small text only (Harry: no owl). */
        draw_dash_cute(screen, 14, bottom + 4, 3, PET_THINK);
        draw_text(58, bottom + 16, FONT_M14, "dash is fetching...",
                  Color::DarkGray);
    }
    if (two_min) {
        char lbl[40];
        snprintf(lbl, sizeof(lbl), "2-MIN  %d left", s_news_2min_left);
        draw_text(16, g_h - 108, FONT_M20, lbl, Color::DarkGray);
        draw_button(screen, Rect{14, (int16_t)(g_h - 48), 100, 40},
                    "Exit", ACT_PICCO_NEWS_2MIN);
    } else if (s_news_mode) {
        auto &t = screen.frame().target();
        /* 5x4 grid: 88x58 targets, dynamic categories last 3 rows. */
        for (int idx = 0; idx < 20; idx++) {
            int col = idx % 5, row = idx / 5;
            Rect r{(int16_t)(10 + col * 92), (int16_t)(opt_top + row * 62), 88, 58};
            char label[48];
            news_grid_label(idx, label, sizeof(label));
            bool dyn = idx >= 8;   /* dynamic categories: black */
            if (dyn) t.fill(r, Paint::solid(Color::Black), 12);
            else t.stroke(r, Paint::solid(Color::Black), 2, 12);
            if (text_width(FONT_M14, label) > r.width - 12 &&
                !strchr(label, ' ')) {
                char fit[48];
                ellipsize_to(fit, sizeof(fit), FONT_M14, label,
                             r.width - 12);
                draw_text_centered(r.x + r.width / 2, r.y + 18,
                                   FONT_M14, fit,
                                   dyn ? Color::White : Color::Black);
            } else {
                draw_wrapped(r.x + 6, r.y + 8, r.width - 12, FONT_M14,
                             label, 2, 2, true,
                             dyn ? Color::White : Color::Black);
            }
            if (!st.busy)
                screen.frame().hit(r, (freeink::ui::ActionId)(
                    idx < 10 ? ACT_PICCO_ROW_BASE + idx
                             : ACT_PICCO_APP_GRID_BASE + (idx - 10)));
        }
        /* Dash bottom-right (Harry), overlaying the article corner
         * clear of the grid/buttons, on a white backing disc. */
        if (!news_themed()) {
            draw_button(screen, Rect{14, (int16_t)(opt_top - 54), 92, 44},
                        "Read/Unread", ACT_PICCO_NEWS_LANES);
            draw_button(screen, Rect{114, (int16_t)(opt_top - 54), 84, 44},
                        "2-min", ACT_PICCO_NEWS_2MIN, true);
        }
        draw_button(screen, Rect{(int16_t)(g_w - 198),
                                 (int16_t)(opt_top - 54), 62, 44},
                    "+ Like", ACT_PICCO_NEWS_LIKE);
        draw_button(screen, Rect{(int16_t)(g_w - 130),
                                 (int16_t)(opt_top - 54), 62, 44},
                    "- Less", ACT_PICCO_NEWS_LESS);
        Rect disc{(int16_t)(g_w - 62), (int16_t)(opt_top - 58), 52, 52};
        t.fill(disc, Paint::solid(Color::White), 26);
        t.stroke(disc, Paint::solid(Color::Black), 2, 26);
        draw_dash_cute(screen, g_w - 52, opt_top - 50, 4,
                       st.busy ? PET_THINK : PET_HAPPY);
    } else {
        for (int i = 0; i < n_opt; i++) {
            Rect r{14, (int16_t)(opt_top + i * (opt_h + opt_gap)), (int16_t)(g_w - 28), (int16_t)opt_h};
            auto &t = screen.frame().target();
            t.stroke(r, Paint::solid(Color::Black), 2, 14);
            char opt_fit[96];
            ellipsize_to(opt_fit, sizeof(opt_fit), FONT_M14,
                         s_news_options[i], r.width - 32);
            draw_text(r.x + 16, r.y + 9, FONT_M14, opt_fit);
            if (!st.busy)
                screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_NEWS_OPT_BASE + i));
        }
    }
    if (s_news_mode && !two_min && s_news_hist_count > 0)
        draw_button(screen, Rect{14, (int16_t)(g_h - 48), 76, 40},
                    "< Back", ACT_PICCO_NEWS_BACK);
    if (!two_min && s_news_page > 0) {
        /* 96+84 overlapped the centered Refresh (x170) by 10 px
         * whenever Back was also showing. */
        bool with_back = s_news_mode && !two_min && s_news_hist_count > 0;
        draw_button(screen, Rect{(int16_t)(with_back ? 96 : 14),
                                 (int16_t)(g_h - 48),
                                 (int16_t)(with_back ? 68 : 84), 40},
                    "< Prev", ACT_PICCO_NEWS_PREV);
    }
    {
        char lbl[40];
        if (st.busy) {
            char el[16];
            fmt_elapsed(el, sizeof(el), st.elapsed_s);
            snprintf(lbl, sizeof(lbl), "Stop (%s)", el);
        }
        else if (st.failed)
            strlcpy(lbl, "Retry", sizeof(lbl));
        else
            strlcpy(lbl, s_news_mode ? s_news_theme : "Fresh news",
                    sizeof(lbl));
        draw_button(screen, Rect{(int16_t)(g_w / 2 - 70), (int16_t)(g_h - 48), 140, 40},
                    lbl, ACT_PICCO_NEWS_REFRESH, true);
    }
    if (two_min || s_news_has_next)
        draw_button(screen, Rect{(int16_t)(g_w - 114), (int16_t)(g_h - 48), 100, 40},
                    "Next >", ACT_PICCO_NEWS_NEXT);
    else if (s_news_mode && s_news_total > 0)
        /* End of the cached run: loading more was swipe/side-key
         * only once Next vanished. Tap-driven (Harry). */
        draw_button(screen, Rect{(int16_t)(g_w - 114), (int16_t)(g_h - 48), 100, 40},
                    "More >", ACT_PICCO_NEWS_NEXT);
}

static void render_opds(Screen &screen)
{
    draw_header(screen, "Catalog", true);

    if (s_opds_offset < 0) s_opds_offset = 0;
    if (s_opds_count > 0 && s_opds_offset >= s_opds_count)
        s_opds_offset = ((s_opds_count - 1) / OPDS_PER_PAGE) * OPDS_PER_PAGE;
    if (s_opds_srv < 0 || s_opds_srv >= picco_opds_server_count())
        s_opds_srv = 0;
    const picco_opds_server_t *srv = picco_opds_get_server(s_opds_srv);
    char srv_lbl[64];
    ellipsize_to(srv_lbl, sizeof(srv_lbl), FONT_M16,
                 srv ? srv->name : "No catalog", 180);
    draw_button(screen, Rect{14, 68, 196, 48}, srv_lbl, ACT_PICCO_OPDS_SRV_NEXT);
    draw_button(screen, Rect{218, 68, 116, 48}, "MangaDex", ACT_PICCO_MD_OPEN, true);
    draw_button(screen, Rect{(int16_t)(g_w - 124), 68, 110, 48}, "Search", ACT_PICCO_OPDS_SEARCH);

    {
        const char *labels[15];
        for (int i = 0; i < 15; i++) labels[i] = OPDS_PRESETS[i].label;
        draw_preset_chips(screen, labels, 124);
    }
    {
        char st[128];
        ellipsize_to(st, sizeof(st), FONT_M14, s_opds_status, g_w - 32);
        draw_text(16, 272, FONT_M14, st, Color::DarkGray);
    }

    const int top = 298;
    const int row_h = 64;
    for (int i = 0; i < OPDS_PER_PAGE && s_opds_offset + i < s_opds_count; ++i) {
        const picco_opds_entry_t &e = s_opds_entries[s_opds_offset + i];
        Rect r{14, (int16_t)(top + i * (row_h + 6)), (int16_t)(g_w - 28), (int16_t)row_h};
        auto &t = screen.frame().target();
        t.stroke(r, Paint::solid(Color::Black), 2, 10);
        char line1[96];
        ellipsize_to(line1, sizeof(line1), FONT_M16, e.title, r.width - 24);
        draw_text(r.x + 12, r.y + 12, FONT_M16, line1);
        {
            char sub[96], auth[80];
            if (e.author[0])
                snprintf(sub, sizeof(sub), "%s - %s", e.author,
                         e.is_download ? "tap to download" : "tap to open");
            else
                strlcpy(sub, e.is_download ? "Tap to download"
                                            : "Tap to open section",
                        sizeof(sub));
            ellipsize_to(auth, sizeof(auth), FONT_M14, sub, r.width - 24);
            draw_text(r.x + 12, r.y + 40, FONT_M14, auth, Color::DarkGray);
        }
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_OPDS_ROW_BASE + i));
    }
    if (s_opds_count == 0 && !s_opds_busy)
        draw_text_centered(g_w / 2, 360, FONT_M14,
                           "Nothing here yet - tap a chip above",
                           Color::DarkGray);
    if (s_opds_count > OPDS_PER_PAGE) {
        const int fy = g_h - 68;
        if (s_opds_offset > 0)
            draw_button(screen, Rect{14, (int16_t)fy, 110, 48}, "< Prev",
                        ACT_PICCO_LIST_PREV);
        char pg[48];
        int last = s_opds_offset + OPDS_PER_PAGE;
        if (last > s_opds_count) last = s_opds_count;
        snprintf(pg, sizeof(pg), "%d-%d of %d", s_opds_offset + 1, last,
                 s_opds_count);
        draw_text_centered(g_w / 2, fy + 14, FONT_M14, pg, Color::DarkGray);
        if (s_opds_offset + OPDS_PER_PAGE < s_opds_count)
            draw_button(screen, Rect{(int16_t)(g_w - 124), (int16_t)fy, 110, 48},
                        "Next >", ACT_PICCO_LIST_NEXT);
    }
}

static void render_mangadex(Screen &screen)
{
    draw_header(screen, "MangaDex", true);

    if (s_md_chapters_mode) {
        draw_button(screen, Rect{14, 68, 130, 48}, "< Results", ACT_PICCO_MD_OPEN);
        draw_wrapped(152, 76, g_w - 292, FONT_M16, s_md_series_title, 1, 0, false);
        /* While a chapter downloads this slot is Cancel (same action,
         * page-checked in the handler — no new handler id). */
        draw_button(screen, Rect{(int16_t)(g_w - 130), 68, 116, 48},
                    s_md_downloading ? "Cancel" : "Search",
                    ACT_PICCO_OPDS_SEARCH, true);
    } else {
        draw_button(screen, Rect{14, 68, (int16_t)(g_w - 154), 48},
                    picco_md_has_creds() ? "English chapters - signed in"
                                         : "English chapters, no account",
                    ACT_PICCO_OPDS_SEARCH);
        draw_button(screen, Rect{(int16_t)(g_w - 130), 68, 116, 48}, "Search",
                    ACT_PICCO_OPDS_SEARCH, true);
    }
    if (!s_md_chapters_mode) {
        const char *labels[15];
        for (int i = 0; i < 15; i++) labels[i] = MD_PRESETS[i].label;
        draw_preset_chips(screen, labels, 124);
    }
    {
        char st[160];
        if (s_md_chapters_mode && !s_md_busy && s_md_chapter_count > 0 &&
            s_md_status[0] >= '0' && s_md_status[0] <= '9')
            snprintf(st, sizeof(st), "%s - earliest first", s_md_status);
        else
            strlcpy(st, s_md_status, sizeof(st));
        char st_fit[160];
        ellipsize_to(st_fit, sizeof(st_fit), FONT_M14, st, g_w - 32);
        draw_text(16, s_md_chapters_mode ? 124 : 272, FONT_M14, st_fit,
                  Color::DarkGray);
    }

    const int count = s_md_chapters_mode ? s_md_chapter_count : s_md_series_count;
    if (s_md_offset < 0) s_md_offset = 0;
    if (count > 0 && s_md_offset >= count)
        s_md_offset = ((count - 1) / md_per_page()) * md_per_page();
    const int top = s_md_chapters_mode ? 154 : 298;
    const int row_h = 64;
    for (int i = 0; i < md_per_page(); ++i) {
        int idx = s_md_offset + i;
        if (idx >= count) break;
        Rect r{14, (int16_t)(top + i * (row_h + 6)), (int16_t)(g_w - 28), (int16_t)row_h};
        auto &t = screen.frame().target();
        t.stroke(r, Paint::solid(Color::Black), 2, 10);
        char line1[160];
        char line2[128];
        bool grey = false;
        if (s_md_chapters_mode) {
            const picco_md_chapter_t &c = s_md_chapters[idx];
            char head[40];
            if (!c.chapter[0]) strlcpy(head, "Oneshot", sizeof(head));
            else if (c.volume[0])
                snprintf(head, sizeof(head), "Vol.%s Ch.%s", c.volume, c.chapter);
            else snprintf(head, sizeof(head), "Ch.%s", c.chapter);
            if (c.title[0]) snprintf(line1, sizeof(line1), "%s - %s", head, c.title);
            else strlcpy(line1, head, sizeof(line1));
            grey = c.external || c.pages == 0;
            if (grey)
                snprintf(line2, sizeof(line2), "External%s%s - not downloadable",
                         c.group[0] ? " - " : "", c.group);
            else
                snprintf(line2, sizeof(line2), "%s%s%u pages",
                         c.group, c.group[0] ? " - " : "", (unsigned)c.pages);
        } else {
            const picco_md_series_t &m = s_md_series[idx];
            strlcpy(line1, m.title, sizeof(line1));
            char year[16] = "";
            if (m.year) snprintf(year, sizeof(year), " - %u", (unsigned)m.year);
            char last[32] = "";
            if (m.last_chapter[0])
                snprintf(last, sizeof(last), " - to Ch.%s", m.last_chapter);
            snprintf(line2, sizeof(line2), "%s%s%s",
                     m.status[0] ? m.status : "series", year, last);
        }
        char fit1[160], fit2[128];
        ellipsize_to(fit1, sizeof(fit1), FONT_M16, line1, r.width - 24);
        ellipsize_to(fit2, sizeof(fit2), FONT_M14, line2, r.width - 24);
        draw_text(r.x + 12, r.y + 10, FONT_M16, fit1,
                  grey ? Color::DarkGray : Color::Black);
        draw_text(r.x + 12, r.y + 38, FONT_M14, fit2, Color::DarkGray);
        /* Rows reuse the OPDS row actions; on_opds_row page-checks.
         * External chapters are greyed and not tappable. */
        if (!grey)
            screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_OPDS_ROW_BASE + i));
    }

    if (count == 0 && !s_md_busy)
        draw_text_centered(g_w / 2, s_md_chapters_mode ? 220 : 360,
                           FONT_M14,
                           s_md_chapters_mode
                               ? "No English chapters here"
                               : "Nothing here yet - tap a chip above",
                           Color::DarkGray);
    if (count > md_per_page()) {
        const int fy = g_h - 68;
        if (s_md_offset > 0) {
            draw_button(screen, Rect{14, (int16_t)fy, 72, 48}, "First",
                        ACT_PICCO_LIST_FIRST);
            draw_button(screen, Rect{92, (int16_t)fy, 72, 48}, "< Prev",
                        ACT_PICCO_LIST_PREV);
        }
        char pg[48];
        int last = s_md_offset + md_per_page();
        if (last > count) last = count;
        snprintf(pg, sizeof(pg), "%d-%d of %d", s_md_offset + 1, last, count);
        draw_text_centered(g_w / 2, fy + 14, FONT_M14, pg, Color::DarkGray);
        if (s_md_offset + md_per_page() < count) {
            draw_button(screen, Rect{316, (int16_t)fy, 72, 48}, "Next >",
                        ACT_PICCO_LIST_NEXT);
            draw_button(screen, Rect{394, (int16_t)fy, 72, 48}, "Latest",
                        ACT_PICCO_LIST_LATEST);
        }
    }
}

/* Comics: the comic itself first (full width, letterboxed like a
 * manga page), title/date + alt text below, Older/Newer to
 * doomscroll. Reuses the reader prev/next actions (no new handlers):
 * READ_PREV = newer, READ_NEXT = older, matching the side buttons. */
/* Full-screen post/comments (Harry): no lanes, packed comments,
 * end prompt More comments / Next post / Back to headlines. */
static void render_reddit_detail(Screen &screen)
{
    bool pics = s_reddit_mode == PICCO_REDDIT_PICS;
    auto &t = screen.frame().target();
    if (s_reddit_at < 0 || s_reddit_at >= s_reddit_count) {
        draw_text_centered(g_w / 2, 300, FONT_M16, "No post",
                           Color::DarkGray);
        return;
    }
    const picco_reddit_post_t &post = s_reddit_posts[s_reddit_at];
    int pages = pics ? 0 : reddit_comment_pages();
    bool end_prompt = !pics && s_reddit_sub > pages;
    int y = 66;
    int title_lines = wrapped_lines(g_w - 28, FONT_M20, post.title);
    if (title_lines < 1) title_lines = 1;
    if (title_lines > 3) title_lines = 3;
    draw_wrapped(14, y, g_w - 28, FONT_M20, post.title, 3, 4, false);
    y += title_lines * (line_height(FONT_M20) + 4) + 8;
    char meta[96];
    snprintf(meta, sizeof(meta), "+%d / -%d votes - %d comments",
             post.upvotes, post.downvotes, post.comments);
    draw_wrapped(14, y, g_w - 28, FONT_M14, meta, 1, 0, false,
                 Color::DarkGray);
    y += 30;
    if (end_prompt) {
        draw_text_centered(g_w / 2, y + 60, FONT_M20,
                           "End of comments");
        char line[64];
        snprintf(line, sizeof(line), "%d comments read",
                 s_reddit_detail_count);
        draw_text_centered(g_w / 2, y + 100, FONT_M16, line,
                           Color::DarkGray);
        int by = y + 160;
        if (s_reddit_detail_more)
            draw_button(screen, Rect{70, (int16_t)by, 340, 60},
                        "More comments",
                        (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 6),
                        true);
        draw_button(screen, Rect{70, (int16_t)(by + 76), 340, 60},
                    "Next post >", ACT_PICCO_READ_NEXT);
        draw_button(screen, Rect{70, (int16_t)(by + 152), 340, 60},
                    "Back to headlines",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 5));
    } else if (pics) {
        if (s_reddit_img_ok && s_reddit_bw1) {
            freeink::ui::BitmapRef bmp;
            bmp.data = s_reddit_bw1;
            bmp.width = (uint16_t)COMIC_W;
            bmp.height = (uint16_t)COMIC_H;
            bmp.format = freeink::ui::BitmapFormat::BW1;
            bmp.progmem = false;
            t.bitmap(Rect{40, (int16_t)y, 400, 416}, bmp,
                     freeink::ui::BitmapMode::Stretch);
        } else {
            draw_pet(screen, g_w / 2 - 40, y + 80, 10,
                     s_reddit_busy ? PET_THINK : PET_IDLE);
            draw_text_centered(g_w / 2, y + 200, FONT_M16,
                               s_reddit_busy
                                   ? "dash is fetching your pic..."
                                   : "No pic to show - Next >",
                               Color::DarkGray);
        }
    } else if (s_reddit_sub == 0) {
        if (post.body[0]) {
            int body_lines = wrapped_lines(g_w - 28, FONT_M20,
                                           post.body);
            draw_wrapped(14, y, g_w - 28, FONT_M20, post.body, 10, 4,
                         false);
            if (body_lines > 10)
                draw_text(14, y + 10 * (line_height(FONT_M20) + 4) + 6,
                          FONT_M14,
                          "(post continues - Next > for comments)",
                          Color::DarkGray);
        }
        else
            draw_wrapped(14, y, g_w - 28, FONT_M16,
                         s_reddit_busy ? "Loading comments..."
                         : s_reddit_detail_count
                             ? "Next > for top comments"
                             : "No comments loaded - More comments",
                         3, 4, false, Color::DarkGray);
    } else {
        int cstart = 0, cend = 0;
        reddit_comment_range(s_reddit_sub, &cstart, &cend);
        int area_end = g_h - 130;
        for (int ci = cstart; ci < cend && y + 40 < area_end; ci++) {
            const picco_reddit_comment_t &cm =
                s_reddit_detail_comments[ci];
            char head[96];
            snprintf(head, sizeof(head),
                     "Comment %d/%d - +%d / -%d%s%s", ci + 1,
                     s_reddit_detail_count, cm.upvotes, cm.downvotes,
                     cm.author[0] ? " - u/" : "", cm.author);
            char head_fit[96];
            ellipsize_to(head_fit, sizeof(head_fit), FONT_M14, head,
                         g_w - 28);
            draw_wrapped(14, y, g_w - 28, FONT_M14, head_fit, 1, 0,
                         false, Color::DarkGray);
            y += 26;
            int max_lines = (area_end - y) /
                            (line_height(FONT_M20) + 4);
            if (max_lines < 1) max_lines = 1;
            int drawn = draw_wrapped(14, y, g_w - 28, FONT_M20,
                                     cm.text, max_lines, 4, false);
            if (drawn < 1) drawn = 1;
            y += drawn * (line_height(FONT_M20) + 4) + 16;
        }
    }
    {
        char st_fit[128];
        ellipsize_to(st_fit, sizeof(st_fit), FONT_M14,
                     s_reddit_status, g_w - 28);
        draw_wrapped(14, g_h - 96, g_w - 28, FONT_M14, st_fit,
                     1, 0, false, Color::DarkGray);
    }
    draw_button(screen, Rect{14, (int16_t)(g_h - 68), 110, 54},
                "< Prev", ACT_PICCO_READ_PREV);
    draw_button(screen, Rect{132, (int16_t)(g_h - 68), 104, 54},
                "Headlines",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 5));
    if (!pics && s_reddit_detail_more && !end_prompt)
        draw_button(screen, Rect{244, (int16_t)(g_h - 68), 104, 54},
                    "More",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 6));
    draw_button(screen, Rect{(int16_t)(g_w - 124),
                             (int16_t)(g_h - 68), 110, 54},
                "Next >", ACT_PICCO_READ_NEXT, true);
}

static void render_reddit(Screen &screen)
{
    char rtitle[32];
    snprintf(rtitle, sizeof(rtitle), "R/%.24s", reddit_sub_name());
    for (char *c = rtitle; *c; c++)
        if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 'a' + 'A');
    char stitle[40];
    snprintf(stitle, sizeof(stitle), "SEARCH: %.24s",
             s_reddit_search_query);
    draw_header(screen, s_reddit_pick
                            ? (s_reddit_show_results ? stitle
                                                     : "SUGGESTED SUBS")
                            : rtitle,
                true);
    if (s_reddit_pick) {
        auto &t = screen.frame().target();
        int cw = (g_w - 28 - 5 * 6) / 6;
        for (int i = 0; i < 6; i++) {
            Rect chip{(int16_t)(14 + i * (cw + 6)), 66,
                      (int16_t)cw, 44};
            bool on = i == s_sugg_cat;
            t.fill(chip, Paint::solid(on ? Color::Black : Color::White), 10);
            t.stroke(chip, Paint::solid(Color::Black), 2, 10);
            draw_text_centered(chip.x + cw / 2, 78, FONT_M14,
                               REDDIT_SUGG_CATS[i],
                               on ? Color::White : Color::Black);
            screen.frame().hit(chip, (freeink::ui::ActionId)(
                ACT_PICCO_ROW_BASE + i));
        }
        if (s_reddit_show_results) {
            if (s_reddit_busy || s_reddit_sub_result_count <= 0) {
                draw_text_centered(g_w / 2, 300, FONT_M16,
                                   s_reddit_busy
                                       ? "Searching..."
                                       : "No matches - try another search",
                                   Color::DarkGray);
            } else {
                int rows = s_reddit_sub_result_count;
                if (rows > 10) rows = 10;
                for (int k = 0; k < rows; k++) {
                    const picco_reddit_sub_t &r =
                        s_reddit_sub_results[k];
                    Rect row{(int16_t)14, (int16_t)(132 + k * 58),
                             (int16_t)(g_w - 28), 52};
                    t.fill(row, Paint::solid(Color::White), 10);
                    t.stroke(row, Paint::solid(Color::Black), 2, 10);
                    char line[160];
                    if (r.subscribers >= 1000000)
                        snprintf(line, sizeof(line),
                                 "r/%.23s - %d.%dM - %.90s", r.name,
                                 r.subscribers / 1000000,
                                 (r.subscribers / 100000) % 10, r.desc);
                    else if (r.subscribers >= 1000)
                        snprintf(line, sizeof(line),
                                 "r/%.23s - %dk - %.90s", r.name,
                                 r.subscribers / 1000, r.desc);
                    else if (r.subscribers > 0)
                        snprintf(line, sizeof(line),
                                 "r/%.23s - %d - %.90s", r.name,
                                 r.subscribers, r.desc);
                    else
                        snprintf(line, sizeof(line), "r/%.23s - %.90s",
                                 r.name, r.desc);
                    char line_fit[160];
                    ellipsize_to(line_fit, sizeof(line_fit), FONT_M16,
                                 line, g_w - 48);
                    draw_wrapped(row.x + 10, row.y + 16, g_w - 48,
                                 FONT_M16, line_fit, 1, 0, false);
                    screen.frame().hit(
                        row, (freeink::ui::ActionId)(
                                 ACT_PICCO_APP_GRID_BASE + k));
                }
            }
            {
                char st_fit[128];
                ellipsize_to(st_fit, sizeof(st_fit), FONT_M14,
                             s_reddit_status, g_w - 28);
                draw_wrapped(14, g_h - 96, g_w - 28, FONT_M14,
                             st_fit, 1, 0, false, Color::DarkGray);
            }
            draw_button(screen, Rect{14, (int16_t)(g_h - 68), 130, 54},
                        "Suggested", (freeink::ui::ActionId)(
                                         ACT_PICCO_APP_GRID_BASE + 16));
            draw_button(screen, Rect{156, (int16_t)(g_h - 68), 150, 54},
                        "Search again", (freeink::ui::ActionId)(
                                            ACT_PICCO_APP_GRID_BASE + 18));
            return;
        }
        int total = sugg_count();
        int pages = (total + 15) / 16;
        if (pages < 1) pages = 1;
        if (s_sugg_page >= pages) s_sugg_page = pages - 1;
        if (s_sugg_page < 0) s_sugg_page = 0;
        const int cols = 4, gap = 8, top = 122;
        const int tw = (g_w - 28 - (cols - 1) * gap) / cols;
        const int th = 132;
        for (int k = 0; k < 16; ++k) {
            RedditSugg e;
            if (!sugg_at(s_sugg_page * 16 + k, &e)) break;
            Rect r{(int16_t)(14 + (k % cols) * (tw + gap)),
                   (int16_t)(top + (k / cols) * (th + gap)),
                   (int16_t)tw, (int16_t)th};
            bool recent = s_sugg_cat == 0 &&
                          s_sugg_page * 16 + k < s_reddit_recent_count;
            t.fill(r, Paint::solid(recent ? Color::Black : Color::White), 12);
            t.stroke(r, Paint::solid(Color::Black), 2, 12);
            char label_fit[48];
            ellipsize_to(label_fit, sizeof(label_fit), FONT_M16,
                         e.label, (tw - 12) * 2 - 16);
            draw_wrapped(r.x + 6, r.y + 34, tw - 12, FONT_M16,
                         label_fit, 2, 0, true,
                         recent ? Color::White : Color::Black);
            char sub[32], sub_fit[32];
            snprintf(sub, sizeof(sub), "r/%.23s", e.sub);
            ellipsize_to(sub_fit, sizeof(sub_fit), FONT_M14, sub,
                         tw - 12);
            draw_wrapped(r.x + 6, r.y + th - 34, tw - 12, FONT_M14,
                         sub_fit, 1, 0, true,
                         recent ? Color::White : Color::DarkGray);
            screen.frame().hit(r, (freeink::ui::ActionId)(
                ACT_PICCO_APP_GRID_BASE + k));
        }
        char more[40];
        snprintf(more, sizeof(more), "More suggestions %d/%d",
                 s_sugg_page + 1, pages);
        draw_button(screen, Rect{14, (int16_t)(g_h - 68), 90, 54},
                    "< Prev", (freeink::ui::ActionId)(
                        ACT_PICCO_APP_GRID_BASE + 16));
        draw_button(screen, Rect{112, (int16_t)(g_h - 68), 130, 54},
                    "Search subs", (freeink::ui::ActionId)(
                        ACT_PICCO_APP_GRID_BASE + 18));
        draw_button(screen, Rect{(int16_t)(g_w - 224),
                                 (int16_t)(g_h - 68), 210, 54},
                    more, (freeink::ui::ActionId)(
                        ACT_PICCO_APP_GRID_BASE + 17),
                    s_sugg_page + 1 < pages);
        return;
    }
    if (s_reddit_detail) { render_reddit_detail(screen); return; }
    {
        auto &t = screen.frame().target();
        int cw = (g_w - 28 - 5 * 6) / 6;
        for (int i = 0; i < 6; i++) {
            Rect chip{(int16_t)(14 + i * (cw + 6)), 62,
                      (int16_t)cw, 40};
            bool on = i < 5 && i == s_reddit_cat;
            t.fill(chip, Paint::solid(on ? Color::Black
                                         : Color::White), 10);
            t.stroke(chip, Paint::solid(Color::Black), 2, 10);
            draw_text_centered(chip.x + cw / 2, 72, FONT_M14,
                               i == 5 ? "Subs" : REDDIT_CATS[i].label,
                               on ? Color::White : Color::Black);
            screen.frame().hit(chip, (freeink::ui::ActionId)(
                ACT_PICCO_APP_GRID_BASE + i));
        }
    }
    /* Sort chips: Top today / Recent / Hot (remembered). */
    {
        static const char *SORTS[3] = {"Top today", "Recent", "Hot"};
        auto &t = screen.frame().target();
        for (int i = 0; i < 3; i++) {
            Rect chip{(int16_t)(14 + i * 100), 106, 94, 38};
            bool on = i == s_reddit_sort;
            t.fill(chip, Paint::solid(on ? Color::Black : Color::White), 10);
            t.stroke(chip, Paint::solid(Color::Black), 2, 10);
            draw_text_centered(chip.x + 47, 116, FONT_M14, SORTS[i],
                               on ? Color::White : Color::Black);
            screen.frame().hit(chip, (freeink::ui::ActionId)(
                ACT_PICCO_ROW_BASE + 2 + i));
        }
        draw_text(322, 116, FONT_M14, "READ", Color::DarkGray);
    }
    /* Right lane: read posts (Harry), newest first + Clear. */
    {
        reddit_read_load();
        auto &t = screen.frame().target();
        t.fill(Rect{308, 106, 2, (int16_t)(g_h - 240)},
               Paint::solid(Color::Black));
        int shown = s_reddit_read_count < 8 ? s_reddit_read_count : 8;
        for (int i = 0; i < shown; i++) {
            const RedditRead &r =
                s_reddit_read[s_reddit_read_count - 1 - i];
            draw_wrapped(318, 146 + i * 62, g_w - 332, FONT_M14,
                         r.title, 3, 2, false, Color::DarkGray);
        }
        if (s_reddit_read_count == 0)
            draw_wrapped(318, 146, g_w - 332, FONT_M14,
                         "Read posts land here", 3, 2, false,
                         Color::DarkGray);
        bool clear_armed =
            esp_timer_get_time() < s_reddit_clear_armed_until_us;
        draw_button(screen, Rect{318, (int16_t)(g_h - 196),
                                 (int16_t)(g_w - 332), 48},
                    clear_armed ? "Tap again to clear" : "Clear read",
                    (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1),
                    clear_armed);
    }
    /* Left lane: headlines only, >=5 tappable rows (Harry). */
    {
        auto &t = screen.frame().target();
        int unread[PICCO_REDDIT_MAX_POSTS];
        int n_unread = 0;
        for (int i = 0; i < s_reddit_count; i++)
            if (!reddit_is_read(s_reddit_posts[i]))
                unread[n_unread++] = i;
        int pages = (n_unread + REDDIT_LIST_PER_PAGE - 1) /
                    REDDIT_LIST_PER_PAGE;
        if (pages < 1) pages = 1;
        if (s_reddit_list_page >= pages) s_reddit_list_page = pages - 1;
        if (s_reddit_list_page < 0) s_reddit_list_page = 0;
        if (n_unread == 0) {
            draw_pet(screen, 110, 220, 10,
                     s_reddit_busy ? PET_THINK : PET_IDLE);
            draw_text_centered(150, 340, FONT_M16,
                               s_reddit_busy
                                   ? "dash is fetching posts..."
                                   : "No headlines - Refresh",
                               Color::DarkGray);
        }
        for (int k = 0; k < REDDIT_LIST_PER_PAGE; k++) {
            int at = s_reddit_list_page * REDDIT_LIST_PER_PAGE + k;
            if (at >= n_unread) break;
            const picco_reddit_post_t &post =
                s_reddit_posts[unread[at]];
            Rect row{14, (int16_t)(152 + k * 88), 286, 82};
            t.fill(row, Paint::solid(Color::White), 10);
            t.stroke(row, Paint::solid(Color::Black), 2, 10);
            char title[160];
            /* Row holds 2 lines: ellipsize for two, not one. */
            ellipsize_to(title, sizeof(title), FONT_M16, post.title,
                         262 * 2 - 16);
            draw_wrapped(row.x + 10, row.y + 8, 262, FONT_M16,
                         title, 2, 2, false);
            char meta[64], meta_fit[64];
            snprintf(meta, sizeof(meta), "+%d votes - %d comments",
                     post.upvotes, post.comments);
            ellipsize_to(meta_fit, sizeof(meta_fit), FONT_M14, meta,
                         262);
            draw_text(row.x + 10, row.y + 56, FONT_M14, meta_fit,
                      Color::DarkGray);
            if (!s_reddit_busy)
                screen.frame().hit(
                    row, (freeink::ui::ActionId)(
                             ACT_PICCO_NEWS_ITEM_BASE + unread[at]));
        }
        char pg[32];
        snprintf(pg, sizeof(pg), "Headlines %d/%d",
                 s_reddit_list_page + 1, pages);
        draw_text(14, g_h - 122, FONT_M14, pg, Color::DarkGray);
    }
    {
        char st_fit[128];
        ellipsize_to(st_fit, sizeof(st_fit), FONT_M14,
                     s_reddit_status, g_w - 28);
        draw_wrapped(14, g_h - 96, g_w - 28, FONT_M14, st_fit, 1, 0,
                     false, Color::DarkGray);
    }
    draw_button(screen, Rect{14, (int16_t)(g_h - 68), 130, 54},
                "< Prev", ACT_PICCO_READ_PREV);
    draw_button(screen, Rect{(int16_t)(g_w / 2 - 70), (int16_t)(g_h - 68),
                             140, 54},
                "Refresh", (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0),
                true);
    draw_button(screen, Rect{(int16_t)(g_w - 144), (int16_t)(g_h - 68),
                             130, 54},
                "Next >", ACT_PICCO_READ_NEXT);
}

static void render_comics(Screen &screen)
{
    draw_header(screen, "Comics", true);
    auto &t = screen.frame().target();
    const int img_y = 62;
    int slot = s_comic_slot;
    if (s_comic_have && s_comic_img_ok[slot] && s_comic_bw1[slot]) {
        freeink::ui::BitmapRef bmp;
        bmp.data = s_comic_bw1[slot];
        bmp.width = (uint16_t)COMIC_W;
        bmp.height = (uint16_t)COMIC_H;
        bmp.format = freeink::ui::BitmapFormat::BW1;
        bmp.progmem = false;
        t.bitmap(Rect{0, (int16_t)img_y, (int16_t)COMIC_W,
                      (int16_t)COMIC_H},
                 bmp, freeink::ui::BitmapMode::Stretch);
        /* Double-tap the strip: zoom in/out at the finger. */
        screen.frame().hit(Rect{0, (int16_t)img_y, (int16_t)COMIC_W,
                                (int16_t)COMIC_H},
                           (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1));
    } else {
        /* Loading dash, or an undecodable comic's placeholder.
         * The placeholder keeps the strip hit rect: after a failed
         * zoom render the double-tap back to fit must still land. */
        draw_pet(screen, g_w / 2 - 40, img_y + 150, 10,
                 s_comic_busy ? PET_THINK : PET_IDLE);
        draw_text_centered(g_w / 2, img_y + 260, FONT_M16,
                           s_comic_busy ? "dash is fetching your comic..."
                           : s_comic_have
                               ? "This comic's image can't show - title below"
                               : "No comic to show yet",
                           Color::DarkGray);
        screen.frame().hit(Rect{0, (int16_t)img_y, (int16_t)COMIC_W,
                                (int16_t)COMIC_H},
                           (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1));
    }
    int y = img_y + COMIC_H + 8;
    if (s_comic_have) {
        const picco_comic_t &m = s_comic_meta[slot];
        char line[160];
        if (s_comic_src == 1) {
            if (m.year > 0)
                snprintf(line, sizeof(line), "SMBC  %s  (%d-%02d-%02d)",
                         m.title[0] ? m.title : "SMBC",
                         m.year, m.month, m.day);
            else
                snprintf(line, sizeof(line), "SMBC  %s",
                         m.title[0] ? m.title : "SMBC");
        } else if (m.year > 0)
            snprintf(line, sizeof(line), "#%d  %s  (%d-%02d-%02d)",
                     m.num, m.title[0] ? m.title : "xkcd",
                     m.year, m.month, m.day);
        else
            snprintf(line, sizeof(line), "#%d  %s", m.num,
                     m.title[0] ? m.title : "xkcd");
        char eline[160];
        ellipsize_to(eline, sizeof(eline), FONT_M16, line, g_w - 28);
        draw_wrapped(14, y, g_w - 28, FONT_M16, eline, 1, 0, false);
        y += 26;
        if (m.alt[0])
            draw_wrapped(14, y, g_w - 28, FONT_M14, m.alt, 4, 2, false,
                         Color::DarkGray);
    }
    {
        char st[160];
        if (s_comic_busy && s_comic_started_us) {
            int secs = (int)((esp_timer_get_time() - s_comic_started_us) / 1000000);
            snprintf(st, sizeof(st), "%s (%ds)", s_comic_status, secs);
        } else {
            strlcpy(st, s_comic_status, sizeof(st));
        }
        char est[160];
        ellipsize_to(est, sizeof(est), FONT_M14, st, g_w - 28);
        draw_wrapped(14, g_h - 96, g_w - 28, FONT_M14, est, 1, 0,
                     false, Color::DarkGray);
    }
    /* draw_button's last arg is filled emphasis, not enabled: taps at
     * either end toast why (comic_turn). Older is the doomscroll. */
    draw_button(screen, Rect{14, (int16_t)(g_h - 68), 130, 54},
                "< Newer", ACT_PICCO_READ_PREV,
                s_comic_src == 1 ? s_smbc_at > 0 : s_comic_at > 0);
    /* Source toggle: xkcd <-> SMBC, remembered across boots. */
    draw_button(screen, Rect{(int16_t)(g_w / 2 - 70), (int16_t)(g_h - 68),
                             140, 54},
                s_comic_src == 1 ? "SMBC" : "xkcd",
                (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0), true);
    draw_button(screen, Rect{(int16_t)(g_w - 144), (int16_t)(g_h - 68),
                             130, 54},
                "Older >", ACT_PICCO_READ_NEXT,
                s_comic_src == 1 || s_comic_at > 1);
}


/* ─── Tetris, landscape ───────────────────────────────────────────────
 * Harry: "Make a full working tetris game, Its landscape game."
 * Held sideways the panel is 800 wide (u, along portrait y) by 480
 * tall (v, portrait x reversed — same mapping as the timer's
 * fill_landscape). Board centre, score/next/dash on the left, big
 * touch controls on the right. Text is a tiny 3x5 pixel font drawn
 * in landscape coordinates, since draw_text only runs portrait.
 * Controls reuse the ROW_BASE actions (no new handlers):
 *   0 Left  1 Right  2 Rotate (also tap the board)  3 Drop (hard)
 *   4 Start/Pause/Resume  5 New  6 Exit  7 Down (soft)
 * Side buttons move, long Left rotates, long Right hard-drops,
 * swipes move/slam/rotate. Gravity 800 ms at level 1 (see
 * picco_tetris_gravity_ms): one partial refresh per step, and the
 * frame only changes where cells/score changed, so the present
 * diff stays small. */

static const uint8_t TET_GLYPH[36][5] = {
    /* A-Z */
    {2,5,7,5,5},{6,5,6,5,6},{3,4,4,4,3},{6,5,5,5,6},{7,4,6,4,7},
    {7,4,6,4,4},{3,4,5,5,3},{5,5,7,5,5},{7,2,2,2,7},{1,1,1,5,2},
    {5,5,6,5,5},{4,4,4,4,7},{5,7,5,5,5},{5,7,7,7,5},{2,5,5,5,2},
    {6,5,6,4,4},{2,5,5,6,3},{6,5,6,5,5},{3,4,2,1,6},{7,2,2,2,2},
    {5,5,5,5,7},{5,5,5,5,2},{5,5,7,7,5},{5,5,2,5,5},{5,5,2,2,2},
    {7,1,2,4,7},
    /* 0-9 */
    {7,5,5,5,7},{2,6,2,2,7},{6,1,2,4,7},{6,1,2,1,6},{5,5,7,1,1},
    {7,4,6,1,6},{3,4,6,5,2},{7,1,2,2,2},{2,5,2,5,2},{2,5,3,1,6},
};
static const uint8_t *tet_glyph(char c)
{
    static const uint8_t SPACE[5] = {0,0,0,0,0};
    static const uint8_t BANG[5] = {2,2,2,0,2};
    static const uint8_t COLON[5] = {0,2,0,2,0};
    static const uint8_t LT[5] = {1,2,4,2,1};
    static const uint8_t GT[5] = {4,2,1,2,4};
    static const uint8_t DASH[5] = {0,0,7,0,0};
    if (c >= 'A' && c <= 'Z') return TET_GLYPH[c - 'A'];
    if (c >= '0' && c <= '9') return TET_GLYPH[26 + c - '0'];
    if (c == '!') return BANG;
    if (c == ':') return COLON;
    if (c == '<') return LT;
    if (c == '>') return GT;
    if (c == '-') return DASH;
    return SPACE;
}

static void tet_fill(Screen &screen, int u, int v, int w, int h, Color c)
{
    screen.frame().target().fill(
        Rect{(int16_t)(g_w - (v + h)), (int16_t)u, (int16_t)h, (int16_t)w},
        Paint::solid(c));
}

static int tet_text_w(const char *str, int scale)
{
    int n = (int)strlen(str);
    return n ? n * 4 * scale - scale : 0;
}

static void tet_text(Screen &screen, int u, int v, int scale,
                     const char *str, Color c = Color::Black)
{
    for (const char *p = str; *p; p++, u += 4 * scale) {
        const uint8_t *g = tet_glyph(*p);
        for (int r = 0; r < 5; r++)
            for (int col = 0; col < 3; col++)
                if (g[r] & (4 >> col))
                    tet_fill(screen, u + col * scale, v + r * scale,
                             scale, scale, c);
    }
}

static void tet_text_centered(Screen &screen, int uc, int v, int scale,
                              const char *str, Color c = Color::Black)
{
    tet_text(screen, uc - tet_text_w(str, scale) / 2, v, scale, str, c);
}

static Rect tet_rect(int u, int v, int w, int h)
{
    return Rect{(int16_t)(g_w - (v + h)), (int16_t)u, (int16_t)h, (int16_t)w};
}

static void tet_button(Screen &screen, int u, int v, int w, int h,
                       const char *label, int row, bool filled = false)
{
    auto &t = screen.frame().target();
    Rect r = tet_rect(u, v, w, h);
    if (filled) t.fill(r, Paint::solid(Color::Black), 12);
    else t.stroke(r, Paint::solid(Color::Black), 3, 12);
    int scale = strlen(label) > 4 ? 3 : 4;
    tet_text_centered(screen, u + w / 2, v + (h - 5 * scale) / 2, scale,
                      label, filled ? Color::White : Color::Black);
    screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + row));
}

/* One board cell. Settled/falling cells shade by piece (black, dark
 * and light gray cycle) so pieces stay tellable apart in 4 grays;
 * the falling piece gets a white core, the ghost is an outline. */
static void tet_cell(Screen &screen, int bu, int bv, int cx, int cy,
                     int cell, int piece, int kind /*0 settled 1 falling 2 ghost*/)
{
    int u = bu + cx * cell, v = bv + cy * cell;
    auto &t = screen.frame().target();
    if (kind == 2) {
        t.stroke(tet_rect(u + 2, v + 2, cell - 4, cell - 4),
                 Paint::solid(Color::DarkGray), 2, 3);
        return;
    }
    static const Color SHADE[3] = {Color::Black, Color::DarkGray,
                                   Color::LightGray};
    t.fill(tet_rect(u + 1, v + 1, cell - 2, cell - 2),
           Paint::solid(SHADE[piece % 3]), 3);
    t.stroke(tet_rect(u + 1, v + 1, cell - 2, cell - 2),
             Paint::solid(Color::Black), 2, 3);
    if (kind == 1)
        tet_fill(screen, u + cell / 2 - 3, v + cell / 2 - 3, 6, 6,
                 Color::White);
}

static void tet_save_best(void)
{
    if (s_tet_started && s_tet.score > s_tet_best) {
        s_tet_best = s_tet.score;
        s_tet_new_best = true;
        s_tet_best_dirty = true;
    }
    /* A load hiccup may hide a higher stored best: keep the RAM
     * best dirty and write it only after a load succeeds and
     * confirms it really is the best (open_tetris). */
    if (!s_tet_best_dirty || s_tet_no_save) return;
    nvs_handle_t h;
    esp_err_t err = nvs_open("picco_cfg", NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_i32(h, "tetris_hi", s_tet_best);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK)
        ESP_LOGW("picco.hub", "tetris best save failed: %s",
                 esp_err_to_name(err));
    else
        s_tet_best_dirty = false;
}

static void tetris_pause(void)
{
    if (s_tet_started && !s_tet.over) s_tet_paused = true;
    tet_save_best();
}

static void tet_new_game(void)
{
    tet_save_best();   /* bank a mid-game best before discarding it */
    uint32_t seed = (uint32_t)esp_timer_get_time() ^
                    ((uint32_t)time(nullptr) << 16) ^ 0x7E7u;
    picco_tetris_init(&s_tet, seed);
    s_tet_started = true;
    s_tet_new_best = false;
    s_tet_paused = false;
    s_tet_new_armed_until_us = 0;
    s_tet_cheer[0] = '\0';
    s_tet_next_us = esp_timer_get_time() +
                    (int64_t)picco_tetris_gravity_ms(s_tet.level) * 1000;
    request_draw();
}

static void open_tetris(void)
{
    /* Retry the best load on every entry: NOT_FOUND is a fresh
     * best (saveable), any other error blocks saving so a lower
     * RAM best can't overwrite the stored one. */
    nvs_handle_t h;
    esp_err_t err = nvs_open("picco_cfg", NVS_READONLY, &h);
    if (err == ESP_OK) {
        int32_t hi = 0;
        err = nvs_get_i32(h, "tetris_hi", &hi);
        nvs_close(h);
        if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
            int best = hi > 100000000 ? 100000000
                       : hi > 0 ? (int)hi : 0;
            s_tet_no_save = false;
            if (best >= s_tet_best) {
                s_tet_best = best;
                s_tet_best_dirty = false;   /* stored already wins */
            } else if (s_tet_best_dirty) {
                tet_save_best();   /* RAM best confirmed higher */
            }
        } else if (!s_tet_no_save) {
            s_tet_no_save = true;
            ESP_LOGW("picco.hub", "tetris best load error: not "
                     "saving over the stored best");
        }
    } else if (err == ESP_ERR_NVS_NOT_FOUND) {
        s_tet_no_save = false;   /* fresh namespace, saveable */
        if (s_tet_best_dirty) tet_save_best();
    } else if (!s_tet_no_save) {
        s_tet_no_save = true;
        ESP_LOGW("picco.hub", "tetris best load error: not "
                 "saving over the stored best");
    }
    if (!s_tet_started)
        picco_tetris_init(&s_tet, 0x7E7u);   /* ready screen backdrop */
    s_tet_paused = true;   /* always land paused: tap START/RESUME */
    enter_page(HUB_TETRIS);
}

static void tet_after(int ev)
{
    if (ev & PICCO_TET_EV_LINES) {
        static const char *const CHEERS[5] = {
            "", "DASH: NICE!", "DASH: GREAT!", "DASH: WOW!",
            "DASH: TETRIS!!",
        };
        int ci = s_tet.last_clear < 0 ? 0
                 : s_tet.last_clear > 4 ? 4 : s_tet.last_clear;
        strlcpy(s_tet_cheer, CHEERS[ci], sizeof(s_tet_cheer));
        s_tet_cheer_until_us = esp_timer_get_time() + 2500000;
    }
    if (ev & PICCO_TET_EV_LOCKED)
        s_tet_next_us = esp_timer_get_time() +
                        (int64_t)picco_tetris_gravity_ms(s_tet.level) * 1000;
    if (ev & PICCO_TET_EV_OVER) tet_save_best();
    request_draw();
}

static void tetris_action(int row)
{
    if (s_page != HUB_TETRIS) return;
    if (row == 6) { go_back(); return; }          /* Exit -> Apps */
    if (row == 5) {                               /* New */
        /* One stray tap used to throw a scored game away. */
        if (s_tet_started && !s_tet.over && s_tet.score > 0 &&
            esp_timer_get_time() >= s_tet_new_armed_until_us) {
            s_tet_new_armed_until_us = esp_timer_get_time() + 4000000;
            strlcpy(s_tet_cheer, "NEW AGAIN?", sizeof(s_tet_cheer));
            s_tet_cheer_until_us = s_tet_new_armed_until_us;
            request_draw();
            return;
        }
        tet_new_game();
        return;
    }
    if (row == 4) {                               /* Start/Pause/Resume */
        if (!s_tet_started || s_tet.over) { tet_new_game(); return; }
        s_tet_paused = !s_tet_paused;
        if (!s_tet_paused)
            s_tet_next_us = esp_timer_get_time() +
                            (int64_t)picco_tetris_gravity_ms(s_tet.level) * 1000;
        request_draw();
        return;
    }
    if (!s_tet_started || s_tet.over) {           /* any play tap starts */
        if (row == 2 || row == 3) tet_new_game();
        return;
    }
    if (s_tet_paused) {
        /* A play tap (board included) resumes; it does not also
         * move/rotate/drop the piece Harry hasn't seen move yet. */
        s_tet_paused = false;
        s_tet_next_us = esp_timer_get_time() +
                        (int64_t)picco_tetris_gravity_ms(s_tet.level) * 1000;
        request_draw();
        return;
    }
    switch (row) {
    case 0: picco_tetris_move(&s_tet, -1); request_draw(); break;
    case 1: picco_tetris_move(&s_tet, 1); request_draw(); break;
    case 2: picco_tetris_rotate(&s_tet); request_draw(); break;
    case 3: tet_after(picco_tetris_hard_drop(&s_tet)); break;
    case 7: {
        int ev = picco_tetris_soft_drop(&s_tet);
        /* A soft step just before the gravity deadline used to
         * double-step (and lock) a beat later: restart the clock. */
        if (!ev)
            s_tet_next_us = esp_timer_get_time() +
                            (int64_t)picco_tetris_gravity_ms(s_tet.level) * 1000;
        tet_after(ev);
        break;
    }
    default: break;
    }
}

/* Gravity + cheer expiry, from the hub tick. One step per tick at
 * most: a late tick never bursts, it just re-arms from now. */
static bool tetris_tick(void)
{
    int64_t now = esp_timer_get_time();
    bool cheer_gone = false;
    if (s_tet_cheer[0] && now > s_tet_cheer_until_us) {
        s_tet_cheer[0] = '\0';
        cheer_gone = true;   /* expiry must not delay a gravity step */
    }
    if (!s_tet_started || s_tet_paused || s_tet.over) return cheer_gone;
    if (now < s_tet_next_us) return cheer_gone;
    int ev = picco_tetris_step(&s_tet);
    s_tet_next_us = now +
                    (int64_t)picco_tetris_gravity_ms(s_tet.level) * 1000;
    tet_after(ev);
    return true;
}

static void render_tetris(Screen &screen)
{
    auto &t = screen.frame().target();
    t.fill(Rect{0, 0, (int16_t)g_w, (int16_t)g_h}, Paint::solid(Color::White));

    const int cell = 21;
    const int bu = 295, bv = 30;                  /* board origin */
    const int bw = PICCO_TET_W * cell, bh = PICCO_TET_H * cell;

    /* Left panel: title, score, next, dash. */
    tet_text(screen, 24, 30, 5, "TETRIS");
    char num[24];
    tet_text(screen, 24, 84, 2, "SCORE");
    snprintf(num, sizeof(num), "%d", s_tet_started ? s_tet.score : 0);
    tet_text(screen, 24, 100, 4, num);
    tet_text(screen, 24, 140, 2, "BEST");
    snprintf(num, sizeof(num), "%d", s_tet_best);
    tet_text(screen, 24, 156, 3, num);
    tet_text(screen, 150, 140, 2, "LINES");
    snprintf(num, sizeof(num), "%d", s_tet_started ? s_tet.lines : 0);
    tet_text(screen, 150, 156, 3, num);
    tet_text(screen, 150, 190, 2, "LEVEL");
    snprintf(num, sizeof(num), "%d", s_tet_started ? s_tet.level : 1);
    tet_text(screen, 150, 206, 3, num);

    tet_text(screen, 24, 196, 2, "NEXT");
    t.stroke(tet_rect(24, 214, 96, 72), Paint::solid(Color::Black), 2, 8);
    {
        int cells[4][2], minx = 9, miny = 9, maxx = -9, maxy = -9;
        picco_tetris_cells(s_tet.next, 0, cells);
        for (int i = 0; i < 4; i++) {
            if (cells[i][0] < minx) minx = cells[i][0];
            if (cells[i][0] > maxx) maxx = cells[i][0];
            if (cells[i][1] < miny) miny = cells[i][1];
            if (cells[i][1] > maxy) maxy = cells[i][1];
        }
        const int pc = 16;
        int pu = 24 + (96 - (maxx - minx + 1) * pc) / 2;
        int pv = 214 + (72 - (maxy - miny + 1) * pc) / 2;
        for (int i = 0; i < 4; i++)
            tet_cell(screen, pu - minx * pc, pv - miny * pc,
                     cells[i][0], cells[i][1], pc, s_tet.next, 0);
    }

    {
        /* Original cute dash, always here (Harry: on all the games),
         * drawn in landscape: ink drop with point, eyes and feet. */
        tet_fill(screen, 196, 292, 8, 10, Color::Black);
        t.fill(tet_rect(182, 300, 36, 34), Paint::solid(Color::Black), 14);
        tet_fill(screen, 192, 312, 6, 8, Color::White);
        tet_fill(screen, 204, 312, 6, 8, Color::White);
        tet_fill(screen, 197, 324, 8, 3, Color::White);
        tet_fill(screen, 188, 336, 10, 4, Color::Black);
        tet_fill(screen, 204, 336, 10, 4, Color::Black);
        if (s_tet_cheer[0]) tet_text(screen, 24, 354, 3, s_tet_cheer);
        else {
            tet_text(screen, 24, 350, 2, "SIDE KEYS MOVE");
            tet_text(screen, 24, 368, 2, "SWIPE DOWN DROPS");
        }
    }
    tet_button(screen, 24, 396, 118, 56, "EXIT", 6);

    /* Board: settled stack, ghost, falling piece. */
    t.stroke(tet_rect(bu - 4, bv - 4, bw + 8, bh + 8),
             Paint::solid(Color::Black), 3, 6);
    for (int y = 0; y < PICCO_TET_H; y++)
        for (int x = 0; x < PICCO_TET_W; x++)
            if (s_tet.board[y][x])
                tet_cell(screen, bu, bv, x, y, cell,
                         s_tet.board[y][x] - 1, 0);
    if (s_tet_started && !s_tet.over) {
        int cells[4][2];
        picco_tetris_cells(s_tet.piece, s_tet.rot, cells);
        int gy = picco_tetris_ghost_y(&s_tet);
        if (gy > s_tet.y)
            for (int i = 0; i < 4; i++) {
                int cy = gy + cells[i][1];
                if (cy >= 0)
                    tet_cell(screen, bu, bv, s_tet.x + cells[i][0], cy,
                             cell, s_tet.piece, 2);
            }
        for (int i = 0; i < 4; i++) {
            int cy = s_tet.y + cells[i][1];
            if (cy >= 0)
                tet_cell(screen, bu, bv, s_tet.x + cells[i][0], cy,
                         cell, s_tet.piece, 1);
        }
    }
    /* Tapping the board rotates (or starts). Registered before the
     * overlay so START stays a button, not a board tap. */
    screen.frame().hit(tet_rect(bu, bv, bw, bh),
                       (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 2));

    /* Right panel: big touch controls. */
    tet_button(screen, 530, 30, 118, 76, "<", 0);
    tet_button(screen, 658, 30, 118, 76, ">", 1);
    tet_button(screen, 530, 118, 118, 76, "TURN", 2);
    tet_button(screen, 658, 118, 118, 76, "DOWN", 7);
    tet_button(screen, 530, 206, 246, 76, "DROP", 3, true);
    tet_button(screen, 530, 294, 118, 76,
               !s_tet_started || s_tet.over ? "START"
               : s_tet_paused ? "RESUME" : "PAUSE", 4);
    tet_button(screen, 658, 294, 118, 76,
               esp_timer_get_time() < s_tet_new_armed_until_us
                   ? "SURE?" : "NEW", 5,
               esp_timer_get_time() < s_tet_new_armed_until_us);
    tet_text_centered(screen, 653, 396, 2, "TAP BOARD TURNS");

    /* Ready / paused / game-over card over the board. */
    const char *card = nullptr;
    if (!s_tet_started) card = "READY";
    else if (s_tet.over) card = "GAME OVER";
    else if (s_tet_paused) card = "PAUSED";
    if (card) {
        int cu = bu + 15, cv = bv + 150, cw = bw - 30, ch = 110;
        t.fill(tet_rect(cu, cv, cw, ch), Paint::solid(Color::White), 12);
        t.stroke(tet_rect(cu, cv, cw, ch), Paint::solid(Color::Black), 3, 12);
        tet_text_centered(screen, bu + bw / 2, cv + 18, 4, card);
        if (s_tet.over) {
            snprintf(num, sizeof(num), "SCORE %d", s_tet.score);
            tet_text_centered(screen, bu + bw / 2, cv + 52, 3, num);
            tet_text_centered(screen, bu + bw / 2, cv + 80, 2,
                              s_tet_new_best ? "NEW BEST!" : "TAP NEW");
        } else {
            tet_text_centered(screen, bu + bw / 2, cv + 58, 2,
                              s_tet_started ? "TAP RESUME" : "TAP START");
        }
    }
}

/* ─── Words, the toddler game ────────────────────────────────────────────
 * Harry: "Make a toddler word learning game, With dash himself."
 * Portrait, huge everything, one idea per screen. Learn cards: dash
 * big with a speech bubble, a big drawn picture, the word huge under
 * it (the Tetris 3x5 glyphs scaled up — FONT_M28 is the biggest real
 * font and still small for a toddler). Tap dash, picture or word and
 * dash celebrates, then the next card. Every third card is a quiz:
 * "Which is CAT?" over three big picture choices. Wrong taps wiggle
 * and mark that picture tried — no fail state, stars only go up.
 * Pictures are vector shapes (fill/stroke rects, discs, stepped
 * triangles and lines): no assets, high contrast, partial-refresh
 * friendly. The Picco has no speaker, so it is visual only; the
 * bubble text is for the parent to read aloud.
 * Controls reuse the ROW_BASE actions (no new handlers):
 *   0 tap anywhere (learn)   1..3 quiz choices   9 parent next-card
 * Exit is the normal Back/Home header (drawn here without the
 * assistant pet hit, so a stray tap on dash can't leave the game);
 * side buttons and swipes stay in the game (handle_key bypass). */

/* Portrait big text from the Tetris glyph table. */
static int words_text_w(const char *str, int scale)
{
    int n = (int)strlen(str);
    return n ? n * 4 * scale - scale : 0;
}

static void words_big_text(Screen &screen, int cx, int y, int scale,
                           const char *str, Color c = Color::Black)
{
    auto &t = screen.frame().target();
    int x = cx - words_text_w(str, scale) / 2;
    for (const char *p = str; *p; p++, x += 4 * scale) {
        const uint8_t *g = tet_glyph(*p);
        for (int r = 0; r < 5; r++)
            for (int col = 0; col < 3; col++)
                if (g[r] & (4 >> col))
                    t.fill(Rect{(int16_t)(x + col * scale),
                                (int16_t)(y + r * scale),
                                (int16_t)scale, (int16_t)scale},
                           Paint::solid(c));
    }
}

/* Scale so the word fits the panel with margins, as huge as possible. */
static int words_word_scale(const char *str)
{
    int n = (int)strlen(str);
    int scale = (g_w - 32) / (4 * n - 1);
    if (scale > 16) scale = 16;
    if (scale < 8) scale = 8;
    return scale;
}

/* A little star (the collected kind), centred at (cx, cy), radius r. */
static void words_star(Screen &screen, int cx, int cy, int r, bool filled)
{
    auto &t = screen.frame().target();
    /* Stepped star, same silhouette as dash's happy form. */
    static const int8_t ROWS[5][2] = {{-1, 2}, {-4, 8}, {-3, 6}, {-4, 3}, {1, 3}};
    int u = r / 4 > 0 ? r / 4 : 1;
    for (int i = 0; i < 5; i++) {
        Rect row{(int16_t)(cx + ROWS[i][0] * u), (int16_t)(cy - 2 * u + i * u),
                 (int16_t)(ROWS[i][1] * u), (int16_t)u};
        if (filled) t.fill(row, Paint::solid(Color::Black));
        else t.stroke(row, Paint::solid(Color::DarkGray), 1);
    }
}

/* Picture drawing on a 100x100 canvas mapped into (x, y, s). All
 * shapes are bold silhouettes with white/gray details. */
struct WordPic {
    Screen &screen;
    int x, y, s;
    int px(int v) const { return x + v * s / 100; }
    int py(int v) const { return y + v * s / 100; }
    int pu(int v) const { int r = v * s / 100; return r > 0 ? r : 1; }
    void box(int bx, int by, int w, int h, Color c, int r = 0)
    {
        screen.frame().target().fill(
            Rect{(int16_t)px(bx), (int16_t)py(by), (int16_t)pu(w),
                 (int16_t)pu(h)},
            Paint::solid(c), (uint8_t)pu(r));
    }
    void ring(int bx, int by, int w, int h, Color c, int thick = 4, int r = 0)
    {
        screen.frame().target().stroke(
            Rect{(int16_t)px(bx), (int16_t)py(by), (int16_t)pu(w),
                 (int16_t)pu(h)},
            Paint::solid(c), pu(thick), (uint8_t)pu(r));
    }
    void disc(int cx, int cy, int r, Color c) { box(cx - r, cy - r, 2 * r, 2 * r, c, r); }
    void oval(int cx, int cy, int rx, int ry, Color c)
    {
        box(cx - rx, cy - ry, 2 * rx, 2 * ry, c, rx < ry ? rx : ry);
    }
    void line(int x1, int y1, int x2, int y2, Color c, int thick = 4)
    {
        int steps = abs(x2 - x1) > abs(y2 - y1) ? abs(x2 - x1) : abs(y2 - y1);
        if (steps < 1) steps = 1;
        for (int i = 0; i <= steps; i += 2)
            disc(x1 + (x2 - x1) * i / steps, y1 + (y2 - y1) * i / steps,
                 thick / 2 > 0 ? thick / 2 : 1, c);
    }
    /* Triangle: apex (cx, top), base width w, height h, pointing down;
     * up=true flips it (apex at bottom). Stepped rows. */
    void tri(int cx, int top, int w, int h, Color c, bool up = false)
    {
        for (int i = 0; i < h; i += 3) {
            int rw = w * (i + 3) / h;
            int ry = up ? top + h - i - 3 : top + i;
            box(cx - rw / 2, ry, rw, 3, c);
        }
    }
    void eyes(int cx, int cy, int gap, Color c = Color::White)
    {
        disc(cx - gap, cy, 4, c);
        disc(cx + gap, cy, 4, c);
    }
};

static void draw_word_pic(Screen &screen, int pic, int x, int y, int s)
{
    WordPic p{screen, x, y, s};
    const Color B = Color::Black, W = Color::White;
    const Color DG = Color::DarkGray, LG = Color::LightGray;
    switch (pic) {
    case PICCO_WORD_PIC_CAT:
        p.tri(28, 8, 26, 30, B, true); p.tri(72, 8, 26, 30, B, true);
        p.disc(50, 55, 36, B);
        p.eyes(50, 48, 14);
        p.tri(50, 58, 10, 8, W);
        p.line(8, 62, 30, 58, B, 3); p.line(8, 72, 30, 68, B, 3);
        p.line(92, 62, 70, 58, B, 3); p.line(92, 72, 70, 68, B, 3);
        break;
    case PICCO_WORD_PIC_DOG:
        p.oval(16, 45, 13, 30, B); p.oval(84, 45, 13, 30, B);   /* floppy ears */
        p.disc(50, 48, 34, DG);
        p.oval(50, 66, 20, 15, W);
        p.disc(50, 58, 7, B);
        p.line(50, 65, 50, 74, B, 3);
        p.eyes(50, 42, 14);
        break;
    case PICCO_WORD_PIC_FISH:
        p.tri(22, 28, 36, 44, DG);              /* tail */
        p.oval(58, 50, 38, 27, B);
        p.disc(78, 43, 6, W); p.disc(79, 43, 3, B);
        p.tri(52, 48, 20, 18, W);               /* fin */
        p.line(66, 30, 62, 70, W, 3);           /* gill */
        break;
    case PICCO_WORD_PIC_BIRD:
        p.tri(18, 52, 30, 22, DG);              /* tail */
        p.disc(52, 52, 34, B);
        p.oval(58, 64, 20, 17, W);              /* belly */
        p.tri(92, 38, 22, 16, DG);              /* beak */
        p.disc(66, 40, 6, W); p.disc(67, 40, 3, B);
        p.oval(42, 56, 15, 10, DG);             /* wing */
        p.line(46, 86, 46, 96, B, 3); p.line(60, 86, 60, 96, B, 3);
        break;
    case PICCO_WORD_PIC_PIG:
        p.tri(26, 12, 24, 24, LG, true); p.tri(74, 12, 24, 24, LG, true);
        p.disc(50, 54, 37, LG);
        p.ring(14, 18, 72, 72, B, 3, 36);
        p.oval(50, 64, 17, 13, W);
        p.ring(33, 51, 34, 26, B, 3, 13);
        p.disc(44, 64, 3, B); p.disc(56, 64, 3, B);
        p.eyes(50, 42, 15, B);
        break;
    case PICCO_WORD_PIC_COW:
        p.line(24, 22, 14, 8, DG, 6); p.line(76, 22, 86, 8, DG, 6);  /* horns */
        p.oval(14, 42, 12, 8, B); p.oval(86, 42, 12, 8, B);          /* ears */
        p.disc(50, 52, 36, W);
        p.ring(14, 16, 72, 72, B, 4, 36);
        p.disc(30, 38, 10, B); p.disc(72, 30, 8, B);                  /* spots */
        p.oval(50, 72, 24, 15, LG);
        p.disc(41, 72, 4, B); p.disc(59, 72, 4, B);
        p.eyes(50, 48, 15, B);
        break;
    case PICCO_WORD_PIC_FROG:
        p.oval(50, 60, 42, 30, B);
        p.disc(28, 32, 13, B); p.disc(72, 32, 13, B);   /* eye bumps */
        p.disc(28, 32, 8, W); p.disc(72, 32, 8, W);
        p.disc(28, 33, 4, B); p.disc(72, 33, 4, B);
        p.line(28, 66, 42, 76, W, 4); p.line(42, 76, 58, 76, W, 4);
        p.line(58, 76, 72, 66, W, 4);                   /* big smile */
        p.disc(20, 62, 5, DG); p.disc(80, 62, 5, DG);
        break;
    case PICCO_WORD_PIC_BEAR:
        p.disc(24, 24, 15, B); p.disc(76, 24, 15, B);
        p.disc(24, 24, 7, W); p.disc(76, 24, 7, W);
        p.disc(50, 56, 36, B);
        p.oval(50, 70, 19, 14, W);
        p.disc(50, 62, 7, B);
        p.eyes(50, 48, 14);
        break;
    case PICCO_WORD_PIC_LION:
        p.disc(50, 50, 46, DG);                 /* mane */
        for (int i = 0; i < 8; i++) {           /* mane spikes */
            static const int8_t SP[8][2] = {{50,4},{82,18},{96,50},{82,82},
                                            {50,96},{18,82},{4,50},{18,18}};
            p.disc(SP[i][0], SP[i][1], 9, DG);
        }
        p.disc(50, 52, 30, LG);
        p.eyes(50, 46, 12, B);
        p.tri(50, 56, 12, 9, B);
        p.line(50, 65, 50, 72, B, 3);
        p.line(38, 72, 50, 68, B, 3); p.line(62, 72, 50, 68, B, 3);
        break;
    case PICCO_WORD_PIC_DUCK:
        p.oval(46, 66, 40, 26, B);              /* body */
        p.disc(72, 36, 22, B);                  /* head */
        p.oval(94, 44, 12, 7, DG);              /* beak */
        p.disc(76, 32, 5, W); p.disc(77, 32, 2, B);
        p.oval(40, 66, 20, 12, DG);             /* wing */
        p.tri(10, 48, 24, 18, B, true);         /* tail up */
        break;
    case PICCO_WORD_PIC_APPLE:
        p.disc(36, 60, 28, B); p.disc(64, 60, 28, B);
        p.box(22, 42, 56, 44, B, 20);
        p.line(50, 38, 54, 20, B, 5);           /* stem */
        p.oval(68, 22, 14, 7, DG);              /* leaf */
        p.oval(36, 54, 7, 12, W);               /* shine */
        break;
    case PICCO_WORD_PIC_BANANA:
        for (int i = 0; i <= 10; i++) {         /* crescent of discs */
            int t = i * 10;
            int cx = 16 + t * 68 / 100;
            int cy = 30 + (t < 50 ? t * 44 / 50 : 44 - (t - 50) * 30 / 50);
            p.disc(cx, cy, 13, i % 2 ? DG : B);
        }
        p.box(80, 8, 8, 14, B, 3);              /* stem */
        break;
    case PICCO_WORD_PIC_EGG:                    /* a fried egg */
        p.oval(50, 54, 42, 34, W);
        p.ring(8, 20, 84, 68, B, 4, 34);
        p.disc(38, 40, 12, W); p.disc(66, 70, 12, W);
        p.disc(50, 54, 17, DG);                 /* yolk */
        p.disc(44, 48, 5, W);
        break;
    case PICCO_WORD_PIC_CAKE:
        p.box(46, 6, 8, 20, W); p.ring(46, 6, 8, 20, B, 2);
        p.disc(50, 4, 5, DG);                   /* flame */
        p.box(24, 30, 52, 22, DG, 4);
        p.box(14, 52, 72, 34, B, 4);
        for (int i = 0; i < 5; i++) p.disc(22 + i * 14, 54, 6, W);  /* icing */
        p.box(8, 88, 84, 6, B, 3);              /* plate */
        break;
    case PICCO_WORD_PIC_MILK:
        p.tri(50, 8, 44, 24, DG);               /* folded top */
        p.box(28, 30, 44, 62, W);
        p.ring(28, 30, 44, 62, B, 4);
        p.box(28, 52, 44, 16, B);               /* label stripe */
        p.disc(50, 60, 6, W);                   /* a drop on the label */
        p.tri(50, 50, 10, 10, W, true);
        break;
    case PICCO_WORD_PIC_BREAD:
        p.box(14, 34, 72, 52, B, 24);
        p.line(32, 46, 42, 58, W, 5);
        p.line(48, 44, 58, 56, W, 5);
        p.line(64, 46, 72, 56, W, 5);
        break;
    case PICCO_WORD_PIC_PEAR:
        p.disc(50, 34, 20, B);
        p.disc(50, 66, 32, B);
        p.line(50, 18, 54, 6, B, 5);
        p.oval(68, 12, 13, 6, DG);
        p.oval(38, 60, 6, 11, W);
        break;
    case PICCO_WORD_PIC_GRAPE:
        p.line(50, 20, 54, 8, B, 5);
        p.oval(68, 14, 14, 7, DG);
        p.disc(34, 34, 13, B); p.disc(56, 32, 13, DG); p.disc(74, 40, 12, B);
        p.disc(28, 56, 13, DG); p.disc(50, 54, 14, B); p.disc(70, 60, 12, DG);
        p.disc(40, 76, 12, B); p.disc(60, 78, 12, DG);
        p.disc(50, 94, 11, B);
        break;
    case PICCO_WORD_PIC_SUN:
        for (int i = 0; i < 8; i++) {
            static const int8_t RAY[8][4] = {
                {50,2,50,16},{84,16,74,26},{98,50,84,50},{84,84,74,74},
                {50,98,50,84},{16,84,26,74},{2,50,16,50},{16,16,26,26}};
            p.line(RAY[i][0], RAY[i][1], RAY[i][2], RAY[i][3], B, 7);
        }
        p.disc(50, 50, 30, B);
        p.eyes(50, 46, 11);
        p.line(40, 60, 50, 66, W, 4); p.line(50, 66, 60, 60, W, 4);
        break;
    case PICCO_WORD_PIC_MOON:
        p.disc(44, 50, 40, B);
        p.disc(66, 40, 34, W);                  /* bite out of it */
        p.disc(82, 76, 5, B); p.disc(70, 88, 4, B);
        p.line(82, 66, 82, 86, B, 4); p.line(72, 76, 92, 76, B, 4);
        break;
    case PICCO_WORD_PIC_STAR:
        p.tri(50, 4, 30, 34, B, true);          /* top point */
        p.box(8, 34, 84, 20, B, 6);             /* arms */
        p.tri(30, 54, 32, 42, B);               /* legs */
        p.tri(70, 54, 32, 42, B);
        p.eyes(50, 42, 10);
        p.line(43, 52, 50, 56, W, 3); p.line(50, 56, 57, 52, W, 3);
        break;
    case PICCO_WORD_PIC_TREE:
        p.box(43, 62, 14, 32, B, 4);            /* trunk */
        p.disc(50, 34, 30, B);
        p.disc(26, 50, 20, B); p.disc(74, 50, 20, B);
        p.disc(38, 30, 5, W); p.disc(62, 42, 5, W); p.disc(50, 54, 5, W);
        break;
    case PICCO_WORD_PIC_FLOWER:
        p.line(50, 58, 50, 96, B, 6);           /* stem */
        p.oval(34, 80, 14, 7, DG);              /* leaf */
        for (int i = 0; i < 6; i++) {
            static const int8_t PET[6][2] = {{50,14},{76,28},{76,54},
                                             {50,68},{24,54},{24,28}};
            p.disc(PET[i][0], PET[i][1], 15, DG);
        }
        p.disc(50, 41, 15, B);
        p.eyes(50, 39, 6);
        break;
    case PICCO_WORD_PIC_RAIN:
        p.disc(34, 40, 20, B); p.disc(58, 30, 24, B); p.disc(76, 44, 17, B);
        p.box(16, 40, 74, 22, B, 10);
        for (int i = 0; i < 4; i++)
            p.line(26 + i * 18, 72, 18 + i * 18, 92, DG, 6);
        break;
    case PICCO_WORD_PIC_SNOW:
        p.line(50, 6, 50, 94, B, 7);
        p.line(12, 28, 88, 72, B, 7);
        p.line(88, 28, 12, 72, B, 7);
        p.line(50, 6, 36, 20, B, 5); p.line(50, 6, 64, 20, B, 5);
        p.line(50, 94, 36, 80, B, 5); p.line(50, 94, 64, 80, B, 5);
        p.disc(50, 50, 8, W);
        break;
    case PICCO_WORD_PIC_LEAF:
        for (int i = 0; i <= 8; i++) {          /* diagonal leaf body */
            int cx = 24 + i * 7, cy = 76 - i * 7;
            int r = 10 + (i < 4 ? i * 5 : (8 - i) * 5);
            p.disc(cx, cy, r, B);
        }
        p.line(18, 86, 84, 16, W, 4);           /* vein */
        p.line(18, 86, 8, 96, B, 5);            /* stem */
        break;
    case PICCO_WORD_PIC_BALL:
        p.disc(50, 50, 42, W);
        p.ring(8, 8, 84, 84, B, 5, 42);
        p.box(42, 10, 16, 80, B);               /* stripe */
        p.line(14, 30, 86, 30, DG, 5);
        p.line(14, 70, 86, 70, DG, 5);
        break;
    case PICCO_WORD_PIC_BOOK:
        p.box(6, 22, 88, 62, B, 6);             /* cover */
        p.box(12, 28, 34, 50, W);
        p.box(54, 28, 34, 50, W);
        for (int i = 0; i < 3; i++) {
            p.box(17, 38 + i * 13, 24, 4, DG);
            p.box(59, 38 + i * 13, 24, 4, DG);
        }
        break;
    case PICCO_WORD_PIC_CAR:
        p.box(28, 26, 44, 28, B, 10);           /* cabin */
        p.box(34, 32, 14, 16, W); p.box(52, 32, 14, 16, W);
        p.box(8, 50, 84, 26, B, 10);            /* body */
        p.disc(88, 62, 5, W);                   /* headlight */
        p.disc(28, 78, 13, B); p.disc(72, 78, 13, B);
        p.disc(28, 78, 6, W); p.disc(72, 78, 6, W);
        break;
    case PICCO_WORD_PIC_BOAT:
        p.line(50, 8, 50, 66, B, 5);            /* mast */
        p.tri(66, 14, 34, 48, DG);              /* big sail */
        p.tri(36, 24, 26, 38, B);               /* small sail */
        for (int i = 0; i < 4; i++)             /* hull, stepped */
            p.box(12 + i * 6, 66 + i * 6, 76 - i * 12, 7, B);
        p.line(8, 96, 30, 90, DG, 5); p.line(38, 96, 60, 90, DG, 5);
        p.line(68, 96, 90, 90, DG, 5);          /* waves */
        break;
    case PICCO_WORD_PIC_KEY:
        p.ring(12, 26, 44, 44, B, 11, 22);      /* bow */
        p.box(52, 43, 42, 11, B, 5);            /* shaft */
        p.box(72, 54, 10, 16, B);
        p.box(86, 54, 10, 22, B);               /* teeth */
        break;
    case PICCO_WORD_PIC_HAT:
        p.box(28, 22, 44, 40, B, 14);           /* crown */
        p.box(28, 48, 44, 12, DG);              /* band */
        p.oval(50, 68, 46, 12, B);              /* brim */
        break;
    case PICCO_WORD_PIC_SHOE:
        p.box(12, 34, 30, 38, B, 8);            /* heel/ankle */
        for (int i = 0; i < 5; i++)             /* sloping top to the toe */
            p.box(36 + i * 10, 44 + i * 5, 16, 28 - i * 5, B);
        p.oval(82, 66, 13, 10, B);              /* toe */
        p.box(8, 74, 86, 10, DG, 5);            /* sole */
        p.line(38, 50, 50, 58, W, 4); p.line(46, 58, 58, 64, W, 4);
        break;
    case PICCO_WORD_PIC_CLOCK:
        p.disc(24, 16, 11, DG); p.disc(76, 16, 11, DG);   /* bells */
        p.disc(50, 52, 38, B);
        p.disc(50, 52, 31, W);
        p.line(50, 52, 50, 32, B, 6);           /* hands */
        p.line(50, 52, 66, 60, B, 6);
        p.disc(50, 52, 5, B);
        p.line(30, 86, 22, 97, B, 6); p.line(70, 86, 78, 97, B, 6);
        break;
    default:
        p.disc(50, 50, 36, B);
        p.eyes(50, 46, 12);
        break;
    }
}

static void words_save_stars(void)
{
    if (!s_words_started || s_words_no_save) return;
    if (s_words.stars == s_words_saved_stars) return;  /* dirty only */
    nvs_handle_t h;
    bool ok = nvs_open("picco_cfg", NVS_READWRITE, &h) == ESP_OK;
    if (ok) {
        ok = nvs_set_i32(h, "words_stars", s_words.stars) == ESP_OK &&
             nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    if (!ok) ESP_LOGW("picco.hub", "words stars save failed");
    else s_words_saved_stars = s_words.stars;
}

static void open_words(void)
{
    /* Load once, retrying on re-entry after a hiccup: NOT_FOUND
     * is fresh (saveable), any other error blocks saving so the
     * session's stars can't overwrite the stored total. Stars
     * earned during the hiccup are added to the stored total
     * when the retry lands. */
    if (!s_words_started || s_words_no_save) {
        int stars = 0;
        bool ok = true;
        nvs_handle_t h;
        esp_err_t err = nvs_open("picco_cfg", NVS_READONLY, &h);
        if (err == ESP_OK) {
            int32_t v = 0;
            err = nvs_get_i32(h, "words_stars", &v);
            if (err == ESP_OK && v > 0) stars = (int)v;
            else if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
                ok = false;
            nvs_close(h);
        } else if (err != ESP_ERR_NVS_NOT_FOUND) {
            ok = false;
        }
        if (!s_words_started) {
            uint32_t seed = (uint32_t)esp_timer_get_time() ^
                            ((uint32_t)time(nullptr) << 16) ^ 0xC47u;
            picco_words_init(&s_words, seed, ok ? stars : 0);
            s_words_started = true;
            if (ok) s_words_saved_stars = s_words.stars;
        } else if (ok) {
            int total = s_words.stars + stars;
            s_words.stars = total > 1000000 ? 1000000 : total;
            s_words_saved_stars = stars > 1000000 ? 1000000 : stars;
        }
        if (ok) {
            s_words_no_save = false;
            words_save_stars();   /* persist merged session stars */
        } else if (!s_words_no_save) {
            s_words_no_save = true;
            ESP_LOGW("picco.hub", "words stars load error: not "
                     "saving over the stored stars");
        }
    }
    /* Left mid-celebrate: the done card would strand (taps ignored,
     * tick only runs on-page). Deal the next card on re-entry. */
    if (s_words.done) picco_words_next(&s_words);
    s_words_anim = 0;
    s_words_blink_next_us = esp_timer_get_time() + 2800000;
    enter_page(HUB_WORDS);
}

static void words_start_anim(int anim, int pos)
{
    s_words_anim = anim;
    s_words_anim_frame = 0;
    s_words_wiggle_pos = pos;
    s_words_anim_next_us = esp_timer_get_time() + 380000;
    pet_frame_advance();
    request_draw();
}

static void words_action(int row)
{
    if (s_page != HUB_WORDS || !s_words_started) return;
    if (row == 9) {                  /* parent next-card (side keys):
                                      * works mid-celebrate too */
        s_words_anim = 0;
        picco_words_next(&s_words);
        request_draw();
        return;
    }
    if (s_words_anim == 1) return;   /* celebrating: other taps wait */
    if (s_words.mode == PICCO_WORDS_LEARN) {
        if (picco_words_tap_learn(&s_words)) {
            if (s_words.stars % 10 == 0) words_save_stars();
            words_start_anim(1, -1);
        }
        return;
    }
    if (row >= 1 && row <= 3) {
        int r = picco_words_tap_choice(&s_words, row - 1);
        if (r == PICCO_WORDS_CORRECT) {
            if (s_words.stars % 10 == 0) words_save_stars();
            words_start_anim(1, row - 1);
        } else if (r == PICCO_WORDS_WRONG) {
            words_start_anim(2, row - 1);
        }
    }
}

/* Celebrate/wiggle frames and dash's idle blink, from the hub tick.
 * One frame per tick at most; a late tick just re-arms from now. */
static bool words_tick(void)
{
    if (!s_words_started) return false;
    int64_t now = esp_timer_get_time();
    if (s_words_anim) {
        if (now < s_words_anim_next_us) return false;
        s_words_anim_next_us = now + 380000;
        s_words_anim_frame++;
        pet_frame_advance();
        int frames = s_words_anim == 1 ? 4 : 3;
        if (s_words_anim_frame >= frames) {
            bool celebrate = s_words_anim == 1;
            s_words_anim = 0;
            s_words_wiggle_pos = -1;
            if (celebrate) picco_words_next(&s_words);
        }
        return true;
    }
    if (now > s_words_blink_next_us) {
        s_words_blink_next_us = now + 2800000;
        pet_frame_advance();
        return true;
    }
    return false;
}

static void render_words(Screen &screen)
{
    auto &t = screen.frame().target();
    t.fill(Rect{0, 0, (int16_t)g_w, (int16_t)g_h}, Paint::solid(Color::White));
    const bool quiz = s_words.mode == PICCO_WORDS_QUIZ;
    const bool celebrate = s_words_anim == 1;
    const char *word = picco_words_text(s_words.word);

    /* Header: Back / Words / Home, no assistant pet hit — a stray
     * toddler tap on dash must not leave the game. */
    t.fill(Rect{0, 55, (int16_t)g_w, 2}, Paint::solid(Color::Black));
    draw_back_home(screen);
    draw_text_centered(g_w / 2, 16, FONT_M20, "Words");

    /* Stars collected (only ever goes up) + the category. */
    words_star(screen, 34, 84, 16, true);
    char num[24];
    snprintf(num, sizeof(num), "%d%s", s_words.stars > 999 ? 999 : s_words.stars,
             s_words.stars > 999 ? "+" : "");
    draw_text(58, 70, FONT_M28, num);
    int dots = s_words.stars > 0 && s_words.stars % 10 == 0
                   ? 10 : s_words.stars % 10;
    if (dots < 0) dots = 0;
    for (int i = 0; i < 10; i++)
        words_star(screen, 140 + i * 22, 84, 10, i < dots);
    const char *cat =
        picco_words_category_name(picco_words_category(s_words.word));
    draw_text(g_w - 16 - text_width(FONT_M16, cat), 74, FONT_M16, cat,
              Color::DarkGray);

    /* Dash, big, with a speech bubble for the parent to read aloud. */
    int bounce = celebrate ? (s_words_anim_frame % 2 ? -10 : 0) : 0;
    int wiggle = (s_words_anim == 2)
                     ? (s_words_anim_frame % 2 ? 8 : -8) : 0;
    draw_dash_cute(screen, 30 + wiggle, 118 + bounce, 11,
             celebrate ? PET_HAPPY
                       : (s_pet_frame % 3 == 2 ? PET_BLINK : PET_IDLE));
    Rect bubble{168, 112, (int16_t)(g_w - 168 - 16), 104};
    t.stroke(bubble, Paint::solid(Color::Black), 3, 20);
    t.fill(Rect{156, 150, 16, 10}, Paint::solid(Color::Black));  /* tail */
    static const char *const LEARN_SAY[3] = {
        "What is this?", "Tap the picture!", "Say it with me!"};
    static const char *const YAY[4] = {"YAY!", "GREAT!", "WOW!", "HOORAY!"};
    static const char *const TRY[3] = {
        "Try again!", "Almost!", "You can do it!"};
    char say[64];
    if (celebrate)
        snprintf(say, sizeof(say), "%s %s!",
                 YAY[(s_words.stars & 3)], word);
    else if (s_words_anim == 2 || (quiz && picco_words_tried_count(&s_words)))
        strlcpy(say, TRY[picco_words_tried_count(&s_words) % 3],
                sizeof(say));
    else if (quiz)
        strlcpy(say, "Which is...", sizeof(say));
    else
        strlcpy(say, LEARN_SAY[((s_words.round % 3) + 3) % 3], sizeof(say));
    draw_wrapped(bubble.x + 16, bubble.y + 18, bubble.width - 32,
                 FONT_M28, say, 2, 6, true);

    if (!quiz) {
        /* The picture card, then the word huge under it. The whole
         * area below the header is one big tap target. */
        screen.frame().hit(Rect{0, 60, (int16_t)g_w, (int16_t)(g_h - 60)},
                           (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 0));
        Rect card{40, 240, (int16_t)(g_w - 80), 320};
        t.stroke(card, Paint::solid(Color::Black), 4, 24);
        draw_word_pic(screen, s_words.word, g_w / 2 - 130, 270 + bounce,
                      260);
        if (celebrate) {
            for (int i = 0; i < 6; i++) {
                static const int16_t BURST[6][2] = {
                    {64, 268}, {416, 268}, {52, 400},
                    {428, 400}, {80, 532}, {400, 532}};
                if ((i + s_words_anim_frame) % 2 == 0)
                    words_star(screen, BURST[i][0], BURST[i][1], 18, true);
            }
        }
        int scale = words_word_scale(word);
        words_big_text(screen, g_w / 2, 592, scale, word);
        draw_text_centered(g_w / 2, g_h - 44, FONT_M16,
                           celebrate ? "You got a star!"
                                     : "Tap dash, the picture or the word",
                           Color::DarkGray);
        return;
    }

    /* Quiz: the word huge, then three big picture choices. */
    int scale = words_word_scale(word);
    words_big_text(screen, g_w / 2, 232, scale, word);
    const int cw = 140, ch = 300, cy = 348, gap = 16;
    const int cx0 = (g_w - (3 * cw + 2 * gap)) / 2;
    const bool hint = picco_words_tried_count(&s_words) >= 2;
    for (int i = 0; i < 3; i++) {
        int cx = cx0 + i * (cw + gap);
        int dx = (s_words_anim == 2 && s_words_wiggle_pos == i)
                     ? (s_words_anim_frame % 2 ? 7 : -7) : 0;
        int dy = (celebrate && i == s_words.answer_pos)
                     ? (s_words_anim_frame % 2 ? -8 : 0) : 0;
        Rect card{(int16_t)(cx + dx), (int16_t)(cy + dy), (int16_t)cw,
                  (int16_t)ch};
        bool tried = (s_words.tried_mask & (1 << i)) != 0;
        bool answer = i == s_words.answer_pos;
        if (celebrate && answer)
            t.fill(card, Paint::solid(Color::LightGray), 20);
        t.stroke(card,
                 Paint::solid(tried ? Color::LightGray : Color::Black),
                 (hint && answer && !celebrate) ? 6 : 4, 20);
        draw_word_pic(screen, s_words.choices[i], cx + dx + 15,
                      cy + dy + 28, cw - 30);
        const char *label = picco_words_text(s_words.choices[i]);
        draw_text_centered(cx + dx + cw / 2, cy + dy + ch - 52, FONT_M20,
                           label, tried ? Color::LightGray : Color::Black);
        if (tried) {   /* a gentle X: tried, not wrong-and-punished */
            WordPic xp{screen, cx + dx, cy + dy, cw};
            xp.line(24, 24, 76, 76, Color::DarkGray, 7);
            xp.line(76, 24, 24, 76, Color::DarkGray, 7);
        }
        if (celebrate && answer)
            words_star(screen, cx + dx + cw / 2, cy + dy + 24, 20, true);
        /* Touch target bigger than the card, to the screen bottom. */
        screen.frame().hit(
            Rect{(int16_t)(cx - 6), (int16_t)(cy - 10), (int16_t)(cw + 12),
                 (int16_t)(g_h - cy + 10)},
            (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1 + i));
    }
    draw_text_centered(g_w / 2, g_h - 44, FONT_M16,
                       celebrate ? "You got a star!" : "Tap the right picture",
                       Color::DarkGray);
}

/* ─── Cantonese lessons with dash ────────────────────────────────────────
 * Harry: "Duolingo style dash... to learn a language, Cantonese
 * please." Logic in picco_cantonese.c (50 items, learn -> quiz with
 * missed items requeued, XP + daily goal + streak); this page owns
 * the views, the celebrate clock and NVS. Characters render through
 * the CJK fallback (CONFIG_MUSE_CJK_FONT, Unifont 16 px) chained
 * into every Montserrat slot, so they draw at 16 px whatever slot
 * asks — small next to FONT_M28 Jyutping, but real glyphs, no tofu.
 * Controls reuse the ROW_BASE actions (no new handlers):
 *   0 primary (Start / Next / Continue / Another lesson)
 *   1..4 quiz choices   5 secondary (Tone guide / Done for now)
 * Exit is the normal Back/Home header (drawn here without the
 * assistant pet hit, like Words); side buttons and swipes press
 * the primary button and stay in the lesson. */

static int s_can_xp_awarded = 0;   /* session XP already in progress */
static bool s_can_counted = false; /* lesson completion recorded */

static void cantonese_save(void)
{
    if (!s_can_started || s_can_no_save || !s_can_dirty) return;
    nvs_handle_t h;
    bool ok = nvs_open("picco_cfg", NVS_READWRITE, &h) == ESP_OK;
    if (ok) {
        ok = nvs_set_i32(h, "can_xp", s_can_prog.xp_total) == ESP_OK &&
             nvs_set_i32(h, "can_xpd", s_can_prog.xp_today) == ESP_OK &&
             nvs_set_u32(h, "can_xpday", s_can_prog.xp_day) == ESP_OK &&
             nvs_set_i32(h, "can_streak", s_can_prog.streak) == ESP_OK &&
             nvs_set_u32(h, "can_last", s_can_prog.last_day) == ESP_OK &&
             nvs_set_i32(h, "can_lessons",
                         s_can_prog.lessons_done) == ESP_OK &&
             nvs_set_i32(h, "can_next", s_can_prog.next_start) == ESP_OK &&
             nvs_set_i32(h, "can_lstart", s_can_resume_start) == ESP_OK &&
             nvs_set_i32(h, "can_lxp", s_can_resume_xp) == ESP_OK &&
             nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    if (!ok) ESP_LOGW("picco.hub", "cantonese progress save failed");
    else s_can_dirty = false;
}

static void cantonese_load(void)
{
    /* Load into a temp first: NOT_FOUND is fresh progress
     * (saveable), any other error blocks saving so a zeroed RAM
     * stand-in can't overwrite stored XP/streak/lessons, and the
     * next open retries. XP/lessons earned during the hiccup
     * (RAM started from zero) merge into the stored progress
     * when the retry lands. */
    picco_cantonese_progress_t prog;
    memset(&prog, 0, sizeof(prog));
    int resume_start = -1, resume_xp = 0;
    bool ok = true;
    nvs_handle_t h;
    esp_err_t err = nvs_open("picco_cfg", NVS_READONLY, &h);
    if (err == ESP_OK) {
        int32_t v = 0;
        uint32_t u = 0;
        err = nvs_get_i32(h, "can_xp", &v);
        if (err == ESP_OK && v > 0)
            prog.xp_total = v > 100000000 ? 100000000 : (int)v;
        else if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
            ok = false;
        err = nvs_get_i32(h, "can_xpd", &v);
        if (err == ESP_OK && v > 0)
            prog.xp_today = v > 10000000 ? 10000000 : (int)v;
        else if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
            ok = false;
        err = nvs_get_u32(h, "can_xpday", &u);
        if (err == ESP_OK) prog.xp_day = u;
        else if (err != ESP_ERR_NVS_NOT_FOUND) ok = false;
        err = nvs_get_i32(h, "can_streak", &v);
        if (err == ESP_OK && v > 0)
            prog.streak = v > 36500 ? 36500 : (int)v;
        else if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
            ok = false;
        err = nvs_get_u32(h, "can_last", &u);
        if (err == ESP_OK) prog.last_day = u;
        else if (err != ESP_ERR_NVS_NOT_FOUND) ok = false;
        err = nvs_get_i32(h, "can_lessons", &v);
        if (err == ESP_OK && v > 0)
            prog.lessons_done = v > 1000000 ? 1000000 : (int)v;
        else if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
            ok = false;
        err = nvs_get_i32(h, "can_next", &v);
        if (err == ESP_OK && v > 0 && v < picco_cantonese_count())
            prog.next_start = (int)v;
        else if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
            ok = false;
        err = nvs_get_i32(h, "can_lstart", &v);
        if (err == ESP_OK && v >= 0 && v < picco_cantonese_count())
            resume_start = (int)v;
        else if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
            ok = false;
        err = nvs_get_i32(h, "can_lxp", &v);
        if (err == ESP_OK && v > 0)
            resume_xp = v > 100000 ? 100000 : (int)v;
        else if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND)
            ok = false;
        nvs_close(h);
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ok = false;
    }
    if (ok) {
        if (s_can_started &&
            (s_can_prog.xp_total > 0 || s_can_prog.lessons_done > 0 ||
             s_can_in_lesson)) {
            /* Session progress on top of the stored progress. */
            int64_t total = (int64_t)prog.xp_total +
                            s_can_prog.xp_total;
            prog.xp_total = total > 100000000 ? 100000000
                                              : (int)total;
            if (s_can_prog.xp_day > prog.xp_day) {
                prog.xp_day = s_can_prog.xp_day;
                prog.xp_today = s_can_prog.xp_today;
            } else if (s_can_prog.xp_day == prog.xp_day &&
                       s_can_prog.xp_day != 0) {
                int64_t today = (int64_t)prog.xp_today +
                                s_can_prog.xp_today;
                prog.xp_today = today > 10000000 ? 10000000
                                                 : (int)today;
            }
            int lessons = prog.lessons_done +
                          s_can_prog.lessons_done;
            prog.lessons_done = lessons > 1000000 ? 1000000
                                                  : lessons;
            if (s_can_prog.streak > prog.streak)
                prog.streak = s_can_prog.streak;
            if (s_can_prog.last_day > prog.last_day)
                prog.last_day = s_can_prog.last_day;
            if (s_can_prog.lessons_done > 0)
                prog.next_start = s_can_prog.next_start;
            if (s_can_in_lesson) {
                resume_start = s_can_resume_start;
                resume_xp = s_can_resume_xp;
            }
            s_can_dirty = true;   /* merged values not in NVS yet */
        }
        s_can_prog = prog;
        s_can_resume_start = resume_start;
        s_can_resume_xp = resume_xp;
        s_can_no_save = false;
    } else if (!s_can_no_save) {
        s_can_no_save = true;
        ESP_LOGW("picco.hub", "cantonese load error: not saving "
                 "over the stored progress");
    }
    s_can_started = true;
}

static void cantonese_start_lesson(void)
{
    uint32_t seed = (uint32_t)esp_timer_get_time() ^
                    ((uint32_t)time(nullptr) << 16) ^ 0xCA7u;
    picco_cantonese_init(&s_can, seed, s_can_prog.next_start);
    s_can_in_lesson = true;
    s_can_counted = false;
    /* Same lesson as the persisted in-progress one (abandoned
     * mid-lesson, then reboot): XP already awarded for it stays
     * awarded, so redoing the cards can't farm it twice. A new
     * lesson records itself as in-progress at once. */
    if (s_can_resume_start == s_can_prog.next_start) {
        s_can_xp_awarded = s_can_resume_xp;
    } else {
        s_can_resume_start = s_can_prog.next_start;
        s_can_resume_xp = 0;
        s_can_xp_awarded = 0;
        s_can_dirty = true;
        cantonese_save();
    }
    s_can_view = 1;
    s_can_anim_frame = 0;
    s_can_anim_next_us = esp_timer_get_time() + 380000;
}

/* Move newly earned session XP into persisted progress. */
static void cantonese_award(void)
{
    int delta = s_can.xp - s_can_xp_awarded;
    if (delta <= 0) return;
    s_can_xp_awarded = s_can.xp;
    picco_cantonese_add_xp(&s_can_prog, delta, today_ymd());
    s_can_resume_xp = s_can_xp_awarded;
    s_can_dirty = true;
    cantonese_save();
}

static void open_cantonese(void)
{
    if (!s_can_started || s_can_no_save) {
        cantonese_load();
        cantonese_save();   /* persist merged session progress */
    }
    if (!s_can_in_lesson) s_can_view = 0;
    s_can_blink_next_us = esp_timer_get_time() + 2800000;
    enter_page(HUB_CANTONESE);
}

static void cantonese_action(int row)
{
    if (s_page != HUB_CANTONESE || !s_can_started) return;
    if (s_can_view == 0) {                    /* home */
        if (row == 0) cantonese_start_lesson();
        else if (row == 5) s_can_view = 2;    /* tone guide */
        request_draw();
        return;
    }
    if (s_can_view == 2) {                    /* tone guide */
        if (row == 0 || row == 5) s_can_view = 0;
        request_draw();
        return;
    }
    /* Lesson view. */
    if (s_can.phase == PICCO_CAN_PHASE_DONE) {
        if (row == 0) cantonese_start_lesson();
        else if (row == 5) { s_can_in_lesson = false; s_can_view = 0; }
        request_draw();
        return;
    }
    if (row >= 1 && row <= PICCO_CAN_CHOICES) {
        if (picco_cantonese_answer(&s_can, row - 1) != PICCO_CAN_IGNORED) {
            cantonese_award();
            s_can_anim_frame = 0;
            s_can_anim_next_us = esp_timer_get_time() + 380000;
            request_draw();
        }
        return;
    }
    if (row == 0) {                           /* Next / Continue */
        int phase = picco_cantonese_next(&s_can);
        cantonese_award();
        if (phase == PICCO_CAN_PHASE_DONE && !s_can_counted) {
            s_can_counted = true;
            picco_cantonese_complete_lesson(&s_can_prog, today_ymd());
            s_can_prog.next_start = picco_cantonese_next_start(&s_can);
            s_can_resume_start = -1;   /* lesson done, nothing to redo */
            s_can_resume_xp = 0;
            s_can_dirty = true;
            cantonese_save();
            s_can_anim_frame = 0;
            s_can_anim_next_us = esp_timer_get_time() + 380000;
        }
        request_draw();
    }
}

/* Celebrate bounce on a right answer / lesson done, dash's idle
 * blink otherwise. One frame per tick at most, like Words. */
static bool cantonese_tick(void)
{
    if (!s_can_started) return false;
    int64_t now = esp_timer_get_time();
    bool celebrate = s_can_view == 1 && s_can_in_lesson &&
                     (s_can.phase == PICCO_CAN_PHASE_DONE ||
                      (s_can.phase == PICCO_CAN_PHASE_FEEDBACK &&
                       s_can.last_correct));
    if (celebrate && s_can_anim_frame < 8) {
        if (now < s_can_anim_next_us) return false;
        s_can_anim_next_us = now + 380000;
        s_can_anim_frame++;
        pet_frame_advance();
        return true;
    }
    if (now > s_can_blink_next_us) {
        s_can_blink_next_us = now + 2800000;
        pet_frame_advance();
        return true;
    }
    return false;
}

static void can_header(Screen &screen, const char *title)
{
    auto &t = screen.frame().target();
    t.fill(Rect{0, 0, (int16_t)g_w, (int16_t)g_h}, Paint::solid(Color::White));
    t.fill(Rect{0, 55, (int16_t)g_w, 2}, Paint::solid(Color::Black));
    draw_back_home(screen);
    draw_text_centered(g_w / 2, 16, FONT_M20, title);
}

static void can_button(Screen &screen, Rect r, const char *label,
                       bool filled, int row)
{
    auto &t = screen.frame().target();
    if (filled) t.fill(r, Paint::solid(Color::Black), 16);
    else t.stroke(r, Paint::solid(Color::Black), 3, 16);
    draw_text_centered(r.x + r.width / 2,
                       r.y + (r.height - line_height(FONT_M28)) / 2,
                       FONT_M28, label, filled ? Color::White : Color::Black);
    screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + row));
}

/* Today's XP against the daily goal, as a bar with its label. */
static void can_goal_bar(Screen &screen, int x, int y, int w)
{
    auto &t = screen.frame().target();
    int today = picco_cantonese_xp_today(&s_can_prog, today_ymd());
    int pct = today * 100 / PICCO_CAN_DAILY_GOAL;
    if (pct > 100) pct = 100;
    char label[64];
    snprintf(label, sizeof(label), "Today %d/%d XP%s", today,
             PICCO_CAN_DAILY_GOAL,
             today >= PICCO_CAN_DAILY_GOAL ? " - goal done!" : "");
    draw_text(x, y, FONT_M16, label);
    Rect bar{(int16_t)x, (int16_t)(y + 26), (int16_t)w, 18};
    t.stroke(bar, Paint::solid(Color::Black), 2, 9);
    if (pct > 0)
        t.fill(Rect{(int16_t)(x + 2), (int16_t)(y + 28),
                    (int16_t)((w - 4) * pct / 100), 14},
               Paint::solid(Color::Black), 7);
}

static void can_dash_bubble(Screen &screen, int y, PetMood mood,
                            const char *say)
{
    auto &t = screen.frame().target();
    int bounce = (s_can_anim_frame % 2 && mood == PET_HAPPY) ? -8 : 0;
    draw_dash_cute(screen, 24, y + bounce, 9, mood);
    Rect bubble{140, (int16_t)y, (int16_t)(g_w - 140 - 16), 92};
    t.stroke(bubble, Paint::solid(Color::Black), 3, 18);
    t.fill(Rect{128, (int16_t)(y + 34), 14, 10}, Paint::solid(Color::Black));
    draw_wrapped(bubble.x + 14, bubble.y + 10, bubble.width - 28,
                 FONT_M28, say, 2, 4, false);
}

static void render_cantonese_home(Screen &screen)
{
    can_header(screen, "Cantonese");
    int streak = picco_cantonese_effective_streak(&s_can_prog, today_ymd());
    int today = picco_cantonese_xp_today(&s_can_prog, today_ymd());
    char say[96];
    if (today >= PICCO_CAN_DAILY_GOAL)
        strlcpy(say, "Goal done! One more lesson?", sizeof(say));
    else if (streak > 1)
        snprintf(say, sizeof(say), "Nei5 hou2! %d-day streak - keep it!",
                 streak);
    else if (s_can_prog.lessons_done > 0)
        strlcpy(say, "Nei5 hou2! Ready for more?", sizeof(say));
    else
        strlcpy(say, "Nei5 hou2! I will teach you Cantonese.",
                sizeof(say));
    can_dash_bubble(screen, 76, PET_IDLE, say);

    char line[96];
    snprintf(line, sizeof(line), "Streak %d day%s   %d XP   %d lesson%s",
             streak, streak == 1 ? "" : "s", s_can_prog.xp_total,
             s_can_prog.lessons_done,
             s_can_prog.lessons_done == 1 ? "" : "s");
    char fit[96];
    ellipsize_to(fit, sizeof(fit), FONT_M20, line, g_w - 32);
    draw_text_centered(g_w / 2, 196, FONT_M20, fit);
    can_goal_bar(screen, 40, 240, g_w - 80);

    int next = s_can_prog.next_start;
    snprintf(line, sizeof(line), "Next up: %s",
             picco_cantonese_category_name(picco_cantonese_category(next)));
    draw_text_centered(g_w / 2, 340, FONT_M20, line, Color::DarkGray);
    snprintf(line, sizeof(line), "%s = %s %s",
             picco_cantonese_english(next),
             picco_cantonese_jyutping(next), picco_cantonese_chars(next));
    draw_wrapped(24, 372, g_w - 48, FONT_M28, line, 2, 6, true);

    can_button(screen, Rect{40, 470, (int16_t)(g_w - 80), 88},
               "Start lesson", true, 0);
    can_button(screen, Rect{40, 578, (int16_t)(g_w - 80), 76},
               "Tone guide 1-6", false, 5);
    draw_text_centered(g_w / 2, g_h - 44, FONT_M16,
                       "Six words a lesson, dash checks you",
                       Color::DarkGray);
}

static void render_cantonese_tones(Screen &screen)
{
    can_header(screen, "Tone guide");
    draw_wrapped(24, 70, g_w - 48, FONT_M16,
                 "Same syllable, six tones, six meanings. The number "
                 "after each syllable is its tone.",
                 2, 4, true, Color::DarkGray);
    for (int tone = 1; tone <= 6; tone++) {
        int y = 140 + (tone - 1) * 84;
        auto &t = screen.frame().target();
        Rect card{24, (int16_t)y, (int16_t)(g_w - 48), 72};
        t.stroke(card, Paint::solid(Color::Black), 2, 14);
        char num[8];
        snprintf(num, sizeof(num), "%d", tone);
        draw_text(44, y + 18, FONT_M28, num);
        char line[96];
        snprintf(line, sizeof(line), "%s  %s  %s",
                 picco_cantonese_tone_example(tone),
                 picco_cantonese_tone_chars(tone),
                 picco_cantonese_tone_meaning(tone));
        draw_text(96, y + 6, FONT_M28, line);
        draw_text(96, y + 44, FONT_M20, picco_cantonese_tone_shape(tone),
                  Color::DarkGray);
    }
    can_button(screen, Rect{40, 664, (int16_t)(g_w - 80), 76},
               "Back to lessons", true, 0);
}

static void render_cantonese_done(Screen &screen)
{
    can_header(screen, "Cantonese");
    int bounce = s_can_anim_frame % 2 ? -10 : 0;
    draw_dash_cute(screen, g_w / 2 - 55, 110 + bounce, 11, PET_HAPPY);
    for (int i = 0; i < 6; i++) {
        static const int16_t BURST[6][2] = {
            {64, 120}, {416, 120}, {52, 230},
            {428, 230}, {80, 330}, {400, 330}};
        if ((i + s_can_anim_frame) % 2 == 0)
            words_star(screen, BURST[i][0], BURST[i][1], 18, true);
    }
    draw_text_centered(g_w / 2, 268, FONT_M28, "Lesson done!");
    char line[96];
    snprintf(line, sizeof(line), "+%d XP   %d of %d mastered", s_can.xp,
             s_can.mastered, PICCO_CAN_LESSON_ITEMS);
    draw_text_centered(g_w / 2, 316, FONT_M20, line);
    int streak = picco_cantonese_effective_streak(&s_can_prog, today_ymd());
    if (streak > 0) {
        snprintf(line, sizeof(line), "Streak: %d day%s", streak,
                 streak == 1 ? "" : "s");
        draw_text_centered(g_w / 2, 352, FONT_M20, line);
    }
    can_goal_bar(screen, 40, 400, g_w - 80);
    can_button(screen, Rect{40, 500, (int16_t)(g_w - 80), 88},
               "Another lesson", true, 0);
    can_button(screen, Rect{40, 608, (int16_t)(g_w - 80), 76},
               "Done for now", false, 5);
}

static void render_cantonese_lesson(Screen &screen)
{
    can_header(screen, "Cantonese");
    auto &t = screen.frame().target();
    int item = s_can.item;
    bool feedback = s_can.phase == PICCO_CAN_PHASE_FEEDBACK;

    /* Session progress + XP so far. */
    int done = picco_cantonese_progress_done(&s_can);
    int total = picco_cantonese_progress_total(&s_can);
    Rect bar{24, 66, (int16_t)(g_w - 48), 16};
    t.stroke(bar, Paint::solid(Color::Black), 2, 8);
    if (total > 0 && done > 0)
        t.fill(Rect{26, 68, (int16_t)((g_w - 52) * done / total), 12},
               Paint::solid(Color::Black), 6);
    char line[128];
    snprintf(line, sizeof(line), "%s   %d/%d   +%d XP",
             picco_cantonese_category_name(picco_cantonese_category(item)),
             done + (feedback ? 1 : 0), total, s_can.xp);
    draw_text_centered(g_w / 2, 90, FONT_M16, line, Color::DarkGray);

    char say[128];
    PetMood mood = PET_IDLE;
    if (feedback && s_can.last_correct) {
        snprintf(say, sizeof(say), "Hou2! +%d XP", s_can.last_xp);
        mood = PET_HAPPY;
    } else if (feedback) {
        strlcpy(say, "Not quite - it comes back later.", sizeof(say));
        mood = PET_THINK;
    } else if (s_can.kind == PICCO_CAN_LEARN) {
        strlcpy(say, "New one! Say it out loud:", sizeof(say));
    } else {
        strlcpy(say, "Your turn - tap one:", sizeof(say));
        mood = PET_THINK;
    }
    can_dash_bubble(screen, 122, mood, say);

    if (s_can.kind == PICCO_CAN_LEARN) {
        draw_wrapped(24, 236, g_w - 48, FONT_M36,
                     picco_cantonese_english(item), 2, 6, true);
        draw_wrapped(16, 336, g_w - 32, FONT_M48,
                     picco_cantonese_jyutping(item), 1, 6, true);
        draw_text_centered(g_w / 2, 412, FONT_M28,
                           picco_cantonese_chars(item));
        snprintf(line, sizeof(line), "first syllable: tone %d (%s)",
                 picco_cantonese_first_tone(item),
                 picco_cantonese_tone_shape(
                     picco_cantonese_first_tone(item)));
        draw_text_centered(g_w / 2, 462, FONT_M20, line, Color::DarkGray);
        can_button(screen, Rect{40, 640, (int16_t)(g_w - 80), 88},
                   "Got it - next", true, 0);
        return;
    }

    /* Quiz prompt. */
    const char *prompt = "How do you say:";
    char big[96];
    if (s_can.kind == PICCO_CAN_QUIZ_EN2JP) {
        strlcpy(big, picco_cantonese_english(item), sizeof(big));
    } else if (s_can.kind == PICCO_CAN_QUIZ_JP2EN) {
        prompt = "What does this mean?";
        snprintf(big, sizeof(big), "%s  %s",
                 picco_cantonese_jyutping(item),
                 picco_cantonese_chars(item));
    } else {
        prompt = "Which tone starts it?";
        strlcpy(big, picco_cantonese_jyutping(item), sizeof(big));
        for (char *p = big; *p; p++)
            if (*p >= '1' && *p <= '6') { *p = '?'; break; }
    }
    draw_text_centered(g_w / 2, 220, FONT_M20, prompt, Color::DarkGray);
    /* Long prompts shrink instead of wrapping over the sub-line. */
    bool big_fits = text_width(FONT_M36, big) <= g_w - 48;
    draw_wrapped(24, 248, g_w - 48, big_fits ? FONT_M36 : FONT_M28, big,
                 big_fits ? 1 : 2, 6, true);
    if (big_fits && s_can.kind != PICCO_CAN_QUIZ_JP2EN) {
        snprintf(line, sizeof(line), "%s  (%s)",
                 picco_cantonese_chars(item),
                 s_can.kind == PICCO_CAN_QUIZ_TONE
                     ? picco_cantonese_english(item)
                     : picco_cantonese_category_name(
                           picco_cantonese_category(item)));
        draw_text_centered(g_w / 2, 300, FONT_M16, line, Color::DarkGray);
    }

    for (int i = 0; i < PICCO_CAN_CHOICES; i++) {
        int y = 332 + i * 74;
        Rect r{24, (int16_t)y, (int16_t)(g_w - 48), 64};
        char label[96];
        if (s_can.kind == PICCO_CAN_QUIZ_TONE)
            snprintf(label, sizeof(label), "Tone %d - %s", s_can.choices[i],
                     picco_cantonese_tone_shape(s_can.choices[i]));
        else if (s_can.kind == PICCO_CAN_QUIZ_EN2JP)
            snprintf(label, sizeof(label), "%s  %s",
                     picco_cantonese_jyutping(s_can.choices[i]),
                     picco_cantonese_chars(s_can.choices[i]));
        else
            strlcpy(label, picco_cantonese_english(s_can.choices[i]),
                    sizeof(label));
        bool is_answer = i == s_can.answer_pos;
        bool is_chosen = feedback && i == s_can.chosen_pos;
        if (feedback && is_answer)
            t.fill(r, Paint::solid(Color::LightGray), 16);
        t.stroke(r, Paint::solid(feedback && !is_answer && !is_chosen
                                     ? Color::LightGray
                                     : Color::Black),
                 feedback && is_answer ? 5 : 3, 16);
        draw_text_centered(g_w / 2,
                           y + (64 - line_height(FONT_M28)) / 2,
                           FONT_M28, label,
                           feedback && !is_answer && !is_chosen
                               ? Color::DarkGray
                               : Color::Black);
        if (feedback && is_answer)
            words_star(screen, 60, y + 32, 14, true);
        if (is_chosen && !s_can.last_correct)
            draw_text(g_w - 72, y + 16, FONT_M28, "X");
        if (!feedback)
            screen.frame().hit(
                r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + 1 + i));
    }

    if (feedback) {
        snprintf(line, sizeof(line), "%s  %s = %s",
                 picco_cantonese_jyutping(item),
                 picco_cantonese_chars(item),
                 picco_cantonese_english(item));
        draw_wrapped(24, 630, g_w - 48, FONT_M28, line, 1, 4, true);
        can_button(screen, Rect{40, 676, (int16_t)(g_w - 80), 84},
                   "Continue", true, 0);
    } else {
        draw_text_centered(g_w / 2, g_h - 52, FONT_M16,
                           "Wrong ones come back later", Color::DarkGray);
    }
}

static void render_cantonese(Screen &screen)
{
    if (s_can_view == 2) { render_cantonese_tones(screen); return; }
    if (s_can_view == 1 && s_can_in_lesson) {
        if (s_can.phase == PICCO_CAN_PHASE_DONE)
            render_cantonese_done(screen);
        else
            render_cantonese_lesson(screen);
        return;
    }
    render_cantonese_home(screen);
}

static const char *const AUTOSYNC_LABELS[4] = {
    "Off: only when you press Sync now",
    "Every hour, even while asleep",
    "Every 3 hours, even while asleep",
    "Every 6 hours, even while asleep",
};
static const int AUTOSYNC_MIN[4] = {0, 60, 180, 360};

static void last_sync_text(char *out, size_t cap)
{
    uint32_t last = picco_sync_last_time();
    time_t now = time(nullptr);
    if (!last) { strlcpy(out, "Not synced yet", cap); return; }
    if (now < 1700000000 || (uint32_t)now < last) { strlcpy(out, "Synced before this start-up", cap); return; }
    uint32_t d = (uint32_t)now - last;
    if (d < 120) strlcpy(out, "Synced just now", cap);
    else if (d < 3600) snprintf(out, cap, "Synced %u min ago", (unsigned)(d / 60));
    else if (d < 86400) snprintf(out, cap, "Synced %u h ago", (unsigned)(d / 3600));
    else snprintf(out, cap, "Synced %u day%s ago", (unsigned)(d / 86400),
                      d / 86400 == 1 ? "" : "s");
}

/* One row: a box, a title and a grey line; black when it has the key focus. */
static void sync_row(Screen &screen, Rect r, bool focus, const char *title, const char *line,
                     freeink::ui::ActionId act, int check /* -1 none, 0 off, 1 on */,
                     int reserve_right = 0)
{
    auto &t = screen.frame().target();
    if (focus) t.fill(r, Paint::solid(Color::Black), 10);
    else t.stroke(r, Paint::solid(Color::Black), 2, 10);
    Color fg = focus ? Color::White : Color::Black;
    int tx = r.x + 14;
    if (check >= 0) {
        Rect b{(int16_t)(r.x + 12), (int16_t)(r.y + (r.height - 26) / 2), 26, 26};
        t.stroke(b, Paint::solid(fg), 2, 4);
        if (check) t.fill(Rect{(int16_t)(b.x + 6), (int16_t)(b.y + 6), 14, 14}, Paint::solid(fg), 2);
        tx = r.x + 50;
    }
    {
        char tbuf[96];
        ellipsize_to(tbuf, sizeof(tbuf), FONT_M16, title,
                     r.x + r.width - tx - (check >= 0 ? 64 : 12) - reserve_right);
        draw_text(tx, r.y + 8, FONT_M16, tbuf, fg);
    }
    if (line && line[0]) {
        char lbuf[128];
        ellipsize_to(lbuf, sizeof(lbuf), FONT_M14, line,
                     r.x + r.width - tx - 12 - reserve_right);
        draw_text(tx, r.y + 34, FONT_M14, lbuf,
                  focus ? Color::White : Color::DarkGray);
    }
    screen.frame().hit(r, act);
}

static int sync_item_count(void)
{
    return 2; /* Sync now, Auto-sync (Sources rows removed) */
}

static void render_sync(Screen &screen)
{
    draw_header(screen, "Sync", true);
    picco_sync_status_t st = {};
    picco_sync_get_status(&st);
    char last[48];
    last_sync_text(last, sizeof(last));
    char line_buf[160];
    const char *line = st.running ? st.status : (st.status[0] ? st.status : last);
    if (!st.running && st.status[0] && st.ok) {
        /* Result and when, both: "12 new, 3 removed, 3079 files in
         * all - Synced just now" (the row ellipsizes). */
        snprintf(line_buf, sizeof(line_buf), "%s - %s", st.status, last);
        line = line_buf;
    }
    char now_title[40];
    snprintf(now_title, sizeof(now_title), "%s", st.running ? "Stop sync" : "Sync now");
    sync_row(screen, Rect{14, 66, (int16_t)(g_w - 28), 70}, s_keys_used && s_sync_focus == 0,
             now_title, line, ACT_PICCO_SYNC_NOW, -1);
    if (st.running && st.total > 0) {
        /* Progress bar inside the Sync row: done/total at a glance,
         * the status line carries the rate/ETA words. */
        int done = st.done < 0 ? 0 : (st.done > st.total ? st.total : st.done);
        int bw = g_w - 56;
        auto &t = screen.frame().target();
        bool focus = s_keys_used && s_sync_focus == 0;
        t.stroke(Rect{28, 124, (int16_t)bw, 6},
                 Paint::solid(focus ? Color::White : Color::DarkGray), 1, 3);
        int fw = (int)((int64_t)bw * done / st.total);
        if (fw > 0)
            t.fill(Rect{28, 124, (int16_t)fw, 6},
                   Paint::solid(focus ? Color::White : Color::Black), 3);
    }
    sync_row(screen, Rect{14, 144, (int16_t)(g_w - 28), 70}, s_keys_used && s_sync_focus == 1,
             "Auto-sync", AUTOSYNC_LABELS[s_autosync & 3], ACT_PICCO_SYNC_AUTO, -1);
    {
        char up_line[96];
        if (picco_upload_running()) {
            char url[48], last[64];
            picco_upload_url(url, sizeof(url));
            picco_upload_last(last, sizeof(last));
            if (url[0])
                snprintf(up_line, sizeof(up_line), "%s  %d received", url, picco_upload_count());
            else
                snprintf(up_line, sizeof(up_line),
                         "Wi-Fi dropped - tap to stop (%d received)",
                         picco_upload_count());
            if (last[0]) { strlcat(up_line, " - ", sizeof(up_line)); strlcat(up_line, last, sizeof(up_line)); }
        } else {
            strlcpy(up_line, "Send manga/books from your phone browser, no computer", sizeof(up_line));
        }
        sync_row(screen, Rect{14, 222, (int16_t)(g_w - 28), 70}, false,
                 picco_upload_running() ? "Phone upload: ON (tap to stop)" : "Phone upload", up_line,
                 ACT_PICCO_UPLOAD, picco_upload_running() ? 1 : 0);
    }

    /* Sources removed (Harry): Sync page is sync + upload only.
     * Existing catalogs still apply in Catalog; no rows here. */
    draw_wrapped(16, 320, g_w - 32, FONT_M14,
                 "Books and manga from your Drive arrive here. "
                 "Fresh articles live in Dash News.",
                 4, 6, false, Color::DarkGray);
}

static void open_sync_page(void)
{
    s_sync_focus = 0;
    s_src_offset = 0;
    enter_page(HUB_SYNC);
}

/* Why a sources job refused (busy heavy job, bad link, sign-in),
 * from the status line the job set, not a generic guess. */
static void sources_fail_toast(void)
{
    picco_sources_status_t ss = {};
    picco_sources_get_status(&ss);
    toast(ss.msg[0] ? ss.msg : "One moment: still saving");
}

static void activate_sync_item(int item)
{
    s_sync_focus = item;
    if (item == 0) {
        picco_sync_status_t sy = {};
        picco_sync_get_status(&sy);
        if (sy.running) { picco_sync_stop(); toast("Stopping sync..."); }
        else start_sync_toast("Syncing");
    } else if (item == 1) {
        s_autosync = (uint8_t)((s_autosync + 1) % 4);
        bool saved = save_cfg();
        s_next_auto_us = esp_timer_get_time() + 5000000;   /* look again soon with the new interval */
        toast(!saved ? "Couldn't save - try again"
                     : s_autosync ? "Auto-sync on" : "Auto-sync off");
    } else if (!picco_sync_configured()) {
        picco_pair_start();
        enter_page(HUB_PAIR);
        return;
    } else {
        int k = item - 2;
        int n = picco_sources_count();
        if (k < 0 || k > n) { s_sync_focus = n + 2; request_draw(); return; }
        if (k == n) {
            open_keyboard(KB_SOURCE_URL, HUB_SYNC);
            return;
        }
        picco_sources_lock();
        const picco_source_t *src = picco_sources_get(k);
        char id[24] = "";
        bool on = false;
        if (src) { strlcpy(id, src->id, sizeof(id)); on = src->on; }
        picco_sources_unlock();
        if (!id[0]) toast("That source is gone - reopen Sync & Sources");
        else if (picco_sources_set_start(id, !on) != ESP_OK) sources_fail_toast();
    }
    request_draw();
}

static void sync_key(int key)
{
    int count = sync_item_count();
    if (s_sync_focus >= count) s_sync_focus = count - 1;
    if (key == PICCO_KEY_UP) { if (s_sync_focus > -1) s_sync_focus--; }
    else if (key == PICCO_KEY_DOWN) { if (s_sync_focus + 1 < count) s_sync_focus++; }
    else {
        if (s_sync_focus < 0) go_back();
        else activate_sync_item(s_sync_focus);
        return;
    }
    if (s_sync_focus >= 2) s_src_offset = ((s_sync_focus - 2) / SRC_PER_PAGE) * SRC_PER_PAGE;
    request_draw();
}

static void on_sync_row(const freeink::ui::ActionEvent &ev, void *)
{
    int i = (int)(ev.action - ACT_PICCO_SRC_BASE);
    activate_sync_item(2 + s_src_offset + i);
}

static void on_sync_fav(const freeink::ui::ActionEvent &ev, void *)
{
    int k = s_src_offset + (int)(ev.action - ACT_PICCO_SRC_FAV_BASE);
    picco_sources_lock();
    const picco_source_t *src = picco_sources_get(k);
    char id[24] = "";
    bool fav = false;
    if (src) { strlcpy(id, src->id, sizeof(id)); fav = src->fav; }
    picco_sources_unlock();
    if (!id[0]) toast("That source is gone - reopen Sync & Sources");
    else if (picco_sources_fav_start(id, !fav) != ESP_OK) sources_fail_toast();
    request_draw();
}

/* Auto-sync: on start-up or wake (if it's been 15 minutes), then every interval, on Wi-Fi. */
static void auto_sync_tick(int64_t now_us)
{
    /* After a crash, send the log as soon as there's Wi-Fi: it's what explains it. */
    static int64_t s_crash_try_us;
    if (picco_logs_crash_pending() && now_us > s_crash_try_us && picco_sync_configured() && wifi_online(nullptr, 0)) {
        s_crash_try_us = now_us + 120000000LL;
        picco_logs_upload_async("after a crash");
    }
    {   /* Diagnostics to dash (Harry: auto-send only, no button):
         * once per boot after a crash / safe boot, when Wi-Fi and
         * the live link are up and nothing heavy is running. */
        static bool s_diag_sent = false;
        static int64_t s_diag_try_us = 0;
        if (!s_diag_sent && s_diag_on && now_us > s_diag_try_us &&
            (picco_logs_crash_pending() || picco_safemode_active()) &&
            wifi_online(nullptr, 0)) {
            picco_muse_state_t ms = {};
            picco_muse_get_state(&ms);
            const char *busy = heavy_busy_what();
            if (ms.connected && !ms.busy && !busy) {
                static EXT_RAM_BSS_ATTR char payload[4000]; /* not 4K internal BSS */
                muse_power_t pw = muse_state_power();
                char ver[48];
                current_version_display(ver, sizeof(ver));
                const char *tail = picco_logs_crash_tail();
                size_t tl = strlen(tail);
                if (tl > 2400) tail += tl - 2400;
                snprintf(payload, sizeof(payload),
                         "Picco diagnostics (auto-sent after crash/"
                         "safe boot). Please note it for Harry; "
                         "short reply ok.\n"
                         "version: %s\nreset: %s\nbad boots: %d "
                         "safe: %d %s\npage: %d\n"
                         "heap int free %u min %u, DMA free %u, "
                         "PSRAM free %u\n"
                         "battery %d%% usb %d charging %d\n"
                         "library news %d books %d manga %d\n"
                         "--- log tail ---\n%s",
                         ver, picco_logs_reset_reason(),
                         picco_safemode_bad_boots(),
                         (int)picco_safemode_active(),
                         picco_safemode_reason(), (int)s_page,
                         (unsigned)heap_caps_get_free_size(
                             MALLOC_CAP_INTERNAL),
                         (unsigned)heap_caps_get_minimum_free_size(
                             MALLOC_CAP_INTERNAL),
                         (unsigned)heap_caps_get_free_size(
                             MALLOC_CAP_DMA),
                         (unsigned)heap_caps_get_free_size(
                             MALLOC_CAP_SPIRAM),
                         pw.battery_pct, (int)pw.usb,
                         (int)pw.charging,
                         s_counts[0], s_counts[1], s_counts[2],
                         tail);
                if (picco_muse_send_text(payload) == ESP_OK) {
                    s_diag_sent = true;
                    ESP_LOGI("picco.hub", "diagnostics sent to dash");
                } else {
                    s_diag_try_us = now_us + 120000000LL;
                }
            } else {
                s_diag_try_us = now_us + 30000000LL;
            }
        }
    }
    {   /* NTP: on Wi-Fi join, then daily. RTC drift is corrected in
         * the sync callback; header "~" marks a stale clock. */
        static bool s_was_online = false;
        static int64_t s_ntp_try_us = 0;
        bool online = wifi_online(nullptr, 0);
        int64_t last = picco_ntp_last_sync();
        bool due = picco_clock_sync_due((int64_t)time(nullptr), last);
        if (online && (!s_was_online || due) && now_us > s_ntp_try_us) {
            s_ntp_try_us = now_us + 300000000LL;   /* retry at most 5-minutely */
            picco_ntp_sync_now();
        }
        s_was_online = online;
    }
    /* Harry: background sync/cards/briefing/OTA ONLY on sleep/
     * charging quiet wakes (quiet_sync_step), never while awake.
     * Manual taps still work. Crash-log upload + NTP above stay:
     * tiny, and the log is what explains a crash. */
    (void)now_us;
}

/* A slider: a bar filled to the level with a knob, tapped anywhere along it
 * (21 touch zones: 0, 5 ... 100%). */
static const int SLIDER_X = 40, SLIDER_STEPS = 21;
static void draw_slider(Screen &screen, int y, int level, int act_base, const char *lo, const char *hi)
{
    auto &t = screen.frame().target();
    if (level < 0) level = 0;
    if (level > 100) level = 100;   /* corrupt level: knob stays on the bar */
    const int w = g_w - 2 * SLIDER_X, h = 22;
    Rect bar{(int16_t)SLIDER_X, (int16_t)(y + 20), (int16_t)w, (int16_t)h};
    t.stroke(bar, Paint::solid(Color::Black), 2, 11);
    int fill = w * level / 100;
    if (fill > 4) t.fill(Rect{bar.x, bar.y, (int16_t)fill, (int16_t)h}, Paint::solid(Color::Black), 11);
    int kx = SLIDER_X + fill;
    Rect knob{(int16_t)(kx - 16), (int16_t)(y + 7), 32, 48};
    t.fill(knob, Paint::solid(Color::White), 10);
    t.stroke(knob, Paint::solid(Color::Black), 3, 10);
    draw_text(SLIDER_X, y + 66, FONT_M14, lo, Color::DarkGray);
    draw_text(g_w - SLIDER_X - 60, y + 66, FONT_M14, hi, Color::DarkGray);
    /* touch zones a little taller than the bar, centred on each step */
    for (int i = 0; i < SLIDER_STEPS; ++i) {
        int cx = SLIDER_X + w * i / (SLIDER_STEPS - 1);
        int half = w / (SLIDER_STEPS - 1) / 2 + 1;
        int x0 = i == 0 ? 0 : cx - half, x1 = i == SLIDER_STEPS - 1 ? g_w : cx + half;
        screen.frame().hit(Rect{(int16_t)x0, (int16_t)(y - 4), (int16_t)(x1 - x0), 70},
                           (freeink::ui::ActionId)(act_base + i));
    }
}

static bool save_app_state(void);
static void on_app_extra(const freeink::ui::ActionEvent &ev, void *)
{
    int id = (int)(ev.action - ACT_PICCO_APPX_BASE);
    if (id >= 0 && id < 24) {   /* timer slider: 5..120 */
        s_timer_min = (id + 1) * 5;
    } else if (id >= 24 && id < 30) {   /* timer preset */
        const cJSON *mins = app_list("minutes");
        if (cJSON_IsArray(mins) && id - 24 < cJSON_GetArraySize(mins)) {
            int pm = cJSON_GetArrayItem(mins, id - 24)->valueint;
            s_timer_min = pm < 1 ? 1 : pm > 180 ? 180 : pm;
        }
    } else if (id == 30) {   /* timer start */
        s_timer_end_us = esp_timer_get_time() + (int64_t)timer_min_clamped() * 60 * 1000000;
    } else if (id == 31) {   /* stopwatch start / resume */
        if (!s_sw_start_us) s_sw_start_us = esp_timer_get_time();
    } else if (id == 32) {   /* lap: only while running, no duplicates */
        if (s_sw_start_us && s_sw_lap_n < 6) s_sw_laps[s_sw_lap_n++] = stopwatch_us();
        else if (s_sw_start_us) toast("Lap list full - Reset clears");
    } else if (id == 33) {   /* reset */
        s_sw_start_us = 0;
        s_sw_accum_us = 0;
        s_sw_lap_n = 0;
    } else if (id == 34) {   /* a tap on the full-screen clock: stop the timer, pause the stopwatch */
        if (strcmp(app_type(), "stopwatch") == 0) { s_sw_accum_us = stopwatch_us(); s_sw_start_us = 0; }
        else s_timer_end_us = 0;
    }
    if (strcmp(app_type(), "timer") == 0) { s_app_idx = s_timer_min; save_app_state(); }
    s_timer_left_drawn = -1;
    request_draw();
}

static void on_slider(const freeink::ui::ActionEvent &ev, void *)
{
    uint8_t bri = 0, warm = 0;
    picco_frontlight_get(&bri, &warm);
    int a = (int)ev.action;
    int step = a >= ACT_PICCO_FL_WARM_BASE ? a - ACT_PICCO_FL_WARM_BASE
                                           : a - ACT_PICCO_FL_BRI_BASE;
    if (step < 0) step = 0;
    if (step > 20) step = 20;
    bool bri_explicit = a < ACT_PICCO_FL_WARM_BASE;
    if (!bri_explicit) warm = (uint8_t)(step * 5);
    else bri = (uint8_t)(step * 5);
    frontlight_user_set(bri, warm, bri_explicit);
    request_draw();
}

static void render_frontlight(Screen &screen)
{
    draw_header(screen, "Light", true);
    uint8_t bri = 0, warm = 0;
    picco_frontlight_get(&bri, &warm);

    char b_lbl[48], w_lbl[48];
    snprintf(b_lbl, sizeof(b_lbl), "Brightness: %u%%%s",
             (unsigned)frontlight_shown_bri(bri),
             s_night_dimmed ? " (night dim)" : "");
    snprintf(w_lbl, sizeof(w_lbl), "Warmth: %u%%", (unsigned)warm);

    draw_text_centered(g_w / 2, 120, FONT_M20, b_lbl);
    draw_slider(screen, 170, frontlight_shown_bri(bri),
                ACT_PICCO_FL_BRI_BASE, "Dim", "Bright");
    draw_text_centered(g_w / 2, 330, FONT_M20, w_lbl);
    draw_slider(screen, 380, warm, ACT_PICCO_FL_WARM_BASE, "Cool", "Warm");
    draw_wrapped(30, 560, g_w - 60, FONT_M14, "Tap anywhere on a bar, or swipe left and right along it. Warmth mixes the warm "
                 "LEDs in: easiest to see with the light up.", 4, 4, true, Color::DarkGray);
}

static void render_keyboard(Screen &screen)
{
    const char *hdr = (s_kb_target == KB_MUSE_PROMPT) ? "Ask dash" :
        (s_kb_target == KB_LIBRARY_SEARCH) ? "Search" :
        (s_kb_target == KB_MANGADEX_SEARCH) ? "MangaDex search" :
        (s_kb_target == KB_REDDIT_SUB) ? "Subreddit" :
        (s_kb_target == KB_REDDIT_SEARCH) ? "Search subreddits" :
        (s_kb_target == KB_AI_ASK) ? "Ask dash" :
        (s_kb_target == KB_AI_FOLLOW) ? "Follow-up" :
        (s_kb_target == KB_AI_APP) ? "Make an app" :
        (s_kb_target == KB_SOURCE_URL) ? "Add a link" : "Catalog search";
    draw_header(screen, hdr, true);

    auto &t = screen.frame().target();
    Rect field{16, 86, (int16_t)(g_w - 32), 54};
    t.stroke(field, Paint::solid(Color::Black), 2, 12);
    char field_text[272];
    if (!s_kb_buf[0]) {
        const char *ph = (s_kb_target == KB_SOURCE_URL) ? "https://... feed or catalog link" :
            (s_kb_target == KB_REDDIT_SUB) ? "e.g. pics or r/pics" :
            (s_kb_target == KB_LIBRARY_SEARCH) ? "Title words..." :
            (s_kb_target == KB_MANGADEX_SEARCH) ? "Manga title..." :
            (s_kb_target == KB_REDDIT_SEARCH) ? "Topic or name..." :
            (s_kb_target == KB_AI_APP) ? "Describe the app..." :
            (s_kb_target == KB_OPDS_SEARCH) ? "Book title or author..." :
                                               "Type here...";
        strlcpy(field_text, ph, sizeof(field_text));
    } else if (text_width(FONT_M20, s_kb_buf) <= field.width - 28) {
        strlcpy(field_text, s_kb_buf, sizeof(field_text));
    } else {
        /* Long input: show the tail being typed, not the start
         * ellipsized away. Advance whole UTF-8 characters. */
        const char *tail = s_kb_buf;
        char probe[272];
        while (*tail) {
            snprintf(probe, sizeof(probe), "..%s", tail);
            if (text_width(FONT_M20, probe) <= field.width - 28) break;
            tail++;
            while ((*tail & 0xC0) == 0x80) tail++;
        }
        snprintf(field_text, sizeof(field_text), "..%s", tail);
    }
    draw_text(field.x + 14, field.y + 16, FONT_M20, field_text,
              s_kb_buf[0] ? Color::Black : Color::DarkGray);
    {
        char cnt[24];
        snprintf(cnt, sizeof(cnt), "%u/%u", (unsigned)strlen(s_kb_buf),
                 (unsigned)kb_limit(s_kb_target));
        draw_text(g_w - 16 - text_width(FONT_M14, cnt), 152, FONT_M14, cnt,
                  strlen(s_kb_buf) >= kb_limit(s_kb_target) ? Color::Black
                                                            : Color::DarkGray);
    }
    if (s_kb_target != KB_LIBRARY_SEARCH) {
        const char *hint = s_kb_draft_restored ? "Draft restored - OK sends it" :
            (s_kb_target == KB_SOURCE_URL) ? "Paste-free: type the whole link, no spaces" :
            (s_kb_target == KB_REDDIT_SUB) ? "Letters, numbers and _ (2-21)" :
            "Long-press a key for its corner symbol";
        draw_text(16, 152, FONT_M14, hint, Color::DarkGray);
        draw_text(16, 182, FONT_M14,
                  "Side buttons: Left deletes, Right space, Select = OK",
                  Color::DarkGray);
    }
    if (s_kb_target == KB_LIBRARY_SEARCH) {
        char lbl[80];
        if (!s_kb_buf[0])
            snprintf(lbl, sizeof(lbl), "Searching %d books, manga + news%s - type to filter",
                     s_search_n, s_search_truncated ? " (capped)" : "");
        else if (s_search_hits == 0)
            snprintf(lbl, sizeof(lbl), "No matches - try fewer letters%s",
                     s_search_truncated ? " (index capped)" : "");
        else
            snprintf(lbl, sizeof(lbl), "%d match%s - tap one, or OK for all",
                     s_search_hits, s_search_hits == 1 ? "" : "es");
        draw_text(16, 152, FONT_M14, lbl, Color::DarkGray);
        for (int i = 0; i < 4 && s_search_top[i] >= 0; i++) {
            Rect r{16, (int16_t)(182 + i * 62), (int16_t)(g_w - 32), 54};
            t.stroke(r, Paint::solid(Color::Black), 2, 10);
            char nm[96];
            ellipsize_to(nm, sizeof(nm), FONT_M16,
                         s_search_idx[s_search_top[i]].name, r.width - 28);
            draw_text(30, 182 + i * 62 + 6, FONT_M16, nm);
            /* Same title in two series/folders was indistinguishable:
             * the parent folder rides under the name. */
            const char *path = s_search_idx[s_search_top[i]].path;
            const char *slash = strrchr(path, '/');
            if (slash && slash > path) {
                const char *prev = slash - 1;
                while (prev > path && *prev != '/') prev--;
                if (*prev == '/') prev++;
                char parent[64];
                size_t plen = (size_t)(slash - prev);
                if (plen >= sizeof(parent)) plen = sizeof(parent) - 1;
                memcpy(parent, prev, plen);
                parent[plen] = '\0';
                trim_utf8_tail(parent);
                if (parent[0] && strcmp(parent, "sdcard") != 0) {
                    char sub[80];
                    snprintf(sub, sizeof(sub), "in %s", parent);
                    ellipsize_to(nm, sizeof(nm), FONT_M14, sub,
                                 r.width - 28);
                    draw_text(30, 182 + i * 62 + 32, FONT_M14, nm,
                              Color::DarkGray);
                }
            }
            screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i));
        }
    }

    const int kb_w = g_w - 16, kb_h = kb_w * 206 / 384, kb_y = g_h - kb_h - 8;
    freeink::ui::KeyboardProps kb;
    kb.layout = &kb_layout_for_frame();
    kb.langAction = ACT_PICCO_KB_LANG;
    kb.keyAction = ACT_PICCO_KB_KEY;
    kb.shiftAction = ACT_PICCO_KB_SHIFT;
    kb.modeAction = ACT_PICCO_KB_MODE;
    kb.deleteAction = ACT_PICCO_KB_DEL;
    kb.okAction = ACT_PICCO_KB_OK;
    kb.inputMask = freeink::ui::InputTouch | freeink::ui::InputLongPress;
    kb.labelText.font = FONT_M20;
    kb.altText.font = FONT_UNSCII8;
    kb.controlText.font = FONT_M16;
    kb.padding = {2, 2, 2, 2};
    kb.gap = 4;
    kb.rowGap = 4;
    kb.keyRadius = 8;
    kb.bottomHitOverflow = 8;
    freeink::ui::keyboard(screen.frame(), Rect{8, (int16_t)kb_y, (int16_t)kb_w, (int16_t)kb_h}, kb);
}

/* ─── Action Handlers ───────────────────────────────────────────────────── */

/* Back/Home/Cancel during a chapter download stops the download and
 * stays on the page: navigating away would leave the worker writing
 * status (and pages) behind another screen. Finished pages stay on
 * the card, so tapping the chapter again resumes. */
static bool md_cancel_if_downloading(void)
{
    if (!s_md_downloading) return false;
    s_md_cancel = true;
    strlcpy(s_md_status, "Cancelling download...", sizeof(s_md_status));
    toast("Cancelling download");
    request_draw();
    return true;
}

static void go_back(void)
{
    if (s_page == HUB_HOME && !s_quick && !s_endcard) return;   /* already home */
    if (s_quick || s_endcard) {
        s_quick = false;
        s_endcard = false;
        apply_orientation();
        request_draw();
        return;
    }
    if (s_open_loading) { toast("Opening your book..."); return; }
    if (md_cancel_if_downloading()) return;
    if (picco_safemode_active()) {
        enter_page(HUB_SAFE);   /* Back from Updates returns to safe mode, nowhere else */
    } else if (s_page == HUB_PAIR) {
        picco_pair_cancel();   /* stop polling a code nobody is watching */
        enter_page(HUB_CONNECT);
    } else if (s_page == HUB_UPDATES) {
        enter_page(s_updates_return);   /* Home tile or Connect, wherever you came from */
    } else if (s_page == HUB_ASSIST) {
        enter_page(s_assist_return);
    } else if (s_page == HUB_STORY && s_story_view != 0) {
        s_story_view = 0;   /* reading: Back to setup (turn keeps going) */
        request_draw();
    } else if (s_page == HUB_STOCKS && s_stk_view != 0) {
        s_stk_view = 0;   /* trade / reset-confirm: Back to the watchlist */
        request_draw();
    } else if (s_page == HUB_TETRIS || s_page == HUB_WORDS ||
               s_page == HUB_CANTONESE || s_page == HUB_LOCK ||
               s_page == HUB_STOCKS || s_page == HUB_STORY ||
               s_page == HUB_SAYS || s_page == HUB_PUZZLE ||
               s_page == HUB_DRAW || s_page == HUB_BTREMOTE ||
               s_page == HUB_POMO || s_page == HUB_HIGHLIGHTS ||
               s_page == HUB_STATS || s_page == HUB_MAPS ||
               s_page == HUB_GLASSES) {   /* Apps tiles: Back = Apps */
        if (s_page == HUB_BTREMOTE) muse_ble_remote_set(false);
    if (s_page == HUB_PAIR) picco_pair_cancel();
        tetris_pause();
        s_words_anim = 0;   /* no celebrate frame lands on Apps */
        words_save_stars();
        says_save_best();
        cantonese_save();
        stocks_save();
        /* No scan_apps/store_reload here: the grid is unchanged by a
         * game, and rescanning on exit was the Words-Back reboot
         * path (SD scan + catalog reload on the UI task). Apps
         * entry from Home still scans fresh. */
        enter_page(HUB_APPS);
    } else if (s_page == HUB_APP || s_page == HUB_STORE) {
        if (s_app) { cJSON_Delete(s_app); s_app = nullptr; }
        if (s_page == HUB_APP && s_app_return == HUB_HOME) {
            enter_page(HUB_HOME);   /* Weather tile: Back = Home */
            return;
        }
        scan_apps_preserving();   /* a just-installed app shows at once */
        store_reload();
        enter_page(HUB_APPS);
    } else if (s_page == HUB_MANGADEX && s_md_chapters_mode) {
        s_md_chapters_mode = false;   /* Back: chapters -> search results */
        s_md_offset = s_md_series_offset;
        snprintf(s_md_status, sizeof(s_md_status),
                 "%d series - tap one for its English chapters",
                 s_md_series_count);
        request_draw();
    } else if (s_page == HUB_MANGADEX) {
        enter_page(HUB_OPDS);
    } else if (s_page == HUB_KEYBOARD) {
        kb_save_draft();   /* Back is not "throw it away" */
        enter_page(s_kb_return);
    } else if (s_page == HUB_TEXT_READ) {
        remember_progress();
        picco_reader_close_text();
        refresh_counts();
        relist_news();   /* read marks, and articles already deleted */
        enter_page(HUB_LIST);
    } else if (s_page == HUB_MANGA_READ) {
        remember_progress();
        enter_page(HUB_LIST);
    } else if (s_page == HUB_MUSE_CHAT && s_news_mode) {
        /* Dash News Back = previous batch/article, never Home
         * (Harry: Back and Home did the same). Home exits. */
        if (news_go_back()) return;
        if (s_news_page > 0) {
            news_set_page(s_news_page - 1);
            request_draw();
            return;
        }
        toast("No previous articles - Home exits");
        request_draw();
    } else if (s_page == HUB_REDDIT && s_reddit_detail) {
        reddit_close_detail();   /* Back = headlines, read -> right */
    } else if (s_page == HUB_REDDIT && !s_reddit_pick) {
        s_reddit_pick = true;   /* list: Back = Suggested Subs */
        request_draw();
    } else if (s_page == HUB_REDDIT) {
        enter_page(s_reddit_return);
    } else if (s_page == HUB_PET) {
        pet_flush();
        s_scene_xp_mask = 0;
        enter_page(s_pet_return);
    } else {
        refresh_counts();
        enter_page(HUB_HOME);
    }
}

static void on_back(const freeink::ui::ActionEvent &, void *) { go_back(); }

static void go_home(void)
{
    if (s_page == HUB_HOME && !s_quick && !s_endcard) { request_draw(); return; }
    if (s_open_loading) { toast("Opening your book..."); return; }
    if (md_cancel_if_downloading()) return;
    if (picco_safemode_active()) { enter_page(HUB_SAFE); return; }
    if (s_page == HUB_TEXT_READ) {
        remember_progress();
        picco_reader_close_text();
    } else if (s_page == HUB_MANGA_READ) {
        remember_progress();
    }
    if (s_page == HUB_KEYBOARD) kb_save_draft();
    tetris_pause();
    words_save_stars();
    says_save_best();
    cantonese_save();
    stocks_save();
    pet_flush();
    if (s_page == HUB_BTREMOTE) muse_ble_remote_set(false);
    if (s_page == HUB_PAIR) picco_pair_cancel();
    refresh_counts();
    enter_page(HUB_HOME);
}

static void on_home(const freeink::ui::ActionEvent &, void *) { go_home(); }

static void activate_tile(int idx)
{
    if (idx < 0 || idx >= HI_COUNT) return;
    s_home_focus = idx;
    switch (idx) {
    case HI_CONTINUE: {
        if (s_doc_path[0] && !picco_sd_mounted()) {
            toast("Insert a microSD card to keep reading");
            break;
        }
        if (!s_doc_path[0]) {
            open_library(PICCO_LIB_BOOKS, "/sdcard/books");
            break;
        }
        /* The shelf the doc lives on, not the last one visited:
         * Back from the reader lists the parent folder under this
         * lib's title/lane rules. */
        int lib = picco_home_lib_for_path(s_doc_path);
        picco_lib_t shelf = lib >= 0 ? (picco_lib_t)lib : PICCO_LIB_BOOKS;
        const char *root = shelf == PICCO_LIB_NEWS ? "/sdcard/news"
                           : shelf == PICCO_LIB_MANGA ? "/sdcard/manga"
                                                      : "/sdcard/books";
        struct stat st;
        if (stat(s_doc_path, &st) != 0) {
            /* Not on this card (swapped card / deleted series):
             * say so and land on its shelf, never silently in
             * Books; keep the doc, the other card may hold it. */
            open_library(shelf, root);
            toast("That book isn't on this card");
            break;
        }
        bool is_dir = S_ISDIR(st.st_mode);
        const char *slash = strrchr(s_doc_path, '/');
        if (slash && slash != s_doc_path) {
            char dir[192];
            size_t n = (size_t)(slash - s_doc_path);
            if (n >= sizeof(dir)) n = sizeof(dir) - 1;
            memcpy(dir, s_doc_path, n);
            dir[n] = '\0';
            s_cur_lib = shelf;
            strlcpy(s_list_title,
                    shelf == PICCO_LIB_MANGA ? "Manga"
                    : shelf == PICCO_LIB_NEWS ? "Today - News" : "Books",
                    sizeof(s_list_title));
            strlcpy(s_cur_dir, dir, sizeof(s_cur_dir));
            memset(s_item_fav, 0, sizeof(s_item_fav));
            clear_thumbs();
            s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
            manga_compute_read_states();
            /* Back lands on this list: focus the doc's own row,
             * not a stale focus/offset from another shelf. */
            s_list_offset = 0;
            s_lane_offset = 0;
            s_del_armed = -1;
            s_list_focus = s_item_count > 0 ? 0 : -1;
            for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; i++)
                if (strcmp(s_items[i].path, s_doc_path) == 0) {
                    s_list_focus = i;
                    break;
                }
        }
        if (open_document(s_doc_path, s_doc_manga && is_dir,
                          picco_home_resume_page(s_doc_manga), true))
            break;
        open_library(shelf, s_cur_dir[0] ? s_cur_dir : root);
        {
            char msg[80];
            snprintf(msg, sizeof(msg), "Couldn't open %.48s", s_doc_title);
            toast(msg);
        }
        break;
    }
    case HI_MANGADEX: enter_page(HUB_MANGADEX); break; /* Today/RSS lane removed (Harry) */
    case HI_BOOKS: open_library(PICCO_LIB_BOOKS, "/sdcard/books"); break;
    case HI_MANGA: open_library(PICCO_LIB_MANGA, "/sdcard/manga"); break;
    case HI_FAV_RECENT: open_recent_favorites(); break;
    case HI_DASH_NEWS: open_dash_news(false); break;   /* dash live news, its own icon */
    case HI_ASK:
        open_assistant();   /* Gemini through your Apps Script; it says what to set up if it isn't */
        break;
    case HI_CATALOG:
        /* Re-apply Sources catalogs too: plain init wiped them, so a
         * catalog switched on in Sources vanished on opening Catalog.
         * Not while a job runs: it reads the server list. */
        if (!s_opds_busy) {
            picco_sources_apply_catalogs();
            if (s_opds_srv >= picco_opds_server_count()) s_opds_srv = 0;
        }
        enter_page(HUB_OPDS);
        if (s_opds_count == 0 && picco_opds_get_server(s_opds_srv)) {
            auto *job = new OpdsJob{};
            job->srv_idx = s_opds_srv;
            strlcpy(job->query, picco_opds_get_server(s_opds_srv)->url, sizeof(job->query));
            start_opds_job(job, "Loading catalog...");
        }
        break;
    case HI_APPS_STORE: open_apps_store(); break;   /* installed first, Get more below */
    case HI_UPDATES:
        s_updates_return = HUB_HOME;
        s_upd_ver_off = 0;
        picco_update_check_start();
        enter_page(HUB_UPDATES);
        break;
    case HI_FACE:
        s_pet_return = HUB_HOME;
        s_scene_xp_mask = 0;   /* new visit: worlds can XP again */
        pet_load();
        enter_page(HUB_PET);
        break;
    case HI_SEARCH: open_keyboard(KB_LIBRARY_SEARCH, HUB_HOME); break;
    case HI_COMICS:
        open_comics();   /* standalone xkcd doomscroll */
        break;
    case HI_REDDIT:
        s_reddit_return = HUB_HOME;
        s_reddit_pick = true;
        enter_page(HUB_REDDIT);
        break;
    case HI_ASKREDDIT: open_reddit(PICCO_REDDIT_ASK); break;
    case HI_TIMER: open_pomo(); break; /* r/pics removed (Harry) */
    case HI_WEATHER: {
        /* Vancouver weather app (built-in weather.json, GAS ->
         * Open-Meteo, cached fallback in store text). */
        scan_apps();
        int want = -1;
        for (int i = 0; i < s_app_count; i++) {
            const char *base = strrchr(s_apps[i].path, '/');
            if (base && strcmp(base + 1, "weather.json") == 0) {
                want = i;
                break;
            }
            if (want < 0 && strcmp(s_apps[i].type, "weather") == 0)
                want = i;
        }
        if (want < 0)
            toast("Weather app missing - open Apps once");
        else
            open_app(want);   /* damaged toasts for itself */
        break;
    }
    case HI_CONNECT: s_connect_focus = 0; enter_page(HUB_CONNECT); break;
    case HI_SYNC: open_sync_page(); break;
    case HI_LIGHT: enter_page(HUB_FRONTLIGHT); break;
    case HI_SETTINGS: s_set_focus = 0; s_anim_pack_count = -1; enter_page(HUB_SETTINGS); break;
    case HI_SLEEP: begin_sleep(); break;
    default: break;
    }
}

/* Long-press a Home tile = its shortcut, with a tooltip toast
 * naming it (Harry: long-press everywhere, consistent). */
static void tile_long_press(int idx)
{
    s_home_focus = idx;
    switch (idx) {
    case HI_DASH_NEWS:
        open_dash_news(false);
        news_2min_enter();
        break;
    case HI_CONTINUE:
    case HI_BOOKS:
    case HI_MANGA:
        toast("Favorites + Recent");
        open_recent_favorites();
        break;
    case HI_FAV_RECENT:
        toast("Continue");
        activate_tile(HI_CONTINUE);
        break;
    case HI_CATALOG:
        toast("MangaDex");
        activate_tile(HI_MANGADEX);
        break;
    case HI_MANGADEX:
        toast("Catalog");
        activate_tile(HI_CATALOG);
        break;
    case HI_REDDIT:
        toast("AskReddit");
        activate_tile(HI_ASKREDDIT);
        break;
    case HI_ASKREDDIT:
        toast("Reddit");
        activate_tile(HI_REDDIT);
        break;
    case HI_TIMER:
        s_timer_mode = 1;   /* Stopwatch tab */
        toast("Stopwatch");
        open_pomo();
        break;
    case HI_APPS_STORE:
    case HI_SEARCH:
        toast(idx == HI_SEARCH ? "Favorites + Recent" : "Search");
        if (idx == HI_SEARCH) open_recent_favorites();
        else open_keyboard(KB_LIBRARY_SEARCH, HUB_HOME);
        break;
    case HI_SYNC:
        toast("Sync now");
        start_sync_toast("Syncing");
        request_draw();
        break;
    case HI_SETTINGS:
    case HI_LIGHT:
        toast("Control Center");
        if (!s_quick) quick_toggle();
        request_draw();
        break;
    case HI_SLEEP:
        toast("Hold Power on lock screen to edit it");
        request_draw();
        break;
    default: {
        char msg[72];
        snprintf(msg, sizeof(msg), "%.40s - tap to open",
                 (idx >= 0 && idx < HI_COUNT) ? HOME_LABELS[idx] : "Tile");
        toast(msg);
        request_draw();
        break;
    }
    }
}

static void on_tile(const freeink::ui::ActionEvent &ev, void *)
{
    int idx = (int)(ev.action - ACT_PICCO_TILE_BASE);
    /* Control Center reuses tile ids: long-press there is a tap. */
    if (ev.longPress && s_page == HUB_HOME && !s_quick)
        tile_long_press(idx);
    else
        activate_tile(idx);
}

static void open_list_item(int idx)
{
    if (idx < 0 || idx >= s_item_count) return;
    /* A read item opened mid-delete-all would be deleted under the
     * reader; the job is batched and quick, so wait it out. */
    if (s_del_job.active) { toast("Deleting... hang on"); return; }
    s_list_focus = idx;
    const picco_item_t &it = s_items[idx];
    if (it.is_dir && s_cur_lib == PICCO_LIB_RECENT) {
        char path[192];
        strlcpy(path, it.path, sizeof(path));
        if (open_document(path, true, -1, true)) return;  /* chapter: resume */
        open_library(strncmp(path, "/sdcard/manga", 13) == 0 ? PICCO_LIB_MANGA : PICCO_LIB_BOOKS, path);
        return;
    }
    if (it.is_dir && s_cur_lib != PICCO_LIB_MANGA) {
        open_library(s_cur_lib, it.path);
        return;
    }
    char path[192];
    strlcpy(path, it.path, sizeof(path));
    if (open_document(path, it.is_dir, -1, true)) return;  /* resume .mpos */
    if (it.is_dir) {   /* a series folder: its chapters are folders, so browse into it */
        if (s_cur_lib == PICCO_LIB_MANGA) series_mark_seen(path);
        open_library(s_cur_lib, path);
        return;
    }
    toast("Couldn't open this one (see the log)");
}

static void on_list_item(const freeink::ui::ActionEvent &ev, void *)
{
    int row = (int)(ev.action - ACT_PICCO_ITEM_BASE);
    if (s_page == HUB_LIST && lane_view()) {
        if (row >= 0 && row < 9 && s_lane_map[row] >= 0)
            open_list_item(s_lane_map[row]);
        return;
    }
    open_list_item(list_visible_idx(s_list_offset + row));
}
static void on_news_item(const freeink::ui::ActionEvent &ev, void *)
{
    int row = (int)(ev.action - ACT_PICCO_NEWS_ITEM_BASE);
    if (s_page == HUB_MUSE_CHAT && s_news_lanes_view) {
        if (row >= 0 && row < 9 && s_news_lane_map[row] >= 0) {
            s_news_lanes_view = false;
            news_set_page(s_news_lane_map[row]);
        }
        request_draw();
        return;
    }
    if (s_page == HUB_REDDIT && !s_reddit_pick && !s_reddit_detail) {
        reddit_open_detail(row);   /* headline -> full screen */
        return;
    }
    if (s_page == HUB_LIST && s_cur_lib == PICCO_LIB_NEWS) {
        if (row >= 0 && row < 14 && s_news_map[row] >= 0)
            open_list_item(s_news_map[row]);
        return;
    }
    if (s_page == HUB_LIST && compact_view()) {
        open_list_item(list_visible_idx(s_list_offset + row));
        return;
    }
    open_list_item(row);
}

/* Refresh on Books/Manga: rescan the folder being shown. Guarded: the
 * computer owns the card in USB drive mode (a rescan would list an
 * empty shelf), and a running sync is still writing .part files. */
static void library_refresh(void)
{
    if (s_page != HUB_LIST || (s_cur_lib != PICCO_LIB_BOOKS && s_cur_lib != PICCO_LIB_MANGA)) return;
    if (picco_usbdrive_state() != PICCO_USBDRIVE_OFF) {
        toast("USB drive is on: eject it first");
        return;
    }
    if (s_del_job.active) { toast("Deleting... hang on"); return; }
    picco_sync_status_t sy = {};
    picco_sync_get_status(&sy);
    if (sy.running) {
        toast("Syncing: wait for it to finish");
        return;
    }
    clear_thumbs();
    memset(s_item_fav, 0, sizeof(s_item_fav));
    s_del_armed = -1;   /* relist: the armed row is a different book now */
    s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
    manga_compute_read_states();
    list_clamp_after_relist();
    refresh_counts();
    char msg[48];
    snprintf(msg, sizeof(msg), "Refreshed: %d item%s", s_item_count, s_item_count == 1 ? "" : "s");
    toast(msg);
    request_draw();
}

/* Download on Books/Manga: sync now, staying on the shelf; the tick
 * rescans the list when the sync finishes. Same guards, said plainly
 * (picco_sync_start also refuses, but one toast covers both causes). */
static void library_download(void)
{
    /* Awake download = the tapped/focused item only (Harry), never
     * a full library sync: a book file, or a manga series/chapter
     * folder. Full sync lives on sleep quiet wakes + Sync page. */
    if (picco_usbdrive_state() != PICCO_USBDRIVE_OFF) {
        toast("USB drive is on: eject it first");
        return;
    }
    picco_sync_status_t sy = {};
    picco_sync_get_status(&sy);
    if (sy.running) {   /* Download button is Stop while running */
        picco_sync_stop();
        toast("Stopping sync...");
        request_draw();
        return;
    }
    if (s_del_job.active) { toast("Deleting... hang on"); return; }
    if (!picco_sync_configured()) { toast("Drive not linked yet"); return; }
    const char *path = nullptr;
    if (s_list_focus >= 0 && s_list_focus < s_item_count)
        path = s_items[s_list_focus].path;
    if (!path || !path[0]) { toast("Tap a book or series first"); return; }
    const char *rel = path;
    if (strncmp(rel, "/sdcard/", 8) == 0) rel += 8;
    char prefix[192];
    strlcpy(prefix, rel, sizeof(prefix));
    if (heavy_gate("Sync") && picco_sync_start_item(prefix) == ESP_OK)
        toast("Downloading this item...");
    else if (heavy_busy_what()) { /* gate already toasted */ }
    else toast("Download already running");
    request_draw();
}

/* OK on the keyboard (tap or side-button Select). Trim once, refuse
 * blank/invalid input in place with a reason -- empty OK used to
 * silently leave the page for most targets, spaces-only text was
 * sent as a question/search, and a busy downstream dropped the
 * typed text without a word. The draft clears only on success. */
static void kb_submit(void)
{
    picco_kb_trim(s_kb_buf);
    kb_reattach();
    if (s_kb_target == KB_LIBRARY_SEARCH) search_filter_live();
    if (picco_kb_blank(s_kb_buf)) {
        toast(s_kb_target == KB_LIBRARY_SEARCH ? "Type a title first" :
              s_kb_target == KB_SOURCE_URL ? "Type the link first" :
              s_kb_target == KB_REDDIT_SUB ? "Type a subreddit first" :
              (s_kb_target == KB_AI_ASK || s_kb_target == KB_AI_APP ||
               s_kb_target == KB_AI_FOLLOW || s_kb_target == KB_MUSE_PROMPT)
                  ? "Type a question first" : "Type something first");
        request_draw();
        return;
    }
    switch (s_kb_target) {
    case KB_AI_ASK: case KB_AI_APP: case KB_AI_FOLLOW:
        /* A real question already thinking would drop this one
         * (the quiet suggestions job queues instead, in
         * assist_send): stay and keep the text. */
        if (picco_ai_busy() && !picco_ai_suggest_pending()) {
            toast("One moment: still thinking");
            request_draw();
            return;
        }
        if (!assist_send(s_kb_target == KB_AI_APP ? "app" :
                         s_kb_target == KB_AI_FOLLOW ? "follow" : "ask",
                         s_kb_buf)) {
            /* Refused (heavy busy / OOM / unconfigured): keep the
             * typed question and stay here to retry with OK. */
            kb_save_draft();
            request_draw();
            return;
        }
        kb_clear_draft();
        enter_page(HUB_ASSIST);
        break;
    case KB_SOURCE_URL:
        if (picco_kb_has_space(s_kb_buf)) {
            toast("Links have no spaces - check it");
            request_draw();
            return;
        }
        if (picco_sources_add_start(s_kb_buf) != ESP_OK) {
            kb_save_draft();
            picco_sources_status_t ss = {};
            picco_sources_get_status(&ss);
            toast(ss.msg[0] ? ss.msg : "Busy - your link is kept, try OK again");
            request_draw();
            return;
        }
        kb_clear_draft();
        enter_page(HUB_SYNC);
        break;
    case KB_MUSE_PROMPT: {
        s_news_mode = false;
        s_news_page = 0;
        s_news_offsets[0] = 0;
        if (picco_muse_send_text(s_kb_buf) == ESP_OK) kb_clear_draft();
        else {
            kb_save_draft();   /* reopen Type to resend, not retype */
            toast("dash is busy - question kept, tap Type to resend");
        }
        enter_page(HUB_MUSE_CHAT);
        break;
    }
    case KB_LIBRARY_SEARCH:
        kb_clear_draft();
        open_search_results(s_kb_buf);
        break;
    case KB_MANGADEX_SEARCH: {
        if (s_md_busy) { toast("Still loading"); request_draw(); return; }
        auto *job = new MdJob{};
        job->chapters = false;
        strlcpy(job->query, s_kb_buf, sizeof(job->query));
        kb_clear_draft();
        enter_page(HUB_MANGADEX);
        start_md_job(job, "Searching MangaDex...");
        break;
    }
    case KB_REDDIT_SUB: {
        if (s_reddit_busy) { toast("Still loading"); request_draw(); return; }
        char nm[24];
        if (!picco_kb_subreddit(s_kb_buf, nm, sizeof(nm))) {
            toast("Letters, numbers, _ only (2-21)");
            request_draw();
            return;
        }
        strlcpy(s_reddit_custom, nm, sizeof(s_reddit_custom));
        s_reddit_cat = REDDIT_CAT_CUSTOM;
        s_reddit_count = 0; s_reddit_at = 0; s_reddit_sub = 0;
        s_reddit_detail = false; s_reddit_list_page = 0;
        kb_clear_draft();
        open_reddit(PICCO_REDDIT_ASK);
        break;
    }
    case KB_REDDIT_SEARCH:
        if (s_reddit_busy) { toast("Still loading"); request_draw(); return; }
        strlcpy(s_reddit_search_query, s_kb_buf,
                sizeof(s_reddit_search_query));
        s_reddit_pick = true;
        s_reddit_show_results = true;
        kb_clear_draft();
        enter_page(HUB_REDDIT);
        start_reddit_search(s_reddit_search_query);
        break;
    case KB_OPDS_SEARCH: {
        if (s_opds_busy) { toast("Still loading"); request_draw(); return; }
        auto *job = new OpdsJob{};
        job->is_search = true;
        job->srv_idx = s_opds_srv;
        strlcpy(job->query, s_kb_buf, sizeof(job->query));
        kb_clear_draft();
        enter_page(HUB_OPDS);
        start_opds_job(job, "Searching catalog...");
        break;
    }
    default:
        enter_page(s_kb_return);
        break;
    }
}

static void on_action(const freeink::ui::ActionEvent &ev, void *)
{
    uint8_t bri = 0, warm = 0;
    picco_frontlight_get(&bri, &warm);

    switch (ev.action) {
    case ACT_PICCO_NEWS_LANES:
        s_news_2min = false;
        s_news_lanes_view = !s_news_lanes_view;
        if (s_news_lanes_view) s_news_lane_offset = 0;
        request_draw();
        break;
    case ACT_PICCO_NEWS_2MIN:
        if (s_news_2min) news_2min_exit("2-minute off");
        else news_2min_enter();
        break;
    case (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + 0):
    case (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + 1):
    case (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + 2):
    case (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + 3):
        s_news_topic_filter = (int)(ev.action - ACT_PICCO_NEWS_CHIP_BASE);
        s_news_lane_offset = 0;
        request_draw();
        break;
    case ACT_PICCO_NEWS_CLEAR_READ: {
        if (s_page == HUB_MUSE_CHAT && s_news_lanes_view) {
            int64_t now2 = esp_timer_get_time();
            if (now2 >= s_del_read_armed_until_us) {
                s_del_read_armed_until_us = now2 + 4000000;
                toast("Tap again to delete all read");
                request_draw();
                break;
            }
            s_del_read_armed_until_us = 0;
            news_delete_all_read();
            break;
        }
        /* Delete-all-read (news and manga): manual only, two taps,
         * then batched from hub_tick with progress. The old path
         * deleted up to 96 trees synchronously on the UI task with
         * an 18 KB paths array on its stack -- Harry: crashed. */
        if (s_del_job.active) { toast("Deleting... hang on"); break; }
        int64_t now = esp_timer_get_time();
        if (now >= s_del_read_armed_until_us) {
            s_del_read_armed_until_us = now + 4000000;
            toast("Tap again to delete all read");
            request_draw();
            break;
        }
        s_del_read_armed_until_us = 0;
        if (!s_del_job.paths)
            s_del_job.paths = (char (*)[192])heap_caps_calloc(
                PICCO_LIST_MAX, 192, MALLOC_CAP_SPIRAM);
        if (!s_del_job.paths) { toast("No memory to delete safely"); break; }
        s_del_job.n = 0;
        s_del_job.at = 0;
        s_del_job.done = 0;
        s_del_job.kind = (s_page == HUB_LIST && s_cur_lib == PICCO_LIB_BOOKS) ? 2
                       : (s_page == HUB_LIST && manga_lane_view()) ? 1 : 0;
        if (s_del_job.kind != 0) {
            for (int i = 0; i < s_item_count && i < PICCO_LIST_MAX; i++) {
                if (s_item_read[i] != 2) continue;
                strlcpy(s_del_job.paths[s_del_job.n], s_items[i].path, 192);
                s_del_job.dirs[s_del_job.n] = s_items[i].is_dir;
                s_del_job.n++;
            }
        } else {
            s_del_job.n = picco_news_read_paths(s_del_job.paths, PICCO_LIST_MAX);
        }
        if (s_del_job.n == 0) { toast("Nothing read to delete"); break; }
        s_del_job.lib = s_cur_lib;
        strlcpy(s_del_job.dir, s_cur_dir, sizeof(s_del_job.dir));
        /* Continue mustn't point at (or into) a queued deletion. */
        if (s_doc_path[0]) {
            for (int i = 0; i < s_del_job.n; i++) {
                size_t pl = strlen(s_del_job.paths[i]);
                if (strncmp(s_doc_path, s_del_job.paths[i], pl) == 0 &&
                    (s_doc_path[pl] == '\0' || s_doc_path[pl] == '/')) {
                    forget_continue_doc();
                    save_ui_state();
                    break;
                }
            }
        }
        s_del_job.active = true;
        char msg[48];
        snprintf(msg, sizeof(msg), "Deleting %d read item%s...",
                 s_del_job.n, s_del_job.n == 1 ? "" : "s");
        toast(msg);
        request_draw();
        break;
    }
    case ACT_PICCO_PET_FEED:
    case ACT_PICCO_PET_PLAY:
    case ACT_PICCO_PET_NAP:
    case ACT_PICCO_PET_TAP:
        pet_action((int)ev.action);
        break;
    case ACT_PICCO_LIST_PREV:
        if (s_page == HUB_OPDS) {
            s_opds_offset = s_opds_offset >= OPDS_PER_PAGE ? s_opds_offset - OPDS_PER_PAGE : 0;
        } else if (s_page == HUB_MANGADEX) {
            s_md_offset = s_md_offset >= md_per_page() ? s_md_offset - md_per_page() : 0;
        } else if (lane_view() && !compact_view()) {
            s_lane_offset = s_lane_offset >= 9 ? s_lane_offset - 9 : 0;
        } else {
            int per = list_per_page();
            s_list_offset = (s_list_offset >= per) ? (s_list_offset - per) : 0;
        }
        request_draw();
        break;
    case ACT_PICCO_LIST_NEXT:
        if (s_page == HUB_OPDS) {
            if (s_opds_offset + OPDS_PER_PAGE < s_opds_count) s_opds_offset += OPDS_PER_PAGE;
        } else if (s_page == HUB_MANGADEX) {
            int md_count = s_md_chapters_mode ? s_md_chapter_count : s_md_series_count;
            if (s_md_offset + md_per_page() < md_count) s_md_offset += md_per_page();
        } else if (lane_view() && !compact_view()) {
            if (s_lane_offset + 9 < lane_page_count()) s_lane_offset += 9;
        } else {
            int per = list_per_page();
            if (s_list_offset + per < list_page_bound()) s_list_offset += per;
        }
        request_draw();
        break;
    case ACT_PICCO_LIST_FIRST:
        if (s_page == HUB_OPDS) s_opds_offset = 0;
        else if (s_page == HUB_MANGADEX) s_md_offset = 0;
        else if (lane_view() && !compact_view()) s_lane_offset = 0;
        else s_list_offset = 0;
        request_draw();
        break;
    case ACT_PICCO_LIST_LATEST:
        if (s_page == HUB_MANGADEX) {
            int md_count = s_md_chapters_mode ? s_md_chapter_count : s_md_series_count;
            s_md_offset = picco_lib_page_latest(md_count, md_per_page());
        } else if (lane_view() && !compact_view()) {
            s_lane_offset = picco_lib_page_latest(lane_page_count(), 9);
        } else {
            s_list_offset = picco_lib_page_latest(list_page_bound(),
                                                  list_per_page());
        }
        request_draw();
        break;
    case ACT_PICCO_MANGA_SORT: {
        if (s_cur_lib == PICCO_LIB_BOOKS) {
            s_sort = (uint8_t)((s_sort + 1) % PICCO_SORT_COUNT);
            picco_reader_set_sort((picco_sort_t)s_sort);
            bool saved = save_cfg();
            toast(!saved ? "Couldn't save - try again"
                         : s_sort == PICCO_SORT_AZ ? "Books A to Z"
                                                   : "Recent books first");
        } else {
            bool latest = !picco_reader_manga_latest();
            picco_reader_set_manga_latest(latest);
            toast(latest ? "Latest chapters first" : "Earliest chapters first");
        }
        clear_thumbs();
        s_del_armed = -1;   /* reorder: armed index is a different book */
        s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
        manga_compute_read_states();
        s_list_offset = 0;
        s_lane_offset = 0;
        s_list_focus = list_visible_idx(0);
        request_draw();
        break;
    }
    case ACT_PICCO_MANGA_COMPACT:
        if (s_cur_lib == PICCO_LIB_BOOKS) {
            s_books_view = (uint8_t)((s_books_view + 1) % 3);
            static const char *const VN[3] = {"Split: unread | read",
                                              "Compact list", "Cover grid"};
            toast(VN[s_books_view]);
        } else {
            s_manga_compact = !s_manga_compact;
            toast(s_manga_compact ? "Compact list" : "Grid / split view");
        }
        s_list_offset = 0;
        s_lane_offset = 0;
        if (!list_item_visible(s_list_focus))
            s_list_focus = list_visible_idx(0);
        save_ui_state();
        request_draw();
        break;
    case ACT_PICCO_MANGA_HIDE_READ: {
        bool &hide = s_cur_lib == PICCO_LIB_BOOKS ? s_books_hide_read
                                                  : s_manga_hide_read;
        hide = !hide;
        s_lane_offset = 0;
        s_list_offset = 0;
        if (!list_item_visible(s_list_focus))
            s_list_focus = list_visible_idx(0);
        save_ui_state();
        toast(hide ? "Read hidden" : "Split: unread | read");
        request_draw();
        break;
    }
    case ACT_PICCO_READ_PREV:
        apply_key(ev.longPress ? PICCO_KEY_PREV_CHAPTER : PICCO_KEY_UP);
        break;
    case ACT_PICCO_READ_NEXT:
        apply_key(ev.longPress ? PICCO_KEY_NEXT_CHAPTER : PICCO_KEY_DOWN);
        break;
    case ACT_PICCO_READ_TRASH:
        trash_article();
        break;
    case ACT_PICCO_DASH_NEWS:
        toast("Fresh news");
        open_dash_news(false);
        break;
    case ACT_PICCO_NEWS_REFRESH: {
        picco_muse_state_t ms = {};
        picco_muse_get_state(&ms);
        if (ms.busy) {   /* the busy button is Stop now */
            picco_muse_cancel();
            if (s_news_mode) {
                const char *partial =
                    news_body_and_options(picco_muse_reply(), false);
                if (partial[0])
                    s_news_live_seen_hash = picco_news_hash(partial);
                s_news_expect_new = false;
                s_news_adopting = false;
                s_news_append_pending = false;
                s_news_prepend_pending = false;
            }
            toast("Stopped - articles below");
        } else if (ms.failed) {   /* Retry: same prompt, no typing */
            bool retry_prepend = s_news_mode && s_news_retry_prepend &&
                                 !news_themed();
            bool retry_append = s_news_mode && s_news_retry_append;
            if (s_news_mode && !retry_prepend && !retry_append)
                news_begin_new_batch();
            if (retry_prepend) {
                s_news_prepend_pending = true;
                s_news_prepend_jump = true;
                s_news_old_hash = picco_news_hash(s_news_body);
            } else if (retry_append) {
                s_news_append_pending = true;
                s_news_old_hash = picco_news_hash(s_news_body);
            }
            if (picco_muse_retry_last() != ESP_OK) {
                s_news_expect_new = false;
                s_news_prepend_pending = false;
                s_news_append_pending = false;
                if (news_themed())
                    open_dash_prompt(s_news_theme, s_news_theme_prompt);
                else
                    open_dash_news(true);
            } else {
                toast("Retrying...");
            }
        } else if (news_themed()) {
            /* Refresh a Trivia/Adventure/History batch on-theme,
             * not a silent switch to Fresh news. */
            open_dash_prompt(s_news_theme, s_news_theme_prompt);
        } else {
            open_dash_news(true);
        }
        request_draw();
        break;
    }
    default:
        if (ev.action >= ACT_PICCO_NEWS_OPT_BASE && ev.action < ACT_PICCO_NEWS_OPT_BASE + 5) {
            int i = (int)(ev.action - ACT_PICCO_NEWS_OPT_BASE);
            if (s_page == HUB_MANGADEX && !s_md_chapters_mode) { md_preset_tap(10 + i); break; }
            if (s_page == HUB_OPDS) { opds_preset_tap(10 + i); break; }
            if (s_page == HUB_MUSE_CHAT && i < s_news_option_count) {
                picco_muse_state_t ms = {};
                picco_muse_get_state(&ms);
                if (ms.busy) {   /* don't orphan the in-flight reply */
                    toast("dash is fetching - one moment");
                    break;
                }
                toast(s_news_options[i]);
                if (s_news_mode && !news_themed() &&
                    strcmp(s_news_options[i], "New items") == 0) {
                    if (!news_start_prepend(true))
                        toast("dash is busy or offline");
                    request_draw();
                    break;
                }
                if (s_news_mode) news_begin_new_batch();
                else s_news_page = 0;
                s_news_offsets[0] = 0;
                /* Ask-mode option taps are not briefing turns: with
                 * no theme set they passed briefing=true and the
                 * answer overwrote the cached briefing + seen list. */
                if (picco_muse_tap_option(s_news_options[i],
                                          s_news_mode && !news_themed()) != ESP_OK) {
                    s_news_expect_new = false;
                    toast("dash is busy or offline");
                }
                request_draw();
            }
        }
        break;
    case ACT_PICCO_NEWS_PREV:
        if (s_news_lanes_view) {
            s_news_lane_offset -= 9;
            if (s_news_lane_offset < 0) s_news_lane_offset = 0;
            request_draw();
            break;
        }
        if (s_news_page > 0) {
            if (s_news_mode) news_set_page(s_news_page - 1);
            else s_news_page--;
        }
        request_draw();
        break;
    case ACT_PICCO_NEWS_BACK:
        if (!news_go_back()) toast("No previous articles");
        request_draw();
        break;
    case ACT_PICCO_NEWS_LIKE:
        news_thumb(+1);
        break;
    case ACT_PICCO_NEWS_LESS:
        news_thumb(-1);
        break;
    case ACT_PICCO_NEWS_NEXT:
        news_next_action();
        break;
    case ACT_PICCO_MUSE_TYPE:
        s_news_mode = false;
        open_keyboard(KB_MUSE_PROMPT, HUB_MUSE_CHAT);
        break;
    case ACT_PICCO_MUSE_QUICK1:
        open_dash_news(true);
        break;
    case ACT_PICCO_MUSE_QUICK2: {
        char q[192];
        const char *title = picco_reader_is_open()
                                ? picco_reader_title()
                                : "my latest reading list";
        snprintf(q, sizeof(q),
                 "Briefly summarize '%.*s' without major spoilers.",
                 (int)picco_news_utf8_fit(title, 120), title);
        if (picco_muse_send_text(q) != ESP_OK)
            toast("dash is busy - try again in a bit");
        else
            s_news_mode = false;
        request_draw();
        break;
    }
    case ACT_PICCO_OPDS_SRV_NEXT:
        if (s_opds_busy) { toast("Still loading"); request_draw(); break; }
        if (picco_opds_server_count() > 0) {
            int next = (s_opds_srv + 1) % picco_opds_server_count();
            auto *job = new OpdsJob{};
            job->srv_idx = next;
            strlcpy(job->query, picco_opds_get_server(next)->url, sizeof(job->query));
            if (start_opds_job(job, "Loading catalog..."))
                s_opds_srv = next;   /* refused: keep label with its list */
        }
        break;
    case ACT_PICCO_MD_OPEN:
        if (s_page == HUB_MANGADEX) go_back();   /* "< Results" */
        else enter_page(HUB_MANGADEX);
        break;
    case ACT_PICCO_OPDS_SEARCH:
        if (s_page == HUB_LIST && (s_cur_lib == PICCO_LIB_MANGA || s_cur_lib == PICCO_LIB_BOOKS)) {
            open_keyboard(KB_LIBRARY_SEARCH, HUB_LIST);   /* manga menu */
        } else if (s_page == HUB_MANGADEX) {
            if (md_cancel_if_downloading()) break;   /* the Cancel slot */
            if (s_md_busy) toast("Still loading");
            else open_keyboard(KB_MANGADEX_SEARCH, HUB_MANGADEX);
        } else if (s_opds_busy) {
            toast("Still loading");
            request_draw();
        } else {
            open_keyboard(KB_OPDS_SEARCH, HUB_OPDS);
        }
        break;
    case ACT_PICCO_APPS_PREV:
        if (s_apps_page > 0) { s_apps_page--; s_apps_focus = s_apps_page * APPS_PER_PAGE; request_draw(); }
        break;
    case ACT_PICCO_APPS_NEXT:
        if ((s_apps_page + 1) * APPS_PER_PAGE < s_app_count) { s_apps_page++; s_apps_focus = s_apps_page * APPS_PER_PAGE; request_draw(); }
        break;
    case ACT_PICCO_SYNC_NOW:   /* Sync page row, or Download on Books/Manga */
        if (s_page == HUB_LIST) library_download();
        else activate_sync_item(0);
        break;
    case ACT_PICCO_LIB_REFRESH:
        library_refresh();
        break;
    case ACT_PICCO_SYNC_AUTO:
        activate_sync_item(1);
        break;
    case ACT_PICCO_UPLOAD:
        if (picco_upload_running()) {
            picco_upload_stop();
            toast("Phone upload off");
        } else if (!picco_sd_mounted()) {
            toast(picco_sd_unavailable_toast(picco_sd_state_now()));
        } else if (!wifi_online(nullptr, 0)) {
            toast("Connect Wi-Fi first");
        } else if (!picco_upload_start()) {
            toast("Phone upload couldn't start");
        }
        request_draw();
        break;
    case ACT_PICCO_SRC_SIGNIN:
        activate_sync_item(2);
        break;
    case ACT_PICCO_SRC_PREV:
        s_src_offset = s_src_offset >= SRC_PER_PAGE ? s_src_offset - SRC_PER_PAGE : 0;
        request_draw();
        break;
    case ACT_PICCO_SRC_NEXT:
        if (s_src_offset + SRC_PER_PAGE <= picco_sources_count()) s_src_offset += SRC_PER_PAGE;
        request_draw();
        break;
    case ACT_PICCO_FL_BRI_DEC: {
        uint8_t shown = frontlight_shown_bri(bri);
        frontlight_user_set(shown >= 10 ? (uint8_t)(shown - 10) : 0, warm, true);
        request_draw();
        break;
    }
    case ACT_PICCO_FL_BRI_INC: {
        uint8_t shown = frontlight_shown_bri(bri);
        frontlight_user_set(shown <= 90 ? (uint8_t)(shown + 10) : 100, warm, true);
        request_draw();
        break;
    }
    case ACT_PICCO_FL_WARM_DEC:
        frontlight_user_set(bri, warm >= 10 ? (uint8_t)(warm - 10) : 0, false);
        request_draw();
        break;
    case ACT_PICCO_FL_WARM_INC:
        frontlight_user_set(bri, warm <= 90 ? (uint8_t)(warm + 10) : 100, false);
        request_draw();
        break;
    case ACT_PICCO_KB_KEY: {
        bool typed = s_kb_entry.key(ev.value, ev.longPress);
        if (!typed && strlen(s_kb_buf) >= kb_limit(s_kb_target))
            toast("Full - OK to send, or delete some");
        if (s_kb_target == KB_LIBRARY_SEARCH) search_filter_live();
        ESP_LOGI("picco.hub", "key %d%s -> %s (%u chars)", ev.value, ev.longPress ? " (long)" : "",
                 typed ? "typed" : "nothing", (unsigned)strlen(s_kb_buf));
        request_draw();
        break;
    }
    case ACT_PICCO_KB_SHIFT:
        s_kb_entry.shift();
        request_draw();
        break;
    case ACT_PICCO_KB_MODE:
        s_kb_entry.mode();
        request_draw();
        break;
    case ACT_PICCO_KB_DEL:
        s_kb_entry.backspace();
        if (s_kb_target == KB_LIBRARY_SEARCH) search_filter_live();
        request_draw();
        break;
    case ACT_PICCO_KB_LANG:
        /* Only the English layout is wired up: say so instead of a
         * dead key that looks broken. */
        s_kb_entry.layout = freeink::ui::KeyboardLayoutId::QwertyEn;
        toast("English keyboard");
        request_draw();
        break;
    case ACT_PICCO_KB_OK:
        kb_submit();
        break;
    }
}

static void on_opds_row(const freeink::ui::ActionEvent &ev, void *)
{
    int idx = (int)(ev.action - ACT_PICCO_OPDS_ROW_BASE);
    if (s_page == HUB_MANGADEX) {
        /* MangaDex rows reuse these actions (handler headroom). Stale
         * hit regions from the pre-fetch frame land here too, so the
         * busy check comes first. */
        if (s_md_busy || idx < 0 || idx >= md_per_page()) return;
        int at = s_md_offset + idx;
        if (s_md_chapters_mode) {
            if (at >= s_md_chapter_count) return;
            const picco_md_chapter_t &c = s_md_chapters[at];
            if (c.external || c.pages == 0) {
                strlcpy(s_md_status, "External chapter - not downloadable",
                        sizeof(s_md_status));
                request_draw();
                return;
            }
            if (!picco_sd_mounted() ||
                picco_usbdrive_state() != PICCO_USBDRIVE_OFF) {
                strlcpy(s_md_status,
                        picco_usbdrive_state() != PICCO_USBDRIVE_OFF
                            ? "USB drive is on - eject it before downloading"
                            : "Insert a microSD card to download",
                        sizeof(s_md_status));
                request_draw();
                return;
            }
            picco_sync_status_t sync_st = {};
            picco_sync_get_status(&sync_st);
            if (sync_st.running) {
                strlcpy(s_md_status, "Sync is running - download after it",
                        sizeof(s_md_status));
                request_draw();
                return;
            }
            auto *job = new MdJob{};
            job->download = true;
            job->chapter = c;   /* copy: the list may refetch later */
            strlcpy(job->series_title, s_md_series_title,
                    sizeof(job->series_title));
            if (!c.chapter[0])
                strlcpy(s_md_dl_label, "Oneshot", sizeof(s_md_dl_label));
            else if (c.volume[0])
                snprintf(s_md_dl_label, sizeof(s_md_dl_label),
                         "Vol.%s Ch.%s", c.volume, c.chapter);
            else
                snprintf(s_md_dl_label, sizeof(s_md_dl_label),
                         "Ch.%s", c.chapter);
            char msg[96];
            snprintf(msg, sizeof(msg), "Downloading %.40s...", s_md_dl_label);
            start_md_job(job, msg);
            return;
        }
        if (at >= s_md_series_count) return;
        auto *job = new MdJob{};
        job->chapters = true;
        strlcpy(job->series_id, s_md_series[at].id, sizeof(job->series_id));
        strlcpy(job->series_title, s_md_series[at].title,
                sizeof(job->series_title));
        s_md_series_offset = s_md_offset;
        start_md_job(job, "Loading English chapters...");
        return;
    }
    if (s_opds_busy) { toast("Still loading"); request_draw(); return; }
    idx += s_opds_offset;
    if (idx < 0 || idx >= s_opds_count) return;
    auto *job = new OpdsJob{};
    job->srv_idx = s_opds_srv;
    if (s_opds_entries[idx].is_download &&
        (!picco_sd_mounted() ||
         picco_usbdrive_state() != PICCO_USBDRIVE_OFF)) {
        delete job;
        strlcpy(s_opds_status,
                picco_usbdrive_state() != PICCO_USBDRIVE_OFF
                    ? "USB drive is on - eject it before downloading"
                    : "Insert a microSD card to download",
                sizeof(s_opds_status));
        request_draw();
        return;
    }
    if (s_opds_entries[idx].is_download) {
        job->is_download = true;
        job->entry = s_opds_entries[idx];
        start_opds_job(job, "Downloading to microSD...");
    } else {
        strlcpy(job->query, s_opds_entries[idx].href, sizeof(job->query));
        start_opds_job(job, "Opening section...");
    }
}

}  // namespace

bool picco_hub_wants_drag(void) { return hub_wants_drag_impl(); }
void picco_hub_note_tap(int x, int y) { s_last_tap_x = x; s_last_tap_y = y; }
void picco_hub_drag(int x, int y, bool down) { hub_drag_impl(x, y, down); }

void picco_hub_setup(App &app)
{
    {
        char ver[48];
        current_version_display(ver, sizeof(ver));
        ESP_LOGI("picco.hub", "Picco version %s (full %s)", ver,
                 esp_app_get_description()->version);
    }
    if (!s_items)
        s_items = (picco_item_t *)heap_caps_calloc(PICCO_LIST_MAX, sizeof(picco_item_t), MALLOC_CAP_SPIRAM);
    if (!s_opds_entries)
        s_opds_entries = (picco_opds_entry_t *)heap_caps_calloc(PICCO_OPDS_MAX_ENTRIES, sizeof(picco_opds_entry_t), MALLOC_CAP_SPIRAM);
    if (!s_opds_scratch)
        s_opds_scratch = (picco_opds_entry_t *)heap_caps_calloc(PICCO_OPDS_MAX_ENTRIES, sizeof(picco_opds_entry_t), MALLOC_CAP_SPIRAM);
    /* 16 deep: rapid side presses during a refresh (Tetris especially)
     * used to overflow 8 and vanish silently. */
    if (!s_key_q) s_key_q = xQueueCreate(16, sizeof(uint8_t));
    /* Boot-loop guard first: count this start-up before anything that
     * could crash (SD/JSON parsing included), and skip the automatic
     * machinery in safe mode. NVS is already up (muse_settings). */
    const bool safe = picco_safemode_boot_check();
    picco_sync_load_config();
    picco_opds_init();
    if (!safe) {
        picco_sources_load_cache();
        picco_sources_apply_catalogs();
    }
    s_last_slide_sw = picco_slide_switch_on();
    picco_slide_debounce_feed(&s_slide_debounce, s_last_slide_sw,
                              esp_timer_get_time());   /* prime */
    picco_logs_init();
    picco_update_boot_check();   /* a new build on trial: count this start-up, or roll back */
    if (!safe) {
        import_sd_token();
        ensure_builtin_apps();   /* no mini-apps in safe mode */
        keep_built_in_muse_token();
    }
    load_cfg();
    apply_cfg();
    if (safe) {
        uint8_t bri = 0, warm = 50;
        picco_frontlight_get(&bri, &warm);
        /* Readable in safe mode WITHOUT overwriting Harry's saved
         * level: temp-apply only, and only if saved is too dim. */
        if (bri < 30) picco_frontlight_apply_temp(50, warm);
    } else {
        load_ui_state();
        /* Quiet timer wakes stay dark (board init already applied 0);
         * re-lighting here would burn the frontlight through every
         * hourly sync/OTA. The loop-guard branch below re-applies if
         * this turns into a normal interactive start after all. */
        if (!(esp_sleep_get_wakeup_causes() & (1u << ESP_SLEEP_WAKEUP_TIMER)))
            apply_light_switch(s_last_slide_sw);
        refresh_counts();
    }

    {
        nvs_handle_t h;
        if (nvs_open("picco_ui", NVS_READONLY, &h) == ESP_OK) {
            int16_t st = 0;
            nvs_get_i16(h, "streak", &st);
            nvs_get_u32(h, "lastday", &s_last_read_day);
            s_streak = st > 0 ? st : 0;
            uint32_t ld = s_last_read_day;   /* drop corrupt/implausible stored day */
            if (ld && (ld < 20250101u || ld > 21001231u || (ld / 100) % 100 < 1 ||
                       (ld / 100) % 100 > 12 || ld % 100 < 1 || ld % 100 > 31)) {
                s_last_read_day = 0;
                s_streak = 0;
            }
            nvs_close(h);
        }
    }
    /* Timer wakes come at most every 30 minutes: several within two minutes are a
     * loop (a timer left armed), so start normally instead of sleeping again. */
    static RTC_NOINIT_ATTR uint32_t s_twake_magic, s_twake_count;
    static RTC_NOINIT_ATTR int64_t s_twake_first_us;
    bool timer_wake = (esp_sleep_get_wakeup_causes() &
                       (1u << ESP_SLEEP_WAKEUP_TIMER)) != 0;
    if (timer_wake) {
        int64_t now_us = (int64_t)time(nullptr) * 1000000LL;   /* system time carries on through deep sleep */
        if (s_twake_magic != 0x7A3E5EEDu || now_us - s_twake_first_us > 120000000LL || now_us < s_twake_first_us) {
            s_twake_magic = 0x7A3E5EEDu;
            s_twake_first_us = now_us;
            s_twake_count = 0;
        }
        if (++s_twake_count > 3) {
            ESP_LOGW("picco.hub", "%u timer wakes in 2 minutes: starting normally", (unsigned)s_twake_count);
            s_twake_magic = 0;
            timer_wake = false;
            /* Interactive start after all: the light was left dark for the
             * quiet wake, so apply the slide switch now (safe mode already
             * set its own moderate level above). */
            if (!safe) apply_light_switch(s_last_slide_sw);
        }
    } else {
        s_twake_magic = 0;
    }
    if (safe) timer_wake = false;   /* no quiet sync/update wake in safe mode: show the page */
    if (timer_wake) {
        muse_power_t pw = muse_state_power();
        ESP_LOGI("picco.hub", "timer wake: battery %d%% %dmV %s",
                 pw.battery_pct, pw.battery_mv,
                 (pw.usb || pw.charging) ? "plugged" : "unplugged");
        s_living_wake = true;   /* the sleep timer: sync and/or dash's next card, then back to sleep */
        s_page = HUB_SLEEP;
        s_sleep_ticks = 0;
        if (s_cfg.sleep == 3 || s_cfg.sleep == 4) lock_sleep_arm();
        picco_eink_force_clean_next();
        app.on(ACT_PICCO_BACK, on_back);
        return;
    }

    /* Boot (or deep-sleep wake) animation, then the screen you left.
     * Safe mode skips the animation and lands on its escape page. */
    s_waking = esp_sleep_get_wakeup_causes() != 0;
    s_boot_frames = s_waking ? 5 : 6;
    s_boot_frame = 0;
    s_page = safe ? HUB_SAFE : HUB_BOOT;
    if (safe) picco_eink_force_clean_next();

    app.on(ACT_PICCO_BACK, on_back);
    app.on(ACT_PICCO_HOME, on_home);
    app.on(ACT_PICCO_ASSIST, on_assist);
    for (int i = 0; i < HI_COUNT; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + i), on_tile);
    for (int i = 0; i < 4; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_CONN_BASE + i), on_connect);
    for (int i = 0; i < 8; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_UPD_BASE + i), on_updates);
    for (int i = 0; i < SAFE_ROWS; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_SAFE_BASE + i), on_safe);
    for (int i = 0; i < SET_ROWS; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_SET_BASE + i), on_setting);
    for (int i = 0; i < 11; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_ROW_BASE + i), on_row);
    for (int i = 0; i < APPS_PER_PAGE; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_APP_GRID_BASE + i), on_app_grid);
    for (int i = 0; i < 10; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_ITEM_BASE + i), on_list_item);
    for (int i = 0; i < 48; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_NEWS_ITEM_BASE + i), on_news_item);
    for (int i = 0; i < 9; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_DEL_BASE + i), on_trash_tile);
    for (int i = 0; i <= 10; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_RMENU_BASE + i), on_reader_menu);
    for (int i = 0; i <= 34; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_APPX_BASE + i), on_app_extra);
    for (int i = 0; i < SLIDER_STEPS; ++i) {
        app.on((freeink::ui::ActionId)(ACT_PICCO_FL_BRI_BASE + i), on_slider);
        app.on((freeink::ui::ActionId)(ACT_PICCO_FL_WARM_BASE + i), on_slider);
    }
    for (int i = 0; i < 8; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_OPDS_ROW_BASE + i), on_opds_row);
    for (int i = 0; i < SRC_PER_PAGE; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_SRC_BASE + i), on_sync_row);
    for (int i = 0; i < SRC_PER_PAGE; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_SRC_FAV_BASE + i), on_sync_fav);
    for (int i = 0; i < 40; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_MANGA_SLIDER_BASE + i), on_manga_slider);

    const freeink::ui::ActionId acts[] = {
        ACT_PICCO_LIST_PREV, ACT_PICCO_LIST_NEXT, ACT_PICCO_LIST_FIRST, ACT_PICCO_LIST_LATEST,
        ACT_PICCO_MANGA_SORT, ACT_PICCO_MANGA_HIDE_READ, ACT_PICCO_MANGA_COMPACT,
        ACT_PICCO_READ_PREV, ACT_PICCO_READ_NEXT, ACT_PICCO_READ_TRASH,
        ACT_PICCO_MUSE_TYPE, ACT_PICCO_MUSE_QUICK1, ACT_PICCO_MUSE_QUICK2,
        ACT_PICCO_NEWS_CLEAR_READ,
        ACT_PICCO_PET_FEED, ACT_PICCO_PET_PLAY, ACT_PICCO_PET_NAP, ACT_PICCO_PET_TAP,
        ACT_PICCO_DASH_NEWS, ACT_PICCO_NEWS_PREV, ACT_PICCO_NEWS_NEXT, ACT_PICCO_NEWS_REFRESH,
        ACT_PICCO_NEWS_BACK, ACT_PICCO_NEWS_LIKE, ACT_PICCO_NEWS_LESS,
        ACT_PICCO_NEWS_LANES, ACT_PICCO_NEWS_2MIN,
        (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + 0),
        (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + 1),
        (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + 2),
        (freeink::ui::ActionId)(ACT_PICCO_NEWS_CHIP_BASE + 3),
        (freeink::ui::ActionId)(ACT_PICCO_NEWS_OPT_BASE + 0), (freeink::ui::ActionId)(ACT_PICCO_NEWS_OPT_BASE + 1),
        (freeink::ui::ActionId)(ACT_PICCO_NEWS_OPT_BASE + 2), (freeink::ui::ActionId)(ACT_PICCO_NEWS_OPT_BASE + 3),
        (freeink::ui::ActionId)(ACT_PICCO_NEWS_OPT_BASE + 4),
        ACT_PICCO_OPDS_SRV_NEXT, ACT_PICCO_OPDS_SEARCH, ACT_PICCO_MD_OPEN,
        ACT_PICCO_SYNC_NOW, ACT_PICCO_LIB_REFRESH, ACT_PICCO_SYNC_AUTO, ACT_PICCO_UPLOAD, ACT_PICCO_SRC_SIGNIN,
        ACT_PICCO_SRC_PREV, ACT_PICCO_SRC_NEXT,
        ACT_PICCO_FL_BRI_DEC, ACT_PICCO_FL_BRI_INC, ACT_PICCO_FL_WARM_DEC, ACT_PICCO_FL_WARM_INC,
        ACT_PICCO_KB_KEY, ACT_PICCO_KB_SHIFT, ACT_PICCO_KB_MODE, ACT_PICCO_APPS_PREV, ACT_PICCO_APPS_NEXT,
        ACT_PICCO_KB_DEL, ACT_PICCO_KB_OK, ACT_PICCO_KB_LANG,
    };
    for (auto a : acts) app.on(a, on_action);
    /* Handler-headroom guard: FreeInkApp silently drops registrations
     * past MaxHandlers (the 2026-12-17 dead-buttons bug). Count every
     * registration above plus the face (3) and Settings (33) and fail
     * the build before headroom runs out. Keep in sync with the loops
     * above; the runtime overflow check below catches drift. */
    constexpr int kHubHandlers =
        3 + HI_COUNT + 4 + 8 + SAFE_ROWS + SET_ROWS + 11 + 12 + 11 + 48 +
        9 + 10 + 35 + 2 * SLIDER_STEPS + 8 + 2 * SRC_PER_PAGE + 40 +
        (int)(sizeof(acts) / sizeof(acts[0]));
    constexpr int kTotalHandlers = kHubHandlers + 3 + 33;
    static_assert(kTotalHandlers <= 416 - 4,
                  "handler headroom: raise FreeInkApp MaxHandlers or reuse ids");
    if (app.handlerOverflowed())
        ESP_LOGE("picco.hub", "HANDLER OVERFLOW: buttons will be dead (%d planned)",
                 kTotalHandlers);
    else
        ESP_LOGI("picco.hub", "handlers: %d/416", kTotalHandlers);
}

void picco_hub_screen(Screen &screen)
{
    struct ToastAfter {   /* draw the toast over whatever the page drew */
        Screen &sc;
        ~ToastAfter() {
            /* Page-turn animation: corner fold, partial refresh. */
            int fold = picco_qol_turn_fold(s_turn_frame);
            if (fold > 0 && (s_page == HUB_TEXT_READ || s_page == HUB_MANGA_READ)) {
                auto &t = sc.frame().target();
                int x0 = s_turn_dir > 0 ? g_w - fold : 0;
                for (int i = 0; i < fold; i += 6) {
                    int w = s_turn_dir > 0 ? fold - i : i;
                    t.fill(Rect{(int16_t)(s_turn_dir > 0 ? g_w - w : 0),
                                (int16_t)(g_h - 64 - i), (int16_t)w, 3},
                           Paint::solid(Color::DarkGray));
                }
                (void)x0;
                draw_dash_cute(sc, s_turn_dir > 0 ? g_w - 70 : 16, g_h - 150, 4, PET_HAPPY);
            }
            if (s_page != HUB_SLEEP && s_page != HUB_BOOT) draw_toast(sc);
        }
    } toast_after{screen};
    switch (s_page) {
    case HUB_HOME:       render_home(screen); break;
    case HUB_LIST:       render_list(screen); break;
    case HUB_TEXT_READ:  render_text_reader(screen); break;
    case HUB_MANGA_READ:
        /* The page fills the screen; Back and Home keep their corners (and the
         * swipe up from the bottom still goes Home). */
        if (s_manga_bw1_ok && s_manga_bw1) {
            freeink::ui::BitmapRef bmp;
            bmp.data = s_manga_bw1;
            bmp.width = 480;
            bmp.height = 800;
            bmp.format = freeink::ui::BitmapFormat::BW1;
            bmp.progmem = false;
            screen.frame().target().bitmap(Rect{0, 0, 480, 800}, bmp, freeink::ui::BitmapMode::Stretch);
        } else {
            draw_header(screen, "Manga", true);
            draw_text_centered(g_w / 2, g_h / 2 - 60, FONT_M20,
                               "Couldn't show this page");
            {
                char pname[96], pname_fit[96];
                strlcpy(pname, picco_manga_page_name(), sizeof(pname));
                ellipsize_to(pname_fit, sizeof(pname_fit), FONT_M16, pname, g_w - 80);
                draw_text_centered(g_w / 2, g_h / 2 - 20, FONT_M16,
                                   pname_fit, Color::DarkGray);
            }
            draw_wrapped(40, g_h / 2 + 20, g_w - 80, FONT_M14,
                         "Progressive JPEG, interlaced/huge PNG, WebP "
                         "or a damaged file. Diagnostics were logged; "
                         "Next > skips it. Re-syncing through Drive "
                         "converts most formats.",
                         4, 4, true, Color::DarkGray);
        }
        if (s_rmenu) {
            draw_reader_menu(screen, true);
            break;
        }
        add_reader_zones(screen, 60, g_h - 108);
        draw_manga_footer(screen);
        screen.frame().hit(Rect{0, 0, 96, 60}, ACT_PICCO_BACK);
        screen.frame().hit(Rect{(int16_t)(g_w - 96), 0, 96, 60}, ACT_PICCO_HOME);
        draw_reader_hint(screen, true);
        break;
    case HUB_SETTINGS:   render_settings(screen); break;
    case HUB_SLEEP:      render_sleep(screen); break;
    case HUB_OPENING:    render_opening(screen); break;
    case HUB_APPS:       render_apps(screen); break;
    case HUB_STORE:      render_store(screen); break;
    case HUB_APP:        render_app(screen); break;
    case HUB_ASSIST:     render_assist(screen); break;
    case HUB_PAIR:       render_pair(screen); break;
    case HUB_PET:        render_pet(screen); break;
    case HUB_BOOT:       render_boot(screen); break;
    case HUB_CONNECT:    render_connect(screen); break;
    case HUB_UPDATES:    render_updates(screen); break;
    case HUB_SAFE:       render_safe(screen); break;
    case HUB_MUSE_CHAT:  render_muse_chat(screen); break;
    case HUB_OPDS:       render_opds(screen); break;
    case HUB_MANGADEX:   render_mangadex(screen); break;
    case HUB_COMICS:     render_comics(screen); break;
    case HUB_REDDIT:     render_reddit(screen); break;
    case HUB_TETRIS:     render_tetris(screen); break;
    case HUB_WORDS:      render_words(screen); break;
    case HUB_CANTONESE:  render_cantonese(screen); break;
    case HUB_LOCK:       render_lock(screen); break;
    case HUB_STOCKS:     render_stocks(screen); break;
    case HUB_STORY:      render_story(screen); break;
    case HUB_BTREMOTE:   render_btremote(screen); break;
    case HUB_SAYS:       render_says(screen); break;
    case HUB_PUZZLE:     render_puzzle(screen); break;
    case HUB_DRAW:       render_draw(screen); break;
    case HUB_POMO:       render_pomo(screen); break;
    case HUB_HIGHLIGHTS: render_highlights(screen); break;
    case HUB_STATS:      render_stats(screen); break;
    case HUB_MAPS:       render_maps(screen); break;
    case HUB_GLASSES:    render_glasses(screen); break;
    case HUB_SYNC:       render_sync(screen); break;
    case HUB_FRONTLIGHT: render_frontlight(screen); break;
    case HUB_KEYBOARD:   render_keyboard(screen); break;
    }
    if (s_endcard) draw_end_card(screen);
    else if (s_quick) draw_quick_settings(screen);
    /* Clock + battery pinned on pages without the standard header
     * (games, manga, sleep/boot excluded: sleep screen is the clock). */
    if (s_page == HUB_TETRIS || s_page == HUB_WORDS ||
        s_page == HUB_CANTONESE ||
        (s_page == HUB_MANGA_READ && s_manga_bw1_ok)) {
        auto &t = screen.frame().target();
        t.fill(Rect{(int16_t)(g_w - 150), 0, 150, 30},
               Paint::solid(Color::White));
        int bat_left = draw_battery_chip(screen, g_w - 8, 6);
        draw_clock_chip(screen, bat_left, 6);
    }
    /* No sync banner (Harry): status lives on the Sync page; the
     * header carries only a small refresh icon while sync runs. */
}

bool picco_hub_active(void) { return s_active; }

void picco_hub_go_home(void)
{
    if (!s_active) {
        s_active = true;
        navigation_changed();
    }
    if (s_page != HUB_BOOT) go_home();
}
void picco_hub_set_active(bool active) { if (!active) tetris_pause(); s_active = active; navigation_changed(); request_draw(); }
bool picco_hub_typing(void) { return s_active && s_page == HUB_KEYBOARD; }

bool picco_hub_keyboard_changed(void)
{
    return s_active && s_page == HUB_KEYBOARD && s_kb_layout &&
           s_kb_layout != &freeink::ui::builtinKeyboardLayout(s_kb_entry.layout, s_kb_entry.shifted,
                                                              s_kb_entry.symbols, false);
}

/* A physical key, on the UI task. */
static void apply_key(int key)
{
    uint8_t bri = 0, warm = 0;
    if (s_endcard) {   /* Select = next chapter/book; sides just stay */
        if (key == PICCO_KEY_SELECT) endcard_action(0);
        else endcard_action(10);   /* cancels auto-next, card stays */
        return;
    }
    if (s_quick) {   /* sides = brightness, Select closes */
        if (key == PICCO_KEY_SELECT) { quick_toggle(); return; }
        picco_frontlight_get(&bri, &warm);
        bri = frontlight_shown_bri(bri);
        if (key == PICCO_KEY_UP || key == PICCO_KEY_PREV_CHAPTER)
            bri = bri <= 90 ? (uint8_t)(bri + 10) : 100;
        else if (key == PICCO_KEY_DOWN || key == PICCO_KEY_NEXT_CHAPTER)
            bri = bri >= 10 ? (uint8_t)(bri - 10) : 0;
        else return;
        frontlight_user_set(bri, warm, true);
        request_draw();
        return;
    }
    /* Long Up/Down are chapter keys in the readers and page jumps in lists; elsewhere a plain move. */
    if ((key == PICCO_KEY_PREV_CHAPTER || key == PICCO_KEY_NEXT_CHAPTER) &&
        s_page != HUB_TEXT_READ && s_page != HUB_MANGA_READ && s_page != HUB_LIST)
        key = key == PICCO_KEY_PREV_CHAPTER ? PICCO_KEY_UP : PICCO_KEY_DOWN;
    switch (s_page) {
    case HUB_BOOT:
        finish_boot();   /* any key skips the animation */
        break;
    case HUB_SAFE:
        if (key == PICCO_KEY_UP) s_safe_focus = (s_safe_focus + SAFE_ROWS - 1) % SAFE_ROWS;
        else if (key == PICCO_KEY_DOWN) s_safe_focus = (s_safe_focus + 1) % SAFE_ROWS;
        else { activate_safe(s_safe_focus); return; }
        request_draw();
        break;
    case HUB_HOME:
        if (key == PICCO_KEY_UP) s_home_focus = (s_home_focus + HI_COUNT - 1) % HI_COUNT;
        else if (key == PICCO_KEY_DOWN) s_home_focus = (s_home_focus + 1) % HI_COUNT;
        else { activate_tile(s_home_focus); return; }
        request_draw();
        break;
    case HUB_LIST: {
        /* Focus moves over visible rows only (hide-read lanes/compact/
         * grid), and the page offset follows the focus's rank in its
         * lane/column -- the old code paged s_list_offset by raw index
         * at 9/page for every view, so lane focus was invisible and
         * compact (16) / news (7) pages jumped wrong. */
        const bool lanes = lane_view() && !compact_view();
        const int per_page = lanes ? 9 : list_per_page();
        auto step_focus = [&](int dir, int steps) {
            int f = s_list_focus;
            while (steps > 0) {
                int g = f + dir;
                while (g >= 0 && g < s_item_count && !list_item_visible(g))
                    g += dir;
                if (g < 0 || g >= s_item_count) break;
                f = g;
                steps--;
            }
            return f;
        };
        if (key == PICCO_KEY_PREV_CHAPTER) {
            s_list_focus = step_focus(-1, per_page);
            if (s_list_focus < 0 && list_visible_count() > 0)
                s_list_focus = list_visible_idx(0);
        } else if (key == PICCO_KEY_NEXT_CHAPTER) {
            if (s_list_focus < 0) s_list_focus = list_visible_idx(0);
            else s_list_focus = step_focus(1, per_page);
        } else if (key == PICCO_KEY_UP) {
            if (s_list_focus == list_visible_idx(0)) s_list_focus = -1;
            else if (s_list_focus > 0) s_list_focus = step_focus(-1, 1);
        } else if (key == PICCO_KEY_DOWN) {
            if (s_list_focus < 0) s_list_focus = list_visible_idx(0);
            else s_list_focus = step_focus(1, 1);
        } else {
            if (s_list_focus < 0) go_back();
            else open_list_item(s_list_focus);
            return;
        }
        if (s_list_focus >= 0) {
            int rank = 0;
            for (int i = 0; i < s_list_focus && i < PICCO_LIST_MAX; i++) {
                if (lanes) {
                    if ((s_item_read[i] == 2) == (s_item_read[s_list_focus] == 2) &&
                        list_item_visible(i)) rank++;
                } else if (s_cur_lib == PICCO_LIB_NEWS) {
                    bool ri = !s_items[i].is_dir && picco_news_is_read(s_items[i].path);
                    bool rf = !s_items[s_list_focus].is_dir &&
                              picco_news_is_read(s_items[s_list_focus].path);
                    if (ri == rf) rank++;
                } else if (list_item_visible(i)) rank++;
            }
            if (lanes) s_lane_offset = (rank / per_page) * per_page;
            else s_list_offset = (rank / per_page) * per_page;
        }
        request_draw();
        break;
    }
    case HUB_TEXT_READ:
        note_reading_today();
        if (s_rmenu && key != PICCO_KEY_PREV_CHAPTER &&
            key != PICCO_KEY_NEXT_CHAPTER) {
            s_rmenu = false; apply_orientation(); request_draw(); return;
        }
        s_rmenu = false;   /* chapter jump leaves the menu behind */
        apply_orientation();   /* sideways reading resumes (menu is upright) */
        if (key == PICCO_KEY_UP) { reader_turn(-1); return; }
        else if (key == PICCO_KEY_DOWN) { reader_turn(1); return; }
        else if (doc_is_news() && (key == PICCO_KEY_PREV_CHAPTER || key == PICCO_KEY_NEXT_CHAPTER)) {
            open_neighbor_article(key == PICCO_KEY_NEXT_CHAPTER ? 1 : -1);   /* long press: skip the article */
            return;
        }
        else if (key == PICCO_KEY_PREV_CHAPTER) {
            if (!picco_reader_chapter(-1)) toast("No previous chapter");
            else s_last_page_valid = false;
        }
        else if (key == PICCO_KEY_NEXT_CHAPTER) {
            if (!picco_reader_chapter(1)) toast("No next chapter");
            else s_last_page_valid = false;
        }
        else { go_back(); return; }
        request_draw();
        break;
    case HUB_MANGA_READ: {
        int p = picco_manga_current_page();
        note_reading_today();
        if (key == PICCO_KEY_PREV_CHAPTER || key == PICCO_KEY_NEXT_CHAPTER) {
            s_rmenu = false;   /* menu chapter buttons already closed it;
                                * a side long-press left it over the new chapter */
            int dir = key == PICCO_KEY_NEXT_CHAPTER ? 1 : -1;
            if (picco_manga_is_cbz()) {
                show_manga_page(picco_manga_chapter_target(dir));
            } else {
                int sib = manga_sibling(dir);
                if (sib < 0) show_manga_page(picco_manga_chapter_target(dir));
                else if (sib == 0)
                    toast(dir > 0 ? "No next chapter" : "No previous chapter");
            }
            s_manga_page_saved = picco_manga_current_page();
            break;
        }
        (void)p;
        if (s_rmenu) { s_rmenu = false; request_draw(); break; }
        if (key == PICCO_KEY_UP) manga_turn(-1);
        else if (key == PICCO_KEY_DOWN) manga_turn(1);
        else { go_back(); break; }
        s_manga_page_saved = picco_manga_current_page();
        break;
    }
    case HUB_CONNECT:
        if (key == PICCO_KEY_UP) { if (s_connect_focus > 0) s_connect_focus--; }
        else if (key == PICCO_KEY_DOWN) { if (s_connect_focus < 3) s_connect_focus++; }
        else { activate_connect(s_connect_focus); return; }
        request_draw();
        break;
    case HUB_FRONTLIGHT:
        picco_frontlight_get(&bri, &warm);
        bri = frontlight_shown_bri(bri);
        if (key == PICCO_KEY_UP) bri = bri <= 90 ? (uint8_t)(bri + 10) : 100;
        else if (key == PICCO_KEY_DOWN) bri = bri >= 10 ? (uint8_t)(bri - 10) : 0;
        if (key != PICCO_KEY_SELECT) frontlight_user_set(bri, warm, true);
        else { go_back(); return; }
        request_draw();
        break;
    case HUB_SYNC:
        sync_key(key);
        break;
    case HUB_SETTINGS:
        if (key == PICCO_KEY_UP) { if (s_set_focus > 0) s_set_focus--; }
        else if (key == PICCO_KEY_DOWN) { if (s_set_focus < SET_ROWS - 1) s_set_focus++; }
        else { activate_setting(s_set_focus); return; }
        request_draw();
        break;
    case HUB_SLEEP:
        break;
    case HUB_OPENING:
        if (s_open_loading) { toast("Opening your book..."); break; }
        s_page = s_open_target;   /* any key skips the transition */
        request_draw();
        break;
    case HUB_APPS:
    case HUB_STORE:
    case HUB_APP:
        apps_key(key);
        break;
    case HUB_ASSIST:
        assist_key(key);
        break;
    case HUB_MUSE_CHAT:
        if (key == PICCO_KEY_DOWN) { news_next_action(); return; }
        else if (key == PICCO_KEY_UP) {
            if (s_news_page > 0) {
                if (s_news_mode) news_set_page(s_news_page - 1);
                else s_news_page--;
            }
        }
        else { go_back(); return; }
        request_draw();
        break;
    case HUB_PAIR:
        if (key == PICCO_KEY_SELECT) { picco_pair_start(); request_draw(); }
        break;
    case HUB_TETRIS:
        /* Side buttons move the piece (handle_key bypasses the
         * double-press Search wait here); Select rotates. */
        if (key == PICCO_KEY_UP) tetris_action(0);
        else if (key == PICCO_KEY_DOWN) tetris_action(1);
        else tetris_action(2);
        break;
    case HUB_WORDS:
        /* Side buttons are the parent's next-card key; Select taps
         * the learn card. No Search/Favorites shortcuts in here
         * (handle_key bypasses them, like Tetris). */
        if (key == PICCO_KEY_SELECT) words_action(0);
        else words_action(9);
        break;
    case HUB_CANTONESE:
        /* Side buttons press the primary button (Start / Next /
         * Continue); quiz choices are taps. No shortcuts in here
         * (handle_key bypasses them, like Words). */
        cantonese_action(0);
        break;
    case HUB_LOCK:
        /* Side buttons cycle cards: Left/Prev, Right/Next, Select next. */
        lock_action(key == PICCO_KEY_UP ? 1 : 2);
        break;
    case HUB_STOCKS:
        /* Side buttons move the watchlist selection (trade view:
         * switch stock); Select opens the trade view / holds. */
        if (key == PICCO_KEY_UP || key == PICCO_KEY_DOWN) {
            int d = key == PICCO_KEY_UP ? -1 : 1;
            s_stk_sel = (s_stk_sel + d + PICCO_STOCK_COUNT) %
                        PICCO_STOCK_COUNT;
            if (s_stk_view == 2) s_stk_view = 0;
            request_draw();
        } else if (s_stk_view == 0) {
            stocks_action(s_stk_sel);
        } else if (s_stk_view == 1) {
            stocks_action(6);   /* Select = Hold, the safe default */
        }
        break;
    case HUB_BTREMOTE:
        /* Side buttons: media Prev/Next, keys Page Up/Down. */
        btremote_action(key == PICCO_KEY_UP ? 1 : key == PICCO_KEY_DOWN ? 2 : 0);
        break;
    case HUB_STORY:
        /* Select starts from setup; choices are taps (no accidental
         * chapter turns from a pocket press). */
        if (key == PICCO_KEY_SELECT && s_story_view == 0)
            story_action(s_story_saved ? 4 : 3);
        else if (s_story_view == 1 && key == PICCO_KEY_UP) story_action(5);
        else if (s_story_view == 1 && key == PICCO_KEY_DOWN) story_action(6);
        else request_draw();
        break;
    case HUB_POMO:
        /* Side buttons: primary control of the current Timer tab. */
        pomo_action(3);
        break;
    case HUB_HIGHLIGHTS:
        if (key == PICCO_KEY_DOWN) highlights_action(8);
        else if (key == PICCO_KEY_UP) highlights_action(9);
        else { go_back(); return; }
        break;
    case HUB_COMICS:
        /* Side buttons: Left/Newer, Right/Older (doomscroll). */
        if (key == PICCO_KEY_UP) comic_turn(-1);
        else if (key == PICCO_KEY_DOWN) comic_turn(1);
        else { go_back(); return; }
        break;
    case HUB_REDDIT:
        if (key == PICCO_KEY_UP) reddit_turn(-1);
        else if (key == PICCO_KEY_DOWN) reddit_turn(1);
        else { go_back(); return; }
        break;
    case HUB_KEYBOARD:
        /* Side buttons edit instead of navigating away: Left
         * deletes, Right is space, Select is OK. (Select used to
         * Back out and discard the text.) */
        if (key == PICCO_KEY_UP || key == PICCO_KEY_PREV_CHAPTER) {
            s_kb_entry.backspace();
            if (s_kb_target == KB_LIBRARY_SEARCH) search_filter_live();
        } else if (key == PICCO_KEY_DOWN || key == PICCO_KEY_NEXT_CHAPTER) {
            size_t n = strlen(s_kb_buf);
            if (n < kb_limit(s_kb_target) && n > 0 &&
                s_kb_buf[n - 1] != ' ') {
                s_kb_buf[n] = ' ';
                s_kb_buf[n + 1] = '\0';
                kb_reattach();
                if (s_kb_target == KB_LIBRARY_SEARCH) search_filter_live();
            }
        } else if (key == PICCO_KEY_SELECT) {
            kb_submit();
            return;
        }
        request_draw();
        break;
    case HUB_MANGADEX: {
        int md_count = s_md_chapters_mode ? s_md_chapter_count : s_md_series_count;
        if (key == PICCO_KEY_UP)
            s_md_offset = s_md_offset >= md_per_page() ? s_md_offset - md_per_page() : 0;
        else if (key == PICCO_KEY_DOWN) {
            if (s_md_offset + md_per_page() < md_count) s_md_offset += md_per_page();
        } else { go_back(); return; }
        request_draw();
        break;
    }
    case HUB_SAYS:
        /* Side buttons replay the sequence (missed a flash?);
         * Select still backs out. Pos resets, like reopening. */
        if ((key == PICCO_KEY_UP || key == PICCO_KEY_DOWN) &&
            !s_says_showing && !s_says.over && s_says.len > 0) {
            s_says.pos = 0;
            s_says_showing = true;
            s_says_show_at = 0;
            s_says_flash = -1;
            s_says_next_us = esp_timer_get_time() + 400000;
            strlcpy(s_says_msg, "Watch again...", sizeof(s_says_msg));
            request_draw();
        } else if (key == PICCO_KEY_SELECT) {
            go_back();
            return;
        }
        break;
    case HUB_PET:
        /* Side buttons cycle worlds, Select taps dash (was: dead). */
        if (key == PICCO_KEY_UP)
            pet_scene_action((s_dash_scene + PICCO_WORLD_COUNT - 1) % PICCO_WORLD_COUNT);
        else if (key == PICCO_KEY_DOWN)
            pet_scene_action((s_dash_scene + 1) % PICCO_WORLD_COUNT);
        else if (key == PICCO_KEY_SELECT)
            pet_action(ACT_PICCO_PET_TAP);
        break;
    case HUB_OPDS:
        /* Side buttons page the catalog, same as MangaDex. */
        if (key == PICCO_KEY_UP)
            s_opds_offset = s_opds_offset >= OPDS_PER_PAGE
                                ? s_opds_offset - OPDS_PER_PAGE : 0;
        else if (key == PICCO_KEY_DOWN) {
            if (s_opds_offset + OPDS_PER_PAGE < s_opds_count)
                s_opds_offset += OPDS_PER_PAGE;
        } else { go_back(); return; }
        request_draw();
        break;
    case HUB_UPDATES:
        if (key == PICCO_KEY_UP) { if (s_upd_focus > 0) s_upd_focus--; }
        else if (key == PICCO_KEY_DOWN) { if (s_upd_focus < 7) s_upd_focus++; }
        else {
            freeink::ui::ActionEvent ev{};
            ev.action = (freeink::ui::ActionId)(ACT_PICCO_UPD_BASE + s_upd_focus);
            on_updates(ev, nullptr);
            return;
        }
        request_draw();
        break;
    case HUB_STATS:
        if (key == PICCO_KEY_UP) s_stats_focus = 0;
        else if (key == PICCO_KEY_DOWN) s_stats_focus = 1;
        else { stats_action(s_stats_focus); return; }
        request_draw();
        break;
    case HUB_PUZZLE:
        if (key == PICCO_KEY_UP)
            s_puzzle_focus = (s_puzzle_focus + 3) % 4;
        else if (key == PICCO_KEY_DOWN)
            s_puzzle_focus = (s_puzzle_focus + 1) % 4;
        else { puzzle_action(s_puzzle_focus); return; }
        request_draw();
        break;
    case HUB_DRAW:
        /* Sides cycle pen sizes; Select saves. Gallery: sides move. */
        if (s_draw_gallery) {
            if (key == PICCO_KEY_SELECT) { s_draw_gallery = false; request_draw(); }
            else toast("Tap a drawing to load it");
        } else if (key == PICCO_KEY_UP || key == PICCO_KEY_DOWN) {
            int cur = s_draw_erase ? 3 : s_draw_pen == 1 ? 0
                      : s_draw_pen == 3 ? 1 : 2;
            cur = (cur + (key == PICCO_KEY_DOWN ? 1 : 3)) % 4;
            draw_action(cur);
            toast(cur == 3 ? "Erase" : cur == 0 ? "Thin pen"
                  : cur == 1 ? "Pen" : "Fat pen");
        } else draw_action(5);   /* Select = Save */
        break;
    case HUB_MAPS:
        if (key == PICCO_KEY_UP) maps_action(20);
        else if (key == PICCO_KEY_DOWN) maps_action(21);
        else { go_back(); return; }
        break;
    default:
        if (key == PICCO_KEY_SELECT) go_back();
        break;
    }
}

static volatile int64_t s_last_key_us = -100000000LL;

/* Side buttons (Harry 2026-12-17 late): single press turns pages again.
 *   Left (Up)        Prev page   long Left    Favorites + Recent
 *   Right (Down)     Next page   long Right   Continue
 *   double-press either          Search
 * Every press toasts what it did. Tap zones, manga footer buttons and
 * reader-menu chapter buttons call apply_key() directly, so page turns and
 * chapter jumps are untouched. Short presses wait 450 ms so a double-press
 * can become Search instead of firing a page turn first. Only the long
 * presses (chapter keys) reach shortcut_now. */
static int s_pending_key = 0;
static int s_pending_page = -1;   /* page the press belongs to */
static int64_t s_pending_at_us = 0;

/* Fire a waiting short press now (order preserved ahead of the key
 * that follows it) instead of dropping it, as long-press/Select used
 * to: tap Up then hold Down and the tap simply vanished. */
static void flush_pending_key(void)
{
    if (!s_pending_key) return;
    int k = s_pending_key;
    s_pending_key = 0;
    if (s_pending_page == (int)s_page) apply_key(k);
}

static void shortcut_now(int key)
{
    if (md_cancel_if_downloading()) return;
    switch (key) {
    case PICCO_KEY_PREV_CHAPTER: toast("Favorites + Recent"); open_recent_favorites(); break;
    case PICCO_KEY_NEXT_CHAPTER: toast("Continue"); activate_tile(HI_CONTINUE); break;
    default: break;
    }
}

static void handle_key(int key)
{
    s_keys_used = true;   /* focus rings show from the first press;
                           * nothing ever set this, so they never did */
    s_last_key_us = esp_timer_get_time();
    if (s_quick || s_endcard) {   /* overlay up: no double-press Search / long-press shortcuts behind it */
        s_pending_key = 0;
        apply_key(key);
        return;
    }
    if (picco_safemode_active()) {   /* no shortcuts/Search in safe mode: rows only */
        s_pending_key = 0;
        apply_key(key);
        return;
    }
    if (s_page == HUB_BOOT || s_page == HUB_OPENING || s_page == HUB_SLEEP) {
        apply_key(key);   /* skip animation / wake behaviour unchanged */
        return;
    }
    if (s_page == HUB_KEYBOARD) {
        /* No double-press Search / long-press shortcuts in here:
         * double-press used to reopen Search over the keyboard,
         * wiping the typed text and pointing Back at itself. */
        s_pending_key = 0;
        apply_key(key);
        return;
    }
    if (s_page == HUB_TETRIS) {
        /* Game keys are immediate: no 450 ms double-press wait, no
         * Search/Favorites shortcuts. Long Left rotates, long Right
         * hard-drops. */
        s_pending_key = 0;
        if (key == PICCO_KEY_PREV_CHAPTER) tetris_action(2);
        else if (key == PICCO_KEY_NEXT_CHAPTER) tetris_action(3);
        else apply_key(key);
        return;
    }
    if (s_page == HUB_WORDS || s_page == HUB_CANTONESE || s_page == HUB_LOCK ||
        s_page == HUB_SAYS || s_page == HUB_PUZZLE || s_page == HUB_DRAW ||
        s_page == HUB_POMO || s_page == HUB_HIGHLIGHTS || s_page == HUB_STATS ||
        s_page == HUB_STOCKS || s_page == HUB_BTREMOTE) {
        /* Toddler-proof: no double-press Search, no long-press
         * shortcuts; every side press is just the next card. */
        s_pending_key = 0;
        apply_key(key);
        return;
    }
    if (key == PICCO_KEY_UP || key == PICCO_KEY_DOWN) {
        int64_t now = esp_timer_get_time();
        if (s_pending_key == key && s_pending_page == (int)s_page &&
            now - s_pending_at_us < 450000) {
            s_pending_key = 0;
            if (md_cancel_if_downloading()) return;
            toast("Search");
            open_keyboard(KB_LIBRARY_SEARCH, s_page);
            return;
        }
        flush_pending_key();   /* other side: fire it now (same page only) */
        s_pending_key = key;
        s_pending_page = (int)s_page;
        s_pending_at_us = now;
        return;
    }
    if (key == PICCO_KEY_PREV_CHAPTER || key == PICCO_KEY_NEXT_CHAPTER) {
        flush_pending_key();
        shortcut_now(key);
        return;
    }
    flush_pending_key();   /* Select/Home act after the waiting press */
    apply_key(key);
}

bool picco_hub_power_selects(void)
{
    if (!s_active || s_page == HUB_TEXT_READ || s_page == HUB_MANGA_READ || s_page == HUB_SLEEP ||
        s_page == HUB_BOOT || s_page == HUB_LOCK)
        return false;
    return s_keys_used && esp_timer_get_time() - s_last_key_us < 15000000LL;
}

bool picco_hub_key(int key)
{
    if (!s_key_q || (!s_active && key != PICCO_KEY_HOME)) return false;
    uint8_t k = (uint8_t)key;
    if (xQueueSend(s_key_q, &k, 0) != pdTRUE) return false;
    /* A frame would paint over a manga page: the UI tick picks the key up instead. */
    if (s_page != HUB_MANGA_READ) request_draw();
    return true;
}

/* Sleep wake budget: picco_sleep_policy.h (Harry's 50% rule). */

/* While asleep the Picco wakes on a timer: every auto-sync interval (to sync)
 * and, with the dash sleep screen, for a new dream/photo. Unplugged at/below
 * 50% there is no timer wake at all (week standby). "Keep the page" isn't
 * woken: redrawing would replace the page it keeps. */
static void arm_sleep_timer(void)
{
    uint64_t next_us = 0;
    muse_power_t pw = muse_state_power();
    bool plugged = pw.usb || pw.charging;
    if (picco_safemode_active()) { picco_sleep_set_timer(0); return; }   /* no timer wakes in safe mode */
    /* Dash cards and the photo frame both advance by time slot.
     * Plugged in they turn every 30 min; unplugged every 2 h - a
     * boot + Wi-Fi join just to change a dream is the expensive
     * part, and Harry's target is a week at >=50%. */
    if (s_cfg.sleep == 3 || s_cfg.sleep == 4)
        next_us = (uint64_t)(plugged ? 30 : 120) * 60 * 1000000;
    if (s_autosync && s_autosync <= 3 && s_cfg.sleep != 2 && picco_sync_configured()) {
        uint64_t a = (uint64_t)AUTOSYNC_MIN[s_autosync] * 60 * 1000000;
        if (!next_us || a < next_us) next_us = a;
    }
    /* Articles update every hour (Harry): a Dash News refresh wake
     * at least hourly, independent of the auto-sync cadence (off /
     * 3 h / 6 h / unconfigured included), plugged or >50% only -
     * picco_sleep_news_wake_minutes enforces preservation below.
     * Keep-page sleep stays unwoken, as with auto-sync. */
    bool news_hourly = s_cfg.sleep != 2 &&
        picco_sleep_quiet_work_ok(plugged, pw.battery_pct, pw.battery_mv) &&
        (plugged || pw.battery_pct > 50);
    if (news_hourly) {
        uint64_t a = 60ULL * 60 * 1000000;
        if (!next_us || a < next_us) next_us = a;
    }
    if (next_us && !news_hourly && night_blocks_quiet()) {
        /* Sleep through quiet hours: stretch an already-scheduled
         * wake to night end (+2 min) for the morning sync instead
         * of hourly dark wakes. With nothing scheduled (autosync
         * off, plain sleep screen) arm nothing: a wake that only
         * re-sleeps spends the standby budget for no work. */
        time_t now = time(nullptr);
        struct tm lt = {};
        localtime_r(&now, &lt);
        int now_min = lt.tm_hour * 60 + lt.tm_min;
        int until = s_night_end - now_min;
        if (until <= 0) until += 1440;
        uint64_t night_us = (uint64_t)(until + 2) * 60 * 1000000ULL;
        if (night_us > next_us) next_us = night_us;
    }
    /* Harry's 50% rule (picco_sleep_policy.h): above 50% sleep
     * wakes may spend battery on sync/OTA; at/below 50% no timer
     * wake at all unless plugged in - Power still wakes, and a
     * week in a drawer ends at >=50%. With the hourly news
     * candidate armed, 51-55% still wakes hourly (news only);
     * without it the band stretches full wakes to 6 h. */
    if (next_us) {
        int mins = (int)(next_us / 60000000ULL);
        int want = news_hourly
            ? picco_sleep_news_wake_minutes(plugged, pw.battery_pct,
                                            pw.battery_mv, mins)
            : picco_sleep_wake_minutes(plugged, pw.battery_pct,
                                       pw.battery_mv, mins);
        next_us = (uint64_t)want * 60 * 1000000;
    }
    ESP_LOGI("picco.hub", "sleep: battery %d%% %dmV %s, next timer wake %s",
             pw.battery_pct, pw.battery_mv, plugged ? "plugged" : "unplugged",
             next_us ? "armed" : "none (preservation/off)");
    if (next_us)
        ESP_LOGI("picco.hub", "sleep: wake in %llu min",
                 (unsigned long long)(next_us / 60000000ULL));
    picco_sleep_set_timer(next_us);   /* 0: no timer wake (the board clears light sleep's) */
}

/* Timer wake: join Wi-Fi (up to 40 s), sync (up to 4 min). True while busy. */

/* Offline pack (Harry): quiet wake caches briefing + news/manga
 * (sync, manga read-order so next chapters land first) + comics,
 * ~2 h of reading, then sleeps. Comics run on their own task;
 * quiet_sync_step joins it before cards/OTA. */
static void offline_comics_task(void *arg)
{
    (void)arg;
    picco_comic_t meta;
    char path[96], err[64];
    if (picco_comics_load(0, &meta, path, sizeof(path), err, sizeof(err)) >= 0) {
        int warm = meta.num;
        for (int i = 0; i < 5; i++) {
            warm = picco_comics_neighbor_num(warm, 1);
            if (!warm) break;
            picco_comics_prefetch(warm);
        }
    }
    picco_heavy_release(PICCO_HEAVY_COMICS);
    s_offline_comics_busy = false;
    picco_task_exit();
}
static bool offline_comics_start(void)
{
    if (s_offline_comics_busy || heavy_busy_what()) return false;
    /* Claim the slot, not just the busy flag: direct-claim starters
     * (briefing/cards/logs/AI) never consult heavy_busy_what, so an
     * unclaimed comics TLS could overlap theirs. */
    if (!picco_heavy_claim(PICCO_HEAVY_COMICS)) return false;
    s_offline_comics_busy = true;
    if (xTaskCreatePinnedToCore(offline_comics_task, "offline_comics",
                                8192, nullptr, 3, nullptr, 1) != pdPASS) {
        picco_heavy_release(PICCO_HEAVY_COMICS);
        s_offline_comics_busy = false;
        return false;
    }
    return true;
}
/* Dash News sleep preload (Harry: prompt dash automatically,
 * ~100 latest-first ready for a 2-minute session). Rides the
 * existing quiet wake after sync/briefing/comics/cards, before
 * OTA: one heavy job, battery policy rechecked (plugged or
 * >50% only), Wi-Fi up, archive due (<100 or stale >1 h). */
static bool quiet_news_start(bool plugged)
{
    muse_power_t pw = muse_state_power();
    if (!picco_sleep_quiet_work_ok(plugged, pw.battery_pct,
                                   pw.battery_mv))
        return false;
    if (!wifi_online(nullptr, 0) || heavy_busy_what()) return false;
    if (!news_preload_due()) return false;
    if (!news_start_prepend(true)) return false;
    ESP_LOGI("picco.hub", "quiet wake: preloading Dash News (%d ready)",
             news_archive_count());
    return true;
}

static bool quiet_sync_step(void)
{
    static int s_state = 0;   /* 0 waiting for Wi-Fi, 1 syncing, 2 done, 3 updating */
    static bool s_quiet_comics_done = false;   /* attempted this wake */
    static int s_quiet_news_batches = 0;       /* preload batches this wake */
    static int64_t s_quiet_news_deadline = 0;
    static int64_t s_deadline = 0;
    static int64_t s_quiet_start_us = 0;
    static bool s_stop_sent = false;   /* sync cap stop, once per sync */
    static bool s_quiet_news_only = false;   /* hourly news, no full sequence */
    static bool s_quiet_decided = false;
    /* Last full quiet-work epoch across deep sleeps: a dream/photo
     * or hourly-news wake between autosync slots must not rerun
     * the whole sync + briefing + cards + OTA sequence. */
    static RTC_NOINIT_ATTR uint32_t s_last_quiet_magic, s_last_quiet_epoch;
    if (s_state == 2) return false;
    muse_power_t pw = muse_state_power();
    bool plugged = pw.usb || pw.charging;
    if (!s_quiet_start_us) {
        s_quiet_start_us = esp_timer_get_time();
        ESP_LOGI("picco.hub", "quiet wake: battery %d%% %dmV %s",
                 pw.battery_pct, pw.battery_mv, plugged ? "plugged" : "unplugged");
    }
    if (s_state == 0 && !picco_sleep_quiet_work_ok(plugged, pw.battery_pct, pw.battery_mv)) {
        /* At/below 50% unplugged: preservation. Skip quiet work and
         * go straight back to sleep (arm_sleep_timer then arms no
         * further timer wake). */
        ESP_LOGI("picco.hub", "battery preservation: quiet wake skipped at %d%%",
                 pw.battery_pct);
        s_state = 2;
        return false;
    }
    if (s_state == 0 && !s_quiet_decided) {
        s_quiet_decided = true;
        /* Full sequence only when auto-sync is on/configured, the
         * autosync interval has elapsed, night quiet isn't in
         * force, and unplugged charge is above the 51-55% band.
         * Otherwise this wake is the hourly Dash News refresh
         * (Harry: articles update every hour, plugged or >50%) -
         * news only, so a 6 h autosync / night / band wake never
         * drags sync+OTA along hourly. */
        bool full = s_autosync && s_autosync <= 3 &&
                    picco_sync_configured() && picco_sd_mounted() &&
                    !night_blocks_quiet() &&
                    (plugged || pw.battery_pct < 0 || pw.battery_pct > 55);
        if (full && !plugged && s_last_quiet_magic == 0x51EED001u) {
            time_t now_t = time(nullptr);
            int interval_s = AUTOSYNC_MIN[s_autosync] * 60;
            if (now_t > 1700000000 && s_last_quiet_epoch &&
                (uint32_t)now_t >= s_last_quiet_epoch &&
                (uint32_t)now_t - s_last_quiet_epoch <
                    (uint32_t)interval_s - 300)
                full = false;   /* autosync slot not due yet */
        }
        if (!full) {
            if (!picco_sd_mounted() || !news_preload_due()) {
                ESP_LOGI("picco.hub",
                         "quiet wake: nothing due (news fresh/full not due)");
                s_state = 2;
                return false;
            }
            s_quiet_news_only = true;
            ESP_LOGI("picco.hub", "quiet wake: hourly Dash News refresh only");
        } else {
            /* Record the full attempt (not just a started sync): a
             * wake that fails Wi-Fi/sync-start must not retry the
             * full sequence at the next hourly news wake. */
            time_t now_t = time(nullptr);
            if (now_t > 1700000000) {
                s_last_quiet_magic = 0x51EED001u;
                s_last_quiet_epoch = (uint32_t)now_t;
            }
        }
    }
    /* Hard cap on the whole quiet wake (OTA install state excluded:
     * it has its own download deadline). Past the cap: stop the
     * sync, skip briefing/cards/OTA, return to sleep. */
    if (s_state != 3 &&
        esp_timer_get_time() - s_quiet_start_us >
            (int64_t)picco_sleep_quiet_cap_s(plugged) * 1000000LL) {
        ESP_LOGW("picco.hub", "quiet wake past %d s cap: returning to sleep",
                 picco_sleep_quiet_cap_s(plugged));
        picco_sync_stop();
        if (s_state == 6) {   /* never deep-sleep mid dash turn */
            picco_muse_cancel();
            s_news_prepend_pending = false;
        }
        s_state = 2;
        return false;
    }
    int64_t now = esp_timer_get_time();
    if (s_state == 0 && s_quiet_news_only) {
        /* Hourly news wake: wait for Wi-Fi, prompt dash, sleep.
         * No sync/briefing/cards/OTA (state 6 skips OTA too). */
        if (!s_deadline) s_deadline = now + 40000000LL;
        if (!picco_sleep_quiet_work_ok(plugged, pw.battery_pct,
                                       pw.battery_mv) ||
            !news_preload_due()) {
            s_state = 2;
            return false;
        }
        if (wifi_online(nullptr, 0) && quiet_news_start(plugged)) {
            s_state = 6;
            s_quiet_news_batches = 0;
            s_quiet_news_deadline = now + 300000000LL;
            return true;
        }
        if (now > s_deadline) { s_state = 2; return false; }
        return true;   /* Wi-Fi joining / heavy slot freeing */
    }
    if (s_state == 0) {
        if (!s_deadline) s_deadline = now + 40000000LL;
        if (wifi_online(nullptr, 0) && !wifi_known()) {
            /* Unknown network: no background sync (Harry QOL), but
             * briefing/OTA below may still use the connection. */
            ESP_LOGI("picco.hub", "quiet wake: unknown Wi-Fi, sync skipped");
            s_state = 1; s_deadline = now;
        } else if (wifi_online(nullptr, 0)) {
            uint32_t last = picco_sync_last_time();
            time_t t = time(nullptr);
            /* synced in the last 10 minutes (say, just before sleeping): skip */
            if (t > 1700000000 && last && (uint32_t)t >= last && (uint32_t)t - last < 600) {
                /* Sync is fresh, but Dash News may still need its
                 * preload (Harry slept right after a sync). */
                if (!news_preload_due()) { s_state = 2; return false; }
                s_state = 1; s_deadline = now;
                return true;
            }
            if (picco_sync_start_auto() == ESP_OK) {
                s_state = 1; s_stop_sent = false;
                /* Unplugged sync cap 7 min (was 1 h!): the delta
                 * check is the point; a huge first sync finishes
                 * plugged in or awake. Plugged keeps 1 h. */
                s_deadline = now + (plugged ? 3600000000LL : 420000000LL);
            }
            else s_state = 2;
        } else if (now > s_deadline) {
            s_state = 2;
        }
        return s_state != 2;
    }
    if (s_state == 1) {
        picco_sync_status_t st = {};
        picco_sync_get_status(&st);
        if (st.running) {
            /* Past the sync cap: ask it to stop and keep waiting for
             * it to actually finish. Falling through (old code)
             * started briefing/cards/OTA flash writes on top of a
             * still-running sync's SD writes. */
            if (now > s_deadline) {
                if (!s_stop_sent) {
                    s_stop_sent = true;
                    ESP_LOGW("picco.hub", "quiet sync past cap: stopping it");
                    picco_sync_stop();
                }
            }
            return true;
        }
        if (st.ok && !picco_safemode_active()) picco_update_mark_healthy();
        /* Fallback briefing, hands-off: dash's cron-published briefing.txt.
         * (Live Fresh news is on demand; this keeps the cache warm.) */
        if (picco_briefing_stale(6 * 3600)) picco_briefing_refresh_start();
        /* Wait out comics AND the briefing just started: falling
         * through when comics couldn't start (briefing holds the
         * heavy slot) used to start OTA flash writes on top of the
         * briefing's TLS/SD writes. */
        bool comics = offline_comics_start();
        if (comics) s_quiet_comics_done = true;
        if (comics || picco_briefing_busy()) { s_state = 5; s_deadline = now + 600000000LL; return true; }
        /* Cached API cards, while Wi-Fi is already up. State 4 waits
         * for the fetch to finish before OTA: TLS/SD writes must
         * never overlap flash writes. Each GET has a 15 s timeout,
         * so the wait is bounded by construction. */
        if (heavy_busy_what()) { s_state = 5; s_deadline = now + 600000000LL; return true; }   /* join, then cards/OTA */
        if (picco_apicards_refresh_start() == ESP_OK) {
            s_state = 4;
            return true;
        }
        if (quiet_news_start(plugged)) {
            s_state = 6;
            s_quiet_news_batches = 0;
            s_quiet_news_deadline = now + 300000000LL;
            return true;
        }
        /* Then a new build, if there is one: it installs and comes back asleep. */
        if (picco_update_install_start(true) == ESP_OK) { s_state = 3; s_deadline = now + (int64_t)PICCO_UPDATE_INSTALL_WAIT_S * 1000000LL; return true; }
        s_state = 2;
        return false;
    }
    if (s_state == 5) {
        if (s_offline_comics_busy || picco_briefing_busy()) return true;
        /* Briefing held the slot when comics first tried: retry
         * once it frees, or a stale briefing starved the comics
         * warm-up on every wake it refreshed. */
        if (!s_quiet_comics_done) {
            s_quiet_comics_done = true;
            if (offline_comics_start()) return true;
        }
        /* Never OTA over a writer; cap the join so a non-writer
         * heavy holder (dash/BT) can't pin the wake awake - past
         * the cap, skip cards/OTA and go back to sleep. */
        if (heavy_busy_what()) {
            if (now <= s_deadline) return true;
            s_state = 2;
            return false;
        }
        if (picco_apicards_refresh_start() == ESP_OK) {
            s_state = 4;
            return true;
        }
        if (quiet_news_start(plugged)) {
            s_state = 6;
            s_quiet_news_batches = 0;
            s_quiet_news_deadline = now + 300000000LL;
            return true;
        }
        if (picco_update_install_start(true) == ESP_OK) { s_state = 3; s_deadline = now + (int64_t)PICCO_UPDATE_INSTALL_WAIT_S * 1000000LL; return true; }
        s_state = 2;
        return false;
    }
    if (s_state == 4) {
        if (picco_apicards_busy()) return true;   /* join before OTA, no cap */
        if (quiet_news_start(plugged)) {
            s_state = 6;
            s_quiet_news_batches = 0;
            s_quiet_news_deadline = now + 300000000LL;
            return true;
        }
        if (picco_update_install_start(true) == ESP_OK) { s_state = 3; s_deadline = now + (int64_t)PICCO_UPDATE_INSTALL_WAIT_S * 1000000LL; return true; }
        s_state = 2;
        return false;
    }
    if (s_state == 6) {
        /* Dash News preload turn. muse_tick drives settle/
         * timeout (the sleep page never reaches the main tick).
         * Bounded: a stuck turn is cancelled, archive kept,
         * next wake retries - never deep-sleep mid-turn. */
        picco_muse_tick();
        picco_muse_state_t ms = {};
        picco_muse_get_state(&ms);
        if (ms.busy) {
            if (now <= s_quiet_news_deadline) return true;
            ESP_LOGW("picco.hub", "quiet news preload timed out: cancelling");
            picco_muse_cancel();
            s_news_prepend_pending = false;
        } else {
            int ready = news_preload_adopt();
            s_quiet_news_batches++;
            ESP_LOGI("picco.hub",
                     "quiet news preload: %d articles ready (batch %d)",
                     ready, s_quiet_news_batches);
            /* Plugged in, keep prompting dash toward 100 in this
             * wake; unplugged, one batch per wake tops up across
             * wakes (battery preservation). */
            int64_t cap_left_us =
                (int64_t)picco_sleep_quiet_cap_s(plugged) * 1000000LL -
                (now - s_quiet_start_us);
            if (plugged && ready > 0 && s_quiet_news_batches < 4 &&
                cap_left_us > 180000000LL && quiet_news_start(plugged)) {
                s_quiet_news_deadline = now + 300000000LL;
                return true;
            }
        }
        /* Hourly news-only wake ends here: OTA waits for a full
         * autosync wake (or plugged full sequence). */
        if (!s_quiet_news_only &&
            picco_update_install_start(true) == ESP_OK) { s_state = 3; s_deadline = now + (int64_t)PICCO_UPDATE_INSTALL_WAIT_S * 1000000LL; return true; }
        s_state = 2;
        return false;
    }
    if (s_state == 3) {
        picco_update_status_t up = {};
        picco_update_get_status(&up);
        if (!up.running || now > s_deadline) s_state = 2;   /* none, or it failed: sleep */
    }
    return s_state != 2;
}

static bool hub_tick_inner(void);

/* Any power-off (menu, Settings, low battery, the board's power_off) asks for
 * the sleep screen first, so the panel never freezes on whatever page was up. */
extern "C" void picco_ui_request_sleep(void) { if (!s_sleeping) s_sleep_req = true; }
extern "C" bool picco_ui_sleep_requested(void) { return s_sleep_req; }
/* The board's power_off fallback polls this: never force deep sleep over a
 * running sync (SD writes), MangaDex download (SD writes) or OTA install
 * (flash writes). */
extern "C" bool picco_ui_sleep_blocked(void)
{
    if (s_del_job.active || s_md_busy || s_comic_busy || s_offline_comics_busy ||
        s_open_busy || s_story_waiting || picco_apicards_busy() ||
        picco_briefing_busy()) return true;
    picco_sync_status_t sync_st = {};
    picco_sync_get_status(&sync_st);
    if (sync_st.running) return true;
    picco_update_status_t up = {};
    picco_update_get_status(&up);
    return up.running;
}

bool picco_hub_tick(void)
{
    /* Muse's idle auto-sleep only darkens the light and leaves the last page on
     * the e-ink, so it looked awake. Treat it as a real sleep: sleep screen, then deep sleep. */
    if (s_page != HUB_SLEEP && s_page != HUB_BOOT && (s_sleep_req || muse_state_asleep())) {
        s_sleep_req = false;
        s_sleeping = true;
        if (!s_active) {
            s_active = true;
            navigation_changed();
        }
        begin_sleep();
        return true;
    }
    bool keyed = false;
    uint8_t k;
    while (s_key_q && xQueueReceive(s_key_q, &k, 0) == pdTRUE) {
        if (k == PICCO_KEY_HOME) {
            if (!s_active) {
                s_active = true;
                navigation_changed();
                keyed = true;
            }
        } else if (s_active) {
            handle_key(k);
            keyed = s_page != HUB_MANGA_READ;
        }
    }
    /* Page-turn animation frames (~120 ms apart, partial refresh). */
    if (s_active && s_turn_frame < PICCO_QOL_TURN_FRAMES &&
        esp_timer_get_time() >= s_turn_next_us) {
        s_turn_frame++;
        s_turn_next_us = esp_timer_get_time() + 120000;
        request_draw();
        return true;
    }
    /* Dash Says: flash the sequence, one pad per tick step. */
    if (s_active && s_page == HUB_SAYS && esp_timer_get_time() >= s_says_next_us) {
        if (s_says_showing) {
            if (s_says.len < 0) s_says.len = 0;
            if (s_says.len > PICCO_SAYS_MAX) s_says.len = PICCO_SAYS_MAX;
            if (s_says_show_at < 0) s_says_show_at = 0;
            int on_ms = s_says.len > 20 ? 350 : s_says.len > 10 ? 450 : 650;
            int gap_ms = s_says.len > 10 ? 180 : 250;
            if (s_says_flash >= 0) {
                s_says_flash = -1;
                s_says_next_us = esp_timer_get_time() + (int64_t)gap_ms * 1000;
            } else if (s_says_show_at < s_says.len) {
                s_says_flash = s_says.seq[s_says_show_at++] % PICCO_SAYS_PADS;
                s_says_next_us = esp_timer_get_time() + (int64_t)on_ms * 1000;
            } else {
                s_says_showing = false;
                snprintf(s_says_msg, sizeof(s_says_msg), "Your turn: 0 of %d", s_says.len);
            }
            request_draw();
            return true;
        }
        if (s_says_flash >= 0) {
            s_says_flash = -1;
            request_draw();
            return true;
        }
    }
    return hub_tick_inner() || keyed;
}

/* Finish an async book open on the UI task: land in the reader (via the
 * fan transition), or go back where Harry was with the reason. */
static bool finish_async_open(void)
{
    if (!s_open_loading || !s_open_done) return false;
    s_open_loading = false;
    s_open_busy = false;
    s_open_done = false;
    if (s_open_err != ESP_OK) {
        ESP_LOGW("picco.hub", "couldn't open %s: %s", s_open_path, esp_err_to_name(s_open_err));
        strlcpy(s_doc_title, s_open_prev_title, sizeof(s_doc_title));
        s_page = s_open_return;
        navigation_changed();
        toast(s_open_err == ESP_ERR_TIMEOUT ? "That book took too long to open"
              : s_open_err == ESP_ERR_NOT_SUPPORTED ? "Couldn't read that book's format"
              : s_open_err == ESP_ERR_NO_MEM ? "Out of memory opening that book"
              : "Couldn't open this one (see the log)");
        request_draw();
        return true;
    }
    if (strcmp(s_open_path, s_doc_path) != 0) {
        s_doc_pct = -1;
        s_doc_left_chars = -1;
    }
    strlcpy(s_doc_path, s_open_path, sizeof(s_doc_path));
    s_last_page_valid = false;
    fontmap_apply(s_doc_path);
    s_feed_pos = s_feed_count = 0;
    picco_news_mark_read(s_doc_path);
    s_rmenu = false;
    s_zoom_q = 0;
    s_doc_manga = false;
    s_cont_cover_state = 0;
    {   /* the first few books say how to turn pages */
        nvs_handle_t hh;
        uint8_t n = 0;
        if (nvs_open("picco_cfg", NVS_READWRITE, &hh) == ESP_OK) {
            nvs_get_u8(hh, "hints", &n);
            if (n < 3) {
                s_hint_until_us = esp_timer_get_time() + 5000000;
                nvs_set_u8(hh, "hints", (uint8_t)(n + 1));
                nvs_commit(hh);
            }
            nvs_close(hh);
        }
    }
    s_open_target = HUB_TEXT_READ;
    s_open_frame = 0;
    s_page = HUB_OPENING;   /* fan transition, then the page */
    navigation_changed();
    save_ui_state();
    request_draw();
    return true;
}

static bool hub_tick_inner(void)
{
    {   /* night dim flips at the schedule edges (checked ~1/min) */
        static int64_t s_night_check_us = 0;
        int64_t now_us = esp_timer_get_time();
        if (now_us >= s_night_check_us) {
            s_night_check_us = now_us + 60000000LL;
            if (s_page != HUB_SLEEP && s_page != HUB_BOOT) night_apply();
        }
    }
    if (s_endcard && s_endcard_until_us) {
        static int s_cd_seen = -1;
        int left = (int)((s_endcard_until_us - esp_timer_get_time()) / 1000000);
        if (left <= 0) { s_endcard_until_us = 0; endcard_action(0); return true; }
        if (left != s_cd_seen) { s_cd_seen = left; request_draw(); return true; }
    }
    if (pomo_tick()) return true;   /* Focus counts down off-page too */
    if (s_active && s_page == HUB_TETRIS && tetris_tick()) return true;
    if (s_active && s_page == HUB_WORDS && words_tick()) return true;
    if (s_active && s_page == HUB_CANTONESE && cantonese_tick()) return true;
    if (s_active && s_page == HUB_LOCK && lock_tick()) return true;
    if (s_active && s_page == HUB_STOCKS && stocks_tick()) return true;
    if (s_active && s_page == HUB_BTREMOTE && btremote_tick()) return true;
    if (s_del_job.active) {
        for (int k = 0; k < 4 && s_del_job.at < s_del_job.n; k++, s_del_job.at++) {
            const char *path = s_del_job.paths[s_del_job.at];
            if (s_del_job.kind != 0) {
                picco_fmt_forget(path);
                picco_reader_forget(path);
                if (s_del_job.dirs[s_del_job.at] ? remove_tree(path)
                                                 : remove(path) == 0) {
                    picco_lib_note_deleted(path, s_del_job.dirs[s_del_job.at]);
                    s_del_job.done++;
                }
            } else {
                picco_news_delete_now(path);
                s_del_job.done++;
            }
        }
        if (s_del_job.at >= s_del_job.n) {
            s_del_job.active = false;
            /* Only relist the shelf Harry is still looking at: he may
             * have wandered Home/to another list while it ran, and
             * rebuilding s_items under that page corrupts its rows. */
            bool still_here = s_page == HUB_LIST &&
                              s_cur_lib == s_del_job.lib &&
                              strcmp(s_cur_dir, s_del_job.dir) == 0;
            if (still_here && s_del_job.kind != 0) {
                clear_thumbs();
                s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
                manga_compute_read_states();
                s_lane_offset = 0;
                if (s_list_focus >= s_item_count) s_list_focus = s_item_count - 1;
                if (s_list_offset >= list_page_bound()) s_list_offset = 0;
            } else if (still_here) {
                relist_news();
            }
            refresh_counts(true);
            char msg[56];
            snprintf(msg, sizeof(msg), "Deleted %d read %s",
                     s_del_job.done, s_del_job.kind == 1 ? "chapters" : s_del_job.kind == 2 ? "books" : "articles");
            toast(msg);
        } else if (s_del_job.at % 12 == 0) {
            char msg[48];
            snprintf(msg, sizeof(msg), "Deleting %d/%d...",
                     s_del_job.at, s_del_job.n);
            toast(msg);
        }
        request_draw();
        return true;
    }
    if (finish_async_open()) return true;
    if (picco_usbdrive_poll_ejected()) {
        refresh_counts(true);
        s_cont_cover_state = 0;   /* re-check the Continue doc/cover */
        toast("Ejected: card back on the Picco");
        request_draw();
    }
    /* A finished MangaDex download opens in the manga reader (the
     * worker only set the flag; UI work stays on this task). If the
     * user already left the page (sleep screen), the chapter simply
     * waits in Manga instead of hijacking the screen. */
    if (s_md_open_pending && !s_md_busy) {
        s_md_open_pending = false;
        refresh_counts(true);   /* new chapter the index doesn't know */
        if (s_page == HUB_MANGADEX) {
            char dir[192], series_dir[192];
            strlcpy(dir, s_md_open_dir, sizeof(dir));
            strlcpy(series_dir, dir, sizeof(series_dir));
            char *slash = strrchr(series_dir, '/');
            if (slash) *slash = '\0';
            open_library(PICCO_LIB_MANGA, series_dir);  /* Back lands here */
            if (!open_document(dir, true, 0, true)) {
                toast("Saved - find it in Manga");
                enter_page(HUB_MANGADEX);
            }
            return true;
        }
        toast("Chapter saved in Manga");
    }
    /* Any brightness change (sliders, keys) becomes the retained level. */
    {
        uint8_t bri = 0, warm = 0;
        picco_frontlight_get(&bri, &warm);
        if (bri > 0 && bri != s_fl_level) { s_fl_level = bri; save_ui_state(); }
    }
    /* Debounced: contact bounce used to flicker the light and save
     * UI state on every bounce. */
    if (picco_slide_debounce_feed(&s_slide_debounce, picco_slide_switch_on(),
                                  esp_timer_get_time())) {
        s_last_slide_sw = s_slide_debounce.accepted;
        apply_light_switch(s_last_slide_sw);
        save_ui_state();
        if (s_active && s_page == HUB_FRONTLIGHT) return true;
    }
    if (s_active && s_page == HUB_BOOT) {
        if (++s_boot_frame >= s_boot_frames) finish_boot();
        return true;
    }
    if (s_page == HUB_SLEEP) {
        /* Awake on the Dash sleep screen (quiet sync / OTA wait): the
         * lock card rotates every 15 s, partial-refresh only. The
         * normal path deep-sleeps in ~1.5 s, long before this fires,
         * and battery guardian already gates the quiet wake itself. */
        if (s_cfg.sleep == 3 && s_lock_next_us &&
            esp_timer_get_time() >= s_lock_next_us) {
            if (s_lock_count <= 0) build_lock_cards();
            s_lock_idx = picco_lock_next(s_lock_idx, s_lock_count, 1);
            s_lock_next_us = esp_timer_get_time() + 15000000LL;
            request_draw();
        }
        /* Woke on the timer: stay up (screen untouched but for the sleep screen)
         * until Wi-Fi has joined and the sync is done, then sleep again. */
        if (s_living_wake && quiet_sync_step()) return false;
        /* Never deep-sleep mid-sync: the sleep screen shows, syncing finishes
         * first, however long the chapter takes. Same for a MangaDex
         * chapter download (bounded pages, each with a timeout). */
        picco_sync_status_t sync_st = {};
        picco_sync_get_status(&sync_st);
        if (sync_st.running || s_md_busy || s_open_busy || s_del_job.active ||
            s_comic_busy || s_offline_comics_busy || s_story_waiting ||
            picco_apicards_busy() || picco_briefing_busy()) {
            /* SD/flash writers finish first: deep sleep mid-write
             * could tear the file it was writing. But the wait is
             * capped (10 min unplugged, 20 plugged, +60 s grace
             * after stopping sync): a wedged writer must not keep
             * the device awake until the battery dies - that is
             * exactly how a night in "sleep" drains it. */
            if (!s_writer_wait_since) s_writer_wait_since = esp_timer_get_time();
            muse_power_t pw = muse_state_power();
            int64_t cap_us = (int64_t)picco_sleep_quiet_cap_s(pw.usb || pw.charging) * 1000000LL;
            int64_t waited = esp_timer_get_time() - s_writer_wait_since;
            if (waited > cap_us + 60000000LL) {
                ESP_LOGW("picco.hub", "sleep: writer still busy past cap; sleeping anyway");
                s_writer_wait_since = 0;
                arm_sleep_timer();
                picco_enter_deep_sleep();
            }
            if (waited > cap_us) picco_sync_stop();
            static int s_sync_redraw = 0;
            if (++s_sync_redraw >= 40) { s_sync_redraw = 0; request_draw(); }   /* progress, ~every 10 s */
            return false;
        }
        s_writer_wait_since = 0;   /* writers done: next attempt starts fresh */
        /* Never deep-sleep mid-OTA either (flash writes), but cap the wait:
         * a stuck up.running must not pin the device awake. */
        picco_update_status_t up = {};
        picco_update_get_status(&up);
        if (up.running) {
            if (!s_ota_wait_until_us) s_ota_wait_until_us = esp_timer_get_time() +
                (int64_t)PICCO_UPDATE_INSTALL_WAIT_S * 1000000LL;
            if (esp_timer_get_time() < s_ota_wait_until_us) {
                static int s_ota_redraw = 0;
                if (++s_ota_redraw >= 40) { s_ota_redraw = 0; request_draw(); }
                return false;
            }
        } else {
            s_ota_wait_until_us = 0;
        }
        if (++s_sleep_ticks >= 6) {   /* ~1.5 s: the sleep screen is on the panel */
            picco_safemode_clean_sleep();   /* quiet-wake sleep is clean too (no-op in safe mode) */
            arm_sleep_timer();
            picco_enter_deep_sleep();
        }
        return false;
    }
    if (s_page == HUB_OPENING) {
        if (s_open_loading) {   /* dash thinks while the worker converts/parses */
            s_open_frame = (s_open_frame + 1) % 3;
            return true;
        }
        if (++s_open_frame >= 3) s_page = s_open_target;
        return true;
    }
    /* Pairing: the Muse face carries the prompt, so show it until it's answered. */
    if (muse_link_state() == MUSE_LINK_CONFIRM) {
        if (s_active) {
            s_active = false;
            s_pair_face = true;
            navigation_changed();
            return true;
        }
    } else if (s_pair_face) {
        s_pair_face = false;
        s_active = true;
        navigation_changed();
        return true;
    }
    /* Read news goes a minute after you leave it (never the article that's open). */
    static int64_t s_purge_us = 0;
    int64_t t_us = esp_timer_get_time();
    if (!picco_safemode_active() && t_us - s_purge_us > 15 * 1000000LL && picco_sd_mounted()) {
        s_purge_us = t_us;
        bool reading = s_page == HUB_TEXT_READ || s_page == HUB_OPENING;
        if (picco_news_purge(reading ? s_doc_path : NULL) > 0) {
            if (!reading && doc_is_news()) {   /* the Continue card mustn't point at a deleted file */
                struct stat dst;
                if (stat(s_doc_path, &dst) != 0) {
                    forget_continue_doc();   /* %/minutes/cover too */
                    save_ui_state();
                }
            }
            if (s_page == HUB_LIST && s_cur_lib == PICCO_LIB_NEWS) {
                relist_news();
                if (s_active) return true;
            }
        }
    }
    if (s_hint_until_us && esp_timer_get_time() > s_hint_until_us) {   /* the page-turn hint goes */
        s_hint_until_us = 0;
        if (s_active && (s_page == HUB_TEXT_READ || s_page == HUB_MANGA_READ)) return true;
    }
    /* Thirty seconds after start-up and still offline: say how to get
     * on Wi-Fi, once. Still joining is not offline - check again in
     * 30 s instead of a false alarm; a failed join says so. */
    if (s_net_hint_at_us && esp_timer_get_time() > s_net_hint_at_us) {
        muse_wifi_status_t w = {};
        muse_wifi_status(&w);
        int hint = picco_qol_wifi_hint((int)w.state);
        if (hint == 0 && w.state == MUSE_WIFI_CONNECTING) {
            s_net_hint_at_us = esp_timer_get_time() + 30000000LL;
        } else {
            s_net_hint_at_us = 0;
            if (hint && s_active && s_page != HUB_SLEEP) {
                if (hint == 2 && w.ssid[0]) {
                    char msg[96];
                    snprintf(msg, sizeof(msg),
                             "Couldn't join %s: Connect > Wi-Fi and Muse", w.ssid);
                    toast(msg);
                } else {
                    toast("No Wi-Fi: Connect > Wi-Fi and Muse");
                }
            }
        }
    }
    /* Phone upload is an unauthenticated LAN write page: never leave
     * it running. Ten idle minutes (no file moving) stops it. */
    if (picco_upload_running() &&
        picco_qol_upload_idle(picco_upload_last_activity_us(),
                              esp_timer_get_time(), 600000000LL)) {
        picco_upload_stop();
        ESP_LOGI("picco.hub", "phone upload idle 10 min: stopped");
        if (s_active && s_page != HUB_SLEEP) toast("Phone upload off (idle)");
        return true;
    }
    int64_t now_us = esp_timer_get_time();
    if (picco_pending_key_stale(s_pending_key, s_pending_page, (int)s_page,
                                s_quick || s_endcard || s_page == HUB_SLEEP))
        s_pending_key = 0;   /* touched away / overlay / sleep: never turn the new page */
    if (picco_pending_key_fires(s_pending_key, s_pending_page, (int)s_page,
                                s_quick || s_endcard, now_us - s_pending_at_us)) {
        int k = s_pending_key;
        s_pending_key = 0;
        apply_key(k);   /* single press: prev/next page */
        return true;
    }
    /* Toast expiry and dash's blink, Home only (each costs a partial refresh). */
    if (s_toast[0] && now_us > s_toast_until_us) {
        s_toast[0] = '\0';
        return true;
    }
    /* Header clock/battery: one redraw when the minute rolls, so a static
     * page (reading) doesn't show a stale clock. Present diffs it down to
     * the digit window. */
    {
        static int s_hdr_minute = -2;
        time_t now_s = time(nullptr);
        struct tm lt = {};
        localtime_r(&now_s, &lt);
        int minute = lt.tm_year + 1900 >= 2025 ? lt.tm_hour * 60 + lt.tm_min : -1;
        if (minute != s_hdr_minute) {
            bool first = s_hdr_minute == -2;
            s_hdr_minute = minute;
            if (!first && s_active && s_page != HUB_BOOT && s_page != HUB_OPENING)
                return true;
        }
    }
    if (s_active && (s_page == HUB_HOME || s_page == HUB_ASSIST || s_page == HUB_PET ||
                     s_page == HUB_LOCK) && now_us > s_pet_next_us) {
        /* Longer idle animation: 8-beat pose cycle at ~1.2 s a beat
         * (SD packs tick at their own fps). E-ink partial refresh
         * each beat; Harry said battery is not a concern. */
        int64_t step = s_anim_pack[0] && anim_load_pack()
                           ? (int64_t)picco_anim_frame_ms(&s_anim_cfg) * 1000
                           : (s_page == HUB_ASSIST ? 900000 : 1200000);
        s_pet_next_us = now_us + step;
        pet_frame_advance();
        return true;
    }
    if (s_active && make_visible_thumbs(3)) return true;
    if (s_active && s_page == HUB_PAIR) {
        picco_pair_status_t ps = {};
        picco_pair_get_status(&ps);
        if (ps.seq != s_pair_seq_seen) {
            s_pair_seq_seen = ps.seq;
            if (ps.url[0]) make_qr(ps.url);
            return true;
        }
    }
    if (s_active && s_page == HUB_ASSIST && !picco_ai_busy() &&
        !s_assist_answering &&
        s_ask_rotate_us && now_us - s_ask_rotate_us > 15000000LL) {
        ask_shuffle_prompts(s_assist_answering);   /* rotating prompts */
        return true;
    }
    if (s_assist_pend && !picco_ai_busy()) {
        s_assist_pend = false;
        s_assist_scroll = 0;
        s_assist_next = 0;   /* stale page offset into the old answer */
        s_assist_hist_n = 0;
        s_ask_prompts_set = false;
        /* Reopening Ask shows its answer only if it really sent. */
        s_assist_answering =
            assist_send_now(s_assist_pend_task, s_assist_pend_q);
        if (s_active && s_page == HUB_ASSIST) return true;
    }
    {
        picco_ai_status_t ai = {};
        picco_ai_get_status(&ai);
        if (ai.seq != s_ai_seq_seen) {
            s_ai_seq_seen = ai.seq;
            bool suggestions = ai.sugg_seq != s_sugg_seen;   /* the quiet suggestions came, not an answer */
            s_sugg_seen = ai.sugg_seq;
            if (!suggestions && !ai.busy && ai.ok) {
                if (strcmp(ai.task, "app") == 0) save_ai_app(picco_ai_text());
                if (strcmp(ai.task, "note") == 0 && picco_sd_mounted()) {   /* dash's next sleep-screen line */
                    /* Clean to the one line the lock card shows, then
                     * tmp + .bak swap: truncate-in-place lost the old
                     * note on a torn write, and a missing state dir
                     * silently dropped the new one. */
                    char clean[160];
                    if (picco_lock_clean_note(picco_ai_text(), clean,
                                              sizeof(clean))) {
                        mkdir("/sdcard/.picco_state", 0775);
                        story_write_file("/sdcard/.picco_state/note.txt",
                                         clean, strlen(clean));
                    }
                }
            }
            if (s_active && s_page == HUB_ASSIST) return true;
        }
    }
    if (s_active && s_page == HUB_STORE) {
        /* Apps & Store's Get-more preview follows the catalog too, and a
         * finished install rescans so the new app joins the grid. */
        picco_store_status_t st = {};
        picco_store_get_status(&st);
        if (st.seq != s_store_seq_drawn) {
            s_store_seq_drawn = st.seq;
            if (!st.busy) {
                store_reload();
                if (s_page == HUB_APPS) scan_apps_preserving();
            }
            return true;
        }
    }
    if (s_active && s_page == HUB_COMICS && s_comic_busy &&
        s_comic_started_us) {
        int secs = (int)((esp_timer_get_time() - s_comic_started_us) / 1000000);
        if (secs != s_comic_shown_s) { s_comic_shown_s = secs; return true; }
    }
    if (s_active && s_page == HUB_APP &&
        (strcmp(app_type(), "dashboard") == 0 ||
         strcmp(app_type(), "weather") == 0)) {
        picco_store_status_t st = {};
        picco_store_get_status(&st);
        if (st.seq != s_store_seq_drawn) { s_store_seq_drawn = st.seq; return true; }
    }
    if (s_timer_end_us) {
        int left = timer_left_s();
        if (left <= 0) {
            s_timer_end_us = 0;
            s_timer_left_drawn = -1;
            toast("Time's up! Nice focus");
            return true;
        }
        bool visible = (s_page == HUB_APP && strcmp(app_type(), "timer") == 0) ||
                       (s_page == HUB_POMO && s_timer_mode == 0);
        if (s_active && visible && left != s_timer_left_drawn) {
            s_timer_left_drawn = left;   /* the full-screen clock: every second */
            return true;
        }
    }
    if (s_sw_start_us && s_active &&
        ((s_page == HUB_APP && strcmp(app_type(), "stopwatch") == 0) ||
         (s_page == HUB_POMO && s_timer_mode == 1))) {
        int secs = (int)(stopwatch_us() / 1000000);
        if (secs != s_timer_left_drawn) { s_timer_left_drawn = secs; return true; }
    }
    if (s_active && s_page == HUB_CONNECT) {
        picco_update_status_t up = {};
        picco_update_get_status(&up);
        if (up.running) return true;
    }
    if (s_active && (s_page == HUB_SAFE || s_page == HUB_UPDATES)) {
        /* Manual check/sync progress on the safe page, only on change. */
        static char last_safe[384];
        picco_update_status_t up = {};
        picco_update_get_status(&up);
        picco_sync_status_t sy = {};
        picco_sync_get_status(&sy);
        char cur[384];
        snprintf(cur, sizeof(cur), "%d|%d|%d|%d|%.95s|%.39s|%.39s|%.39s|%d|%.95s",
                 up.running, up.progress, up.update_available, up.version_count,
                 up.status, up.latest_version, up.pin_version, up.prev_version,
                 sy.running, sy.status);
        if (strcmp(last_safe, cur) != 0) {
            strlcpy(last_safe, cur, sizeof(last_safe));
            return true;
        }
    }
    if (!picco_safemode_active()) {
        if (now_us > 60000000LL) picco_update_mark_healthy();   /* up a minute: the build works */
        /* 120 s stable with the UI up: this boot is proven, clear the
         * bad-boot counter. Safe mode never proves itself by sitting. */
        if (now_us > (int64_t)PICCO_SAFEMODE_HEALTHY_S * 1000000LL && s_page != HUB_BOOT)
            picco_safemode_mark_healthy();
    }
    auto_sync_tick(now_us);
    {
        picco_sync_status_t st = {};
        picco_sync_get_status(&st);
        if (st.seq != s_sync_seq_seen && !st.running) {   /* a sync just finished */
            s_sync_seq_seen = st.seq;
            /* Counts too when nothing downloaded: a mirror pass that
             * only deleted left Home's badges counting ghosts. A
             * finished sync rebuilt the index: it is the truth again
             * over any local-add/delete scan. */
            if (st.ok) s_counts_scanned = false;
            /* A failed sync may still have landed/deleted files
             * before it died; the cached scan can't know. */
            refresh_counts(!st.ok || st.downloaded > 0);
            if (st.downloaded > 0) {
                bool reading = s_page == HUB_TEXT_READ || s_page == HUB_MANGA_READ;
                if (s_active && !reading && (st.automatic || s_page == HUB_LIST)) {
                    char msg[48];
                    snprintf(msg, sizeof(msg), "%d new from Drive", st.downloaded);
                    toast(msg);
                }
            }
            /* Download from Books/Manga (or the merged list): the shelf
             * rescans itself when the sync lands, no Refresh tap needed. */
            if (s_active && s_page == HUB_LIST && s_cur_lib != PICCO_LIB_NEWS &&
                strcmp(s_list_title, "Search") != 0) {   /* don't yank Search results away */
                clear_thumbs();
                if (s_cur_lib == PICCO_LIB_RECENT) build_recent_favorites();
                else {
                    memset(s_item_fav, 0, sizeof(s_item_fav));
                    s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
    manga_compute_read_states();
                }
                if (s_list_focus >= s_item_count) s_list_focus = s_item_count - 1;
                if (s_list_offset >= s_item_count)
                    s_list_offset = s_item_count > 0 ? ((s_item_count - 1) / 9) * 9 : 0;
                return true;
            }
            if (s_active && (s_page == HUB_HOME || s_page == HUB_SYNC)) return true;
        }
    }
    {
        picco_sources_status_t ss = {};
        picco_sources_get_status(&ss);
        if (ss.seq != s_src_seq_seen) {
            s_src_seq_seen = ss.seq;
            if (!ss.busy) {
                picco_sources_apply_catalogs();   /* catalogs you switched on show under Catalog */
                if (s_opds_srv >= picco_opds_server_count()) s_opds_srv = 0;
            }
            if (s_active && s_page == HUB_SYNC) return true;
        }
    }
    if (s_active && s_page == HUB_SYNC) {
        static char last[96];
        picco_sync_status_t st = {};
        picco_sync_get_status(&st);
        if (strcmp(last, st.status) != 0) {
            strlcpy(last, st.status, sizeof(last));
            return true;   /* only when the status line changed */
        }
        return false;
    }
    picco_muse_tick();   /* settle/timeout for a live dash turn */
    if (story_tick()) return true;   /* land/fall back a story chapter */
    /* Articles update every hour (Harry), awake too: Dash News
     * left open past the archive's hour prepends a fresh batch in
     * the background (page shifts, current article stays). Open
     * already refreshes stale; this covers staying on the page.
     * Attempts throttled so an offline dash isn't hammered. */
    if (s_active && s_page == HUB_MUSE_CHAT && s_news_mode &&
        !news_themed() && s_news_archive && s_news_archive[0] &&
        !s_news_prepend_pending && !s_news_append_pending &&
        picco_news_stale((int64_t)time(nullptr),
                         s_news_archive_epoch, 3600)) {
        static int64_t s_news_hourly_try_us = 0;
        int64_t now_us = esp_timer_get_time();
        picco_muse_state_t ms = {};
        picco_muse_get_state(&ms);
        if (!ms.busy && now_us - s_news_hourly_try_us > 600000000LL) {
            s_news_hourly_try_us = now_us;
            news_start_prepend(false);
        }
    }
    if (s_active && s_page == HUB_MUSE_CHAT) {
        picco_muse_state_t st = {};
        picco_muse_get_state(&st);
        static uint32_t brief_seq_drawn = 0;
        if (st.busy != s_muse_busy_drawn || st.seq != s_muse_seq_drawn ||
            picco_briefing_seq() != brief_seq_drawn) {
            s_muse_busy_drawn = st.busy;
            s_muse_seq_drawn = st.seq;
            brief_seq_drawn = picco_briefing_seq();
            return true;   /* only when the reply/status changed */
        }
        return false;
    }
    return false;
}

void picco_hub_on_button(unsigned btn_mask)
{
    if (!s_active) return;
    s_keys_used = true;
    if (s_page == HUB_TEXT_READ) {
        if (btn_mask & MUSE_BTN_UP) reader_turn(-1);
        else if (btn_mask & MUSE_BTN_DOWN) reader_turn(1);
    } else if (s_page == HUB_MANGA_READ) {
        if (btn_mask & MUSE_BTN_UP) manga_turn(-1);
        else if (btn_mask & MUSE_BTN_DOWN) manga_turn(1);
    } else if (s_page == HUB_TETRIS) {
        if (btn_mask & MUSE_BTN_UP) tetris_action(0);
        else if (btn_mask & MUSE_BTN_DOWN) tetris_action(1);
    } else if (s_page == HUB_WORDS) {
        if (btn_mask & (MUSE_BTN_UP | MUSE_BTN_DOWN)) words_action(9);
    } else if (s_page == HUB_CANTONESE) {
        if (btn_mask & (MUSE_BTN_UP | MUSE_BTN_DOWN)) cantonese_action(0);
    } else if (s_page == HUB_STOCKS) {
        if (btn_mask & MUSE_BTN_UP) apply_key(PICCO_KEY_UP);
        else if (btn_mask & MUSE_BTN_DOWN) apply_key(PICCO_KEY_DOWN);
    } else if (s_page == HUB_COMICS) {
        if (btn_mask & MUSE_BTN_UP) comic_turn(-1);
        else if (btn_mask & MUSE_BTN_DOWN) comic_turn(1);
    } else if (s_page == HUB_REDDIT) {
        if (btn_mask & MUSE_BTN_UP) reddit_turn(-1);
        else if (btn_mask & MUSE_BTN_DOWN) reddit_turn(1);
    } else if (s_page == HUB_LIST) {
        bool lanes = lane_view() && !compact_view();
        int per = lanes ? 9 : list_per_page();
        int &off = lanes ? s_lane_offset : s_list_offset;
        int bound = lanes ? lane_page_count() : list_page_bound();
        if (btn_mask & MUSE_BTN_UP) {
            off = (off >= per) ? (off - per) : 0;
            request_draw();
        } else if ((btn_mask & MUSE_BTN_DOWN) && off + per < bound) {
            off += per;
            request_draw();
        }
    }
}

/* Swipes in the Hub stay in the Hub (Settings is under Connect > Wi-Fi). */
bool picco_hub_swipe(int dx, int dy, int y0)
{
    if (!s_active) return false;
    bool vertical = abs(dy) > abs(dx);
    if (s_endcard) return true;   /* card choices are taps */
    if (s_quick) {
        if (vertical && dy < 0) { s_quick = false; apply_orientation(); request_draw(); }
        return true;
    }
    if (vertical && dy > 0 && y0 < 80 && quick_allowed()) {
        quick_toggle();   /* swipe down from the top: quick settings */
        return true;
    }
    /* In a book or manga, a swipe down from the top opens its menu; any swipe closes it. */
    if (s_page == HUB_TEXT_READ || s_page == HUB_MANGA_READ) {
        if (s_rmenu) {
            s_rmenu = false;
            apply_orientation();
            request_draw();
            return true;
        }
        if (vertical && dy > 0 && y0 < 140) {
            s_rmenu = true;
            apply_orientation();   /* menu is upright; reader sideways */
            s_hint_until_us = 0;
            request_draw();
            return true;
        }
    }
    switch (s_page) {
    case HUB_PET:
        if (vertical && dy < 0) pet_action(ACT_PICCO_PET_FEED);
        else if (vertical) pet_action(ACT_PICCO_PET_NAP);
        else pet_action(ACT_PICCO_PET_PLAY);
        return true;
    case HUB_TEXT_READ:
        note_reading_today();
        if (vertical && doc_is_news()) open_neighbor_article(dy < 0 ? 1 : -1);   /* the feed */
        else reader_turn((vertical ? dy : dx) < 0 ? 1 : -1);                    /* a page */
        return true;
    case HUB_MANGA_READ:
        /* Same as every reader: swipe up/left next, down/right back. */
        manga_turn((vertical ? dy : dx) < 0 ? 1 : -1);
        return true;
    case HUB_TETRIS:
        /* Landscape swipes, in portrait deltas: the holder's left is
         * dy < 0, their down is dx < 0. Sideways moves, down slams,
         * up rotates. */
        if (abs(dy) >= abs(dx)) tetris_action(dy < 0 ? 0 : 1);
        else tetris_action(dx < 0 ? 3 : 2);
        return true;
    case HUB_WORDS:
        words_action(0);   /* a swipe is a tap: celebrate / ignored */
        return true;
    case HUB_CANTONESE:
        cantonese_action(0);   /* a swipe presses the primary button */
        return true;
    case HUB_REDDIT:
        reddit_turn((vertical ? dy : dx) < 0 ? 1 : -1);
        return true;
    case HUB_COMICS:
        if (s_comic_zoom) return true;   /* drag pans instead */
        /* Doomscroll: swipe up/left for the next older comic. */
        comic_turn((vertical ? dy : dx) < 0 ? 1 : -1);
        return true;
    case HUB_LOCK:
        /* Scrollable cards: swipe up/left next, down/right previous. */
        lock_action((vertical ? dy : dx) < 0 ? 2 : 1);
        return true;
    case HUB_STORY:
        if (s_story_view == 1)
            story_action((vertical ? dy : dx) < 0 ? 6 : 5);
        return true;
    case HUB_STOCKS:
        /* Swipe moves the watchlist selection, like the side buttons. */
        apply_key((vertical ? dy : dx) < 0 ? PICCO_KEY_DOWN : PICCO_KEY_UP);
        return true;
    case HUB_FRONTLIGHT:
        if (!vertical) {   /* drag a bar: the one the swipe started on (warmth is the lower one) */
            uint8_t bri = 0, warm = 0;
            picco_frontlight_get(&bri, &warm);
            int delta = dx * 100 / (g_w - 2 * SLIDER_X);
            if (y0 >= 300) {
                int v = warm + delta;
                frontlight_user_set(bri, (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v), false);
            } else {
                int v = frontlight_shown_bri(bri) + delta;
                frontlight_user_set((uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v), warm, true);
            }
            request_draw();
        }
        return true;
    case HUB_MUSE_CHAT:
        if ((vertical ? dy < 0 : dx < 0)) { news_next_action(); return true; }
        else if (s_news_page > 0) {
            if (s_news_mode) news_set_page(s_news_page - 1);
            else s_news_page--;
        }
        request_draw();
        return true;
    case HUB_APPS:
        if ((s_apps_page + 1) * APPS_PER_PAGE < s_app_count && (vertical ? dy < 0 : dx < 0)) s_apps_page++;
        else if (s_apps_page > 0 && (vertical ? dy > 0 : dx > 0)) s_apps_page--;
        if (s_apps_focus / APPS_PER_PAGE != s_apps_page)
            s_apps_focus = s_apps_page * APPS_PER_PAGE;
        request_draw();
        return true;
    case HUB_LIST:
        {   /* Swipe any direction pages: up/left next, down/right prev. */
            int dir = (vertical ? dy : dx) < 0 ? 1 : -1;
            int per = list_per_page();
            bool lanes = lane_view() && !compact_view();
            if (lanes) per = 9;
            int &off = lanes ? s_lane_offset : s_list_offset;
            int bound = lanes ? lane_page_count() : list_page_bound();
            if (dir > 0 && off + per < bound) off += per;
            else if (dir < 0) off = off >= per ? off - per : 0;
            request_draw();
        }
        return true;
    case HUB_APP:
    case HUB_SETTINGS:
    case HUB_CONNECT:
    case HUB_OPDS:
    case HUB_MANGADEX:
    case HUB_HIGHLIGHTS:
    case HUB_STATS:
    case HUB_UPDATES:
    case HUB_SYNC:
    case HUB_ASSIST:
        /* Consistency: swipe up/left = next/down, down/right =
         * prev/up, same as side buttons on these pages. */
        apply_key((vertical ? dy : dx) < 0 ? PICCO_KEY_DOWN
                                            : PICCO_KEY_UP);
        return true;
    default:
        return true;
    }
}

void picco_hub_on_open_settings(void (*cb)(void))
{
    s_open_settings_cb = cb;
}

}  // namespace muse_eink
