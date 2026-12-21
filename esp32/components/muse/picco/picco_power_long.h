/* Pure hold-Power request states (host-tested,
 * tests/test_picco_power_long.c).
 *
 * The input task posts REQUESTED and waits; the UI task claims it,
 * decides, and leaves a terminal EDITOR/POWEROFF for the waiter to
 * clear back to IDLE. If deciding takes longer than the waiter's
 * whole budget (slow SD prefs load opening the lock editor), the
 * waiter swallows that hold and leaves; the terminal state the UI
 * writes afterwards then has no waiter left to clear it. Without
 * stale-terminal recovery every later hold would fail the IDLE
 * claim and power off -- including from the lock screen, where a
 * hold should open the editor -- until reboot. */
#pragma once

enum PiccoPowerLongState {
    POWER_LONG_IDLE = 0,
    POWER_LONG_REQUESTED,
    POWER_LONG_CLAIMED,
    POWER_LONG_EDITOR,
    POWER_LONG_POWEROFF,
};

enum PiccoPowerLongEntry {
    PICCO_POWER_LONG_CLAIM = 0,    /* idle: post this hold's request */
    PICCO_POWER_LONG_CLEAR_STALE,  /* terminal with no waiter: reset, retry */
    PICCO_POWER_LONG_POWER_OFF,    /* genuinely in flight: wedge escape */
};

static inline enum PiccoPowerLongEntry picco_power_long_entry(int state)
{
    if (state == POWER_LONG_IDLE) return PICCO_POWER_LONG_CLAIM;
    if (state == POWER_LONG_EDITOR || state == POWER_LONG_POWEROFF)
        return PICCO_POWER_LONG_CLEAR_STALE;
    return PICCO_POWER_LONG_POWER_OFF;
}
