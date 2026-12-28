/* Pure Picco clock/NTP/RTC helpers (host-tested, tests/test_picco_clock.c).
 *
 * The PCF8563/BM8563 RTC holds UTC in BCD registers 0x02..0x08. The old
 * decode masked and converted without validating: a corrupt-but-VL-clear
 * RTC (month 0, day 39, hour 63, BCD nibble 0xA) normalized through
 * timegm() into a plausible wrong wall clock at boot, and every
 * "clock is set" check downstream believed it. Decode now validates
 * BCD nibbles, ranges, and the real day-in-month (leap years included),
 * and rejects the century bit (19xx is not a set clock for us).
 *
 * NTP bookkeeping: a last-sync stamp in the future means the clock
 * stepped back after syncing, so the shown time is not trustworthy
 * ("~" stale) and a fresh sync is due. The old now-last > 48 h test
 * called a future stamp fresh for as long as the step lasted. */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

/* Epochs before this are "clock never set" (2023-11-14). */
#define PICCO_CLOCK_SANE_EPOCH 1700000000LL
/* NTP answers outside 2025..2099 are bogus (rogue/captive-portal DNS
 * can point pool.ntp.org anywhere); never stamp or store them. */
#define PICCO_CLOCK_NTP_MIN_EPOCH 1735689600LL   /* 2025-01-01 UTC */
#define PICCO_CLOCK_NTP_MAX_EPOCH 4102444800LL   /* 2100-01-01 UTC */

static inline bool picco_clock_epoch_sane(int64_t epoch)
{
    return epoch >= PICCO_CLOCK_SANE_EPOCH;
}

static inline bool picco_clock_ntp_plausible(int64_t epoch)
{
    return epoch >= PICCO_CLOCK_NTP_MIN_EPOCH &&
           epoch < PICCO_CLOCK_NTP_MAX_EPOCH;
}

static inline int picco_clock_days_in_month(int year, int mon1)
{
    static const int dim[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (mon1 < 1 || mon1 > 12) return 0;
    int d = dim[mon1 - 1];
    if (mon1 == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))
        d++;
    return d;
}

/* A struct tm we are willing to write into the RTC (UTC, 2000..2099:
 * the year register is two BCD digits with a century flag we keep 0). */
static inline bool picco_rtc_tm_valid(const struct tm *t)
{
    if (!t) return false;
    if (t->tm_sec < 0 || t->tm_sec > 59) return false;
    if (t->tm_min < 0 || t->tm_min > 59) return false;
    if (t->tm_hour < 0 || t->tm_hour > 23) return false;
    if (t->tm_wday < 0 || t->tm_wday > 6) return false;
    if (t->tm_mon < 0 || t->tm_mon > 11) return false;
    if (t->tm_year < 100 || t->tm_year > 199) return false;
    return t->tm_mday >= 1 &&
           t->tm_mday <= picco_clock_days_in_month(t->tm_year + 1900,
                                                   t->tm_mon + 1);
}

/* Decode PCF8563 registers 0x02..0x08 (sec, min, hour, day, weekday,
 * month, year) into *out. False on VL (integrity lost), century bit
 * (19xx), non-BCD nibbles, or any out-of-range field; *out untouched
 * on failure so a caller can keep its previous value. */
static inline bool picco_rtc_decode(const uint8_t r[7], struct tm *out)
{
    if (!r || !out) return false;
    if (r[0] & 0x80) return false;   /* VL: clock integrity lost */
    if (r[5] & 0x80) return false;   /* century: 19xx, not our clock */
    /* Mask off flag bits, then every nibble must be a BCD digit. */
    const uint8_t v[7] = {
        (uint8_t)(r[0] & 0x7F), (uint8_t)(r[1] & 0x7F),
        (uint8_t)(r[2] & 0x3F), (uint8_t)(r[3] & 0x3F),
        (uint8_t)(r[4] & 0x07), (uint8_t)(r[5] & 0x1F), r[6],
    };
    for (int i = 0; i < 7; i++) {
        if (i == 4) continue;        /* weekday is a plain 0..6 count */
        if ((v[i] & 0x0F) > 9 || (v[i] >> 4) > 9) return false;
    }
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_sec = (v[0] & 0x0F) + (v[0] >> 4) * 10;
    t.tm_min = (v[1] & 0x0F) + (v[1] >> 4) * 10;
    t.tm_hour = (v[2] & 0x0F) + (v[2] >> 4) * 10;
    t.tm_mday = (v[3] & 0x0F) + (v[3] >> 4) * 10;
    t.tm_wday = v[4];
    t.tm_mon = (v[5] & 0x0F) + (v[5] >> 4) * 10 - 1;
    t.tm_year = (v[6] & 0x0F) + (v[6] >> 4) * 10 + 100;   /* 20yy */
    if (!picco_rtc_tm_valid(&t)) return false;
    *out = t;
    return true;
}

