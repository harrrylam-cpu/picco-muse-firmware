/*
 * BOOX Picco (Onyx BOOX Tiles) board driver for Muse Gadget SDK.
 *
 * Hardware:
 *   - SoC: ESP32-S3 (16 MB flash, 8 MB octal PSRAM)
 *   - Display: 3.97" 800x480 SSD1677/SSD2677 monochrome E-Ink (FreeInk PICCO profile)
 *   - Touch: Parade TMA525C capacitive touch (I2C0 @ 0x24, SDA=7, SCL=8, RST=10, INT=11)
 *   - Frontlight: Dual-channel warm/cool I2C LED driver (I2C0 @ 0x38)
 *   - Charger / Battery: SGM41562 (I2C0 @ 0x03) + ADC1 on GPIO1 (2.0x divider)
 *   - RTC: PCF8563/BM8563 (I2C0 @ 0x51), synced via NTP when Wi-Fi connects
 *   - Buttons: Power/wake=GPIO2 (active-low), Up=GPIO21, Down=GPIO9, Aux=GPIO5, Slide=GPIO6
 *   - Power rails: GPIO4 latch (HIGH, held in deep sleep), GPIO0 peripheral rail (active-low)
 *   - Storage: 4-bit SDMMC microSD (CLK=41, CMD=42, D0=40, D1=39, D2=44, D3=43, CD=38)
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/rtc_io.h"
#include "driver/sdmmc_host.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "sdmmc_cmd.h"

#include "muse_board.h"
#include "muse_link.h"
#include "eink/muse_eink.h"
#include "picco/picco_clock.h"
#include "picco/picco_hw.h"
#include "picco/picco_input.h"
#include "picco/picco_power.h"
#include "picco/picco_sleep_policy.h"

#define SCREEN_W 480
#define SCREEN_H 800

/* Pin definitions (confirmed from FreeInk PICCO profile) */
#define PICCO_GPIO_PERIPH_EN   GPIO_NUM_0   /* active-low peripheral rail */
#define PICCO_GPIO_BAT_ADC     GPIO_NUM_1   /* ADC1_CH0, 2.0x divider */
#define PICCO_GPIO_BTN_POWER   GPIO_NUM_2   /* active-low, RTC ext0 wake */
#define PICCO_GPIO_PWR_LATCH   GPIO_NUM_4   /* drive HIGH, hold in deep sleep */
#define PICCO_GPIO_BTN_AUX     GPIO_NUM_5   /* active-low */
#define PICCO_GPIO_SLIDE_SW    GPIO_NUM_6   /* INPUT_PULLUP, LOW = ON */
#define PICCO_GPIO_I2C_SDA     GPIO_NUM_7
#define PICCO_GPIO_I2C_SCL     GPIO_NUM_8
#define PICCO_GPIO_BTN_DOWN    GPIO_NUM_9   /* active-low */
#define PICCO_GPIO_TOUCH_RST   GPIO_NUM_10
#define PICCO_GPIO_TOUCH_INT   GPIO_NUM_11  /* active-low */
#define PICCO_GPIO_BTN_UP      GPIO_NUM_21  /* active-low */

#define PICCO_GPIO_SD_CD       GPIO_NUM_38
#define PICCO_GPIO_SD_D1       GPIO_NUM_39
#define PICCO_GPIO_SD_D0       GPIO_NUM_40
#define PICCO_GPIO_SD_CLK      GPIO_NUM_41
#define PICCO_GPIO_SD_CMD      GPIO_NUM_42
#define PICCO_GPIO_SD_D3       GPIO_NUM_43
#define PICCO_GPIO_SD_D2       GPIO_NUM_44

#define PICCO_I2C_ADDR_CHARGER 0x03  /* SGM41562 */
#define PICCO_I2C_ADDR_TOUCH   0x24  /* Parade TMA525C */
#define PICCO_I2C_ADDR_FL      0x38  /* Dual-channel warm/cool LED driver */
#define PICCO_I2C_ADDR_RTC     0x51  /* PCF8563 / BM8563 */

static const char *TAG = "picco";

static EXT_RAM_BSS_ATTR muse_gpio_button_t s_btn_power, s_btn_up, s_btn_down, s_btn_aux;  /* PSRAM: internal BSS budget */
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_dev_touch, s_dev_fl, s_dev_charger, s_dev_rtc;
static picco_charger_kind_t s_charger_kind;
static uint8_t s_charger_addr;
static SemaphoreHandle_t s_i2c_lock;

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_adc_cali;

static bool s_touch_ready;
static bool s_was_pressed;
static int16_t s_last_x, s_last_y;

static bool s_fl_configured;
static uint8_t s_fl_brightness = 25;
static uint8_t s_fl_warm = 50;

static sdmmc_card_t *s_sd_card;
static SemaphoreHandle_t s_sd_lock;
static bool s_usbmsc_mode;
static bool s_sd_mount_failed;   /* inserted card FatFs refused (exFAT...) */
static int s_sntp_state;          /* 0 off, 1 starting, 2 running */
static portMUX_TYPE s_sntp_mux = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_ntp_last_sync;   /* epoch of last NTP sync, 0 = never this boot */

/* ─── Shared I2C helpers ────────────────────────────────────────────────── */

static esp_err_t i2c_add_if_present(uint8_t addr, i2c_master_dev_handle_t *out)
{
    if (i2c_master_probe(s_i2c_bus, addr, 50) != ESP_OK) return ESP_ERR_NOT_FOUND;
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 400000,
    };
    return i2c_master_bus_add_device(s_i2c_bus, &cfg, out);
}

static esp_err_t i2c_reg_write(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    if (!dev) return ESP_ERR_INVALID_STATE;
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(dev, buf, sizeof(buf), 50);
}

static esp_err_t i2c_reg_read(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *out, size_t len)
{
    if (!dev) return ESP_ERR_INVALID_STATE;
    return i2c_master_transmit_receive(dev, &reg, 1, out, len, 50);
}

static esp_err_t i2c_reg_update(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t mask, uint8_t val)
{
    uint8_t cur = 0;
    esp_err_t err = i2c_reg_read(dev, reg, &cur, 1);
    if (err != ESP_OK) return err;
    return i2c_reg_write(dev, reg, (uint8_t)((cur & ~mask) | (val & mask)));
}

/* ─── Dual-channel warm/cool frontlight (@ 0x38) ────────────────────────── */

static const uint8_t PICCO_FL_LUT[10][10][4] = {
    {{1, 0, 24, 0},
     {14, 0, 31, 0},
     {34, 0, 31, 0},
     {55, 0, 31, 0},
     {75, 0, 31, 0},
     {95, 0, 31, 0},
     {116, 0, 31, 0},
     {136, 0, 31, 0},
     {157, 0, 31, 0},
     {177, 0, 31, 0}},
    {{1, 1, 19, 0},
     {10, 3, 31, 1},
     {30, 1, 31, 8},
     {50, 1, 31, 19},
     {71, 8, 31, 31},
     {91, 28, 31, 31},
     {112, 48, 31, 31},
     {132, 69, 31, 31},
     {152, 89, 31, 31},
     {173, 110, 31, 31}},
    {{1, 3, 17, 2},
     {5, 1, 31, 10},
     {25, 1, 31, 22},
     {46, 12, 31, 31},
     {66, 32, 31, 31},
     {86, 53, 31, 31},
     {107, 73, 31, 31},
     {127, 94, 31, 31},
     {148, 114, 31, 31},
     {168, 134, 31, 31}},
    {{1, 2, 14, 7},
     {1, 1, 29, 18},
     {20, 6, 31, 31},
     {40, 27, 31, 31},
     {61, 47, 31, 31},
     {81, 67, 31, 31},
     {101, 88, 31, 31},
     {122, 108, 31, 31},
     {142, 129, 31, 31},
     {162, 149, 31, 31}},
    {{2, 1, 10, 12},
     {1, 1, 23, 26},
     {13, 16, 31, 31},
     {34, 37, 31, 31},
     {54, 57, 31, 31},
     {74, 78, 31, 31},
     {95, 98, 31, 31},
     {115, 118, 31, 31},
     {136, 139, 31, 31},
     {156, 159, 31, 31}},
    {{1, 2, 7, 16},
     {1, 4, 17, 31},
     {5, 24, 31, 31},
     {26, 45, 31, 31},
     {46, 65, 31, 31},
     {66, 86, 31, 31},
     {87, 106, 31, 31},
     {107, 126, 31, 31},
     {128, 147, 31, 31},
     {148, 167, 31, 31}},
    {{3, 1, 3, 21},
     {2, 11, 11, 31},
     {1, 31, 25, 31},
     {15, 51, 31, 31},
     {36, 72, 31, 31},
     {56, 92, 31, 31},
     {76, 113, 31, 31},
     {97, 133, 31, 31},
     {117, 153, 31, 31},
     {138, 174, 31, 31}},
    {{2, 1, 0, 26},
     {2, 16, 5, 31},
     {2, 37, 14, 31},
     {1, 57, 31, 31},
     {21, 77, 31, 31},
     {42, 98, 31, 31},
     {62, 118, 31, 31},
     {82, 138, 31, 31},
     {103, 159, 31, 31},
     {123, 179, 31, 31}},
    {{1, 1, 0, 26},
     {1, 21, 0, 31},
     {1, 41, 4, 31},
     {1, 62, 12, 31},
     {1, 82, 26, 31},
     {17, 102, 31, 31},
     {37, 123, 31, 31},
     {58, 143, 31, 31},
     {78, 164, 31, 31},
     {98, 184, 31, 31}},
    {{0, 5, 0, 31},
     {0, 25, 0, 31},
     {0, 46, 0, 31},
     {0, 66, 0, 31},
     {0, 86, 0, 31},
     {0, 107, 0, 31},
     {0, 127, 0, 31},
     {0, 147, 0, 31},
     {0, 167, 0, 31},
     {0, 184, 0, 31}},
};

static esp_err_t fl_configure_locked(void)
{
    if (!s_dev_fl) return ESP_ERR_NOT_FOUND;
    esp_err_t err = i2c_reg_update(s_dev_fl, 0x00, 0x80, 0x00);  /* leave standby */
    if (err != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(2));
    bool ok = (i2c_reg_write(s_dev_fl, 0x50, 0x03) == ESP_OK);
    ok = (i2c_reg_update(s_dev_fl, 0x01, 0x07, 0x00) == ESP_OK) && ok;
    ok = (i2c_reg_write(s_dev_fl, 0x02, 0x38) == ESP_OK) && ok;
    s_fl_configured = ok;
    return ok ? ESP_OK : ESP_FAIL;
}

