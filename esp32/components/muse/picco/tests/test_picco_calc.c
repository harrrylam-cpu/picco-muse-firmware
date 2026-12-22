/* cc -Wall -Wextra -Werror -I.. test_picco_calc.c -lm -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include "../picco_calc.h"
static int near(double a, double b) { return fabs(a - b) < 0.01; }
int main(void)
{
    bool ok;
    assert(near(picco_calc_apply(2, '+', 3, &ok), 5) && ok);
    assert(near(picco_calc_apply(10, '/', 4, &ok), 2.5) && ok);
    picco_calc_apply(1, '/', 0, &ok); assert(!ok);
    assert(near(picco_calc_apply(15, '%', 80, &ok), 12) && ok); /* tip */
    assert(near(picco_calc_unit(0, 100), 212));
    assert(near(picco_calc_unit(1, 32), 0));
    assert(near(picco_calc_unit(2, 10), 6.21));
    assert(near(picco_calc_unit(4, 1), 2.20));
    assert(near(picco_calc_unit(10, 1), 236.59));
    assert(picco_wifi_quality(-30) == 100);
    assert(picco_wifi_quality(-90) == 0);
    assert(picco_wifi_quality(-60) == 50);
    puts("calc tests passed");
    return 0;
}
