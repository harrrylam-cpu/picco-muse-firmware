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
    /* Decimal extra pages/chapters sort after their base, before the next
     * whole number — ".5" must not lose to the ".jpg" extension. */
    assert(picco_natural_cmp("010.5.jpg", "010.jpg") > 0);
    assert(picco_natural_cmp("010.jpg", "010.5.jpg") < 0);
    assert(picco_natural_cmp("010.5.jpg", "011.jpg") < 0);
    assert(picco_natural_cmp("Chapter 10.5.cbz", "Chapter 10.cbz") > 0);
    assert(picco_natural_cmp("Chapter 10.5", "Chapter 10") > 0);
    assert(picco_natural_cmp("010.1.jpg", "010.2.jpg") < 0);  /* parts keep order */
    assert(picco_natural_cmp("010a.jpg", "010.jpg") > 0);
    /* A dot not after a number is untouched: "a.5" is not a decimal. */
    assert(picco_natural_cmp("a.5", "a.jpg") < 0);
    /* Fullwidth digits/letters (Japanese-release manga) fold to ASCII:
     * byte order read pages 1, 10, 2 and put fullwidth names last. */
    assert(picco_natural_cmp("２.jpg", "１０.jpg") < 0);
    assert(picco_natural_cmp("２.jpg", "10.jpg") < 0);
    assert(picco_natural_cmp("10.jpg", "２.jpg") > 0);
    assert(picco_natural_cmp("Ｖｏｌ．２", "Vol.10") < 0);
    assert(picco_natural_cmp("Ｖｏｌ　２", "Vol 10") < 0);   /* U+3000 space */
    assert(picco_natural_cmp("０１０．５.jpg", "０１０.jpg") > 0);
    assert(picco_natural_cmp("０１０.jpg", "０１１.jpg") < 0);
    assert(picco_natural_cmp("p００７", "p7") > 0);          /* zero-pad tie */
    assert(picco_natural_cmp("２", "a") < 0);                /* digit < letter */
    puts("natural ok");
    return 0;
}
