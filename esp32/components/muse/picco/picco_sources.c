/*
 * Picco sources: news feeds and catalogs, kept in your Apps Script and cached on the card.
 */

#include "picco_sources.h"
#include "picco_sources_parse.h"
#include "picco_heavy.h"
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
static StaticSemaphore_t s_lock_buf;
static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_call_buf;
static SemaphoreHandle_t s_call_lock;   /* one script call at a time */
static picco_sources_status_t s_status;

/* What the background task does next. */
static char s_arg_id[24];
static bool s_arg_on;
static bool s_arg_fav;   /* JOB_SET: favorite toggle instead of on/off */
static char *s_arg_url;

static int s_init_state;   /* 0 uninit, 1 creating, 2 ready (atomic) */
static void ensure_init(void)
{
    /* First callers race (UI boot load vs sync-task refresh): a plain
     * if(!s_lock) create reinitialised the static mutex buffers under
     * a holder, and two s_list callocs leaked one list while readers
     * could see the pointer swap. One creator (atomic claim, the
     * muse_text pattern); the calloc stays outside any spinlock.
     * A failed calloc resets to uninit so a later call retries. */
    for (;;) {
        int state = __atomic_load_n(&s_init_state, __ATOMIC_ACQUIRE);
        if (state == 2) return;
        if (state == 1) { vTaskDelay(1); continue; }
        int expected = 0;
        if (!__atomic_compare_exchange_n(&s_init_state, &expected, 1, false,
                                         __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            continue;
        if (!s_lock) s_lock = xSemaphoreCreateMutexStatic(&s_lock_buf);
        if (!s_call_lock) s_call_lock = xSemaphoreCreateMutexStatic(&s_call_buf);
        if (!s_list) {
            s_list = (picco_source_t *)heap_caps_calloc(
                PICCO_SOURCES_MAX, sizeof(picco_source_t),
                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        if (!s_list) vTaskDelay(10);   /* don't let waiters spin on OOM */
        __atomic_store_n(&s_init_state, s_list ? 2 : 0, __ATOMIC_RELEASE);
        return;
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
    if (!out) return;
    picco_sources_lock();   /* never a torn msg/seq pair */
    *out = s_status;
    picco_sources_unlock();
}

/* Callers must not hold the list lock. */
static void set_msg(const char *msg)
{
    picco_sources_lock();
    strlcpy(s_status.msg, msg ? msg : "", sizeof(s_status.msg));
    s_status.seq++;
    picco_sources_unlock();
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

/* Parse {"ok":true,"sources":[...]} into the list. Returns false if it isn't one.
 * Entries land in a scratch list first: an answer whose entries are all
 * unusable (over-long names, unknown kinds, dead URLs) must not wipe a
 * good list, and readers never see a half-parsed one. */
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
    picco_source_t *tmp = (picco_source_t *)heap_caps_calloc(
        PICCO_SOURCES_MAX, sizeof(picco_source_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tmp) {
        cJSON_Delete(root);
        return false;
    }
    int n = 0;
    cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (n >= PICCO_SOURCES_MAX) break;
        if (!cJSON_IsObject(it)) continue;
        picco_source_t *e = &tmp[n];
        bool fits = copy_str(it, "id", e->id, sizeof(e->id)) &
                    copy_str(it, "name", e->name, sizeof(e->name)) &
                    copy_str(it, "url", e->url, sizeof(e->url));
        cJSON *kind = cJSON_GetObjectItem(it, "kind");
        bool kind_ok = cJSON_IsString(kind) &&
                       picco_src_kind(kind->valuestring, e->kind, sizeof(e->kind));
        /* A search template that doesn't fit or lacks {q} is dropped,
         * not the catalog: the OPDS default template takes over. */
        if (!copy_str(it, "search", e->search, sizeof(e->search)) ||
            (e->search[0] && !picco_src_url_ok(e->search, true)))
            e->search[0] = '\0';
        cJSON *note = cJSON_GetObjectItem(it, "note");
        if (cJSON_IsString(note))
            picco_src_copy_trunc(e->note, sizeof(e->note), note->valuestring);
        picco_src_clean(e->name);
        picco_src_clean(e->note);
        e->on = cJSON_IsTrue(cJSON_GetObjectItem(it, "on"));
        e->fav = cJSON_IsTrue(cJSON_GetObjectItem(it, "fav"));
        e->custom = cJSON_IsTrue(cJSON_GetObjectItem(it, "custom"));
        bool dup = false;
        for (int i = 0; i < n; i++)
            if (strcmp(tmp[i].id, e->id) == 0) dup = true;
        if (fits && kind_ok && !dup && picco_src_id_ok(e->id) && e->name[0] &&
            picco_src_url_ok(e->url, false))
            n++;
        else
            memset(e, 0, sizeof(*e));
    }
    /* An empty array is a real "no sources" answer and clears the
     * list; a non-empty array whose entries are ALL unusable is a
     * broken answer: keep the old list and, in gas_list_call, keep
     * the old cache file too (returning true here used to overwrite
     * the good offline copy with the unusable one at boot, when
     * s_count was still 0). */
    if (n == 0 && cJSON_GetArraySize(arr) > 0) {
        set_msg("Script sent no usable sources");
        free(tmp);
        cJSON_Delete(root);
        return false;
    }
    picco_sources_lock();
    memcpy(s_list, tmp, sizeof(picco_source_t) * PICCO_SOURCES_MAX);
    s_count = n;
    picco_sources_unlock();
    free(tmp);
    cJSON *msg = cJSON_GetObjectItem(root, "msg");
    if (cJSON_IsString(msg) && msg->valuestring[0]) set_msg(msg->valuestring);
    else {
        picco_sources_lock();
        s_status.seq++;
        picco_sources_unlock();
    }
    cJSON_Delete(root);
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

static bool load_cache_file(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) ||
        st.st_size <= 0 || st.st_size >= 64 * 1024)
        return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char *buf = (char *)heap_caps_malloc((size_t)st.st_size + 1,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool ok = false;
    if (buf) {
        if (fread(buf, 1, (size_t)st.st_size, f) == (size_t)st.st_size) {
            buf[st.st_size] = '\0';
            ok = parse_list(buf);
        }
        free(buf);
    }
    fclose(f);
    return ok;
}

void picco_sources_load_cache(void)
{
    ensure_init();
    if (!s_list || !picco_sd_mounted()) return;
    if (load_cache_file(CACHE_PATH)) return;
    /* A torn main copy falls back to the .bak the swap parked. */
    char bak[80];
    snprintf(bak, sizeof(bak), "%s.bak", CACHE_PATH);
    if (!load_cache_file(bak))
        ESP_LOGW(TAG, "sources cache unreadable");
}

/* One request to the script; the answer is the whole list again. */
static bool gas_list_call(const char *action, const char *extra, int timeout_ms)
{
    ensure_init();
    if (!s_list) return false;
    /* Serialize every script call: the sync task's end-of-sync refresh
     * and a UI toggle/add must never overlap (two TLS jobs, one .part
     * cache file, and a stale refresh answer overwriting a toggle). */
    xSemaphoreTake(s_call_lock, portMAX_DELAY);
    char *resp = picco_gas_get(action, extra, timeout_ms);
    bool ok = false;
    if (!resp) {
        set_msg("No connection to the script");
    } else {
        ok = parse_list(resp);
        if (ok) save_cache(resp);
        free(resp);
    }
    xSemaphoreGive(s_call_lock);
    return ok;
}

bool picco_sources_refresh_blocking(void)
{
    if (!picco_sync_configured()) return false;
    return gas_list_call("sources", NULL, 30000);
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
        picco_src_url_encode(s_arg_id, id, sizeof(id));
        int wrote = s_arg_fav ? snprintf(extra, sizeof(extra), "&id=%s&fav=%d", id, s_arg_on ? 1 : 0)
                              : snprintf(extra, sizeof(extra), "&id=%s&on=%d", id, s_arg_on ? 1 : 0);
        if (wrote >= 0 && wrote < (int)sizeof(extra)) ok = gas_list_call("source_set", extra, 30000);
    } else {
        size_t cap = strlen(s_arg_url) * 3 + 16;
        char *extra = (char *)heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (extra) {
            strcpy(extra, "&url=");
            picco_src_url_encode(s_arg_url, extra + 5, cap - 5);
            /* The script reads the URL first to see whether it's a feed or a catalog. */
            ok = gas_list_call("source_add", extra, 45000);
            free(extra);
        }
        free(s_arg_url);
        s_arg_url = NULL;
    }
    picco_heavy_release(PICCO_HEAVY_SOURCES);   /* before busy clears */
    picco_sources_lock();
    s_status.ok = ok;
    s_status.busy = false;
    s_status.seq++;
    picco_sources_unlock();
    picco_task_exit();
}

/* Busy check-and-set under the lock. Starters that write the shared
 * s_arg_* job arguments reserve FIRST: the old unlocked s_status.busy
 * peek let a second starter overwrite s_arg_id / free s_arg_url under
 * a running worker before start_job noticed busy and refused it. */
static bool reserve_busy(void)
{
    ensure_init();
    picco_sources_lock();
    bool already = s_status.busy;
    if (!already) s_status.busy = true;
    picco_sources_unlock();
    return !already;
}
static void unreserve_busy(void)
{
    picco_sources_lock();
    s_status.busy = false;
    picco_sources_unlock();
}

static esp_err_t start_job(job_t job, const char *msg, bool reserved)
{
    ensure_init();
    if (!picco_sync_configured()) {
        if (reserved) unreserve_busy();
        set_msg("Sign in with Google first");
        return ESP_ERR_INVALID_STATE;
    }
    if (!reserved && !reserve_busy()) return ESP_ERR_INVALID_STATE;
    /* One heavy TLS job at a time: a sources fetch must not overlap
     * sync/dash/cards (opening Sync & Sources auto-refreshes). */
    if (!picco_heavy_claim(PICCO_HEAVY_SOURCES)) {
        char busy_msg[72];
        snprintf(busy_msg, sizeof(busy_msg), "Busy: %s running - try again in a bit",
                 picco_heavy_name(picco_heavy_owner()));
        unreserve_busy();
        set_msg(busy_msg);
        return ESP_ERR_INVALID_STATE;
    }
    set_msg(msg);
    if (!picco_task_spawn(sources_task, "picco_src", 6144, (void *)(intptr_t)job, 3)) {
        picco_heavy_release(PICCO_HEAVY_SOURCES);
        unreserve_busy();
        set_msg("Out of memory");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t picco_sources_refresh_start(void) { return start_job(JOB_REFRESH, "Getting your sources...", false); }

esp_err_t picco_sources_set_start(const char *id, bool on)
{
    /* An over-long id truncated into s_arg_id would toggle a
     * different source on the script. */
    if (!id || !id[0] || strlen(id) >= sizeof(s_arg_id))
        return ESP_ERR_INVALID_STATE;
    if (!picco_sync_configured()) {
        set_msg("Sign in with Google first");
        return ESP_ERR_INVALID_STATE;
    }
    if (!reserve_busy()) return ESP_ERR_INVALID_STATE;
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
    esp_err_t err = start_job(JOB_SET, on ? "Adding..." : "Removing...", true);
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
    if (!id || !id[0] || strlen(id) >= sizeof(s_arg_id))
        return ESP_ERR_INVALID_STATE;
    if (!picco_sync_configured()) {
        set_msg("Sign in with Google first");
        return ESP_ERR_INVALID_STATE;
    }
    if (!reserve_busy()) return ESP_ERR_INVALID_STATE;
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
    esp_err_t err = start_job(JOB_SET, fav ? "Favoriting..." : "Unfavoriting...", true);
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
    if (!url || !url[0] || strlen(url) > 1024)
        return ESP_ERR_INVALID_STATE;
    if (!picco_src_add_url_ok(url)) {
        set_msg("That does not look like a link");
        return ESP_ERR_INVALID_ARG;
    }
    if (!reserve_busy()) return ESP_ERR_INVALID_STATE;
    free(s_arg_url);
    s_arg_url = strdup(url);
    if (!s_arg_url) { unreserve_busy(); return ESP_ERR_NO_MEM; }
    esp_err_t err = start_job(JOB_ADD, "Reading that link...", true);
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
