/* Natural filename order ("Vol 2" before "Vol 10"), case-insensitive.
 * Pure, header only, host-testable (tests/test_picco_natural.c).
 *
 * Digit runs compare by significant length then lexically, never via
 * strtoul: a run longer than ULONG_MAX saturated both sides to the
 * same value and ordered by whatever followed. Equal values with
 * different zero padding ("01" vs "1") and case-only differences
 * ("A" vs "a") get a deterministic tie-break instead of comparing
 * equal, so qsort order never depends on readdir order. */
#pragma once

#include <ctype.h>
#include <string.h>

static inline int picco_natural_cmp(const char *a, const char *b)
{
    if (!a || !b) return a == b ? 0 : a ? 1 : -1;
    const char *oa = a, *ob = b;
    int zero_tie = 0;
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            const char *sa = a, *sb = b;
            while (*a == '0') a++;
            while (*b == '0') b++;
            const char *ea = a, *eb = b;
            while (isdigit((unsigned char)*ea)) ea++;
            while (isdigit((unsigned char)*eb)) eb++;
            size_t la = (size_t)(ea - a), lb = (size_t)(eb - b);
            if (la != lb) return la < lb ? -1 : 1;
            int c = la ? memcmp(a, b, la) : 0;
            if (c) return c < 0 ? -1 : 1;
            if (!zero_tie) {   /* same value: fewer leading zeros first */
                size_t za = (size_t)(a - sa), zb = (size_t)(b - sb);
                if (za != zb) zero_tie = za < zb ? -1 : 1;
            }
            a = ea;
            b = eb;
        } else {
            /* Decimal extra page/chapter ("010.5.jpg") vs its base
             * ("010.jpg"): both sides sit on '.', but only one dot is a
             * decimal point (digit before and after). The decimal side is
             * the larger number; plain char compare put ".5" before
             * ".jpg" ('5' < 'j'), reading the extra page first. */
            if (*a == '.' && *b == '.' && a > oa && b > ob &&
                isdigit((unsigned char)a[-1]) && isdigit((unsigned char)b[-1])) {
                int da = isdigit((unsigned char)a[1]);
                int db = isdigit((unsigned char)b[1]);
                if (da != db) return da ? 1 : -1;
            }
            int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
            if (ca != cb) return ca < cb ? -1 : 1;
            a++;
            b++;
        }
    }
    if (*a || *b) return *a ? 1 : -1;
    if (zero_tie) return zero_tie;
    return strcmp(oa, ob);
}
