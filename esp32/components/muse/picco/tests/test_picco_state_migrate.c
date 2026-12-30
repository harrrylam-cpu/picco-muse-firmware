/* Host tests for picco_state_migrate.c on a temp dir tree.
 *   cc -Wall -Wextra -Werror -I.. test_picco_state_migrate.c \
 *      ../picco_state_migrate.c -o /tmp/t && /tmp/t
 * Not built into the firmware. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "picco_reader_logic.h"
#include "picco_state_migrate.h"

/* Same chapter, two spellings (shelf vs manifest/Search). */
static const char *OWNER_A = "/sdcard/manga/Gantz E/Vol.01";
static const char *OWNER_B = "/sdcard/MANGA/gantz e/vol.01";
static const char *OWNER_C = "/sdcard/books/Dune.epub";

static char root[256];

static void make_dir(const char *name, char *out, size_t cap)
{
    snprintf(out, cap, "%s/%s", root, name);
    assert(mkdir(out, 0775) == 0);
}

static void state_name(char *out, size_t cap, uint32_t hash,
                       const char *ext, bool bak)
{
    snprintf(out, cap, "%08lx.%s%s", (unsigned long)hash, ext,
             bak ? ".bak" : "");
}

static void write_raw(const char *dir, const char *name, const char *body,
                      time_t mtime)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    assert(f);
    assert(fputs(body, f) >= 0);
    assert(fclose(f) == 0);
    if (mtime > 0) {
        struct timespec ts[2] = {{mtime, 0}, {mtime, 0}};
        assert(utimensat(AT_FDCWD, path, ts, 0) == 0);
    }
}

/* One state file; owner NULL = legacy one-line (no owner). */
static void write_state(const char *dir, uint32_t hash, const char *ext,
                        bool bak, unsigned value, const char *owner,
                        time_t mtime)
{
    char name[64], body[512];
    state_name(name, sizeof(name), hash, ext, bak);
    if (owner)
        snprintf(body, sizeof(body), "%u\n%s\n", value, owner);
    else
        snprintf(body, sizeof(body), "%u\n", value);
    write_raw(dir, name, body, mtime);
}

static bool exists(const char *dir, const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    struct stat st;
    return stat(path, &st) == 0;
}

static bool state_exists(const char *dir, uint32_t hash, const char *ext,
                         bool bak)
{
    char name[64];
    state_name(name, sizeof(name), hash, ext, bak);
    return exists(dir, name);
}

/* Value + owner of a state file; asserts it exists and parses. */
static unsigned read_state(const char *dir, uint32_t hash, const char *ext,
                           bool bak, char *owner_out, size_t owner_cap)
{
    char name[64], path[512];
    state_name(name, sizeof(name), hash, ext, bak);
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    assert(f);
    unsigned value = 0;
    assert(fscanf(f, "%u", &value) == 1);
    if (owner_out && owner_cap) {
        char line[256];
        owner_out[0] = '\0';
        if (fgets(line, sizeof(line), f) &&
            fgets(line, sizeof(line), f)) {
            line[strcspn(line, "\r\n")] = '\0';
            snprintf(owner_out, owner_cap, "%s", line);
        }
    }
    fclose(f);
    return value;
}

