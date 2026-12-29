#include "../picco_natural.c"  /* out-of-line cmp (2b) */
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
    /* Fractions compare place by place, not as integers. */
    assert(picco_natural_cmp("010.5.jpg", "010.25.jpg") > 0);
    assert(picco_natural_cmp("010.05.jpg", "010.5.jpg") < 0);
    assert(picco_natural_cmp("010.50.jpg", "010.5.jpg") > 0); /* tie-break */
    assert(picco_natural_cmp("Chapter 10.25.cbz", "Chapter 10.5.cbz") < 0);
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
    /* Unicode spaces fold to a plain space: mixed separators must not
     * decide before the digits ("Vol<NBSP>2" read after "Vol 10"). */
    assert(picco_natural_cmp("Vol\xc2\xa0" "2", "Vol 10") < 0);   /* NBSP */
    assert(picco_natural_cmp("Vol 2", "Vol\xc2\xa0" "10") < 0);
    assert(picco_natural_cmp("Vol\xe2\x80\xaf" "2", "Vol 10") < 0); /* U+202F */
    assert(picco_natural_cmp("Vol\xe2\x80\x82" "2", "Vol 10") < 0); /* en space */
    assert(picco_natural_cmp("Vol\xe2\x80\x8a" "2", "Vol 10") < 0); /* hair space */
    assert(picco_natural_cmp("Vol\xe1\x9a\x80" "2", "Vol 10") < 0); /* U+1680 */
    assert(picco_natural_cmp("Vol\xe2\x81\x9f" "2", "Vol 10") < 0); /* U+205F */
    assert(picco_natural_cmp("page\xc2\xa0" "2.jpg", "page 10.jpg") < 0);
    /* NEL/LS/PS read as space here too (every other blank table does):
     * unfolded, "Vol<LS>2" sorted after "Vol 10". */
    assert(picco_natural_cmp("Vol\xc2\x85" "2", "Vol 10") < 0);   /* NEL */
    assert(picco_natural_cmp("Vol\xe2\x80\xa8" "2", "Vol 10") < 0); /* LS */
    assert(picco_natural_cmp("Vol\xe2\x80\xa9" "2", "Vol 10") < 0); /* PS */
    assert(picco_natural_cmp("page\xe2\x80\xa8" "2.jpg", "page 10.jpg") < 0);
    /* ZWSP (U+200B) is not a space and stays unfolded. */
    assert(picco_natural_cmp("Vol\xe2\x80\x8b" "2", "Vol 10") > 0);
    puts("natural ok");
    return 0;
}
