/*
 * BOOX Picco: safe-mode boot sequence (see picco_safemode.h).
 */
#include "picco_safemode.h"
#include "picco_safemode_logic.h"

#include <stdio.h>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "picco.safe";

/* Page-turn buttons, active-low (board_boox_picco.c). */
#define GPIO_BTN_DOWN GPIO_NUM_9
#define GPIO_BTN_UP   GPIO_NUM_21
/* Held this long through hub setup = deliberate. A wake-up tap is
 * released long before this; only a held button delays start-up. */
#define FORCE_HOLD_MS 700

static bool s_boot_checked;   /* increment+force-sample done this boot */
static bool s_active;
static bool s_crash_reset;    /* this boot followed a panic/watchdog */
static bool s_cleared;        /* counter already cleared this boot */
static uint8_t s_bad;
static bool s_unreadable;
static bool s_store_failed;   /* increment/force could not be persisted */
static char s_reason[48];
#define UI_WEDGE_MAGIC 0x55495744u   /* "UIWD" */
static RTC_NOINIT_ATTR uint32_t s_ui_wedge_magic;

void picco_safemode_note_ui_wedge(void) { s_ui_wedge_magic = UI_WEDGE_MAGIC; }

static bool bad_store(uint8_t bad)
{
    nvs_handle_t h;
    if (nvs_open("picco_safe", NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t e = nvs_set_u8(h, "bad", bad);
    if (e == ESP_ERR_NVS_TYPE_MISMATCH) {
        /* A wrong-typed entry (corruption / older build) made every
         * store fail forever, so safe mode could never be cleared.
         * Erase and rewrite it as the u8 it should be. */
        e = nvs_erase_key(h, "bad");
        if (e == ESP_OK) e = nvs_set_u8(h, "bad", bad);
    }
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    if (e != ESP_OK)
        ESP_LOGW(TAG, "bad-boot counter save failed (%s)", esp_err_to_name(e));
    return e == ESP_OK;
}

static bool side_button_held(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << GPIO_BTN_DOWN) | (1ULL << GPIO_BTN_UP),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&cfg) != ESP_OK) return false;
    if (gpio_get_level(GPIO_BTN_DOWN) && gpio_get_level(GPIO_BTN_UP)) return false;
    /* One is down: it only counts if it stays down (long-press at boot). */
    for (int waited = 0; waited < FORCE_HOLD_MS; waited += 100) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (gpio_get_level(GPIO_BTN_DOWN) && gpio_get_level(GPIO_BTN_UP)) return false;
    }
    return true;
}

void picco_safemode_early_boot_check(void)
{
    if (!picco_safemode_boot_check_should_run(s_boot_checked)) return;
    /* NVS up before board/settings ESP_ERROR_CHECKs and SD/I2C/
     * touch/display init: a blessed build crashing in any of those
     * every boot used to never move the counter (the check lived
     * in hub setup), so safe mode was unreachable and only a
     * reflash recovered. Layout-change erase mirrors
     * muse_settings_init, which would erase the same way later;
     * doing it here means the next boot can count again. */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS layout changed, erasing");
        if (nvs_flash_erase() == ESP_OK) err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        /* Leave s_boot_checked clear: hub setup retries the check
         * once muse_settings has NVS up. */
        ESP_LOGE(TAG, "early NVS init failed (%s); boot check deferred",
                 esp_err_to_name(err));
        return;
    }
    picco_safemode_boot_check();
}

