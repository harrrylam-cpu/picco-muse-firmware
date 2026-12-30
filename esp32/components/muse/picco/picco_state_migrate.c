/* BOOX Picco — case-variant state-file migration (see header). */
#include "picco_state_migrate.h"
#include "picco_reader_logic.h"
#include "picco_store_text.h"   /* picco_store_swap_in */

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* State filenames are at most "01234567.bread.bak" (18 chars). */
#define MIGRATE_NAME_CAP 24
/* Path buffers: dir is capped so dir + '/' + name + suffix fits. */
#define MIGRATE_DIR_MAX 120
#define MIGRATE_PATH_CAP 160
/* Owner paths in the reader fit 192; a longer owner line cannot
 * be attributed and is left in place. */
#define MIGRATE_OWNER_CAP 192
/* Name-list growth cap: past this, process the chunk and rescan
 * (left-in-place files are reclassified but not recounted). */
#define MIGRATE_LIST_MAX 16384

typedef enum {
    MIGRATE_FILE_OK = 0,    /* value + owner read */
    MIGRATE_FILE_ABSENT,    /* vanished mid-scan */
    MIGRATE_FILE_NO_OWNER,  /* value ok, no owner line */
    MIGRATE_FILE_CORRUPT,   /* value bad / owner over-long */
    MIGRATE_FILE_IO,        /* exists but unreadable */
} migrate_file_t;

/* Read one state file the way picco_reader.c accepts it: first
 * token a plain unsigned <= 64M, owner on line 2. mtime_out may
 * be NULL. */
static migrate_file_t migrate_read(const char *path, unsigned *value_out,
                                   char *owner_out, size_t owner_cap,
                                   int64_t *mtime_out)
{
    if (value_out) *value_out = 0;
    if (owner_out && owner_cap) owner_out[0] = '\0';
    if (mtime_out) *mtime_out = 0;
    struct stat st;
    errno = 0;
    if (stat(path, &st) != 0)
        return errno == ENOENT ? MIGRATE_FILE_ABSENT : MIGRATE_FILE_IO;
    if (!S_ISREG(st.st_mode)) return MIGRATE_FILE_IO;
    if (mtime_out) *mtime_out = (int64_t)st.st_mtime;
    errno = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return errno == ENOENT ? MIGRATE_FILE_ABSENT
                                   : MIGRATE_FILE_IO;
    char num[32];
    bool ok = fscanf(f, "%31s", num) == 1 &&
              num[0] >= '0' && num[0] <= '9';
    unsigned value = 0;
    if (ok) {
        char *end = NULL;
        unsigned long v = strtoul(num, &end, 10);
        if (!end || *end || v > 64ul * 1024 * 1024) ok = false;
        else value = (unsigned)v;
    }
    if (!ok) {
        bool err = ferror(f) != 0;
        fclose(f);
        return err ? MIGRATE_FILE_IO : MIGRATE_FILE_CORRUPT;
    }
    if (value_out) *value_out = value;
    /* Rest of line 1, then the owner line. A line that does not
     * fit its buffer is over-long: unattributable, never guess. */
    char line[MIGRATE_OWNER_CAP];
    if (!fgets(line, sizeof(line), f)) {
        bool err = ferror(f) != 0;
        fclose(f);
        return err ? MIGRATE_FILE_IO : MIGRATE_FILE_NO_OWNER;
    }
    if (!strchr(line, '\n') && !feof(f)) {
        fclose(f);
        return MIGRATE_FILE_CORRUPT;
    }
    if (!fgets(line, sizeof(line), f)) {
        bool err = ferror(f) != 0;
        fclose(f);
        return err ? MIGRATE_FILE_IO : MIGRATE_FILE_NO_OWNER;
    }
    bool overlong = !strchr(line, '\n') && !feof(f);
    fclose(f);
    if (overlong) return MIGRATE_FILE_CORRUPT;
    line[strcspn(line, "\r\n")] = '\0';
    if (!line[0]) return MIGRATE_FILE_NO_OWNER;
    if (owner_out && owner_cap) {
        if (strlen(line) >= owner_cap) return MIGRATE_FILE_CORRUPT;
        memcpy(owner_out, line, strlen(line) + 1);
    }
    return MIGRATE_FILE_OK;
}

