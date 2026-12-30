/*
 * USB drive mode (TinyUSB MSC). Ownership model: esp_tinyusb owns the
 * card only while drive mode is on; the normal /sdcard mount path is
 * untouched otherwise. Enable unmounts /sdcard (board stub sets the
 * usbmsc flag so hotplug/mount stay out), re-initializes the SDMMC
 * host+card (esp_vfs_fat_sdcard_unmount freed the old handle), hands
 * the card to TinyUSB and installs the USB driver. Disable/eject
 * reverses it and remounts. The card is never formatted.
 *
 * While on, the USB port is a drive: no serial log, no flashing.
 * Toggle off (or eject on the computer) to get the COM port back.
 */
#include "picco_usbdrive.h"
#include "picco_usbdrive_logic.h"
#include "picco_ai.h"
#include "picco_heavy.h"
#include "picco_hw.h"
#include "picco_sync.h"
#include "picco_upload.h"
#include "picco_update.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "driver/sdmmc_host.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"

static const char *TAG = "picco.usbdrive";

/* SDMMC pins, same as board_boox_picco.c. */
#define SD_CLK GPIO_NUM_41
#define SD_CMD GPIO_NUM_42
#define SD_D0  GPIO_NUM_40
#define SD_D1  GPIO_NUM_39
#define SD_D2  GPIO_NUM_44
#define SD_D3  GPIO_NUM_43

static tinyusb_msc_storage_handle_t s_storage;
static sdmmc_card_t *s_card;
static sdmmc_host_t s_host;
static bool s_host_init;
static volatile bool s_on;
static bool s_driver_installed;  /* TinyUSB driver up (teardown step 1) */
static volatile bool s_eject_pending;  /* host ejected: hand the card back */
static volatile bool s_ejected;        /* handed back: UI should toast/relist */
static volatile bool s_eject_task;     /* an eject task is already running */
static volatile bool s_transition;     /* enable/disable in progress (claim) */
static volatile unsigned s_generation; /* bumped every enable/disable */

/* Claim the enable/disable transition; false if one is already
 * running (manual toggle racing the eject task, double poll, ...).
 * Without this both paths could uninstall TinyUSB / remount twice. */
static bool transition_claim(void)
{
    return !__atomic_exchange_n(&s_transition, true, __ATOMIC_ACQ_REL);
}
static void transition_release(void)
{
    __atomic_store_n(&s_transition, false, __ATOMIC_RELEASE);
}

/* ─── TinyUSB descriptors (MSC only, from the IDF tusb_msc example) ─── */

#define TUSB_DESC_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_MSC_DESC_LEN)

enum { ITF_NUM_MSC = 0, ITF_NUM_TOTAL };
enum { EDPT_MSC_OUT = 0x01, EDPT_MSC_IN = 0x81 };

static tusb_desc_device_t s_device_desc = {
    .bLength = sizeof(s_device_desc),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = 0x303A,   /* Espressif VID, as in the example */
    .idProduct = 0x4002,
    .bcdDevice = 0x100,
    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,
    .bNumConfigurations = 0x01,
};

static const uint8_t s_config_desc[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, TUSB_DESC_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_MSC_DESCRIPTOR(ITF_NUM_MSC, 0, EDPT_MSC_OUT, EDPT_MSC_IN, 64),
};

static const char *s_string_desc[] = {
    (const char[]){0x09, 0x04},  /* English (0x0409) */
    "BOOX",                      /* manufacturer */
    "Picco microSD",             /* product */
    "PICCO001",                  /* serial */
    "microSD",                   /* MSC interface */
};

/* ─── SDMMC host/card for TinyUSB ─── */

static esp_err_t card_init(void)
{
    s_host = (sdmmc_host_t)SDMMC_HOST_DEFAULT();
    s_host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = SD_CLK;
    slot.cmd = SD_CMD;
    slot.d0 = SD_D0;
    slot.d1 = SD_D1;
    slot.d2 = SD_D2;
    slot.d3 = SD_D3;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    s_card = (sdmmc_card_t *)malloc(sizeof(sdmmc_card_t));
    if (!s_card) return ESP_ERR_NO_MEM;

    esp_err_t err = (*s_host.init)();
    if (err != ESP_OK) goto fail;
    s_host_init = true;
    err = sdmmc_host_init_slot(s_host.slot, &slot);
    if (err != ESP_OK) goto fail;
    err = sdmmc_card_init(&s_host, s_card);
    if (err != ESP_OK) goto fail;
    ESP_LOGI(TAG, "card ready for USB host (%.1f GB)",
             (double)s_card->csd.capacity * s_card->csd.sector_size / (1024.0 * 1024.0 * 1024.0));
    return ESP_OK;
fail:
    if (s_host_init) {
        if (s_host.flags & SDMMC_HOST_FLAG_DEINIT_ARG) s_host.deinit_p(s_host.slot);
        else (*s_host.deinit)();
        s_host_init = false;
    }
    free(s_card);
    s_card = NULL;
    return err;
}

