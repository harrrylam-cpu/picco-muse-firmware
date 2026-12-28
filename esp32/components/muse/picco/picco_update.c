/*
 * BOOX Picco: over-the-air firmware updates (see picco_update.h).
 */
#include "picco_update.h"
#include "picco_update_parse.h"
#include "picco_task.h"
#include "picco_heavy.h"
#include "picco_http.h"
#include "picco_usbdrive.h"
#include "picco_safemode.h"
#include "muse_state.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "psa/crypto.h"

static const char *TAG = "picco.update";

#define DEFAULT_REPO "harrrylam-cpu/picco-muse-firmware"
#define CHANNEL_TAG "picco-latest"
#define MAX_IMAGE_BYTES (7 * 1024 * 1024)
#define TRIAL_MAX_BOOTS 3

static char s_repo[96];
static char s_url[256], s_sha[65];
static size_t s_size;
/* Build s_url/s_sha/s_size promise: the flashed descriptor must name
 * it before the slot switch (picco_update_desc_ok). Set wherever the
 * download target is set, cleared wherever s_url is. */
static char s_target_version[40];
/* Build that failed its trial boots and was rolled back from (NVS
 * "picco_ota"/"failed", "?" = unreadable): held back from offer/
 * auto-install while it is still latest (picco_update_failed_blocks),
 * cleared when a newer latest appears or it later proves healthy. */
static char s_failed_version[40];
/* Downloadable builds from versions.json (newest first), kept beside the
 * public list in s_st.versions so an install-by-index needs no refetch. */
static struct { char url[256]; char sha[65]; size_t size; } s_ver_dl[PICCO_UPDATE_VERSIONS_MAX];
static picco_update_status_t s_st;
static _Atomic bool s_busy;

static void set_status(const char *msg)
{
    strlcpy(s_st.status, msg, sizeof(s_st.status));
    ESP_LOGI(TAG, "%s", msg);
}

/* ─── Flash writes, run where they're safe (see picco_task.h) ─────────────── */

typedef struct {
    esp_err_t err;
    const esp_partition_t *part;
    esp_ota_handle_t h;
    const void *data;
    size_t len;
    size_t image_size;   /* op 0: exact manifest size to bulk-erase for */
    esp_app_desc_t desc;   /* op 6 result */
    int op;   /* 0 begin, 1 write, 2 end, 3 abort, 4 set boot, 5 bless running,
               * 6 describe part */
} ota_call_t;

static void ota_call_cb(void *arg)
{
    ota_call_t *c = (ota_call_t *)arg;
    switch (c->op) {
    case 0:
        /* Sized begin: IDF bulk-erases (64 KB blocks) only the range
         * the validated image needs, instead of 4 KB sector erases
         * interleaved with the download. Fail closed on a zero or
         * oversize image_size: 0 would erase the whole partition.
         * c->part is the next-update slot, already checked != the
         * running partition by the caller, and IDF itself refuses
         * the running partition (ESP_ERR_OTA_PARTITION_CONFLICT). */
        c->err = (!c->part || c->image_size == 0 ||
                  c->image_size > c->part->size)
                     ? ESP_ERR_INVALID_SIZE
                     : esp_ota_begin(c->part, c->image_size, &c->h);
        break;
    case 1: c->err = esp_ota_write(c->h, c->data, c->len); break;
    case 2: c->err = esp_ota_end(c->h); break;
    case 3: c->err = esp_ota_abort(c->h); break;
    case 4: c->err = esp_ota_set_boot_partition(c->part); break;
    case 5: {
        /* Cancel bootloader rollback for the running image, but only
         * when it is actually awaiting verification. Already-valid
         * and factory states must not block clearing the Picco trial
         * record, and no otadata (ESP_ERR_NOT_FOUND) means no
         * rollback can happen. Any other get-state error is
         * transient until proven otherwise: fail so the trial stays
         * open and the bless retries, instead of clearing the trial
         * on an unblessed PENDING_VERIFY image the bootloader then
         * reverts at the sleep wake. */
        esp_ota_img_states_t state;
        c->err = esp_ota_get_state_partition(
            esp_ota_get_running_partition(), &state);
        if (c->err == ESP_ERR_NOT_FOUND) c->err = ESP_OK;
        else if (c->err == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY)
            c->err = esp_ota_mark_app_valid_cancel_rollback();
        break;
    }
    case 6: c->err = esp_ota_get_partition_description(c->part, &c->desc); break;
    }
}

static esp_err_t ota_op(ota_call_t *c, int op)
{
    c->op = op;
    c->err = ESP_FAIL;   /* a skipped hop must never read as ESP_OK */
    if (!picco_on_internal_stack(ota_call_cb, c)) return ESP_FAIL;
    return c->err;
}


/* ─── Pin + previous slot (version revert) ─────────────────────────────────
 * Pin lives in NVS "picco_ota"/"pin": a version string the device must stay
 * on. While pinned, checks never offer (or auto-install) anything else; if
 * the pinned build is downloadable (latest.json or versions.json names it)
 * and not running, it is offered as the update. Unpin = follow latest.
 * dash can also steer this by publishing store/pin.txt on the branch
 * (a version, or "latest" to unpin); see fetch_remote_pin(). */

static void pin_load(void)
{
    s_st.pin_version[0] = '\0';
    nvs_handle_t h;
    esp_err_t open_err = nvs_open("picco_ota", NVS_READONLY, &h);
    if (open_err != ESP_OK && open_err != ESP_ERR_NVS_NOT_FOUND) {
        /* Namespace unreadable (not merely absent): same sentinel
         * as an unreadable pin below - a transient NVS failure at
         * boot must not silently unpin and auto-update past Harry. */
        strlcpy(s_st.pin_version, "?", sizeof(s_st.pin_version));
        ESP_LOGW(TAG, "pin store unreadable (%s); holding auto-update",
                 esp_err_to_name(open_err));
    } else if (open_err == ESP_OK) {
        size_t len = sizeof(s_st.pin_version);
        esp_err_t e = nvs_get_str(h, "pin", s_st.pin_version, &len);
        nvs_close(h);
        if ((e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND) ||
            (e == ESP_OK && s_st.pin_version[0] &&
             !picco_update_version_ok(s_st.pin_version, sizeof(s_st.pin_version)))) {
            /* An unreadable pin must not silently unpin and let
             * auto-update run: hold with a sentinel Harry can unpin
             * from Updates (it matches no downloadable build). */
            strlcpy(s_st.pin_version, "?", sizeof(s_st.pin_version));
            ESP_LOGW(TAG, "stored pin unreadable; holding auto-update");
        } else if (e != ESP_OK) {
            s_st.pin_version[0] = '\0';
        }
    }
}

typedef struct { char version[40]; esp_err_t err; } pin_arg_t;
static void pin_write_cb(void *a)
{
    pin_arg_t *t = (pin_arg_t *)a;
    nvs_handle_t h;
    t->err = nvs_open("picco_ota", NVS_READWRITE, &h);
    if (t->err != ESP_OK) return;
    t->err = t->version[0] ? nvs_set_str(h, "pin", t->version)
                           : nvs_erase_key(h, "pin");
    if (t->err == ESP_ERR_NVS_TYPE_MISMATCH && t->version[0]) {
        t->err = nvs_erase_key(h, "pin");
        if (t->err == ESP_OK) t->err = nvs_set_str(h, "pin", t->version);
    }
    if (t->err == ESP_ERR_NVS_NOT_FOUND && !t->version[0]) t->err = ESP_OK;
    if (t->err == ESP_OK) t->err = nvs_commit(h);
    nvs_close(h);
}

