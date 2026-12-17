/*
 * BOOX Picco — read news articles (see picco_newsread.h).
 *
 * /sdcard/.picco_state/news_read.txt  "<epoch> <path>" per article read, not yet deleted
 * /sdcard/.picco_state/news_gone.txt  "<path>" per article deleted after reading (sync skips them)
 */
#include "picco_newsread.h"
#include "picco_hw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "picco.newsread";

#define READ_FILE "/sdcard/.picco_state/news_read.txt"
#define GONE_FILE "/sdcard/.picco_state/news_gone.txt"
#define GONE_MAX_BYTES (48 * 1024)   /* Drive drops news after 7 days: older names can go */
#define MAX_READ 64

typedef struct { long long when; char path[192]; } read_t;

static read_t *s_read;          /* PSRAM */
static int s_n;
static bool s_loaded;
static SemaphoreHandle_t s_lock;

static void lock(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    xSemaphoreTake(s_lock, portMAX_DELAY);
}
static void unlock(void) { xSemaphoreGive(s_lock); }

static bool is_news(const char *path) { return path && strncmp(path, "/sdcard/news/", 13) == 0; }

static void load(void)
{
    if (s_loaded || !picco_sd_mounted()) return;
    if (!s_read) s_read = (read_t *)heap_caps_calloc(MAX_READ, sizeof(read_t), MALLOC_CAP_SPIRAM);
    if (!s_read) return;
    s_loaded = true;
    s_n = 0;
    FILE *f = fopen(READ_FILE, "r");
    if (!f) return;
    char line[224];
    while (s_n < MAX_READ && fgets(line, sizeof(line), f)) {
        char *sp = strchr(line, ' ');
        if (!sp) continue;
        *sp = '\0';
        char *p = sp + 1;
        p[strcspn(p, "\r\n")] = '\0';
        if (!is_news(p)) continue;
        s_read[s_n].when = atoll(line);
        strlcpy(s_read[s_n].path, p, sizeof(s_read[s_n].path));
        s_n++;
    }
    fclose(f);
}

static void save(void)
{
    mkdir("/sdcard/.picco_state", 0775);
    FILE *f = fopen(READ_FILE, "w");
    if (!f) return;
    for (int i = 0; i < s_n; ++i) fprintf(f, "%lld %s\n", s_read[i].when, s_read[i].path);
    fclose(f);
}

static void note_gone(const char *path)
{
    struct stat st;
    if (stat(GONE_FILE, &st) == 0 && st.st_size > GONE_MAX_BYTES) {
        /* Keep the newer half. */
        FILE *in = fopen(GONE_FILE, "r");
        char *buf = in ? (char *)heap_caps_malloc((size_t)st.st_size + 1, MALLOC_CAP_SPIRAM) : NULL;
        if (buf) {
            size_t n = fread(buf, 1, (size_t)st.st_size, in);
            buf[n] = '\0';
            char *half = strchr(buf + n / 2, '\n');
            FILE *out = fopen(GONE_FILE, "w");
            if (out && half) fputs(half + 1, out);
            if (out) fclose(out);
        }
        if (in) fclose(in);
        free(buf);
    }
    FILE *f = fopen(GONE_FILE, "a");
    if (!f) return;
    fprintf(f, "%s\n", path + 8);   /* "news/...", as the sync list names it */
    fclose(f);
}

void picco_news_mark_read(const char *path)
{
    if (!is_news(path)) return;
    lock();
    load();
    bool have = false;
    for (int i = 0; i < s_n && !have; ++i) have = strcmp(s_read[i].path, path) == 0;
    if (!have && s_read) {
        if (s_n == MAX_READ) {   /* full: the oldest goes now */
            remove(s_read[0].path);
            note_gone(s_read[0].path);
            memmove(&s_read[0], &s_read[1], sizeof(read_t) * (MAX_READ - 1));
            s_n--;
        }
        s_read[s_n].when = (long long)time(NULL);
        strlcpy(s_read[s_n].path, path, sizeof(s_read[s_n].path));
        s_n++;
        save();
    }
    unlock();
}

bool picco_news_is_read(const char *path)
{
    if (!is_news(path)) return false;
    lock();
    load();
    bool have = false;
    for (int i = 0; i < s_n && !have; ++i) have = strcmp(s_read[i].path, path) == 0;
    unlock();
    return have;
}

