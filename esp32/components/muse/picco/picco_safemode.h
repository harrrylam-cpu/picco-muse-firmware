/*
 * BOOX Picco: safe-mode boot sequence.
 *
 * A bad-boot counter in NVS ("picco_safe"/"bad") counts crash
 * resets and is cleared only once the boot proves itself with
 * 60 s of stable uptime (first render proved nothing: a reader
 * page rendered, then the next decode panicked, 26 reboots).
 * Three consecutive
 * start-ups that never prove themselves (crash / panic / watchdog / reset
 * first) land in safe mode: a minimal page with revert / pin / manual
 * update check / sync / clear-and-reboot / sleep, and none of the
 * automatic machinery (autosync, auto-update install, pet animation,
 * mini-apps) that might be what is looping.
 *
 * Holding a side (page-turn) button through start-up forces safe mode too.
 *
 * Safe mode never marks an OTA trial healthy and never clears its own
 * counter by sitting there or sleeping: leaving is an explicit choice
 * (Clear safe mode & reboot, or reverting to the previous build).
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_SAFEMODE_BAD_LIMIT 3

/* Earliest boot point, before board/settings init: brings NVS up
 * itself, then runs the boot check so a crash in board/SD/I2C/
 * touch/display init still counts toward safe mode. If NVS cannot
 * come up here, the hub-setup call below retries once settings
 * has it up. */
void picco_safemode_early_boot_check(void);

/* Increments the bad-boot counter, samples the side buttons for a
 * forced entry, logs the verdict. Exactly once per boot: after the
 * early check this only returns the recorded verdict. Returns true
 * when this boot is safe mode. */
bool picco_safemode_boot_check(void);

bool picco_safemode_active(void);
/* This boot followed a panic/watchdog reset (vs clean/power-on).
 * Crash quarantine keys off this, independent of the counter:
 * a clean reboot mid-open must never quarantine good content. */
bool picco_safemode_crash_reset(void);
/* UI watchdog only: mark this restart as a wedge crash before
 * esp_restart(), so the next boot counts it toward safe mode and
 * quarantines the suspect like a panic. RTC memory: survives the
 * software reset, not a power loss (which breaks the loop anyway). */
void picco_safemode_note_ui_wedge(void);
/* Consecutive unproven start-ups, including this one. */
int picco_safemode_bad_boots(void);
/* "3 unhealthy boots" / "side button held" / "" when not in safe mode. */
const char *picco_safemode_reason(void);

/* First render is NOT proof (no-op, kept for callers). */
void picco_safemode_first_render(void);
/* 60 s stable uptime proves the boot: clear the counter.
 * No-op in safe mode, and only writes NVS once. */
void picco_safemode_mark_healthy(void);
/* A clean sleep after 60 s stable uptime is also proof. No-op in
 * safe mode (sleeping from the safe page wakes back into safe
 * mode until it is cleared or reverted). */
void picco_safemode_clean_sleep(void);

/* Explicit exit: clear the counter and restart into a normal boot. */
void picco_safemode_clear_and_reboot(void);

/* Clear the counter without rebooting: reverting to the previous
 * build or installing a fix from safe mode switches slots and
 * restarts itself, and the counter must not greet that clean boot
 * back on the safe page (revert looked failed; reverting again
 * ping-ponged slots). Safe mode stays active until the restart. */
void picco_safemode_clear_counter(void);

#ifdef __cplusplus
}
#endif
