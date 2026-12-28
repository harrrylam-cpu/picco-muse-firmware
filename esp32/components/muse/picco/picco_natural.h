/* Natural filename order ("Vol 2" before "Vol 10"), case-insensitive.
 * Pure, header only, host-testable (tests/test_picco_natural.c).
 *
 * Digit runs compare by significant length then lexically, never via
 * strtoul: a run longer than ULONG_MAX saturated both sides to the
 * same value and ordered by whatever followed. Equal values with
 * different zero padding ("01" vs "1") and case-only differences
 * ("A" vs "a") get a deterministic tie-break instead of comparing
 * equal, so qsort order never depends on readdir order.
 *
 * Fullwidth ASCII (Japanese-release manga: "Ｖｏｌ．２", page "１０.jpg")
 * folds to ASCII, digits included, mixed runs too: byte order put
 * "２" after "１０" and after every ASCII name, so pages read
 * 1, 10, 2. Unicode spaces (U+3000, NBSP, narrow NBSP, en/em and
 * other U+2000-200A spaces, U+1680, U+205F, plus NEL/LS/PS like
 * every other blank table — copy-pasted folder names carry them)
 * fold to a plain space: unfolded, the separator byte decided
 * before the digits, so "Vol<NBSP>2" sorted after "Vol 10". */
#pragma once

#include <ctype.h>
#include <string.h>

/* Digit value at p (ASCII or fullwidth U+FF10-FF19), else -1.
 * *w gets the byte width when a digit is found. */
static inline int picco_nat_digit(const char *p, int *w)
{
    unsigned char c = (unsigned char)*p;
    if (isdigit(c)) { *w = 1; return c - '0'; }
    if (c == 0xEF && (unsigned char)p[1] == 0xBC &&
        (unsigned char)p[2] >= 0x90 && (unsigned char)p[2] <= 0x99) {
        *w = 3;
        return (unsigned char)p[2] - 0x90;
    }
    return -1;
}

/* Folded char at p: fullwidth ASCII U+FF01-FF5E to ASCII, Unicode
 * spaces to a plain space, anything else its first byte. *w gets
 * the byte width consumed (1 unless folded). */
static inline int picco_nat_fold(const char *p, int *w)
{
    unsigned char c = (unsigned char)*p;
    unsigned char c1 = c ? (unsigned char)p[1] : 0;
    unsigned char c2 = c1 ? (unsigned char)p[2] : 0;
    *w = 1;
    if (c == 0xC2 && (c1 == 0xA0 || c1 == 0x85)) {        /* NBSP, NEL */
        *w = 2;
        return ' ';
    }
    if (c == 0xE1 && c1 == 0x9A && c2 == 0x80) {          /* U+1680 */
        *w = 3;
        return ' ';
    }
    if (c == 0xE2 && c1 == 0x80 &&
        ((c2 >= 0x80 && c2 <= 0x8A) || c2 == 0xA8 || c2 == 0xA9 ||
         c2 == 0xAF)) {                 /* U+2000-200A, LS/PS, U+202F */
        *w = 3;
        return ' ';
    }
    if (c == 0xE2 && c1 == 0x81 && c2 == 0x9F) {          /* U+205F */
        *w = 3;
        return ' ';
    }
    if (c == 0xEF && (unsigned char)p[1] == 0xBC &&
        (unsigned char)p[2] >= 0x81 && (unsigned char)p[2] <= 0xBF) {
        *w = 3;
        return 0x21 + ((unsigned char)p[2] - 0x81);
    }
    if (c == 0xEF && (unsigned char)p[1] == 0xBD &&
        (unsigned char)p[2] >= 0x80 && (unsigned char)p[2] <= 0x9E) {
        *w = 3;
        return 0x60 + ((unsigned char)p[2] - 0x80);
    }
    if (c == 0xE3 && (unsigned char)p[1] == 0x80 &&
        (unsigned char)p[2] == 0x80) {
        *w = 3;
        return ' ';
    }
    return c;
}

static inline int picco_natural_cmp(const char *a, const char *b)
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
