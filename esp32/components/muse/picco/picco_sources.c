/*
 * Picco sources: news feeds and catalogs, kept in your Apps Script and cached on the card.
 */

#include "picco_sources.h"
#include "picco_task.h"
#include "picco_hw.h"
#include "picco_opds.h"
#include "picco_sync.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "picco.src";
static const char *CACHE_DIR = "/sdcard/.picco_state";
static const char *CACHE_PATH = "/sdcard/.picco_state/sources.json";

static picco_source_t *s_list;   /* PSRAM, PICCO_SOURCES_MAX entries */
static int s_count;
static SemaphoreHandle_t s_lock;
static picco_sources_status_t s_status;

/* What the background task does next. */
static char s_arg_id[24];
static bool s_arg_on;
static bool s_arg_fav;   /* JOB_SET: favorite toggle instead of on/off */
static char *s_arg_url;

static void ensure_init(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    if (!s_list) {
        s_list = (picco_source_t *)heap_caps_calloc(PICCO_SOURCES_MAX, sizeof(picco_source_t),
                                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
}

void picco_sources_lock(void)
{
    ensure_init();
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
}
void picco_sources_unlock(void)
{
    if (s_lock) xSemaphoreGive(s_lock);
}
int picco_sources_count(void) { return s_list ? s_count : 0; }
const picco_source_t *picco_sources_get(int idx)
{
    return (s_list && idx >= 0 && idx < s_count) ? &s_list[idx] : NULL;
}

void picco_sources_get_status(picco_sources_status_t *out)
{
    if (out) *out = s_status;
}

static void set_msg(const char *msg)
{
    strlcpy(s_status.msg, msg ? msg : "", sizeof(s_status.msg));
    s_status.seq++;
}

/* False when the value does not fit: a truncated id toggles the
 * wrong source and a truncated URL fetches the wrong feed, so the
 * entry is dropped instead of silently mangled. */
static bool copy_str(cJSON *obj, const char *key, char *out, size_t cap)
{
    cJSON *v = cJSON_GetObjectItem(obj, key);
    if (!cJSON_IsString(v)) { out[0] = '\0'; return true; }
    if (strlen(v->valuestring) >= cap) { out[0] = '\0'; return false; }
    strlcpy(out, v->valuestring, cap);
    return true;
}

/* Parse {"ok":true,"sources":[...]} into the list. Returns false if it isn't one. */
static bool parse_list(const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;
    cJSON *arr = cJSON_GetObjectItem(root, "sources");
    if (!cJSON_IsTrue(cJSON_GetObjectItem(root, "ok")) || !cJSON_IsArray(arr)) {
        cJSON *err = cJSON_GetObjectItem(root, "error");
        if (cJSON_IsString(err)) set_msg(err->valuestring);
        cJSON_Delete(root);
        return false;
    }
    ensure_init();
    if (!s_list) {
        cJSON_Delete(root);
        return false;
    }
    /* An ok:true answer with no usable entries must not wipe a good list
     * (or its cache); count valid entries before touching s_list. */
    int valid = 0;
    cJSON *pre;
    cJSON_ArrayForEach(pre, arr) {
        cJSON *id = cJSON_GetObjectItem(pre, "id");
        cJSON *nm = cJSON_GetObjectItem(pre, "name");
        if (cJSON_IsString(id) && id->valuestring[0] &&
            cJSON_IsString(nm) && nm->valuestring[0]) valid++;
    }
    if (valid == 0 && s_count > 0) {
        set_msg("Script sent no sources");
        cJSON_Delete(root);
        return false;
    }
    picco_sources_lock();
    int n = 0;
    cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (n >= PICCO_SOURCES_MAX) break;
        picco_source_t *s = &s_list[n];
        memset(s, 0, sizeof(*s));
        bool fits = copy_str(it, "id", s->id, sizeof(s->id)) &
                    copy_str(it, "name", s->name, sizeof(s->name)) &
                    copy_str(it, "kind", s->kind, sizeof(s->kind)) &
                    copy_str(it, "url", s->url, sizeof(s->url)) &
                    copy_str(it, "search", s->search, sizeof(s->search));
        copy_str(it, "note", s->note, sizeof(s->note));   /* display only */
        s->on = cJSON_IsTrue(cJSON_GetObjectItem(it, "on"));
        s->fav = cJSON_IsTrue(cJSON_GetObjectItem(it, "fav"));
        s->custom = cJSON_IsTrue(cJSON_GetObjectItem(it, "custom"));
        bool dup = false;
        for (int i = 0; i < n && s->id[0]; i++)
            if (strcmp(s_list[i].id, s->id) == 0) dup = true;
        if (fits && !dup && s->id[0] && s->name[0]) n++;
    }
    s_count = n;
    picco_sources_unlock();
    cJSON *msg = cJSON_GetObjectItem(root, "msg");
    if (cJSON_IsString(msg)) set_msg(msg->valuestring);
    cJSON_Delete(root);
    s_status.seq++;
    return true;
}

static void save_cache(const char *json)
{
    if (!picco_sd_mounted()) return;
    mkdir(CACHE_DIR, 0755);
    /* .part + rename: power loss mid-save must not corrupt the only
     * offline copy of the sources list. */
    char part[80];
    snprintf(part, sizeof(part), "%s.part", CACHE_PATH);
    FILE *f = fopen(part, "wb");
    if (!f) return;
    bool ok = fputs(json, f) >= 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(part); return; }
    /* .bak swap: remove-first loses the only offline copy if the
     * rename then fails. */
    char bak[80];
    snprintf(bak, sizeof(bak), "%s.bak", CACHE_PATH);
    remove(bak);
    bool parked = rename(CACHE_PATH, bak) == 0;
    if (rename(part, CACHE_PATH) == 0) {
        if (parked) remove(bak);
    } else {
        if (parked) rename(bak, CACHE_PATH);
        remove(part);
    }
}

