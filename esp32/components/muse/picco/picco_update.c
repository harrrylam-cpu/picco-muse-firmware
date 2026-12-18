/*
 * BOOX Picco: over-the-air firmware updates (see picco_update.h).
 */
#include "picco_update.h"
#include "picco_task.h"
#include "picco_http.h"
#include "muse_state.h"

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
static picco_update_status_t s_st;
static volatile bool s_busy;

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
    int op;   /* 0 begin, 1 write, 2 end, 3 abort, 4 set boot */
} ota_call_t;

static void ota_call_cb(void *arg)
{
    ota_call_t *c = (ota_call_t *)arg;
    switch (c->op) {
    case 0: c->err = esp_ota_begin(c->part, OTA_WITH_SEQUENTIAL_WRITES, &c->h); break;
    case 1: c->err = esp_ota_write(c->h, c->data, c->len); break;
    case 2: c->err = esp_ota_end(c->h); break;
    case 3: c->err = esp_ota_abort(c->h); break;
    case 4: c->err = esp_ota_set_boot_partition(c->part); break;
    }
}

static esp_err_t ota_op(ota_call_t *c, int op)
{
    c->op = op;
    picco_on_internal_stack(ota_call_cb, c);
    return c->err;
}

/* ─── Trial boots and rollback (NVS "picco_ota") ──────────────────────────── */

static void nvs_trial_set(uint8_t boots, const char *prev_label)
{
    nvs_handle_t h;
    if (nvs_open("picco_ota", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, "trial", boots);
    if (prev_label) nvs_set_str(h, "prev", prev_label);
    nvs_commit(h);
    nvs_close(h);
}

typedef struct { uint8_t boots; const char *prev; } trial_arg_t;
static void trial_cb(void *a) { trial_arg_t *t = (trial_arg_t *)a; nvs_trial_set(t->boots, t->prev); }

static bool s_on_trial;

void picco_update_boot_check(void)
{
    /* Look the partitions up once here (UI task): the first lookup reads the
     * table from flash, which a PSRAM-stack update task must never do. */
    (void)esp_ota_get_running_partition();
    (void)esp_ota_get_next_update_partition(NULL);
    nvs_handle_t h;
    uint8_t boots = 0;
    char prev[17] = {0};
    if (nvs_open("picco_ota", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "trial", &boots);
        size_t len = sizeof(prev);
        nvs_get_str(h, "prev", prev, &len);
        nvs_close(h);
    }
    if (!boots) return;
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
        nvs_trial_set(0, NULL);
        if (p && p != esp_ota_get_running_partition() && esp_ota_set_boot_partition(p) == ESP_OK) esp_restart();
        return;
    }
    nvs_trial_set((uint8_t)(boots + 1), NULL);
    s_on_trial = true;
    ESP_LOGW(TAG, "new firmware on trial, start-up %d of %d", boots, TRIAL_MAX_BOOTS);
}

void picco_update_mark_healthy(void)
{
    if (!s_on_trial) return;
    s_on_trial = false;
    trial_arg_t t = {0, NULL};
    picco_on_internal_stack(trial_cb, &t);
    ESP_LOGI(TAG, "new firmware works: trial over");
}

/* ─── Checking ────────────────────────────────────────────────────────────── */

