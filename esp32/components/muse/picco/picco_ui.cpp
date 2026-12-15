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

#include "picco_ui.h"
#include "picco_hw.h"
#include "picco_muse_text.h"
#include "picco_opds.h"
#include "picco_reader.h"
#include "picco_formats.h"
#include "picco_sync.h"
#include "picco_update.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sleep.h"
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
};

enum KbTarget {
    KB_NONE = 0,
    KB_MUSE_PROMPT,
    KB_OPDS_SEARCH,
};

/* Action IDs (200+ so they never collide with Face <100 or Settings 100..199) */
enum : freeink::ui::ActionId {
    ACT_PICCO_BACK = 200,
    ACT_PICCO_HOME = 201,
    ACT_PICCO_TILE_BASE = 210,      /* HI_COUNT home items */
    ACT_PICCO_ITEM_BASE = 230,      /* up to 10 visible list rows */
    ACT_PICCO_LIST_PREV = 245,
    ACT_PICCO_LIST_NEXT = 246,
    ACT_PICCO_READ_PREV = 247,
    ACT_PICCO_READ_NEXT = 248,
    ACT_PICCO_MUSE_TYPE = 250,
    ACT_PICCO_MUSE_QUICK1 = 251,
    ACT_PICCO_MUSE_QUICK2 = 252,
    ACT_PICCO_OPDS_SRV_NEXT = 255,
    ACT_PICCO_OPDS_SEARCH = 256,
    ACT_PICCO_OPDS_ROW_BASE = 260,  /* up to 8 visible OPDS entries */
    ACT_PICCO_SYNC_NOW = 270,
    ACT_PICCO_SYNC_RSS = 271,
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
};

static bool s_active = true;
static HubPage s_page = HUB_HOME;
static HubPage s_kb_return = HUB_HOME;
static KbTarget s_kb_target = KB_NONE;
static void (*s_open_settings_cb)(void) = nullptr;

static picco_lib_t s_cur_lib = PICCO_LIB_NEWS;
static char s_cur_dir[192] = "/sdcard/news";
static picco_item_t s_items[PICCO_LIST_MAX];
static int s_item_count = 0;
static int s_list_offset = 0;
static size_t s_last_page_chars = 650;

static int s_opds_srv = 0;
static picco_opds_entry_t s_opds_entries[PICCO_OPDS_MAX_ENTRIES];
static int s_opds_count = 0;
static char s_opds_status[96] = "Tap a server or Search";
static bool s_opds_busy = false;

static char s_kb_buf[160];
static freeink::ui::KeyboardEntry s_kb_entry;
static const freeink::ui::KeyboardLayout *s_kb_layout = nullptr;

static bool s_last_slide_sw = false;

/* Button navigation: the focused Home tile and list row (-1 = the Back button). */
static int s_home_focus = 0;
static int s_list_focus = 0;
static bool s_keys_used = false;   /* show the focus once a physical key has been used */
static QueueHandle_t s_key_q = nullptr;

/* Home items, in focus order: the Continue card, six rows, then the bottom bar. */
enum HomeItem {
    HI_CONTINUE = 0, HI_TODAY, HI_BOOKS, HI_MANGA, HI_ASK, HI_CATALOG, HI_FACE,
    HI_CONNECT, HI_SYNC, HI_LIGHT, HI_SETTINGS, HI_SLEEP, HI_COUNT
};

/* The open (or last) document, for resume and the Continue card. */
static char s_doc_path[192];
static char s_doc_title[64];
static bool s_doc_manga = false;
static int s_doc_pct = -1;
static int s_manga_page_saved = 0;

static HubPage s_resume_page = HUB_HOME;
static int s_restore_manga_page = -1;   /* shown once the boot animation ends */
static bool s_manga_repaint = false;    /* a frame drew over the manga image */
static int s_boot_frame = 0;
static int s_boot_frames = 6;
static bool s_waking = false;
static uint8_t s_fl_level = 50;         /* the light's level while the slide switch has it on */
static int s_counts[3] = {0, 0, 0};     /* news, books, manga */
static int s_connect_focus = 0;

/* Reading settings (NVS "picco_cfg"). */
struct PiccoCfg {
    uint8_t font;      /* 0 sans, 1 pixel */
    uint8_t size;      /* 0..3 */
    uint8_t zones;     /* 0 left/right, 1 top/bottom, 2 off */
    uint8_t refresh;   /* index into REFRESH_PAGES */
    uint8_t sleep;     /* 0 book cover, 1 clock, 2 keep the page */
};
static PiccoCfg s_cfg = {0, 1, 0, 2, 0};
enum { SET_FONT, SET_SIZE, SET_ZONES, SET_REFRESH, SET_SLEEP, SET_DEVICE, SET_ROWS };
static int s_set_focus = 0;
static int s_sleep_ticks = 0;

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
static void activate_setting(int row);

static const freeink::ui::KeyboardLayout &kb_layout_for_frame()
{
    s_kb_layout = &freeink::ui::builtinKeyboardLayout(s_kb_entry.layout, s_kb_entry.shifted,
                                                      s_kb_entry.symbols, false);
    return *s_kb_layout;
}

static void save_ui_state(void);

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
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) strlcpy(ssid, (const char *)ap.ssid, cap);
    }
    return true;
}

static void enter_page(HubPage p)
{
    s_page = p;
    navigation_changed();
    request_draw();
    save_ui_state();
}

static int count_dir(const char *path)
{
    DIR *d = opendir(path);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] != '.') n++;
    }
    closedir(d);
    return n;
}

static void refresh_counts(void)
{
    s_counts[0] = count_dir("/sdcard/news");
    s_counts[1] = count_dir("/sdcard/books");
    s_counts[2] = count_dir("/sdcard/manga");
}

/* ─── Resume: where you were, kept in NVS across deep sleep and power-off ── */

static void remember_progress(void)
{
    if (s_page == HUB_TEXT_READ && picco_reader_is_open()) {
        size_t off = 0, total = 0;
        picco_reader_page_text(&off, &total);
        s_doc_pct = total ? (int)((off * 100) / total) : 0;
    } else if (s_page == HUB_MANGA_READ && picco_manga_page_count() > 0) {
        s_manga_page_saved = picco_manga_current_page();
        s_doc_pct = (s_manga_page_saved + 1) * 100 / picco_manga_page_count();
    }
}

static void save_ui_state(void)
{
    remember_progress();
    HubPage p = s_page;
    if (p != HUB_LIST && p != HUB_TEXT_READ && p != HUB_MANGA_READ) p = HUB_HOME;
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
    nvs_set_u8(h, "fl", s_fl_level);
    nvs_commit(h);
    nvs_close(h);
}