static esp_err_t set_pin_internal(const char *version)
{
    /* A truncated pin never matches a downloadable build and would
     * silently hold auto-update off: reject instead of truncating.
     * Same for a malformed one (spaces/controls from a corrupt app
     * descriptor): pin_load would sentinel it next boot anyway. */
    if (version && version[0] &&
        !picco_update_version_ok(version, sizeof(((pin_arg_t *)0)->version)))
        return ESP_ERR_INVALID_ARG;
    pin_arg_t t = {.err = ESP_FAIL};
    if (version) strlcpy(t.version, version, sizeof(t.version));
    if (!picco_on_internal_stack(pin_write_cb, &t) || t.err != ESP_OK) {
        ESP_LOGE(TAG, "pin write failed; keeping pin '%s'", s_st.pin_version);
        return t.err != ESP_OK ? t.err : ESP_FAIL;
    }
    strlcpy(s_st.pin_version, t.version, sizeof(s_st.pin_version));
    /* Any build offered under the old pin is stale: do_install skips
     * its recheck while update_available, so leaving it set would let
     * a tap install straight past a just-set pin. Force a recheck. */
    s_st.update_available = false;
    s_url[0] = '\0';
    s_target_version[0] = '\0';
    ESP_LOGI(TAG, "%s", t.version[0] ? "pinned to a version" : "unpinned: following latest");
    return ESP_OK;
}

esp_err_t picco_update_set_pin(const char *version)
{
    /* External callers (UI) must not pin/unpin under a running
     * check/install/revert: it would clear s_url mid-download and
     * the install would still switch slots, straight past the pin
     * just set (safe-mode page leaves the pin row enabled). The
     * update task itself uses set_pin_internal. */
    if (atomic_load(&s_busy)) return ESP_ERR_INVALID_STATE;
    return set_pin_internal(version);
}

/* What is in the other slot? Read once at boot (flash read, UI task) and
 * cached: get_status() runs on every render and must not touch flash. */
static void prev_slot_probe(void)
{
    s_st.prev_version[0] = '\0';
    s_st.prev_available = false;
    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    if (!run || !next || next == run) return;
    esp_app_desc_t desc;
    if (esp_ota_get_partition_description(next, &desc) != ESP_OK) return;
    desc.version[sizeof(desc.version) - 1] = '\0';
    desc.project_name[sizeof(desc.project_name) - 1] = '\0';
    if (!picco_update_version_ok(desc.version, sizeof(s_st.prev_version))) return;
    /* Only offer a revert to our own firmware, never a foreign image that
     * happens to sit in the slot (e.g. safeboot leftovers). An empty
     * project name is not a match: it used to slip past this check. */
    const char *mine = esp_app_get_description()->project_name;
    if (!mine[0] || strcmp(mine, desc.project_name) != 0) {
        ESP_LOGW(TAG, "other slot holds '%s', not offering revert", desc.project_name);
        return;
    }
    /* Same build in both slots (reinstalled latest): "reverting"
     * would just pin Harry to this build and hold auto-update. */
    if (picco_update_same_build(desc.version, esp_app_get_description()->version))
        return;
    strlcpy(s_st.prev_version, desc.version, sizeof(s_st.prev_version));
    s_st.prev_available = true;
}

/* ─── Failed-build record (NVS "picco_ota"/"failed") ─────────────────────── */

static esp_err_t nvs_failed_set(const char *version)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open("picco_ota", NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    e = version ? nvs_set_str(h, "failed", version)
                : nvs_erase_key(h, "failed");
    if (e == ESP_ERR_NVS_TYPE_MISMATCH) {
        e = nvs_erase_key(h, "failed");
        if (e == ESP_OK && version) e = nvs_set_str(h, "failed", version);
    }
    if (e == ESP_ERR_NVS_NOT_FOUND && !version) e = ESP_OK;
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e;
}

typedef struct { char version[40]; esp_err_t err; } failed_arg_t;
static void failed_write_cb(void *a)
{
    failed_arg_t *t = (failed_arg_t *)a;
    t->err = nvs_failed_set(t->version[0] ? t->version : NULL);
}

/* Persist/clear where flash is safe; RAM follows only on success. */
static bool failed_write(const char *version)
{
    failed_arg_t t = {.err = ESP_FAIL};
    if (version) strlcpy(t.version, version, sizeof(t.version));
    if (!picco_on_internal_stack(failed_write_cb, &t) || t.err != ESP_OK) {
        ESP_LOGW(TAG, "failed-build record write failed");
        return false;
    }
    strlcpy(s_failed_version, t.version, sizeof(s_failed_version));
    return true;
}

static void failed_load(void)
{
    s_failed_version[0] = '\0';
    nvs_handle_t h;
    esp_err_t open_err = nvs_open("picco_ota", NVS_READONLY, &h);
    if (open_err == ESP_ERR_NVS_NOT_FOUND) return;
    if (open_err != ESP_OK) {
        strlcpy(s_failed_version, "?", sizeof(s_failed_version));
        ESP_LOGW(TAG, "failed-build store unreadable; holding auto-update");
        return;
    }
    size_t len = sizeof(s_failed_version);
    esp_err_t e = nvs_get_str(h, "failed", s_failed_version, &len);
    nvs_close(h);
    if (e == ESP_ERR_NVS_NOT_FOUND) {
        s_failed_version[0] = '\0';
    } else if (e != ESP_OK ||
               !picco_update_version_ok(s_failed_version,
                                        sizeof(s_failed_version))) {
        /* Unreadable must not read as "nothing failed": that is the
         * rollback/reinstall loop this record exists to stop. */
        strlcpy(s_failed_version, "?", sizeof(s_failed_version));
        ESP_LOGW(TAG, "stored failed build unreadable; holding auto-update");
    }
}

/* ─── Trial boots and rollback (NVS "picco_ota") ──────────────────────────── */

static esp_err_t nvs_trial_set(uint8_t boots, const char *prev_label)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open("picco_ota", NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    e = nvs_set_u8(h, "trial", boots);
    if (e == ESP_ERR_NVS_TYPE_MISMATCH) {
        /* Wrong-typed entry (corruption / older build): erase and
         * rewrite, or every trial write fails forever - installs
         * refuse to switch slots and mark_healthy never clears. */
        e = nvs_erase_key(h, "trial");
        if (e == ESP_OK) e = nvs_set_u8(h, "trial", boots);
    }
    if (e == ESP_OK && prev_label) e = nvs_set_str(h, "prev", prev_label);
    if (e == ESP_ERR_NVS_TYPE_MISMATCH && prev_label) {
        e = nvs_erase_key(h, "prev");
        if (e == ESP_OK) e = nvs_set_str(h, "prev", prev_label);
    }
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e;
}

typedef struct { uint8_t boots; const char *prev; esp_err_t err; } trial_arg_t;
static void trial_cb(void *a)
{
    trial_arg_t *t = (trial_arg_t *)a;
    t->err = nvs_trial_set(t->boots, t->prev);
}

