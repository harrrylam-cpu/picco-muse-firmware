/*
 * BOOX Picco — read news articles (see picco_newsread.h).
 *
 * /sdcard/.picco_state/news_read.txt  "<epoch> <path>" per article read, not yet deleted
 * /sdcard/.picco_state/news_gone.txt  "<path>" per article deleted after reading (sync skips them)
 */
#include "picco_newsread.h"
#include "picco_gone.h"
#include "picco_hw.h"
#include "picco_store_text.h" /* picco_store_swap_in */

#include <dirent.h>
#include <errno.h>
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
#define SANE_EPOCH 1700000000LL   /* before this the clock has not been set yet */

typedef struct { long long when; char path[192]; } read_t;

static read_t *s_read;          /* PSRAM */
static int s_n;
static bool s_loaded;
static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_lock_buf;
static portMUX_TYPE s_lock_mux = portMUX_INITIALIZER_UNLOCKED;

static void lock(void)
{
    /* Create once under a spinlock: sync task and UI can race the
     * first call and end up holding different mutexes. */
    if (!s_lock) {
        portENTER_CRITICAL(&s_lock_mux);
        if (!s_lock) s_lock = xSemaphoreCreateMutexStatic(&s_lock_buf);
        portEXIT_CRITICAL(&s_lock_mux);
    }
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
}
static void unlock(void) { if (s_lock) xSemaphoreGive(s_lock); }

static bool is_news(const char *path)
{
    /* Reject ".." escapes and the folder itself: a corrupt or
     * hand-edited state line must never let purge/trash remove a
     * book or rename the whole news folder into trash. */
    return picco_news_path_ok(path);
}

/* rename(tmp, dest) keeping the old file if the swap fails. FAT
 * rename does not overwrite an existing dest, so a plain
 * rename(tmp, dest) save silently stopped updating after the
 * first write; remove-first would lose the list on a failure. */
static bool swap_in(const char *tmp, const char *dest)
{
    char bak[224];
    if (snprintf(bak, sizeof(bak), "%s.bak", dest) >= (int)sizeof(bak))
        return false;
    /* Shared swap: keeps a .bak-only read list until tmp lands. */
    return picco_store_swap_in(tmp, dest, bak);
}

/* Crash mid-swap parks the only copy in .bak (main renamed
 * away, tmp not yet in): restore it before reading/appending,
 * else the list reads empty and the next save/append orphans
 * the parked copy for good. */
static bool restore_bak(const char *dest)
{
    return picco_bak_restore(dest);
}

static void load(void)
{
    if (s_loaded || !picco_sd_mounted()) return;
    if (!s_read) s_read = (read_t *)heap_caps_calloc(MAX_READ, sizeof(read_t), MALLOC_CAP_SPIRAM);
    if (!s_read) return;
    restore_bak(READ_FILE);
    FILE *f = fopen(READ_FILE, "r");
    if (!f) {
        if (errno == ENOENT) s_loaded = true;   /* genuinely no file yet; other errors retry */
        return;   /* transient error: keep the in-memory list whole */
    }
    s_n = 0;
    s_loaded = true;
    char line[224];
    while (s_n < MAX_READ && fgets(line, sizeof(line), f)) {
        /* A line that filled the buffer continues in the next read:
         * skip its tail instead of parsing it as a second entry. */
        size_t ll = strlen(line);
        if (ll == sizeof(line) - 1 && line[ll - 1] != '\n') {
            int ch;
            while ((ch = fgetc(f)) != EOF && ch != '\n') {}
            continue;
        }
        char *sp = strchr(line, ' ');
        if (!sp) continue;
        *sp = '\0';
        char *p = sp + 1;
        p[strcspn(p, "\r\n")] = '\0';
        /* Over-long paths were truncated into a name that matches
         * nothing (never read, purge removes the wrong file). */
        if (!is_news(p) || strlen(p) >= sizeof(s_read[0].path)) continue;
        /* A directory named in the list (corrupt line, article
         * replaced by a folder) must not reach purge/clear, whose
         * remove() would take an empty folder and note it gone.
         * Stat failure keeps the entry: an SD hiccup must not drop
         * a real read mark. */
        struct stat pst;
        if (stat(p, &pst) == 0 && S_ISDIR(pst.st_mode)) continue;
        bool dup = false;
        for (int i = 0; i < s_n && !dup; i++)
            dup = strcmp(s_read[i].path, p) == 0;
        if (dup) continue;
        /* Strict epoch: atoll on a torn/huge stamp is UB territory;
         * anything implausible restamps in purge. */
        long long when = 0;
        size_t digits = strlen(line);
        if (digits && digits <= 12) {
            bool ok = true;
            for (size_t i = 0; i < digits; i++)
                if (line[i] < '0' || line[i] > '9') ok = false;
            if (ok) when = atoll(line);
        }
        s_read[s_n].when = when;
        strlcpy(s_read[s_n].path, p, sizeof(s_read[s_n].path));
        s_n++;
    }
    /* SD hiccup mid-read: a partial list must not pin for the boot
     * (read articles would resurrect as unread); retry next call. */
    if (ferror(f)) s_loaded = false;
    fclose(f);
}