/* Open a document (text, EPUB, PDF, a manga folder or a .cbz); manga_page < 0 = first page. */
static bool open_document(const char *path, bool manga_dir, int manga_page, bool show_now)
{
    const char *slash = strrchr(path, '/');
    bool ok = false;
    if (manga_dir || picco_fmt_is_cbz(path)) {
        ok = (manga_dir ? picco_manga_open_dir(path) : picco_manga_open_cbz(path)) == ESP_OK;
        if (ok) {
            int pg = (manga_page > 0 && manga_page < picco_manga_page_count()) ? manga_page : 0;
            s_manga_page_saved = pg;
            s_page = HUB_MANGA_READ;
            if (show_now) picco_manga_show_page(pg);
            else s_restore_manga_page = pg;
            s_doc_manga = true;
        }
    } else if (picco_reader_open_text(path) == ESP_OK) {
        s_page = HUB_TEXT_READ;
        s_doc_manga = false;
        ok = true;
    }
    if (ok) {
        if (path != s_doc_path) strlcpy(s_doc_path, path, sizeof(s_doc_path));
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
    nvs_close(h);

    s_cur_lib = (picco_lib_t)(lib <= PICCO_LIB_MANGA ? lib : 0);
    s_home_focus = hf < HI_COUNT ? hf : 0;
    s_doc_manga = manga != 0;
    s_manga_page_saved = mpage;
    s_doc_pct = pct;
    s_fl_level = fl ? fl : 50;
    s_resume_page = HUB_HOME;
    if (!picco_sd_mounted()) return;

    if (page == HUB_LIST || page == HUB_TEXT_READ || page == HUB_MANGA_READ) {
        clear_thumbs();
        s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
        s_list_focus = (lf >= -1 && lf < s_item_count) ? lf : (s_item_count ? 0 : -1);
        s_list_offset = s_list_focus > 0 ? (s_list_focus / 9) * 9 : 0;
        s_resume_page = HUB_LIST;
    }
    if ((page == HUB_TEXT_READ || page == HUB_MANGA_READ) && s_doc_path[0]) {
        struct stat st;
        bool is_dir = stat(s_doc_path, &st) == 0 && S_ISDIR(st.st_mode);
        if (open_document(s_doc_path, s_doc_manga && is_dir, mpage, false)) s_resume_page = s_page;
    }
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
    if (on) {
        picco_frontlight_set(s_fl_level ? s_fl_level : 50, warm);
    } else {
        if (bri > 0) s_fl_level = bri;
        picco_frontlight_set(0, warm);
    }
}


static void open_library(picco_lib_t lib, const char *dir)
{
    s_cur_lib = lib;
    strlcpy(s_cur_dir, dir, sizeof(s_cur_dir));
    clear_thumbs();
    s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
    s_list_offset = 0;
    s_list_focus = s_item_count > 0 ? 0 : -1;
    enter_page(HUB_LIST);
}

static void open_keyboard(KbTarget target, HubPage ret_page)
{
    s_kb_target = target;
    s_kb_return = ret_page;
    s_kb_buf[0] = '\0';
    s_kb_entry.attach(s_kb_buf, sizeof(s_kb_buf));
    enter_page(HUB_KEYBOARD);
}

struct OpdsJob {
    bool is_search;
    bool is_download;
    int srv_idx;
    char query[128];
    picco_opds_entry_t entry;
};

static void opds_worker(void *arg)
{
    OpdsJob *job = static_cast<OpdsJob *>(arg);
    if (job->is_download) {
        char saved[160] = {0};
        if (picco_opds_download(&job->entry, saved, sizeof(saved)) == ESP_OK) {
            snprintf(s_opds_status, sizeof(s_opds_status), "Saved: %.60s", saved);
        } else {
            strlcpy(s_opds_status, "Download failed (check Wi-Fi/SD)", sizeof(s_opds_status));
        }
    } else {
        int n = 0;
        esp_err_t err = job->is_search
                            ? picco_opds_search(job->srv_idx, job->query, s_opds_entries, PICCO_OPDS_MAX_ENTRIES, &n)
                            : picco_opds_fetch(job->query, s_opds_entries, PICCO_OPDS_MAX_ENTRIES, &n);
        if (err == ESP_OK) {
            s_opds_count = n;
            snprintf(s_opds_status, sizeof(s_opds_status), "%d result(s)", n);
        } else {
            snprintf(s_opds_status, sizeof(s_opds_status), "Catalog fetch failed (check Wi-Fi)");
        }
    }
    delete job;
    s_opds_busy = false;
    request_draw();
    vTaskDelete(nullptr);
}

static void start_opds_job(OpdsJob *job, const char *status_msg)
{
    if (s_opds_busy) {
        delete job;
        return;
    }
    s_opds_busy = true;
    strlcpy(s_opds_status, status_msg, sizeof(s_opds_status));
    request_draw();
    if (xTaskCreate(opds_worker, "picco_opds", 10240, job, 3, nullptr) != pdPASS) {
        delete job;
        s_opds_busy = false;
        strlcpy(s_opds_status, "Out of memory", sizeof(s_opds_status));
    }
}

static void draw_header(Screen &screen, const char *title, bool show_back)
{
    auto &t = screen.frame().target();
    t.fill(Rect{0, 0, (int16_t)g_w, 56}, Paint::solid(Color::White));
    t.fill(Rect{0, 55, (int16_t)g_w, 2}, Paint::solid(Color::Black));

    if (show_back) {
        Rect back_r{8, 6, 76, 44};
        t.stroke(back_r, Paint::solid(Color::Black), 2, 10);
        draw_text_centered(back_r.x + back_r.width / 2, back_r.y + 12, FONT_M16, LV_SYMBOL_LEFT " Back");
        screen.frame().hit(back_r, ACT_PICCO_BACK);
        Rect home_r{(int16_t)(g_w - 84), 6, 76, 44};
        t.stroke(home_r, Paint::solid(Color::Black), 2, 10);
        draw_text_centered(home_r.x + home_r.width / 2, home_r.y + 12, FONT_M16, "Home");
        screen.frame().hit(home_r, ACT_PICCO_HOME);
        return;   /* the Home button takes the clock's place on inner pages */
    }

    draw_text_centered(g_w / 2, 16, FONT_M20, title);

    if (!show_back) {
        bool online = wifi_online(nullptr, 0);
        draw_text(14, 18, FONT_M14, online ? "Wi-Fi" : "Offline", online ? Color::Black : Color::DarkGray);
    }

    /* Clock on top-right */
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    char clk[16];
    snprintf(clk, sizeof(clk), "%02d:%02d", lt.tm_hour, lt.tm_min);
    draw_text(g_w - 68, 18, FONT_M16, clk);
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
    draw_text_centered(r.x + r.width / 2, ty, FONT_M16, label, filled ? Color::White : Color::Black);
    screen.frame().hit(r, id);
}

/* ─── Screens ───────────────────────────────────────────────────────────── */

static const char *const HOME_LABELS[HI_COUNT] = {
    "Continue", "Today", "Books", "Manga", "Ask Muse", "Catalog", "Muse face",
    "Connect", "Sync", "Light", "Settings", "Sleep",
};

static void render_home(Screen &screen)
{
    draw_header(screen, "Picco", false);
    auto &t = screen.frame().target();
    const bool keys = s_keys_used;

    /* Continue card */
    Rect card{14, 68, (int16_t)(g_w - 28), 112};
    bool cf = keys && s_home_focus == HI_CONTINUE;
    if (cf) t.fill(card, Paint::solid(Color::Black), 14);
    else t.stroke(card, Paint::solid(Color::Black), 3, 14);
    Color ink = cf ? Color::White : Color::Black;
    draw_text(card.x + 16, card.y + 12, FONT_M14, s_doc_path[0] ? "Continue reading" : "Start reading", cf ? Color::White : Color::DarkGray);
    char line[80];
    snprintf(line, sizeof(line), "%.40s", s_doc_title[0] ? s_doc_title : "Open a book from Books");
    draw_text(card.x + 16, card.y + 40, FONT_M20, line, ink);
    if (s_doc_path[0] && s_doc_pct >= 0) {
        Rect bar{(int16_t)(card.x + 16), (int16_t)(card.y + 82), (int16_t)(card.width - 90), 12};
        t.stroke(bar, Paint::solid(cf ? Color::White : Color::Black), 2, 6);
        Rect fill{bar.x, bar.y, (int16_t)(bar.width * (s_doc_pct > 100 ? 100 : s_doc_pct) / 100), bar.height};
        if (fill.width > 0) t.fill(fill, Paint::solid(cf ? Color::White : Color::Black), 6);
        snprintf(line, sizeof(line), "%d%%", s_doc_pct);
        draw_text(card.x + card.width - 62, card.y + 78, FONT_M14, line, ink);
    }
    screen.frame().hit(card, (freeink::ui::ActionId)((int)ACT_PICCO_TILE_BASE + (int)HI_CONTINUE));

    /* Rows */
    const int row_top = 192, row_h = 60, row_gap = 8;
    for (int i = HI_TODAY; i <= HI_FACE; ++i) {
        Rect r{14, (int16_t)(row_top + (i - HI_TODAY) * (row_h + row_gap)), (int16_t)(g_w - 28), (int16_t)row_h};
        bool f = keys && s_home_focus == i;
        if (f) t.fill(r, Paint::solid(Color::Black), 12);
        else t.stroke(r, Paint::solid(Color::Black), 2, 12);
        Color c = f ? Color::White : Color::Black;
        draw_text(r.x + 18, r.y + (r.height - line_height(FONT_M16)) / 2, FONT_M16, HOME_LABELS[i], c);
        const char *right = nullptr;
        char cnt[16];
        if (i == HI_TODAY || i == HI_BOOKS || i == HI_MANGA) {
            snprintf(cnt, sizeof(cnt), "%d", s_counts[i - HI_TODAY]);
            right = cnt;
        } else if (i == HI_ASK) {
            right = ">";
        }
        if (right) draw_text(r.x + r.width - 56, r.y + (r.height - line_height(FONT_M14)) / 2, FONT_M14, right, f ? Color::White : Color::DarkGray);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + i));
    }

    /* Bottom bar */
    const int bar_y = g_h - 118;
    t.fill(Rect{0, (int16_t)(bar_y - 10), (int16_t)g_w, 2}, Paint::solid(Color::Black));
    const int n = HI_COUNT - HI_CONNECT;
    const int bw = (g_w - 28 - (n - 1) * 6) / n;
    for (int k = 0; k < n; ++k) {
        int i = HI_CONNECT + k;
        Rect r{(int16_t)(14 + k * (bw + 6)), (int16_t)bar_y, (int16_t)bw, 64};
        bool f = keys && s_home_focus == i;
        if (f) t.fill(r, Paint::solid(Color::Black), 10);
        else t.stroke(r, Paint::solid(Color::Black), 2, 10);
        draw_text_centered(r.x + r.width / 2, r.y + (r.height - line_height(FONT_M14)) / 2, FONT_M14, HOME_LABELS[i], f ? Color::White : Color::Black);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + i));
    }

    draw_text_centered(g_w / 2, g_h - 36, FONT_M14,
                       picco_sd_mounted() ? "Up/Down move   Power opens" : "Insert a microSD card", Color::DarkGray);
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
    for (int d = 0; d < s_boot_frames; ++d) {
        Rect dot{(int16_t)(cx - s_boot_frames * 10 + d * 20), (int16_t)(g_h - 120), 10, 10};
        if (d <= f) t.fill(dot, Paint::solid(Color::Black), 5);
        else t.stroke(dot, Paint::solid(Color::Black), 2, 5);
    }
}

