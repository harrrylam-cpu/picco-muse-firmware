/*
 * BOOX Picco — the Picco Store client.
 */
#include "picco_store.h"
#include "picco_store_text.h"
#include "picco_heavy.h"
#include "picco_task.h"
#include "picco_hw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "picco_http.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "psa/crypto.h"
#include "muse_wifi.h"

static const char *TAG = "picco.store";

/* The catalog lives in the firmware's own repo, so publishing an app is a commit. */
/* dash publishes on main-fjunjr, so the store reads from there. Extra
 * sources: /sdcard/store/sources.json {"sources": ["https://.../index.json"]}
 * — any HTTPS catalog in the same format merges into the store. */
#define STORE_INDEX_URL "https://raw.githubusercontent.com/harrrylam-cpu/picco-muse-firmware/main-fjunjr/store/index.json"
#define STORE_SOURCES STORE_DIR "/sources.json"
#define STORE_MAX_SOURCES 5
#define STORE_DIR "/sdcard/store"
#define STORE_INDEX STORE_DIR "/index.json"
#define MAX_ITEM_BYTES (2 * 1024 * 1024)

static picco_store_status_t s_st;
static char s_status_kind[16] = "store";   /* store | dashboard | weather */
static volatile bool s_busy;
static bool s_text_busy;   /* text fetch or cached load; see picco_store_text.h */
/* Hung-worker abandonment: generation + start stamp. Abandon
 * bumps the gen and clears busy/heavy/text-claim; every worker
 * write (status, file swap, s_text load, finish) is gen-guarded
 * so a late worker cannot clobber its successor. */
static volatile uint32_t s_gen;
static volatile int64_t s_started_us;
static bool gen_current(uint32_t gen)
{
    return __atomic_load_n(&s_gen, __ATOMIC_ACQUIRE) == gen;
}
static int s_install_idx;
/* Weather URL (gas + percent-encoded token + coords + city) can pass
 * 512 even though each piece fits its own buffer; match the UI's
 * 768 so a valid link is never silently refused here. */
static char s_text_url[768];
static char s_text_req_kind[16] = "dashboard";  /* fetch target */
static char s_text_kind[16];                    /* kind s_text holds */
static char *s_text;

static void set_status_for(const char *kind, const char *msg)
{
    strlcpy(s_status_kind, kind, sizeof(s_status_kind));
    strlcpy(s_st.status, msg, sizeof(s_st.status));
    s_st.seq++;
    ESP_LOGI(TAG, "%s", msg);
}

static void set_status(const char *msg) { set_status_for("store", msg); }
static void set_status_gen(uint32_t gen, const char *kind, const char *msg)
{
    if (gen_current(gen)) set_status_for(kind, msg);
}

/* GET url into path; with sha (64 hex) the file must match it, else it's removed.
 * valid (optional) judges the downloaded .part before it may replace
 * path: an HTTP-200 error body must not evict the previous good copy. */