static void save(void)
{
    /* Never overwrite the saved list with a partial/empty one
     * after a failed load (SD hiccup, PSRAM OOM): the articles
     * would resurrect as unread and never purge. */
    if (!s_loaded) return;
    mkdir("/sdcard/.picco_state", 0775);
    FILE *f = fopen(READ_FILE ".tmp", "w");
    if (!f) return;
    bool ok = true;
    for (int i = 0; i < s_n; ++i)
        if (fprintf(f, "%lld %s\n", s_read[i].when, s_read[i].path) < 0)
            ok = false;
    if (fclose(f) != 0) ok = false;
    if (!ok || !swap_in(READ_FILE ".tmp", READ_FILE)) remove(READ_FILE ".tmp");
}

/* Append one line, torn-tail safe: a crash mid-append (or a USB
 * edit without a final newline) must not glue this deletion record
 * onto the partial tail -- the glued line matches nothing and sync
 * resurrects the deleted file. Checked fclose: a full card must
 * not silently drop the record either. */
static volatile bool s_gone_dirty[2] = {true, true};
static bool append_line(const char *file, const char *a, const char *b)
{
    s_gone_dirty[0] = s_gone_dirty[1] = true;   /* cached lists stale */
    FILE *f = fopen(file, "ab+");
    if (!f) return false;
    bool ok = true;
    if (fseek(f, 0, SEEK_END) == 0 && ftell(f) > 0 &&
        fseek(f, -1, SEEK_END) == 0 && fgetc(f) != '\n')
        ok = fputc('\n', f) != EOF;
    if (ok) ok = fputs(a, f) >= 0;
    if (ok && b) ok = fputs(b, f) >= 0;
    if (ok) ok = fputc('\n', f) != EOF;
    if (fclose(f) != 0) ok = false;
    if (!ok) ESP_LOGW(TAG, "deleted-list append failed: %s", file);
    return ok;
}

static void note_gone(const char *path)
{
    if (strchr(path, '\n') || strchr(path, '\r')) return;   /* would split the list */
    restore_bak(GONE_FILE);
    struct stat st;
    if (stat(GONE_FILE, &st) == 0 && st.st_size > GONE_MAX_BYTES) {
        /* Keep the newer half. */
        FILE *in = fopen(GONE_FILE, "r");
        char *buf = in ? (char *)heap_caps_malloc((size_t)st.st_size + 1, MALLOC_CAP_SPIRAM) : NULL;
        if (buf) {
            size_t n = fread(buf, 1, (size_t)st.st_size, in);
            buf[n] = '\0';
            /* Short read: compacting from a torn copy would drop
             * deleted names and sync would resurrect them. */
            char *half = n == (size_t)st.st_size
                             ? strchr(buf + n / 2, '\n') : NULL;
            if (half) {   /* only replace once the newer half is known to exist */
                FILE *out = fopen(GONE_FILE ".tmp", "w");
                if (out) {
                    bool ok = fputs(half + 1, out) >= 0;
                    if (fclose(out) != 0) ok = false;
                    if (!ok || !swap_in(GONE_FILE ".tmp", GONE_FILE))
                        remove(GONE_FILE ".tmp");
                }
            }
        }
        if (in) fclose(in);
        free(buf);
    }
    mkdir("/sdcard/.picco_state", 0775);
    append_line(GONE_FILE, path + 8, NULL);   /* "news/...", as sync names it */
}

