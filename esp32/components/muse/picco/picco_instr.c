/*
 * BOOX Picco instrumentation: sleep/wake drain log persisted on SD
 * (/sdcard/.picco_state/instr.txt) so it survives reboot/crash, plus
 * heap low-watermark summary for Stats + auto-sent diagnostics.
 * Pure ring/aggregate logic lives in picco_instr.h (host-tested).
 */
#include "picco_instr.h"
#include "picco_clock.h"
#include "picco_hw.h"
#include "picco_safemode.h"
#include "muse_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"

#define INSTR_PATH "/sdcard/.picco_state/instr.txt"
#define INSTR_TMP  "/sdcard/.picco_state/instr.tmp"

/* EXT_RAM: ~1.3K of events must not eat internal BSS budget. */
static EXT_RAM_BSS_ATTR picco_instr_t s_instr;
static bool s_loaded;
static bool s_wake_recorded;

static void instr_load(void)
{
    if (s_loaded) return;
    s_loaded = true;
    picco_instr_init(&s_instr);
    FILE *f = fopen(INSTR_PATH, "rb");
    if (!f) return;
    static EXT_RAM_BSS_ATTR char buf[8192];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    picco_instr_parse(&s_instr, buf);
}

static void instr_save(void)
{
    static EXT_RAM_BSS_ATTR char buf[8192];
    int n = picco_instr_serialize(&s_instr, buf, sizeof(buf));
    if (n <= 0) return;
    mkdir("/sdcard/.picco_state", 0775);
    FILE *f = fopen(INSTR_TMP, "wb");
    if (!f) return; /* no card / USB drive: RAM copy still counts */
    fwrite(buf, 1, (size_t)n, f);
    fclose(f);
    rename(INSTR_TMP, INSTR_PATH);
}

static picco_instr_event_t instr_event(int kind)
{
    muse_power_t pw = muse_state_power();
    int64_t now = (int64_t)time(NULL);
    picco_instr_event_t e = {};
    e.ts = now;
    e.pct = (int16_t)(pw.battery_pct > 100 ? 100 : pw.battery_pct);
    e.kind = (uint8_t)kind;
    e.trusted = picco_clock_stale(now, picco_ntp_last_sync()) ? 0 : 1;
    int bad = picco_safemode_bad_boots();
    e.bad_boots = (uint8_t)(bad < 0 ? 0 : bad > 255 ? 255 : bad);
    e.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000LL);
    return e;
}

/* Every deep-sleep path (picco_bless_before_deep_sleep hook). */
void picco_instr_record_sleep(void)
{
    instr_load();
    picco_instr_event_t e = instr_event(PICCO_INSTR_SLEEP);
    picco_instr_push(&s_instr, &e);
    instr_save();
    ESP_LOGI("picco.instr", "sleep %d%% trusted=%d bad=%d uptime=%us",
             e.pct, e.trusted, e.bad_boots, (unsigned)e.uptime_s);
}

/* Once per boot, after SD is up. Wake-cause code: lowest set bit. */
void picco_instr_record_wake(void)
{
    if (s_wake_recorded) return;
    s_wake_recorded = true;
    instr_load();
    picco_instr_event_t e = instr_event(PICCO_INSTR_WAKE);
    uint32_t causes = (uint32_t)esp_sleep_get_wakeup_causes();
    e.wake = causes ? (uint8_t)__builtin_ctz(causes) : 0xFF;
    picco_instr_push(&s_instr, &e);
    instr_save();
    char line[128];
    picco_instr_drain_line(&s_instr.agg, line, sizeof(line));
    ESP_LOGI("picco.instr", "wake %d%% cause=%u trusted=%d bad=%d | %s",
             e.pct, causes, e.trusted, e.bad_boots, line);
}

/* Heap low-watermarks since boot + free now, internal and PSRAM. */
void picco_instr_heap_line(char *buf, size_t cap)
{
    snprintf(buf, cap, "Heap min int %uK psram %uK (free %uK/%uK)",
             (unsigned)(heap_caps_get_minimum_free_size(
                            MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_minimum_free_size(
                            MALLOC_CAP_SPIRAM) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}

void picco_instr_drain_summary(char *buf, size_t cap)
{
    instr_load();
    picco_instr_drain_line(&s_instr.agg, buf, cap);
}
