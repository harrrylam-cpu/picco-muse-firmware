/* Host tests: USB drive-mode state/action logic.
 * cc -Wall -Wextra -Werror test_picco_usbdrive.c */
#include <assert.h>
#include <stdio.h>
#include "../picco_usbdrive_logic.h"

int main(void)
{
    /* Normal states. */
    assert(picco_usbdrive_logic_state(false, false, false, false) ==
           PICCO_USBDRIVE_LOGIC_OFF);
    assert(picco_usbdrive_logic_state(false, true, true, false) ==
           PICCO_USBDRIVE_LOGIC_WAITING);
    assert(picco_usbdrive_logic_state(false, true, true, true) ==
           PICCO_USBDRIVE_LOGIC_CONNECTED);
    /* A transition in flight always reads as on to the guards. */
    assert(picco_usbdrive_logic_state(true, false, false, false) ==
           PICCO_USBDRIVE_LOGIC_WAITING);
    assert(picco_usbdrive_logic_state(true, true, true, true) ==
           PICCO_USBDRIVE_LOGIC_WAITING);

    /* Failed enable/disable leftovers (s_on false, driver/storage
     * still held, /sdcard unmounted) must not read as OFF, or the
     * OTA/sync/sleep guards open while the card is the computer's. */
    assert(picco_usbdrive_logic_state(false, false, true, false) ==
           PICCO_USBDRIVE_LOGIC_WAITING);
    assert(picco_usbdrive_logic_state(false, false, true, true) ==
           PICCO_USBDRIVE_LOGIC_WAITING);

    /* Normal toggles and no-ops. */
    assert(picco_usbdrive_logic_action(true, false, false) ==
           PICCO_USBDRIVE_ACTION_ENABLE);
    assert(picco_usbdrive_logic_action(true, true, true) ==
           PICCO_USBDRIVE_ACTION_NONE);
    assert(picco_usbdrive_logic_action(false, true, true) ==
           PICCO_USBDRIVE_ACTION_DISABLE);
    assert(picco_usbdrive_logic_action(false, false, false) ==
           PICCO_USBDRIVE_ACTION_NONE);

    /* Toggle-off with leftovers retries teardown; toggle-on also
     * still works (drive_enable finishes the old teardown first). */
    assert(picco_usbdrive_logic_action(false, false, true) ==
           PICCO_USBDRIVE_ACTION_DISABLE);
    assert(picco_usbdrive_logic_action(true, false, true) ==
           PICCO_USBDRIVE_ACTION_ENABLE);

    /* Enable-failure remount: /sdcard may only come back once BOTH
     * TinyUSB pieces are gone. Driver uninstalled but storage delete
     * failed still leaves the storage object (and its SDMMC host/card)
     * holding the card; remounting then gives one card two owners
     * and clears the usbmsc flag so hotplug joins in. Toggle-off
     * (DISABLE above) is the teardown retry that remounts. */
    assert(picco_usbdrive_logic_remount_ok(false, false));
    assert(!picco_usbdrive_logic_remount_ok(true, false));
    assert(!picco_usbdrive_logic_remount_ok(false, true));
    assert(!picco_usbdrive_logic_remount_ok(true, true));

    /* Manual toggle-off while the computer has the card mounted is
     * refused (eject there first); WAITING toggles off freely and a
     * leftover teardown retry is never refused. */
    assert(picco_usbdrive_logic_disable_refused(false, true, true));
    assert(!picco_usbdrive_logic_disable_refused(false, true, false));
    assert(!picco_usbdrive_logic_disable_refused(false, false, true));
    assert(!picco_usbdrive_logic_disable_refused(true, true, true));

    printf("usbdrive ok\n");
    return 0;
}
