/*
 * BOOX Picco — Google Drive sync client (via Google Apps Script Web App).
 * RSS retired 2026-12-19 (Harry: Dash News replaces it): sync never
 * asks the script to fetch feeds; it only downloads Drive files.
 */

#include "picco_sync.h"
#include "picco_newsread.h"
#include "picco_task.h"
#include "picco_logs.h"
#include "picco_hw.h"
#include "picco_sources.h"
#include "picco_libindex.h"
#include "picco_focus.h"
#include "picco_heavy.h"
#include "picco_sync_parse.h"
#include "picco_clock.h"
#include "picco_fav.h"
#include "picco_upload.h"
#include "picco_store_text.h" /* picco_store_swap_in */
#include "esp_timer.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#include <time.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "picco_http.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "nvs.h"
#include "sdkconfig.h"
#include <stdatomic.h>

static const char *TAG = "picco.sync";

static char s_gas_url[256];
static char s_gas_token[128];
static picco_sync_status_t s_status;
static bool s_manual;   /* tapped Sync: manifest must be realtime */
static _Atomic bool s_start_busy; /* one starter at a time (UI tick + quiet wake) */
static volatile bool s_cancel;   /* Harry tapped Stop sync */
static volatile bool s_finishing; /* in finish(): Stop no longer applies */
static volatile bool s_pause_req;    /* dash wants the heavy slot */
static char s_item_prefix[192];      /* item-only download filter, "" = full */
static volatile bool s_paused;       /* parked for dash, TLS closed */
static volatile int s_last_http_code;  /* for give-up reasons */
static volatile int s_last_http_err;   /* esp_err_t of last fetch */
static volatile bool s_last_http_too_big;
static bool s_dl_abort;                /* consecutive download failures */
static int s_dl_fail_streak;
static bool s_dl_http_attempted;       /* last download reached HTTP */
static bool s_dl_local_systemic;       /* last download failed writing */
static int s_dl_failed_any;            /* failures this sync, for the finish line */
static bool s_dl_index_incomplete;     /* a failure left an item unprovable */

/* Backoff that Stop interrupts immediately (100 ms slices). */
static bool wait_cancel(int ms)
{
    for (int waited = 0; waited < ms && !s_cancel; waited += 100)
        vTaskDelay(pdMS_TO_TICKS(100));
    return s_cancel;
}

static void set_status(const char *msg)
{
    strlcpy(s_status.status, msg ? msg : "", sizeof(s_status.status));
    ESP_LOGI(TAG, "sync: %s", s_status.status);
}

static bool swap_in(const char *tmp, const char *dest);   /* defined below */

/* Crash mid-swap parks the only copy in .bak (main renamed aside,
 * tmp never landed): put it back before reading, or the state it
 * carried — sync key, synced list, size index — is silently lost
 * and the next write overwrites the evidence. */
static void state_restore_bak(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0) return;
    char bak[288];
    if (snprintf(bak, sizeof(bak), "%s.bak", path) >= (int)sizeof(bak))
        return;
    /* Only a regular file is a parked copy: a folder that happens
     * to carry the .bak name must not be renamed into place as
     * the state file (every later read/write then fails). */
    if (stat(bak, &st) != 0 || !S_ISREG(st.st_mode)) return;
    if (rename(bak, path) == 0)
        ESP_LOGW(TAG, "restored %s from its .bak (crash mid-swap?)", path);
}

/* A copy of the sync key on the card: a Muse setup reset wipes the owner's data in
 * NVS (Wi-Fi, and the key with it), and the card brings the key back. */
#define KEY_BACKUP "/sdcard/.picco_state/sync_key.json"
static void key_backup_restore(void)
{
    if (!picco_sd_mounted()) return;
    state_restore_bak(KEY_BACKUP);
    char *buf = (char *)heap_caps_calloc(1, 1024, MALLOC_CAP_SPIRAM);
    if (!buf) return;
    FILE *f = fopen(KEY_BACKUP, "rb");
    if (f) {
        size_t got = fread(buf, 1, 1023, f);
        if (got == 1023 && !feof(f)) buf[0] = '\0';   /* torn/oversize: not a key */
        fclose(f);
    }
    cJSON *r = buf[0] ? cJSON_Parse(buf) : NULL;
    const cJSON *u = r ? cJSON_GetObjectItem(r, "gas_url") : NULL;
    const cJSON *t = r ? cJSON_GetObjectItem(r, "gas_token") : NULL;
    /* Over-long values would truncate into a wrong URL/token on
     * restore: treat them as no backup instead of half a key. */
    bool have = cJSON_IsString(u) && cJSON_IsString(t) &&
                u->valuestring[0] && t->valuestring[0] &&
                strlen(u->valuestring) < sizeof(s_gas_url) &&
                strlen(t->valuestring) < sizeof(s_gas_token);
    if (s_gas_url[0] && s_gas_token[0]) {
        /* Keep the copy current. tmp+swap, never truncate in place:
         * a crash mid-write must not lose the only key backup. */
        if (!have || strcmp(u->valuestring, s_gas_url) != 0 || strcmp(t->valuestring, s_gas_token) != 0) {
            mkdir("/sdcard/.picco_state", 0775);
            f = fopen(KEY_BACKUP ".tmp", "wb");
            if (f) {
                cJSON *o = cJSON_CreateObject();
                cJSON_AddStringToObject(o, "gas_url", s_gas_url);
                cJSON_AddStringToObject(o, "gas_token", s_gas_token);
                char *js = cJSON_PrintUnformatted(o);
                bool ok = js && fputs(js, f) >= 0;
                if (js) cJSON_free(js);
                cJSON_Delete(o);
                if (fclose(f) != 0) ok = false;
                if (ok) swap_in(KEY_BACKUP ".tmp", KEY_BACKUP);
                else remove(KEY_BACKUP ".tmp");
            }
        }
    } else if (have) {
        /* NVS lost it (a Muse reset): take it back from the card, and keep it in NVS again. */
        if (!s_gas_url[0] && cJSON_IsString(u)) strlcpy(s_gas_url, u->valuestring, sizeof(s_gas_url));
        if (!s_gas_token[0]) strlcpy(s_gas_token, t->valuestring, sizeof(s_gas_token));
        ESP_LOGI(TAG, "sync key restored from the card");
        nvs_handle_t wh;
        if (picco_flash_safe_here() && nvs_open("picco", NVS_READWRITE, &wh) == ESP_OK) {
            nvs_set_str(wh, "gas_url", s_gas_url);
            nvs_set_str(wh, "gas_token", s_gas_token);
            nvs_commit(wh);
            nvs_close(wh);
        }
    }
    cJSON_Delete(r);
    free(buf);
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
#ifdef CONFIG_PICCO_SYNC_TOKEN
    /* Personal build: the shared key is built in, so no sign-in is needed. Keep
     * it in NVS too, so a later generic (cloud) build still has it: flashing the
     * app slot leaves NVS alone. Runs on the UI task, where NVS writes are safe. */
    if (!s_gas_token[0] && CONFIG_PICCO_SYNC_TOKEN[0]) {
        strlcpy(s_gas_token, CONFIG_PICCO_SYNC_TOKEN, sizeof(s_gas_token));
        nvs_handle_t wh;
        if (picco_flash_safe_here() && nvs_open("picco", NVS_READWRITE, &wh) == ESP_OK) {
            nvs_set_str(wh, "gas_token", s_gas_token);
            nvs_commit(wh);
            nvs_close(wh);
        }
    }
#endif

    /* 2. Override from /sdcard/picco_config.json if present */
    FILE *f = fopen("/sdcard/picco_config.json", "rb");
    if (!f) {
        key_backup_restore();
        return;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz > 0 && sz < 16384) {
        char *buf = (char *)heap_caps_malloc((size_t)sz + 1,
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (buf) {
            if (fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
                buf[sz] = '\0';
                cJSON *root = cJSON_Parse(buf);
                if (root) {
                    cJSON *u = cJSON_GetObjectItem(root, "gas_url");
                    cJSON *t = cJSON_GetObjectItem(root, "gas_token");
                    cJSON *tz = cJSON_GetObjectItem(root, "ntp_tz");
                    if (cJSON_IsString(u) && u->valuestring[0] &&
                        strlen(u->valuestring) < sizeof(s_gas_url)) {
                        strlcpy(s_gas_url, u->valuestring, sizeof(s_gas_url));
                    }
                    if (cJSON_IsString(t) && t->valuestring[0] &&
                        strlen(t->valuestring) < sizeof(s_gas_token)) {
                        strlcpy(s_gas_token, t->valuestring, sizeof(s_gas_token));
                    }
                    if (cJSON_IsString(tz) && tz->valuestring[0] &&
                        strlen(tz->valuestring) < 64) {
                        /* POSIX form only: newlib has no tzdata, so an
                         * IANA name ("America/Vancouver") or garbage
                         * parses as a zero-offset zone and silently
                         * shifts the clock. Keep PCT7 and say so. */
                        if (picco_tz_valid(tz->valuestring)) {
                            setenv("TZ", tz->valuestring, 1);
                            tzset();
                        } else {
                            ESP_LOGW(TAG, "ntp_tz \"%s\" is not a POSIX TZ "
                                          "string; keeping PCT7",
                                     tz->valuestring);
                        }
                    }
                    cJSON_Delete(root);
                }
            }
            free(buf);
        }
    }
    fclose(f);
    key_backup_restore();
}

esp_err_t picco_sync_set_credentials(const char *gas_url, const char *gas_token)
{
    /* Reject rather than store a truncated URL/token that can never
     * authenticate and looks like a server refusal. */
    if ((gas_url && strlen(gas_url) >= sizeof(s_gas_url)) ||
        (gas_token && strlen(gas_token) >= sizeof(s_gas_token)))
        return ESP_ERR_INVALID_ARG;
    if (gas_url) strlcpy(s_gas_url, gas_url, sizeof(s_gas_url));
    if (gas_token) strlcpy(s_gas_token, gas_token, sizeof(s_gas_token));
    nvs_handle_t h;
    esp_err_t err = nvs_open("picco", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    /* Checked, short-circuit: a partial save never commits, and the
     * caller can say "linked for now" instead of claiming it stuck.
     * RAM keeps the new values either way (this boot still works). */
    err = nvs_set_str(h, "gas_url", s_gas_url);
    if (err == ESP_OK) err = nvs_set_str(h, "gas_token", s_gas_token);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) return err;
    key_backup_restore();   /* and the copy on the card */
    return ESP_OK;
}

void picco_sync_get_credentials(char *gas_url, size_t url_cap, char *gas_token, size_t tok_cap)
{
    if (gas_url && url_cap) strlcpy(gas_url, s_gas_url, url_cap);
    if (gas_token && tok_cap) strlcpy(gas_token, s_gas_token, tok_cap);
}

void picco_sync_get_status(picco_sync_status_t *out)
{
    if (!out) return;
    *out = s_status;
    /* The sync task writes this while the UI copies it: a torn
     * copy must still print and divide safely. */
    picco_sync_status_sane(&out->downloaded, &out->total, &out->done,
                           &out->eta_s, &out->rate_x10,
                           out->status, sizeof(out->status));
}

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    int64_t deadline_us;   /* wall-clock: per-op timeout alone lets a
                            * 10 B/s trickle hold the heavy slot for
                            * hours (size cap bounds bytes, not time) */
    bool timed_out;
    bool too_big;
} http_buf_t;

/* Deadline from the caller's per-op timeout: enough for a slow but
 * real transfer, bounded against a trickle. */
