/*
 * BOOX Picco — Google Drive & RSS Sync Client (via Google Apps Script Web App).
 */

#include "picco_sync.h"
#include "picco_hw.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "nvs.h"
#include "sdkconfig.h"

static const char *TAG = "picco.sync";

static char s_gas_url[256];
static char s_gas_token[128];
static picco_sync_status_t s_status;

static void set_status(const char *msg)
{
    strlcpy(s_status.status, msg ? msg : "", sizeof(s_status.status));
    ESP_LOGI(TAG, "sync: %s", s_status.status);
}

void picco_sync_load_config(void)
{
    /* 1. Try NVS first */
    nvs_handle_t h;
    if (nvs_open("picco", NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(s_gas_url);
        nvs_get_str(h, "gas_url", s_gas_url, &len);
        len = sizeof(s_gas_token);
        nvs_get_str(h, "gas_token", s_gas_token, &len);
        nvs_close(h);
    }

#ifdef CONFIG_PICCO_GAS_URL
    if (!s_gas_url[0]) strlcpy(s_gas_url, CONFIG_PICCO_GAS_URL, sizeof(s_gas_url));
#endif

    /* 2. Override from /sdcard/picco_config.json if present */
    FILE *f = fopen("/sdcard/picco_config.json", "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz > 0 && sz < 16384) {
        char *buf = (char *)malloc((size_t)sz + 1);
        if (buf) {
            if (fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
                buf[sz] = '\0';
                cJSON *root = cJSON_Parse(buf);
                if (root) {
                    cJSON *u = cJSON_GetObjectItem(root, "gas_url");
                    cJSON *t = cJSON_GetObjectItem(root, "gas_token");
                    cJSON *tz = cJSON_GetObjectItem(root, "ntp_tz");
                    if (cJSON_IsString(u) && u->valuestring[0]) {
                        strlcpy(s_gas_url, u->valuestring, sizeof(s_gas_url));
                    }
                    if (cJSON_IsString(t) && t->valuestring[0]) {
                        strlcpy(s_gas_token, t->valuestring, sizeof(s_gas_token));
                    }
                    if (cJSON_IsString(tz) && tz->valuestring[0]) {
                        setenv("TZ", tz->valuestring, 1);
                        tzset();
                    }
                    cJSON_Delete(root);
                }
            }
            free(buf);
        }
    }
    fclose(f);
}

esp_err_t picco_sync_set_credentials(const char *gas_url, const char *gas_token)
{
    if (gas_url) strlcpy(s_gas_url, gas_url, sizeof(s_gas_url));
    if (gas_token) strlcpy(s_gas_token, gas_token, sizeof(s_gas_token));
    nvs_handle_t h;
    esp_err_t err = nvs_open("picco", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_set_str(h, "gas_url", s_gas_url);
    nvs_set_str(h, "gas_token", s_gas_token);
    nvs_commit(h);
    nvs_close(h);
    return ESP_OK;
}

void picco_sync_get_credentials(char *gas_url, size_t url_cap, char *gas_token, size_t tok_cap)
{
    if (gas_url && url_cap) strlcpy(gas_url, s_gas_url, url_cap);
    if (gas_token && tok_cap) strlcpy(gas_token, s_gas_token, tok_cap);
}

void picco_sync_get_status(picco_sync_status_t *out)
{
    if (out) *out = s_status;
}

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
} http_buf_t;

static esp_err_t http_ev_handler(esp_http_client_event_t *evt)
{
    http_buf_t *b = (http_buf_t *)evt->user_data;
    if (!b) return ESP_OK;
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        if (b->len + evt->data_len + 1 > b->cap) {
            size_t new_cap = (b->cap ? b->cap * 2 : 8192);
            while (new_cap < b->len + evt->data_len + 1) new_cap *= 2;
            if (new_cap > 512 * 1024) return ESP_ERR_NO_MEM;
            char *nb = (char *)heap_caps_realloc(b->buf, new_cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!nb) return ESP_ERR_NO_MEM;
            b->buf = nb;
            b->cap = new_cap;
        }
        memcpy(b->buf + b->len, evt->data, evt->data_len);
        b->len += evt->data_len;
        b->buf[b->len] = '\0';
    }
    return ESP_OK;
}

static char *http_get_json(const char *url)
{
    http_buf_t body = {0};
    esp_http_client_config_t cfg = {
        .url = url,
        .event_handler = http_ev_handler,
        .user_data = &body,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .max_redirection_count = 5,
        .buffer_size = 4096,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) return NULL;
    esp_err_t err = esp_http_client_perform(cli);
    int code = esp_http_client_get_status_code(cli);
    esp_http_client_cleanup(cli);
    if (err != ESP_OK || code != 200) {
        free(body.buf);
        return NULL;
    }
    return body.buf;
}

