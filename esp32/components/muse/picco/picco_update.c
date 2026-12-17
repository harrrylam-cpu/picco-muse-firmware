/*
 * BOOX Picco — firmware update client. Written without a compiler available;
 * verify on first ESP-IDF build.
 */

#include "picco_update.h"
#include "picco_task.h"
#include "picco_hw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "picco_http.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "psa/crypto.h"
#include "nvs.h"

static const char *TAG = "picco.update";

#define STAGE_DIR "/sdcard/.picco_update"
#define STAGE_BIN STAGE_DIR "/picco-firmware.bin"
#define STAGE_PENDING STAGE_DIR "/pending.json"
#define MAX_IMAGE_BYTES (14 * 1024 * 1024)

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

/* Where this firmware's releases live; picco_update_set_repo() or
 * "update_repo" in picco_config.json can point elsewhere. */
#define PICCO_UPDATE_DEFAULT_REPO "harrrylam-cpu/picco-muse-firmware"

static void load_repo(void)
{
    if (s_repo[0]) return;
    nvs_handle_t h;
    if (nvs_open("picco", NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(s_repo);
        nvs_get_str(h, "update_repo", s_repo, &len);
        nvs_close(h);
    }
    if (!s_repo[0]) strlcpy(s_repo, PICCO_UPDATE_DEFAULT_REPO, sizeof(s_repo));
}

static int ver_part(const char **p)
{
    int v = atoi(*p);
    while (**p && **p != '.') (*p)++;
    if (**p == '.') (*p)++;
    return v;
}

/* >0 if a is newer than b; "1.2.3" style, non-numeric suffixes ignored. */
static int ver_cmp(const char *a, const char *b)
{
    for (int i = 0; i < 3; ++i) {
        int d = ver_part(&a) - ver_part(&b);
        if (d) return d;
    }
    return 0;
}

static char *http_get_text(const char *url, size_t max_len)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .max_redirection_count = 5,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return NULL;
    char *out = NULL;
    if (picco_http_open_follow(c) >= 0) {   /* follows GitHub's 302s to its CDN */
        if (esp_http_client_get_status_code(c) == 200) {
            out = (char *)malloc(max_len + 1);
            if (out) {
                int n = esp_http_client_read_response(c, out, (int)max_len);
                if (n <= 0) { free(out); out = NULL; }
                else out[n] = '\0';
            }
        }
    }
    esp_http_client_cleanup(c);
    return out;
}

static esp_err_t do_check(void)
{
    load_repo();
    if (!s_repo[0]) {
        set_status("Set update repo first");
        return ESP_ERR_INVALID_STATE;
    }
    char url[200];
    snprintf(url, sizeof(url), "https://github.com/%s/releases/latest/download/latest.json", s_repo);
    set_status("Checking for updates...");
    char *body = http_get_text(url, 2048);
    if (!body) {
        set_status("Update check failed (network?)");
        return ESP_FAIL;
    }
    cJSON *j = cJSON_Parse(body);
    free(body);
    if (!j) {
        set_status("Bad update manifest");
        return ESP_FAIL;
    }
    const cJSON *ver = cJSON_GetObjectItem(j, "version");
    const cJSON *u = cJSON_GetObjectItem(j, "url");
    const cJSON *sha = cJSON_GetObjectItem(j, "sha256");
    const cJSON *size = cJSON_GetObjectItem(j, "size");
    const cJSON *board = cJSON_GetObjectItem(j, "board");
    esp_err_t err = ESP_FAIL;
    if (cJSON_IsString(ver) && cJSON_IsString(u) && cJSON_IsString(sha) && cJSON_IsNumber(size) &&
        cJSON_IsString(board) && strcmp(board->valuestring, "boox-picco") == 0 &&
        strlen(sha->valuestring) == 64 && size->valuedouble > 0 && size->valuedouble <= MAX_IMAGE_BYTES &&
        strncmp(u->valuestring, "https://github.com/", 19) == 0) {
        strlcpy(s_st.latest_version, ver->valuestring, sizeof(s_st.latest_version));
        strlcpy(s_url, u->valuestring, sizeof(s_url));
        strlcpy(s_sha, sha->valuestring, sizeof(s_sha));
        s_size = (size_t)size->valuedouble;
        const esp_app_desc_t *d = esp_app_get_description();
        s_st.update_available = ver_cmp(s_st.latest_version, d->version) > 0;
        set_status(s_st.update_available ? "Update available" : "Firmware is up to date");
        err = ESP_OK;
    } else {
        set_status("Update manifest rejected");
    }
    cJSON_Delete(j);
    return err;
}