void picco_news_mark_read(const char *path)
{
    if (!is_news(path) || strlen(path) >= sizeof(s_read[0].path)) return;
    lock();
    load();
    if (!s_loaded) { unlock(); return; }   /* a later reload would erase this mark */
    bool have = false;
    for (int i = 0; i < s_n && !have; ++i) have = strcmp(s_read[i].path, path) == 0;
    if (!have && s_read) {
        if (s_n == MAX_READ) {   /* full: the oldest goes now */
            if (remove(s_read[0].path) != 0 && errno != ENOENT) {
                ESP_LOGW(TAG, "evict failed, keeping: %s", s_read[0].path + 13);
                unlock();
                return;
            }
            note_gone(s_read[0].path);
            memmove(&s_read[0], &s_read[1], sizeof(read_t) * (MAX_READ - 1));
            s_n--;
        }
        long long now = (long long)time(NULL);
        s_read[s_n].when = now >= SANE_EPOCH ? now : 0;   /* purge restamps once clock is sane */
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
    if (!s_loaded) { unlock(); return 0; }   /* partial list: don't delete from it */
    long long now = (long long)time(NULL);
    bool sane = now >= SANE_EPOCH;
    int deleted = 0, w = 0;
    bool changed = false;
    for (int i = 0; i < s_n; ++i) {
        bool open = keep_path && strcmp(s_read[i].path, keep_path) == 0;
        /* Pre-NTP stamp (or a clock that jumped) restarts the wait once time is sane. */
        if (sane && (s_read[i].when < SANE_EPOCH || s_read[i].when > now)) {
            s_read[i].when = now;
            changed = true;
        }
        if (sane && !open && now - s_read[i].when >= PICCO_NEWS_DELETE_AFTER_S) {
            if (remove(s_read[i].path) == 0 || errno == ENOENT) {
                ESP_LOGI(TAG, "read, deleted: %s", s_read[i].path + 13);
                note_gone(s_read[i].path);
                deleted++;
                continue;
            }
            ESP_LOGW(TAG, "purge remove failed, keeping: %s", s_read[i].path + 13);
        }
        if (w != i) s_read[w] = s_read[i];
        w++;
    }
    s_n = w;
    if (deleted || changed) save();
    unlock();
    return deleted;
}

/* Trash pruning: >30 days old or beyond newest 100 files go.
 * Age from the deletion epoch in the name when present. */
static void trash_prune(void)
{
    DIR *d = opendir("/sdcard/trash");
    if (!d) return;
    char (*names)[224] = (char (*)[224])heap_caps_malloc(160 * 224, MALLOC_CAP_SPIRAM);
    long *when = (long *)heap_caps_malloc(160 * sizeof(long), MALLOC_CAP_SPIRAM);
    if (!names || !when) { free(names); free(when); closedir(d); return; }
    int n = 0;
    struct dirent *e;
    time_t now = time(NULL);
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        /* A truncated name could remove a different file: skip
         * names we cannot name whole (they stay, bounded by hand). */
        if (strlen(e->d_name) >= 224) continue;
        {
            char full[256];
            snprintf(full, sizeof(full), "/sdcard/trash/%s", e->d_name);
            struct stat st;
            /* Folders/non-files in trash occupied newest-100 slots
             * forever (remove() cannot take a non-empty dir). */
            if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        }
        long t = 0;
        const char *dash = strchr(e->d_name, '-');
        if (dash) {
            /* Strict bounded epoch: strtol clamps a huge run to
             * LONG_MAX, which then reads as newest forever.
             * Accumulate wide: 10-11 digits overflow a 32-bit long
             * (signed-overflow UB) before any bound can reject a
             * foreign name; only values a generated name could
             * hold are accepted, the rest fall back to mtime. */
            const char *dp = dash + 1;
            long long v = 0;
            int nd = 0;
            while (*dp >= '0' && *dp <= '9' && nd < 11) {
                v = v * 10 + (*dp - '0');
                dp++; nd++;
            }
            if (nd >= 10 && *dp == '-' && v <= 2147483647LL) t = (long)v;
        }
        if (t <= 1700000000L || (now > 1700000000 && t > (long)now + 86400)) {
            char full[256];
            snprintf(full, sizeof(full), "/sdcard/trash/%s", e->d_name);
            struct stat st;
            t = stat(full, &st) == 0 ? (long)st.st_mtime : (long)now;
        }
        if (n == 160) {
            /* Keep the newest 160: evict the oldest kept, so prune
             * never deletes a newer file than one it never saw. */
            int oldest = 0;
            for (int i = 1; i < n; i++)
                if (when[i] < when[oldest]) oldest = i;
            if (t <= when[oldest]) continue;
            strlcpy(names[oldest], e->d_name, 224);
            when[oldest] = t;
            continue;
        }
        strlcpy(names[n], e->d_name, 224);
        when[n] = t;
        n++;
    }
    closedir(d);
    /* newest first (insertion sort, n small) */
    for (int i = 1; i < n; i++) {
        char nm[224]; long w = when[i];
        strlcpy(nm, names[i], 224);
        int j = i - 1;
        while (j >= 0 && when[j] < w) {
            when[j + 1] = when[j];
            strlcpy(names[j + 1], names[j], 224);
            j--;
        }
        when[j + 1] = w;
        strlcpy(names[j + 1], nm, 224);
    }
    for (int i = 0; i < n; i++) {
        if (i >= 100 || (now > 1700000000 && when[i] < (long)now - 30L * 86400)) {
            char full[256];
            snprintf(full, sizeof(full), "/sdcard/trash/%s", names[i]);
            remove(full);
        }
    }
    free(names);
    free(when);
}