/* Write the trial record where flash is safe; false = not written. */
static bool trial_write(trial_arg_t *t)
{
    t->err = ESP_FAIL;
    return picco_on_internal_stack(trial_cb, t) && t->err == ESP_OK;
}

static bool s_on_trial;
static bool ota_ready(void);

void picco_update_boot_check(void)
{
    /* Look the partitions up once here (UI task): the first lookup reads the
     * table from flash, which a PSRAM-stack update task must never do. */
    (void)esp_ota_get_running_partition();
    (void)esp_ota_get_next_update_partition(NULL);
    strlcpy(s_st.current_version, esp_app_get_description()->version, sizeof(s_st.current_version));
    s_st.ota_ready = ota_ready();
    prev_slot_probe();
    pin_load();
    failed_load();
    nvs_handle_t h;
    uint8_t boots = 0;
    char prev[17] = {0};
    bool trial_unreadable = false;
    esp_err_t open_err = nvs_open("picco_ota", NVS_READONLY, &h);
    if (open_err == ESP_OK) {
        esp_err_t get_err = nvs_get_u8(h, "trial", &boots);
        if (get_err != ESP_OK && get_err != ESP_ERR_NVS_NOT_FOUND)
            trial_unreadable = true;
        size_t len = sizeof(prev);
        nvs_get_str(h, "prev", prev, &len);
        nvs_close(h);
    } else if (open_err != ESP_ERR_NVS_NOT_FOUND) {
        trial_unreadable = true;
    }
    if (trial_unreadable) {
        /* An unreadable trial record must not read as "no trial"
         * (old code): a crash-looping new build would never roll
         * back and mark_healthy never repaired the entry. Stay on
         * trial so a healthy boot clears/repairs it via
         * nvs_trial_set; a crash loop still lands in safe mode.
         * Not an immediate rollback: "prev" may be stale from a
         * long-finished trial. */
        ESP_LOGE(TAG, "trial record unreadable; staying on trial until proven healthy");
        s_on_trial = true;
        return;
    }
    if (!boots) return;
    const esp_partition_t *run_part = esp_ota_get_running_partition();
    if (prev[0] && run_part && strcmp(prev, run_part->label) == 0) {
        /* A trial is open but we are running the recorded previous
         * slot: the bootloader reverted an unblessed trial (e.g. it
         * slept before proving itself and the bless never landed).
         * The failed build sits in the other slot, which
         * prev_slot_probe already named. Record it and close the
         * trial, or the next quiet wake reinstalls that same build
         * and the loop starts over. */
        if (s_st.prev_available && s_st.prev_version[0]) {
            if (nvs_failed_set(s_st.prev_version) == ESP_OK)
                strlcpy(s_failed_version, s_st.prev_version, sizeof(s_failed_version));
            else
                ESP_LOGE(TAG, "couldn't record reverted build %s; it may reinstall",
                         s_st.prev_version);
        }
        nvs_trial_set(0, NULL);
        ESP_LOGW(TAG, "trial build reverted before proving healthy; held back");
        return;
    }
    if (esp_reset_reason() == ESP_RST_DEEPSLEEP) {
        /* A sleep wake is neutral: it neither counts as a failed start-up
         * nor proves the new build healthy. Keep the trial open (and
         * s_on_trial set) until mark_healthy — 60 s up or a good sync —
         * so a build that sleeps before proving itself, then crash-loops
         * on a wake path, still rolls back. */
        s_on_trial = true;
        ESP_LOGW(TAG, "new firmware still on trial after sleep wake (start-up %d of %d)", boots, TRIAL_MAX_BOOTS);
        return;
    }
    if (boots > TRIAL_MAX_BOOTS) {
        const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, prev);
        ESP_LOGE(TAG, "new firmware failed %d start-ups: going back to %s", TRIAL_MAX_BOOTS, prev[0] ? prev : "?");
        /* Clear the trial record only once the boot switch has actually
         * succeeded: clearing first (old code) meant a missing/corrupt
         * prev label stranded the device on the bad build with no retry.
         * Keeping it re-attempts next boot; mark_healthy (60 s up) still
         * clears it if this build proves itself after all. */
        if (p && p != esp_ota_get_running_partition()) {
            /* Record this build as failed BEFORE switching away:
             * clearing the trial alone left nothing stopping the
             * next quiet wake from auto-installing the same
             * crash-looping latest again (manual Revert pins and
             * was protected; automatic rollback was not). A write
             * failure must not strand Harry on the bad build, so
             * log and roll back anyway. An unnameable descriptor
             * records "?", which holds auto-update until a manual
             * install-by-version. */
            const char *running_ver = esp_app_get_description()->version;
            if (!picco_update_version_ok(running_ver, sizeof(s_failed_version)))
                running_ver = "?";
            if (nvs_failed_set(running_ver) != ESP_OK)
                ESP_LOGE(TAG, "could not record failed build %s", running_ver);
            else
                strlcpy(s_failed_version, running_ver,
                        sizeof(s_failed_version));
        }
        if (p && p != esp_ota_get_running_partition() &&
            esp_ota_set_boot_partition(p) == ESP_OK) {
            nvs_trial_set(0, NULL);
            /* Same trap as a manual revert: a counter at the limit
             * would land the rolled-back build on the safe page. */
            if (picco_safemode_active()) picco_safemode_clear_counter();
            esp_restart();
        }
        ESP_LOGE(TAG, "rollback target '%s' unusable; staying on trial", prev[0] ? prev : "?");
        s_on_trial = true;
        return;
    }
    nvs_trial_set((uint8_t)(boots + 1), NULL);
    s_on_trial = true;
    ESP_LOGW(TAG, "new firmware on trial, start-up %d of %d", boots, TRIAL_MAX_BOOTS);
}

static void mark_healthy_impl(bool force)
{
    if (!s_on_trial) return;
    static int64_t last_try_us;
    int64_t now_us = esp_timer_get_time();
    /* Tick callers throttle failed retries to 10 s; the before-sleep
     * caller forces: it is the last chance before the bootloader
     * reverts an unblessed trial at the sleep wake, so a failure
     * <10 s ago must not skip it. */
    if (!force && last_try_us && now_us - last_try_us < 10000000) return;
    last_try_us = now_us;
    /* A Picco-installed build boots PENDING_VERIFY, and the bootloader
     * reverts it at the next reset — including a sleep wake — unless
     * something marks it valid. Until now only the Muse control WS /
     * BLE setup did, so a healthy build that slept before the WS came
     * up silently reverted. This build has proven itself (60 s up or
     * a good sync, never safe mode — see callers), so bless it before
     * clearing the trial; s_on_trial gating means a Muse Wi-Fi OTA
     * still awaiting its WS gate is never blessed here. If the bless
     * write fails, keep s_on_trial and retry on the 10 s throttle. */
    ota_call_t oc = {0};
    if (ota_op(&oc, 5) != ESP_OK) {
        ESP_LOGW(TAG, "bootloader bless failed; keeping trial for retry");
        return;
    }
    trial_arg_t t = {0, NULL, ESP_FAIL};
    if (!trial_write(&t)) return;   /* keep s_on_trial: retry next call */
    /* This build proved healthy: if it was the recorded failed
     * build (manual reinstall), the hold is obsolete. Best-effort
     * only - a clear failure must not keep the trial open. */
    if (s_failed_version[0] &&
        (strcmp(s_failed_version, "?") == 0 ||
         picco_update_same_build(s_failed_version,
                                 esp_app_get_description()->version)))
        (void)failed_write(NULL);
    s_on_trial = false;
    ESP_LOGI(TAG, "new firmware works: trial over");
}