static int64_t http_deadline_us(int timeout_ms)
{
    int64_t ms = (timeout_ms > 0 ? timeout_ms : 20000) + 45000;
    if (ms > 180000) ms = 180000;
    return esp_timer_get_time() + ms * 1000;
}

static esp_err_t http_ev_handler(esp_http_client_event_t *evt)
{
    /* Stop aborts the transfer at the next event instead of waiting
     * out a 90-180 s timeout (Harry: "stopping but keeps retrying").
     * Only while this sync runs: s_cancel used to stay set after a
     * stopped sync and abort every later Reddit/sources fetch (they
     * share picco_http_get) until the next sync started. */
    if (s_cancel && s_status.running) return ESP_FAIL;
    http_buf_t *b = (http_buf_t *)evt->user_data;
    if (!b) return ESP_OK;
    if (b->deadline_us && esp_timer_get_time() > b->deadline_us) {
        b->timed_out = true;
        return ESP_ERR_TIMEOUT;
    }
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0 && !picco_http_is_redirect(evt->client)) {
        if (!picco_http_body_feasible(b->len, (size_t)evt->data_len)) {
            b->too_big = true;
            return ESP_ERR_INVALID_SIZE;
        }
        if (b->len + evt->data_len + 1 > b->cap) {
            size_t new_cap = (b->cap ? b->cap * 2 : 8192);
            while (new_cap < b->len + evt->data_len + 1) new_cap *= 2;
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

char *picco_http_get_deadline(const char *url, int timeout_ms,
                              int64_t deadline_cap_us)
{
    s_last_http_code = 0;   /* a failure reason must be this fetch's */
    s_last_http_err = 0;
    s_last_http_too_big = false;
    if (!url || !url[0]) return NULL;
    http_buf_t body = {0};
    body.deadline_us = http_deadline_us(timeout_ms);
    if (deadline_cap_us && deadline_cap_us < body.deadline_us)
        body.deadline_us = deadline_cap_us;
    if (esp_timer_get_time() > body.deadline_us) return NULL;
    esp_http_client_config_t cfg = {
        .url = url,
        .event_handler = http_ev_handler,
        .user_data = &body,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = timeout_ms > 0 ? timeout_ms : 20000,
        .max_redirection_count = 5,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) return NULL;
    esp_err_t err = esp_http_client_perform(cli);
    int code = esp_http_client_get_status_code(cli);
    s_last_http_code = code;
    s_last_http_err = (int)err;
    s_last_http_too_big = body.too_big;
    esp_http_client_cleanup(cli);
    if (err != ESP_OK || code != 200) {
        ESP_LOGW(TAG, "GET failed: %s, HTTP %d", esp_err_to_name(err), code);
        free(body.buf);
        return NULL;
    }
    if (!body.buf) {   /* 200 with no body is an answer, not a failure */
        body.buf = (char *)heap_caps_calloc(1, 1, MALLOC_CAP_SPIRAM);
    }
    return body.buf;
}

char *picco_http_get(const char *url, int timeout_ms)
{
    return picco_http_get_deadline(url, timeout_ms, 0);
}

/* Keep-alive client reused across download chunks (sync task only):
 * a fresh TLS handshake per 256 KB chunk was the sync crawl — Apps
 * Script redirects to googleusercontent, and reusing the handle lets
 * esp_http_client keep that connection where the host matches.
 * Any failure destroys the handle, so the caller's retry is fresh. */
static esp_http_client_handle_t s_dl_cli;
static http_buf_t s_dl_body;

static char *http_get_reuse(const char *url, int timeout_ms)
{
    s_last_http_code = 0;
    s_last_http_err = 0;
    s_last_http_too_big = false;
    s_dl_body.len = 0;
    s_dl_body.timed_out = false;
    s_dl_body.too_big = false;
    s_dl_body.deadline_us = http_deadline_us(timeout_ms);
    if (s_dl_body.buf) s_dl_body.buf[0] = '\0';
    if (!s_dl_cli) {
        esp_http_client_config_t cfg = {
            .url = url,
            .event_handler = http_ev_handler,
            .user_data = &s_dl_body,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .timeout_ms = timeout_ms > 0 ? timeout_ms : 60000,
            .max_redirection_count = 5,
            .buffer_size = 8192,
            .buffer_size_tx = 2048,
            .keep_alive_enable = true,
            .keep_alive_idle = 30,
            .keep_alive_interval = 10,
            .keep_alive_count = 3,
        };
        s_dl_cli = esp_http_client_init(&cfg);
        if (!s_dl_cli) return NULL;
    } else if (esp_http_client_set_url(s_dl_cli, url) != ESP_OK) {
        esp_http_client_cleanup(s_dl_cli);
        s_dl_cli = NULL;
        return NULL;
    }
    esp_err_t err = esp_http_client_perform(s_dl_cli);
    int code = esp_http_client_get_status_code(s_dl_cli);
    s_last_http_code = code;
    s_last_http_err = (int)err;
    s_last_http_too_big = s_dl_body.too_big;
    if (err != ESP_OK || code != 200) {
        ESP_LOGW(TAG, "chunk GET failed: %s, HTTP %d (fresh client next)",
                 esp_err_to_name(err), code);
        esp_http_client_cleanup(s_dl_cli);
        s_dl_cli = NULL;
        return NULL;
    }
    if (!s_dl_body.buf)   /* empty 200: parse fails the file, no smaller retry */
        s_dl_body.buf = (char *)heap_caps_calloc(1, 1, MALLOC_CAP_SPIRAM);
    /* Hand the buffer to the caller; the next chunk reallocates. */
    char *out = s_dl_body.buf;
    s_dl_body.buf = NULL;
    s_dl_body.len = s_dl_body.cap = 0;
    return out;
}

static void http_reuse_close(void)
{
    if (s_dl_cli) esp_http_client_cleanup(s_dl_cli);
    s_dl_cli = NULL;
    free(s_dl_body.buf);
    s_dl_body.buf = NULL;
    s_dl_body.len = s_dl_body.cap = 0;
}

/* Park for a live dash turn: close the TLS connection (frees its
 * DMA/internal buffers for link.register) and wait between
 * items/chunks until dash hands the heavy slot back. Stop still
 * works while parked. */
static void sync_pause_point(void)
{
    if (!s_pause_req || s_cancel) return;
    http_reuse_close();
    set_status("Sync paused for dash...");
    s_paused = true;
    while (s_pause_req && !s_cancel) vTaskDelay(pdMS_TO_TICKS(100));
    s_paused = false;
    if (!s_cancel) set_status("Sync resuming...");
}

void picco_sync_pause_for_dash(bool pause)
{
    if (s_status.running) s_pause_req = pause;
    else if (!pause) s_pause_req = false;
}
bool picco_sync_paused_for_dash(void) { return s_paused; }

static char *http_get_json(const char *url)
{
    return picco_http_get(url, 20000);
}

/* <gas>?action=<action>&token=<encoded><extra> in PSRAM, or NULL.
 * The token is percent-encoded and the separator follows any query
 * the stored URL already carries: a raw '&'/'#' in the token or a
 * second '?' would split the query and refuse every request. */
static char *gas_url_build(const char *action, const char *extra)
{
    if (!picco_sync_gas_url_ok(s_gas_url) || !s_gas_token[0] ||
        !picco_sync_action_ok(action))
        return NULL;
    char enc[sizeof(s_gas_token) * 3];
    if (!picco_sync_url_encode(s_gas_token, enc, sizeof(enc))) return NULL;
    size_t cap = strlen(s_gas_url) + strlen(enc) +
                 (extra ? strlen(extra) : 0) + 64;
    char *url = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!url) return NULL;
    snprintf(url, cap, "%s%caction=%s&token=%s%s", s_gas_url,
             picco_sync_gas_sep(s_gas_url), action, enc, extra ? extra : "");
    return url;
}

char *picco_gas_get_deadline(const char *action, const char *extra,
                             int timeout_ms, int64_t deadline_us)
{
    char *url = gas_url_build(action, extra);
    if (!url) return NULL;
    char *resp = picco_http_get_deadline(url, timeout_ms, deadline_us);
    free(url);
    return resp;
}

char *picco_gas_get(const char *action, const char *extra, int timeout_ms)
{
    return picco_gas_get_deadline(action, extra, timeout_ms, 0);
}

bool picco_sync_configured(void)
{
    return picco_sync_gas_url_ok(s_gas_url) && s_gas_token[0];
}

uint32_t picco_sync_last_time(void)
{
    uint32_t t = 0;
    nvs_handle_t h;
    if (nvs_open("picco", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u32(h, "last_sync", &t);
        nvs_close(h);
    }
    return t;
}

static void sizes_free(void);
static void note_sync_time_cb(void *arg);
static void note_sync_time(void) { (void)picco_on_internal_stack(note_sync_time_cb, NULL); }   /* NVS = flash */

static void note_sync_time_cb(void *arg)
{
    (void)arg;
    time_t now = time(NULL);
    if (now < 1700000000) return;   /* the clock isn't set yet */
    nvs_handle_t h;
    if (nvs_open("picco", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u32(h, "last_sync", (uint32_t)now);
        nvs_commit(h);
        nvs_close(h);
    }
}

static void seen_free(void);   /* defined with the mirror list below */

/* End of a sync task: the status line, the result, then the task goes. */
static void finish(bool ok, const char *msg)
{
    s_finishing = true;   /* a Stop tap now must not overwrite the result */
    http_reuse_close();   /* don't hold a TLS connection between syncs */
    /* Stopped while parked for dash: dash owns the heavy slot and
     * will transfer it back to SYNC when the turn ends. Exiting
     * now would leak the slot to a dead sync (nothing could ever
     * claim it again) and the log upload below would overlap the
     * dash turn. Wait for the hand-back; dash unparks us after
     * transferring, which clears s_pause_req. */
    while (s_pause_req && picco_heavy_owner() == PICCO_HEAVY_DASH)
        vTaskDelay(pdMS_TO_TICKS(100));
    s_pause_req = false;
    s_paused = false;
    seen_free();
    sizes_free();
    set_status(msg);
    /* Log upload is a TLS POST: keep the heavy slot until it is done so
     * dash/cards/briefing cannot overlap it. */
    picco_logs_upload(ok ? "after a sync" : msg);   /* every sync leaves a log in Drive (Picco/logs) */
    if (ok) note_sync_time();
    s_status.ok = ok;
    s_status.seq++;
    s_cancel = false;   /* never poison the next job's fetches */
    s_status.running = false;
    picco_heavy_release(PICCO_HEAVY_SYNC);
    atomic_store(&s_start_busy, false);
    picco_task_exit();
}

/* Swap a fully-written tmp file onto dest via .bak: rename over an
 * existing FAT file can fail, and remove-then-rename loses the old
 * copy if the rename then fails on an SD error. On failure dest is
 * restored and tmp removed. */
static bool swap_in(const char *tmp, const char *dest)
{
    char bak[288];
    if (snprintf(bak, sizeof(bak), "%s.bak", dest) >= (int)sizeof(bak)) {
        remove(tmp);
        return false;
    }
    /* A folder sitting where the state file belongs: the swap
     * below would rename it aside to .bak and strand it there
     * (remove() can't clear a non-empty folder, so every later
     * swap then fails on the occupied .bak). Refuse whole. */
    {
        struct stat dst;
        if (stat(dest, &dst) == 0 && S_ISDIR(dst.st_mode)) {
            remove(tmp);
            return false;
        }
    }
    /* Shared swap: a .bak holding the only copy (crash mid-swap,
     * sync key/state) survives until the new copy lands. */
    if (!picco_store_swap_in(tmp, dest, bak)) {
        remove(tmp);
        return false;
    }
    return true;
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

/* "Newest first" means newest in your Drive: give the card copy Drive's date. */
static void stamp_added(const char *path, const struct stat *st, const cJSON *added)
{
    int64_t epoch = picco_sync_manifest_epoch(cJSON_IsNumber(added),
                                              added ? added->valuedouble : 0);
    if (!epoch) return;
    time_t t = (time_t)epoch;
    if (st->st_mtime == t) return;
    struct utimbuf ub = {.actime = t, .modtime = t};
    utime(path, &ub);
}

static bool sync_rel_path_ok(const char *rel)
{
    return picco_sync_rel_path_ok(rel);
}

/* expected > 0 is the manifest size (0 = server-converted file).
 * Each chunk reply names its own total/offset/length: those must
 * agree chunk to chunk before anything is written, so a file
 * changed in Drive downloads whole (its new total, recorded by
 * the caller) instead of splicing two versions or failing against
 * a stale manifest size until the cache rebuilt. A legacy reply
 * with no bookkeeping still must match expected exactly. */
static bool download_drive_file(const char *file_id, const char *rel_path,
                                int64_t expected)
{
    s_dl_http_attempted = false;
    s_dl_local_systemic = false;
    if (!sync_rel_path_ok(rel_path)) {
        ESP_LOGW(TAG, "skipping unsafe sync path: %.80s", rel_path ? rel_path : "(null)");
        return false;
    }
    char local_path[256];
    snprintf(local_path, sizeof(local_path), "/sdcard/%s", rel_path);
    ensure_parent_dirs(local_path);
    /* Destination is an existing folder (made over USB, named like
     * the Drive file): the .bak swap at the end would rename the
     * whole folder aside and strand it as "<name>.bak". Refuse
     * before downloading a byte (upload already guards this). */
    {
        struct stat dst;
        if (stat(local_path, &dst) == 0 && S_ISDIR(dst.st_mode)) {
            ESP_LOGW(TAG, "sync dest is a folder, skipping: %s", rel_path);
            return false;
        }
    }

    /* Download to a .part file and rename at the end: a half-downloaded page
     * must never look like a finished one in the library. */
    char part_path[264];
    snprintf(part_path, sizeof(part_path), "%s.part", local_path);
    FILE *f = fopen(part_path, "wb");
    if (!f) { s_dl_local_systemic = true; return false; }

    size_t offset = 0;
    bool ok = true;
    /* 512 KB a request: each Apps Script call is slow, and a converted
     * page is re-converted per call, so small chunks made chapters
     * crawl. A failed chunk halves the size (floor 128 KB) before
     * giving up, so a script/host limit degrades instead of failing. */
    size_t chunk_sz = 524288;
    int64_t known_total = -1;   /* total the chunk replies agree on */

    for (;;) {
        sync_pause_point();   /* dash turn: park between chunks */
        if (s_cancel) { ok = false; break; }
        char enc_id[192], extra[288];
        if (!picco_sync_url_encode(file_id, enc_id, sizeof(enc_id)) ||
            snprintf(extra, sizeof(extra), "&id=%s&offset=%u&limit=%u",
                     enc_id, (unsigned)offset,
                     (unsigned)chunk_sz) >= (int)sizeof(extra)) {
            ok = false;   /* truncated id would fetch the wrong thing */
            break;
        }
        char *url = gas_url_build("download", extra);
        if (!url) { ok = false; break; }
        s_dl_http_attempted = true;
        char *resp = http_get_reuse(url, 90000);
        if (!resp && !s_cancel) {   /* one fresh retry, then smaller */
            if (!wait_cancel(1500)) resp = http_get_reuse(url, 90000);
        }
        free(url);
        if (!resp && !s_cancel && chunk_sz > 131072) {
            chunk_sz /= 2;
            ESP_LOGW(TAG, "chunk failed: retrying at %u KB", (unsigned)(chunk_sz / 1024));
            set_status("A file is slow - retrying smaller...");
            continue;
        }
        if (!resp) {
            ok = false;
            break;
        }
        /* No cJSON parse/copy of a ~700 KB string: locate data_b64 in
         * place and base64-decode over the response buffer itself
         * (output is shorter than input, so in-place is safe). */
        char *b64 = strstr(resp, "\"data_b64\":\"");
        bool legacy_eof = strstr(resp, "\"eof\":true") != NULL;
        picco_sync_chunk_t chunk;
        int chunk_rc = picco_sync_chunk_parse(resp, &chunk);
        if (!b64 || strstr(resp, "\"ok\":true") == NULL) {
            free(resp);
            ok = false;
            break;
        }
        b64 += strlen("\"data_b64\":\"");
        char *b64_end = strchr(b64, '"');
        if (!b64_end) {
            free(resp);
            ok = false;
            break;
        }
        size_t b64_len = (size_t)(b64_end - b64);
        size_t dec_len = 0;
        if (mbedtls_base64_decode((unsigned char *)b64, b64_len + 4, &dec_len,
                                  (const unsigned char *)b64, b64_len) != 0) {
            free(resp);
            ok = false;
            break;
        }
        /* Validate before writing: wrong offset, over-limit, a
         * total that moved mid-file, or eof that isn't the end all
         * mean this chunk is not the next piece of one file. */
        int64_t total = known_total;
        bool eof = chunk_rc == 1 ? chunk.eof : legacy_eof;
        if (!picco_sync_chunk_ok(chunk_rc, &chunk, (int64_t)offset,
                                 (int64_t)chunk_sz, (int64_t)dec_len,
                                 legacy_eof, known_total, &total) ||
            (chunk_rc == 0 && expected > 0 &&
             (int64_t)(offset + dec_len) > expected) ||
            /* 512 MB, matching the manifest-size and upload caps:
             * the old 128 MB ceiling made a bigger book/CBZ fail
             * at 128 MB on every sync, re-downloading that much
             * each time and never landing. Card-full still fails
             * safe at fwrite/fclose with the old copy kept. */
            offset + dec_len > 512u * 1024u * 1024u) {
            ESP_LOGW(TAG, "chunk reply disagrees (rc=%d off=%u dec=%u "
                          "total=%lld known=%lld): failing the file",
                     chunk_rc, (unsigned)offset, (unsigned)dec_len,
                     (long long)(chunk_rc == 1 ? chunk.total : -1),
                     (long long)known_total);
            free(resp);
            ok = false;
            break;
        }
        known_total = total;
        if (dec_len > 0 && fwrite(b64, 1, dec_len, f) != dec_len) {
            s_dl_local_systemic = true;   /* card full: systemic */
            free(resp);
            ok = false;
            break;
        }
        free(resp);
        offset += dec_len;
        if (eof) break;
    }
    /* Bookkeeping replies already proved offset == total at eof;
     * legacy ones must still land exactly on the manifest size. */
    if (ok && known_total < 0 && expected > 0 &&
        (int64_t)offset != expected) ok = false;
    if (ok && known_total >= 0 && (int64_t)offset != known_total)
        ok = false;

    /* Buffered writes can fail at the final flush (card full): an
     * unchecked fclose would swap a truncated .part over the good
     * copy. Verify what actually landed, too. */
    if (fclose(f) != 0) { ok = false; s_dl_local_systemic = true; }
    if (ok) {
        struct stat pst;
        if (stat(part_path, &pst) != 0 || pst.st_size != (off_t)offset)
            ok = false;
    }
    if (!ok) {
        /* No resume: the next attempt truncates .part anyway, and a kept
         * partial could belong to an older version of the file. */
        remove(part_path);
        return false;
    }
    /* Empty landing over a readable copy (Drive file truncated
     * to 0, conversion produced nothing): keep the old copy —
     * the swap below removes the .bak, so swapping would lose
     * the good book/page whole. Returning true lets the caller
     * record the old copy at the manifest epoch: converted
     * (size-0 manifest) items then size-hit and a later Drive
     * change (new epoch) retries; a nonzero manifest size
     * still mismatches the old size and retries next sync.
     * No old copy: the empty file lands. */
    if (offset == 0) {
        struct stat ost;
        if (stat(local_path, &ost) == 0 && S_ISREG(ost.st_mode) &&
            picco_sync_empty_keep_old(0, ost.st_size)) {
            ESP_LOGW(TAG, "empty download, keeping old copy: %s", rel_path);
            remove(part_path);
            return true;
        }
    }
    /* Shared swap: never deletes a .bak that is the only copy
     * left (crash mid-swap parked the synced book/manga there,
     * canonical missing) before the new copy lands — the old
     * sequence removed that .bak first, so a failed rename
     * after it lost the file whole. */
    char bak_path[264];
    if (snprintf(bak_path, sizeof(bak_path), "%s.bak", local_path) >=
        (int)sizeof(bak_path)) {
        remove(part_path);
        return false;
    }
    if (!picco_store_swap_in(part_path, local_path, bak_path)) {
        remove(part_path);
        return false;
    }
    return true;
}

static void load_config_cb(void *arg) { (void)arg; picco_sync_load_config(); }

/* ─── Deletions in Drive reach the Picco ──────────────────────────────────
 * /sdcard/.picco_state/synced.txt lists what sync put on the card. After a sync
 * whose lists came through, a listed file no longer in Drive is deleted here too.
 * Files copied over USB were never listed: never touched. */
#define SYNCED_FILE "/sdcard/.picco_state/synced.txt"
static char *s_seen;            /* "\n" + every path the lists named this sync, PSRAM */
static size_t s_seen_len, s_seen_cap;
static bool s_seen_failed;      /* out of memory: the list is incomplete, so nothing is deleted */

static void seen_add(const char *rel)
{
    size_t n = strlen(rel);
    if (s_seen_len + n + 2 >= s_seen_cap) {
        size_t cap = s_seen_cap ? s_seen_cap * 2 : 16384;
        while (cap < s_seen_len + n + 2) cap *= 2;
        char *nb = (char *)heap_caps_realloc(s_seen, cap, MALLOC_CAP_SPIRAM);
        if (!nb) { s_seen_failed = true; return; }
        if (!s_seen) { nb[0] = '\n'; nb[1] = '\0'; s_seen_len = 1; }
        s_seen = nb;
        s_seen_cap = cap;
    }
    memcpy(s_seen + s_seen_len, rel, n);
    s_seen_len += n;
    s_seen[s_seen_len++] = '\n';
    s_seen[s_seen_len] = '\0';
}

/* Hash index over s_seen lines, built once for mirror_deletions:
 * the old seen_has strstr-scanned the whole blob per synced file —
 * O(n^2) over a 700+ item library, seconds of the sync tail. */
static uint32_t *s_seen_slots;   /* offsets into s_seen, 0 = empty */
static size_t s_seen_slot_cap;

static void seen_free(void)
{
    free(s_seen); s_seen = NULL;
    s_seen_len = s_seen_cap = 0;
    free(s_seen_slots); s_seen_slots = NULL;
    s_seen_slot_cap = 0;
}

/* Case-insensitive (FAT): see picco_sync_path_hash_ci. The sizes
 * index shares this hash but compares exact, so its case variants
 * merely probe past each other. */
static uint32_t seen_hash(const char *s, size_t n)
{
    return picco_sync_path_hash_ci(s, n);
}

static void seen_index_build(void)
{
    free(s_seen_slots);
    s_seen_slots = NULL;
    s_seen_slot_cap = 0;
    if (!s_seen) return;
    size_t lines = 0;
    for (const char *p = s_seen; *p; p++) if (*p == '\n') lines++;
    size_t cap = 1024;
    while (cap < lines * 2) cap *= 2;
    s_seen_slots = (uint32_t *)heap_caps_calloc(cap, sizeof(uint32_t),
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_seen_slots) return;   /* seen_has falls back to scanning */
    s_seen_slot_cap = cap;
    for (const char *p = s_seen + 1; *p;) {
        const char *eol = strchr(p, '\n');
        if (!eol) break;
        size_t n = (size_t)(eol - p);
        if (n) {
            size_t slot = seen_hash(p, n) & (cap - 1);
            while (s_seen_slots[slot]) slot = (slot + 1) & (cap - 1);
            s_seen_slots[slot] = (uint32_t)(p - s_seen);
        }
        p = eol + 1;
    }
}

static bool seen_has(const char *rel)
{
    if (!s_seen) return false;
    size_t n = strlen(rel);
    if (s_seen_slots && s_seen_slot_cap) {
        size_t slot = seen_hash(rel, n) & (s_seen_slot_cap - 1);
        while (s_seen_slots[slot]) {
            const char *p = s_seen + s_seen_slots[slot];
            if (picco_sync_seen_match(p, rel, n)) return true;
            slot = (slot + 1) & (s_seen_slot_cap - 1);
        }
        return false;
    }
    /* No slot table (OOM): scan lines, still case-insensitively —
     * strstr exact-case missed a case-only rename and the mirror
     * deleted the just-synced file. */
    for (const char *p = s_seen + 1; *p;) {
        const char *eol = strchr(p, '\n');
        if (!eol) break;
        if ((size_t)(eol - p) == n && picco_sync_seen_match(p, rel, n))
            return true;
        p = eol + 1;
    }
    return false;
}

/* Removes now-empty folders above a deleted file, up to its library folder. */
static void prune_dirs(char *path)
{
    for (char *slash = strrchr(path, '/'); slash; slash = strrchr(path, '/')) {
        *slash = '\0';
        if (!picco_sync_prune_ok(path)) break;   /* library folders stay, any name length */
        if (rmdir(path) != 0) break;                          /* not empty: done */
    }
}

/* One synced.txt line, or false at EOF. An over-long line (torn or
 * corrupt file) comes back empty with its remainder consumed: the
 * tail fragment must never be read as a path of its own and deleted. */
static bool next_synced_line(FILE *f, char *line, size_t cap)
{
    if (!fgets(line, (int)cap, f)) return false;
    size_t n = strlen(line);
    if (n && line[n - 1] != '\n' && !feof(f)) {
        int c;
        while ((c = fgetc(f)) != EOF && c != '\n') { }
        line[0] = '\0';
        return true;
    }
    line[strcspn(line, "\r\n")] = '\0';
    return true;
}

/* Purge RSS-era news files (Harry cleanup): bounded walk of
 * /sdcard/news only, regular files only, empty folders pruned.
 * Dash News state is in .picco_state and never touched. Runs on a
 * full sync whose manifest came through, so a dead script or a
 * stopped sync never deletes anything. */
static int purge_rss_dir(const char *dir, int depth, int *budget)
{
    if (depth > 4 || *budget <= 0 || s_cancel) return 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    int removed = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && *budget > 0 && !s_cancel) {
        if (e->d_name[0] == '.') continue;
        (*budget)--;
        char path[320];
        if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >=
                (int)sizeof(path))
            continue;
        struct stat st;
        if (stat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            removed += purge_rss_dir(path, depth + 1, budget);
            rmdir(path);   /* only lands when emptied */
        } else if (S_ISREG(st.st_mode) &&
                   picco_sync_rss_purge_ok(path + 8) &&
                   remove(path) == 0) {
            removed++;
        }
    }
    closedir(d);
    return removed;
}
static int purge_rss_news(void)
{
    int budget = 4096;
    int removed = purge_rss_dir("/sdcard/news", 0, &budget);
    if (removed) ESP_LOGI(TAG, "purged %d RSS-era news files", removed);
    return removed;
}

/* Deletes what Drive no longer has, then records what it has now. */
static int mirror_deletions(void)
{
    seen_index_build();
    state_restore_bak(SYNCED_FILE);
    int deleted = 0;
    FILE *f = fopen(SYNCED_FILE, "r");
    if (f && s_seen) {   /* first a count: losing most of the card at once looks like a wrong list */
        int listed = 0, missing = 0;
        char line[300];
        while (next_synced_line(f, line, sizeof(line))) {
            /* Only mirror-eligible files count: books/manga are
             * never mirror-deleted, so a renamed series must not
             * trip the wrong-list guard and block news cleanup
             * (and the synced-list rewrite) forever. */
            if (!picco_sync_mirror_eligible(line)) continue;
            if (picco_sync_rss_purge_ok(line)) continue;  /* purge owns RSS */
            listed++;
            if (!seen_has(line)) missing++;
        }
        if (missing > 20 && missing * 2 > listed) {
            ESP_LOGW(TAG, "Drive lists %d of the %d synced files as gone: not deleting (a wrong list?)", missing, listed);
            fclose(f);
            return 0;
        }
        rewind(f);
    }
    if (f && s_seen) {
        char line[300];
        while (next_synced_line(f, line, sizeof(line))) {
            if (!line[0] || seen_has(line)) continue;
            /* Never mirror-delete books/manga (Harry): right lane is
             * the manual deletion queue; Drive gaps must not wipe.
             * Eligibility also keeps deletes inside /sdcard. */
            if (!picco_sync_mirror_eligible(line)) continue;
            if (picco_sync_rss_purge_ok(line)) continue;
            char path[320];
            snprintf(path, sizeof(path), "/sdcard/%s", line);
            /* Only a regular file is mirror-deleted: the path may
             * have become a folder over USB since it was synced,
             * and remove() would take an empty one (and prune
             * above it) as if Drive had dropped a file. */
            struct stat pst;
            if (stat(path, &pst) == 0 && S_ISREG(pst.st_mode) &&
                remove(path) == 0) {
                deleted++;
                ESP_LOGI(TAG, "gone from Drive, deleted: %s", line);
                prune_dirs(path);
            }
        }
    }
    if (f) fclose(f);
    if (!s_seen) return deleted;
    mkdir("/sdcard/.picco_state", 0775);
    /* tmp+swap, never truncate in place: a crash mid-write would
     * leave a torn synced list driving mirror deletions. */
    {
        char tmp[sizeof(SYNCED_FILE) + 5];
        snprintf(tmp, sizeof(tmp), "%s.tmp", SYNCED_FILE);
        f = fopen(tmp, "w");
        bool ok = f && fputs(s_seen + 1, f) >= 0;
        if (f && fclose(f) != 0) ok = false;
        if (ok) swap_in(tmp, SYNCED_FILE);
        else remove(tmp);
    }
    return deleted;
}

/* ─── Library index (slice 1c, dark) ──────────────────────────────────────
 * While the books/manga pass runs, every file proven present on the card
 * feeds the unified library index builder; right after the pass the index
 * is serialized to /sdcard/.picco_state/library.idx (tmp+rename). Nothing
 * reads it yet — journal merge and the two-lane UI are slices 1d/1e — but
 * building it on every sync proves capture + sizing on the real library.
 * All storage is PSRAM, allocated per sync and freed after the write;
 * any allocation failure just skips the index for this sync. */
/* 8192: at 4096 a growing library (3k+ and climbing) would hit
 * dropped>0 and replace_ok would refuse every future index --
 * counts/search silently frozen at the last good build forever.
 * Transient PSRAM ~1.1 MB during sleep sync, freed after. */
#define LIBIDX_REC_CAP 8192
#define LIBIDX_POOL_CAP (512 * 1024)
#define LIBIDX_SLOT_CAP 16384
/* Seen-page dedupe scratch: 32k hashes past a ~3k-file manifest. */
#define LIBIDX_PAGE_SLOT_CAP 32768
#define LIBIDX_FILE "/sdcard/.picco_state/library.idx"
static picco_libidx_builder_t s_libidx;
static bool s_libidx_on;
static bool s_libidx_oom;

static void libidx_begin(void)
{
    picco_libidx_rec_t *recs = heap_caps_calloc(LIBIDX_REC_CAP, sizeof(*recs),
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    char *pool = heap_caps_calloc(1, LIBIDX_POOL_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint32_t *slots = heap_caps_calloc(LIBIDX_SLOT_CAP, sizeof(*slots),
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_libidx_oom = false;
    if (!recs || !pool || !slots) {
        s_libidx_oom = true;
        free(recs); free(pool); free(slots);
        ESP_LOGW(TAG, "library index: out of PSRAM, skipping this sync");
        return;
    }
    picco_libidx_builder_init(&s_libidx, recs, LIBIDX_REC_CAP,
                              pool, LIBIDX_POOL_CAP, slots, LIBIDX_SLOT_CAP);
    /* Optional: without it a duplicate manifest page entry counts
     * twice; allocation failure must not skip the whole index. */
    uint64_t *page_slots = heap_caps_calloc(LIBIDX_PAGE_SLOT_CAP,
                                            sizeof(*page_slots),
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    picco_libidx_builder_page_scratch(&s_libidx, page_slots,
                                      LIBIDX_PAGE_SLOT_CAP);
    s_libidx_on = true;
}

static void libidx_feed(const char *rel_path, off_t size, const cJSON *added)
{
    if (!s_libidx_on) return;
    picco_libidx_entry_t e = {
        .path = rel_path,
        .size = size > 0 ? (uint32_t)size : 0,
        .added_ts = (cJSON_IsNumber(added) && added->valuedouble >= 1e9 &&
                     added->valuedouble < 4e9) ? (uint32_t)added->valuedouble : 0,
    };
    picco_libidx_add(&s_libidx, &e);
}

/* Local-only adds (USB/upload/SD) never appear in the Drive
 * manifest, so a manifest-only index made them vanish from
 * Search/counts after sync/reboot while still opening on the
 * shelf. On a complete pass, walk the shelves and feed every
 * eligible file; the builder dedupes manifest duplicates
 * (page/book seen checks), so Drive items count once. Bounded
 * walk, sleep-sync only; local overflow past the record cap is
 * logged and does not freeze the manifest index. */
/* Returns false when the walk may have missed local files
 * (depth/budget/cancel/opendir/stat/path truncation): the total
 * shrink guard then still refuses replacement. A missing shelf
 * root is complete -- there are no local files to miss. */
static bool libidx_scan_local_dir(const char *dir, int depth, int *budget)
{
    if (depth > 6 || *budget <= 0 || s_cancel) return false;
    DIR *d = opendir(dir);
    if (!d) return depth == 0 && errno == ENOENT;
    bool complete = true;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (*budget <= 0 || s_cancel) { complete = false; break; }
        if (e->d_name[0] == '.') continue;
        (*budget)--;
        char path[320];
        if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >=
                (int)sizeof(path)) {
            complete = false;
            continue;
        }
        struct stat st;
        if (stat(path, &st) != 0) { complete = false; continue; }
        if (S_ISDIR(st.st_mode)) {
            if (!libidx_scan_local_dir(path, depth + 1, budget))
                complete = false;
            continue;
        }
        if (!S_ISREG(st.st_mode)) continue;
        /* Orphan .bak: a crash/power loss between the download
         * swap's two renames parks the only copy of a book/page
         * here, and the size-index hit skips it without a stat,
         * so it stayed missing from the chapter forever. Put it
         * back under its canonical name when that name is absent
         * (a present canonical means a stale staging copy: leave
         * it). Only ENOENT proves absence; any other stat error
         * leaves the .bak untouched for a later sync. */
        char canon_rel[320];
        if (st.st_size > 0 &&
            picco_libidx_bak_canonical(path + 8, canon_rel,
                                       sizeof(canon_rel))) {
            char canon_path[320];
            struct stat cst;
            if (snprintf(canon_path, sizeof(canon_path), "/sdcard/%s",
                         canon_rel) >= (int)sizeof(canon_path)) {
                complete = false;
                continue;
            }
            if (stat(canon_path, &cst) != 0 && errno == ENOENT) {
                if (rename(path, canon_path) != 0) {
                    complete = false;
                    continue;
                }
                ESP_LOGW(TAG, "restored %s from its .bak "
                              "(crash mid-download-swap?)", canon_rel);
                /* Index the restored copy under its canonical
                 * name (builder dedupes the manifest entry). */
                picco_libidx_entry_t en = {
                    .path = canon_rel,
                    .size = (uint32_t)st.st_size,
                    .added_ts = st.st_mtime > 1000000000 &&
                                        st.st_mtime < 4000000000
                                    ? (uint32_t)st.st_mtime : 0,
                };
                picco_libidx_add(&s_libidx, &en);
            }
            continue;
        }
        if (picco_libidx_local_scan_path(path + 8)) {
            picco_libidx_entry_t en = {
                .path = path + 8,
                .size = st.st_size > 0 ? (uint32_t)st.st_size : 0,
                .added_ts = st.st_mtime > 1000000000 &&
                                    st.st_mtime < 4000000000
                                ? (uint32_t)st.st_mtime : 0,
            };
            picco_libidx_add(&s_libidx, &en);
        }
    }
    closedir(d);
    return complete;
}

/* Previous-state readers for libidx_finish: main copy first, then
 * the .bak swap_in keeps beside it — a torn main (one SD write
 * hiccup) must fall back to the backup before the state is
 * declared unknown, or the shrink guard freezes Search/counts
 * until Harry deletes state files by hand. */
static bool libidx_read_header_count(const char *path, size_t *count)
{
    FILE *pf = fopen(path, "rb");
    if (!pf) return false;
    uint32_t hdr[3] = {0, 0, 0};
    bool ok = fread(hdr, sizeof(hdr), 1, pf) == 1 &&
              hdr[0] == 0x42494c50u;
    fclose(pf);
    if (ok) *count = hdr[2];
    return ok;
}

static bool libidx_read_sidecar(const char *path, size_t *count)
{
    FILE *mf = fopen(path, "rb");
    if (!mf) return false;
    char buf[32] = {0};
    size_t n = fread(buf, 1, sizeof(buf) - 1, mf);
    fclose(mf);
    unsigned v = 0; int used = 0;
    if (!n || sscanf(buf, "%u%n", &v, &used) != 1 || used <= 0 ||
        (buf[used] != '\n' && buf[used] != '\0'))
        return false;
    *count = v;
    return true;
}

static bool s_manifest_shrink;
static void libidx_finish(bool complete)
{
    s_manifest_shrink = false;
    if (!s_libidx_on) {
        /* Builder OOM: shrink guard never evaluated — block
         * mirror/purge/sizes rather than trusting the manifest. */
        if (s_libidx_oom) s_manifest_shrink = true;
        return;
    }
    s_libidx_on = false;
    size_t manifest_count = s_libidx.rec_count;
    size_t prev_count = 0;
    bool prev_unknown = false;
    bool prev_total_known =
        libidx_read_header_count(LIBIDX_FILE, &prev_count) ||
        libidx_read_header_count(LIBIDX_FILE ".bak", &prev_count);
    if (!prev_total_known) {
        struct stat pst;
        if (stat(LIBIDX_FILE, &pst) == 0 ||
            stat(LIBIDX_FILE ".bak", &pst) == 0)
            prev_unknown = true;
    }
    /* Shrink guard compares manifest to manifest: the index total
     * now includes local-only records, which would otherwise mask
     * a halved Drive reply (or false-trip forever once local
     * records dominate). Sidecar written beside each index;
     * absent = pre-local index, whose total was manifest-only. */
    size_t prev_manifest = prev_count;
    bool sidecar_valid =
        libidx_read_sidecar(LIBIDX_FILE ".manifest", &prev_manifest) ||
        libidx_read_sidecar(LIBIDX_FILE ".manifest.bak", &prev_manifest);
    if (!sidecar_valid) {
        struct stat pst;
        if (stat(LIBIDX_FILE ".manifest", &pst) == 0 ||
            stat(LIBIDX_FILE ".manifest.bak", &pst) == 0)
            prev_unknown = true;
    }
    if (prev_unknown ||
        (complete && picco_libidx_shrink_refused(manifest_count,
                                                prev_manifest)))
        s_manifest_shrink = true;
    /* Split flags: prev_unknown keeps mirror/purge/sizes blocked
     * this sync (s_manifest_shrink), but a complete non-empty
     * pass that provably is not a halved manifest may still scan
     * locals, replace the index and rewrite the sidecar — the
     * sidecar/index are only rewritten after a successful index
     * write, so without this the torn state could never heal and
     * Search/counts stayed frozen forever. Both copies torn with
     * no baseline stays fail-closed (heal_ok). */
    bool heal = prev_unknown &&
        picco_libidx_heal_ok(complete, manifest_count,
                             prev_total_known, prev_count,
                             sidecar_valid, prev_manifest);
    if (heal)
        ESP_LOGW(TAG, "library index: previous state torn, healing "
                      "from complete manifest (%u records); mirror/"
                      "purge/sizes still blocked this sync",
                 (unsigned)manifest_count);
    bool local_complete = false;
    if (complete && (!s_manifest_shrink || heal)) {
        size_t dropped_before = s_libidx.dropped;
        int budget = 32768;
        local_complete = libidx_scan_local_dir("/sdcard/books", 0, &budget);
        local_complete = libidx_scan_local_dir("/sdcard/manga", 0, &budget) &&
                         local_complete;
        if (s_libidx.dropped > dropped_before) {
            ESP_LOGW(TAG, "library index: %u local records past cap, "
                          "manifest index still replaces",
                     (unsigned)(s_libidx.dropped - dropped_before));
            s_libidx.dropped = dropped_before;
        }
        ESP_LOGI(TAG, "library index: %u manifest + %u local-only records",
                 (unsigned)manifest_count,
                 (unsigned)(s_libidx.rec_count - manifest_count));
    }
    if (!picco_libidx_replace_ok(complete &&
                                     (!s_manifest_shrink || heal),
                                 s_libidx.rec_count,
                                 s_libidx.dropped, prev_count,
                                 local_complete)) {
        /* A partial pass (cancel/abort/item-only/no items array), a
         * capacity overflow, or an empty-but-valid manifest must not
         * replace a good complete index: counts, search and the
         * read/unread lanes are index-backed, and items:[] once
         * serialized a 0-record index over a real library. */
        ESP_LOGW(TAG, "library index: %s pass (records=%u dropped=%u), "
                      "keeping previous index",
                 complete && s_libidx.rec_count == 0 ? "empty" : "partial",
                 (unsigned)s_libidx.rec_count,
                 (unsigned)s_libidx.dropped);
        free(s_libidx.recs);
        free(s_libidx.pool);
        free(s_libidx.slots);
        free(s_libidx.page_slots);
        memset(&s_libidx, 0, sizeof(s_libidx));
        return;
    }
    picco_libidx_sort(&s_libidx);
    size_t out_cap = picco_libidx_serialized_size(&s_libidx);
    uint8_t *out = heap_caps_malloc(out_cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    time_t now = time(NULL);
    size_t n = out ? picco_libidx_serialize(&s_libidx,
                                            now > 1700000000 ? (uint32_t)now : 0,
                                            out, out_cap) : 0;
    bool wrote = false;
    if (n > 0) {
        mkdir("/sdcard/.picco_state", 0775);
        char tmp[sizeof(LIBIDX_FILE) + 5];
        snprintf(tmp, sizeof(tmp), "%s.tmp", LIBIDX_FILE);
        FILE *f = fopen(tmp, "wb");
        if (f) {
            bool ok = fwrite(out, 1, n, f) == n;
            if (fclose(f) != 0) ok = false;
            if (ok) wrote = swap_in(tmp, LIBIDX_FILE);
            else remove(tmp);
        }
    }
    if (wrote) {
        char mtmp[sizeof(LIBIDX_FILE) + 14];
        snprintf(mtmp, sizeof(mtmp), "%s.manifest.tmp", LIBIDX_FILE);
        FILE *mf = fopen(mtmp, "wb");
        bool mok = mf && fprintf(mf, "%u\n", (unsigned)manifest_count) >= 0;
        if (mf && fclose(mf) != 0) mok = false;
        /* Checked: a silently failed sidecar write leaves a stale
         * or absent baseline that weakens/false-trips the shrink
         * guard; log it so the next sync's heal/retry is visible. */
        if (!mok || !swap_in(mtmp, LIBIDX_FILE ".manifest")) {
            ESP_LOGW(TAG, "library index: manifest sidecar write "
                          "failed, baseline not updated");
            remove(mtmp);
        }
    }
    ESP_LOGI(TAG, "library index: %u records, %u series, %u dropped, %u bytes%s",
             (unsigned)s_libidx.rec_count,
             (unsigned)picco_libidx_series_count(&s_libidx),
             (unsigned)s_libidx.dropped, (unsigned)n,
             wrote ? "" : " (write failed)");
    free(out);
    free(s_libidx.recs);
    free(s_libidx.pool);
    free(s_libidx.slots);
    free(s_libidx.page_slots);
    memset(&s_libidx, 0, sizeof(s_libidx));
}

static int64_t s_sync_started_us;
static int s_sync_done_base;   /* done count before this pass (news last) */
static int s_sync_news_expected;   /* news items in the first manifest */

/* Progress line with rate + ETA, refreshed as items pass (skips
 * included, so a mostly-current library still shows movement). */
static void sync_progress(const char *what, int done, int total)
{
    int elapsed = (int)((esp_timer_get_time() - s_sync_started_us) / 1000000);
    int all_done = s_sync_done_base + done;
    s_status.done = all_done;
    s_status.eta_s = picco_sync_eta(all_done, s_status.total, elapsed,
                                    &s_status.rate_x10);
    char prog[72], msg[96];
    picco_sync_progress_text(prog, sizeof(prog), all_done,
                             s_status.total, elapsed);
    snprintf(msg, sizeof(msg), "%s: %s", what, prog);
    set_status(msg);
    (void)total;
}

/* Queue entry for read-order sync (Harry: Ch.1 before Ch.100). */
typedef struct {
    cJSON *it;
    const char *path;
    picco_manga_order_t key;
    bool manga;
    bool fav;    /* favorites sync first (Harry) */
    int seq;   /* manifest order: stable tiebreak / books order */
} sync_queue_t;

static int sync_queue_cmp(const void *pa, const void *pb)
{
    const sync_queue_t *a = (const sync_queue_t *)pa;
    const sync_queue_t *b = (const sync_queue_t *)pb;
    if (a->fav != b->fav) return a->fav ? -1 : 1;   /* favorites first */
    if (a->manga != b->manga) return a->manga ? -1 : 1;   /* manga, then books */
    if (a->manga) {
        int c = picco_manga_order_cmp(&a->key, &b->key);
        if (c) return c;
        c = strcmp(a->path, b->path);   /* pages in name order */
        if (c) return c;
    }
    return a->seq - b->seq;
}


/* ─── Synced-sizes index: fast checking ─────────────────────────────
 * Harry's library is 3,079 manifest items; stat()ing every one on
 * FAT/SDMMC made "Checking" crawl and the ETA meaningless. After a
 * full sync we record "<size>\t<updated>\t<path>" for every file proven on the
 * card; the next sync trusts a size match and skips the stat (and
 * the mtime stamp). A file deleted behind our back via USB drive
 * mode is the trade: it re-downloads only when its Drive size
 * changes or the state file is gone — Delete on the Picco itself
 * still goes through was_deleted, checked before the size hit. */
#define SIZES_FILE "/sdcard/.picco_state/synced-sizes.txt"
static char *s_sizes_in;          /* previous state, PSRAM */
static uint32_t *s_sizes_slots;   /* line offsets+1, hash by path */
static size_t s_sizes_slot_cap;
static char *s_sizes_out;         /* this sync's proven files */
static size_t s_sizes_out_len, s_sizes_out_cap;
static int s_sizes_hits, s_sizes_stats;
static bool s_sizes_out_failed;

static void sizes_free(void)
{
    if (s_sizes_hits || s_sizes_stats)
        ESP_LOGI(TAG, "sync checking: %d size-index hits, %d stats",
                 s_sizes_hits, s_sizes_stats);
    free(s_sizes_in); s_sizes_in = NULL;
    free(s_sizes_slots); s_sizes_slots = NULL;
    s_sizes_slot_cap = 0;
    free(s_sizes_out); s_sizes_out = NULL;
    s_sizes_out_len = s_sizes_out_cap = 0;
    s_sizes_hits = s_sizes_stats = 0;
    s_sizes_out_failed = false;
}

static void sizes_load(void)
{
    state_restore_bak(SIZES_FILE);
    FILE *f = fopen(SIZES_FILE, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 2 * 1024 * 1024) { fclose(f); return; }
    s_sizes_in = (char *)heap_caps_malloc((size_t)sz + 1,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_sizes_in || fread(s_sizes_in, 1, (size_t)sz, f) != (size_t)sz) {
        fclose(f);
        free(s_sizes_in); s_sizes_in = NULL;
        return;
    }
    fclose(f);
    s_sizes_in[sz] = '\0';
    size_t lines = 0;
    for (long i = 0; i < sz; i++) if (s_sizes_in[i] == '\n') lines++;
    size_t cap = 1024;
    while (cap < lines * 2) cap *= 2;
    s_sizes_slots = (uint32_t *)heap_caps_calloc(cap, sizeof(uint32_t),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_sizes_slots) { free(s_sizes_in); s_sizes_in = NULL; return; }
    s_sizes_slot_cap = cap;
    for (char *line = s_sizes_in; *line;) {
        char *eol = strchr(line, '\n');
        if (!eol) break;
        /* Only well-formed lines index: a corrupt size strtoll'd to
         * 0 and matched converted files that were never downloaded. */
        size_t poff = 0;
        if (picco_sync_sizes_parse(line, (size_t)(eol - line),
                                   NULL, NULL, &poff)) {
            size_t n = (size_t)(eol - (line + poff));
            size_t slot = seen_hash(line + poff, n) & (cap - 1);
            while (s_sizes_slots[slot]) {
                /* A duplicate path: the later line wins, not whichever
                 * the probe happened to reach first. */
                const char *old = s_sizes_in + s_sizes_slots[slot] - 1;
                const char *oeol = strchr(old, '\n');
                size_t ooff = 0;
                if (oeol &&
                    picco_sync_sizes_parse(old, (size_t)(oeol - old),
                                           NULL, NULL, &ooff) &&
                    (size_t)(oeol - (old + ooff)) == n &&
                    strncmp(old + ooff, line + poff, n) == 0)
                    break;
                slot = (slot + 1) & (cap - 1);
            }
            s_sizes_slots[slot] = (uint32_t)(line - s_sizes_in) + 1;
        }
        line = eol + 1;
    }
    ESP_LOGI(TAG, "sync size index: %u files", (unsigned)lines);
}

/* Stored size for path, or -1; *updated_out gets the recorded
 * manifest epoch (0 = legacy line, no baseline). */
static int64_t sizes_lookup(const char *path, int64_t *updated_out)
{
    if (updated_out) *updated_out = 0;
    if (!s_sizes_slots || !s_sizes_slot_cap) return -1;
    size_t n = strlen(path);
    size_t slot = seen_hash(path, n) & (s_sizes_slot_cap - 1);
    while (s_sizes_slots[slot]) {
        const char *line = s_sizes_in + s_sizes_slots[slot] - 1;
        const char *eol = strchr(line, '\n');
        int64_t sz = -1, upd = 0;
        size_t poff = 0;
        if (eol &&
            picco_sync_sizes_parse(line, (size_t)(eol - line),
                                   &sz, &upd, &poff) &&
            strncmp(line + poff, path, n) == 0 && line[poff + n] == '\n') {
            if (updated_out) *updated_out = upd;
            return sz;
        }
        slot = (slot + 1) & (s_sizes_slot_cap - 1);
    }
    return -1;
}

static void sizes_record(const char *path, int64_t size, int64_t updated)
{
    if (s_sizes_out_failed || size < 0) return;
    size_t need = strlen(path) + 40;
    if (s_sizes_out_len + need >= s_sizes_out_cap) {
        size_t cap = s_sizes_out_cap ? s_sizes_out_cap * 2 : 32768;
        while (cap < s_sizes_out_len + need) cap *= 2;
        char *nb = (char *)heap_caps_realloc(s_sizes_out, cap,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!nb) { s_sizes_out_failed = true; return; }
        s_sizes_out = nb;
        s_sizes_out_cap = cap;
    }
    int w = snprintf(s_sizes_out + s_sizes_out_len,
                     s_sizes_out_cap - s_sizes_out_len,
                     "%lld\t%lld\t%s\n", (long long)size,
                     (long long)(updated > 0 ? updated : 0), path);
    if (w > 0) s_sizes_out_len += (size_t)w;
}

/* Only a full, unstopped sync replaces the index (a partial one
 * would forget files and force stats, never wrong downloads). */
static void sizes_write(void)
{
    if (!s_sizes_out || s_sizes_out_failed || !s_sizes_out_len) return;
    mkdir("/sdcard/.picco_state", 0775);
    char tmp[sizeof(SIZES_FILE) + 5];
    snprintf(tmp, sizeof(tmp), "%s.tmp", SIZES_FILE);
    FILE *f = fopen(tmp, "wb");
    bool ok = f && fwrite(s_sizes_out, 1, s_sizes_out_len, f) == s_sizes_out_len;
    if (f && fclose(f) != 0) ok = false;
    if (ok) ok = swap_in(tmp, SIZES_FILE);
    else remove(tmp);
}

/* Item-only filter with a folder boundary (see picco_sync_item_match). */
static bool item_filter_ok(const char *path)
{
    return !s_item_prefix[0] || picco_sync_item_match(s_item_prefix, path);
}

/* Items a pass will check, same filters as the pass itself. */
static int count_items(cJSON *items, bool news)
{
    int todo = 0;
    for (cJSON *it = cJSON_IsArray(items) ? items->child : NULL; it; it = it->next) {
        cJSON *j_id = cJSON_GetObjectItem(it, "id");
        cJSON *j_path = cJSON_GetObjectItem(it, "path");
        if (!cJSON_IsString(j_id) || !cJSON_IsString(j_path)) continue;
        if (!sync_rel_path_ok(j_path->valuestring)) continue;
        if ((strncasecmp(j_path->valuestring, "news/", 5) == 0) != news) continue;
        if (!item_filter_ok(j_path->valuestring)) continue;
        todo++;
    }
    return todo;
}

/* Downloads the list's news files (news = true) or everything else; files already
 * on the card at the same size are skipped (fast delta sync).
 * Non-news queue is sorted manga read-order first (series -> vol ->
 * chapter earliest), then books/inbox in manifest order; news last
 * (separate pass). Manifest order no longer decides what lands first. */
static void download_items(cJSON *items, bool news)
{
    int todo = count_items(items, news), done = 0;
    if (news) {
        /* Total was counted upfront from the first manifest so the
         * bar/ETA included news from the start (they used to hit
         * "done" at the end of books, then jump back). A refreshed
         * second manifest may list a different news count: adjust
         * by the difference, once. */
        s_status.total += todo - s_sync_news_expected;
        if (s_status.total < 0) s_status.total = 0;
        s_sync_news_expected = todo;
    }
    /* Missing-id entries never reach seen_add in the pass below
     * (the queue build and the direct loop both skip them), so
     * record them here or mirror deletion deletes their card
     * copies as if Drive had dropped them. Item-filtered entries
     * stay out: an item-only sync never mirror-deletes anyway. */
    if (!news) {
        for (cJSON *it = cJSON_IsArray(items) ? items->child : NULL;
             it; it = it->next) {
            cJSON *j_path = cJSON_GetObjectItem(it, "path");
            const char *rel = cJSON_IsString(j_path)
                                  ? j_path->valuestring : NULL;
            if (picco_sync_seen_guard(
                    cJSON_IsString(cJSON_GetObjectItem(it, "id")), rel) &&
                item_filter_ok(rel)) {
                ESP_LOGW(TAG, "manifest entry without id, keeping card copy: %s",
                         rel);
                seen_add(rel);
            }
        }
    }
    sync_queue_t *queue = NULL;
    int qn = 0;
    if (!news && todo > 0) {
        queue = (sync_queue_t *)heap_caps_calloc((size_t)todo, sizeof(*queue),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (queue) {
            /* Favorites first: read the pin list once, match by
             * series/book path prefix. PSRAM, not a static: 5 KB of
             * internal BSS for a list read once per sync. */
            /* 128 pins in PSRAM (was 32: later favorites silently
             * lost sync priority). */
            char (*favs)[192] = heap_caps_calloc(
                128, sizeof(*favs), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            int nfav = 0;
            FILE *ff = favs ? fopen("/sdcard/.picco_state/favorites.txt", "r")
                            : NULL;
            if (ff) {
                char line[192];
                while (nfav < 128 && fgets(line, sizeof(line), ff)) {
                    size_t ln = strlen(line);
                    if (ln && line[ln - 1] != '\n' && !feof(ff)) {
                        int c = fgetc(ff);   /* exact fit is valid */
                        if (c != EOF && c != '\n') {
                            while ((c = fgetc(ff)) != EOF && c != '\n') { }
                            continue;   /* over-long: skip its tail too */
                        }
                    }
                    picco_fav_line_clean(line);
                    if (!picco_fav_path_valid(line)) continue;
                    const char *rel = line + 8;
                    /* Buffer fits any valid pin whole (a truncated
                     * prefix would favorite the wrong series).
                     * Duplicates don't burn pin slots. */
                    bool dup = false;
                    for (int fi = 0; fi < nfav; fi++)
                        if (strcmp(favs[fi], rel) == 0) dup = true;
                    if (!dup) strlcpy(favs[nfav++], rel, 192);
                }
                fclose(ff);
            }
            int seq = 0;
            for (cJSON *it = cJSON_IsArray(items) ? items->child : NULL; it; it = it->next) {
                /* Same filter as the todo count that sized the queue:
                 * anything looser (bad id, traversal path, off-prefix
                 * item) wrote past the allocation. */
                if (qn >= todo) break;
                cJSON *j_id = cJSON_GetObjectItem(it, "id");
                cJSON *j_path = cJSON_GetObjectItem(it, "path");
                if (!cJSON_IsString(j_id) || !cJSON_IsString(j_path))
                    continue;
                if (!sync_rel_path_ok(j_path->valuestring)) continue;
                if (strncasecmp(j_path->valuestring, "news/", 5) == 0) continue;
                if (!item_filter_ok(j_path->valuestring)) continue;
                sync_queue_t *q = &queue[qn++];
                q->it = it;
                q->path = j_path->valuestring;
                q->seq = seq++;
                q->manga = picco_manga_order_key(q->path, &q->key);
                q->fav = false;
                for (int fi = 0; fi < nfav; fi++) {
                    if (picco_fav_rel_match(favs[fi], q->path)) {
                        q->fav = true;
                        break;
                    }
                }
            }
            qsort(queue, (size_t)qn, sizeof(*queue), sync_queue_cmp);
            free(favs);   /* fav flags are copied into the queue */
            ESP_LOGI(TAG, "sync queue: %d items, manga read-order first", qn);
        }
    }
    for (int qi = 0; !s_dl_abort && (queue ? qi < qn : qi < 1); qi++) {
      for (cJSON *it = queue ? queue[qi].it
                             : (cJSON_IsArray(items) ? items->child : NULL);
           it; it = queue ? NULL : it->next) {
        sync_pause_point();
        if (s_cancel) break;
        cJSON *j_id = cJSON_GetObjectItem(it, "id");
        cJSON *j_path = cJSON_GetObjectItem(it, "path");
        cJSON *j_size = cJSON_GetObjectItem(it, "size");
        cJSON *j_added = cJSON_GetObjectItem(it, "added");
        if (!cJSON_IsNumber(j_added)) j_added = cJSON_GetObjectItem(it, "updated");
        if (!cJSON_IsString(j_id) || !cJSON_IsString(j_path)) continue;
        if (!sync_rel_path_ok(j_path->valuestring)) continue;
        if ((strncasecmp(j_path->valuestring, "news/", 5) == 0) != news) continue;
        if (!item_filter_ok(j_path->valuestring))
            continue;   /* item-only: not the tapped book/series */
        seen_add(j_path->valuestring);
        done++;
        if (done % 100 == 0) {
            sync_progress(news ? "Saved news" : "Checking", done, todo);
            vTaskDelay(pdMS_TO_TICKS(5));   /* let link/UI breathe */
        }
        if (picco_was_deleted(j_path->valuestring)) {
            /* Deleted on the Picco: don't download it again. But a
             * file Harry put back on the card (USB copy, re-download)
             * must return: the plain skip also skipped the index
             * feed, so Search/counts lost it after every sync. An
             * exact record clears and syncs normally below; a folder
             * record stays (no resurrecting the whole series) and
             * the restored file is indexed as-is. */
            char back_path[256];
            struct stat bst;
            snprintf(back_path, sizeof(back_path), "/sdcard/%s",
                     j_path->valuestring);
            if (stat(back_path, &bst) != 0 || !S_ISREG(bst.st_mode) ||
                bst.st_size <= 0)
                continue;
            if (!picco_was_deleted_exact(j_path->valuestring)) {
                if (!news) libidx_feed(j_path->valuestring, bst.st_size, j_added);
                continue;
            }
            picco_undelete_exact(j_path->valuestring);
            ESP_LOGI(TAG, "deleted file back on card, undeleted: %s",
                     j_path->valuestring);
        }

        /* Size-index hit: proven on the card last sync at this size,
         * no stat, no stamp (see synced-sizes note above). A size
         * that isn't an exact byte count (-1) never matches. */
        int64_t want = picco_sync_manifest_size(
            cJSON_IsNumber(j_size), j_size ? j_size->valuedouble : 0);
        cJSON *j_upd = cJSON_GetObjectItem(it, "updated");
        int64_t manifest_upd = picco_sync_manifest_epoch(
            cJSON_IsNumber(j_upd), j_upd ? j_upd->valuedouble : 0);
        int64_t stored_upd = 0;
        int64_t stored = sizes_lookup(j_path->valuestring, &stored_upd);
        /* Same size but newer in Drive: a replaced book / re-
         * converted page. Size-only trust kept the old copy
         * forever; the recorded epoch is the baseline. */
        bool stale = picco_sync_sizes_stale(stored_upd, manifest_upd);
        int64_t record_upd = manifest_upd > 0 ? manifest_upd : stored_upd;
        if (!stale && stored >= 0 && want >= 0 &&
            (stored == want || (want == 0 && stored > 0))) {
            s_sizes_hits++;
            sizes_record(j_path->valuestring, stored, record_upd);
            if (!news) libidx_feed(j_path->valuestring, (off_t)stored, j_added);
            continue;
        }
        char local_path[256];
        snprintf(local_path, sizeof(local_path), "/sdcard/%s", j_path->valuestring);
        struct stat st;
        s_sizes_stats++;
        /* size 0 in the list means the script converts the file (WebP/GIF manga
         * page -> PNG): the card copy's size will never match, so any non-empty
         * copy counts as current. */
        if (!stale && stat(local_path, &st) == 0 && want >= 0 &&
            (st.st_size == (off_t)want || (want == 0 && st.st_size > 0))) {
            stamp_added(local_path, &st, j_added);
            sizes_record(j_path->valuestring, st.st_size, record_upd);
            if (!news) libidx_feed(j_path->valuestring, st.st_size, j_added);
            continue;
        }

        {
            /* Progress names the series/chapter landing now. */
            char label[72];
            picco_manga_order_t key;
            if (!news && picco_manga_order_key(j_path->valuestring, &key)) {
                if (key.chap_x100 >= 0 && key.chap_x100 % 100 == 0)
                    snprintf(label, sizeof(label), "%.40s Ch.%d",
                             key.series, key.chap_x100 / 100);
                else if (key.chap_x100 >= 0)
                    snprintf(label, sizeof(label), "%.40s Ch.%d.%02d",
                             key.series, key.chap_x100 / 100,
                             key.chap_x100 % 100);
                else
                    snprintf(label, sizeof(label), "%.60s", key.series);
                sync_progress(label, done, todo);
            } else {
                sync_progress(news ? "Saved news" : "Books", done, todo);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));   /* yield DMA/link between files */
        if (download_drive_file(j_id->valuestring, j_path->valuestring,
                                want > 0 ? want : 0)) {
            s_dl_fail_streak = 0;
            s_status.downloaded++;
            if (stat(local_path, &st) == 0) {
                stamp_added(local_path, &st, j_added);
                sizes_record(j_path->valuestring, st.st_size, record_upd);
                if (!news) libidx_feed(j_path->valuestring, st.st_size, j_added);
            } else {
                /* Landed but unprovable: replacing the index would
                 * drop it from counts/Search/lanes. Keep the
                 * previous index; next sync stats and proves it. */
                s_dl_failed_any++;
                s_dl_index_incomplete = true;
            }
        } else if (!s_cancel) {
            s_dl_failed_any++;
            /* The failed download never touched the old copy
             * (.part swap): a readable old book/page stays in the
             * index at its old size so it doesn't vanish from
             * counts/Search/lanes, and stored != want retries it
             * next sync. No old copy: the item is unprovable, so
             * the index stays incomplete (previous one kept). */
            if (stat(local_path, &st) == 0 && S_ISREG(st.st_mode) &&
                picco_sync_failed_keep_old(st.st_size)) {
                /* Old epoch, not the manifest's: recording the
                 * new one would mark the old copy current. */
                sizes_record(j_path->valuestring, st.st_size, stored_upd);
                if (!news) libidx_feed(j_path->valuestring, st.st_size, j_added);
            } else {
                s_dl_index_incomplete = true;
            }
            /* Only transport/systemic failures count toward the
             * abort streak (see picco_sync_dl_fail_counts): 20
             * per-file refusals early in the sorted queue used to
             * abort every sync at the same point, so nothing
             * behind them ever landed. Per-file failures neither
             * count nor reset the streak; success resets it. */
            if (picco_sync_dl_fail_counts(s_last_http_code,
                                          s_dl_http_attempted,
                                          s_dl_local_systemic) &&
                ++s_dl_fail_streak >= 20) {
            /* Per-file skip first (one bad file must not pause all);
             * only a long streak = dead script/network. Resume: tap
             * Sync again, finished files are skipped by size. */
                ESP_LOGW(TAG, "20 downloads failed in a row (last http=%d): pausing", s_last_http_code);
                s_dl_abort = true;
                break;
            }
        }
      }
    }
    free(queue);
    s_sync_done_base += done;   /* news pass continues the count */
    sync_progress(news ? "Saved news" : "Books and manga", 0, todo);
}

static void sync_task(void *arg)
{
    (void)arg;
    /* NVS reads touch flash too, and flash access switches the cache (and a
     * PSRAM stack) off: run it on an internal stack. */
    (void)picco_on_internal_stack(load_config_cb, NULL);   /* skipped = in-RAM/default config */

    if (!picco_sd_mounted()) {
        finish(false, "No microSD card");
        return;
    }
    if (!s_gas_url[0] || !s_gas_token[0]) {
        finish(false, "Not linked: sign in with Google first");
        return;
    }
    if (!picco_sync_gas_url_ok(s_gas_url)) {
        /* http or a fragment: the token would go in plaintext, or the
         * query would never reach the script. Say which, not "no
         * connection" after three retries. */
        finish(false, "Sync link looks wrong: sign in again (https link)");
        return;
    }

    /* Opportunistically sync hardware RTC via NTP while Wi-Fi is active */
    picco_ntp_sync_now();

    /* Books and manga first; saved news files after. No feed fetch:
     * RSS is retired, Dash News is the news now. */
    /* Link priority: if DMA headroom is tight, give link.register
     * (needs a 16K DMA block) up to 10 s before sync TLS grabs it. */
    for (int i = 0; i < 100 && !s_cancel &&
         heap_caps_get_largest_free_block(MALLOC_CAP_DMA) < 16384; i++)
        vTaskDelay(pdMS_TO_TICKS(100));
    sizes_load();
    set_status("Checking Drive...");
    char *resp = NULL;
    int manifest_timeouts = 0;
    for (int attempt = 0; attempt < 3 && !resp; ++attempt) {
        if (attempt > 0) {
            char st[64];
            snprintf(st, sizeof(st), "Retrying (%d/2)...", attempt);
            set_status(st);
            if (wait_cancel(picco_sync_manifest_wait_ms(
                    attempt, manifest_timeouts > 0 &&
                                 s_last_http_err ==
                                     (int)ESP_ERR_HTTP_EAGAIN)))
                break;
        }
        sync_pause_point();
        if (s_cancel) break;
        /* Manual Sync = realtime manifest (Harry reorganized Drive
         * and the 6 h cache hid it): first try forces a Code.gs
         * rebuild (&fresh=1). Quiet sync does NOT reliably use
         * the cache: Code.gs serves it only while <15 min old,
         * so an hourly wake pays the same ~1 min silent walk --
         * at the old quiet 60 s budget that was three EAGAINs
         * in a row overnight 2026-12-30. Attempt plan (timeout,
         * wait, give-up) lives in picco_sync_parse.h. */
        ESP_LOGI(TAG, "manifest attempt %d manual=%d timeout=%d dma_largest=%u",
                 attempt, (int)s_manual,
                 picco_sync_manifest_timeout_ms(attempt),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
        resp = picco_gas_get("manifest",
                             (s_manual && attempt == 0) ? "&fresh=1" : NULL,
                             picco_sync_manifest_timeout_ms(attempt));
        if (!resp && s_last_http_too_big) break;
        if (!resp && s_last_http_err == (int)ESP_ERR_HTTP_EAGAIN)
            manifest_timeouts++;
        if (!resp &&
            !picco_sync_manifest_retry(attempt, manifest_timeouts))
            break;
    }
    if (!resp) {
        if (s_cancel)
            finish(false, "Sync stopped - tap Sync to resume");
        else if (s_last_http_too_big)
            finish(false, "Sync failed: library list too big - tell dash");
        else if (s_last_http_code == 401 || s_last_http_code == 403)
            finish(false, "Sync failed: script refused - sign in again, or tell dash");
        else
            finish(false, "Sync failed: no connection to the script (gave up)");
        return;
    }
    cJSON *root = cJSON_Parse(resp);
    free(resp);
    if (!root || !cJSON_IsTrue(cJSON_GetObjectItem(root, "ok"))) {
        if (root) cJSON_Delete(root);
        finish(false, "Sync failed: the script said no (sign in again?)");
        return;
    }
    if (!cJSON_IsArray(cJSON_GetObjectItem(root, "items"))) {
        /* ok:true with no file list is a script/version mismatch, not
         * an up-to-date library: it used to report "Up to date, 0
         * files" and stamp a good sync time. */
        cJSON_Delete(root);
        finish(false, "Sync failed: script reply had no file list - tell dash");
        return;
    }

    s_dl_abort = false;
    s_dl_fail_streak = 0;
    s_dl_failed_any = 0;
    s_dl_index_incomplete = false;
    s_status.total = 0;
    s_status.downloaded = 0;
    s_status.done = 0;
    s_status.eta_s = -1;
    s_status.rate_x10 = 0;
    s_sync_done_base = 0;
    /* Both passes counted now: progress/ETA cover news too. */
    /* RSS retired: news/ items are neither counted nor downloaded;
     * the purge below removes the copies already on the card. */
    s_sync_news_expected = 0;
    s_status.total = count_items(cJSON_GetObjectItem(root, "items"), false);
    s_sync_started_us = esp_timer_get_time();
    seen_free();
    s_seen_failed = false;
    libidx_begin();
    download_items(cJSON_GetObjectItem(root, "items"), false);   /* books, manga, the inbox */
    libidx_finish(!s_cancel && !s_dl_abort && !s_dl_index_incomplete &&
                  !s_item_prefix[0] &&
                  cJSON_IsArray(cJSON_GetObjectItem(root, "items")));
    if (s_cancel || s_dl_abort) {
        cJSON_Delete(root);
        seen_free();
        finish(false, s_cancel ? "Sync stopped - tap Sync to resume"
                               : "Sync paused: downloads failing - check Wi-Fi, tap Sync to resume");
        return;
    }

    cJSON *items_arr = cJSON_GetObjectItem(root, "items");
    int items = cJSON_IsArray(items_arr) ? cJSON_GetArraySize(items_arr) : 0;
    cJSON_Delete(root);

    /* Both lists came through: what Drive no longer has goes from the card too.
     * (An empty list is more likely a problem than an empty Drive: nothing goes.) */
    /* Never mirror deletions after a stop or a download abort: the
     * seen list is partial, and unseen news/maps/comics files would
     * be deleted as if Drive had dropped them. */
    int removed = (!s_cancel && !s_dl_abort && items > 0 && !s_seen_failed &&
                   !s_item_prefix[0] && !s_manifest_shrink)
                      ? mirror_deletions() : 0;
    if (!s_cancel && !s_dl_abort && items > 0 && !s_item_prefix[0] &&
        !s_manifest_shrink)
        removed += purge_rss_news();
    if (!s_cancel && !s_dl_abort && items > 0 && !s_item_prefix[0] &&
        !s_manifest_shrink)
        sizes_write();
    seen_free();

    if (s_cancel) {
        finish(false, "Sync stopped - tap Sync to resume");
        return;
    }
    if (s_dl_abort) {
        finish(false, "Sync paused: downloads failing - check Wi-Fi, tap Sync to resume");
        return;
    }
    /* Highlights export: POST the card copy to Drive Picco/highlights.txt
     * (Code.gs action=highlights; an old script 302s the same way, so
     * this silently no-ops on a stale deploy). Bounded, fail-soft:
     * highlights must never fail a sync. */
    {
        FILE *hf = fopen("/sdcard/.picco_state/highlights.txt", "rb");
        if (hf) {
            long hsz = -1;
            if (fseek(hf, 0, SEEK_END) == 0) hsz = ftell(hf);
            if (fseek(hf, 0, SEEK_SET) != 0) hsz = -1;
            /* 1 MB, not 256 KB: past the old cap the export silently
             * stopped forever and Drive kept a stale copy. */
            if (hsz > 1024 * 1024)
                ESP_LOGW(TAG, "highlights.txt %ld bytes: too big to export", hsz);
            if (hsz > 0 && hsz <= 1024 * 1024) {
                char *hbuf = (char *)heap_caps_malloc((size_t)hsz + 1,
                                                      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (hbuf && fread(hbuf, 1, (size_t)hsz, hf) == (size_t)hsz) {
                    hbuf[hsz] = '\0';
                    char *url = gas_url_build("highlights", NULL);
                    /* Handler-less POST: without a deadline handler
                     * a trickling reply (each chunk resetting the
                     * 30 s per-op timeout) holds the sync task and
                     * the heavy slot at the very end of a sync.
                     * 75 s matches http_deadline_us(30000) and is
                     * generous for a <=1 MB upload + 302. */
                    picco_http_deadline_t dl = {
                        picco_http_deadline_in_ms(75000), false };
                    esp_http_client_config_t cfg = {
                        .url = url,
                        .method = HTTP_METHOD_POST,
                        .event_handler = picco_http_deadline_ev,
                        .user_data = &dl,
                        .crt_bundle_attach = esp_crt_bundle_attach,
                        .buffer_size = 8192,
                        .buffer_size_tx = 2048,
                        .timeout_ms = 30000,
                        .disable_auto_redirect = true,
                    };
                    esp_http_client_handle_t c = url ? esp_http_client_init(&cfg) : NULL;
                    if (c) {
                        esp_http_client_set_header(c, "Content-Type",
                                                   "text/plain; charset=utf-8");
                        esp_http_client_set_post_field(c, hbuf, (int)hsz);
                        /* Apps Script answers 302 after running doPost;
                         * that (or 200) is success, anything else is
                         * logged instead of silently believed. */
                        esp_err_t he = esp_http_client_perform(c);
                        int hcode = esp_http_client_get_status_code(c);
                        if (he != ESP_OK || (hcode != 200 && hcode != 302))
                            ESP_LOGW(TAG, "highlights export: %s http %d%s",
                                     esp_err_to_name(he), hcode,
                                     dl.timed_out ? " (deadline)" : "");
                        esp_http_client_cleanup(c);
                    }
                    free(url);
                }
                free(hbuf);
            }
            fclose(hf);
        }
    }
    /* Keep the device's copy of your sources current. */
    picco_sources_refresh_blocking();

    char done[96];
    if (s_status.total == 0 && !s_status.downloaded && !removed)
        snprintf(done, sizeof(done), "%s", s_item_prefix[0]
                     ? "That item isn't in Drive - nothing downloaded"
                     : "Script listed no files - nothing synced");
    else if (s_status.downloaded || removed || s_dl_failed_any) {
        int w = snprintf(done, sizeof(done), "%d new, %d removed, %d files in all",
                         s_status.downloaded, removed, s_status.total);
        /* A few failed downloads used to hide behind "Up to date":
         * say so, the old copies are kept and Sync retries them. */
        if (s_dl_failed_any && w > 0 && w < (int)sizeof(done))
            snprintf(done + w, sizeof(done) - (size_t)w,
                     ", %d failed - tap Sync to retry", s_dl_failed_any);
    }
    else snprintf(done, sizeof(done), "Up to date, %d files", s_status.total);
    /* An empty full manifest is a broken script reply, not a sync:
     * finish not-ok so last_sync/healthy-bless are not stamped and
     * the next wake retries instead of trusting freshness. */
    if (s_manifest_shrink)
        finish(false, "Script listed far fewer files - kept your library, tap Sync to retry");
    else
        finish(!(s_status.total == 0 && !s_item_prefix[0]), done);
}

static esp_err_t start_sync(bool automatic,
                            const char *item_prefix)
{
    /* Busy-exchange first: the heavy claim is re-entrant for its owner,
     * so claim-then-check would let a second starter spawn a second
     * sync_task (and free the slot under the first on spawn failure).
     * The USB check comes after it too: a rejected start must not
     * overwrite a running sync's status line. */
    if (atomic_exchange(&s_start_busy, true)) return ESP_ERR_INVALID_STATE;
    if (picco_usbmsc_active()) {   /* the computer owns the card */
        atomic_store(&s_start_busy, false);
        set_status("USB drive is on: eject it first");
        return ESP_ERR_INVALID_STATE;
    }
    if (picco_upload_running()) {
        /* The phone upload page writes the same manga/books tree
         * through the same "<dest>.part"/".bak" swap names: a sync
         * (hourly/quiet-wake included) landing the same file at the
         * same time interleaves two writers in one .part and swaps
         * the mix over the good copy. One writer at a time, like
         * USB drive mode already requires of upload. */
        atomic_store(&s_start_busy, false);
        set_status("Phone upload is on: stop it first");
        return ESP_ERR_INVALID_STATE;
    }
    if (!picco_heavy_claim(PICCO_HEAVY_SYNC)) {
        /* dash/cards/briefing owns TLS right now; auto-sync retries
         * in a minute, manual gets the busy toast from the UI gate. */
        atomic_store(&s_start_busy, false);
        set_status("Busy: another download is running");
        return ESP_ERR_INVALID_STATE;
    }
    /* Apply the item filter only once this start owns the slot: a
     * rejected start must not mutate a running sync's filter. */
    if (item_prefix) strlcpy(s_item_prefix, item_prefix, sizeof(s_item_prefix));
    else s_item_prefix[0] = '\0';
    s_manual = !automatic && !item_prefix;
    s_cancel = false;
    s_finishing = false;
    s_pause_req = false;
    s_paused = false;
    s_status.running = true;
    s_status.automatic = automatic;
    s_status.downloaded = 0;
    s_status.total = 0;
    s_status.done = 0;
    s_status.eta_s = -1;
    s_status.rate_x10 = 0;
    set_status("Starting sync...");
    if (!picco_task_spawn(sync_task, "picco_sync", 10240, NULL, 3)) {
        picco_heavy_release(PICCO_HEAVY_SYNC);
        atomic_store(&s_start_busy, false);
        s_status.running = false;
        set_status("Out of memory");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void picco_sync_stop(void)
{
    if (!s_status.running || s_finishing) return;
    s_cancel = true;
    set_status("Stopping sync...");
    ESP_LOGI(TAG, "sync stop requested");
}
esp_err_t picco_sync_start(void)
{
    return start_sync(false, NULL);
}
esp_err_t picco_sync_start_item(const char *rel_prefix)
{
    if (!rel_prefix || !rel_prefix[0] ||
        strlen(rel_prefix) >= sizeof(s_item_prefix))
        return ESP_ERR_INVALID_ARG;   /* truncated filter matches wrong items */
    return start_sync(false, rel_prefix);
}
esp_err_t picco_sync_start_auto(void)
{
    return start_sync(true, NULL);
}
