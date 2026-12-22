/*
 * BOOX Picco: safe-mode boot sequence.
 *
 * A bad-boot counter in NVS ("picco_safe"/"bad") is incremented early in
 * every start-up and cleared only once the boot proves itself: the
 * first successful render of a real page, or a clean sleep. A crash
 * before any render still counts. Three consecutive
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

/* Early in hub setup (UI task, internal stack: NVS writes happen here).
 * Increments the bad-boot counter, samples the side buttons for a forced
 * entry, logs the verdict. Returns true when this boot is safe mode. */
bool picco_safemode_boot_check(void);

bool picco_safemode_active(void);
/* Consecutive unproven start-ups, including this one. */
int picco_safemode_bad_boots(void);
/* "3 unhealthy boots" / "side button held" / "" when not in safe mode. */
const char *picco_safemode_reason(void);

/* The boot proved itself (first real page rendered): clear the
 * counter. No-op in safe mode, and only writes NVS once. */
void picco_safemode_first_render(void);
void picco_safemode_mark_healthy(void);
/* A clean sleep is also proof. No-op in safe mode (sleeping from the safe
 * page wakes back into safe mode until it is cleared or reverted). */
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