static esp_err_t fl_apply_locked(uint8_t brightness_pct, uint8_t warm_pct)
{
    /* Missed at boot (the LED driver was still powering up)? Look again now. */
    if (!s_dev_fl && i2c_add_if_present(PICCO_I2C_ADDR_FL, &s_dev_fl) == ESP_OK) {
        ESP_LOGI(TAG, "frontlight found late at 0x%02x", PICCO_I2C_ADDR_FL);
    }
    if (!s_dev_fl) return ESP_ERR_NOT_FOUND;
    if (brightness_pct > 100) brightness_pct = 100;
    if (warm_pct > 100) warm_pct = 100;

    if (brightness_pct == 0) {
        ESP_LOGI(TAG, "frontlight off");
        /* Checked like the on-path: discarding these recorded
         * applied=0 while a NACK left the light burning, no retry. */
        bool ok = i2c_reg_update(s_dev_fl, 0x00, 0x14, 0x00) == ESP_OK;
        ok = (i2c_reg_update(s_dev_fl, 0x00, 0x0b, 0x00) == ESP_OK) && ok;
        ok = (i2c_reg_update(s_dev_fl, 0x00, 0x80, 0x80) == ESP_OK) && ok;  /* standby */
        s_fl_configured = false;
        if (!ok) ESP_LOGW(TAG, "frontlight off I2C write failed");
        return ok ? ESP_OK : ESP_FAIL;
    }

    if (!s_fl_configured) {
        esp_err_t err = fl_configure_locked();
        if (err != ESP_OK) return err;
    }

    /* Stock Boox levels (FreeInk's FrontlightManager, recovered from the retail
     * firmware): 10 warmth rows x 10 brightness steps of {cool PWM, warm PWM,
     * cool current, warm current}, blended between neighbours. */
    float bn = (float)(brightness_pct - 1) / 99.0f;
    float step = 9.0f * bn * sqrtf(bn);
    float warmth = (9.0f * warm_pct) / 100.0f;
    int b = step >= 9 ? 8 : (int)step;
    int w = warmth >= 9 ? 8 : (int)warmth;
    float bf = step - b, wf = warmth - w;
#define FL_BLEND(f) ((uint8_t)((1 - wf) * ((1 - bf) * PICCO_FL_LUT[w][b][f] + bf * PICCO_FL_LUT[w][b + 1][f]) + \
                               wf * ((1 - bf) * PICCO_FL_LUT[w + 1][b][f] + bf * PICCO_FL_LUT[w + 1][b + 1][f]) + 0.5f))
    bool cool_on = warm_pct < 100, warm_on = warm_pct > 0;
    uint8_t cool_pwm = cool_on ? (FL_BLEND(0) ? FL_BLEND(0) : 1) : 0;
    uint8_t warm_pwm = warm_on ? (FL_BLEND(1) ? FL_BLEND(1) : 1) : 0;
    uint8_t cool_cur = cool_on ? FL_BLEND(2) : 0;
    uint8_t warm_cur = warm_on ? FL_BLEND(3) : 0;
#undef FL_BLEND
    ESP_LOGI(TAG, "frontlight %u%% warm %u%%: pwm %u/%u current %u/%u", brightness_pct, warm_pct, cool_pwm, warm_pwm,
             cool_cur, warm_cur);

    bool ok = i2c_reg_write(s_dev_fl, 0x03, cool_pwm) == ESP_OK;
    ok = (i2c_reg_write(s_dev_fl, 0x04, warm_pwm) == ESP_OK) && ok;
    ok = (i2c_reg_update(s_dev_fl, 0x05, 0x1f, cool_cur) == ESP_OK) && ok;
    ok = (i2c_reg_update(s_dev_fl, 0x06, 0x1f, warm_cur) == ESP_OK) && ok;
    ok = (i2c_reg_update(s_dev_fl, 0x00, 0x14, cool_pwm ? 0x04 : 0x00) == ESP_OK) && ok;
    ok = (i2c_reg_update(s_dev_fl, 0x00, 0x0b, warm_pwm ? 0x02 : 0x00) == ESP_OK) && ok;
    if (!ok) ESP_LOGW(TAG, "frontlight I2C write failed");
    return ok ? ESP_OK : ESP_FAIL;
}

/* Debounced NVS commit: a slider drag fires set() per step; commit
 * once 300 ms after the last change. A crash inside that window
 * loses only the final step, never resets to a default. */
static esp_timer_handle_t s_fl_save_timer;
/* Per-field dirty: only a field Harry actually changed this boot
 * is ever written. If the boot load failed transiently, the RAM
 * default for the untouched field must not overwrite the stored
 * level when the other field is saved (settings/pet/stocks class). */
static volatile bool s_fl_bri_dirty, s_fl_warm_dirty;
static SemaphoreHandle_t s_fl_save_lock;
static void fl_save_now(void)
{
    /* The debounce timer and the sleep flush can both land here:
     * serialize, or the older snapshot can commit after the newer
     * one and the level reverts at the next boot. */
    if (s_fl_save_lock) xSemaphoreTake(s_fl_save_lock, portMAX_DELAY);
    if (s_fl_bri_dirty || s_fl_warm_dirty) {
        uint8_t bri = s_fl_brightness, warm = s_fl_warm;
        bool do_bri = s_fl_bri_dirty, do_warm = s_fl_warm_dirty;
        nvs_handle_t h;
        esp_err_t e = nvs_open("picco", NVS_READWRITE, &h);
        esp_err_t e_bri = ESP_OK, e_warm = ESP_OK;
        if (e == ESP_OK) {
            /* Attempt every dirty field and commit what landed: a
             * short-circuit left the first set uncommitted for a
             * later unrelated commit to persist silently. */
            if (do_bri) e_bri = nvs_set_u8(h, "fl_bri", bri);
            if (do_warm) e_warm = nvs_set_u8(h, "fl_warm", warm);
            if ((do_bri && e_bri == ESP_OK) || (do_warm && e_warm == ESP_OK))
                e = nvs_commit(h);
            else
                e = e_bri != ESP_OK ? e_bri : e_warm;
            nvs_close(h);
        }
        if (e != ESP_OK) {
            /* Keep dirty: the sleep flush (or next change) retries instead
             * of the level silently reverting at the next boot. */
            ESP_LOGW(TAG, "frontlight save failed (%s); will retry", esp_err_to_name(e));
        } else {
            /* A change that landed mid-save restarted the debounce
             * timer; only clear dirty when the snapshot is current. */
            if (do_bri && e_bri == ESP_OK && s_fl_brightness == bri)
                s_fl_bri_dirty = false;
            if (do_warm && e_warm == ESP_OK && s_fl_warm == warm)
                s_fl_warm_dirty = false;
            ESP_LOGI(TAG, "frontlight saved: %u%% warm %u%%", bri, warm);
        }
    }
    if (s_fl_save_lock) xSemaphoreGive(s_fl_save_lock);
}
static void fl_save_cb(void *arg) { (void)arg; fl_save_now(); }
void picco_frontlight_flush(void)
{
    if (s_fl_save_timer) esp_timer_stop(s_fl_save_timer);
    fl_save_now();
}
/* Crash-safe apply (Harry: pressing Light restarted the device):
 * bounded I2C-lock wait (never hang the UI task behind a stuck
 * touch/charger holder), brightness ramped in <=25% steps so a
 * jump to full cannot brown out a weak battery, and any I2C error
 * marks the driver unconfigured so the next press reconfigures
 * instead of writing into a wedged chip. */