static void card_deinit(void)
{
    if (s_host_init) {
        if (s_host.flags & SDMMC_HOST_FLAG_DEINIT_ARG) s_host.deinit_p(s_host.slot);
        else (*s_host.deinit)();
        s_host_init = false;
    }
    free(s_card);
    s_card = NULL;
}

/* ─── Eject: the computer handed the card back ─── */

static void storage_cb(tinyusb_msc_storage_handle_t handle, tinyusb_msc_event_t *event, void *arg)
{
    (void)handle; (void)arg;
    if (!event) return;
    if (event->id == TINYUSB_MSC_EVENT_MOUNT_COMPLETE &&
        event->mount_point == TINYUSB_MSC_STORAGE_MOUNT_APP && s_on) {
        ESP_LOGI(TAG, "host ejected: handing the card back");
        s_eject_pending = true;
    } else if (event->id == TINYUSB_MSC_EVENT_FORMAT_REQUIRED) {
        ESP_LOGW(TAG, "host wants a format: refusing, card untouched");
    }
}

static esp_err_t drive_disable(void);

static void eject_task(void *arg)
{
    unsigned gen = (unsigned)(uintptr_t)arg;
    /* Let the host finish its eject handshake before the port changes. */
    vTaskDelay(pdMS_TO_TICKS(500));
    /* Only toast "ejected" if this task actually handed the card
     * back; a manual toggle-off in the meantime already did. The
     * generation check also stops this task disabling a FRESH
     * session Harry toggled on again within the 500 ms. */
    if (s_on && gen == s_generation && transition_claim()) {
        if (drive_disable() == ESP_OK) s_ejected = true;
        transition_release();
    }
    s_eject_task = false;
    vTaskDelete(NULL);
}

/* ─── Enable / disable ─── */