static void finish_boot(void)
{
    s_page = s_resume_page;
    s_waking = false;
    navigation_changed();
    if (s_page == HUB_MANGA_READ && s_restore_manga_page >= 0) {
        picco_manga_show_page(s_restore_manga_page);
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
    char ssid[33];
    bool online = wifi_online(ssid, sizeof(ssid));
    picco_update_status_t up = {};
    picco_update_get_status(&up);
    char status[4][96];
    snprintf(status[0], sizeof(status[0]), "%s. %s", online ? (ssid[0] ? ssid : "Online") : "Offline",
             muse_status_text());
    strlcpy(status[1], "Sign-in with a pairing code is coming next", sizeof(status[1]));
    strlcpy(status[2], picco_usbmsc_active() ? "On: the card shows on your computer" : "Off", sizeof(status[2]));
    snprintf(status[3], sizeof(status[3]), "v%.20s  %.60s", esp_app_get_description()->version,
             up.status[0] ? up.status : "Press to check");
    for (int i = 0; i < 4; ++i) {
        Rect r{14, (int16_t)(72 + i * 104), (int16_t)(g_w - 28), 94};
        bool f = s_keys_used && s_connect_focus == i;
        if (f) t.fill(r, Paint::solid(Color::Black), 12);
        else t.stroke(r, Paint::solid(Color::Black), 2, 12);
        draw_text(r.x + 16, r.y + 14, FONT_M16, CONNECT_LABELS[i], f ? Color::White : Color::Black);
        draw_wrapped(r.x + 16, r.y + 44, r.width - 32, FONT_M14, status[i], 2, 4, false);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_CONN_BASE + i));
    }
}

static void activate_connect(int idx)
{
    switch (idx) {
    case 0: if (s_open_settings_cb) s_open_settings_cb(); break;
    case 2: picco_usbmsc_set(!picco_usbmsc_active()); request_draw(); break;
    case 3: picco_update_check_start(); request_draw(); break;
    default: break;
    }
}

static void on_connect(const freeink::ui::ActionEvent &ev, void *)
{
    s_connect_focus = (int)(ev.action - ACT_PICCO_CONN_BASE);
    activate_connect(s_connect_focus);
}

static FontId reader_font(void)
{
    static const FontId SIZES[4] = {FONT_M14, FONT_M16, FONT_M20, FONT_M28};
    return s_cfg.font == 1 ? FONT_UNSCII16 : SIZES[s_cfg.size & 3];
}

static const int REFRESH_PAGES[5] = {1, 5, 10, 20, 0};

static void apply_cfg(void)
{
    int pages = REFRESH_PAGES[s_cfg.refresh % 5];
    picco_eink_set_clean_interval(pages > 0 ? pages : 1000000);   /* 0 = never: effectively off */
}