static uint8_t s_fl_applied_bri;
static esp_err_t fl_apply_ramped(uint8_t bri, uint8_t warm)
{
    if (!s_i2c_lock) return ESP_OK;
    if (xSemaphoreTake(s_i2c_lock, pdMS_TO_TICKS(250)) != pdTRUE) {
        ESP_LOGW(TAG, "frontlight: I2C busy, apply skipped");
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = ESP_OK;
    int from = s_fl_applied_bri, to = bri;
    if (to > from + 25) {
        for (int step = from + 25; step < to && err == ESP_OK; step += 25) {
            err = fl_apply_locked((uint8_t)step, warm);
            if (err == ESP_OK) vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    if (err == ESP_OK) err = fl_apply_locked(bri, warm);
    if (err == ESP_OK) s_fl_applied_bri = bri;
    else s_fl_configured = false;   /* reconfigure next press */
    xSemaphoreGive(s_i2c_lock);
    return err;
}

esp_err_t picco_frontlight_set(uint8_t brightness_pct, uint8_t warm_pct)
{
    if (brightness_pct > 100) brightness_pct = 100;
    if (warm_pct > 100) warm_pct = 100;
    bool bri_changed = brightness_pct != s_fl_brightness;
    bool warm_changed = warm_pct != s_fl_warm;
    s_fl_brightness = brightness_pct;
    s_fl_warm = warm_pct;
    if (bri_changed || warm_changed) {
        if (bri_changed) s_fl_bri_dirty = true;
        if (warm_changed) s_fl_warm_dirty = true;
        if (!s_fl_save_timer) {
            const esp_timer_create_args_t args = {.callback = fl_save_cb, .name = "fl_save"};
            esp_timer_create(&args, &s_fl_save_timer);
        }
        if (s_fl_save_timer) {
            esp_timer_stop(s_fl_save_timer);
            esp_timer_start_once(s_fl_save_timer, 300000);
        } else {
            fl_save_now();   /* no timer: commit immediately */
        }
    }
    return fl_apply_ramped(s_fl_brightness, s_fl_warm);
}

/* Hardware only: safe mode / slide-switch off / quiet wake must never
 * overwrite Harry's saved level (the old safe-mode set(50) persisted
 * 50% over his setting after every crash loop). */
esp_err_t picco_frontlight_apply_temp(uint8_t brightness_pct, uint8_t warm_pct)
{
    if (brightness_pct > 100) brightness_pct = 100;
    if (warm_pct > 100) warm_pct = 100;
    return fl_apply_ramped(brightness_pct, warm_pct);
}

void picco_frontlight_get(uint8_t *brightness_pct, uint8_t *warm_pct)
{
    if (brightness_pct) *brightness_pct = s_fl_brightness;
    if (warm_pct) *warm_pct = s_fl_warm;
}

/* ─── Parade TMA525C Capacitive Touch (@ 0x24) ──────────────────────────── */

static uint16_t tma_crc16(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xFFFF;
    while (n--) {
        crc ^= (uint16_t)(*p++) << 8;
        for (uint8_t b = 0; b < 8; ++b) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static bool tma_wait_int(int timeout_ms)
{
    int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    while (gpio_get_level(PICCO_GPIO_TOUCH_INT) != 0) {
        if (esp_timer_get_time() >= deadline) return false;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return true;
}

static uint16_t tma_read_report_locked(uint8_t *buf, uint16_t cap)
{
    if (!s_dev_touch) return 0;
    uint8_t hdr[2] = {0};
    if (i2c_master_receive(s_dev_touch, hdr, 2, 20) != ESP_OK) return 0;
    uint16_t len = (uint16_t)hdr[0] | ((uint16_t)hdr[1] << 8);
    if (len < 2) return 0;
    if (len > cap) {
        /* Read and discard the whole report (bounded): leaving the tail
         * queued made the next header read parse mid-report garbage,
         * and touch stayed desynced until the queue happened to drain. */
        if (i2c_master_receive(s_dev_touch, buf, cap, 20) != ESP_OK) return 0;
        size_t left = picco_tma_drain_bytes(len, cap);
        while (left) {
            size_t chunk = left > cap ? cap : left;
            if (i2c_master_receive(s_dev_touch, buf, chunk, 20) != ESP_OK) break;
            left -= chunk;
        }
        return 0;
    }
    if (i2c_master_receive(s_dev_touch, buf, len, 20) != ESP_OK) return 0;
    return len;
}

static esp_err_t touch_init_locked(void)
{
    const gpio_config_t rst_cfg = {
        .pin_bit_mask = BIT64(PICCO_GPIO_TOUCH_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    const gpio_config_t int_cfg = {
        .pin_bit_mask = BIT64(PICCO_GPIO_TOUCH_INT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&rst_cfg);
    gpio_config(&int_cfg);

    /* Stock reset timing: HIGH 1ms, LOW 10ms, HIGH 50ms */
    gpio_set_level(PICCO_GPIO_TOUCH_RST, 1);
    esp_rom_delay_us(1000);
    gpio_set_level(PICCO_GPIO_TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PICCO_GPIO_TOUCH_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));

    /* The real chip boots its firmware for a few hundred ms after reset and
     * NACKs until then (the emulator answers at once). Keep probing for ~1.5 s. */
    esp_err_t probe = ESP_ERR_NOT_FOUND;
    for (int i = 0; i < 30 && probe != ESP_OK; ++i) {
        probe = i2c_add_if_present(PICCO_I2C_ADDR_TOUCH, &s_dev_touch);
        if (probe != ESP_OK) vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (probe != ESP_OK) {
        ESP_LOGW(TAG, "TMA525C not answering at 0x%02x (INT=%d)", PICCO_I2C_ADDR_TOUCH,
                 gpio_get_level(PICCO_GPIO_TOUCH_INT));
        return probe;
    }

    uint8_t buf[64];
    for (int i = 0; i < 4 && gpio_get_level(PICCO_GPIO_TOUCH_INT) == 0; ++i) {
        vTaskDelay(pdMS_TO_TICKS(50));
        tma_read_report_locked(buf, sizeof(buf));
    }

    /* Read HID descriptor (reg 0x0001) to detect bootloader vs app mode */
    uint8_t mode = 0;
    const uint8_t desc_cmd[2] = {0x01, 0x00};
    for (int attempt = 0; attempt < 3 && mode == 0; ++attempt) {
        if (i2c_master_transmit(s_dev_touch, desc_cmd, sizeof(desc_cmd), 50) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (tma_wait_int(400) && tma_read_report_locked(buf, sizeof(buf)) >= 3) {
            mode = buf[2];
        }
    }

    ESP_LOGI(TAG, "TMA525C probe ok; reported mode=0x%02x (len/buf: %02x %02x %02x) INT=%d",
             mode, buf[0], buf[1], buf[2], gpio_get_level(PICCO_GPIO_TOUCH_INT));

    /* PIP mode byte, as the stock driver reads it: 0xFF = bootloader, 0xF7 = application. */
    if (mode == 0xFF) {
        uint8_t pkt[] = {0x04, 0x00, 0x0B, 0x00, 0x40, 0x00, 0x01, 0x3B, 0x00, 0x00, 0x00, 0x00, 0x17};
        uint16_t crc = tma_crc16(&pkt[6], 4);
        pkt[10] = (uint8_t)(crc & 0xFF);
        pkt[11] = (uint8_t)(crc >> 8);
        i2c_master_transmit(s_dev_touch, pkt, sizeof(pkt), 50);
        if (tma_wait_int(400)) tma_read_report_locked(buf, sizeof(buf));
        mode = 0xF7;
    }

    if (mode != 0xF7) {
        /* Unrecognised answer: the chip is on the bus, so try it anyway rather
         * than leave the screen dead. The log line above shows what it said. */
        ESP_LOGW(TAG, "TMA525C mode 0x%02x not recognised; enabling touch anyway", mode);
        mode = 0xF7;
    }

    if (mode == 0xF7) {
        const uint8_t wake_cmd[] = {0x05, 0x00, 0x00, 0x08};
        i2c_master_transmit(s_dev_touch, wake_cmd, sizeof(wake_cmd), 50);
        if (tma_wait_int(250)) tma_read_report_locked(buf, sizeof(buf));
        s_touch_ready = true;
        ESP_LOGI(TAG, "TMA525C touch ready");
        return ESP_OK;
    }
    return ESP_FAIL;
}

/* Touch, as the stock driver reads it (FreeInk InputManager): every report is a
 * 2-byte length then the whole report; touch reports have ID 0x01, the record
 * count in byte 5 bits 0-4 and 10-byte records from byte 7 (rec[1] bits 5-6 =
 * event, 3 = lift-off; rec[2..3] = X, rec[4..5] = Y). A report whose records are
 * all lift-offs, or that has none (7 bytes), is the finger leaving: missing that
 * left every tap "held" until the next touch, so each tap needed two. */
/* Bounded per poll: a stuck-low INT must not hold the shared I2C lock
 * (frontlight/charger/RTC ride it) through an endless report stream;
 * the next 15 ms poll continues the drain. */
#define TOUCH_DRAIN_REPORTS 8
#define TOUCH_STALE_US (3 * 1000000LL)
static int64_t s_touch_seen_us;

static bool s_release_pending;   /* a quick tap: reported as pressed once, released on the next read */

static bool touch_read(int16_t *x, int16_t *y)
{
    if (!s_touch_ready || !s_i2c_lock) return false;
    if (s_release_pending) {
        s_release_pending = false;
        return false;
    }
    if (gpio_get_level(PICCO_GPIO_TOUCH_INT) != 0) {
        /* Nothing pending: a resting finger stays pressed, but not forever. */
        if (s_was_pressed && esp_timer_get_time() - s_touch_seen_us > TOUCH_STALE_US) s_was_pressed = false;
        if (s_was_pressed) {
            *x = s_last_x;
            *y = s_last_y;
        }
        return s_was_pressed;
    }

    /* Sized for the largest valid report (31 records): a palm/multi-touch
     * report used to overflow the old 128-byte buffer and desync the
     * report stream (see tma_read_report_locked's drain). */
    uint8_t buf[PICCO_TMA_MAX_REPORT];
    bool saw_live = false;
    /* Bounded like every other runtime taker: portMAX_DELAY here let
     * a wedged holder pin the input task (buttons/sleep ride it).
     * On timeout report last state; the next 15 ms poll retries --
     * but a press with no live report inside the stale window is
     * released, not held forever. */
    if (xSemaphoreTake(s_i2c_lock, pdMS_TO_TICKS(50)) != pdTRUE) {
        if (s_was_pressed && esp_timer_get_time() - s_touch_seen_us > TOUCH_STALE_US)
            s_was_pressed = false;
        if (s_was_pressed) { *x = s_last_x; *y = s_last_y; }
        return s_was_pressed;
    }
    for (int n = 0; n < TOUCH_DRAIN_REPORTS; ++n) {
        if (n > 0 && gpio_get_level(PICCO_GPIO_TOUCH_INT) != 0) break;
        uint16_t len = tma_read_report_locked(buf, sizeof(buf));
        if (len == 0) break;   /* I2C error / oversize drained: don't hammer a wedged chip */
        int16_t px = 0, py = 0;
        picco_tma_result_t r = picco_tma_parse(buf, len, SCREEN_W, SCREEN_H, &px, &py);
        if (r == PICCO_TMA_NONE) continue;   /* not a touch report */
        if (r == PICCO_TMA_LIFT) {
            bool ended = s_was_pressed || saw_live;
            s_was_pressed = false;
            /* More reports queued behind this lift belong to the
             * next gesture: stop here so the UI sees this release
             * edge before that press (see picco_tma_drain_stop). */
            if (picco_tma_drain_stop(ended,
                                     gpio_get_level(PICCO_GPIO_TOUCH_INT) == 0))
                break;
            continue;
        }
        if (!s_was_pressed && muse_link_state() == MUSE_LINK_CONFIRM) muse_link_talk_press();
        s_was_pressed = true;
        saw_live = true;
        s_last_x = px;
        s_last_y = py;
        s_touch_seen_us = esp_timer_get_time();
    }
    xSemaphoreGive(s_i2c_lock);

    /* Stale check on the drain path too: INT stuck low / repeated
     * I2C errors returned s_was_pressed regardless of age, so the
     * finger stayed "down" forever and later touches merged into
     * the stuck press. No live report in the window = released. */
    if (s_was_pressed && !saw_live &&
        esp_timer_get_time() - s_touch_seen_us > TOUCH_STALE_US)
        s_was_pressed = false;

    /* A quick tap's press and lift-off often arrive in the same drain. Ending
     * on "released" dropped the press entirely, so only a firm hold worked.
     * Report the press now and the release on the next read. */
    if (saw_live && !s_was_pressed) {
        s_release_pending = true;
        *x = s_last_x;
        *y = s_last_y;
        return true;
    }
    if (s_was_pressed) {
        *x = s_last_x;
        *y = s_last_y;
    }
    return s_was_pressed;
}

/* ─── PCF8563 Hardware RTC (@ 0x51) + NTP Sync ──────────────────────────── */

static uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

esp_err_t picco_rtc_read(struct tm *out_tm)
{
    if (!out_tm || !s_dev_rtc || !s_i2c_lock) return ESP_ERR_INVALID_STATE;
    uint8_t r[7] = {0};
    /* Bounded like read_power: a wedged lock holder must not pin the
     * SNTP callback (or boot) forever. */
    if (xSemaphoreTake(s_i2c_lock, pdMS_TO_TICKS(250)) != pdTRUE)
        return ESP_ERR_TIMEOUT;
    esp_err_t err = i2c_reg_read(s_dev_rtc, 0x02, r, sizeof(r));
    xSemaphoreGive(s_i2c_lock);
    if (err != ESP_OK) return err;
    /* VL, century, non-BCD nibbles and out-of-range fields all reject:
     * timegm() would otherwise normalize garbage into a plausible
     * wrong wall clock that every "clock is set" check believes. */
    if (!picco_rtc_decode(r, out_tm)) return ESP_ERR_INVALID_RESPONSE;
    return ESP_OK;
}

esp_err_t picco_rtc_write(const struct tm *in_tm)
{
    if (!s_dev_rtc || !s_i2c_lock) return ESP_ERR_INVALID_STATE;
    /* Validate before the casts: tm_sec 300 or year 2100 used to wrap
     * into register garbage the next boot would restore. */
    if (!picco_rtc_tm_valid(in_tm)) return ESP_ERR_INVALID_ARG;
    uint8_t pkt[8] = {
        0x02,
        bin2bcd((uint8_t)in_tm->tm_sec),   /* VL bit clear */
        bin2bcd((uint8_t)in_tm->tm_min),
        bin2bcd((uint8_t)in_tm->tm_hour),
        bin2bcd((uint8_t)in_tm->tm_mday),
        (uint8_t)(in_tm->tm_wday & 0x07),
        bin2bcd((uint8_t)(in_tm->tm_mon + 1)),   /* century bit clear */
        bin2bcd((uint8_t)(in_tm->tm_year - 100)),
    };
    if (xSemaphoreTake(s_i2c_lock, pdMS_TO_TICKS(250)) != pdTRUE)
        return ESP_ERR_TIMEOUT;
    esp_err_t err = i2c_master_transmit(s_dev_rtc, pkt, sizeof(pkt), 50);
    xSemaphoreGive(s_i2c_lock);
    return err;
}

static void sntp_sync_cb(struct timeval *tv)
{
    /* The time SNTP just stepped us to (tv), not a fresh time(NULL)
     * that a racing setter could have moved again. */
    int64_t now = tv ? (int64_t)tv->tv_sec : (int64_t)time(NULL);
    if (!picco_clock_ntp_plausible(now)) {
        /* Bogus answer (captive-portal/rogue DNS can point the pool
         * anywhere): SNTP already stepped the system clock, so put
         * it back from the RTC when the RTC has a sane time, and
         * never stamp or store the bogus epoch. */
        ESP_LOGW(TAG, "NTP answer %lld implausible; ignoring", (long long)now);
        struct tm rtc_tm = {0};
        if (picco_rtc_read(&rtc_tm) == ESP_OK && rtc_tm.tm_year >= 125) {
            struct timeval back = {.tv_sec = timegm(&rtc_tm), .tv_usec = 0};
            settimeofday(&back, NULL);
            ESP_LOGW(TAG, "clock restored from RTC after bogus NTP");
        } else {
            /* No sane RTC to restore (fresh/VL/dead RTC -- exactly
             * when NTP matters): SNTP already stepped us to the
             * bogus epoch, and lower-bound-only "clock set" checks
             * would believe e.g. year 2100. Park at epoch 0 so
             * every unset-clock check fires instead. */
            struct timeval zero = {.tv_sec = 0, .tv_usec = 0};
            settimeofday(&zero, NULL);
            ESP_LOGW(TAG, "clock parked unset after bogus NTP (no sane RTC)");
        }
        return;
    }
    /* Drift correction: NTP just stepped the system clock; measure
     * RTC-vs-NTP before overwriting the RTC, log it, then write the
     * corrected UTC into the PCF8563 (RTC always holds UTC). */
    struct tm rtc_tm = {0};
    if (picco_rtc_read(&rtc_tm) == ESP_OK && rtc_tm.tm_year >= 125) {
        int64_t rtc_epoch = (int64_t)timegm(&rtc_tm);
        int64_t drift = now - rtc_epoch;
        /* A plausible-window answer (2025-2099) is not proof: one
         * rogue 2099 answer used to stamp last-sync, overwrite the
         * RTC, and survive power loss. Against a sane RTC, a step
         * beyond any real drift is rejected like a bogus answer;
         * with no sane RTC the first plausible sync still wins. */
        if (drift > 7LL * 86400 || drift < -7LL * 86400) {
            struct timeval back = {.tv_sec = (time_t)rtc_epoch, .tv_usec = 0};
            settimeofday(&back, NULL);
            ESP_LOGW(TAG, "NTP step %lld s vs sane RTC rejected; clock restored",
                     (long long)drift);
            return;
        }
        if (drift > 2 || drift < -2)
            ESP_LOGI(TAG, "RTC drift %lld s corrected by NTP", (long long)drift);
    }
    s_ntp_last_sync = now;
    struct tm utc = {0};
    time_t now_t = (time_t)now;
    gmtime_r(&now_t, &utc);
    esp_err_t werr = picco_rtc_write(&utc);
    if (werr == ESP_OK) {
        ESP_LOGI(TAG, "NTP synced -> PCF8563 RTC updated (%04d-%02d-%02d %02d:%02d UTC)",
                 utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min);
    } else {
        /* System clock is synced either way; say the RTC copy failed
         * so a stale clock after the next power loss has a reason. */
        ESP_LOGW(TAG, "NTP synced but RTC write failed: %s", esp_err_to_name(werr));
    }
}

int64_t picco_ntp_last_sync(void) { return s_ntp_last_sync; }

void picco_ntp_sync_now(void)
{
    /* UI tick and the sync task can both call this on a Wi-Fi join;
     * the old unsynchronized flag let both run esp_sntp_init(), or a
     * restart land before init finished. Claim under the spinlock,
     * init outside it. */
    int action = 0;   /* 1 = init, 2 = restart */
    portENTER_CRITICAL(&s_sntp_mux);
    if (s_sntp_state == 0) {
        s_sntp_state = 1;
        action = 1;
    } else if (s_sntp_state == 2) {
        /* Claim the restart too: UI tick + sync task both landing
         * here on a Wi-Fi join ran esp_sntp_restart() concurrently
         * (stop+init on shared lwIP state, not thread-safe). */
        s_sntp_state = 3;
        action = 2;
    }
    portEXIT_CRITICAL(&s_sntp_mux);
    if (action == 1) {
        esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, "pool.ntp.org");
        esp_sntp_setservername(1, "time.google.com");
        esp_sntp_set_time_sync_notification_cb(sntp_sync_cb);
        esp_sntp_init();
        portENTER_CRITICAL(&s_sntp_mux);
        s_sntp_state = 2;
        portEXIT_CRITICAL(&s_sntp_mux);
    } else if (action == 2) {
        esp_sntp_restart();
        portENTER_CRITICAL(&s_sntp_mux);
        s_sntp_state = 2;
        portEXIT_CRITICAL(&s_sntp_mux);
    }
}

/* ─── 4-Bit SDMMC microSD Card (/sdcard) ────────────────────────────────── */

static void ensure_sd_dirs(void)
{
    static const char *const dirs[] = {
        "/sdcard/news", "/sdcard/books", "/sdcard/manga",
        "/sdcard/muse", "/sdcard/.picco_state",
    };
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        if (mkdir(dirs[i], 0755) == 0) continue;
        /* EEXIST is only fine when it's a folder: a stray file named
         * "books" (copied over USB) silently breaks every book path
         * under it, so name the blocker in the log. */
        struct stat st;
        if (stat(dirs[i], &st) != 0 || !S_ISDIR(st.st_mode))
            ESP_LOGW(TAG, "%s is not a folder - rename it on a computer",
                     dirs[i]);
    }
}

static esp_err_t sd_mount_locked(void)
{
    if (s_sd_card) return ESP_OK;
    if (s_usbmsc_mode) return ESP_ERR_INVALID_STATE;

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = PICCO_GPIO_SD_CLK;
    slot.cmd = PICCO_GPIO_SD_CMD;
    slot.d0 = PICCO_GPIO_SD_D0;
    slot.d1 = PICCO_GPIO_SD_D1;
    slot.d2 = PICCO_GPIO_SD_D2;
    slot.d3 = PICCO_GPIO_SD_D3;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    const esp_vfs_fat_sdmmc_mount_config_t cfg = {
        .format_if_mount_failed = false,
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };
    esp_err_t err = esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &cfg, &s_sd_card);
    if (err == ESP_OK) {
        s_sd_mount_failed = false;
        ESP_LOGI(TAG, "microSD mounted at /sdcard (%.1f GB)",
                 (double)s_sd_card->csd.capacity * s_sd_card->csd.sector_size / (1024.0 * 1024.0 * 1024.0));
        ensure_sd_dirs();
    } else {
        s_sd_card = NULL;
        /* Remember the card is there but unreadable: the UI can say
         * "needs FAT32" instead of "insert a card" (the 250 GB
         * exFAT card read exactly like an empty slot). */
        s_sd_mount_failed = true;
        ESP_LOGW(TAG, "microSD mount failed: %s (card needs FAT32)",
                 esp_err_to_name(err));
    }
    return err;
}

/* Caller holds s_sd_lock. */
static void sd_unmount_locked(void)
{
    if (s_sd_card) {
        esp_vfs_fat_sdcard_unmount("/sdcard", s_sd_card);
        s_sd_card = NULL;
    }
}

bool picco_sd_mounted(void)
{
    return s_sd_card != NULL;
}

picco_sd_state_t picco_sd_state_now(void)
{
    bool inserted = gpio_get_level(PICCO_GPIO_SD_CD) == 0;
    return picco_sd_state(inserted, s_sd_card != NULL, s_usbmsc_mode,
                          s_sd_mount_failed);
}

esp_err_t picco_sd_remount(void)
{
    if (!s_sd_lock) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    esp_err_t err = sd_mount_locked();
    xSemaphoreGive(s_sd_lock);
    return err;
}

esp_err_t picco_sd_unmount(void)
{
    if (!s_sd_lock) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    sd_unmount_locked();
    xSemaphoreGive(s_sd_lock);
    return ESP_OK;
}

bool picco_usbmsc_active(void) { return s_usbmsc_mode; }

esp_err_t picco_usbmsc_set(bool enable)
{
    if (!s_sd_lock) return ESP_ERR_INVALID_STATE;
    /* Flag and mount change under one lock hold: the old order
     * (unmount, then set the flag) left a window where the hotplug
     * task remounted /sdcard and USB then handed the same card to
     * the computer — two FAT owners. Disable likewise returns the
     * real remount result instead of always claiming success. */
    xSemaphoreTake(s_sd_lock, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    if (enable != s_usbmsc_mode) {
        if (enable) {
            s_usbmsc_mode = true;
            sd_unmount_locked();
            ESP_LOGI(TAG, "USB-MSC mode armed: /sdcard unmounted for host access");
        } else {
            s_usbmsc_mode = false;
            err = sd_mount_locked();
            ESP_LOGI(TAG, "USB-MSC mode exited: /sdcard %s",
                     err == ESP_OK ? "remounted" : "NOT remounted");
        }
    }
    xSemaphoreGive(s_sd_lock);
    return err;
}

static void sd_hotplug_task(void *arg)
{
    (void)arg;
    int64_t retry_at = 0;
    int mount_fails = 0;
    int absent_samples = 0;
    for (;;) {
        if (s_sd_lock) {
            xSemaphoreTake(s_sd_lock, portMAX_DELAY);
            /* Re-check under the lock: USB mode may have armed while
             * this task waited, and the card is the computer's then. */
            if (!s_usbmsc_mode) {
                bool inserted = (gpio_get_level(PICCO_GPIO_SD_CD) == 0);
                if (!inserted) {
                    /* Debounce removal: one bounced CD sample used
                     * to unmount under open files; require two
                     * consecutive absent samples (1 s apart). */
                    if (++absent_samples >= 2 && s_sd_card) {
                        sd_unmount_locked();
                        ESP_LOGI(TAG, "microSD removed");
                    }
                    if (absent_samples >= 2) {
                        s_sd_mount_failed = false;
                        mount_fails = 0;
                        retry_at = 0;
                    }
                } else {
                    absent_samples = 0;
                    if (!s_sd_card && esp_timer_get_time() >= retry_at) {
                        if (sd_mount_locked() == ESP_OK) {
                            mount_fails = 0;
                        } else {
                            /* Back off: an exFAT card never mounts,
                             * and re-probing it every 5 s forever
                             * burns power and spams the log. */
                            mount_fails++;
                            retry_at = esp_timer_get_time() +
                                (int64_t)picco_sd_retry_delay_s(mount_fails) * 1000000;
                        }
                    }
                }
            }
            xSemaphoreGive(s_sd_lock);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/* ─── Battery ADC + SGM41562 Charger (@ 0x03) ───────────────────────────── */

/* SGM41562 charge enable. THE bug (Harry 2026-12-18: dead battery,
 * 0%, off the moment unplugged): the charger's POR/default mode has
 * CEB=1 -- "by default the battery will not be charged after a
 * reset" (datasheet, Host/Default Mode). Stock firmware clears it;
 * this firmware never wrote the charger at all, so it never charged.
 * Also: watchdog defaults to 160 s; on expiry registers reset to
 * defaults (CEB=1 again) AND SYS power recycles. Disable it.
 * Caller holds s_i2c_lock. Idempotent; safe to re-assert. */
static void charger_ensure_locked(void)
{
    /* AW32001 units: status-only, never written (picco_power.h). */
    if (!s_dev_charger || !picco_charger_writable(s_charger_kind)) return;
    uint8_t id = 0, r01 = 0, r05 = 0, r06 = 0;
    esp_err_t err = i2c_reg_read(s_dev_charger, 0x0B, &id, 1);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "charger: SGM41562 no answer at 0x03 (%s) - NOT charging",
                 esp_err_to_name(err));
        return;
    }
    i2c_reg_read(s_dev_charger, 0x01, &r01, 1);
    i2c_reg_read(s_dev_charger, 0x05, &r05, 1);
    i2c_reg_read(s_dev_charger, 0x06, &r06, 1);
    /* REG01: clear EN_HIZ (D4, input path) + CEB (D3, charge enable).
     * REG05: WATCHDOG[1:0]=00 (D6:5) so expiry can't re-disable
     * charging / recycle power; keep EN_TERM + safety timer.
     * REG06: clear FET_DIS (D5, shipping/battery disconnect). */
    esp_err_t werr = ESP_OK;
    esp_err_t e;
    e = i2c_reg_update(s_dev_charger, 0x01, 0x18, 0x00); if (e != ESP_OK) werr = e;
    e = i2c_reg_update(s_dev_charger, 0x05, 0x60, 0x00); if (e != ESP_OK) werr = e;
    e = i2c_reg_update(s_dev_charger, 0x06, 0x20, 0x00); if (e != ESP_OK) werr = e;
    /* REG02: ICC default is only 128 mA (dead battery = all day);
     * 256 mA (n=31, 8+8n) with WD_RST set. Input limit stays at
     * the 500 mA default and PPM sheds charge current before the
     * system load, thermal regulation still guards the die. */
    e = i2c_reg_write(s_dev_charger, 0x02, 0x40 | 31); if (e != ESP_OK) werr = e;
    uint8_t v01 = 0, v05 = 0, v06 = 0;
    bool verify_ok = i2c_reg_read(s_dev_charger, 0x01, &v01, 1) == ESP_OK;
    i2c_reg_read(s_dev_charger, 0x05, &v05, 1);
    i2c_reg_read(s_dev_charger, 0x06, &v06, 1);
    if (werr != ESP_OK)
        ESP_LOGW(TAG, "charger: setup write failed (%s); drift check will retry",
                 esp_err_to_name(werr));
    ESP_LOGI(TAG, "charger: id=0x%02x REG01 %02x->%02x (CEB=%d) "
                  "REG05 %02x->%02x REG06 %02x->%02x - charge %s",
             id, r01, v01, (v01 >> 3) & 1, r05, v05, r06, v06,
             !verify_ok ? "UNVERIFIED (read-back failed)" :
             ((v01 >> 3) & 1) ? "STILL DISABLED" : "enabled");
}


/* Find the charger variant actually fitted. Caller holds s_i2c_lock.
 * SGM41562 @0x03 (REG08 readable) or AW32001 @0x49 (REG0A id 0x49);
 * 0x6B BQ parts are not Picco chargers and their status register
 * differs, so they are not candidates. Returns true when found. */
static bool find_charger_locked(void)
{
    if (s_dev_charger) return true;
    static const uint8_t cand[] = {0x03, 0x49};
    for (size_t i = 0; i < sizeof(cand); i++) {
        i2c_master_dev_handle_t dev = NULL;
        if (i2c_add_if_present(cand[i], &dev) != ESP_OK) continue;
        uint8_t reg08 = 0, id = 0;
        bool reg08_ok = i2c_reg_read(dev, 0x08, &reg08, 1) == ESP_OK;
        bool id_ok = cand[i] == 0x49 &&
                     i2c_reg_read(dev, 0x0A, &id, 1) == ESP_OK;
        picco_charger_kind_t kind =
            picco_charger_classify(cand[i], reg08_ok, id_ok, id);
        if (kind == PICCO_CHARGER_NONE) {
            ESP_LOGW(TAG, "charger: 0x%02x ACKs but is not a Picco charger, skipping",
                     cand[i]);
            i2c_master_bus_rm_device(dev);
            continue;
        }
        s_dev_charger = dev;
        s_charger_kind = kind;
        s_charger_addr = cand[i];
        ESP_LOGI(TAG, "charger: %s at 0x%02x%s",
                 kind == PICCO_CHARGER_AW32001 ? "AW32001" : "SGM41562",
                 cand[i],
                 kind == PICCO_CHARGER_AW32001 ? " (status only, never written)" : "");
        charger_ensure_locked();
        return true;
    }
    return false;
}

/* Last good REG08, shared by the read-error and I2C-busy paths
 * (both reuse it for 60 s, see picco_charger_status_fallback). */
static uint8_t s_last_status;
static bool s_have_status;
static int64_t s_last_status_us;
static bool s_status_fallback_logged;

static esp_err_t read_power(muse_power_t *out)
{
    out->usb = false;
    out->charging = false;
    out->charge_done = false;
    out->battery_pct = -1;
    out->battery_mv = 0;

    int raw = -1, adc_mv = 0, batt_mv = 0;
    if (s_adc) {
        /* Median of a few samples: one Wi-Fi/frontlight sag spike
         * must not swing the gauge (or the guardian/OTA gates). */
        int raws[5], n = 0;
        for (int i = 0; i < 5; i++) {
            int r = 0;
            if (adc_oneshot_read(s_adc, ADC_CHANNEL_0, &r) == ESP_OK)
                raws[n++] = r;
        }
        if (n) {
            raw = picco_adc_median(raws, n);
            int mv = 0;
            if (s_adc_cali && adc_cali_raw_to_voltage(s_adc_cali, raw, &mv) == ESP_OK) {
                adc_mv = mv;
            } else {
                adc_mv = raw * 3300 / 4095;
            }
            batt_mv = adc_mv * 2;   /* 2.0x divider on GPIO1 */
        }
    }

    uint8_t status = 0, fault = 0;
    esp_err_t chg_err = ESP_ERR_NOT_FOUND;
    if (s_i2c_lock) {
        /* Bounded: a wedged I2C holder must not pin the input task
         * (buttons, sleep, low-battery shutdown all ride it). */
        if (xSemaphoreTake(s_i2c_lock, pdMS_TO_TICKS(250)) != pdTRUE) {
            /* Still report the ADC voltage just sampled: discarding
             * it stalled the low-battery shutdown and the 50% sleep
             * gate under lock contention, the paths the bound exists
             * to protect. Charger fields unknown (false); pct on the
             * discharge curve errs low while charging, the safe side. */
            ESP_LOGW(TAG, "power: I2C busy, charger unknown, ADC only");
            /* Same 60 s last-good reuse as the read-error path:
             * fabricating unplugged here let a wedged lock holder
             * shut the device down on the charger at low mV. */
            picco_charger_status_t cs = picco_charger_status_fallback(
                s_have_status, s_last_status, s_last_status_us,
                esp_timer_get_time());
            out->usb = cs.usb;
            out->charging = cs.charging;
            out->charge_done = cs.charge_done;
            if (batt_mv >= 3000 && batt_mv <= 4500) {
                out->battery_mv = (uint16_t)batt_mv;
                out->battery_pct = picco_battery_pct(batt_mv, cs.charging);
            }
            return ESP_OK;
        }
        if (!s_dev_charger) {
            /* Missed at boot (rail still rising)? Retry discovery
             * throttled, like the frontlight: absent forever meant
             * usb/charging never reported and charge never enabled. */
            static int64_t s_chg_retry_us;
            int64_t now_us = esp_timer_get_time();
            if (now_us >= s_chg_retry_us) {
                s_chg_retry_us = now_us + 30000000LL;
                find_charger_locked();
            }
        }
        if (s_dev_charger) {
            chg_err = i2c_reg_read(s_dev_charger, 0x08, &status, 1);
            if (chg_err == ESP_OK && s_charger_kind == PICCO_CHARGER_SGM41562) {
                i2c_reg_read(s_dev_charger, 0x09, &fault, 1);
                /* Watchdog/POR can restore defaults behind our back:
                 * CEB/HIZ (REG01), the watchdog itself (REG05 D6:5, whose
                 * expiry would re-disable charging later) or FET_DIS
                 * (REG06). Any drift re-asserts the whole setup.
                 * AW32001: no fault/drift reads, never written. */
                uint8_t r01 = 0, r02 = 0, r05 = 0, r06 = 0;
                /* REG02 ICC too: its write used to be unchecked and
                 * outside the drift set, so one transient I2C failure
                 * left charge current at the 128 mA POR default until
                 * reboot. Low 6 bits only (WD_RST self-clears). */
                bool drift =
                    (i2c_reg_read(s_dev_charger, 0x01, &r01, 1) == ESP_OK && (r01 & 0x18)) ||
                    (i2c_reg_read(s_dev_charger, 0x02, &r02, 1) == ESP_OK && (r02 & 0x3F) != 31) ||
                    (i2c_reg_read(s_dev_charger, 0x05, &r05, 1) == ESP_OK && (r05 & 0x60)) ||
                    (i2c_reg_read(s_dev_charger, 0x06, &r06, 1) == ESP_OK && (r06 & 0x20));
                if (drift) charger_ensure_locked();
            }
        }
        xSemaphoreGive(s_i2c_lock);
        /* A REG08 read error used to fabricate unplugged/not-charging
         * and compute pct on the discharge curve (72% shown vs 50%
         * charging at 3984 mV), overwriting good state and flapping
         * sleep/OTA inputs. Reuse the last good status briefly
         * (picco_charger_status_reusable); past that, or with none
         * yet, report unplugged with the ADC voltage below instead
         * of failing: a stale/unknown USB flag disables the
         * low-battery shutdown and bypasses 50% preservation, and
         * returning an error discards batt_mv so neither can fire
         * at all when charger I2C is dead from boot. Unplugged on
         * the discharge curve is the safe side. */
        if (chg_err == ESP_OK) {
            s_last_status = status;
            s_have_status = true;
            s_last_status_us = esp_timer_get_time();
            s_status_fallback_logged = false;
        } else if (s_dev_charger &&
                   picco_charger_status_reusable(s_have_status,
                                                 s_last_status_us,
                                                 esp_timer_get_time())) {
            status = s_last_status;
            chg_err = ESP_OK;
        } else if (s_dev_charger) {
            if (!s_status_fallback_logged) {
                s_status_fallback_logged = true;
                ESP_LOGW(TAG, "power: charger status read failed (%s), "
                              "reporting unplugged + ADC",
                         esp_err_to_name(chg_err));
            }
            status = 0;   /* no PG: usb/charging/done all false */
            chg_err = ESP_OK;
        }
        if (chg_err == ESP_OK) {
            picco_charger_status_t cs = picco_charger_decode(status);
            out->usb = cs.usb;
            out->charging = cs.charging;
            out->charge_done = cs.charge_done;
        }
    }

    /* Fail-safe gauge (Harry 2026-12-18: 0% / 2222 mV while running
     * for hours, wall charger + other cable, earlier 4348 mV): a 1S
     * LiPo cannot run this device at 2.2 V, so <3.0 V (or >4.5 V)
     * is a sense-path fault, not a flat battery. Report UNKNOWN
     * (pct -1, mv 0): the UI shows "?", and guardian/OTA/low-battery
     * policy all treat unknown as "never block". Log raw ADC +
     * charger state (throttled) so the next log names the fault:
     * raw ~half of expected = divider/sense, charger err/absent =
     * I2C, PG bit clear while plugged = VBUS not reaching charger. */
    static int64_t s_batt_log_us;
    static int s_batt_log_key = -1;
    bool plausible = batt_mv >= 3000 && batt_mv <= 4500;
    if (plausible) {
        out->battery_mv = (uint16_t)batt_mv;
        /* Stock LiHV tables (picco_power.h): the linear map read
         * 100% at 4180 mV and delayed the 50% preservation line. */
        out->battery_pct = picco_battery_pct(batt_mv, out->charging);
    }
    int key = (plausible ? 0 : 100000) + (int)s_charger_kind * 1000000 +
              (out->usb ? 10000 : 0) +
              (out->charging ? 1000 : 0) + (chg_err == ESP_OK ? 100 : 0) +
              fault;
    int64_t now = esp_timer_get_time();
    if (key != s_batt_log_key || (!plausible && now - s_batt_log_us > 60000000LL)) {
        s_batt_log_key = key;
        s_batt_log_us = now;
        ESP_LOGW(TAG, "power: adc_raw=%d adc_mv=%d batt_mv=%d %s "
                      "charger=%s reg08=0x%02x fault09=0x%02x usb=%d "
                      "charging=%d done=%d",
                 raw, adc_mv, batt_mv,
                 plausible ? "ok" : "IMPLAUSIBLE->unknown",
                 s_dev_charger ? esp_err_to_name(chg_err) : "absent",
                 status, fault, out->usb, out->charging, out->charge_done);
    }
    return ESP_OK;
}

/* ─── Buttons, Slide Switch, and Deep Sleep ─────────────────────────────── */

bool picco_slide_switch_on(void)
{
    return gpio_get_level(PICCO_GPIO_SLIDE_SW) == 0;
}

static unsigned poll_buttons(void)
{
    unsigned pwr = muse_gpio_button_poll(&s_btn_power);
    unsigned up = muse_gpio_button_poll(&s_btn_up);
    unsigned dn = muse_gpio_button_poll(&s_btn_down);
    unsigned aux = muse_gpio_button_poll(&s_btn_aux);

    if (pwr || up || dn || aux) {
        ESP_LOGD(TAG, "buttons: pwr=0x%x up=0x%x down=0x%x aux=0x%x", pwr, up, dn, aux);
    }
    /* The press that powered the device on (a finger still on the button, or the
     * emulator holding Power at boot) must not sleep the screen when it's let go.
     * Only the press down at the first poll is swallowed (picco_power.h);
     * later presses -- double-Power for Home included -- always pass. */
    static EXT_RAM_BSS_ATTR picco_boot_swallow_t s_boot_swallow;
    switch (picco_boot_swallow_step(
                &s_boot_swallow,
                gpio_get_level(PICCO_GPIO_BTN_POWER) == 0,
                (pwr & MUSE_BTN_TALK_PRESS) != 0,
                (pwr & MUSE_BTN_TALK_RELEASE) != 0,
                s_btn_power.pressed, esp_timer_get_time())) {
    case PICCO_BOOT_SWALLOW: pwr = 0; break;
    case PICCO_BOOT_HANDOVER: pwr = MUSE_BTN_TALK_PRESS; break;
    case PICCO_BOOT_PASS: break;
    }
    unsigned mask = 0;
    if (pwr & MUSE_BTN_TALK_PRESS) mask |= MUSE_BTN_POWER_PRESS;
    if (pwr & MUSE_BTN_TALK_RELEASE) mask |= MUSE_BTN_POWER_RELEASE;
    /* Hold Power (Harry: edit lock screen from lock): emit LONG
     * once at 900 ms held. muse_input decides editor vs power-off. */
    {
        static int64_t s_pwr_down_us;
        static bool s_pwr_long_sent;
        int64_t now = esp_timer_get_time();
        if (pwr & MUSE_BTN_TALK_PRESS) {
            s_pwr_down_us = now;
            s_pwr_long_sent = false;
        }
        if ((pwr & MUSE_BTN_TALK_RELEASE) || !s_pwr_down_us) {
            if (pwr & MUSE_BTN_TALK_RELEASE) s_pwr_down_us = 0;
        } else if (!s_pwr_long_sent && now - s_pwr_down_us >= 900000) {
            s_pwr_long_sent = true;
            mask |= MUSE_BTN_POWER_LONG;
        }
    }
    /* Up/Down act on release: a short press turns a page (UP/DOWN), a hold of
     * 0.6 s or more jumps a chapter (LEFT/RIGHT, the Hub's chapter keys). */
    static int64_t s_up_at, s_dn_at;
    const int64_t now_us = esp_timer_get_time();
    const int64_t long_us = 600000;
    if (up & MUSE_BTN_TALK_PRESS) s_up_at = now_us;
    if (dn & MUSE_BTN_TALK_PRESS) s_dn_at = now_us;
    if (up & MUSE_BTN_TALK_RELEASE) {
        mask |= (s_up_at && now_us - s_up_at >= long_us) ? MUSE_BTN_LEFT : MUSE_BTN_UP;
        s_up_at = 0;
    }
    if (dn & MUSE_BTN_TALK_RELEASE) {
        mask |= (s_dn_at && now_us - s_dn_at >= long_us) ? MUSE_BTN_RIGHT : MUSE_BTN_DOWN;
        s_dn_at = 0;
    }
    if (aux & MUSE_BTN_TALK_PRESS) mask |= MUSE_BTN_AUX_PRESS;
    if (aux & MUSE_BTN_TALK_RELEASE) mask |= MUSE_BTN_AUX_RELEASE;
    /* Both side buttons released in one poll: upstream dispatch is
     * else-if, so the second key would vanish. Hand them out one per
     * poll instead (next poll is ~10 ms later). */
    static unsigned s_deferred_keys;
    static int64_t s_deferred_at_us;
    const unsigned nav = MUSE_BTN_UP | MUSE_BTN_DOWN | MUSE_BTN_LEFT | MUSE_BTN_RIGHT;
    if (s_deferred_keys && now_us - s_deferred_at_us > 1000000)
        s_deferred_keys = 0;   /* slept in between: never fire stale */
    unsigned keys = (mask & nav) | s_deferred_keys;
    s_deferred_keys = 0;
    if (keys) {
        unsigned first = keys & (0u - keys);   /* lowest bit: UP, DOWN, LEFT, RIGHT */
        s_deferred_keys = keys & ~first;
        if (s_deferred_keys) s_deferred_at_us = now_us;
        mask = (mask & ~nav) | first;
    }
    return mask;
}

static void wait_buttons(int timeout_ms)
{
    muse_gpio_button_t *const lines[] = {&s_btn_power, &s_btn_up, &s_btn_down, &s_btn_aux};
    muse_gpio_buttons_wait(lines, 4, timeout_ms);
}

static uint64_t s_sleep_timer_us;
void picco_sleep_set_timer(uint64_t us) { s_sleep_timer_us = us; }

/* Exactly one task enters deep sleep. The Hub sleep screen and the
 * board power-off fallback used to be able to arrive together
 * (fallback grace expiring while a refresh held the UI task), both
 * unmounting the SD and reconfiguring wake pins concurrently. The
 * loser waits: the winner never returns. */
static portMUX_TYPE s_deep_sleep_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_deep_sleep_claimed;

/* Weak: the Hub blesses a trial build before sleep (safe mode
 * exempt). Called here so the board power-off fallback deep sleep
 * is blessed too, not only the UI sleep sites. */
void picco_bless_before_deep_sleep(void) __attribute__((weak));

void picco_enter_deep_sleep(void)
{
    portENTER_CRITICAL(&s_deep_sleep_mux);
    bool claimed = s_deep_sleep_claimed;
    s_deep_sleep_claimed = true;
    portEXIT_CRITICAL(&s_deep_sleep_mux);
    if (claimed) {
        ESP_LOGW(TAG, "deep sleep already claimed; waiting for it");
        for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
    }
    ESP_LOGI(TAG, "Entering deep sleep (E-Ink retains screen)%s", s_sleep_timer_us ? "" : ", no timer wake");
    if (picco_bless_before_deep_sleep) picco_bless_before_deep_sleep();
    picco_frontlight_flush();   /* debounced save lands before sleep */

    /* 1. Turn off frontlight & put TMA525C touch into sleep.
     * Bounded wait: a wedged I2C holder must not pin the device
     * awake draining; the peripheral rail cut below turns both off
     * anyway. */
    if (s_i2c_lock && xSemaphoreTake(s_i2c_lock, pdMS_TO_TICKS(500)) == pdTRUE) {
        if (fl_apply_locked(0, 0) == ESP_OK) s_fl_applied_bri = 0;
        if (s_dev_touch) {
            const uint8_t sleep_cmd[] = {0x05, 0x00, 0x01, 0x08};
            i2c_master_transmit(s_dev_touch, sleep_cmd, sizeof(sleep_cmd), 50);
            uint8_t buf[16];
            if (tma_wait_int(200)) tma_read_report_locked(buf, sizeof(buf));
        }
        xSemaphoreGive(s_i2c_lock);
    } else if (s_i2c_lock) {
        ESP_LOGW(TAG, "I2C busy at sleep; cutting peripheral rail anyway");
    }

    /* 2. Unmount microSD cleanly before cutting peripheral rail */
    picco_sd_unmount();

    /* 3. Pull touch pins down in RTC domain to prevent leakage */
    const gpio_num_t rtc_pd_pins[] = {PICCO_GPIO_TOUCH_RST, PICCO_GPIO_TOUCH_INT, GPIO_NUM_12};
    for (size_t i = 0; i < sizeof(rtc_pd_pins) / sizeof(rtc_pd_pins[0]); ++i) {
        rtc_gpio_init(rtc_pd_pins[i]);
        rtc_gpio_set_direction(rtc_pd_pins[i], RTC_GPIO_MODE_INPUT_ONLY);
        rtc_gpio_pullup_dis(rtc_pd_pins[i]);
        rtc_gpio_pulldown_en(rtc_pd_pins[i]);
    }

    /* 4. Cut active-low peripheral rail (GPIO0 HIGH) and hold both
     * power pins. GPIO0 is also the ESP32-S3 boot strapping pin:
     * unheld, it can float/pull low in deep sleep, re-powering the
     * peripherals all night and/or sampling as download mode on
     * the wake reset (won't turn on unless plugged in, 96%). */
    gpio_set_level(PICCO_GPIO_PERIPH_EN, 1);
    gpio_hold_en(PICCO_GPIO_PERIPH_EN);
    gpio_set_level(PICCO_GPIO_PWR_LATCH, 1);
    gpio_hold_en(PICCO_GPIO_PWR_LATCH);

    /* 5. Wake on Power button (GPIO2 active-low). ext0 is
     * level-triggered: sleeping while a hold-to-off press is
     * still down wakes/reboots at once and LONG re-fires,
     * looping while held. Wait (bounded) for release first. */
    rtc_gpio_pullup_en(PICCO_GPIO_BTN_POWER);
    rtc_gpio_pulldown_dis(PICCO_GPIO_BTN_POWER);
    {
        int waited_ms = 0;
        while (!picco_power_release_wait_done(
                   gpio_get_level(PICCO_GPIO_BTN_POWER) != 0,
                   waited_ms)) {
            vTaskDelay(pdMS_TO_TICKS(20));
            waited_ms += 20;
        }
        if (waited_ms >= PICCO_POWER_RELEASE_WAIT_MS)
            ESP_LOGW(TAG, "Power still held after %d ms; sleeping anyway",
                     waited_ms);
        else if (waited_ms > 0)
            ESP_LOGI(TAG, "waited %d ms for Power release", waited_ms);
    }
    esp_sleep_enable_ext0_wakeup(PICCO_GPIO_BTN_POWER, 0);

    /* 6. The timer: only the one asked for. Automatic light sleep leaves its own
     * timer armed, and a deep sleep would wake on it at once (a sleep loop).
     * Armed first so the disable never logs "Incorrect wakeup source". */
    esp_sleep_enable_timer_wakeup(UINT64_C(24) * 3600 * 1000000);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
    if (s_sleep_timer_us) esp_sleep_enable_timer_wakeup(s_sleep_timer_us);

    vTaskDelay(pdMS_TO_TICKS(50));
    esp_deep_sleep_start();
}

/* The Hub (picco_ui.cpp) draws the sleep screen, then deep-sleeps by itself. */
void picco_ui_request_sleep(void) __attribute__((weak));
/* True while a sync or OTA install must finish before deep sleep. */
bool picco_ui_sleep_blocked(void) __attribute__((weak));
/* True while a Hub sleep transition is in flight. */
bool picco_ui_sleep_pending(void) __attribute__((weak));

static esp_err_t power_off(void)
{
    /* USB drive mode: the card belongs to the host. The wait cap
     * below used to force-sleep after 65 min anyway, cutting the
     * peripheral rail and vanishing the card mid-write -- the exact
     * corruption the sleep-blocked guard exists to prevent. Refuse;
     * eject first (begin_sleep already toasts that). */
    if (picco_usbmsc_active()) {
        ESP_LOGW(TAG, "power-off refused: USB drive mode active, eject first");
        return ESP_ERR_INVALID_STATE;
    }
    if (picco_ui_request_sleep) {
        picco_ui_request_sleep();
        /* Normally the Hub deep-sleeps itself within ~2 s and this never
         * returns. But the sleep screen deliberately waits out a running
         * sync/OTA install (up to the 1 h quiet-sync cap), so the fallback
         * must not force-sleep at 5 s and kill it mid-write/mid-flash --
         * that also skipped arm_sleep_timer(), losing the hourly wake.
         * Wait while blocked, with a cap so a wedged flag can't drain the
         * battery forever. */
        /* Recheck every poll, including the force moment: a writer
         * or USB drive starting after an earlier unblocked check
         * must not be force-slept over, and a pending sleep screen
         * gets time to arm its timer and go down itself. */
        int64_t unblocked_since_ms = -1;
        for (int64_t waited_ms = 0;; waited_ms += 250) {
            vTaskDelay(pdMS_TO_TICKS(250));
            bool blocked = picco_ui_sleep_blocked && picco_ui_sleep_blocked();
            bool usb = picco_usbmsc_active();
            bool pending = picco_ui_sleep_pending && picco_ui_sleep_pending();
            if (blocked || usb) unblocked_since_ms = -1;
            else if (unblocked_since_ms < 0) unblocked_since_ms = waited_ms;
            int64_t unblocked_ms = unblocked_since_ms < 0
                                       ? 0
                                       : waited_ms - unblocked_since_ms;
            picco_power_off_action_t action = picco_power_off_fallback(
                waited_ms, unblocked_ms, blocked, pending, usb);
            if (action == PICCO_POWER_OFF_REFUSE) {
                ESP_LOGW(TAG, "USB drive became active; not force-sleeping");
                return ESP_ERR_INVALID_STATE;
            }
            if (action == PICCO_POWER_OFF_FORCE) {
                if (blocked)
                    ESP_LOGW(TAG, "sync/update still running after 65 min; sleeping anyway");
                break;
            }
        }
        ESP_LOGW(TAG, "sleep screen didn't finish; sleeping anyway");
    }
    picco_enter_deep_sleep();
    return ESP_OK;
}

static bool safe_key(void)
{
    return muse_gpio_safe_key(PICCO_GPIO_BTN_POWER, true);
}

/* ─── Board Init ────────────────────────────────────────────────────────── */

static esp_err_t init(void)
{
    /* 1. Power latch (GPIO4 HIGH, held) & peripheral rail (GPIO0 LOW).
     * Order matters on battery: the latch was held HIGH through
     * deep sleep, and releasing the hold before the output register
     * says HIGH can drop the latch and cut power mid-boot - USB
     * masks it (SYS from VBUS), battery doesn't (96% but won't
     * turn on unplugged). Preset levels while still held, configure
     * as outputs, then release the holds. */
    gpio_set_level(PICCO_GPIO_PWR_LATCH, 1);
    gpio_set_level(PICCO_GPIO_PERIPH_EN, 0);
    const gpio_config_t pwr_out = {
        .pin_bit_mask = BIT64(PICCO_GPIO_PWR_LATCH) | BIT64(PICCO_GPIO_PERIPH_EN),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&pwr_out), TAG, "power GPIOs");
    gpio_hold_dis(PICCO_GPIO_PWR_LATCH);
    gpio_hold_dis(PICCO_GPIO_PERIPH_EN);
    gpio_set_level(PICCO_GPIO_PWR_LATCH, 1);
    gpio_set_level(PICCO_GPIO_PERIPH_EN, 0);  /* active-low: enable peripheral rail */
    vTaskDelay(pdMS_TO_TICKS(15));

    /* 2. Buttons, slide switch, and SD card-detect */
    const gpio_config_t sw_in = {
        .pin_bit_mask = BIT64(PICCO_GPIO_SLIDE_SW) | BIT64(PICCO_GPIO_SD_CD),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&sw_in), TAG, "switch/CD GPIOs");
    ESP_RETURN_ON_ERROR(muse_gpio_button_init(&s_btn_power, PICCO_GPIO_BTN_POWER), TAG, "power btn");
    ESP_RETURN_ON_ERROR(muse_gpio_button_init(&s_btn_up, PICCO_GPIO_BTN_UP), TAG, "up btn");
    ESP_RETURN_ON_ERROR(muse_gpio_button_init(&s_btn_down, PICCO_GPIO_BTN_DOWN), TAG, "down btn");
    ESP_RETURN_ON_ERROR(muse_gpio_button_init(&s_btn_aux, PICCO_GPIO_BTN_AUX), TAG, "aux btn");

    /* 3. Battery ADC (GPIO1 / ADC1_CH0) */
    adc_oneshot_unit_init_cfg_t adc_cfg = {.unit_id = ADC_UNIT_1};
    if (adc_oneshot_new_unit(&adc_cfg, &s_adc) == ESP_OK) {
        adc_oneshot_chan_cfg_t chan_cfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
        adc_oneshot_config_channel(s_adc, ADC_CHANNEL_0, &chan_cfg);
        adc_cali_curve_fitting_config_t cali_cfg = {
            .unit_id = ADC_UNIT_1,
            .chan = ADC_CHANNEL_0,
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_DEFAULT,
        };
        adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_adc_cali);
    }

    /* 4. Shared I2C0 bus (SDA7 / SCL8 @ 400 kHz): Touch, Frontlight, Charger, RTC */
    s_i2c_lock = xSemaphoreCreateMutex();
    s_fl_save_lock = xSemaphoreCreateMutex();
    const i2c_master_bus_config_t i2c_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PICCO_GPIO_I2C_SDA,
        .scl_io_num = PICCO_GPIO_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&i2c_cfg, &s_i2c_bus), TAG, "shared I2C0");

    xSemaphoreTake(s_i2c_lock, portMAX_DELAY);
    /* The rail came up only ~15 ms ago: give the LED driver time to answer. */
    esp_err_t fl_probe = ESP_ERR_NOT_FOUND;
    for (int i = 0; i < 20 && fl_probe != ESP_OK; ++i) {
        fl_probe = i2c_add_if_present(PICCO_I2C_ADDR_FL, &s_dev_fl);
        if (fl_probe != ESP_OK) vTaskDelay(pdMS_TO_TICKS(25));
    }
    if (fl_probe != ESP_OK) {
        ESP_LOGW(TAG, "frontlight not answering at 0x%02x", PICCO_I2C_ADDR_FL);
    } else {
        nvs_handle_t h;
        if (nvs_open("picco", NVS_READONLY, &h) == ESP_OK) {
            esp_err_t e1 = nvs_get_u8(h, "fl_warm", &s_fl_warm);
            esp_err_t e2 = nvs_get_u8(h, "fl_bri", &s_fl_brightness);
            /* Corrupt NVS must not hand the UI a 255% level (slider
             * maths and the retained-level check assume 0-100). */
            if (s_fl_warm > 100) s_fl_warm = 100;
            if (s_fl_brightness > 100) s_fl_brightness = 100;
            ESP_LOGI(TAG, "frontlight restore: bri %u%% (%s) warm %u%% (%s)",
                     s_fl_brightness, e2 == ESP_OK ? "saved" : "default, none saved",
                     s_fl_warm, e1 == ESP_OK ? "saved" : "default");
            nvs_close(h);
        }
        /* Quiet timer wakes (hourly sync/OTA) stay dark: apply 0 but keep
         * the restored level in s_fl_brightness so picco_frontlight_get
         * still reports Harry's level for the next interactive start. */
        /* Sole-cause timer only, matching the hub: Power+timer
         * together is Harry waking it, so the light comes up. */
        bool quiet_wake = picco_sleep_quiet_timer_wake(
            esp_sleep_get_wakeup_causes(), 1u << ESP_SLEEP_WAKEUP_TIMER);
        /* Ramp like every other apply: full brightness in one step
         * at boot (Wi-Fi + SD inrush still to come) is a brownout
         * risk on battery. Caller holds the I2C lock here. */
        esp_err_t fl_err = ESP_OK;
        int fl_target = quiet_wake ? 0 : s_fl_brightness;
        for (int step = 25; step < fl_target && fl_err == ESP_OK; step += 25) {
            fl_err = fl_apply_locked((uint8_t)step, s_fl_warm);
            if (fl_err == ESP_OK) vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (fl_err == ESP_OK) fl_err = fl_apply_locked((uint8_t)fl_target, s_fl_warm);
        /* Record what the panel actually shows: leaving applied=0
         * made the first post-boot adjustment ramp from 0 (booted
         * 100%, set 75% dipped through 25/50). */
        if (fl_err == ESP_OK) s_fl_applied_bri = (uint8_t)fl_target;
        ESP_LOGI(TAG, "frontlight at 0x%02x: brightness %u%% warm %u%%%s -> %s", PICCO_I2C_ADDR_FL,
                 s_fl_brightness, s_fl_warm, quiet_wake ? " (dark: timer wake)" : "",
                 esp_err_to_name(fl_err));
    }
    /* Charger first (SGM41562 @0x03 / AW32001 @0x49, find_charger_locked
     * also enables SGM charging: CEB=1 by default). The full I2C scan
     * is diagnostics for a missing charger only: probing 112 addresses
     * on every boot - every quiet timer wake included - is wake time
     * and battery spent for a log line. read_power retries discovery
     * if this missed. */
    if (!find_charger_locked()) {
        char found[128] = "";
        size_t fl = 0;
        for (uint8_t a = 0x08; a < 0x78; a++) {
            if (i2c_master_probe(s_i2c_bus, a, 20) == ESP_OK && fl < sizeof(found) - 6)
                fl += (size_t)snprintf(found + fl, sizeof(found) - fl, " 0x%02x", a);
        }
        ESP_LOGE(TAG, "charger: none answering (tried 0x03/0x49) - NOT charging; i2c scan ACK:%s",
                 found[0] ? found : " (none)");
    }
    i2c_add_if_present(PICCO_I2C_ADDR_RTC, &s_dev_rtc);
    if (touch_init_locked() != ESP_OK) {
        ESP_LOGW(TAG, "TMA525C touch unavailable; physical buttons remain active");
    }
    xSemaphoreGive(s_i2c_lock);
    {
        /* Distinguish dead battery from latch/gauge/wake faults in
         * every log: reset reason, wake causes, battery at boot. */
        muse_power_t pw;
        read_power(&pw);
        ESP_LOGI(TAG, "boot: reset=%d wake_causes=0x%x battery %d%% %dmV usb=%d charging=%d done=%d charger=%s@0x%02x",
                 (int)esp_reset_reason(),
                 (unsigned)esp_sleep_get_wakeup_causes(),
                 pw.battery_pct, pw.battery_mv, pw.usb, pw.charging, pw.charge_done,
                 s_charger_kind == PICCO_CHARGER_AW32001 ? "AW32001" :
                 s_charger_kind == PICCO_CHARGER_SGM41562 ? "SGM41562" : "none",
                 s_charger_addr);
    }

    /* Timezone: BC Pacific Time (PCT), UTC-7 all year — BC made its
     * last clock change 2026-03-08 and does not fall back (verified
     * against BC gov releases 2026-12-18). Fixed offset, no DST rule;
     * NTP/RTC stay UTC. A picco_config ntp_tz can still override. */
    setenv("TZ", "PCT7", 1);
    tzset();
    /* Restore system wall clock from PCF8563 RTC at boot. The RTC
     * holds UTC (NTP writes gmtime), so timegm, not mktime — mktime
     * shifted the clock by the UTC offset every boot. */
    struct tm rtc_tm = {0};
    esp_err_t rtc_err = picco_rtc_read(&rtc_tm);
    if (rtc_err == ESP_OK && rtc_tm.tm_year >= 125) {
        struct timeval tv = {.tv_sec = timegm(&rtc_tm), .tv_usec = 0};
        settimeofday(&tv, NULL);
        ESP_LOGI(TAG, "clock restored from RTC %04d-%02d-%02d %02d:%02d UTC, TZ PCT UTC-7 fixed",
                 rtc_tm.tm_year + 1900, rtc_tm.tm_mon + 1, rtc_tm.tm_mday,
                 rtc_tm.tm_hour, rtc_tm.tm_min);
    } else {
        /* Name the reason a boot starts on the 1970 clock: no chip,
         * VL/corrupt registers, or a pre-2025 RTC never NTP-synced. */
        ESP_LOGW(TAG, "clock not restored from RTC (%s%s); waiting for NTP",
                 esp_err_to_name(rtc_err),
                 rtc_err == ESP_OK ? ", year < 2025" : "");
    }

    /* 5. Mount 4-bit SDMMC microSD & start hotplug monitor */
    s_sd_lock = xSemaphoreCreateMutex();
    if (gpio_get_level(PICCO_GPIO_SD_CD) == 0) {
        picco_sd_remount();
    }
    xTaskCreate(sd_hotplug_task, "picco_sd", 4096, NULL, 2, NULL);

    return ESP_OK;
}

static const muse_board_t s_board = {
    .name = "BOOX Picco",
    .width = SCREEN_W,
    .height = SCREEN_H,
    .epaper = true,
    .touch = true,
    .touch_talk = false,
    .diagonal_in = 3.97f,
    .talk_button = "Power button",
    .power_button = "Power",
    .frame_ms = 250,
    .init = init,
    .display_pause = muse_eink_display_pause,
    .touch_read = touch_read,
    .poll_buttons = poll_buttons,
    .wait_buttons = wait_buttons,
    .read_power = read_power,
    .charged = MUSE_CHARGED_DONE,
    /* Clean power-off before brownout (5 readings <=3400 mV, ~2% on
     * the stock curve; implausible <3000 mV reads report mv 0 and
     * never trigger it). Was unset: no automatic shutdown at all. */
    .battery_shutdown_mv = 3400,
    .power_off = power_off,
    .safe_key = safe_key,
};

const muse_board_t *muse_board_get(void)
{
    return &s_board;
}