static void load_repo(void)
{
    if (s_repo[0]) return;
    nvs_handle_t h;
    if (nvs_open("picco", NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(s_repo);
        nvs_get_str(h, "update_repo", s_repo, &len);
        nvs_close(h);
    }
    if (!s_repo[0]) strlcpy(s_repo, DEFAULT_REPO, sizeof(s_repo));
}

esp_err_t picco_update_set_repo(const char *owner_repo)
{
    if (!owner_repo || !strchr(owner_repo, '/')) return ESP_ERR_INVALID_ARG;
    strlcpy(s_repo, owner_repo, sizeof(s_repo));
    nvs_handle_t h;
    esp_err_t e = nvs_open("picco", NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    nvs_set_str(h, "update_repo", s_repo);
    nvs_commit(h);
    nvs_close(h);
    return ESP_OK;
}

static bool ota_ready(void)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    return next && run && next != run && next->size >= 3 * 1024 * 1024;
}

/* Same build? CI versions end in ".<sha7>", builds from a PC in "+g<sha>". */
static bool same_build(const char *latest, const char *running)
{
    if (strcmp(latest, running) == 0) return true;
    const char *dot = strrchr(latest, '.');
    if (dot && strlen(dot + 1) >= 7) {
        char sha7[8];
        strlcpy(sha7, dot + 1, sizeof(sha7));
        return strstr(running, sha7) != NULL;
    }
    return false;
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
        out = (char *)malloc(max_len + 1);
        if (out) {
            int n = esp_http_client_read_response(c, out, (int)max_len);
            if (n <= 0) { free(out); out = NULL; }
            else out[n] = '\0';
        }
    }
    esp_http_client_cleanup(c);
    return out;
}

static void load_repo_cb(void *arg) { (void)arg; load_repo(); }

static esp_err_t do_check(void)
{
    picco_on_internal_stack(load_repo_cb, NULL);   /* an NVS read is a flash read */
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
    const cJSON *ver = j ? cJSON_GetObjectItem(j, "version") : NULL;
    const cJSON *u = j ? cJSON_GetObjectItem(j, "url") : NULL;
    const cJSON *sha = j ? cJSON_GetObjectItem(j, "sha256") : NULL;
    const cJSON *size = j ? cJSON_GetObjectItem(j, "size") : NULL;
    const cJSON *board = j ? cJSON_GetObjectItem(j, "board") : NULL;
    esp_err_t err = ESP_FAIL;
    if (cJSON_IsString(ver) && cJSON_IsString(u) && cJSON_IsString(sha) && cJSON_IsNumber(size) &&
        cJSON_IsString(board) && strcmp(board->valuestring, "boox-picco") == 0 &&
        strlen(sha->valuestring) == 64 && size->valuedouble > 0 && size->valuedouble <= MAX_IMAGE_BYTES &&
        strncmp(u->valuestring, "https://github.com/", 19) == 0) {
        strlcpy(s_st.latest_version, ver->valuestring, sizeof(s_st.latest_version));
        strlcpy(s_url, u->valuestring, sizeof(s_url));
        strlcpy(s_sha, sha->valuestring, sizeof(s_sha));
        s_size = (size_t)size->valuedouble;
        s_st.update_available = !same_build(s_st.latest_version, esp_app_get_description()->version);
        if (!s_st.update_available) set_status("Up to date");
        else if (!s_st.ota_ready) set_status("New build out. Flash the two-slot table once to update over Wi-Fi");
        else set_status("Update available: press to install");
        err = ESP_OK;
    } else {
        set_status("Update info looks wrong; skipped");
    }
    cJSON_Delete(j);
    return err;
}

/* ─── Installing ──────────────────────────────────────────────────────────── */

