/* Natural filename order ("Vol 2" before "Vol 10"), case-insensitive.
 * Pure, host-testable (tests/test_picco_natural.c); the compare
 * itself is out-of-line in picco_natural.c (step 2b).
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

#ifdef __cplusplus
extern "C" {
#endif
int picco_natural_cmp(const char *a, const char *b);  /* out-of-line: one copy, see .c (step 2b) */
#ifdef __cplusplus
}
#endif