int picco_news_purge(const char *keep_path)
{
    lock();
    load();
    long long now = (long long)time(NULL);
    int deleted = 0, w = 0;
    for (int i = 0; i < s_n; ++i) {
        bool open = keep_path && strcmp(s_read[i].path, keep_path) == 0;
        /* A clock that jumped backwards (it was set) restarts the minute rather than keeping it forever. */
        if (s_read[i].when > now) s_read[i].when = now;
        if (!open && now - s_read[i].when >= PICCO_NEWS_DELETE_AFTER_S) {
            if (remove(s_read[i].path) == 0) ESP_LOGI(TAG, "read, deleted: %s", s_read[i].path + 13);
            note_gone(s_read[i].path);
            deleted++;
            continue;
        }
        if (w != i) s_read[w] = s_read[i];
        w++;
    }
    s_n = w;
    if (deleted) save();
    unlock();
    return deleted;
}

void picco_news_delete_now(const char *path)
{
    if (!is_news(path)) return;
    lock();
    load();
    int w = 0;
    for (int i = 0; i < s_n; ++i) {
        if (strcmp(s_read[i].path, path) == 0) continue;
        if (w != i) s_read[w] = s_read[i];
        w++;
    }
    bool listed = w != s_n;
    s_n = w;
    if (remove(path) == 0) ESP_LOGI(TAG, "trashed: %s", path + 13);
    note_gone(path);
    if (listed) save();
    unlock();
}

int picco_news_delete_all_read(void)
{
    lock();
    load();
    int deleted = 0;
    for (int i = 0; i < s_n; ++i) {
        if (remove(s_read[i].path) == 0) deleted++;
        note_gone(s_read[i].path);
    }
    if (s_n) { s_n = 0; save(); }
    unlock();
    ESP_LOGI(TAG, "cleared %d read articles", deleted);
    return deleted;
}

#define LIB_GONE_FILE "/sdcard/.picco_state/lib_gone.txt"   /* books and manga: never pruned */

void picco_lib_note_deleted(const char *path, bool is_dir)
{
    if (!path || strncmp(path, "/sdcard/", 8) != 0) return;
    lock();
    mkdir("/sdcard/.picco_state", 0775);
    FILE *f = fopen(LIB_GONE_FILE, "a");
    if (f) {
        fprintf(f, "%s%s\n", path + 8, is_dir ? "/" : "");   /* a folder: everything inside it */
        fclose(f);
    }
    unlock();
}

/* A deleted list, read once and kept until its file changes ("\n" + lines). */
typedef struct { const char *file; char *buf; off_t size; time_t mtime; } gone_list_t;
static gone_list_t s_lists[2] = {{GONE_FILE, NULL, -1, 0}, {LIB_GONE_FILE, NULL, -1, 0}};

static void gone_refresh(gone_list_t *g)
{
    struct stat st;
    if (stat(g->file, &st) != 0) {
        free(g->buf);
        g->buf = NULL;
        g->size = -1;
        return;
    }
    if (g->buf && st.st_size == g->size && st.st_mtime == g->mtime) return;
    free(g->buf);
    g->size = -1;
    g->buf = (char *)heap_caps_malloc((size_t)st.st_size + 2, MALLOC_CAP_SPIRAM);
    FILE *f = g->buf ? fopen(g->file, "r") : NULL;
    if (!f) {
        free(g->buf);
        g->buf = NULL;
        return;
    }
    g->buf[0] = '\n';
    size_t n = fread(g->buf + 1, 1, (size_t)st.st_size, f);
    g->buf[n + 1] = '\0';
    fclose(f);
    g->size = st.st_size;
    g->mtime = st.st_mtime;
}

static bool gone_has(const gone_list_t *g, const char *rel)
{
    if (!g->buf) return false;
    /* each line: an exact path, or a folder ("manga/Series/") that rel is inside */
    for (const char *line = g->buf + 1; *line;) {
        const char *nl = strchr(line, '\n');
        size_t len = nl ? (size_t)(nl - line) : strlen(line);
        if (len && line[len - 1] == '\r') len--;
        if (len) {
            bool folder = line[len - 1] == '/';
            if (folder ? strncmp(rel, line, len) == 0 : (strlen(rel) == len && strncmp(rel, line, len) == 0))
                return true;
        }
        if (!nl) break;
        line = nl + 1;
    }
    return false;
}

bool picco_was_deleted(const char *rel_path)
{
    if (!rel_path) return false;
    lock();
    bool found = false;
    for (int i = 0; i < 2 && !found; ++i) {
        gone_refresh(&s_lists[i]);
        found = gone_has(&s_lists[i], rel_path);
    }
    unlock();
    return found;
}