void picco_update_mark_healthy(void) { mark_healthy_impl(false); }
void picco_update_bless_before_sleep(void) { mark_healthy_impl(true); }

/* ─── Checking ────────────────────────────────────────────────────────────── */

static void load_repo(void)
{
    if (s_repo[0]) return;
    nvs_handle_t h;
    if (nvs_open("picco", NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(s_repo);
        if (nvs_get_str(h, "update_repo", s_repo, &len) != ESP_OK)
            s_repo[0] = '\0';
        nvs_close(h);
    }
    /* A stored repo gets the same strict check as set_repo: a torn or
     * over-long value must never be interpolated into download URLs. */
    if (!picco_update_repo_ok(s_repo, sizeof(s_repo))) {
        if (s_repo[0]) ESP_LOGW(TAG, "stored update repo invalid; using default");
        strlcpy(s_repo, DEFAULT_REPO, sizeof(s_repo));
    }
}

typedef struct { char repo[96]; esp_err_t err; } repo_arg_t;
static void repo_write_cb(void *a)
{
    repo_arg_t *t = (repo_arg_t *)a;
    nvs_handle_t h;
    t->err = nvs_open("picco", NVS_READWRITE, &h);
    if (t->err != ESP_OK) return;
    t->err = nvs_set_str(h, "update_repo", t->repo);
    if (t->err == ESP_ERR_NVS_TYPE_MISMATCH) {
        t->err = nvs_erase_key(h, "update_repo");
        if (t->err == ESP_OK)
            t->err = nvs_set_str(h, "update_repo", t->repo);
    }
    if (t->err == ESP_OK) t->err = nvs_commit(h);
    nvs_close(h);
}

esp_err_t picco_update_set_repo(const char *owner_repo)
{
    /* Same race as set_pin: swapping the repo (and clearing the
     * version list) under a running check/install-by-version. */
    if (atomic_load(&s_busy)) return ESP_ERR_INVALID_STATE;
    if (!picco_update_repo_ok(owner_repo, sizeof(s_repo)))
        return ESP_ERR_INVALID_ARG;
    repo_arg_t t = {.err = ESP_FAIL};
    strlcpy(t.repo, owner_repo, sizeof(t.repo));
    /* Flash write via the internal stack (a PSRAM-stack caller must
     * never write NVS), and only adopt the repo once it persisted:
     * the old code changed RAM first and ignored write failures. */
    if (!picco_on_internal_stack(repo_write_cb, &t) || t.err != ESP_OK) {
        ESP_LOGE(TAG, "repo write failed; keeping '%s'", s_repo);
        return t.err != ESP_OK ? t.err : ESP_FAIL;
    }
    strlcpy(s_repo, t.repo, sizeof(s_repo));
    s_st.update_available = false;   /* offered build was the old repo's */
    s_st.latest_version[0] = '\0';
    s_st.version_count = 0;
    s_url[0] = '\0';
    s_target_version[0] = '\0';
    return ESP_OK;
}

static bool ota_ready(void)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    return next && run && next != run && next->size >= 3 * 1024 * 1024;
}

static bool same_build(const char *latest, const char *running)
{
    return picco_update_same_build(latest, running);
}

static char *http_get_text(const char *url, size_t max_len)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .max_redirection_count = 5,
        .buffer_size = 8192,   /* GitHub sends a 4.2 KB CSP header + signed redirect */
        .buffer_size_tx = 1024,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return NULL;
    char *out = NULL;
    if (picco_http_open_follow(c) == 200) {
        int64_t clen = esp_http_client_get_content_length(c);
        out = (char *)malloc(max_len + 1);
        if (out && clen > (int64_t)max_len) {
            ESP_LOGW(TAG, "text fetch over %u bytes; discarded", (unsigned)max_len);
            free(out); out = NULL;
        } else if (out) {
            /* Read to EOF: one read_response can return a partial body
             * on a slow link, and a truncated manifest/pin must never
             * be parsed as if complete. */
            size_t total = 0;
            bool bad = false;
            for (;;) {
                if (total == max_len) {
                    char extra;
                    if (esp_http_client_read(c, &extra, 1) > 0) bad = true;
                    break;
                }
                int n = esp_http_client_read(c, out + total, (int)(max_len - total));
                if (n < 0) { bad = true; break; }
                if (n == 0) break;
                total += (size_t)n;
            }
            /* Chunked (clen < 0): a dropped connection must not pass
             * a truncated manifest/pin off as complete -- every other
             * fetcher already refuses this. */
            if (bad || total == 0 || (clen >= 0 && (int64_t)total != clen) ||
                (clen < 0 && !esp_http_client_is_complete_data_received(c))) {
                if (total) ESP_LOGW(TAG, "text fetch incomplete (%u of %lld); discarded",
                                    (unsigned)total, (long long)clen);
                free(out); out = NULL;
            } else out[total] = '\0';
        }
    }
    esp_http_client_cleanup(c);
    return out;
}

static void load_repo_cb(void *arg) { (void)arg; load_repo(); }


/* Validate one manifest object (latest.json or a versions.json entry) and,
 * if good, copy out version/url/sha/size. Same rules for every install. */
static bool manifest_ok(const cJSON *j, char *ver, size_t ver_cap, char *url, size_t url_cap,
                        char *sha, size_t *size)
{
    const cJSON *v = j ? cJSON_GetObjectItem(j, "version") : NULL;
    const cJSON *u = j ? cJSON_GetObjectItem(j, "url") : NULL;
    const cJSON *sh = j ? cJSON_GetObjectItem(j, "sha256") : NULL;
    const cJSON *sz = j ? cJSON_GetObjectItem(j, "size") : NULL;
    const cJSON *bd = j ? cJSON_GetObjectItem(j, "board") : NULL;
    if (!cJSON_IsString(v) || !cJSON_IsString(u) || !cJSON_IsString(sh) || !cJSON_IsNumber(sz) ||
        !cJSON_IsString(bd) || strcmp(bd->valuestring, "boox-picco") != 0 ||
        strlen(sh->valuestring) != 64 || sz->valuedouble <= 0 || sz->valuedouble > MAX_IMAGE_BYTES ||
        sz->valuedouble != (double)(size_t)sz->valuedouble ||
        !picco_update_version_ok(v->valuestring, ver_cap) ||
        !picco_update_url_ok(u->valuestring, url_cap))
        return false;
    /* Reject rather than truncate (old strlcpy silently shortened the
     * URL/version), and require a real hex digest. */
    for (int i = 0; i < 64; ++i) {
        char ch = sh->valuestring[i];
        bool hex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                   (ch >= 'A' && ch <= 'F');
        if (!hex) return false;
    }
    strlcpy(ver, v->valuestring, ver_cap);
    strlcpy(url, u->valuestring, url_cap);
    strlcpy(sha, sh->valuestring, 65);
    *size = (size_t)sz->valuedouble;
    return true;
}