static esp_err_t fetch_to_file(const char *url, const char *path, const char *sha, size_t max,
                               bool (*valid)(const char *tmp_path),
                               int64_t task_deadline_us, uint32_t gen)
{
    if (strncmp(url, "https://", 8) != 0) return ESP_ERR_INVALID_ARG;
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .max_redirection_count = 5,
        .buffer_size = 8192,
        /* TX default is 512, but the weather/dashboard URL alone can
         * run to 768 (gas + encoded token + coords + city): the
         * request line never fit, so the fetch failed with Wi-Fi
         * fine and the UI blamed Wi-Fi. Match every other client. */
        .buffer_size_tx = 2048,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return ESP_ERR_NO_MEM;
    char tmp[200];
    /* Per-generation .part: an abandoned worker still writing
     * must not interleave with its successor's download. */
    if (snprintf(tmp, sizeof(tmp), "%s.part%u", path, (unsigned)gen) >= (int)sizeof(tmp))
        return ESP_ERR_INVALID_ARG;   /* truncated .part could clobber another file */
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        esp_http_client_cleanup(c);
        return ESP_FAIL;
    }
    psa_crypto_init();
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    bool hashing = sha && sha[0] && psa_hash_setup(&op, PSA_ALG_SHA_256) == PSA_SUCCESS;

    esp_err_t err = ESP_FAIL;
    /* Scaled by size cap: 30 s text, ~60 s catalog, 150 s install,
     * and never past the whole-task budget: STORE is not exempt
     * from the heavy claim's 180 s expiry, so every path's
     * budget (150 s, Wi-Fi wait counted inside) plus one
     * in-flight op's 20 s overshoot releases before expiry
     * (census 2026-12-29; install used to deadline at exactly
     * 180 s and cross it on the after-read check). */
    int64_t deadline_us = esp_timer_get_time() +
        (max <= 8192 ? 30000000LL : max <= 262144 ? 60000000LL : 150000000LL);
    deadline_us = picco_heavy_deadline_min(deadline_us, task_deadline_us);
    size_t total = 0;
    int64_t want = -1;
    int status = 0;
    if (!picco_http_deadline_expired(deadline_us) &&
        picco_http_open_follow_deadline(c, deadline_us) >= 0) {
        status = esp_http_client_get_status_code(c);
        if (status == 200) {
            want = esp_http_client_get_content_length(c);
            uint8_t buf[1024];   /* on the task's own stack */
            int n = 0;
            err = ESP_OK;
            while (!picco_http_deadline_expired(deadline_us) &&
                   (n = esp_http_client_read(c, (char *)buf, sizeof(buf))) > 0) {
                if (esp_timer_get_time() > deadline_us) { err = ESP_FAIL; break; }
                total += (size_t)n;
                if (total > max || fwrite(buf, 1, (size_t)n, f) != (size_t)n) { err = ESP_FAIL; break; }
                if (hashing && psa_hash_update(&op, buf, (size_t)n) != PSA_SUCCESS) { err = ESP_FAIL; break; }
            }
            if (n < 0) err = ESP_FAIL;
        }
    }
    if (fclose(f) != 0 && err == ESP_OK) err = ESP_FAIL;
    /* A truncated/empty catalog must not replace the previous good one
     * (installs are sha-checked, catalogs are not). Chunked bodies
     * report want=-1: a dropped stream also ends read()==0, so ask
     * the client whether the body actually completed. */
    if (err == ESP_OK && (total == 0 || (want >= 0 && total != (size_t)want) ||
                          (want < 0 &&
                           !esp_http_client_is_complete_data_received(c))))
        err = ESP_FAIL;
    esp_http_client_cleanup(c);

    if (hashing) {
        uint8_t d[32];
        size_t dl = 0;
        if (psa_hash_finish(&op, d, sizeof(d), &dl) != PSA_SUCCESS || dl != 32) {
            err = ESP_FAIL;
        } else if (err == ESP_OK) {
            char hex[65];
            for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", d[i]);
            if (strcasecmp(hex, sha) != 0) err = ESP_ERR_INVALID_CRC;
        }
    } else if (sha && sha[0]) {
        err = ESP_FAIL;
    }
    if (err == ESP_OK && !gen_current(gen)) err = ESP_FAIL;  /* abandoned: never swap over successor */
    if (err == ESP_OK && valid && !valid(tmp)) err = ESP_FAIL;
    if (err != ESP_OK) {
        /* Diagnose without the URL (it carries the sync token). */
        ESP_LOGW(TAG, "fetch %s failed err=%s status=%d got=%u want=%lld",
                 path, esp_err_to_name(err), status, (unsigned)total,
                 (long long)want);
        remove(tmp);
        return err;
    }
    /* FAT rename onto an existing file can fail, but removing the old
     * file first loses the previous good copy if the rename then fails
     * (SD hiccup). Park it as .bak, rename in, restore on failure —
     * and never delete a .bak that is the only copy left (canonical
     * missing after a crash mid-swap) before the new copy lands. */
    char bak[208];
    if (snprintf(bak, sizeof(bak), "%s.bak", path) >= (int)sizeof(bak)) {
        remove(tmp);
        return ESP_FAIL;
    }
    if (!picco_store_swap_in(tmp, path, bak)) {
        remove(tmp);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static void item_dest(const picco_store_item_t *it, char *out, size_t cap)
{
    if (strcmp(it->kind, "app") == 0) snprintf(out, cap, PICCO_APPS_DIR "/%s.json", it->id);
    else snprintf(out, cap, STORE_DIR "/%s/%s.json", it->kind, it->id);
}

static void ensure_dirs(void)
{
    mkdir(STORE_DIR, 0775);
    mkdir(PICCO_APPS_DIR, 0775);
    mkdir(STORE_DIR "/feeds", 0775);
    mkdir(STORE_DIR "/catalog", 0775);
    mkdir(STORE_DIR "/sleep", 0775);
}

/* *parsed (optional): the file existed and was a catalog at all,
 * even an empty one — so callers can tell "no items" from
 * "corrupt/missing, try the .bak". */
static int items_from_file(const char *path, picco_store_item_t *out, int max, int n,
                           bool *parsed)
{
    if (parsed) *parsed = false;
    FILE *f = fopen(path, "rb");
    if (!f) return n;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 64 * 1024) { fclose(f); return n; } /* parse cap: UI task reads this */
    char *buf = (char *)heap_caps_malloc((size_t)sz + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { fclose(f); return n; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(buf); return n; }   /* torn catalog: keep prior items */
    buf[got] = '\0';
    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (!root) return n;
    const cJSON *items = cJSON_GetObjectItem(root, "items");
    if (!cJSON_IsArray(items)) { cJSON_Delete(root); return n; }
    if (parsed) *parsed = true;
    const cJSON *e;
    cJSON_ArrayForEach(e, items) {
        if (n >= max) break;
        const cJSON *id = cJSON_GetObjectItem(e, "id"), *name = cJSON_GetObjectItem(e, "name"),
                    *kind = cJSON_GetObjectItem(e, "kind"), *url = cJSON_GetObjectItem(e, "url"),
                    *sha = cJSON_GetObjectItem(e, "sha256"), *desc = cJSON_GetObjectItem(e, "desc"),
                    *size = cJSON_GetObjectItem(e, "size");
        if (!cJSON_IsString(id) || !cJSON_IsString(name) || !cJSON_IsString(kind) || !cJSON_IsString(url) ||
            !cJSON_IsString(sha) || strlen(sha->valuestring) != 64)
            continue;
        /* Over-long id/url would strlcpy-truncate: two long ids sharing a
         * 31-char prefix collide on one dest path, a truncated url fails
         * its checksum confusingly. Refuse the item whole. */
        if (strlen(id->valuestring) >= sizeof(((picco_store_item_t *)0)->id) ||
            strlen(url->valuestring) >= sizeof(((picco_store_item_t *)0)->url))
            continue;
        /* ids become file names: letters, digits, - and _ only */
        bool ok = id->valuestring[0] != '\0';
        for (const char *p = id->valuestring; *p; ++p)
            if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_')) ok = false;
        /* kind becomes a directory name: whitelist it, so a hostile source
         * can't install over /sdcard/store/sources.json or escape the store. */
        if (strcmp(kind->valuestring, "app") != 0 && strcmp(kind->valuestring, "feeds") != 0 &&
            strcmp(kind->valuestring, "catalog") != 0 && strcmp(kind->valuestring, "sleep") != 0)
            continue;
        for (const char *p = sha->valuestring; *p; ++p)
            if (!((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f')||(*p>='A'&&*p<='F'))) ok = false;
        if (!ok) continue;
        for (int k = 0; k < n; ++k) if (strcmp(out[k].id, id->valuestring) == 0) { ok = false; break; }
        if (!ok) continue;   /* earlier source wins */
        picco_store_item_t *it = &out[n];
        memset(it, 0, sizeof(*it));
        strlcpy(it->id, id->valuestring, sizeof(it->id));
        strlcpy(it->name, name->valuestring, sizeof(it->name));
        strlcpy(it->kind, kind->valuestring, sizeof(it->kind));
        strlcpy(it->url, url->valuestring, sizeof(it->url));
        strlcpy(it->sha256, sha->valuestring, sizeof(it->sha256));
        if (cJSON_IsString(desc)) strlcpy(it->desc, desc->valuestring, sizeof(it->desc));
        if (cJSON_IsNumber(size) && size->valuedouble >= 0 && size->valuedouble <= 4294967295.0 &&
            size->valuedouble == (double)(uint32_t)size->valuedouble)
            it->size = (uint32_t)size->valuedouble;
        char dest[160];
        item_dest(it, dest, sizeof(dest));
        struct stat st;
        it->installed = stat(dest, &st) == 0;
        n++;
    }
    cJSON_Delete(root);
    return n;
}

int picco_store_items(picco_store_item_t *out, int max)
{
    /* Crash mid-swap parks the only catalog in .bak; a corrupt
     * canonical (torn write, HTML error page saved by an older
     * build) falls through to it too. A catalog that parses,
     * even empty, never resurrects the stale .bak. */
    bool parsed = false;
    int n = items_from_file(STORE_INDEX, out, max, 0, &parsed);
    if (!parsed) n = items_from_file(STORE_INDEX ".bak", out, max, n, NULL);
    for (int i = 1; i < STORE_MAX_SOURCES && n < max; ++i) {
        char path[72];
        snprintf(path, sizeof(path), STORE_DIR "/index_%d.json", i);
        parsed = false;
        n = items_from_file(path, out, max, n, &parsed);
        if (!parsed && n < max) {
            snprintf(path, sizeof(path), STORE_DIR "/index_%d.json.bak", i);
            n = items_from_file(path, out, max, n, NULL);
        }
    }
    return n;
}

/* A downloaded catalog must parse as one (and fit the reader's
 * 64 KB cap) before it may replace the previous good copy: an
 * HTTP-200 HTML/truncated body used to evict it, leaving an
 * empty store until the next successful refresh. */
static bool catalog_file_ok(const char *tmp_path)
{
    FILE *f = fopen(tmp_path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 64 * 1024) { fclose(f); return false; }
    char *buf = (char *)heap_caps_malloc((size_t)sz + 1,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { fclose(f); return false; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    bool ok = false;
    if (got == (size_t)sz) {
        buf[got] = '\0';
        cJSON *root = cJSON_Parse(buf);
        ok = root && cJSON_IsArray(cJSON_GetObjectItem(root, "items"));
        if (root) cJSON_Delete(root);
    }
    free(buf);
    return ok;
}

static void finish(uint32_t gen)
{
    if (gen_current(gen)) {
        /* Publish completion before clearing the starter gate:
         * clearing s_busy first let a new job spawn, then this
         * finish overwrote its s_st.busy=false and UI saw "done"
         * while it ran. A stale (abandoned) worker touches
         * nothing: busy/heavy already belong to its successor. */
        s_st.busy = false;
        s_st.seq++;
        picco_heavy_release(PICCO_HEAVY_STORE);
        __atomic_store_n((bool *)&s_busy, false, __ATOMIC_RELEASE);
    }
    picco_task_exit();
}

void picco_store_abandon_if_hung(void)
{
    if (!picco_worker_hung(s_busy, s_started_us, esp_timer_get_time()))
        return;
    ESP_LOGW(TAG, "store worker hung >175s: abandoning");
    __atomic_add_fetch(&s_gen, 1, __ATOMIC_ACQ_REL);
    s_st.busy = false;
    s_st.seq++;
    set_status_for(s_status_kind, "Timed out - tap to retry");
    picco_heavy_release(PICCO_HEAVY_STORE);
    picco_store_text_release(&s_text_busy);
    __atomic_store_n((bool *)&s_busy, false, __ATOMIC_RELEASE);
}

static void refresh_task(void *arg)
{
    uint32_t gen = (uint32_t)(uintptr_t)arg;
    if (!gen_current(gen)) finish(gen);
    /* Up to 5 catalogs under one claim: one whole-task budget,
     * not 5 x 60 s deadlines (census 2026-12-29). */
    int64_t task_deadline_us = picco_http_deadline_in_ms(150000);
    ensure_dirs();
    set_status_gen(gen, "store", "Getting the catalog...");
    esp_err_t e = fetch_to_file(STORE_INDEX_URL, STORE_INDEX, NULL,
                                128 * 1024, catalog_file_ok,
                                task_deadline_us, gen);
    int sources = 1;
    FILE *sf = fopen(STORE_SOURCES, "rb");
    if (!gen_current(gen)) { if (sf) fclose(sf); finish(gen); }
    if (!sf) {
        /* No sources.json: extra catalogs are stale, stop merging. */
        for (int i = 1; i < STORE_MAX_SOURCES; ++i) {
            char stale[72];
            snprintf(stale, sizeof(stale), STORE_DIR "/index_%d.json", i);
            remove(stale);
            snprintf(stale, sizeof(stale), STORE_DIR "/index_%d.json.bak", i);
            remove(stale);
        }
    } else {
        char sbuf[2048];
        size_t got = fread(sbuf, 1, sizeof(sbuf) - 1, sf);
        int extra = fgetc(sf);   /* over-long file: don't parse a prefix */
        fclose(sf);
        sbuf[got] = '\0';
        cJSON *root = extra == EOF ? cJSON_Parse(sbuf) : NULL;
        const cJSON *arr = root ? cJSON_GetObjectItem(root, "sources") : NULL;
        if (cJSON_IsArray(arr)) {
            /* Fetch in place (a failed fetch keeps the old catalog);
             * only slots past the parsed list are dropped, so a
             * shrunk sources.json stops merging without a failed
             * refresh wiping every extra source. */
            const cJSON *u;
            cJSON_ArrayForEach(u, arr) {
                if (sources >= STORE_MAX_SOURCES) break;
                if (!cJSON_IsString(u)) continue;
                char path[64];
                snprintf(path, sizeof(path), STORE_DIR "/index_%d.json", sources);
                if (!gen_current(gen)) break;
                fetch_to_file(u->valuestring, path, NULL, 128 * 1024,
                              catalog_file_ok, task_deadline_us, gen);
                sources++;
            }
            for (int i = sources; i < STORE_MAX_SOURCES; ++i) {
                char stale[72];
                snprintf(stale, sizeof(stale), STORE_DIR "/index_%d.json", i);
                remove(stale);
                snprintf(stale, sizeof(stale),
                         STORE_DIR "/index_%d.json.bak", i);
                remove(stale);
            }
        }
        /* Unparseable sources.json: keep the extra catalogs as-is
         * rather than deleting them on a guess. */
        if (root) cJSON_Delete(root);
    }
    char msg[96];
    if (e == ESP_OK) snprintf(msg, sizeof(msg), "Catalog up to date (%d source%s)", sources, sources == 1 ? "" : "s");
    else strlcpy(msg, "Couldn't reach the store (Wi-Fi?)", sizeof(msg));
    set_status_gen(gen, "store", msg);
    finish(gen);
}

static void install_task(void *arg)
{
    uint32_t gen = (uint32_t)(uintptr_t)arg;
    if (!gen_current(gen)) finish(gen);
    /* PSRAM, not a static: internal RAM is what the UI and radios need. */
    picco_store_item_t *items = (picco_store_item_t *)heap_caps_calloc(PICCO_STORE_MAX, sizeof(picco_store_item_t), MALLOC_CAP_SPIRAM);
    int n = items ? picco_store_items(items, PICCO_STORE_MAX) : 0;
    if (s_install_idx < 0 || s_install_idx >= n) {
        free(items);
        set_status_gen(gen, "store", "Not in the catalog");
        finish(gen);
    }
    const picco_store_item_t *it = &items[s_install_idx];
    ensure_dirs();
    char dest[160], msg[96];
    item_dest(it, dest, sizeof(dest));
    snprintf(msg, sizeof(msg), "Installing %.40s...", it->name);
    set_status_gen(gen, "store", msg);
    esp_err_t e = fetch_to_file(it->url, dest, it->sha256, MAX_ITEM_BYTES, NULL,
                                picco_http_deadline_in_ms(150000), gen);
    if (e == ESP_OK) snprintf(msg, sizeof(msg), "Installed %.40s", it->name);
    else if (e == ESP_ERR_INVALID_CRC) snprintf(msg, sizeof(msg), "%.40s failed its checksum", it->name);
    else snprintf(msg, sizeof(msg), "Couldn't download %.40s", it->name);
    set_status_gen(gen, "store", msg);
    free(items);
    finish(gen);
}

/* Load <kind>.txt into s_text without ever freeing it: the UI draws
 * picco_store_text_for() concurrently, so a free/realloc would leave a
 * redraw reading freed memory. One 4097-byte allocation for the life
 * of the process, refreshed via a temp buffer + memcpy. A missing
 * cache clears the text: the other app's page must not stand in. */
static bool load_text_file(const char *path, const char *kind)
{
    char *tmp = (char *)calloc(1, 4097);
    if (!tmp) {
        s_text_kind[0] = '\0';   /* hide whatever kind was loaded */
        return false;
    }
    size_t got = 0;
    bool found = false;
    FILE *f = fopen(path, "rb");
    if (f) {
        got = fread(tmp, 1, 4096, f);
        /* Over-long (hand-placed) file: a truncated prefix is not
         * the saved copy; and a canonical that fails the same
         * judge fetch applies (HTML error page, torn write) must
         * not stand in for it either. Both fall to the .bak. */
        bool over = got == 4096 && fgetc(f) != EOF;
        fclose(f);
        tmp[got] = '\0';
        bool ok = !over && got > 0 &&
                  (strcmp(kind, "weather") == 0
                       ? picco_store_weather_text_ok(tmp)
                       : picco_store_dashboard_text_ok(tmp));
        if (ok) found = true;
        else got = 0;
    }
    if (got == 0) {
        /* Crash mid-swap parks the only saved copy in .bak (and an
         * empty canonical is no copy at all): read it instead of
         * showing "no saved weather" until the next fetch. */
        char bak[80];
        if (snprintf(bak, sizeof(bak), "%s.bak", path) < (int)sizeof(bak)) {
            FILE *bf = fopen(bak, "rb");
            if (bf) {
                got = fread(tmp, 1, 4096, bf);
                bool over = got == 4096 && fgetc(bf) != EOF;
                fclose(bf);
                tmp[got] = '\0';
                bool ok = !over && got > 0 &&
                          (strcmp(kind, "weather") == 0
                               ? picco_store_weather_text_ok(tmp)
                               : picco_store_dashboard_text_ok(tmp));
                if (ok) found = true;
                else got = 0;
            }
        }
    }
    tmp[got] = '\0';
    if (!s_text) s_text = (char *)calloc(1, 4097);
    if (!s_text) {
        s_text_kind[0] = '\0';
        free(tmp);
        return false;
    }
    memcpy(s_text, tmp, got + 1);
    strlcpy(s_text_kind, kind, sizeof(s_text_kind));
    free(tmp);
    return found;
}

/* Weather/dashboard replies are judged before they may replace
 * the saved copy: the script answers 200 with error text when
 * Open-Meteo (or the token) fails, and a dashboard URL can
 * answer 200 with a sign-in HTML page or a blank body. */
static bool text_file_judge(const char *tmp_path, bool weather)
{
    FILE *f = fopen(tmp_path, "rb");
    if (!f) return false;
    /* Heap, not stack: this runs nested inside fetch_to_file on
     * the store task's 8 KB stack. */
    char *buf = (char *)calloc(1, 4097);
    if (!buf) {
        fclose(f);
        return false;
    }
    size_t got = fread(buf, 1, 4096, f);
    fclose(f);
    buf[got] = '\0';
    bool ok = weather ? picco_store_weather_text_ok(buf)
                      : picco_store_dashboard_text_ok(buf);
    free(buf);
    return ok;
}

static bool weather_file_ok(const char *tmp_path)
{
    return text_file_judge(tmp_path, true);
}

static bool dashboard_file_ok(const char *tmp_path)
{
    return text_file_judge(tmp_path, false);
}

static void text_task(void *arg)
{
    uint32_t gen = (uint32_t)(uintptr_t)arg;
    if (!gen_current(gen)) finish(gen);
    /* Per-job copies: a successor must not rewrite this job's
     * URL/kind under it after abandonment. */
    char kind[16];
    char url[sizeof(s_text_url)];
    strlcpy(kind, s_text_req_kind, sizeof(kind));
    strlcpy(url, s_text_url, sizeof(url));
    set_status_gen(gen, kind, "Loading...");
    char path[64];
    snprintf(path, sizeof(path), STORE_DIR "/%s.txt", kind);
    ensure_dirs();
    /* Cached fallback for THIS app shows instantly / offline. */
    if (gen_current(gen) && strcmp(s_text_kind, kind) != 0)
        load_text_file(path, kind);
    /* Weather must wake Wi-Fi itself (Harry: "couldn't load
     * Wi-Fi"): radio may be napping after sleep. Un-nap, re-apply
     * saved network, wait for association, then fetch; one retry
     * after a fresh apply if the first attempt still fails. */
    /* Whole-task budget, Wi-Fi waits counted inside: two
     * attempts of (20 s wait + fetch) used to cross the heavy
     * claim's 180 s expiry on the normal Apps Script redirect
     * (census 2026-12-29). */
    int64_t task_deadline_us = picco_http_deadline_in_ms(150000);
    esp_err_t e = ESP_FAIL;
    for (int attempt = 0; attempt < 2 && e != ESP_OK &&
                    !picco_http_deadline_expired(task_deadline_us);
         attempt++) {
        muse_wifi_nap(false);
        muse_wifi_apply();
        for (int i = 0; i < 40 && !muse_wifi_connected() &&
                        !picco_http_deadline_expired(task_deadline_us);
             i++)
            vTaskDelay(pdMS_TO_TICKS(500));
        /* No association after the wake wait (offline outside):
         * a fetch can only burn its 20 s timeout holding the
         * heavy slot over the readable saved copy. Skip it; the
         * second attempt still re-applies in case association
         * just needed another nudge. */
        if (!muse_wifi_connected()) continue;
        if (!gen_current(gen)) break;
        e = fetch_to_file(url, path, NULL, 4096,
                          strcmp(kind, "weather") == 0 ? weather_file_ok
                                                        : dashboard_file_ok,
                          task_deadline_us, gen);
    }
    if (!gen_current(gen)) finish(gen);  /* successor owns text/status/claim */
    if (e == ESP_OK && !load_text_file(path, kind)) e = ESP_FAIL;
    set_status_gen(gen, kind, e == ESP_OK ? "Updated"
               : (strcmp(s_text_kind, kind) == 0 && s_text && s_text[0])
                     ? "Couldn't refresh - showing saved copy"
                     : "Couldn't load (Wi-Fi?)");
    picco_store_text_release(&s_text_busy);
    finish(gen);
}

static esp_err_t spawn(TaskFunction_t fn, const char *name, const char *kind)
{
    /* Atomic busy first (the plain check-then-set let two starters
     * both through), then the heavy slot: store/weather/dashboard
     * TLS used to overlap auto-sync/cards/OTA, which only the tap
     * gate checked. Weather/dashboard keep their saved copy on a
     * busy refusal; the status says who is running. */
    if (__atomic_exchange_n((bool *)&s_busy, true, __ATOMIC_ACQ_REL))
        return ESP_ERR_INVALID_STATE;
    if (!picco_sd_mounted()) {
        __atomic_store_n((bool *)&s_busy, false, __ATOMIC_RELEASE);
        set_status_for(kind, "Insert a microSD card");
        return ESP_ERR_INVALID_STATE;
    }
    if (!picco_heavy_claim(PICCO_HEAVY_STORE)) {
        char m[80];
        snprintf(m, sizeof(m), "Busy: %s running - try again in a bit",
                 picco_heavy_name(picco_heavy_owner()));
        __atomic_store_n((bool *)&s_busy, false, __ATOMIC_RELEASE);
        set_status_for(kind, m);
        return ESP_ERR_INVALID_STATE;
    }
    s_st.busy = true;
    uint32_t gen = __atomic_add_fetch(&s_gen, 1, __ATOMIC_ACQ_REL);
    s_started_us = esp_timer_get_time();
    if (!picco_task_spawn(fn, name, 8192, (void *)(uintptr_t)gen, 3)) {
        picco_heavy_release(PICCO_HEAVY_STORE);
        __atomic_store_n((bool *)&s_busy, false, __ATOMIC_RELEASE);
        s_st.busy = false;
        set_status_for(kind, "Out of memory - try again in a bit");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t picco_store_refresh_start(void) { return spawn(refresh_task, "picco_store", "store"); }

esp_err_t picco_store_install_start(int idx)
{
    /* Check busy BEFORE writing the shared arg: a second tap while a job
     * runs must not clobber the running job's argument. */
    if (s_busy) return ESP_ERR_INVALID_STATE;
    s_install_idx = idx;
    return spawn(install_task, "picco_inst", "store");
}

esp_err_t picco_store_remove(int idx)
{
    if (s_busy) return ESP_ERR_INVALID_STATE;   /* don't race an install of the same item */
    picco_store_item_t *items = (picco_store_item_t *)heap_caps_calloc(PICCO_STORE_MAX, sizeof(picco_store_item_t), MALLOC_CAP_SPIRAM);
    if (!items) return ESP_ERR_NO_MEM;
    int n = picco_store_items(items, PICCO_STORE_MAX);
    esp_err_t r = ESP_ERR_INVALID_ARG;
    if (idx >= 0 && idx < n) {
        char dest[160];
        item_dest(&items[idx], dest, sizeof(dest));
        r = remove(dest) == 0 ? ESP_OK : ESP_FAIL;
    }
    free(items);
    return r;
}

esp_err_t picco_store_fetch_text_start_as(const char *url, const char *kind)
{
    if (!kind || (strcmp(kind, "dashboard") != 0 &&
                  strcmp(kind, "weather") != 0))
        return ESP_ERR_INVALID_ARG;
    if (!url || strncmp(url, "https://", 8) != 0 || strlen(url) >= sizeof(s_text_url))
        return ESP_ERR_INVALID_ARG;   /* a truncated URL fails mysteriously; refuse it whole */
    /* Claim the text buffer first: text_task holds a pointer into
     * s_text_url for the whole fetch, so overwriting it mid-fetch
     * would mix two URLs, and a cached load must not read the
     * saved file while the fetch replaces it. The claim is held
     * by text_task until it ends; any refusal here releases it. */
    if (!picco_store_text_claim(&s_text_busy))
        return ESP_ERR_INVALID_STATE;
    if (s_busy) {   /* catalog/install job: saved copy still loads */
        picco_store_text_release(&s_text_busy);
        return ESP_ERR_INVALID_STATE;
    }
    strlcpy(s_text_url, url, sizeof(s_text_url));
    strlcpy(s_text_req_kind, kind, sizeof(s_text_req_kind));
    esp_err_t e = spawn(text_task, "picco_dash", kind);
    if (e != ESP_OK) picco_store_text_release(&s_text_busy);
    return e;
}

esp_err_t picco_store_fetch_text_start(const char *url)
{
    return picco_store_fetch_text_start_as(url, "dashboard");
}

const char *picco_store_text(void) { return s_text ? s_text : ""; }

const char *picco_store_text_for(const char *kind)
{
    if (!kind || strcmp(s_text_kind, kind) != 0) return "";
    return s_text ? s_text : "";
}

bool picco_store_load_cached_text(const char *kind)
{
    if (!kind || (strcmp(kind, "dashboard") != 0 &&
                  strcmp(kind, "weather") != 0))
        return false;
    if (strcmp(s_text_kind, kind) == 0) return s_text && s_text[0];
    /* Only a running text fetch blocks the saved copy; a catalog
     * refresh/install (s_busy) never touches <kind>.txt, and
     * refusing here showed "No saved weather yet" over a good
     * saved copy during rapid app switching. */
    if (!picco_store_text_claim(&s_text_busy)) return false;
    char path[64];
    snprintf(path, sizeof(path), STORE_DIR "/%s.txt", kind);
    bool ok = load_text_file(path, kind) && s_text && s_text[0];
    picco_store_text_release(&s_text_busy);
    return ok;
}

void picco_store_get_status(picco_store_status_t *out)
{
    if (!out) return;
    *out = s_st;
    picco_store_status_sane(out->status, sizeof(out->status));
}

void picco_store_get_status_for(const char *kind, picco_store_status_t *out)
{
    if (!out) return;
    *out = s_st;
    picco_store_status_sane(out->status, sizeof(out->status));
    if (!kind || strcmp(s_status_kind, kind) != 0) {
        /* Another job's progress is not this app's: blank status,
         * and not "busy" either (the page offers tap-to-refresh,
         * which the heavy gate explains). seq still passes through
         * so the page redraws when its own job lands. */
        out->busy = false;
        out->status[0] = '\0';
    }
}
