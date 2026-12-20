/*
 * BOOX Picco — reading-stats pure logic: counter sanitizing and
 * trash-name parsing for Undo delete. Host-tested; the UI owns NVS
 * and the filesystem.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A lifetime of page turns is far below this; anything past it is
 * corrupt NVS, not reading. */
#define PICCO_STATS_PAGES_MAX 1000000000u

/* Clamp corrupt counters and restore the today <= total invariant
 * (today is a subset of all time, so a larger today means total
 * was the torn value). */
static inline void picco_stats_sanitize(uint32_t *today, uint32_t *total)
{
    if (!today || !total) return;
    if (*today > PICCO_STATS_PAGES_MAX) *today = PICCO_STATS_PAGES_MAX;
    if (*total > PICCO_STATS_PAGES_MAX) *total = PICCO_STATS_PAGES_MAX;
    if (*today > *total) *total = *today;
}

/* Saturating increment: a wrapped counter would read as a fresh
 * reader and break the every-10 save cadence. */
static inline uint32_t picco_stats_bump(uint32_t v)
{
    return v >= PICCO_STATS_PAGES_MAX ? PICCO_STATS_PAGES_MAX : v + 1;
}

/* Should "pages today" reset? Only with a set clock and a stored
 * day that is not today. An unset clock (pre-NTP wake) must never
 * wipe the count, and a stored day in the future (clock stepped
 * back) keeps counting into the same bucket rather than resetting
 * repeatedly. Days are local day numbers (picco_lock_local_day). */
static inline bool picco_stats_roll_day(int32_t stored_day, int32_t today_day,
                                        bool clock_set)
{
    if (!clock_set || today_day <= 0) return false;
    if (stored_day <= 0) return true;      /* first run / legacy */
    return today_day > stored_day;
}

/* Merge page turns counted in RAM while the stored counters were
 * unreadable (transient NVS error) back onto the stored values once
 * they read again. Pending turns always add to the lifetime total;
 * they add to "today" only when they were counted on the stored
 * day, or on an unset-clock day (pending_day 0) that cannot be told
 * apart from it. A pending day newer than the stored day means the
 * stored "today" is yesterday's: it resets to the pending count.
 * Saturates at PICCO_STATS_PAGES_MAX like picco_stats_bump. */
static inline void picco_stats_merge_pending(uint32_t *today, uint32_t *total,
                                             int32_t *day,
                                             uint32_t pending_today,
                                             uint32_t pending_total,
                                             int32_t pending_day)
{
    if (!today || !total || !day) return;
    uint64_t t = (uint64_t)*total + pending_total;
    *total = t > PICCO_STATS_PAGES_MAX ? PICCO_STATS_PAGES_MAX
                                       : (uint32_t)t;
    if (pending_day > *day) {
        *today = pending_today;
        *day = pending_day;
    } else {
        uint64_t d = (uint64_t)*today + pending_today;
        *today = d > PICCO_STATS_PAGES_MAX ? PICCO_STATS_PAGES_MAX
                                           : (uint32_t)d;
    }
    picco_stats_sanitize(today, total);
}

/* Parse a trash entry name: <lib>-<epoch>[-dup<k>]-<name>, as
 * written by picco_news_delete_now (legacy same-second collisions
 * used -<k>- instead of -dup<k>-; those parse as part of the name,
 * which is the best that can be done — a real name may start with
 * digits). Only known libraries restore; a foreign file dropped in
 * /sdcard/trash must never be "restored" into a library, and the
 * lib must never be ".." or a state folder. On success *rest points
 * into name at the original filename and *epoch_out (when given)
 * is the deletion epoch. */
static inline bool picco_stats_trash_parse(const char *name, char *lib,
                                           size_t lib_cap,
                                           const char **rest_out,
                                           int64_t *epoch_out)
{
    static const char *const LIBS[] = {"news", "books", "manga",
                                       "maps", "comics"};
    if (!name || !lib || lib_cap < 8 || !rest_out) return false;
    const char *dash = strchr(name, '-');
    if (!dash || dash == name) return false;
    size_t lib_len = (size_t)(dash - name);
    bool known = false;
    for (size_t i = 0; i < sizeof(LIBS) / sizeof(LIBS[0]); i++)
        if (strlen(LIBS[i]) == lib_len && memcmp(name, LIBS[i], lib_len) == 0)
            known = true;
    if (!known || lib_len + 1 > lib_cap) return false;

    const char *p = dash + 1;
    /* Epoch: 9-11 digits, value past 2023-11 (1700000000). Bounded
     * digit count keeps a torn name from overflowing the parse. */
    int64_t epoch = 0;
    int digits = 0;
    while (p[digits] >= '0' && p[digits] <= '9') {
        if (digits >= 11) return false;
        epoch = epoch * 10 + (p[digits] - '0');
        digits++;
    }
    if (digits < 9 || epoch <= 1700000000LL || p[digits] != '-') return false;
    const char *rest = p + digits + 1;

    /* Optional collision marker: dup<k>- with k in 2..99. */
    if (strncmp(rest, "dup", 3) == 0) {
        const char *q = rest + 3;
        int k = 0, kd = 0;
        while (q[kd] >= '0' && q[kd] <= '9' && kd < 3) {
            k = k * 10 + (q[kd] - '0');
            kd++;
        }
        if (kd >= 1 && kd <= 2 && k >= 2 && q[kd] == '-' && q[kd + 1])
            rest = q + kd + 1;
    }
    if (!rest[0] || strchr(rest, '/') || strcmp(rest, ".") == 0 ||
        strcmp(rest, "..") == 0)
        return false;
    memcpy(lib, name, lib_len);
    lib[lib_len] = '\0';
    *rest_out = rest;
    if (epoch_out) *epoch_out = epoch;
    return true;
}

#ifdef __cplusplus
}
#endif