static void ensure_parent_dirs(const char *full_path)
{
    char tmp[256];
    strlcpy(tmp, full_path, sizeof(tmp));
    for (char *p = tmp + 8; *p; ++p) {  /* skip "/sdcard/" */
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
}

static bool download_drive_file(const char *file_id, const char *rel_path)
{
    char local_path[256];
    snprintf(local_path, sizeof(local_path), "/sdcard/%s", rel_path);
    ensure_parent_dirs(local_path);

    FILE *f = fopen(local_path, "wb");
    if (!f) return false;

    size_t offset = 0;
    bool ok = true;
    const size_t chunk_sz = 32768;

    for (;;) {
        char url[512];
        snprintf(url, sizeof(url), "%s?action=download&id=%s&offset=%u&limit=%u&token=%s",
                 s_gas_url, file_id, (unsigned)offset, (unsigned)chunk_sz, s_gas_token);
        char *resp = http_get_json(url);
        if (!resp) {
            ok = false;
            break;
        }
        cJSON *root = cJSON_Parse(resp);
        free(resp);
        if (!root) {
            ok = false;
            break;
        }
        cJSON *j_ok = cJSON_GetObjectItem(root, "ok");
        cJSON *j_b64 = cJSON_GetObjectItem(root, "data_b64");
        cJSON *j_eof = cJSON_GetObjectItem(root, "eof");
        if (!cJSON_IsTrue(j_ok) || !cJSON_IsString(j_b64)) {
            cJSON_Delete(root);
            ok = false;
            break;
        }

        size_t b64_len = strlen(j_b64->valuestring);
        size_t dec_cap = (b64_len * 3) / 4 + 4;
        uint8_t *dec = (uint8_t *)heap_caps_malloc(dec_cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        size_t dec_len = 0;
        if (!dec || mbedtls_base64_decode(dec, dec_cap, &dec_len,
                                          (const unsigned char *)j_b64->valuestring, b64_len) != 0) {
            free(dec);
            cJSON_Delete(root);
            ok = false;
            break;
        }
        if (dec_len > 0) fwrite(dec, 1, dec_len, f);
        free(dec);
        offset += dec_len;

        bool eof = cJSON_IsTrue(j_eof) || dec_len == 0;
        cJSON_Delete(root);
        if (eof) break;
    }

    fclose(f);
    if (!ok) remove(local_path);
    return ok;
}

static void sync_task(void *arg)
{
    bool refresh_rss = (arg != NULL);
    picco_sync_load_config();

    if (!picco_sd_mounted()) {
        set_status("No microSD card");
        s_status.running = false;
        vTaskDelete(NULL);
        return;
    }
    if (!s_gas_url[0] || !s_gas_token[0]) {
        set_status("Set GAS URL & token in picco_config.json");
        s_status.running = false;
        vTaskDelete(NULL);
        return;
    }

    /* Opportunistically sync hardware RTC via NTP while Wi-Fi is active */
    picco_ntp_sync_now();

    set_status(refresh_rss ? "Refreshing RSS & fetching manifest..." : "Fetching Drive manifest...");
    char url[512];
    snprintf(url, sizeof(url), "%s?action=%s&token=%s",
             s_gas_url, refresh_rss ? "sync_news" : "manifest", s_gas_token);

    char *resp = http_get_json(url);
    if (!resp) {
        set_status("Sync failed: network/HTTPS error");
        s_status.running = false;
        vTaskDelete(NULL);
        return;
    }

    cJSON *root = cJSON_Parse(resp);
    free(resp);
    if (!root || !cJSON_IsTrue(cJSON_GetObjectItem(root, "ok"))) {
        set_status("Sync failed: unauthorized or bad JSON");
        if (root) cJSON_Delete(root);
        s_status.running = false;
        vTaskDelete(NULL);
        return;
    }

    cJSON *items = cJSON_GetObjectItem(root, "items");
    int count = cJSON_IsArray(items) ? cJSON_GetArraySize(items) : 0;
    s_status.total = count;
    s_status.downloaded = 0;

    for (int i = 0; i < count; ++i) {
        cJSON *it = cJSON_GetArrayItem(items, i);
        cJSON *j_id = cJSON_GetObjectItem(it, "id");
        cJSON *j_path = cJSON_GetObjectItem(it, "path");
        cJSON *j_size = cJSON_GetObjectItem(it, "size");
        if (!cJSON_IsString(j_id) || !cJSON_IsString(j_path)) continue;

        /* Skip files already on SD with matching size (fast delta sync) */
        char local_path[256];
        snprintf(local_path, sizeof(local_path), "/sdcard/%s", j_path->valuestring);
        struct stat st;
        if (stat(local_path, &st) == 0 && cJSON_IsNumber(j_size) && st.st_size == (off_t)j_size->valuedouble) {
            continue;
        }

        char msg[96];
        snprintf(msg, sizeof(msg), "Downloading (%d/%d)...", i + 1, count);
        set_status(msg);
        if (download_drive_file(j_id->valuestring, j_path->valuestring)) {
            s_status.downloaded++;
        }
    }

    cJSON_Delete(root);
    char done[96];
    snprintf(done, sizeof(done), "Synced %d new file(s) (%d total)", s_status.downloaded, s_status.total);
    set_status(done);
    s_status.running = false;
    vTaskDelete(NULL);
}

esp_err_t picco_sync_start(bool refresh_rss_first)
{
    if (s_status.running) return ESP_ERR_INVALID_STATE;
    s_status.running = true;
    s_status.downloaded = 0;
    s_status.total = 0;
    set_status("Starting sync...");
    if (xTaskCreate(sync_task, "picco_sync", 10240, refresh_rss_first ? (void *)1 : NULL, 3, NULL) != pdPASS) {
        s_status.running = false;
        set_status("Out of memory");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
