/* Host tests: hold-Power request state machine entry decision.
 * cc -Wall -Wextra -Werror test_picco_power_long.c */
#include <assert.h>
#include <stdio.h>
#include "../picco_power_long.h"

int main(void)
{
    /* Idle: a fresh hold may post its request. */
    assert(picco_power_long_entry(POWER_LONG_IDLE) ==
           PICCO_POWER_LONG_CLAIM);
    /* A request genuinely in flight keeps the wedge escape:
     * this hold powers off rather than queueing behind it. */
    assert(picco_power_long_entry(POWER_LONG_REQUESTED) ==
           PICCO_POWER_LONG_POWER_OFF);
    assert(picco_power_long_entry(POWER_LONG_CLAIMED) ==
           PICCO_POWER_LONG_POWER_OFF);
    /* Terminal states are normally cleared by the waiting hold.
     * If the UI decided after that hold gave up waiting, the
     * terminal state is stale: clear it and serve this hold
     * instead of powering off on every hold until reboot. */
    assert(picco_power_long_entry(POWER_LONG_EDITOR) ==
           PICCO_POWER_LONG_CLEAR_STALE);
    assert(picco_power_long_entry(POWER_LONG_POWEROFF) ==
           PICCO_POWER_LONG_CLEAR_STALE);
    /* Unknown values fail safe to power off. */
    assert(picco_power_long_entry(-1) == PICCO_POWER_LONG_POWER_OFF);
    assert(picco_power_long_entry(99) == PICCO_POWER_LONG_POWER_OFF);
    puts("test_picco_power_long: ok");
    return 0;
}