void picco_sources_load_cache(void)
{
    ensure_init();
    if (!s_list || !picco_sd_mounted()) return;
    FILE *f = fopen(CACHE_PATH, "rb");
    if (!f) return;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return; }
    long sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return; }
    if (sz > 0 && sz < 64 * 1024) {
        char *buf = (char *)heap_caps_malloc((size_t)sz + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (buf) {
            if (fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
                buf[sz] = '\0';
                if (!parse_list(buf)) ESP_LOGW(TAG, "sources cache unreadable");
            }
            free(buf);
        }
    }
    fclose(f);
}

/* One request to the script; the answer is the whole list again. */
static bool gas_list_call(const char *action, const char *extra, int timeout_ms)
{
    ensure_init();
    if (!s_list) return false;
    char *resp = picco_gas_get(action, extra, timeout_ms);
    if (!resp) {
        set_msg("No connection to the script");
        return false;
    }
    bool ok = parse_list(resp);
    if (ok) save_cache(resp);
    free(resp);
    return ok;
}

bool picco_sources_refresh_blocking(void)
{
    if (!picco_sync_configured()) return false;
    return gas_list_call("sources", NULL, 30000);
}

static void url_encode(const char *in, char *out, size_t cap)
{
    static const char HEX[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && o + 4 < cap; ++p) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
            *p == '-' || *p == '_' || *p == '.' || *p == '~') {
            out[o++] = (char)*p;
        } else {
            out[o++] = '%';
            out[o++] = HEX[*p >> 4];
            out[o++] = HEX[*p & 15];
        }
    }
    out[o] = '\0';
}

typedef enum { JOB_REFRESH, JOB_SET, JOB_ADD } job_t;

static void sources_task(void *arg)
{
    job_t job = (job_t)(intptr_t)arg;
    bool ok = false;
    if (job == JOB_REFRESH) {
        ok = gas_list_call("sources", NULL, 30000);
        if (ok) set_msg("");
    } else if (job == JOB_SET) {
        char extra[96];
        char id[sizeof(s_arg_id) * 3 + 1];
        url_encode(s_arg_id, id, sizeof(id));
        int wrote = s_arg_fav ? snprintf(extra, sizeof(extra), "&id=%s&fav=%d", id, s_arg_on ? 1 : 0)
                              : snprintf(extra, sizeof(extra), "&id=%s&on=%d", id, s_arg_on ? 1 : 0);
        if (wrote >= 0 && wrote < (int)sizeof(extra)) ok = gas_list_call("source_set", extra, 30000);
    } else {
        size_t cap = strlen(s_arg_url) * 3 + 16;
        char *extra = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (extra) {
            strcpy(extra, "&url=");
            url_encode(s_arg_url, extra + 5, cap - 5);
            /* The script reads the URL first to see whether it's a feed or a catalog. */
            ok = gas_list_call("source_add", extra, 45000);
            free(extra);
        }
        free(s_arg_url);
        s_arg_url = NULL;
    }
    s_status.ok = ok;
    s_status.busy = false;
    s_status.seq++;
    picco_task_exit();
}