static bool migrate_join(char *out, size_t cap, const char *dir,
                         const char *name)
{
    int w = snprintf(out, cap, "%s/%s", dir, name);
    return w >= 0 && (size_t)w < cap;
}

/* Write value+owner onto target via .tmp + atomic swap (FAT
 * rename does not overwrite). The swap parks any existing target
 * as target.bak and deletes it once the new copy lands -- the
 * same contract state_write already relies on. */
static bool migrate_write(const char *target, unsigned value,
                          const char *owner)
{
    char tmp[MIGRATE_PATH_CAP], bak[MIGRATE_PATH_CAP];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", target) >= (int)sizeof(tmp) ||
        snprintf(bak, sizeof(bak), "%s.bak", target) >= (int)sizeof(bak))
        return false;
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fprintf(f, "%u\n%s\n", value, owner) >= 0;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp); return false; }
    if (!picco_store_swap_in(tmp, target, bak)) {
        remove(tmp);
        return false;
    }
    return true;
}

/* Classify one listed name; migrate it when it is a legacy
 * exact-case file. count_left=false on rescan passes so
 * left-in-place files are counted once. */
static void migrate_one(const char *dir, const char *name,
                        bool count_left,
                        picco_state_migrate_stats_t *stats)
{
    uint32_t file_hash = 0;
    char ext[8];
    bool bak = false;
    if (!picco_state_filename_parse(name, &file_hash, ext, sizeof(ext),
                                    &bak))
        return;
    char src[MIGRATE_PATH_CAP];
    if (!migrate_join(src, sizeof(src), dir, name)) {
        stats->failed++;
        return;
    }
    unsigned src_value = 0;
    char owner[MIGRATE_OWNER_CAP];
    int64_t src_mtime = 0;
    migrate_file_t r = migrate_read(src, &src_value, owner, sizeof(owner),
                                    &src_mtime);
    if (r == MIGRATE_FILE_ABSENT) return;   /* raced a delete */
    if (r == MIGRATE_FILE_IO) { stats->failed++; return; }
    if (r == MIGRATE_FILE_NO_OWNER) {
        if (count_left) stats->no_owner++;
        return;
    }
    if (r == MIGRATE_FILE_CORRUPT) {
        if (count_left) stats->corrupt++;
        return;
    }
    uint32_t folded = picco_reader_state_hash(owner);
    if (file_hash == folded) {
        if (count_left) stats->already++;
        return;
    }
    if (file_hash != picco_reader_state_hash_legacy(owner)) {
        /* Named for neither spelling of its owner: renamed or
         * crafted. Folding it could merge a bogus value into the
         * real item's state; leave it. */
        if (count_left) stats->corrupt++;
        return;
    }
    char target_name[MIGRATE_NAME_CAP];
    snprintf(target_name, sizeof(target_name), "%08lx.%s%s",
             (unsigned long)folded, ext, bak ? ".bak" : "");
    char dst[MIGRATE_PATH_CAP];
    if (!migrate_join(dst, sizeof(dst), dir, target_name)) {
        stats->failed++;
        return;
    }
    struct stat dst_st;
    errno = 0;
    if (stat(dst, &dst_st) != 0) {
        if (errno != ENOENT) { stats->failed++; return; }
        /* Target absent: plain rename, value and mtime preserved. */
        if (rename(src, dst) == 0) stats->renamed++;
        else stats->failed++;
        return;
    }
    if (!S_ISREG(dst_st.st_mode)) { stats->failed++; return; }
    unsigned dst_value = 0;
    char dst_owner[MIGRATE_OWNER_CAP];
    int64_t dst_mtime = 0;
    migrate_file_t dr = migrate_read(dst, &dst_value, dst_owner,
                                     sizeof(dst_owner), &dst_mtime);
    if (dr == MIGRATE_FILE_IO) { stats->failed++; return; }
    if (dr == MIGRATE_FILE_OK &&
        !picco_path_ci_equal(dst_owner, owner)) {
        /* Folded-name collision with a different item: merging
         * would steal its place. Leave both; dual-read still
         * finds the legacy file under its own spelling. */
        if (count_left) stats->collision++;
        return;
    }
    /* Target is the same item, or unattributable (no-owner legacy
     * already at the folded name / corrupt value with a matching
     * or absent owner): merge values, source wins by the rules
     * against whatever target value could be read. */
    unsigned merged = src_value;
    if (dr == MIGRATE_FILE_OK || dr == MIGRATE_FILE_NO_OWNER)
        merged = picco_state_merge_value(picco_state_ext_is_place(ext),
                                         src_value, src_mtime,
                                         dst_value, dst_mtime);
    const char *merged_owner =
        dr == MIGRATE_FILE_OK ? dst_owner : owner;
    if (!migrate_write(dst, merged, merged_owner)) {
        stats->failed++;   /* source intact; next boot retries */
        return;
    }
    if (remove(src) != 0) {
        /* Merged value landed; a leftover source re-merges
         * idempotently next run, but suppress the marker so
         * that run happens. */
        stats->failed++;
        return;
    }
    stats->merged++;
}