static esp_err_t do_install(bool quiet)
{
    if (do_check() != ESP_OK) return ESP_FAIL;
    if (!s_st.update_available) return ESP_OK;
    if (!s_st.ota_ready) return ESP_ERR_NOT_SUPPORTED;
    /* Never start an install on a nearly-flat battery: a brownout mid-write
     * is the classic way to brick a device. USB power always passes. */
    muse_power_t pw = muse_state_power();
    if (!pw.usb && pw.battery_pct >= 0 && pw.battery_pct < 30) {
        set_status("Update waiting for charge (30%+)");
        ESP_LOGW(TAG, "deferring update: battery %d%%", pw.battery_pct);
        return ESP_ERR_INVALID_STATE;
    }

    const esp_partition_t *run = esp_ota_get_running_partition();
    ota_call_t oc = {.part = esp_ota_get_next_update_partition(NULL)};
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
    if (picco_http_open_follow(c) != 200) {
        esp_http_client_cleanup(c);
        free(buf);
        set_status("Download failed (Wi-Fi?)");
        return ESP_FAIL;
    }
    set_status("Preparing the spare slot...");
    if (ota_op(&oc, 0) != ESP_OK) {
        esp_http_client_cleanup(c);
        free(buf);
        set_status("Couldn't prepare the spare slot");
        return ESP_FAIL;
    }
    psa_crypto_init();
    psa_hash_operation_t sha = PSA_HASH_OPERATION_INIT;
    bool sha_ok = psa_hash_setup(&sha, PSA_ALG_SHA_256) == PSA_SUCCESS;
    size_t total = 0;
    esp_err_t err = ESP_OK;
    int n;
    set_status("Downloading the update...");
    while ((n = esp_http_client_read(c, (char *)buf, 4096)) > 0) {
        total += (size_t)n;
        if (total > s_size) { err = ESP_ERR_INVALID_SIZE; break; }
        if (sha_ok) psa_hash_update(&sha, buf, (size_t)n);
        oc.data = buf;
        oc.len = (size_t)n;
        if (ota_op(&oc, 1) != ESP_OK) { err = oc.err; break; }
        s_st.progress = (int)(total * 100 / s_size);
    }
    esp_http_client_cleanup(c);
    free(buf);
    if (err == ESP_OK && total != s_size) err = ESP_ERR_INVALID_SIZE;

    uint8_t digest[32] = {0};
    size_t dlen = 0;
    if (!sha_ok || psa_hash_finish(&sha, digest, sizeof(digest), &dlen) != PSA_SUCCESS || dlen != 32) {
        psa_hash_abort(&sha);
        if (err == ESP_OK) err = ESP_FAIL;
    }
    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    if (err == ESP_OK && strcasecmp(hex, s_sha) != 0) err = ESP_ERR_INVALID_CRC;

    if (err != ESP_OK) {
        ota_op(&oc, 3);
        set_status(err == ESP_ERR_INVALID_CRC ? "Update damaged in transit; discarded" : "Download failed; nothing changed");
        return err;
    }
    if (ota_op(&oc, 2) != ESP_OK) {   /* checks the image and its signature */
        set_status("Update didn't pass its checks; nothing changed");
        return ESP_FAIL;
    }
    trial_arg_t t = {1, run->label};
    picco_on_internal_stack(trial_cb, &t);
    if (ota_op(&oc, 4) != ESP_OK) {
        t.boots = 0;
        picco_on_internal_stack(trial_cb, &t);
        set_status("Couldn't switch to the update");
        return ESP_FAIL;
    }
    set_status("Installed. Restarting...");
    vTaskDelay(pdMS_TO_TICKS(800));
    if (quiet) {   /* come back as a timer wake: sleep screen, not Home */
        esp_sleep_enable_timer_wakeup(1000000);
        esp_deep_sleep_start();
    }
    esp_restart();
    return ESP_OK;
}

esp_err_t picco_update_install_blocking(bool quiet)
{
    s_st.running = true;
    s_st.progress = 0;
    esp_err_t e = do_install(quiet);
    s_st.running = false;
    return e;
}

static void task_check(void *arg)
{
    (void)arg;
    s_st.running = true;
    do_check();
    s_st.running = false;
    s_busy = false;
    picco_task_exit();
}

static void task_install(void *arg)
{
    picco_update_install_blocking(arg != NULL);
    s_busy = false;
    picco_task_exit();
}

static esp_err_t spawn(TaskFunction_t fn, const char *name, void *arg)
{
    if (s_busy) return ESP_ERR_INVALID_STATE;
    s_busy = true;
    if (!picco_task_spawn(fn, name, 8192, arg, 4)) {
        s_busy = false;
        set_status("Out of memory");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t picco_update_check_start(void) { return spawn(task_check, "picco_upd_chk", NULL); }
esp_err_t picco_update_install_start(bool quiet) { return spawn(task_install, "picco_upd", quiet ? (void *)1 : NULL); }
esp_err_t picco_update_download_start(void) { return picco_update_install_start(false); }
void picco_update_get_status(picco_update_status_t *out)
{
    if (!out) return;
    s_st.ota_ready = ota_ready();
    *out = s_st;
}
