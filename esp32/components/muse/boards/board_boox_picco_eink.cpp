/*
 * BOOX Picco E-Ink refresh policy (SSD1677 / SSD2677 auto-detected by FreeInk).
 *
 * - Fast windowed partial refresh (~220 ms) for menus, keyboard typing, and text page turns.
 * - Configurable periodic full-clean refresh (default every 12 pages) to clear ghosting.
 * - 4-level grayscale presentation helper for Manga pages (480x800).
 */

#include <EInkDisplay.h>
#include <cstring>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "eink/muse_eink_board.h"
#include "picco/picco_hw.h"

namespace {
static const char *TAG = "picco.eink";
static EInkDisplay *s_panel;
static uint8_t *s_presented_frame;
static bool s_presented_valid;
static float s_fast_area;   /* accumulated changed-area, in full screens */
static int s_clean_interval = 12;
static bool s_force_clean_once;

struct RefreshWindow {
    int x, y, w, h;
    bool changed, full;
};

static RefreshWindow compute_window(const uint8_t *shown, const uint8_t *next, int row_bytes, int rows)
{
    const RefreshWindow full = {0, 0, row_bytes * 8, rows, true, true};
    if (!shown) return full;
    int left = row_bytes, right = -1, top = rows, bottom = -1;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < row_bytes; ++x) {
            if (shown[y * row_bytes + x] == next[y * row_bytes + x]) continue;
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
        }
    }
    if (right < 0) return {};
    RefreshWindow w = {left * 8, top, (right - left + 1) * 8, bottom - top + 1, true, false};
    if (w.w * w.h * 4 > full.w * full.h * 3) return full;
    return w;
}

static void picco_begin(void *display)
{
    s_panel = static_cast<EInkDisplay *>(display);
    heap_caps_free(s_presented_frame);
    s_presented_frame = nullptr;
    s_presented_valid = false;
    s_fast_area = 0;
    s_force_clean_once = true;

    const size_t bytes = (size_t)s_panel->getDisplayWidthBytes() * s_panel->getDisplayHeight();
    s_presented_frame = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
    ESP_LOGI(TAG, "Picco E-Ink initialized (%s, %u bytes)",
             s_panel->getControllerName() ? s_panel->getControllerName() : "SSD1677/2677",
             (unsigned)bytes);
}

static void picco_present(bool force_clean)
{
    if (!s_panel) return;
    const int row_bytes = s_panel->getDisplayWidthBytes();
    const int rows = s_panel->getDisplayHeight();
    const size_t bytes = (size_t)row_bytes * rows;
    const uint8_t *frame = s_panel->getFrameBuffer();

    bool clean = force_clean || s_force_clean_once || !s_presented_valid;
    s_force_clean_once = false;

    RefreshWindow win = compute_window(s_presented_valid ? s_presented_frame : nullptr, frame, row_bytes, rows);
    if (!clean && !win.changed) return;
    if (!clean && s_clean_interval > 0) {
        /* Area-weighted: a pet blink is not a page turn. Small updates burn
         * almost no clean budget; a full-screen change burns one page. */
        float frac = win.full ? 1.0f : (float)(win.w * win.h) / (float)(480 * 800);
        if (frac < 0.02f) frac = 0.02f;
        s_fast_area += frac;
        if (s_fast_area >= (float)s_clean_interval) clean = true;
    }

    int64_t t0 = esp_timer_get_time();
    s_panel->setCustomLUT(false);
    if (clean) {
        s_panel->displayBuffer(EInkDisplay::FULL_REFRESH, true);
        s_fast_area = 0;
    } else if (!win.full) {
        s_panel->displayWindow(win.x, win.y, win.w, win.h, true);
    } else {
        s_panel->displayBuffer(EInkDisplay::FAST_REFRESH, true);
    }

    if (s_presented_frame) {
        memcpy(s_presented_frame, frame, bytes);
        s_presented_valid = true;
    }
    ESP_LOGD(TAG, "%s refresh (%dx%d) in %d ms",
             clean ? "full" : (win.full ? "fast" : "window"),
             win.w, win.h, (int)((esp_timer_get_time() - t0) / 1000));
}

static void picco_invalidate()
{
    s_presented_valid = false;
    s_force_clean_once = true;
}

static bool picco_pending()
{
    return false;
}
}  // namespace

extern "C" {

esp_err_t picco_eink_present_gray4(const uint8_t *gray8_480x800)
{
    if (!s_panel || !gray8_480x800) return ESP_ERR_INVALID_ARG;
    const int row_bytes = s_panel->getDisplayWidthBytes();
    const int rows = s_panel->getDisplayHeight();
    const size_t bytes = (size_t)row_bytes * rows;
    uint8_t *fb = s_panel->getFrameBuffer();
    if (!fb) return ESP_ERR_INVALID_STATE;

    /* Ordered 2x2 Bayer dithering of 8-bit grayscale into crisp 1-bit e-ink framebuffer
     * (480x800 portrait -> 800x480 landscape panel coordinates) with a clean full refresh. */
    static const uint8_t bayer[2][2] = {{64, 192}, {160, 96}};
    memset(fb, 0xFF, bytes);
    for (int py = 0; py < 800; ++py) {
        for (int px = 0; px < 480; ++px) {
            uint8_t g = gray8_480x800[py * 480 + px];
            bool black = g < bayer[py & 1][px & 1];
            if (black) {
                /* Rotate portrait (px, py) -> panel (x=py, y=479-px) */
                int lx = py;
                int ly = 479 - px;
                if (lx >= 0 && lx < 800 && ly >= 0 && ly < 480) {
                    fb[ly * row_bytes + (lx >> 3)] &= (uint8_t)~(0x80u >> (lx & 7));
                }
            }
        }
    }
    s_panel->setCustomLUT(false);
    s_panel->displayBuffer(EInkDisplay::FULL_REFRESH, true);
    if (s_presented_frame) {
        memcpy(s_presented_frame, fb, bytes);
        s_presented_valid = true;
    }
    s_fast_area = 0;
    return ESP_OK;
}

void picco_eink_force_clean_next(void) { s_force_clean_once = true; }
void picco_eink_set_clean_interval(int pages) { s_clean_interval = (pages < 1) ? 1 : pages; }
int picco_eink_get_clean_interval(void) { return s_clean_interval; }

}  // extern "C"

namespace muse_eink {
const BoardRendering *board_rendering()
{
    static const BoardRendering rendering = {picco_begin, picco_present, picco_invalidate, picco_pending, 1};
    return &rendering;
}
}  // namespace muse_eink
