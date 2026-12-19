#include "../picco_natural.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    assert(picco_natural_cmp("Vol 2", "Vol 10") < 0);
    assert(picco_natural_cmp("ch10", "ch2") > 0);
    assert(picco_natural_cmp("Ch.2", "ch.2") != 0);          /* case tie-break */
    assert(picco_natural_cmp("a01", "a1") > 0);              /* zero-pad tie-break */
    assert(picco_natural_cmp("a01b", "a1a") > 0);            /* rest decides first */
    assert(picco_natural_cmp("a001", "a01") > 0);
    assert(picco_natural_cmp("page 007", "page 7") > 0);
    assert(picco_natural_cmp("x", "x") == 0);
    assert(picco_natural_cmp("abc", "abcd") < 0);
    assert(picco_natural_cmp("a0", "a00") < 0);
    /* Digit runs past ULONG_MAX must still order by value. */
    assert(picco_natural_cmp("p99999999999999999999", "p100000000000000000000") < 0);
    assert(picco_natural_cmp("p18446744073709551616", "p18446744073709551615") > 0);
    assert(picco_natural_cmp("p00018446744073709551616", "p18446744073709551616") > 0);
    puts("natural ok");
    return 0;
}
