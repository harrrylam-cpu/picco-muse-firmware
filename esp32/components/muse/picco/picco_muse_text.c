/*
 * BOOX Picco — Text-First Muse Agent Client over Home Link's Noise Session.
 */

#include "picco_muse_text.h"
#include "picco_hw.h"
#include "muse_link.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "picco.muse";

static picco_muse_state_t s_state;
static SemaphoreHandle_t s_lock;
static char s_line_buf[1024];
static size_t s_line_len;

static void ensure_lock(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
}

static void save_reply_to_sd(const char *prompt, const char *reply)
{
    if (!picco_sd_mounted() || !reply || !reply[0]) return;
    time_t now = time(NULL);
    struct tm t = {0};
    localtime_r(&now, &t);
    char path[128];
    snprintf(path, sizeof(path), "/sdcard/muse/%04d%02d%02d_%02d%02d%02d.txt",
             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "Prompt: %s\n----------------------------------------\n\n%s\n", prompt, reply);
        fclose(f);
    }
}

static void parse_ndjson_line(const char *line)
{
    cJSON *root = cJSON_Parse(line);
    if (!root) return;
    cJSON *ev = cJSON_GetObjectItem(root, "event");
    cJSON *txt = cJSON_GetObjectItem(root, "display_text");
    if (!cJSON_IsString(txt)) txt = cJSON_GetObjectItem(root, "text");
    if (!cJSON_IsString(txt)) txt = cJSON_GetObjectItem(root, "content");

    if (cJSON_IsString(txt) && txt->valuestring[0]) {
        bool is_delta = cJSON_IsString(ev) && strcmp(ev->valuestring, "delta.text_append") == 0;
        if (is_delta) {
            size_t cur = strlen(s_state.reply);
            if (cur + 1 < sizeof(s_state.reply)) {
                strlcpy(s_state.reply + cur, txt->valuestring, sizeof(s_state.reply) - cur);
            }
        } else {
            strlcpy(s_state.reply, txt->valuestring, sizeof(s_state.reply));
        }
    }
    cJSON_Delete(root);
}

static void on_chat_chunk(void *ctx, int status, const uint8_t *data, size_t len, bool end)
{
    (void)ctx;
    ensure_lock();
    xSemaphoreTake(s_lock, portMAX_DELAY);

    if (status < 0 || (status >= 400 && status != 0)) {
        snprintf(s_state.status, sizeof(s_state.status), "Muse error (%d)", status);
        s_state.busy = false;
        xSemaphoreGive(s_lock);
        return;
    }

    for (size_t i = 0; i < len; ++i) {
        char c = (char)data[i];
        if (c == '\n') {
            s_line_buf[s_line_len] = '\0';
            if (s_line_len > 0) parse_ndjson_line(s_line_buf);
            s_line_len = 0;
        } else if (s_line_len + 1 < sizeof(s_line_buf)) {
            s_line_buf[s_line_len++] = c;
        }
    }

    if (end) {
        if (s_line_len > 0) {
            s_line_buf[s_line_len] = '\0';
            parse_ndjson_line(s_line_buf);
            s_line_len = 0;
        }
        strlcpy(s_state.status, s_state.reply[0] ? "Done" : "Sent to Muse", sizeof(s_state.status));
        s_state.busy = false;
        save_reply_to_sd(s_state.prompt, s_state.reply);
    }

    xSemaphoreGive(s_lock);
}

esp_err_t picco_muse_send_text(const char *prompt)
{
    if (!prompt || !prompt[0]) return ESP_ERR_INVALID_ARG;
    ensure_lock();

    if (!muse_link_req_ready()) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        strlcpy(s_state.status, "Pair with Muse app & connect Wi-Fi first", sizeof(s_state.status));
        s_state.connected = false;
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    strlcpy(s_state.prompt, prompt, sizeof(s_state.prompt));
    s_state.reply[0] = '\0';
    strlcpy(s_state.status, "Asking Muse...", sizeof(s_state.status));
    s_state.busy = true;
    s_state.connected = true;
    s_line_len = 0;
    xSemaphoreGive(s_lock);

    cJSON *body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, "text", prompt);
    cJSON_AddStringToObject(body, "source", "boox-picco");
    char *json = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (!json) return ESP_ERR_NO_MEM;

    static const char *const headers[] = {"Content-Type: application/json", NULL};
    int64_t req_id = muse_link_req_open("POST", "/chat/stream", headers, false, on_chat_chunk, NULL);
    if (req_id <= 0) {
        free(json);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_state.busy = false;
        strlcpy(s_state.status, "Failed to open Muse session", sizeof(s_state.status));
        xSemaphoreGive(s_lock);
        return ESP_FAIL;
    }

    bool sent = muse_link_req_send(req_id, json, strlen(json), true, 5000);
    free(json);
    if (!sent) {
        muse_link_req_cancel(req_id);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_state.busy = false;
        strlcpy(s_state.status, "Send timed out", sizeof(s_state.status));
        xSemaphoreGive(s_lock);
        return ESP_ERR_TIMEOUT;
    }

    ESP_LOGI(TAG, "Sent text prompt to Muse (%u bytes)", (unsigned)strlen(prompt));
    return ESP_OK;
}

void picco_muse_get_state(picco_muse_state_t *out)
{
    if (!out) return;
    ensure_lock();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_state;
    out->connected = muse_link_req_ready();
    xSemaphoreGive(s_lock);
}