/* Best-effort: versions.json beside latest.json, newest first:
 * [{"version":..,"url":..,"sha256":..,"size":..,"board":"boox-picco"}, ...]
 * CI keeps the last N builds there (see workflow). Absent today = no list. */
static void fetch_versions(void)
{
    s_st.version_count = 0;   /* never present a stale list as current */
    char url[200];
    snprintf(url, sizeof(url), "https://github.com/%s/releases/download/%s/versions.json", s_repo, CHANNEL_TAG);
    char *body = http_get_text(url, 8192);
    if (!body) return;
    cJSON *j = cJSON_Parse(body);
    free(body);
    if (!cJSON_IsArray(j)) { cJSON_Delete(j); return; }
    int n = 0;
    const cJSON *e;
    cJSON_ArrayForEach(e, j) {
        if (n >= PICCO_UPDATE_VERSIONS_MAX) break;
        char ver[40];
        if (!manifest_ok(e, ver, sizeof(ver), s_ver_dl[n].url, sizeof(s_ver_dl[n].url),
                         s_ver_dl[n].sha, &s_ver_dl[n].size))
            continue;
        bool dup = false;
        for (int i = 0; i < n; ++i)
            if (same_build(ver, s_st.versions[i].version)) dup = true;
        if (dup) continue;   /* a repeated entry is not two builds */
        strlcpy(s_st.versions[n].version, ver, sizeof(s_st.versions[n].version));
        {
            const cJSON *nm = cJSON_GetObjectItem(e, "name");
            const cJSON *cm = cJSON_GetObjectItem(e, "commit");
            s_st.versions[n].name[0] = '\0';
            s_st.versions[n].commit[0] = '\0';
            /* Display-only fields, but never let controls/newlines
             * from the manifest reach the panel. */
            if (cJSON_IsString(nm) &&
                picco_update_version_ok(nm->valuestring, sizeof(s_st.versions[n].name)))
                strlcpy(s_st.versions[n].name, nm->valuestring,
                        sizeof(s_st.versions[n].name));
            if (cJSON_IsString(cm) &&
                picco_update_version_ok(cm->valuestring, sizeof(s_st.versions[n].commit)))
                strlcpy(s_st.versions[n].commit, cm->valuestring,
                        sizeof(s_st.versions[n].commit));
        }
        s_st.versions[n].is_running = same_build(ver, esp_app_get_description()->version);
        s_st.versions[n].is_pinned = s_st.pin_version[0] && same_build(ver, s_st.pin_version);
        n++;
    }
    s_st.version_count = n;
    cJSON_Delete(j);
}

/* dash-triggered revert/pin: store/pin.txt on the branch holds one line —
 * a version to pin to, or "latest" to unpin. Only honoured when it names a
 * build we can actually get (running, in the other slot, latest, or in
 * versions.json); anything else is ignored, so a typo can't strand Harry. */
static void fetch_remote_pin(void)
{
    char url[220];
    snprintf(url, sizeof(url), "https://raw.githubusercontent.com/%s/main-fjunjr/store/pin.txt", s_repo);
    char *body = http_get_text(url, 128);
    if (!body) return;   /* no pin file: the normal case */
    char want[40] = {0};
    bool parsed = picco_update_pin_parse(body, want, sizeof(want));
    free(body);
    if (!parsed) {   /* a truncated pin could same_build-match by sha */
        ESP_LOGW(TAG, "remote pin line too long; ignored");
        return;
    }
    if (!want[0]) return;
    if (strcmp(want, "latest") == 0) {
        if (s_st.pin_version[0]) set_pin_internal(NULL);
        return;
    }
    if (s_st.pin_version[0] && same_build(want, s_st.pin_version)) return;
    bool known = same_build(want, esp_app_get_description()->version) ||
                 (s_st.prev_available && same_build(want, s_st.prev_version)) ||
                 (s_st.latest_version[0] && same_build(want, s_st.latest_version));
    for (int i = 0; !known && i < s_st.version_count; ++i)
        known = same_build(want, s_st.versions[i].version);
    if (known) {
        ESP_LOGW(TAG, "remote pin file: pinning to %s", want);
        if (set_pin_internal(want) != ESP_OK)
            ESP_LOGW(TAG, "remote pin %s rejected; not pinned", want);
    } else {
        ESP_LOGW(TAG, "remote pin file names unknown build %s; ignored", want);
    }
}

static esp_err_t do_check(void)
{
    (void)picco_on_internal_stack(load_repo_cb, NULL);   /* skipped = defaults, benign */
    s_st.ota_ready = ota_ready();
    char url[200];
    snprintf(url, sizeof(url), "https://github.com/%s/releases/download/%s/latest.json", s_repo, CHANNEL_TAG);
    set_status("Checking for updates...");
    char *body = NULL;
    for (int attempt = 0; !body && attempt < 3; ++attempt) {
        if (attempt) vTaskDelay(pdMS_TO_TICKS(3000));
        body = http_get_text(url, 2048);
    }
    if (!body) {
        set_status("Update check failed (Wi-Fi?)");
        return ESP_FAIL;
    }
    cJSON *j = cJSON_Parse(body);
    free(body);
    esp_err_t err = ESP_FAIL;
    if (manifest_ok(j, s_st.latest_version, sizeof(s_st.latest_version),
                    s_url, sizeof(s_url), s_sha, &s_size)) {
        fetch_versions();
        fetch_remote_pin();
        /* A remote pin/unpin goes through set_pin, which clears
         * s_url as a stale-offer guard; refill it from the manifest
         * just validated, or the pinned-to-latest / unpinned offer
         * below is "ready" with no URL and the install tap has to
         * recheck (and can fail on Wi-Fi) before it can proceed. */
        (void)manifest_ok(j, s_st.latest_version, sizeof(s_st.latest_version),
                          s_url, sizeof(s_url), s_sha, &s_size);
        strlcpy(s_target_version, s_st.latest_version,
                sizeof(s_target_version));
        const char *running = esp_app_get_description()->version;
        strlcpy(s_st.current_version, running, sizeof(s_st.current_version));
        /* A newer latest supersedes the failed-build hold: clear
         * the record so it can never block a future build. The
         * "?" sentinel names no build, so only a healthy trial or
         * manual install clears it. Best-effort: the predicate
         * already passes a different latest if the clear fails. */
        if (s_failed_version[0] && strcmp(s_failed_version, "?") != 0 &&
            !same_build(s_st.latest_version, s_failed_version))
            (void)failed_write(NULL);
        if (s_st.pin_version[0] && same_build(s_st.pin_version, running)) {
            /* Pinned and already there: never offer/auto-install newer. */
            s_st.update_available = false;
            char msg[96];
            snprintf(msg, sizeof(msg), "Pinned to %.30s (latest %.30s held back)",
                     s_st.pin_version, s_st.latest_version);
            set_status(msg);
        } else if (s_st.pin_version[0]) {
            /* Pinned to a build we are not running: that build is the update,
             * from latest.json if it still points there, else versions.json. */
            s_st.update_available = false;
            if (same_build(s_st.latest_version, s_st.pin_version)) {
                s_st.update_available = true;   /* s_url/s_sha/s_size already set */
            } else {
                for (int i = 0; i < s_st.version_count; ++i) {
                    if (!same_build(s_st.versions[i].version, s_st.pin_version)) continue;
                    strlcpy(s_url, s_ver_dl[i].url, sizeof(s_url));
                    strlcpy(s_sha, s_ver_dl[i].sha, sizeof(s_sha));
                    s_size = s_ver_dl[i].size;
                    strlcpy(s_target_version, s_st.versions[i].version,
                            sizeof(s_target_version));
                    s_st.update_available = true;
                    break;
                }
            }
            if (s_st.update_available) set_status("Pinned build ready: press to install");
            else if (s_st.prev_available && same_build(s_st.prev_version, s_st.pin_version))
                set_status("Pinned build is in the other slot: Revert to previous");
            else set_status("Pinned build isn't downloadable anymore");
        } else if (picco_update_failed_blocks(s_failed_version,
                                              s_st.latest_version, running)) {
            /* Latest is the build that already failed its trial:
             * never offer/auto-install it again. A newer build
             * clears the hold above; install-by-version/pin stays
             * the deliberate manual way back onto it. */
            s_st.update_available = false;
            set_status("Latest build failed its trial; held back");
        } else {
            s_st.update_available = !same_build(s_st.latest_version, running);
            if (!s_st.update_available) set_status("Up to date");
            else if (!s_st.ota_ready) set_status("New build out. Flash the two-slot table once to update over Wi-Fi");
            else set_status("Update available: press to install");
        }
        err = ESP_OK;
    } else {
        /* A manifest that fails validation must not leave a stale
         * offer installable: do_install skips its recheck while
         * update_available, so the tap would flash the old URL
         * under a status saying the info looks wrong. */
        s_st.update_available = false;
        s_st.latest_version[0] = '\0';
        s_url[0] = '\0';
        s_sha[0] = '\0';
        s_size = 0;
        s_target_version[0] = '\0';
        set_status("Update info looks wrong; skipped");
    }
    cJSON_Delete(j);
    return err;
}