static esp_err_t drive_enable(const char **why)
{
    picco_sync_status_t sy = {};
    picco_sync_get_status(&sy);
    if (sy.running) { if (why) *why = "Sync is running: wait for it"; return ESP_ERR_INVALID_STATE; }
    if (picco_upload_running()) { if (why) *why = "Phone upload is on: stop it first"; return ESP_ERR_INVALID_STATE; }
    picco_update_status_t up = {};
    picco_update_get_status(&up);
    if (up.running) { if (why) *why = "An update is running: wait for it"; return ESP_ERR_INVALID_STATE; }
    if (!picco_sd_mounted()) { if (why) *why = "No microSD card"; return ESP_ERR_INVALID_STATE; }
    if (picco_ai_busy()) { if (why) *why = "Ask dash is running: wait for it"; return ESP_ERR_INVALID_STATE; }
    /* Claim the heavy slot for the transition: unmounting /sdcard
     * under a Reddit/Comics/dash job (all SD
     * writers the checks above miss) corrupts its files, and a job
     * starting between the checks and the unmount would do the
     * same. Holding the slot blocks every heavy starter; released
     * once s_on makes the USB guards authoritative. */
    if (!picco_heavy_claim(PICCO_HEAVY_SYNC)) {
        ESP_LOGW(TAG, "drive mode refused: %s owns the heavy slot",
                 picco_heavy_name(picco_heavy_owner()));
        if (why) *why = "A download is running: wait for it";
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "drive mode on: internal heap %u free",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    /* A previous failed enable/disable may have left TinyUSB pieces
     * behind (kept deliberately rather than freed under the driver).
     * Finish that teardown first; card_init/storage creation below
     * would otherwise overwrite the only pointers to them. */
    if (s_driver_installed && tinyusb_driver_uninstall() == ESP_OK)
        s_driver_installed = false;
    if (s_storage && tinyusb_msc_delete_storage(s_storage) == ESP_OK)
        s_storage = NULL;
    if (s_driver_installed || s_storage) {
        picco_heavy_release(PICCO_HEAVY_SYNC);
        ESP_LOGE(TAG, "drive mode refused: previous USB teardown incomplete");
        if (why) *why = "USB drive couldn't start (see log)";
        return ESP_ERR_INVALID_STATE;
    }
    card_deinit();   /* leftover card/host from a failed attempt, if any */

    /* Unmount /sdcard and arm the board flag (hotplug + mount stay
     * out). The result matters: if arming failed the card is still
     * mounted as /sdcard, and re-initializing the SDMMC host under
     * it would give one card two FAT owners. */
    esp_err_t err = picco_usbmsc_set(true);
    if (err != ESP_OK) {
        picco_heavy_release(PICCO_HEAVY_SYNC);
        ESP_LOGE(TAG, "drive mode refused: /sdcard unmount failed: %s",
                 esp_err_to_name(err));
        if (why) *why = "USB drive couldn't start (see log)";
        return err;
    }

    err = card_init();
    if (err != ESP_OK) goto fail;
    {
        tinyusb_msc_storage_config_t cfg = {
            .mount_point = TINYUSB_MSC_STORAGE_MOUNT_USB,
            .fat_fs = {
                .base_path = NULL,        /* the app must not mount it */
                .config.max_files = 5,
                .format_flags = 0,        /* never format Harry's card */
            },
        };
        cfg.medium.card = s_card;
        err = tinyusb_msc_new_storage_sdmmc(&cfg, &s_storage);
        if (err != ESP_OK) goto fail;
    }
    err = tinyusb_msc_set_storage_callback(storage_cb, NULL);
    if (err != ESP_OK) goto fail;
    {
        tinyusb_config_t tusb = TINYUSB_DEFAULT_CONFIG();
        tusb.descriptor.device = &s_device_desc;
        tusb.descriptor.full_speed_config = s_config_desc;
        tusb.descriptor.string = s_string_desc;
        tusb.descriptor.string_count = sizeof(s_string_desc) / sizeof(s_string_desc[0]);
        err = tinyusb_driver_install(&tusb);
        if (err != ESP_OK) goto fail;
        s_driver_installed = true;
    }
    /* Clear stale eject state BEFORE s_on: storage_cb only sets
     * s_eject_pending while s_on, so clearing after it (old order)
     * could erase a real eject that landed in between and leave
     * the card with the computer until a manual toggle. */
    s_eject_pending = false;
    s_ejected = false;   /* no stale toast from a previous session */
    s_on = true;
    s_generation++;
    picco_heavy_release(PICCO_HEAVY_SYNC);
    ESP_LOGI(TAG, "USB drive live: internal heap %u free",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    return ESP_OK;
fail:
    ESP_LOGE(TAG, "drive mode failed: %s", esp_err_to_name(err));
    if (s_driver_installed) {
        if (tinyusb_driver_uninstall() == ESP_OK) s_driver_installed = false;
    }
    if (s_storage && tinyusb_msc_delete_storage(s_storage) == ESP_OK)
        s_storage = NULL;
    /* Only free the card once nothing references it; a failed
     * storage delete leaves s_storage/s_card for the next attempt
     * to retry instead of freeing under TinyUSB. */
    if (!s_storage && !s_driver_installed) card_deinit();
    /* Remount only once nothing TinyUSB still holds the card: a
     * still-installed driver OR a storage object whose delete failed
     * keeps the USB flag armed, and toggle-off retries the teardown
     * (drive_disable) and remounts then. */
    if (picco_usbdrive_logic_remount_ok(s_driver_installed,
                                        s_storage != NULL) &&
        picco_usbmsc_set(false) != ESP_OK)
        ESP_LOGE(TAG, "drive mode fail: /sdcard remount failed");
    /* Release only after teardown/remount: freeing the slot first
     * let a heavy starter run against a card mid-remount. */
    picco_heavy_release(PICCO_HEAVY_SYNC);
    if (why) *why = "USB drive couldn't start (see log)";
    return err;
}

static esp_err_t drive_disable(void)
{
    /* Also runs with s_on false when a failed enable left TinyUSB
     * pieces behind: toggle-off is the teardown retry that hands
     * the card back (see picco_usbdrive_logic.h). */
    if (!s_on && !s_driver_installed && !s_storage) return ESP_OK;
    /* Stepwise and retryable: each step's flag clears only on
     * success, and s_on stays true until the card is ours again,
     * so the sync/OTA/sleep guards keep treating it as the
     * computer's and a repeated toggle-off resumes where this
     * attempt stopped. Remounting /sdcard after a failed uninstall
     * (old code ignored both results) would give one card two FAT
     * owners; freeing s_card after a failed storage delete would
     * be a use-after-free inside TinyUSB. */
    if (s_driver_installed) {
        esp_err_t err = tinyusb_driver_uninstall();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "drive off: TinyUSB uninstall failed: %s",
                     esp_err_to_name(err));
            return err;
        }
        s_driver_installed = false;
    }
    if (s_storage) {
        esp_err_t err = tinyusb_msc_delete_storage(s_storage);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "drive off: storage delete failed: %s",
                     esp_err_to_name(err));
            return err;
        }
        s_storage = NULL;
    }
    card_deinit();
    s_on = false;
    s_generation++;
    s_eject_pending = false;   /* manual off supersedes a queued eject */
    esp_err_t err = picco_usbmsc_set(false);   /* flag off + remount /sdcard */
    ESP_LOGI(TAG, "drive mode off: /sdcard %s", picco_sd_mounted() ? "remounted" : "NOT remounted");
    /* The remount is not the disable: teardown above already handed
     * the card back, and the hotplug task retries a failed mount
     * (card pulled mid-session, FAT left dirty by the PC). Returning
     * err here made both callers skip the library hand-back
     * (lib_local_changed/refresh), so once the card did remount,
     * Search kept trusting the stale sync index. Callers branch on
     * picco_sd_mounted() for the toast instead. */
    if (err != ESP_OK)
        ESP_LOGW(TAG, "drive off: remount failed (%s); hotplug will retry",
                 esp_err_to_name(err));
    return ESP_OK;
}