bool picco_safemode_boot_check(void)
{
    if (!picco_safemode_boot_check_should_run(s_boot_checked))
        return s_active;
    s_boot_checked = true;
    nvs_handle_t h;
    s_bad = 0;
    picco_safe_stored_t stored = PICCO_SAFE_STORED_ABSENT;
    esp_err_t open_err = nvs_open("picco_safe", NVS_READONLY, &h);
    if (open_err == ESP_OK) {
        esp_err_t get_err = nvs_get_u8(h, "bad", &s_bad);
        if (get_err == ESP_OK) stored = PICCO_SAFE_STORED_OK;
        else if (get_err != ESP_ERR_NVS_NOT_FOUND)
            stored = PICCO_SAFE_STORED_UNREADABLE;
        nvs_close(h);
    } else if (open_err != ESP_ERR_NVS_NOT_FOUND) {
        stored = PICCO_SAFE_STORED_UNREADABLE;
    }
    s_unreadable = stored == PICCO_SAFE_STORED_UNREADABLE;
    if (s_unreadable)
        ESP_LOGE(TAG, "bad-boot counter unreadable: entering safe mode "
                      "rather than assuming 0");
    /* Only crash resets count toward safe mode. Power-on, external
     * reset (USB flash / reset button) and clean software restarts
     * during testing must not punish Harry into safe mode; a real
     * boot loop crashes (panic/watchdog) every time. Brownout is a
     * power problem safe mode cannot fix, so it is neutral: it neither
     * counts toward safe mode nor clears a prior crash count. */
    esp_reset_reason_t rr = esp_reset_reason();
    bool crash_reason = rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT ||
                        rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT;
    /* Consume the wedge marker either way: it describes the boot
     * that just ended, never a later clean restart. */
    bool ui_wedge = s_ui_wedge_magic == UI_WEDGE_MAGIC;
    s_ui_wedge_magic = 0;
    if (ui_wedge)
        ESP_LOGE(TAG, "previous boot ended in a UI watchdog restart");
    picco_safe_reset_t reset = picco_safemode_classify(
        crash_reason, rr == ESP_RST_BROWNOUT, ui_wedge);
    bool crash = reset == PICCO_SAFE_RESET_CRASH;
    s_crash_reset = crash;
    bool store_needed = false;
    s_bad = picco_safemode_next_bad(stored, s_bad, reset,
                                    PICCO_SAFEMODE_BAD_LIMIT,
                                    &store_needed);
    if (store_needed && !bad_store(s_bad)) {
        /* The increment exists only in RAM: the next crash boot
         * re-reads the old value and counts from there again, so
         * the limit is never reached. Enter safe mode this boot
         * instead of trusting a counter that cannot persist. */
        s_store_failed = true;
        s_bad = picco_safemode_bad_after_store(s_bad,
                                               PICCO_SAFEMODE_BAD_LIMIT,
                                               store_needed, false);
        ESP_LOGE(TAG, "bad-boot counter save failed: entering safe mode "
                      "rather than counting in RAM only");
    }
    ESP_LOGI(TAG, "reset reason %d (%s), bad-boot counter %d",
             (int)rr, crash ? "crash" : "clean", s_bad);

    bool forced = side_button_held();
    if (forced && s_bad < PICCO_SAFEMODE_BAD_LIMIT) {
        /* Stay in safe mode across any crash while fixing things, until
         * it is explicitly cleared or reverted. */
        s_bad = PICCO_SAFEMODE_BAD_LIMIT;
        if (!bad_store(s_bad)) s_store_failed = true;
    }
    s_active = forced || s_bad >= PICCO_SAFEMODE_BAD_LIMIT;
    if (s_active) {
        snprintf(s_reason, sizeof(s_reason), "%s (%d unproven start-ups)",
                 forced ? "side button held" : s_unreadable ? "counter unreadable" : s_store_failed ? "counter save failed" : "boot loop", s_bad);
        ESP_LOGE(TAG, "SAFE MODE: %s; autosync/auto-update/pet/apps off, "
                      "OTA trial NOT marked healthy", s_reason);
    } else {
        ESP_LOGI(TAG, "start-up %d of %d before safe mode (clears after 60s stable uptime)",
                 s_bad, PICCO_SAFEMODE_BAD_LIMIT);
    }
    return s_active;
}

bool picco_safemode_active(void) { return s_active; }
bool picco_safemode_crash_reset(void) { return s_crash_reset; }
int picco_safemode_bad_boots(void) { return s_bad; }
const char *picco_safemode_reason(void) { return s_active ? s_reason : ""; }

static void clear_counter(const char *why)
{
    if (s_active || s_cleared || s_bad == 0) return;
    /* mark_healthy fires every UI tick: throttle failed retries so a
     * broken NVS isn't hammered, but never claim cleared (old code)
     * when the write failed and the counter will greet the next boot. */
    static int64_t last_try_us;
    int64_t now_us = esp_timer_get_time();
    if (last_try_us && now_us - last_try_us < 10000000) return;
    last_try_us = now_us;
    if (!bad_store(0)) return;
    s_cleared = true;
    s_bad = 0;
    ESP_LOGI(TAG, "boot proven (%s): bad-boot counter cleared", why);
}

void picco_safemode_first_render(void)
{
    /* No longer proof of a healthy boot: Harry's reader rendered,
     * then panicked decoding the next PNG page, 26 reboots in a
     * row, and this clear kept safe mode from ever landing.
     * Kept as a no-op for callers; 60 s stable uptime clears. */
}
static bool stable_uptime(void)
{
    return picco_safemode_healthy_clears((uint8_t)s_bad,
                                         PICCO_SAFEMODE_BAD_LIMIT,
                                         s_active,
                                         esp_timer_get_time() / 1000);
}
void picco_safemode_mark_healthy(void)
{
    if (stable_uptime()) clear_counter("stable uptime");
}
void picco_safemode_clean_sleep(void)
{
    /* Gated the same way: sleeping 5 s after a crash boot must
     * not clear the count the crash just earned. */
    if (stable_uptime()) clear_counter("clean sleep");
}

void picco_safemode_clear_counter(void)
{
    s_bad = 0;
    s_cleared = true;
    /* One retry: a transient NVS failure here used to reboot
     * straight back into safe mode with no trace of why. */
    if (!bad_store(0)) {
        vTaskDelay(pdMS_TO_TICKS(200));
        if (!bad_store(0))
            ESP_LOGE(TAG, "counter clear failed twice; next boot may "
                          "re-enter safe mode (clear again or revert)");
    }
}

void picco_safemode_clear_and_reboot(void)
{
    ESP_LOGW(TAG, "safe mode cleared by hand: restarting normally");
    s_active = false;
    picco_safemode_clear_counter();
    esp_restart();
}