/* Header "~": never synced this boot, synced >48 h ago, or the stamp
 * is in the future (clock stepped back since; 5 min of slack for a
 * sync that landed mid-second). */
static inline bool picco_clock_stale(int64_t now, int64_t last_sync)
{
    if (last_sync <= 0) return true;
    if (last_sync > now + 300) return true;
    return now - last_sync > 48 * 3600;
}

/* Daily NTP refresh due: same future-stamp reasoning as stale. */
static inline bool picco_clock_sync_due(int64_t now, int64_t last_sync)
{
    if (last_sync <= 0) return true;
    if (last_sync > now + 300) return true;
    return now - last_sync > 24 * 3600;
}

/* Countdown days to a local-midnight target epoch: ceil of the gap,
 * 0 for today/past, -1 when the clock was never set (the old math
 * showed ~20,000 days from the 1970 clock). */
static inline long picco_clock_countdown_days(int64_t target, int64_t now)
{
    if (!picco_clock_epoch_sane(now)) return -1;
    int64_t diff = target - now;
    if (diff <= 0) return 0;
    return (long)((diff + 86399) / 86400);
}

/* Seconds until the nearest running Timer/Focus expiry, for arming
 * the sleep timer wake (0 = neither running, no wake). A running
 * clock whose remaining time already ran out -- it expired during
 * the sleep-screen wait, whose tick never fires it -- wakes in
 * 1 s so the boot toast lands, instead of reading as "no clock"
 * and sleeping through its own alarm in the preservation band. */
static inline int64_t picco_clock_next_wake_s(bool timer_running,
                                              int64_t timer_left_s,
                                              bool pomo_running,
                                              int64_t pomo_left_s)
{
    int64_t best = 0;
    if (timer_running) best = timer_left_s < 1 ? 1 : timer_left_s;
    if (pomo_running) {
        int64_t left = pomo_left_s < 1 ? 1 : pomo_left_s;
        if (!best || left < best) best = left;
    }
    return best;
}

/* Effective Focus seconds left: remaining_s only advances when
 * pomo_tick runs, and the tick does not run on the sleep screen
 * (its transition toast would land unseen there, then phases
 * would cycle through a long writer/quiet wait). Arming the
 * sleep wake or saving the deadline from the stale remaining
 * after such a wait woke Harry that many seconds after deep
 * sleep instead of at once. Subtract the unticked elapsed
 * (negative elapsed = clock stepped, ignore it); <=0 is an
 * expired phase and feeds picco_clock_next_wake_s's 1 s alarm,
 * so the wake restore fires the transition interactively. */
static inline int64_t picco_clock_pomo_left_s(int64_t remaining_s,
                                              int64_t elapsed_s)
{
    if (elapsed_s < 0) elapsed_s = 0;
    return remaining_s - elapsed_s;
}

/* A Timer deadline preserved across an invalid-epoch boot (kept in
 * NVS until the epoch is trustworthy again): what a save may do
 * with it. A live replacement timer supersedes it -- DROP, or
 * stopping that replacement resurrects the preserved deadline
 * into NVS (the hub Timer start/stop path never cleared it, only
 * the JSON app path did). Epoch valid and deadline ahead:
 * CONVERT back into a live timer. Otherwise KEEP it in NVS
 * (still no epoch, or already past: the next valid boot fires
 * the finished toast). */
enum picco_clock_preserved_action {
    PICCO_CLOCK_PRESERVED_NONE = 0,
    PICCO_CLOCK_PRESERVED_KEEP,
    PICCO_CLOCK_PRESERVED_CONVERT,
    PICCO_CLOCK_PRESERVED_DROP,
};
static inline enum picco_clock_preserved_action
picco_clock_preserved_action(int64_t preserved_end, bool has_live,
                             bool epoch_valid, int64_t now)
{
    if (preserved_end <= 0) return PICCO_CLOCK_PRESERVED_NONE;
    if (has_live) return PICCO_CLOCK_PRESERVED_DROP;
    if (epoch_valid && preserved_end > now)
        return PICCO_CLOCK_PRESERVED_CONVERT;
    return PICCO_CLOCK_PRESERVED_KEEP;
}