int main(void)
{
    char tmpl[] = "/tmp/picco_migrate_test_XXXXXX";
    assert(mkdtemp(tmpl) != NULL);
    snprintf(root, sizeof(root), "%s", tmpl);

    uint32_t folded = picco_reader_state_hash(OWNER_A);
    uint32_t legacy_a = picco_reader_state_hash_legacy(OWNER_A);
    uint32_t legacy_b = picco_reader_state_hash_legacy(OWNER_B);
    assert(folded == picco_reader_state_hash(OWNER_B));
    assert(legacy_a != folded && legacy_b != folded && legacy_a != legacy_b);
    uint32_t folded_c = picco_reader_state_hash(OWNER_C);
    uint32_t legacy_c = picco_reader_state_hash_legacy(OWNER_C);
    assert(legacy_c != folded_c);

    picco_state_migrate_stats_t st;
    char dir[384], owner[256];

    /* A-only: legacy files rename onto the folded key, values and
     * finished marker preserved, marker written; rerun skips. */
    make_dir("a_only", dir, sizeof(dir));
    write_state(dir, legacy_a, "mpos", false, 17, OWNER_A, 1000000);
    write_state(dir, legacy_a, "mread", false, 30, OWNER_A, 1000000);
    write_raw(dir, "journal.txt", "deadbeef 256 100 1 1\n", 0);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.scanned == 2 && st.renamed == 2 && st.merged == 0);
    assert(st.failed == 0 && st.marker_written && !st.marker_present);
    assert(read_state(dir, folded, "mpos", false, owner, sizeof(owner)) == 17);
    assert(picco_path_ci_equal(owner, OWNER_A));
    assert(read_state(dir, folded, "mread", false, NULL, 0) == 30);
    assert(!state_exists(dir, legacy_a, "mpos", false));
    assert(exists(dir, "journal.txt"));
    assert(exists(dir, PICCO_STATE_MIGRATE_MARKER));
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.marker_present && st.scanned == 0 && st.renamed == 0);

    /* B-only: the other spelling's legacy file folds the same way. */
    make_dir("b_only", dir, sizeof(dir));
    write_state(dir, legacy_b, "pos", false, 1234, OWNER_B, 1000000);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.renamed == 1 && st.marker_written);
    assert(read_state(dir, folded, "pos", false, NULL, 0) == 1234);
    assert(!state_exists(dir, legacy_b, "pos", false));

    /* A+B split: place from the newer spelling, finished only on
     * A, totals max, folded+legacy merges both directions. */
    make_dir("split", dir, sizeof(dir));
    /* .mpos: A page 10 (older), B page 25 (newer) -> 25. */
    write_state(dir, legacy_a, "mpos", false, 10, OWNER_A, 1000000);
    write_state(dir, legacy_b, "mpos", false, 25, OWNER_B, 2000000);
    /* .pos: folded 100 (newest) vs legacy B 5 (older) -> 100,
     * the early folded save must not shadow... nor be shadowed. */
    write_state(dir, folded, "pos", false, 100, OWNER_A, 3000000);
    write_state(dir, legacy_b, "pos", false, 5, OWNER_B, 1000000);
    /* .mread only on A -> finished preserved. */
    write_state(dir, legacy_a, "mread", false, 30, OWNER_A, 1000000);
    /* .mpag both -> larger total. */
    write_state(dir, legacy_a, "mpag", false, 28, OWNER_A, 1000000);
    write_state(dir, legacy_b, "mpag", false, 31, OWNER_B, 1000000);
    /* .bread folded (owner B) 500 vs legacy A 900 -> max 900. */
    write_state(dir, folded, "bread", false, 500, OWNER_B, 1000000);
    write_state(dir, legacy_a, "bread", false, 900, OWNER_A, 1000000);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.scanned == 9 && st.renamed == 3 && st.merged == 4);
    assert(st.already == 2 && st.failed == 0 && st.marker_written);
    assert(read_state(dir, folded, "mpos", false, NULL, 0) == 25);
    assert(read_state(dir, folded, "pos", false, NULL, 0) == 100);
    assert(read_state(dir, folded, "mread", false, NULL, 0) == 30);
    assert(read_state(dir, folded, "mpag", false, NULL, 0) == 31);
    assert(read_state(dir, folded, "bread", false, NULL, 0) == 900);
    assert(!state_exists(dir, legacy_a, "mpos", false));
    assert(!state_exists(dir, legacy_b, "mpos", false));
    assert(!state_exists(dir, legacy_b, "pos", false));
    assert(!state_exists(dir, legacy_a, "bread", false));

    /* Interrupted rerun: marker lost (crash before it landed),
     * rerun is a no-op over the folded files; a source left
     * behind by a crash between merge-write and remove re-merges
     * to the same value. */
    {
        char marker[512];
        snprintf(marker, sizeof(marker), "%s/%s", dir,
                 PICCO_STATE_MIGRATE_MARKER);
        assert(remove(marker) == 0);
        assert(picco_state_migrate_dir(dir, &st));
        assert(st.renamed == 0 && st.merged == 0 && st.already == 5);
        assert(st.marker_written);
        assert(read_state(dir, folded, "mpos", false, NULL, 0) == 25);
        assert(remove(marker) == 0);
        write_state(dir, legacy_a, "mpos", false, 10, OWNER_A, 1000000);
        assert(picco_state_migrate_dir(dir, &st));
        assert(st.merged == 1 && st.marker_written);
        assert(read_state(dir, folded, "mpos", false, NULL, 0) == 25);
        assert(!state_exists(dir, legacy_a, "mpos", false));
    }

    /* No-owner legacy: cannot attribute, left in place for
     * dual-read; marker still written (no rescan every boot). */
    make_dir("no_owner", dir, sizeof(dir));
    write_state(dir, legacy_a, "mpos", false, 9, NULL, 1000000);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.no_owner == 1 && st.renamed == 0 && st.marker_written);
    assert(state_exists(dir, legacy_a, "mpos", false));
    assert(!state_exists(dir, folded, "mpos", false));

    /* Corrupt value and hash/owner mismatch: left in place,
     * counted, marker written. */
    make_dir("corrupt", dir, sizeof(dir));
    {
        char name[64], body[512];
        state_name(name, sizeof(name), legacy_a, "mpos", false);
        snprintf(body, sizeof(body), "junk\n%s\n", OWNER_A);
        write_raw(dir, name, body, 1000000);
        state_name(name, sizeof(name), 0xdeadbeefu, "pos", false);
        snprintf(body, sizeof(body), "42\n%s\n", OWNER_A);
        write_raw(dir, name, body, 1000000);
    }
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.corrupt == 2 && st.renamed == 0 && st.marker_written);
    assert(state_exists(dir, legacy_a, "mpos", false));
    assert(state_exists(dir, 0xdeadbeefu, "pos", false));
    assert(!state_exists(dir, folded, "mpos", false));

    /* .bak-only and main+.bak: backups fold with their primary. */
    make_dir("bak_only", dir, sizeof(dir));
    write_state(dir, legacy_a, "mpos", true, 14, OWNER_A, 1000000);
    write_state(dir, legacy_c, "pos", false, 77, OWNER_C, 1000000);
    write_state(dir, legacy_c, "pos", true, 70, OWNER_C, 1000000);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.renamed == 3 && st.failed == 0 && st.marker_written);
    assert(read_state(dir, folded, "mpos", true, NULL, 0) == 14);
    assert(read_state(dir, folded_c, "pos", false, NULL, 0) == 77);
    assert(read_state(dir, folded_c, "pos", true, NULL, 0) == 70);
    assert(!state_exists(dir, legacy_a, "mpos", true));

    /* Already folded: untouched, counted, marker written. */
    make_dir("already", dir, sizeof(dir));
    write_state(dir, folded, "mpos", false, 21, OWNER_B, 1000000);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.already == 1 && st.renamed == 0 && st.merged == 0);
    assert(st.marker_written);
    assert(read_state(dir, folded, "mpos", false, owner, sizeof(owner)) == 21);
    assert(strcmp(owner, OWNER_B) == 0);

    /* Collision: folded name owned by a different path; merging
     * would steal its place, so both stay and dual-read covers
     * the legacy file under its own spelling. */
    make_dir("collision", dir, sizeof(dir));
    write_state(dir, folded, "mpos", false, 3,
                "/sdcard/manga/Other Series/Vol.01", 1000000);
    write_state(dir, legacy_a, "mpos", false, 17, OWNER_A, 1000000);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.collision == 1 && st.merged == 0 && st.marker_written);
    assert(read_state(dir, folded, "mpos", false, NULL, 0) == 3);
    assert(read_state(dir, legacy_a, "mpos", false, NULL, 0) == 17);

    /* Marker skip: a card already migrated is not rescanned,
     * even if a legacy-named file appears later (dual-read's job). */
    make_dir("marker_skip", dir, sizeof(dir));
    write_raw(dir, PICCO_STATE_MIGRATE_MARKER, "1\n", 0);
    write_state(dir, legacy_a, "mpos", false, 17, OWNER_A, 1000000);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.marker_present && st.scanned == 0);
    assert(state_exists(dir, legacy_a, "mpos", false));
    assert(!state_exists(dir, folded, "mpos", false));

    /* Absent dir (fresh card): success, nothing scanned, no
     * marker invented. Bad args fail. */
    snprintf(dir, sizeof(dir), "%s/no_such_dir", root);
    assert(picco_state_migrate_dir(dir, &st));
    assert(st.scan_ok && st.scanned == 0 && !st.marker_written);
    assert(!picco_state_migrate_dir(NULL, &st));
    assert(!picco_state_migrate_dir("", &st));

    printf("all picco_state_migrate tests passed (%s)\n", root);
    return 0;
}
