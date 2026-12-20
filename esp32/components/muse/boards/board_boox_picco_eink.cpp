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
#include "picco/picco_eink_window.h"

namespace {
static const char *TAG = "picco.eink";
static EInkDisplay *s_panel;
static uint8_t *s_presented_frame;
static bool s_presented_valid;
static bool s_shown_once;   /* a frame has reached the panel at least once */
static int s_alloc_retry;   /* presents since the last baseline alloc attempt */
static float s_fast_area;   /* accumulated changed-area, in full screens */
static int s_clean_interval = 12;
static bool s_force_clean_once;

static void picco_begin(void *display)
{
    s_panel = static_cast<EInkDisplay *>(display);
    heap_caps_free(s_presented_frame);
    s_presented_frame = nullptr;
    s_presented_valid = false;
    s_shown_once = false;
    s_alloc_retry = 0;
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
    if (!frame || row_bytes <= 0 || rows <= 0) return;

    /* Baseline buffer missing (PSRAM was tight at begin): retry now and
     * then, but never let its absence force a full flash every frame --
     * fast refresh diffs against the driver's own old-frame plane. */
    if (!s_presented_frame && ++s_alloc_retry >= 64) {
        s_alloc_retry = 0;
        s_presented_frame = static_cast<uint8_t *>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM));
        if (s_presented_frame) ESP_LOGI(TAG, "presented-frame baseline allocated");
    }

    bool clean = force_clean || s_force_clean_once || !s_shown_once;
    s_force_clean_once = false;

    picco_eink_window_t win = picco_eink_compute_window(
        s_presented_valid ? s_presented_frame : nullptr, frame, row_bytes, rows);
    if (!clean && s_presented_valid && !win.changed) return;
    if (!clean && s_clean_interval > 0) {
        s_fast_area += picco_eink_clean_frac(win, row_bytes, rows);
        if (s_fast_area >= (float)s_clean_interval) clean = true;
    }

    int64_t t0 = esp_timer_get_time();
    s_panel->setCustomLUT(false);
    if (clean) {
        s_panel->displayBuffer(EInkDisplay::FULL_REFRESH, true);
        s_fast_area = 0;
    } else if (s_presented_valid && !win.full) {
        s_panel->displayWindow(win.x, win.y, win.w, win.h, true);
    } else {
        s_panel->displayBuffer(EInkDisplay::FAST_REFRESH, true);
    }
    s_shown_once = true;

    /* The driver returns no status and its BUSY waits break silently
     * after 30 s: a refresh that took implausibly long may never
     * have landed. Marking it the presented baseline froze the
     * panel on a stale page (later presents diffed "unchanged"
     * against a phantom). Invalidate + force one clean re-drive. */
    int64_t present_ms = (esp_timer_get_time() - t0) / 1000;
    if (present_ms > 5000) {
        ESP_LOGW(TAG, "refresh took %lld ms; baseline invalidated, forcing clean",
                 (long long)present_ms);
        s_presented_valid = false;
        s_force_clean_once = true;
    } else if (s_presented_frame) {
        memcpy(s_presented_frame, frame, bytes);
        s_presented_valid = true;
    }
    ESP_LOGD(TAG, "%s refresh (%dx%d) in %d ms",
             clean ? "full" : (win.full ? "fast" : "window"),
             win.changed ? win.w : row_bytes * 8, win.changed ? win.h : rows,
             (int)((esp_timer_get_time() - t0) / 1000));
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
    /* The rotation below writes an 800x480 panel frame; on any other
     * geometry it would run off the framebuffer. */
    if (row_bytes * 8 < 800 || rows < 480) return ESP_ERR_NOT_SUPPORTED;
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
    int64_t t0 = esp_timer_get_time();
    s_panel->displayBuffer(EInkDisplay::FULL_REFRESH, true);
    s_shown_once = true;
    /* Same phantom-baseline guard as picco_present: a refresh that
     * hung past the driver's silent BUSY timeout may never have
     * landed, so don't record it as shown or spend the clean. */
    if ((esp_timer_get_time() - t0) / 1000 > 5000) {
        ESP_LOGW(TAG, "gray4 refresh too slow; baseline invalidated");
        s_presented_valid = false;
        s_force_clean_once = true;
        return ESP_OK;
    }
    if (s_presented_frame) {
        memcpy(s_presented_frame, fb, bytes);
        s_presented_valid = true;
    }
    s_force_clean_once = false;   /* this was the clean refresh */
    s_fast_area = 0;
    return ESP_OK;
}

void picco_eink_force_clean_next(void) { s_force_clean_once = true; }
void picco_eink_set_clean_interval(int pages)
{
    s_clean_interval = pages < 1 ? 1 : pages > 1000000 ? 1000000 : pages;
    if (s_fast_area > (float)s_clean_interval) s_fast_area = (float)s_clean_interval;
}
int picco_eink_get_clean_interval(void) { return s_clean_interval; }

}  // extern "C"

namespace muse_eink {
const BoardRendering *board_rendering()
{
    static const BoardRendering rendering = {picco_begin, picco_present, picco_invalidate, picco_pending, 1};
    return &rendering;
}
}  // namespace muse_eink