bool picco_news_delete_now(const char *path)
{
    if (!is_news(path)) return false;
    /* Never rename a directory into trash: that moves every
     * article inside it, not one article. */
    struct stat dst;
    if (stat(path, &dst) == 0 && S_ISDIR(dst.st_mode)) return false;
    lock();
    load();
    /* Undo delete: move to /sdcard/trash/news-<name> (Stats restores).
     * Fall back to remove if the move fails. */
    mkdir("/sdcard/trash", 0777);
    const char *base = strrchr(path, '/');
    char trash[256];
    /* Deletion epoch in the name: restore picks newest deleted,
     * not newest article. Prune below keeps trash bounded. */
    /* Cap the base so the name never truncates into a collision
     * with a different article trashed in the same second. */
    snprintf(trash, sizeof(trash), "/sdcard/trash/news-%ld-%.180s",
             (long)time(NULL), base ? base + 1 : path);
    /* Same-second (or same 180-char prefix) collision must not
     * delete the article trashed just before: walk to a free name. */
    for (int k = 2; k < 100; k++) {   /* same-second burst: keep undo */
        struct stat tst;
        if (stat(trash, &tst) != 0) break;
        snprintf(trash, sizeof(trash), "/sdcard/trash/news-%ld-dup%d-%.173s",
                 (long)time(NULL), k, base ? base + 1 : path);
    }
    if (rename(path, trash) != 0 && remove(path) != 0 && errno != ENOENT) {
        ESP_LOGW(TAG, "trash failed, keeping listed: %s", path + 13);
        unlock();
        return false;
    }
    ESP_LOGI(TAG, "trashed: %s", path + 13);
    int w = 0;
    for (int i = 0; i < s_n; ++i) {
        if (strcmp(s_read[i].path, path) == 0) continue;
        if (w != i) s_read[w] = s_read[i];
        w++;
    }
    bool listed = w != s_n;
    s_n = w;
    note_gone(path);
    trash_prune();
    if (listed) save();
    unlock();
    return true;
}

int picco_news_read_paths(char (*out)[192], int max)
{
    if (!out || max <= 0) return 0;
    lock();
    load();
    int n = s_n < max ? s_n : max;
    for (int i = 0; i < n; i++) strlcpy(out[i], s_read[i].path, 192);
    unlock();
    return n;
}