/* Restore could not open NVS for a reason other than "namespace
 * absent" (fresh device): RAM Timer/Stopwatch/Focus is a zeroed
 * stand-in, so the unconditional sleep save must not write it
 * over the stored clocks. */
static inline bool picco_clock_restore_blocks_save(bool open_ok,
                                                   bool not_found)
{
    return !open_ok && !not_found;
}

/* Same guard per key: namespace opened but one get transient-
 * failed, so that key's RAM value is a default stand-in and the
 * unconditional save would overwrite the stored clock field. */
static inline bool picco_clock_key_blocks_save(bool read_ok,
                                               bool not_found)
{
    return !read_ok && !not_found;
}

/* POSIX TZ string validation for the picco_config ntp_tz override.
 * newlib has no tzdata: an IANA name ("America/Vancouver") or plain
 * garbage parses as a zone name with a zero offset, silently shifting
 * the clock by the UTC offset. Only accept real POSIX forms:
 *   STDoffset [DST[offset][,start[/time],end[/time]]]
 * e.g. "PCT7", "PST8PDT,M3.2.0,M11.1.0", "<-07>7", "EST5EDT4,J96,J302".
 * The offset sign is POSIX-inverted (west is positive), as in PCT7. */
static inline bool picco_tz_name(const char **pp)
{
    const char *p = *pp;
    if (*p == '<') {
        p++;
        int n = 0;
        while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
               (*p >= '0' && *p <= '9') || *p == '+' || *p == '-') {
            p++;
            n++;
        }
        if (n < 3 || *p != '>') return false;
        *pp = p + 1;
        return true;
    }
    int n = 0;
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {
        p++;
        n++;
    }
    if (n < 3) return false;
    *pp = p;
    return true;
}

static inline bool picco_tz_offset(const char **pp, bool required)
{
    const char *p = *pp;
    if (*p == '+' || *p == '-') p++;
    if (*p < '0' || *p > '9') return !required && p == *pp;
    int hh = 0, digits = 0;
    while (*p >= '0' && *p <= '9' && digits < 2) {
        hh = hh * 10 + (*p++ - '0');
        digits++;
    }
    if (hh > 24) return false;
    for (int part = 0; part < 2 && *p == ':'; part++) {
        p++;
        if (p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9')
            return false;
        int v = (p[0] - '0') * 10 + (p[1] - '0');
        if (v > 59 || (hh == 24 && v != 0)) return false;
        p += 2;
    }
    *pp = p;
    return true;
}

static inline bool picco_tz_rule(const char **pp)
{
    const char *p = *pp;
    if (*p == 'J') {
        p++;
        int n = 0, digits = 0;
        while (*p >= '0' && *p <= '9' && digits < 3) {
            n = n * 10 + (*p++ - '0');
            digits++;
        }
        if (!digits || n < 1 || n > 365) return false;
    } else if (*p == 'M') {
        p++;
        int m = 0, digits = 0;
        while (*p >= '0' && *p <= '9' && digits < 2) {
            m = m * 10 + (*p++ - '0');
            digits++;
        }
        if (!digits || m < 1 || m > 12 || *p != '.') return false;
        p++;
        if (*p < '1' || *p > '5' || p[1] != '.') return false;
        p += 2;
        if (*p < '0' || *p > '6') return false;
        p++;
    } else if (*p >= '0' && *p <= '9') {
        int n = 0, digits = 0;
        while (*p >= '0' && *p <= '9' && digits < 3) {
            n = n * 10 + (*p++ - '0');
            digits++;
        }
        if (n > 365) return false;
    } else {
        return false;
    }
    if (*p == '/') {
        p++;
        /* Transition time: an offset-shaped value, may be negative
         * or past 24 in POSIX; keep it sane for newlib. */
        const char *q = p;
        if (!picco_tz_offset(&q, true) || q == p) return false;
        p = q;
    }
    *pp = p;
    return true;
}

static inline bool picco_tz_valid(const char *tz)
{
    if (!tz || !*tz) return false;
    const char *p = tz;
    if (!picco_tz_name(&p)) return false;
    if (!picco_tz_offset(&p, true)) return false;
    if (!*p) return true;
    if (!picco_tz_name(&p)) return false;          /* DST name */
    if (!picco_tz_offset(&p, false)) return false; /* DST offset, optional */
    if (!*p) return true;
    if (*p != ',') return false;
    p++;
    if (!picco_tz_rule(&p)) return false;
    if (*p != ',') return false;
    p++;
    if (!picco_tz_rule(&p)) return false;
    return *p == '\0';
}