static void load_cfg(void)
{
    nvs_handle_t h;
    if (nvs_open("picco_cfg", NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(s_cfg);
        PiccoCfg c;
        if (nvs_get_blob(h, "cfg", &c, &len) == ESP_OK && len == sizeof(c)) s_cfg = c;
        nvs_close(h);
    }
    if (s_cfg.font > 1) s_cfg.font = 0;
    if (s_cfg.size > 3) s_cfg.size = 1;
    if (s_cfg.zones > 2) s_cfg.zones = 0;
    if (s_cfg.refresh > 4) s_cfg.refresh = 2;
    if (s_cfg.sleep > 2) s_cfg.sleep = 0;
}

static void save_cfg(void)
{
    nvs_handle_t h;
    if (nvs_open("picco_cfg", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_blob(h, "cfg", &s_cfg, sizeof(s_cfg));
    nvs_commit(h);
    nvs_close(h);
}

/* Tap zones over a reading page: prev/next by halves (left third / right two
 * thirds, or top / bottom). A long tap jumps a chapter. */
static void add_reader_zones(Screen &screen, int top, int bottom)
{
    if (s_cfg.zones == 2) return;
    int h = bottom - top;
    if (s_cfg.zones == 0) {
        screen.frame().hit(Rect{0, (int16_t)top, (int16_t)(g_w / 3), (int16_t)h}, ACT_PICCO_READ_PREV);
        screen.frame().hit(Rect{(int16_t)(g_w / 3), (int16_t)top, (int16_t)(g_w - g_w / 3), (int16_t)h}, ACT_PICCO_READ_NEXT);
    } else {
        screen.frame().hit(Rect{0, (int16_t)top, (int16_t)g_w, (int16_t)(h / 2)}, ACT_PICCO_READ_PREV);
        screen.frame().hit(Rect{0, (int16_t)(top + h / 2), (int16_t)g_w, (int16_t)(h - h / 2)}, ACT_PICCO_READ_NEXT);
    }
}

static void name_without_ext(const char *name, char *out, size_t cap)
{
    strlcpy(out, name, cap);
    char *dot = strrchr(out, '.');
    if (dot && dot != out) *dot = '\0';
    for (char *p = out; *p; ++p) if (*p == '_') *p = ' ';
}

static bool make_visible_thumbs(int budget)
{
    if (s_page != HUB_LIST || s_cur_lib == PICCO_LIB_NEWS || !picco_sd_mounted()) return false;
    bool made = false;
    for (int i = s_list_offset; i < s_list_offset + 9 && i < s_item_count && budget > 0; ++i) {
        if (s_thumb_state[i]) continue;
        const picco_item_t &it = s_items[i];
        bool manga_dir = it.is_dir && s_cur_lib == PICCO_LIB_MANGA;
        if (it.is_dir && !manga_dir) {
            s_thumb_state[i] = 2;
            continue;
        }
        uint8_t *b = (uint8_t *)heap_caps_malloc(THUMB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (b && picco_fmt_cover_bw1(it.path, it.is_dir, b, THUMB_W, THUMB_H) == ESP_OK) {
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

static void render_grid(Screen &screen, const char *title)
{
    draw_header(screen, title, true);
    auto &t = screen.frame().target();
    if (s_keys_used && s_list_focus == -1) {
        Rect back_r{8, 6, 76, 44};
        t.fill(back_r, Paint::solid(Color::Black), 10);
        draw_text_centered(back_r.x + back_r.width / 2, back_r.y + 12, FONT_M16, LV_SYMBOL_LEFT " Back", Color::White);
    }
    if (s_item_count == 0) {
        draw_text_centered(g_w / 2, 260, FONT_M20, "Nothing here yet");
        draw_text_centered(g_w / 2, 300, FONT_M14, "Sync Drive, use the Catalog, or copy files over USB", Color::DarkGray);
        return;
    }
    const int cell_w = 146, gap_x = 9, top = 66, cell_h = 212;
    for (int i = 0; i < 9 && s_list_offset + i < s_item_count; ++i) {
        const int idx = s_list_offset + i;
        const picco_item_t &it = s_items[idx];
        const int x = 14 + (i % 3) * (cell_w + gap_x);
        const int y = top + (i / 3) * (cell_h + 8);
        Rect cover{(int16_t)(x + (cell_w - THUMB_W) / 2), (int16_t)y, (int16_t)THUMB_W, (int16_t)THUMB_H};
        char label[64];
        name_without_ext(it.name, label, sizeof(label));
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
        if (s_keys_used && idx == s_list_focus) {
            Rect fr{(int16_t)(cover.x - 5), (int16_t)(cover.y - 5), (int16_t)(THUMB_W + 10), (int16_t)(THUMB_H + 10)};
            t.stroke(fr, Paint::solid(Color::Black), 4, 8);
        }
        draw_wrapped(x, y + THUMB_H + 6, cell_w, FONT_M14, label, 2, 0, true);
        screen.frame().hit(Rect{(int16_t)x, (int16_t)y, (int16_t)cell_w, (int16_t)cell_h},
                           (freeink::ui::ActionId)(ACT_PICCO_ITEM_BASE + i));
    }
    if (s_list_offset > 0) draw_button(screen, Rect{14, (int16_t)(g_h - 60), 120, 48}, "Prev", ACT_PICCO_LIST_PREV);
    if (s_list_offset + 9 < s_item_count)
        draw_button(screen, Rect{(int16_t)(g_w - 134), (int16_t)(g_h - 60), 120, 48}, "Next", ACT_PICCO_LIST_NEXT);
}

static const char *const SET_LABELS[SET_ROWS] = {"Font", "Text size", "Touch zones", "Full refresh", "Sleep screen", "Device settings"};

static const char *setting_value(int row)
{
    static const char *const FONTS[] = {"Sans", "Pixel"};
    static const char *const SIZES[] = {"Small", "Medium", "Large", "Extra large"};
    static const char *const ZONES[] = {"Left / right", "Top / bottom", "Off: buttons only"};
    static const char *const REFRESH[] = {"Every page", "Every 5 pages", "Every 10 pages", "Every 20 pages", "Never"};
    static const char *const SLEEP[] = {"Book cover", "Clock", "Keep the page"};
    switch (row) {
    case SET_FONT: return FONTS[s_cfg.font];
    case SET_SIZE: return s_cfg.font == 1 ? "Fixed (pixel font)" : SIZES[s_cfg.size];
    case SET_ZONES: return ZONES[s_cfg.zones];
    case SET_REFRESH: return REFRESH[s_cfg.refresh];
    case SET_SLEEP: return SLEEP[s_cfg.sleep];
    default: return "Wi-Fi, Bluetooth, auto-sleep, battery";
    }
}

static void render_settings(Screen &screen)
{
    draw_header(screen, "Settings", true);
    auto &t = screen.frame().target();
    for (int i = 0; i < SET_ROWS; ++i) {
        Rect r{14, (int16_t)(70 + i * 102), (int16_t)(g_w - 28), 92};
        bool f = s_keys_used && s_set_focus == i;
        if (f) t.fill(r, Paint::solid(Color::Black), 12);
        else t.stroke(r, Paint::solid(Color::Black), 2, 12);
        draw_text(r.x + 16, r.y + 14, FONT_M16, SET_LABELS[i], f ? Color::White : Color::Black);
        draw_text(r.x + 16, r.y + 50, FONT_M14, setting_value(i), f ? Color::White : Color::DarkGray);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_SET_BASE + i));
    }
    /* A sample in the chosen reading font. */
    draw_text(18, g_h - 70, reader_font(), "The quick brown fox", Color::Black);
}

static void activate_setting(int row)
{
    s_set_focus = row;
    switch (row) {
    case SET_FONT: s_cfg.font = (uint8_t)((s_cfg.font + 1) % 2); break;
    case SET_SIZE: if (s_cfg.font == 0) s_cfg.size = (uint8_t)((s_cfg.size + 1) % 4); break;
    case SET_ZONES: s_cfg.zones = (uint8_t)((s_cfg.zones + 1) % 3); break;
    case SET_REFRESH: s_cfg.refresh = (uint8_t)((s_cfg.refresh + 1) % 5); break;
    case SET_SLEEP: s_cfg.sleep = (uint8_t)((s_cfg.sleep + 1) % 3); break;
    case SET_DEVICE:
        if (s_open_settings_cb) s_open_settings_cb();
        return;
    default: return;
    }
    save_cfg();
    apply_cfg();
    request_draw();
}

static void on_setting(const freeink::ui::ActionEvent &ev, void *)
{
    activate_setting((int)(ev.action - ACT_PICCO_SET_BASE));
}

static uint8_t *s_sleep_cover;   /* 300 x 400 BW1, made when the sleep screen is drawn */

static void render_sleep(Screen &screen)
{
    auto &t = screen.frame().target();
    time_t now = time(nullptr);
    struct tm lt = {};
    localtime_r(&now, &lt);
    char clk[16], date[48];
    snprintf(clk, sizeof(clk), "%02d:%02d", lt.tm_hour, lt.tm_min);
    strftime(date, sizeof(date), "%A, %B %d", &lt);

    bool drew_cover = false;
    if (s_cfg.sleep == 0 && s_doc_path[0]) {
        const int cw = 300, ch = 400;
        if (!s_sleep_cover) s_sleep_cover = (uint8_t *)heap_caps_malloc((size_t)((cw + 7) / 8) * ch, MALLOC_CAP_SPIRAM);
        struct stat st;
        bool is_dir = stat(s_doc_path, &st) == 0 && S_ISDIR(st.st_mode);
        if (s_sleep_cover && picco_fmt_cover_bw1(s_doc_path, is_dir, s_sleep_cover, cw, ch) == ESP_OK) {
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
    if (!drew_cover) {
        draw_text_centered(g_w / 2, s_doc_path[0] && s_cfg.sleep == 0 ? 220 : 280, FONT_M28, clk);
        draw_text_centered(g_w / 2, s_doc_path[0] && s_cfg.sleep == 0 ? 270 : 330, FONT_M16, date, Color::DarkGray);
    }
    draw_text_centered(g_w / 2, g_h - 90, FONT_M16, "Sleeping");
    draw_text_centered(g_w / 2, g_h - 60, FONT_M14, "Press Power to wake", Color::DarkGray);
}

static void begin_sleep(void)
{
    save_ui_state();
    if (s_cfg.sleep == 2) {   /* keep the page: e-ink holds it */
        picco_enter_deep_sleep();
        return;
    }
    s_page = HUB_SLEEP;
    s_sleep_ticks = 0;
    picco_eink_force_clean_next();   /* a crisp full refresh for the sleep screen */
    navigation_changed();
    request_draw();
}

/* Folder manga: a chapter is the next/previous folder in the series. */
static bool manga_sibling(int dir)
{
    const char *src = picco_manga_source();
    int cur = -1;
    for (int i = 0; i < s_item_count; ++i) {
        if (strcmp(s_items[i].path, src) == 0) { cur = i; break; }
    }
    if (cur < 0) return false;
    for (int i = cur + dir; i >= 0 && i < s_item_count; i += dir) {
        if (!s_items[i].is_dir) continue;
        char path[192];
        strlcpy(path, s_items[i].path, sizeof(path));
        s_list_focus = i;
        return open_document(path, true, 0, true);
    }
    return true;   /* no more chapters that way: stay */
}

static void render_list(Screen &screen)
{
    const char *title = (s_cur_lib == PICCO_LIB_NEWS)    ? "NEWS"
                        : (s_cur_lib == PICCO_LIB_BOOKS) ? "BOOKS"
                                                         : "MANGA";
    if (s_cur_lib != PICCO_LIB_NEWS) {
        render_grid(screen, s_cur_lib == PICCO_LIB_BOOKS ? "Books" : "Manga");
        return;
    }
    draw_header(screen, title, true);
    if (s_keys_used && s_list_focus == -1) {
        Rect back_r{8, 6, 76, 44};
        screen.frame().target().fill(back_r, Paint::solid(Color::Black), 10);
        draw_text_centered(back_r.x + back_r.width / 2, back_r.y + 12, FONT_M16, LV_SYMBOL_LEFT " Back", Color::White);
    }

    const int per_page = 9;
    const int row_h = 66;
    const int top = 68;

    if (s_item_count == 0) {
        draw_text_centered(g_w / 2, 260, FONT_M20, "No files found");
        draw_text_centered(g_w / 2, 300, FONT_M14, "Use Sync Drive, OPDS Catalog, or USB Drive", Color::DarkGray);
        return;
    }

    for (int i = 0; i < per_page && (s_list_offset + i) < s_item_count; ++i) {
        const picco_item_t &it = s_items[s_list_offset + i];
        Rect r{14, (int16_t)(top + i * (row_h + 6)), (int16_t)(g_w - 28), (int16_t)row_h};
        auto &t = screen.frame().target();
        bool focused = s_keys_used && (s_list_offset + i) == s_list_focus;
        if (focused) t.fill(r, Paint::solid(Color::Black), 10);
        else t.stroke(r, Paint::solid(Color::Black), 2, 10);
        char label[64];
        snprintf(label, sizeof(label), "%s%.56s", it.is_dir ? "[DIR] " : "", it.name);
        draw_text(r.x + 14, r.y + 22, FONT_M16, label, focused ? Color::White : Color::Black);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_ITEM_BASE + i));
    }

    /* Pagination controls */
    if (s_list_offset > 0) {
        draw_button(screen, Rect{14, (int16_t)(g_h - 60), 120, 48}, "Prev", ACT_PICCO_LIST_PREV);
    }
    if (s_list_offset + per_page < s_item_count) {
        draw_button(screen, Rect{(int16_t)(g_w - 134), (int16_t)(g_h - 60), 120, 48}, "Next", ACT_PICCO_LIST_NEXT);
    }
}

static void render_text_reader(Screen &screen)
{
    char title[64];
    name_without_ext(picco_reader_title(), title, sizeof(title));
    draw_header(screen, title, true);

    const FontId font = reader_font();
    size_t off = 0, total = 0;
    const char *txt = picco_reader_page_text(&off, &total);
    const int body_y = 68, line_sp = 6;
    const int foot_h = s_cfg.zones == 2 ? 68 : 34;
    const int body_h = g_h - body_y - foot_h;
    const int max_lines = body_h / (line_height(font) + line_sp);
    const char *end = draw_page(18, body_y, g_w - 36, font, txt, max_lines, line_sp);
    s_last_page_chars = end > txt ? (size_t)(end - txt) : 1;

    int pct = (total > 0) ? (int)((off * 100) / total) : 100;
    char foot[32];
    snprintf(foot, sizeof(foot), "%d%%", pct);
    if (s_cfg.zones == 2) {
        draw_text_centered(g_w / 2, g_h - 42, FONT_M14, foot, Color::DarkGray);
        draw_button(screen, Rect{14, (int16_t)(g_h - 58), 110, 46}, "< Prev", ACT_PICCO_READ_PREV);
        draw_button(screen, Rect{(int16_t)(g_w - 124), (int16_t)(g_h - 58), 110, 46}, "Next >", ACT_PICCO_READ_NEXT);
    } else {
        draw_text_centered(g_w / 2, g_h - 26, FONT_M14, foot, Color::DarkGray);
        add_reader_zones(screen, 60, g_h - foot_h);
    }
}

static void render_muse_chat(Screen &screen)
{
    draw_header(screen, "ASK MUSE", true);

    picco_muse_state_t st = {};
    picco_muse_get_state(&st);

    draw_button(screen, Rect{14, 70, (int16_t)(g_w - 28), 52}, LV_SYMBOL_EDIT " Type Prompt (Keyboard)",
                ACT_PICCO_MUSE_TYPE, true);
    draw_button(screen, Rect{14, 132, (int16_t)((g_w - 40) / 2), 46}, "Morning Briefing", ACT_PICCO_MUSE_QUICK1);
    draw_button(screen, Rect{(int16_t)(26 + (g_w - 40) / 2), 132, (int16_t)((g_w - 40) / 2), 46},
                "Summarize Book", ACT_PICCO_MUSE_QUICK2);

    char stat[80];
    snprintf(stat, sizeof(stat), "Status: %s", st.status[0] ? st.status : (st.connected ? "Connected" : "Offline"));
    draw_text(16, 192, FONT_M14, stat, Color::DarkGray);

    if (st.prompt[0]) {
        char q[96];
        snprintf(q, sizeof(q), "You: %.80s", st.prompt);
        draw_text(16, 220, FONT_M16, q);
    }

    if (st.reply[0]) {
        draw_wrapped(16, 256, g_w - 32, FONT_M16, st.reply, 20, 6, false);
    }
}

static void render_opds(Screen &screen)
{
    draw_header(screen, "OPDS CATALOG", true);

    const picco_opds_server_t *srv = picco_opds_get_server(s_opds_srv);
    char srv_lbl[64];
    snprintf(srv_lbl, sizeof(srv_lbl), "Catalog: %s", srv ? srv->name : "None");
    draw_button(screen, Rect{14, 68, (int16_t)(g_w - 154), 48}, srv_lbl, ACT_PICCO_OPDS_SRV_NEXT);
    draw_button(screen, Rect{(int16_t)(g_w - 130), 68, 116, 48}, "Search", ACT_PICCO_OPDS_SEARCH, true);

    draw_text(16, 126, FONT_M14, s_opds_status, Color::DarkGray);

    const int top = 154;
    const int row_h = 72;
    for (int i = 0; i < 8 && i < s_opds_count; ++i) {
        const picco_opds_entry_t &e = s_opds_entries[i];
        Rect r{14, (int16_t)(top + i * (row_h + 6)), (int16_t)(g_w - 28), (int16_t)row_h};
        auto &t = screen.frame().target();
        t.stroke(r, Paint::solid(Color::Black), 2, 10);
        char line1[64];
        snprintf(line1, sizeof(line1), "%s%.56s", e.is_download ? "[DL] " : "> ", e.title);
        draw_text(r.x + 12, r.y + 12, FONT_M16, line1);
        if (e.author[0]) draw_text(r.x + 12, r.y + 40, FONT_M14, e.author, Color::DarkGray);
        screen.frame().hit(r, (freeink::ui::ActionId)(ACT_PICCO_OPDS_ROW_BASE + i));
    }
}

static void render_sync(Screen &screen)
{
    draw_header(screen, "DRIVE SYNC", true);

    picco_sync_status_t st = {};
    picco_sync_get_status(&st);

    draw_button(screen, Rect{24, 92, (int16_t)(g_w - 48), 64}, "Sync Google Drive Now", ACT_PICCO_SYNC_NOW, true);
    draw_button(screen, Rect{24, 174, (int16_t)(g_w - 48), 64}, "Refresh RSS News + Sync", ACT_PICCO_SYNC_RSS);

    draw_text(24, 270, FONT_M16, st.status[0] ? st.status : "Ready to sync");
    draw_wrapped(24, 320, g_w - 48, FONT_M14,
                 "Configure your Google Apps Script Web App URL & token in /sdcard/picco_config.json. "
                 "Wi-Fi automatically syncs NTP clock and downloads new News, Books, and Manga.",
                 6, 6, false, Color::DarkGray);
}

static void render_frontlight(Screen &screen)
{
    draw_header(screen, "FRONTLIGHT", true);
    uint8_t bri = 0, warm = 0;
    picco_frontlight_get(&bri, &warm);

    char b_lbl[48], w_lbl[48];
    snprintf(b_lbl, sizeof(b_lbl), "Brightness: %u%%", (unsigned)bri);
    snprintf(w_lbl, sizeof(w_lbl), "Warmth: %u%%", (unsigned)warm);

    draw_text_centered(g_w / 2, 130, FONT_M20, b_lbl);
    draw_button(screen, Rect{40, 180, 160, 64}, "- 10%", ACT_PICCO_FL_BRI_DEC);
    draw_button(screen, Rect{(int16_t)(g_w - 200), 180, 160, 64}, "+ 10%", ACT_PICCO_FL_BRI_INC);

    draw_text_centered(g_w / 2, 310, FONT_M20, w_lbl);
    draw_button(screen, Rect{40, 360, 160, 64}, "Cooler", ACT_PICCO_FL_WARM_DEC);
    draw_button(screen, Rect{(int16_t)(g_w - 200), 360, 160, 64}, "Warmer", ACT_PICCO_FL_WARM_INC);
}

static void render_keyboard(Screen &screen)
{
    const char *hdr = (s_kb_target == KB_MUSE_PROMPT) ? "ASK MUSE" : "OPDS SEARCH";
    draw_header(screen, hdr, true);

    auto &t = screen.frame().target();
    Rect field{16, 86, (int16_t)(g_w - 32), 54};
    t.stroke(field, Paint::solid(Color::Black), 2, 12);
    draw_text(field.x + 14, field.y + 16, FONT_M20, s_kb_buf[0] ? s_kb_buf : "Type here...",
              s_kb_buf[0] ? Color::Black : Color::DarkGray);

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

static void go_back(void)
{
    if (s_page == HUB_KEYBOARD) {
        enter_page(s_kb_return);
    } else if (s_page == HUB_TEXT_READ) {
        remember_progress();
        picco_reader_close_text();
        refresh_counts();
        enter_page(HUB_LIST);
    } else if (s_page == HUB_MANGA_READ) {
        remember_progress();
        enter_page(HUB_LIST);
    } else {
        refresh_counts();
        enter_page(HUB_HOME);
    }
}

static void on_back(const freeink::ui::ActionEvent &, void *) { go_back(); }

static void go_home(void)
{
    if (s_page == HUB_TEXT_READ) {
        remember_progress();
        picco_reader_close_text();
    } else if (s_page == HUB_MANGA_READ) {
        remember_progress();
    }
    refresh_counts();
    enter_page(HUB_HOME);
}

static void on_home(const freeink::ui::ActionEvent &, void *) { go_home(); }

static void activate_tile(int idx)
{
    s_home_focus = idx;
    switch (idx) {
    case HI_CONTINUE:
        if (s_doc_path[0]) {
            struct stat st;
            bool is_dir = stat(s_doc_path, &st) == 0 && S_ISDIR(st.st_mode);
            const char *slash = strrchr(s_doc_path, '/');
            if (slash) {
                char dir[192];
                size_t n = (size_t)(slash - s_doc_path);
                if (n >= sizeof(dir)) n = sizeof(dir) - 1;
                memcpy(dir, s_doc_path, n);
                dir[n] = '\0';
                strlcpy(s_cur_dir, dir, sizeof(s_cur_dir));
                clear_thumbs();
                s_item_count = picco_reader_list(s_cur_dir, s_items, PICCO_LIST_MAX);
            }
            if (open_document(s_doc_path, s_doc_manga && is_dir, s_manga_page_saved, true)) break;
        }
        open_library(PICCO_LIB_BOOKS, "/sdcard/books");
        break;
    case HI_TODAY: open_library(PICCO_LIB_NEWS, "/sdcard/news"); break;
    case HI_BOOKS: open_library(PICCO_LIB_BOOKS, "/sdcard/books"); break;
    case HI_MANGA: open_library(PICCO_LIB_MANGA, "/sdcard/manga"); break;
    case HI_ASK: enter_page(HUB_MUSE_CHAT); break;
    case HI_CATALOG:
        picco_opds_init();
        enter_page(HUB_OPDS);
        if (s_opds_count == 0 && picco_opds_get_server(s_opds_srv)) {
            auto *job = new OpdsJob{};
            job->srv_idx = s_opds_srv;
            strlcpy(job->query, picco_opds_get_server(s_opds_srv)->url, sizeof(job->query));
            start_opds_job(job, "Loading catalog...");
        }
        break;
    case HI_FACE:
        s_active = false;   /* Power brings the Hub back */
        navigation_changed();
        request_draw();
        break;
    case HI_CONNECT: s_connect_focus = 0; enter_page(HUB_CONNECT); break;
    case HI_SYNC: enter_page(HUB_SYNC); break;
    case HI_LIGHT: enter_page(HUB_FRONTLIGHT); break;
    case HI_SETTINGS: s_set_focus = 0; enter_page(HUB_SETTINGS); break;
    case HI_SLEEP: begin_sleep(); break;
    default: break;
    }
}

static void on_tile(const freeink::ui::ActionEvent &ev, void *) { activate_tile((int)(ev.action - ACT_PICCO_TILE_BASE)); }

static void open_list_item(int idx)
{
    if (idx < 0 || idx >= s_item_count) return;
    s_list_focus = idx;
    const picco_item_t &it = s_items[idx];
    if (it.is_dir && s_cur_lib != PICCO_LIB_MANGA) {
        open_library(s_cur_lib, it.path);
        return;
    }
    char path[192];
    strlcpy(path, it.path, sizeof(path));
    open_document(path, it.is_dir, 0, true);
}

static void on_list_item(const freeink::ui::ActionEvent &ev, void *)
{
    open_list_item(s_list_offset + (int)(ev.action - ACT_PICCO_ITEM_BASE));
}

static void on_action(const freeink::ui::ActionEvent &ev, void *)
{
    uint8_t bri = 0, warm = 0;
    picco_frontlight_get(&bri, &warm);

    switch (ev.action) {
    case ACT_PICCO_LIST_PREV:
        s_list_offset = (s_list_offset >= 9) ? (s_list_offset - 9) : 0;
        request_draw();
        break;
    case ACT_PICCO_LIST_NEXT:
        if (s_list_offset + 9 < s_item_count) s_list_offset += 9;
        request_draw();
        break;
    case ACT_PICCO_READ_PREV:
        apply_key(ev.longPress ? PICCO_KEY_PREV_CHAPTER : PICCO_KEY_UP);
        break;
    case ACT_PICCO_READ_NEXT:
        apply_key(ev.longPress ? PICCO_KEY_NEXT_CHAPTER : PICCO_KEY_DOWN);
        break;
    case ACT_PICCO_MUSE_TYPE:
        open_keyboard(KB_MUSE_PROMPT, HUB_MUSE_CHAT);
        break;
    case ACT_PICCO_MUSE_QUICK1:
        picco_muse_send_text("Give me a concise 5-bullet morning news and weather briefing for my e-ink reader.");
        request_draw();
        break;
    case ACT_PICCO_MUSE_QUICK2: {
        char q[192];
        snprintf(q, sizeof(q), "Briefly summarize '%s' without major spoilers.",
                 picco_reader_is_open() ? picco_reader_title() : "my latest reading list");
        picco_muse_send_text(q);
        request_draw();
        break;
    }
    case ACT_PICCO_OPDS_SRV_NEXT:
        if (picco_opds_server_count() > 0) {
            s_opds_srv = (s_opds_srv + 1) % picco_opds_server_count();
            auto *job = new OpdsJob{};
            job->srv_idx = s_opds_srv;
            strlcpy(job->query, picco_opds_get_server(s_opds_srv)->url, sizeof(job->query));
            start_opds_job(job, "Loading catalog...");
        }
        break;
    case ACT_PICCO_OPDS_SEARCH:
        open_keyboard(KB_OPDS_SEARCH, HUB_OPDS);
        break;
    case ACT_PICCO_SYNC_NOW:
        picco_sync_start(false);
        request_draw();
        break;
    case ACT_PICCO_SYNC_RSS:
        picco_sync_start(true);
        request_draw();
        break;
    case ACT_PICCO_FL_BRI_DEC:
        picco_frontlight_set(bri >= 10 ? (uint8_t)(bri - 10) : 0, warm);
        request_draw();
        break;
    case ACT_PICCO_FL_BRI_INC:
        picco_frontlight_set(bri <= 90 ? (uint8_t)(bri + 10) : 100, warm);
        request_draw();
        break;
    case ACT_PICCO_FL_WARM_DEC:
        picco_frontlight_set(bri, warm >= 10 ? (uint8_t)(warm - 10) : 0);
        request_draw();
        break;
    case ACT_PICCO_FL_WARM_INC:
        picco_frontlight_set(bri, warm <= 90 ? (uint8_t)(warm + 10) : 100);
        request_draw();
        break;
    case ACT_PICCO_KB_KEY:
        s_kb_entry.key(ev.value, ev.longPress);
        request_draw();
        break;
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
        request_draw();
        break;
    case ACT_PICCO_KB_LANG:
        s_kb_entry.layout = freeink::ui::KeyboardLayoutId::QwertyEn;
        request_draw();
        break;
    case ACT_PICCO_KB_OK:
        if (s_kb_target == KB_MUSE_PROMPT && s_kb_buf[0]) {
            picco_muse_send_text(s_kb_buf);
            enter_page(HUB_MUSE_CHAT);
        } else if (s_kb_target == KB_OPDS_SEARCH && s_kb_buf[0]) {
            auto *job = new OpdsJob{};
            job->is_search = true;
            job->srv_idx = s_opds_srv;
            strlcpy(job->query, s_kb_buf, sizeof(job->query));
            enter_page(HUB_OPDS);
            start_opds_job(job, "Searching catalog...");
        } else {
            enter_page(s_kb_return);
        }
        break;
    default:
        break;
    }
}

static void on_opds_row(const freeink::ui::ActionEvent &ev, void *)
{
    int idx = (int)(ev.action - ACT_PICCO_OPDS_ROW_BASE);
    if (idx < 0 || idx >= s_opds_count) return;
    auto *job = new OpdsJob{};
    job->srv_idx = s_opds_srv;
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

void picco_hub_setup(App &app)
{
    if (!s_key_q) s_key_q = xQueueCreate(8, sizeof(uint8_t));
    picco_sync_load_config();
    picco_opds_init();
    s_last_slide_sw = picco_slide_switch_on();
    import_sd_token();
    load_cfg();
    apply_cfg();
    load_ui_state();
    apply_light_switch(s_last_slide_sw);
    refresh_counts();

    /* Boot (or deep-sleep wake) animation, then the screen you left. */
    s_waking = esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED;
    s_boot_frames = s_waking ? 5 : 6;
    s_boot_frame = 0;
    s_page = HUB_BOOT;

    app.on(ACT_PICCO_BACK, on_back);
    app.on(ACT_PICCO_HOME, on_home);
    for (int i = 0; i < HI_COUNT; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_TILE_BASE + i), on_tile);
    for (int i = 0; i < 4; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_CONN_BASE + i), on_connect);
    for (int i = 0; i < SET_ROWS; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_SET_BASE + i), on_setting);
    for (int i = 0; i < 10; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_ITEM_BASE + i), on_list_item);
    for (int i = 0; i < 8; ++i) app.on((freeink::ui::ActionId)(ACT_PICCO_OPDS_ROW_BASE + i), on_opds_row);

    const freeink::ui::ActionId acts[] = {
        ACT_PICCO_LIST_PREV, ACT_PICCO_LIST_NEXT, ACT_PICCO_READ_PREV, ACT_PICCO_READ_NEXT,
        ACT_PICCO_MUSE_TYPE, ACT_PICCO_MUSE_QUICK1, ACT_PICCO_MUSE_QUICK2,
        ACT_PICCO_OPDS_SRV_NEXT, ACT_PICCO_OPDS_SEARCH,
        ACT_PICCO_SYNC_NOW, ACT_PICCO_SYNC_RSS,
        ACT_PICCO_FL_BRI_DEC, ACT_PICCO_FL_BRI_INC, ACT_PICCO_FL_WARM_DEC, ACT_PICCO_FL_WARM_INC,
        ACT_PICCO_KB_KEY, ACT_PICCO_KB_SHIFT, ACT_PICCO_KB_MODE,
        ACT_PICCO_KB_DEL, ACT_PICCO_KB_OK, ACT_PICCO_KB_LANG,
    };
    for (auto a : acts) app.on(a, on_action);
}

void picco_hub_screen(Screen &screen)
{
    switch (s_page) {
    case HUB_HOME:       render_home(screen); break;
    case HUB_LIST:       render_list(screen); break;
    case HUB_TEXT_READ:  render_text_reader(screen); break;
    case HUB_MANGA_READ:
        draw_header(screen, "Manga", true);
        add_reader_zones(screen, 60, g_h);
        s_manga_repaint = true;   /* the next tick puts the page image back */
        break;
    case HUB_SETTINGS:   render_settings(screen); break;
    case HUB_SLEEP:      render_sleep(screen); break;
    case HUB_BOOT:       render_boot(screen); break;
    case HUB_CONNECT:    render_connect(screen); break;
    case HUB_MUSE_CHAT:  render_muse_chat(screen); break;
    case HUB_OPDS:       render_opds(screen); break;
    case HUB_SYNC:       render_sync(screen); break;
    case HUB_FRONTLIGHT: render_frontlight(screen); break;
    case HUB_KEYBOARD:   render_keyboard(screen); break;
    }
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
void picco_hub_set_active(bool active) { s_active = active; navigation_changed(); request_draw(); }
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
    /* Long Up/Down are chapter keys in the readers and page jumps in lists; elsewhere a plain move. */
    if ((key == PICCO_KEY_PREV_CHAPTER || key == PICCO_KEY_NEXT_CHAPTER) &&
        s_page != HUB_TEXT_READ && s_page != HUB_MANGA_READ && s_page != HUB_LIST)
        key = key == PICCO_KEY_PREV_CHAPTER ? PICCO_KEY_UP : PICCO_KEY_DOWN;
    switch (s_page) {
    case HUB_BOOT:
        finish_boot();   /* any key skips the animation */
        break;
    case HUB_HOME:
        if (key == PICCO_KEY_UP) s_home_focus = (s_home_focus + HI_COUNT - 1) % HI_COUNT;
        else if (key == PICCO_KEY_DOWN) s_home_focus = (s_home_focus + 1) % HI_COUNT;
        else { activate_tile(s_home_focus); return; }
        request_draw();
        break;
    case HUB_LIST: {
        const int per_page = 9;
        if (key == PICCO_KEY_PREV_CHAPTER) {
            s_list_focus = s_list_focus >= per_page ? s_list_focus - per_page : (s_item_count ? 0 : -1);
        } else if (key == PICCO_KEY_NEXT_CHAPTER) {
            if (s_item_count) s_list_focus = s_list_focus + per_page < s_item_count ? s_list_focus + per_page : s_item_count - 1;
        } else if (key == PICCO_KEY_UP) {
            if (s_list_focus > -1) s_list_focus--;
        } else if (key == PICCO_KEY_DOWN) {
            if (s_list_focus + 1 < s_item_count) s_list_focus++;
        } else {
            if (s_list_focus < 0) go_back();
            else open_list_item(s_list_focus);
            return;
        }
        if (s_list_focus >= 0) s_list_offset = (s_list_focus / per_page) * per_page;
        request_draw();
        break;
    }
    case HUB_TEXT_READ:
        if (key == PICCO_KEY_UP) picco_reader_prev_page(s_last_page_chars);
        else if (key == PICCO_KEY_DOWN) picco_reader_next_page(s_last_page_chars);
        else if (key == PICCO_KEY_PREV_CHAPTER) picco_reader_chapter(-1);
        else if (key == PICCO_KEY_NEXT_CHAPTER) picco_reader_chapter(1);
        else { go_back(); return; }
        request_draw();
        break;
    case HUB_MANGA_READ: {
        int p = picco_manga_current_page();
        if (key == PICCO_KEY_PREV_CHAPTER || key == PICCO_KEY_NEXT_CHAPTER) {
            int dir = key == PICCO_KEY_NEXT_CHAPTER ? 1 : -1;
            if (picco_manga_is_cbz() || !manga_sibling(dir)) picco_manga_show_page(picco_manga_chapter_target(dir));
            s_manga_page_saved = picco_manga_current_page();
            break;
        }
        if (key == PICCO_KEY_UP) { if (p > 0) picco_manga_show_page(p - 1); }
        else if (key == PICCO_KEY_DOWN) { if (p + 1 < picco_manga_page_count()) picco_manga_show_page(p + 1); }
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
        if (key == PICCO_KEY_UP) bri = bri <= 90 ? (uint8_t)(bri + 10) : 100;
        else if (key == PICCO_KEY_DOWN) bri = bri >= 10 ? (uint8_t)(bri - 10) : 0;
        if (key != PICCO_KEY_SELECT) {
            picco_frontlight_set(bri, warm);
            if (bri > 0) s_fl_level = bri;
        }
        else { go_back(); return; }
        request_draw();
        break;
    case HUB_SYNC:
        if (key == PICCO_KEY_UP) picco_sync_start(false);
        else if (key == PICCO_KEY_DOWN) picco_sync_start(true);
        else { go_back(); return; }
        request_draw();
        break;
    case HUB_SETTINGS:
        if (key == PICCO_KEY_UP) { if (s_set_focus > 0) s_set_focus--; }
        else if (key == PICCO_KEY_DOWN) { if (s_set_focus < SET_ROWS - 1) s_set_focus++; }
        else { activate_setting(s_set_focus); return; }
        request_draw();
        break;
    case HUB_SLEEP:
        break;
    default:
        if (key == PICCO_KEY_SELECT) go_back();
        break;
    }
}

static void handle_key(int key)
{
    s_keys_used = true;
    apply_key(key);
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

static bool hub_tick_inner(void);

bool picco_hub_tick(void)
{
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
    return hub_tick_inner() || keyed;
}

static bool hub_tick_inner(void)
{
    bool sw = picco_slide_switch_on();
    if (sw != s_last_slide_sw) {
        s_last_slide_sw = sw;
        apply_light_switch(sw);
        save_ui_state();
        if (s_active && s_page == HUB_FRONTLIGHT) return true;
    }
    if (s_active && s_page == HUB_BOOT) {
        if (++s_boot_frame >= s_boot_frames) finish_boot();
        return s_page != HUB_MANGA_READ;
    }
    if (s_active && s_page == HUB_MANGA_READ && s_manga_repaint) {
        s_manga_repaint = false;
        picco_manga_show_page(picco_manga_current_page());
        return false;
    }
    if (s_page == HUB_SLEEP) {
        if (++s_sleep_ticks >= 6) picco_enter_deep_sleep();   /* ~1.5 s: the sleep screen is on the panel */
        return false;
    }
    if (s_active && make_visible_thumbs(3)) return true;
    if (s_active && s_page == HUB_CONNECT) {
        picco_update_status_t up = {};
        picco_update_get_status(&up);
        if (up.running) return true;
    }
    if (s_active && s_page == HUB_SYNC) {
        picco_sync_status_t st = {};
        picco_sync_get_status(&st);
        return st.running;
    }
    if (s_active && s_page == HUB_MUSE_CHAT) {
        picco_muse_state_t st = {};
        picco_muse_get_state(&st);
        return st.busy;
    }
    return false;
}

void picco_hub_on_button(unsigned btn_mask)
{
    if (!s_active) return;
    if (s_page == HUB_TEXT_READ) {
        if (btn_mask & MUSE_BTN_UP) {
            picco_reader_prev_page(s_last_page_chars);
            request_draw();
        } else if (btn_mask & MUSE_BTN_DOWN) {
            picco_reader_next_page(s_last_page_chars);
            request_draw();
        }
    } else if (s_page == HUB_MANGA_READ) {
        int p = picco_manga_current_page();
        if ((btn_mask & MUSE_BTN_UP) && p > 0) {
            picco_manga_show_page(p - 1);
        } else if ((btn_mask & MUSE_BTN_DOWN) && p + 1 < picco_manga_page_count()) {
            picco_manga_show_page(p + 1);
        }
    } else if (s_page == HUB_LIST) {
        if (btn_mask & MUSE_BTN_UP) {
            s_list_offset = (s_list_offset >= 9) ? (s_list_offset - 9) : 0;
            request_draw();
        } else if ((btn_mask & MUSE_BTN_DOWN) && s_list_offset + 9 < s_item_count) {
            s_list_offset += 9;
            request_draw();
        }
    }
}

void picco_hub_on_open_settings(void (*cb)(void))
{
    s_open_settings_cb = cb;
}

}  // namespace muse_eink