int picco_news_delete_all_read(void)
{
    lock();
    load();
    if (!s_loaded) { unlock(); return 0; }
    int deleted = 0, w = 0;
    for (int i = 0; i < s_n; ++i) {
        if (remove(s_read[i].path) == 0 || errno == ENOENT) {
            deleted++;
            note_gone(s_read[i].path);
            continue;
        }
        ESP_LOGW(TAG, "clear remove failed, keeping: %s", s_read[i].path + 13);
        if (w != i) s_read[w] = s_read[i];
        w++;
    }
    if (deleted) { s_n = w; save(); }
    unlock();
    ESP_LOGI(TAG, "cleared %d read articles", deleted);
    return deleted;
}

#define LIB_GONE_FILE "/sdcard/.picco_state/lib_gone.txt"   /* books and manga: never pruned */

void picco_lib_note_deleted(const char *path, bool is_dir)
{
    if (!path || strncmp(path, "/sdcard/", 8) != 0 || !path[8] ||
        strchr(path, '\n') || strchr(path, '\r')) return;
    lock();
    restore_bak(LIB_GONE_FILE);
    mkdir("/sdcard/.picco_state", 0775);
    /* A folder record ends '/': everything inside it stays deleted. */
    append_line(LIB_GONE_FILE, path + 8, is_dir ? "/" : NULL);
    unlock();
}

/* A deleted list, read once and kept until its file changes ("\n" + lines). */
typedef struct { const char *file; char *buf; off_t size; time_t mtime;
                 TickType_t checked; bool known; } gone_list_t;
static gone_list_t s_lists[2] = {{GONE_FILE, NULL, -1, 0, 0, false},
                                 {LIB_GONE_FILE, NULL, -1, 0, 0, false}};

static void gone_refresh(gone_list_t *g)
{
    /* Sync asks was_deleted per manifest item (thousands): stat-ing
     * both lists every time was pure SD churn. Re-check at most
     * every 5 s; our own appends/rewrite mark dirty. */
    int idx = g == &s_lists[1] ? 1 : 0;
    TickType_t now = xTaskGetTickCount();
    if (!s_gone_dirty[idx] && g->checked &&
        now - g->checked < pdMS_TO_TICKS(5000))
        return;
    g->checked = now;
    s_gone_dirty[idx] = false;
    if (!restore_bak(g->file)) {
        if (!g->buf) g->known = false;
        s_gone_dirty[idx] = true;
        return;
    }
    struct stat st;
    if (stat(g->file, &st) != 0) {
        if (errno == ENOENT) {   /* genuinely no list: nothing deleted */
            free(g->buf);
            g->buf = NULL;
            g->size = -1;
            g->known = true;
        } else {
            /* SD hiccup: keep the last good list (same guard as
             * load/save/undelete) -- dropping it flipped every
             * deleted record to "not deleted" and sync
             * re-downloaded them. Retry on the next ask. */
            s_gone_dirty[idx] = true;
        }
        return;
    }
    if (!S_ISREG(st.st_mode)) {
        if (!g->buf) g->known = false;
        s_gone_dirty[idx] = true;
        return;
    }
    if (g->buf && st.st_size == g->size && st.st_mtime == g->mtime) return;
    /* Read into a fresh buffer and swap only on success, so a
     * torn read or PSRAM OOM keeps the previous list whole. */
    char *buf = (char *)heap_caps_malloc((size_t)st.st_size + 2, MALLOC_CAP_SPIRAM);
    FILE *f = buf ? fopen(g->file, "r") : NULL;
    if (!f) {
        free(buf);
        if (!g->buf) g->known = false;
        s_gone_dirty[idx] = true;
        return;
    }
    buf[0] = '\n';
    size_t n = fread(buf + 1, 1, (size_t)st.st_size, f);
    fclose(f);
    if (n != (size_t)st.st_size) {
        free(buf);
        if (!g->buf) g->known = false;
        s_gone_dirty[idx] = true;
        return;
    }
    buf[n + 1] = '\0';
    free(g->buf);
    g->buf = buf;
    g->size = st.st_size;
    g->mtime = st.st_mtime;
    g->known = true;
}