static esp_err_t do_install_target(bool quiet);

/* ─── Installing ──────────────────────────────────────────────────────────── */

static esp_err_t do_install(bool quiet)
{
    /* Already checked and offered: install that, don't re-check (Harry:
     * tapping Install said "Checking..." again, then failed). */
    if (!(s_st.update_available && s_url[0]) && do_check() != ESP_OK) return ESP_FAIL;
    if (!s_st.update_available) return ESP_OK;
    esp_err_t e = do_install_target(quiet);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE && e != ESP_ERR_NOT_SUPPORTED) {
        /* The offered build failed to download/verify: forget it so
         * the next attempt rechecks instead of retrying a dead URL
         * forever (quiet auto-update included). Battery/USB/slot
         * refusals keep the offer: nothing is wrong with the build. */
        s_st.update_available = false;
        s_url[0] = '\0';
        s_target_version[0] = '\0';
    }
    return e;
}

static esp_err_t do_install_target(bool quiet)
{
    /* Re-check here, not only at spawn: covers the blocking entry point
     * and USB drive mode starting while a check was in flight. */
    if (picco_usbdrive_state() != PICCO_USBDRIVE_OFF) {
        set_status("USB drive is on: turn it off first");
        return ESP_ERR_INVALID_STATE;
    }
    /* No named target = no descriptor check possible after flashing:
     * fail closed rather than switch slots unverified. */
    if (!s_st.ota_ready || !s_url[0] || s_size == 0 ||
        !s_target_version[0]) return ESP_ERR_NOT_SUPPORTED;
    /* Never start an install on a nearly-flat battery: a brownout mid-write
     * is the classic way to brick a device. USB power always passes. */
    muse_power_t pw = muse_state_power();
    if (picco_update_battery_blocks(pw.usb || pw.charging, pw.battery_pct,
                                    pw.battery_mv, 30)) {
        set_status("Update waiting for charge (30%+)");
        ESP_LOGW(TAG, "deferring update: battery %d%%", pw.battery_pct);
        return ESP_ERR_INVALID_STATE;
    }

    const esp_partition_t *run = esp_ota_get_running_partition();
    ota_call_t oc = {.part = esp_ota_get_next_update_partition(NULL)};
    if (!run || !oc.part || oc.part == run) {
        set_status("No spare slot for the update");
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (s_size > oc.part->size) {
        set_status("Update is too big for the slot");
        return ESP_ERR_INVALID_SIZE;
    }
    esp_http_client_config_t cfg = {
        .url = s_url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .max_redirection_count = 5,
        .buffer_size = 8192,   /* GitHub CSP header alone is 4.2 KB */
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    uint8_t *buf = (uint8_t *)heap_caps_malloc(4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) buf = (uint8_t *)malloc(4096);
    if (!c || !buf) {
        if (c) esp_http_client_cleanup(c);
        free(buf);
        set_status("Not enough memory to update");
        return ESP_ERR_NO_MEM;
    }
    int open_status = picco_http_open_follow(c);
    if (open_status != 200) {   /* one retry: GitHub redirects can drop */
        esp_http_client_cleanup(c);
        vTaskDelay(pdMS_TO_TICKS(2000));
        c = esp_http_client_init(&cfg);
        open_status = c ? picco_http_open_follow(c) : 0;
    }
    if (open_status != 200) {
        esp_http_client_cleanup(c);
        free(buf);
        set_status("Download failed (Wi-Fi?)");
        return ESP_FAIL;
    }
    /* Hash first, slot second: without a working SHA there is no
     * verified install, so don't erase/write the spare slot (the
     * old order downloaded and flashed the whole image, then
     * failed at the digest). */
    psa_crypto_init();
    psa_hash_operation_t sha = PSA_HASH_OPERATION_INIT;
    if (psa_hash_setup(&sha, PSA_ALG_SHA_256) != PSA_SUCCESS) {
        psa_hash_abort(&sha);
        esp_http_client_cleanup(c);
        free(buf);
        set_status("Couldn't verify the update; nothing changed");
        return ESP_FAIL;
    }
    set_status("Preparing the spare slot...");
    /* ota_begin erases the spare slot: the boot-time prev-slot
     * cache stops describing it from here on. Invalidate before
     * the erase, or a failed/aborted install (or one held at the
     * pre-switch battery gate after ota_end) leaves "Revert to
     * previous" offering a slot that now holds a partial or the
     * brand-new image, while pinning to the old prev version. */
    s_st.prev_available = false;
    s_st.prev_version[0] = '\0';
    /* Erase after the HTTP open + hash setup, as before: a failed
     * open leaves the previous slot (and Revert) intact. The bulk
     * erase idles the connection for its duration; if the server
     * drops it meanwhile, the read loop ends short, the install
     * aborts below, and the running slot + otadata stay untouched
     * (the switch is op 4, only after SHA + descriptor checks) —
     * a safe retry on the next check, never a brick. */
    oc.image_size = s_size;   /* validated: nonzero, <= slot size */
    int64_t t_erase_us = esp_timer_get_time();
    if (ota_op(&oc, 0) != ESP_OK) {
        psa_hash_abort(&sha);
        esp_http_client_cleanup(c);
        free(buf);
        set_status("Couldn't prepare the spare slot");
        return ESP_FAIL;
    }
    int64_t t_dl_us = esp_timer_get_time();
    ESP_LOGI(TAG, "ota erase %u B in %lld ms",
             (unsigned)s_size, (t_dl_us - t_erase_us) / 1000);
    int64_t dl_deadline_us = t_dl_us + 480000000LL;   /* 8 min */
    size_t total = 0;
    esp_err_t err = ESP_OK;
    int n;
    set_status("Downloading the update...");
    while ((n = esp_http_client_read(c, (char *)buf, 4096)) > 0) {
        if (esp_timer_get_time() > dl_deadline_us) {
            /* A drip-feed must not hold the flash writes (and the
             * sleep wait) open forever. */
            err = ESP_ERR_TIMEOUT;
            break;
        }
        total += (size_t)n;
        if ((total & 0x3FFFF) < 4096) {   /* ~every 256 KB */
            muse_power_t now_pw = muse_state_power();
            if (picco_update_battery_blocks(now_pw.usb || now_pw.charging,
                                            now_pw.battery_pct, now_pw.battery_mv, 10)) {
                err = ESP_ERR_INVALID_STATE;
                break;
            }
        }
        if (total > s_size) { err = ESP_ERR_INVALID_SIZE; break; }
        if (psa_hash_update(&sha, buf, (size_t)n) != PSA_SUCCESS) {
            err = ESP_FAIL;   /* unverifiable bytes never reach flash */
            break;
        }
        oc.data = buf;
        oc.len = (size_t)n;
        if (ota_op(&oc, 1) != ESP_OK) { err = oc.err; break; }
        s_st.progress = (int)(total * 100 / s_size);
    }
    esp_http_client_cleanup(c);
    free(buf);
    ESP_LOGI(TAG, "ota download+write %u B in %lld ms (err %d)",
             (unsigned)total, (esp_timer_get_time() - t_dl_us) / 1000,
             (int)err);
    if (err == ESP_OK && total != s_size) err = ESP_ERR_INVALID_SIZE;

    uint8_t digest[32] = {0};
    size_t dlen = 0;
    if (psa_hash_finish(&sha, digest, sizeof(digest), &dlen) != PSA_SUCCESS || dlen != 32) {
        psa_hash_abort(&sha);
        if (err == ESP_OK) err = ESP_FAIL;
    }
    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    if (err == ESP_OK && strcasecmp(hex, s_sha) != 0) err = ESP_ERR_INVALID_CRC;

    if (err != ESP_OK) {
        ota_op(&oc, 3);
        set_status(err == ESP_ERR_INVALID_CRC ? "Update damaged in transit; discarded"
                   : err == ESP_ERR_TIMEOUT ? "Download too slow; discarded, will recheck"
                   : err == ESP_ERR_INVALID_STATE ? "Update waiting for charge (battery critical)"
                   : "Download failed; nothing changed");
        return err;
    }
    if (ota_op(&oc, 2) != ESP_OK) {   /* checks the image and its signature */
        set_status("Update didn't pass its checks; nothing changed");
        return ESP_FAIL;
    }
    /* SHA + signature prove these are the manifest's bytes, not that
     * they are the build the manifest named. Read the flashed
     * descriptor back and require that build, from our project,
     * before switching: a mismatch would reboot, still see the same
     * update, and reinstall it hourly. Boot slot untouched on fail. */
    if (ota_op(&oc, 6) != ESP_OK) {
        set_status("Couldn't verify the update; nothing changed");
        return ESP_FAIL;
    }
    oc.desc.version[sizeof(oc.desc.version) - 1] = '\0';
    oc.desc.project_name[sizeof(oc.desc.project_name) - 1] = '\0';
    if (!picco_update_desc_ok(s_target_version, oc.desc.version,
                              oc.desc.project_name,
                              esp_app_get_description()->project_name)) {
        ESP_LOGW(TAG, "descriptor mismatch: manifest %s, image %s (%s)",
                 s_target_version, oc.desc.version, oc.desc.project_name);
        set_status("Update isn't the build it claimed; discarded");
        return ESP_FAIL;
    }
    /* The download may have drained (or unplugged) the battery since
     * the 30% gate: never reboot into a trial on a critical battery.
     * The image stays in the spare slot, boot partition untouched. */
    pw = muse_state_power();
    if (picco_update_battery_blocks(pw.usb || pw.charging, pw.battery_pct,
                                    pw.battery_mv, 10)) {
        set_status("Update waiting for charge (battery critical)");
        ESP_LOGW(TAG, "not switching slots: battery %d%%", pw.battery_pct);
        return ESP_ERR_INVALID_STATE;
    }
    trial_arg_t t = {1, run->label, ESP_FAIL};
    if (!trial_write(&t)) {   /* no rollback record: do not switch slots */
        set_status("Couldn't record the trial boot; nothing changed");
        return ESP_FAIL;
    }
    if (ota_op(&oc, 4) != ESP_OK) {
        t.boots = 0;
        (void)trial_write(&t);
        set_status("Couldn't switch to the update");
        return ESP_FAIL;
    }
    set_status("Installed. Restarting...");
    /* Installing a fix from safe mode is an explicit exit: clear
     * the counter or the fixed build boots back to the safe page. */
    if (picco_safemode_active()) picco_safemode_clear_counter();
    vTaskDelay(pdMS_TO_TICKS(800));
    if (quiet) {   /* come back as a timer wake: sleep screen, not Home */
        esp_sleep_enable_timer_wakeup(1000000);
        esp_deep_sleep_start();
    }
    esp_restart();
    return ESP_OK;
}

/* Caller must already hold s_busy and PICCO_HEAVY_OTA (spawn). */
static esp_err_t install_blocking_claimed(bool quiet)
{
    s_st.running = true;
    s_st.progress = 0;
    esp_err_t e = do_install(quiet);
    if (e != ESP_OK) s_st.progress = 0;   /* no stale "Installing...87%" */
    s_st.running = false;
    return e;
}

esp_err_t picco_update_install_blocking(bool quiet)
{
    if (atomic_exchange(&s_busy, true)) return ESP_ERR_INVALID_STATE;
    if (!picco_heavy_claim(PICCO_HEAVY_OTA)) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Busy: %s running - try again in a bit",
                 picco_heavy_name(picco_heavy_owner()));
        set_status(msg);
        atomic_store(&s_busy, false);
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t e = install_blocking_claimed(quiet);
    picco_heavy_release(PICCO_HEAVY_OTA);
    atomic_store(&s_busy, false);
    return e;
}

static void task_check(void *arg)
{
    (void)arg;
    s_st.running = true;
    s_st.progress = 0;
    do_check();
    s_st.running = false;
    picco_heavy_release(PICCO_HEAVY_OTA);
    atomic_store(&s_busy, false);
    picco_task_exit();
}

static void task_install(void *arg)
{
    install_blocking_claimed(arg != NULL);   /* spawn claimed s_busy + heavy */
    picco_heavy_release(PICCO_HEAVY_OTA);
    atomic_store(&s_busy, false);
    picco_task_exit();
}

static esp_err_t spawn(TaskFunction_t fn, const char *name, void *arg)
{
    if (atomic_exchange(&s_busy, true)) return ESP_ERR_INVALID_STATE;
    /* One heavy TLS job at a time: a manual check/install must not
     * overlap sync/dash/cards (TLS + flash writes together exhaust
     * internal/DMA RAM), and a revert must not restart mid-sync. */
    if (!picco_heavy_claim(PICCO_HEAVY_OTA)) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Busy: %s running - try again in a bit",
                 picco_heavy_name(picco_heavy_owner()));
        set_status(msg);
        atomic_store(&s_busy, false);
        return ESP_ERR_INVALID_STATE;
    }
    s_st.running = true;   /* rows disable now, not when the task starts */
    s_st.progress = 0;
    if (!picco_task_spawn(fn, name, 8192, arg, 4)) {
        s_st.running = false;
        picco_heavy_release(PICCO_HEAVY_OTA);
        atomic_store(&s_busy, false);
        set_status("Out of memory");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

/* Install a specific versions.json entry: point the shared download state
 * at it, pin to it, then run the normal install path without re-checking
 * (do_install's check would overwrite the target with latest/pin logic). */

static void task_install_version(void *arg)
{
    int idx = (int)(intptr_t)arg;
    s_st.running = true;
    s_st.progress = 0;
    if (idx < 0 || idx >= s_st.version_count) {
        set_status("That version is no longer listed");
    } else if (same_build(s_st.versions[idx].version,
                          esp_app_get_description()->version)) {
        /* Belt to the UI guard: never pin/download/reboot into the
         * running build (auto-update held for no change). */
        set_status("That's the running build; not reinstalling");
    } else {
        /* Pin first: set_pin clears s_url (stale-offer guard), so
         * copying the target before pinning erased it and every
         * install-by-version silently did nothing but pin. */
        if (set_pin_internal(s_st.versions[idx].version) != ESP_OK)
            set_status("Couldn't pin that version; not installing");
        else if ((strlcpy(s_url, s_ver_dl[idx].url, sizeof(s_url)),
                  strlcpy(s_sha, s_ver_dl[idx].sha, sizeof(s_sha)),
                  s_size = s_ver_dl[idx].size,
                  strlcpy(s_target_version, s_st.versions[idx].version,
                          sizeof(s_target_version)),
                  do_install_target(false)) != ESP_OK)
            s_st.progress = 0;
    }
    s_st.running = false;
    picco_heavy_release(PICCO_HEAVY_OTA);
    atomic_store(&s_busy, false);
    picco_task_exit();
}

/* USB drive mode owns the card and the port: no OTA install or
 * revert (manual or quiet) until it is off / ejected. */
static bool usb_drive_blocks(const char *what)
{
    if (picco_usbdrive_state() == PICCO_USBDRIVE_OFF) return false;
    ESP_LOGW(TAG, "%s blocked: USB drive mode is on", what);
    set_status("USB drive is on: turn it off first");
    return true;
}

esp_err_t picco_update_install_version_start(int index)
{
    if (usb_drive_blocks("install version")) return ESP_ERR_INVALID_STATE;
    return spawn(task_install_version, "picco_upd_ver", (void *)(intptr_t)index);
}

/* Revert to the build already in the other slot: no download, just switch
 * the boot partition. Pinned first (so auto-update stays off it), and put
 * on trial with the current slot as fallback. */
static void task_revert(void *arg)
{
    (void)arg;
    s_st.running = true;
    s_st.progress = 0;
    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    muse_power_t pw = muse_state_power();
    if (!s_st.prev_available || !run || !next || next == run) {
        set_status("No previous build in the other slot");
    } else if (!ota_ready()) {
        set_status("Revert needs the two-slot table");
    } else if (picco_update_battery_blocks(pw.usb || pw.charging,
                                            pw.battery_pct, pw.battery_mv, 10)) {
        /* Same pre-switch gate as install: the otadata write plus
         * a trial boot on a critical battery can brown out midway
         * and strand both slots. Unknown gauge still passes. */
        set_status("Revert waiting for charge (10%+)");
    } else {
        trial_arg_t t = {1, run->label, ESP_FAIL};
        ota_call_t oc = {.part = next};
        char old_pin[40];
        strlcpy(old_pin, s_st.pin_version, sizeof(old_pin));
        if (set_pin_internal(s_st.prev_version) != ESP_OK ||
            !trial_write(&t)) {
            /* "Nothing changed" must be true: a pin left on the
             * previous build would let quiet auto-update download
             * and install it later despite the failed revert. */
            if (strcmp(s_st.pin_version, old_pin) != 0)
                (void)set_pin_internal(old_pin[0] ? old_pin : NULL);
            set_status("Couldn't record the revert; nothing changed");
        } else if (ota_op(&oc, 4) != ESP_OK) {
            t.boots = 0;
            (void)trial_write(&t);
            (void)set_pin_internal(old_pin[0] ? old_pin : NULL);
            set_status("Couldn't switch to the previous build");
        } else {
            set_status("Reverting. Restarting...");
            /* Revert is an explicit safe-mode exit (see header):
             * without this the previous build booted cleanly
             * straight back onto the safe page. */
            if (picco_safemode_active()) picco_safemode_clear_counter();
            vTaskDelay(pdMS_TO_TICKS(800));
            esp_restart();
        }
    }
    s_st.running = false;
    picco_heavy_release(PICCO_HEAVY_OTA);
    atomic_store(&s_busy, false);
    picco_task_exit();
}

esp_err_t picco_update_revert_previous_start(void)
{
    if (usb_drive_blocks("revert")) return ESP_ERR_INVALID_STATE;
    return spawn(task_revert, "picco_revert", NULL);
}

esp_err_t picco_update_check_start(void) { return spawn(task_check, "picco_upd_chk", NULL); }
esp_err_t picco_update_install_start(bool quiet)
{
    if (usb_drive_blocks("install")) return ESP_ERR_INVALID_STATE;
    return spawn(task_install, "picco_upd", quiet ? (void *)1 : NULL);
}
esp_err_t picco_update_download_start(void) { return picco_update_install_start(false); }
void picco_update_get_status(picco_update_status_t *out)
{
    if (!out) return;
    /* Pure copy (ota_ready is refreshed by boot_check/do_check):
     * this runs on every render and must not touch flash. Clamp and
     * terminate everything: the update task writes s_st concurrently,
     * so a torn copy must still be safe to render. */
    *out = s_st;
    if (out->progress < 0) out->progress = 0;
    if (out->progress > 100) out->progress = 100;
    if (out->version_count < 0) out->version_count = 0;
    if (out->version_count > PICCO_UPDATE_VERSIONS_MAX)
        out->version_count = PICCO_UPDATE_VERSIONS_MAX;
    out->latest_version[sizeof(out->latest_version) - 1] = '\0';
    out->status[sizeof(out->status) - 1] = '\0';
    out->current_version[sizeof(out->current_version) - 1] = '\0';
    out->prev_version[sizeof(out->prev_version) - 1] = '\0';
    out->pin_version[sizeof(out->pin_version) - 1] = '\0';
    for (int i = 0; i < PICCO_UPDATE_VERSIONS_MAX; ++i) {
        out->versions[i].version[sizeof(out->versions[i].version) - 1] = '\0';
        out->versions[i].name[sizeof(out->versions[i].name) - 1] = '\0';
        out->versions[i].commit[sizeof(out->versions[i].commit) - 1] = '\0';
    }
}