bool picco_state_migrate_dir(const char *dir,
                             picco_state_migrate_stats_t *stats)
{
    picco_state_migrate_stats_t local;
    if (!stats) stats = &local;
    memset(stats, 0, sizeof(*stats));
    if (!dir || !dir[0] || strlen(dir) > MIGRATE_DIR_MAX) return false;

    char marker[MIGRATE_PATH_CAP];
    if (!migrate_join(marker, sizeof(marker), dir,
                      PICCO_STATE_MIGRATE_MARKER))
        return false;
    struct stat mst;
    if (stat(marker, &mst) == 0) {
        stats->marker_present = true;
        stats->scan_ok = true;
        return true;
    }

    /* Collect-then-process: renaming during readdir can revisit
     * or skip entries, and a skipped legacy file behind a written
     * marker would never migrate. The list grows on the heap; at
     * the cap (or on allocation failure with a non-empty list)
     * the chunk is processed and the dir rescanned. */
    char (*names)[MIGRATE_NAME_CAP] = NULL;
    size_t names_cap = 0;
    bool first_pass = true;
    bool incomplete = false;   /* chunk cap hit with work left */
    for (;;) {
        DIR *d = opendir(dir);
        if (!d) {
            if (errno == ENOENT) {
                /* Fresh card: nothing to migrate. No marker --
                 * the dir does not exist yet; a later boot scans
                 * the (by then folded) files and marks then. */
                stats->scan_ok = true;
                free(names);
                return true;
            }
            free(names);
            return false;
        }
        size_t n = 0;
        bool more = false;
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            if (!picco_state_filename_parse(e->d_name, NULL, NULL, 0,
                                            NULL))
                continue;
            if (first_pass) stats->scanned++;
            if (n >= MIGRATE_LIST_MAX) { more = true; break; }
            if (n >= names_cap) {
                size_t ncap = names_cap ? names_cap * 2 : 256;
                if (ncap > MIGRATE_LIST_MAX) ncap = MIGRATE_LIST_MAX;
                char (*grown)[MIGRATE_NAME_CAP] =
                    realloc(names, ncap * sizeof(*grown));
                if (!grown) {
                    if (n == 0) {
                        closedir(d);
                        free(names);
                        return false;
                    }
                    more = true;
                    break;
                }
                names = grown;
                names_cap = ncap;
            }
            /* Parse already bounded the name well under the cap;
             * skip rather than truncate if that ever changes. */
            if (strlen(e->d_name) >= MIGRATE_NAME_CAP) continue;
            memcpy(names[n], e->d_name, strlen(e->d_name) + 1);
            n++;
        }
        closedir(d);
        unsigned progress_before = stats->renamed + stats->merged;
        for (size_t i = 0; i < n; i++)
            migrate_one(dir, names[i], first_pass, stats);
        first_pass = false;
        if (!more) break;
        /* A chunk that made no progress would rescan forever:
         * the failures are counted and suppress the marker. */
        if (stats->renamed + stats->merged == progress_before) {
            incomplete = true;
            break;
        }
    }
    free(names);
    stats->scan_ok = true;

    if (stats->failed > 0 || incomplete) return true;  /* retry next boot */
    FILE *f = fopen(marker, "wb");
    if (!f) return true;   /* rescan next boot is idempotent */
    bool ok = fputs("1\n", f) >= 0;
    if (fclose(f) != 0) ok = false;
    stats->marker_written = ok;
    return true;
}