static bool gone_has(const gone_list_t *g, const char *rel)
{
    if (!g->buf) return false;
    /* each line: an exact path, or a folder ("manga/Series/") that rel is inside */
    for (const char *line = g->buf + 1; *line;) {
        const char *nl = strchr(line, '\n');
        size_t len = nl ? (size_t)(nl - line) : strlen(line);
        if (len && line[len - 1] == '\r') len--;
        if (picco_gone_line_covers(line, len, rel)) return true;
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
        /* Unknown list fails closed: sync must not resurrect. */
        found = !s_lists[i].known || gone_has(&s_lists[i], rel_path);
    }
    unlock();
    return found;
}

/* Exact record only (not inside a deleted folder): sync uses this
 * to tell "this file was deleted" from "its series was". */
bool picco_was_deleted_exact(const char *rel_path)
{
    if (!rel_path || !rel_path[0]) return false;
    lock();
    bool found = false;
    size_t rel_len = strlen(rel_path);
    for (int i = 0; i < 2 && !found; ++i) {
        gone_refresh(&s_lists[i]);
        const char *buf = s_lists[i].buf;
        if (!buf) continue;
        for (const char *line = buf + 1; *line && !found;) {
            const char *nl = strchr(line, '\n');
            size_t len = nl ? (size_t)(nl - line) : strlen(line);
            if (len && line[len - 1] == '\r') len--;
            if (len == rel_len && picco_gone_exact(line, len, rel_path))
                found = true;
            if (!nl) break;
            line = nl + 1;
        }
    }
    unlock();
    return found;
}

static void undelete_impl(const char *rel_path, bool exact_only)
{
    if (!rel_path || !rel_path[0]) return;
    lock();
    s_gone_dirty[0] = s_gone_dirty[1] = true;
    const char *files[2] = {GONE_FILE, LIB_GONE_FILE};
    for (int i = 0; i < 2; i++) {
        restore_bak(files[i]);
        FILE *f = fopen(files[i], "r");
        if (!f) continue;
        /* stream-rewrite via tmp, dropping exact + folder matches */
        char tmp[96];
        snprintf(tmp, sizeof(tmp), "%s.tmp", files[i]);
        FILE *o = fopen(tmp, "w");
        if (!o) { fclose(f); continue; }
        char line[256];
        bool changed = false;
        size_t rel_len = strlen(rel_path);
        while (fgets(line, sizeof(line), f)) {
            size_t ll = strlen(line);
            if (ll == sizeof(line) - 1 && line[ll - 1] != '\n') {
                /* Over-long line: copy whole, never drop-check a
                 * fragment (a fragment equal to rel would orphan
                 * the tail as a bogus entry). */
                fputs(line, o);
                int ch;
                while ((ch = fgetc(f)) != EOF) {
                    fputc(ch, o);
                    if (ch == '\n') break;
                }
                continue;
            }
            char clean[256];
            strlcpy(clean, line, sizeof(clean));
            clean[strcspn(clean, "\r\n")] = '\0';
            size_t len = strlen(clean);
            bool drop = picco_gone_drop(clean, len, rel_path, rel_len,
                                        exact_only);
            if (drop) changed = true;
            else fputs(line, o);
        }
        /* SD hiccup mid-read: swapping in the truncated rewrite
         * would drop later deleted-records and sync would
         * resurrect them (same guard as load()/gone_refresh). */
        bool read_ok = !ferror(f);
        fclose(f);
        bool write_ok = !ferror(o);
        if (fclose(o) != 0) write_ok = false;
        if (changed && read_ok && write_ok) {
            if (!swap_in(tmp, files[i])) remove(tmp);
        } else {
            remove(tmp);   /* keep original list on any read/write failure */
        }
        /* invalidate cached copy */
        free(s_lists[i].buf);
        s_lists[i].buf = NULL;
        s_lists[i].size = -1;
    }
    unlock();
}

void picco_undelete(const char *rel_path)
{
    undelete_impl(rel_path, false);
}

/* Drop only the exact record: a folder record covering rel_path
 * stays, so returning one chapter cannot resurrect its series. */
void picco_undelete_exact(const char *rel_path)
{
    undelete_impl(rel_path, true);
}