static esp_err_t do_download(void)
{
    if (!picco_sd_mounted()) {
        set_status("Insert microSD to update");
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_url[0] && do_check() != ESP_OK) return ESP_FAIL;
    if (!s_st.update_available) return ESP_OK;

    mkdir(STAGE_DIR, 0775);
    remove(STAGE_PENDING);
    s_st.staged = false;

    esp_http_client_config_t cfg = {
        .url = s_url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .max_redirection_count = 5, /* GitHub redirects to its CDN */
        .buffer_size = 4096,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    FILE *f = fopen(STAGE_BIN, "wb");
    if (!c || !f) {
        if (f) fclose(f);
        if (c) esp_http_client_cleanup(c);
        set_status("Cannot start download");
        return ESP_FAIL;
    }
    psa_crypto_init();
    psa_hash_operation_t sha = PSA_HASH_OPERATION_INIT;
    bool sha_ok = (psa_hash_setup(&sha, PSA_ALG_SHA_256) == PSA_SUCCESS);

    esp_err_t err = ESP_FAIL;
    if (picco_http_open_follow(c) >= 0) {   /* follows GitHub's 302s to its CDN */
        if (esp_http_client_get_status_code(c) == 200) {
            static uint8_t buf[4096];
            size_t total = 0;
            int n;
            set_status("Downloading update...");
            while ((n = esp_http_client_read(c, (char *)buf, sizeof(buf))) > 0) {
                total += (size_t)n;
                if (total > s_size) break;
                if (sha_ok) psa_hash_update(&sha, buf, (size_t)n);
                if (fwrite(buf, 1, (size_t)n, f) != (size_t)n) break;
            }
            if (total == s_size) err = ESP_OK;
        }
    }
    fclose(f);
    esp_http_client_cleanup(c);

    uint8_t digest[32] = {0};
    size_t dlen = 0;
    if (!sha_ok || psa_hash_finish(&sha, digest, sizeof(digest), &dlen) != PSA_SUCCESS || dlen != 32) {
        psa_hash_abort(&sha);
        err = ESP_FAIL;
    }

    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    if (err == ESP_OK && strcasecmp(hex, s_sha) != 0) err = ESP_ERR_INVALID_CRC;

    if (err != ESP_OK) {
        remove(STAGE_BIN);
        set_status(err == ESP_ERR_INVALID_CRC ? "Checksum mismatch - discarded" : "Download failed");
        return err;
    }
    FILE *p = fopen(STAGE_PENDING, "wb");
    if (p) {
        fprintf(p, "{\"version\":\"%s\",\"sha256\":\"%s\",\"size\":%u}\n", s_st.latest_version, s_sha, (unsigned)s_size);
        fclose(p);
    }
    s_st.staged = true;
    set_status("Update ready - tap Install");
    return ESP_OK;
}

static void task_check(void *arg)
{
    s_st.running = true;
    do_check();
    s_st.running = false;
    s_busy = false;
    picco_task_exit();
}

static void task_download(void *arg)
{
    s_st.running = true;
    do_download();
    s_st.running = false;
    s_busy = false;
    picco_task_exit();
}

static esp_err_t spawn(TaskFunction_t fn, const char *name)
{
    if (s_busy) return ESP_ERR_INVALID_STATE;
    s_busy = true;
    if (!picco_task_spawn(fn, name, 8192, NULL, 4)) {
        s_busy = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t picco_update_check_start(void) { return spawn(task_check, "picco_upd_chk"); }
esp_err_t picco_update_download_start(void) { return spawn(task_download, "picco_upd_dl"); }
void picco_update_get_status(picco_update_status_t *out) { if (out) *out = s_st; }

esp_err_t picco_update_apply(void)
{
    struct stat st;
    if (!s_st.staged || stat(STAGE_BIN, &st) != 0 || stat(STAGE_PENDING, &st) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Hand off to the recovery (factory/safeboot) partition, which must flash
     * /sdcard/.picco_update/picco-firmware.bin into ota_0 when pending.json exists.
     * UNVERIFIED: the vendor safeboot image may not implement this; see boox-picco.md. */
    const esp_partition_t *factory = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
    if (!factory) return ESP_ERR_NOT_FOUND;
    esp_err_t e = esp_ota_set_boot_partition(factory);
    if (e != ESP_OK) return e;
    esp_restart();
    return ESP_OK;
}
