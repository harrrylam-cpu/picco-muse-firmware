/* Natural filename order: the one out-of-line copy of
 * picco_natural_cmp (reduction step 2b; it was compiled into both
 * picco_reader and picco_formats as a header inline). Helpers stay
 * inline in the header. Host test includes this file. */
#include "picco_natural.h"

int picco_natural_cmp(const char *a, const char *b)
{
    if (!a || !b) return a == b ? 0 : a ? 1 : -1;
    const char *oa = a, *ob = b;
    int zero_tie = 0;
    int prev_digit = 0;   /* both sides just finished a digit run */
    int frac = 0;         /* next digit run is a decimal fraction */
    while (*a && *b) {
        int wa = 0, wb = 0;
        int da = picco_nat_digit(a, &wa);
        int db = picco_nat_digit(b, &wb);
        if (da >= 0 && db >= 0 && frac) {
            /* Fraction digits compare place by place, missing
             * digits as zero: integer compare put 10.5 before
             * 10.25 and 10.05 after 10.5. */
            size_t la = 0, lb = 0;
            int w = 1;
            const char *pa = a, *pb = b;
            while (picco_nat_digit(pa, &w) >= 0) { la++; pa += w; }
            while (picco_nat_digit(pb, &w) >= 0) { lb++; pb += w; }
            size_t n = la > lb ? la : lb;
            pa = a; pb = b;
            for (size_t i = 0; i < n; i++) {
                int va = 0, vb = 0;
                if (i < la) { va = picco_nat_digit(pa, &w); pa += w; }
                if (i < lb) { vb = picco_nat_digit(pb, &w); pb += w; }
                if (va != vb) return va < vb ? -1 : 1;
            }
            if (!zero_tie && la != lb)
                zero_tie = la < lb ? -1 : 1;
            a += (size_t)(pa - a);
            b += (size_t)(pb - b);
            frac = 0;
            prev_digit = 1;
        } else if (da >= 0 && db >= 0) {
            size_t za = 0, zb = 0;   /* leading-zero counts */
            while (da == 0) { za++; a += wa; da = picco_nat_digit(a, &wa); }
            while (db == 0) { zb++; b += wb; db = picco_nat_digit(b, &wb); }
            const char *sa = a, *sb = b;
            size_t la = 0, lb = 0;   /* significant digit counts */
            int w = 1;
            while (picco_nat_digit(a, &w) >= 0) { la++; a += w; }
            while (picco_nat_digit(b, &w) >= 0) { lb++; b += w; }
            if (la != lb) return la < lb ? -1 : 1;
            const char *pa = sa, *pb = sb;
            for (size_t i = 0; i < la; i++) {
                int va = picco_nat_digit(pa, &w); pa += w;
                int vb = picco_nat_digit(pb, &w); pb += w;
                if (va != vb) return va < vb ? -1 : 1;
            }
            if (!zero_tie && za != zb)   /* fewer leading zeros first */
                zero_tie = za < zb ? -1 : 1;
            prev_digit = 1;
        } else {
            int ca = picco_nat_fold(a, &wa);
            int cb = picco_nat_fold(b, &wb);
            /* Decimal extra page/chapter ("010.5.jpg") vs its base
             * ("010.jpg"): both sides sit on '.', but only one dot is a
             * decimal point (digit before and after). The decimal side is
             * the larger number; plain char compare put ".5" before
             * ".jpg" ('5' < 'j'), reading the extra page first. */
            if (ca == '.' && cb == '.' && prev_digit) {
                int w = 1;
                int na = picco_nat_digit(a + wa, &w) >= 0;
                int nb = picco_nat_digit(b + wb, &w) >= 0;
                if (na != nb) return na ? 1 : -1;
                frac = na && nb;
            } else {
                frac = 0;
            }
            ca = tolower(ca);
            cb = tolower(cb);
            if (ca != cb) return ca < cb ? -1 : 1;
            a += wa;
            b += wb;
            prev_digit = 0;
        }
    }
    if (*a || *b) return *a ? 1 : -1;
    if (zero_tie) return zero_tie;
    return strcmp(oa, ob);
}