esp_err_t picco_usbdrive_set(bool enable, const char **why)
{
    if (why) *why = NULL;
    /* Claim before the no-op check: during an in-flight transition
     * s_on still holds the old state, so an early ESP_OK would tell
     * the caller the drive is in a state it is leaving. */
    if (!transition_claim()) {
        if (why) *why = "USB drive is switching: one moment";
        return ESP_ERR_INVALID_STATE;
    }
    if (picco_usbdrive_logic_disable_refused(enable, s_on,
                                             s_on && tud_mounted())) {
        if (why) *why = "Eject on the computer first";
        transition_release();
        return ESP_ERR_INVALID_STATE;
    }
    int action = picco_usbdrive_logic_action(
        enable, s_on, s_driver_installed || s_storage != NULL);
    esp_err_t err = action == PICCO_USBDRIVE_ACTION_NONE ? ESP_OK
                    : action == PICCO_USBDRIVE_ACTION_ENABLE
                          ? drive_enable(why)
                          : drive_disable();
    transition_release();
    return err;
}

picco_usbdrive_state_t picco_usbdrive_state(void)
{
    /* Transition and failed-teardown leftovers count as on: OTA/sync/
     * sleep guards checking != OFF must not slip through while
     * enable/disable is mid-flight or TinyUSB still holds the card. */
    _Static_assert((int)PICCO_USBDRIVE_OFF == PICCO_USBDRIVE_LOGIC_OFF &&
                   (int)PICCO_USBDRIVE_WAITING == PICCO_USBDRIVE_LOGIC_WAITING &&
                   (int)PICCO_USBDRIVE_CONNECTED == PICCO_USBDRIVE_LOGIC_CONNECTED,
                   "usbdrive logic state values must match the public enum");
    return (picco_usbdrive_state_t)picco_usbdrive_logic_state(
        s_transition, s_on, s_driver_installed || s_storage != NULL,
        s_on && tud_mounted());
}

bool picco_usbdrive_poll_ejected(void)
{
    if (s_eject_pending && s_on && !s_eject_task) {
        s_eject_pending = false;
        s_eject_task = true;
        /* Internal stack: remounting FAT/SDMMC must not run on PSRAM. */
        if (xTaskCreate(eject_task, "picco_eject", 6144,
                        (void *)(uintptr_t)s_generation, 5, NULL) != pdPASS) {
            s_eject_task = false;
            s_eject_pending = true;   /* try again next poll */
        }
        return false;
    }
    bool e = s_ejected;
    s_ejected = false;
    return e;
}