static esp_err_t start_job(job_t job, const char *msg)
{
    ensure_init();
    if (!picco_sync_configured()) {
        set_msg("Sign in with Google first");
        return ESP_ERR_INVALID_STATE;
    }
    if (s_status.busy) return ESP_ERR_INVALID_STATE;
    s_status.busy = true;
    set_msg(msg);
    if (!picco_task_spawn(sources_task, "picco_src", 6144, (void *)(intptr_t)job, 3)) {
        s_status.busy = false;
        set_msg("Out of memory");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t picco_sources_refresh_start(void) { return start_job(JOB_REFRESH, "Getting your sources..."); }

esp_err_t picco_sources_set_start(const char *id, bool on)
{
    /* An over-long id truncated into s_arg_id would toggle a
     * different source on the script. */
    if (!id || !id[0] || strlen(id) >= sizeof(s_arg_id) || s_status.busy)
        return ESP_ERR_INVALID_STATE;
    if (!picco_sync_configured()) {
        set_msg("Sign in with Google first");
        return ESP_ERR_INVALID_STATE;
    }
    strlcpy(s_arg_id, id, sizeof(s_arg_id));
    s_arg_on = on;
    s_arg_fav = false;
    /* Show the change at once; the script's answer replaces it. */
    bool was = on;
    picco_sources_lock();
    for (int i = 0; i < s_count; ++i) {
        if (strcmp(s_list[i].id, id) == 0) {
            was = s_list[i].on;
            s_list[i].on = on;
        }
    }
    picco_sources_unlock();
    esp_err_t err = start_job(JOB_SET, on ? "Adding..." : "Removing...");
    if (err != ESP_OK) {   /* never sent: undo the optimistic flip */
        picco_sources_lock();
        for (int i = 0; i < s_count; ++i)
            if (strcmp(s_list[i].id, id) == 0) s_list[i].on = was;
        picco_sources_unlock();
    }
    return err;
}

esp_err_t picco_sources_fav_start(const char *id, bool fav)
{
    if (!id || !id[0] || strlen(id) >= sizeof(s_arg_id) || s_status.busy)
        return ESP_ERR_INVALID_STATE;
    if (!picco_sync_configured()) {
        set_msg("Sign in with Google first");
        return ESP_ERR_INVALID_STATE;
    }
    strlcpy(s_arg_id, id, sizeof(s_arg_id));
    s_arg_on = fav;
    s_arg_fav = true;
    bool was = fav;
    picco_sources_lock();
    for (int i = 0; i < s_count; ++i) {
        if (strcmp(s_list[i].id, id) == 0) {
            was = s_list[i].fav;
            s_list[i].fav = fav;
        }
    }
    picco_sources_unlock();
    esp_err_t err = start_job(JOB_SET, fav ? "Favoriting..." : "Unfavoriting...");
    if (err != ESP_OK) {
        picco_sources_lock();
        for (int i = 0; i < s_count; ++i)
            if (strcmp(s_list[i].id, id) == 0) s_list[i].fav = was;
        picco_sources_unlock();
    }
    return err;
}

esp_err_t picco_sources_add_start(const char *url)
{
    if (!url || !url[0] || strlen(url) > 1024 || s_status.busy)
        return ESP_ERR_INVALID_STATE;
    free(s_arg_url);
    s_arg_url = strdup(url);
    if (!s_arg_url) return ESP_ERR_NO_MEM;
    esp_err_t err = start_job(JOB_ADD, "Reading that link...");
    if (err != ESP_OK) { free(s_arg_url); s_arg_url = NULL; }
    return err;
}

void picco_sources_apply_catalogs(void)
{
    /* Start again from the built-ins and picco_config.json, then add what's on. */
    picco_opds_init();
    picco_sources_lock();
    for (int i = 0; i < s_count; ++i) {
        const picco_source_t *s = &s_list[i];
        if (s->on && strcmp(s->kind, "catalog") == 0) picco_opds_add_server(s->name, s->url, s->search);
    }
    picco_sources_unlock();
}
