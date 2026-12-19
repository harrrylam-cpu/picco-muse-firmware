/* Pure helpers for picco_ai.c, host-tested (tests/test_picco_ai.c). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* Task names go into the request URL unencoded: plain lowercase only,
 * so a stray "&"/"#" can never smuggle extra query parameters. */
static inline bool picco_ai_task_valid(const char *task)
{
    if (!task || !task[0]) return false;
    size_t n = 0;
    for (const char *p = task; *p; p++, n++)
        if (*p < 'a' || *p > 'z') return false;
    return n < 12;   /* fits picco_ai_status_t.task */
}

/* strlcpy that never leaves a split UTF-8 sequence at the cut, but
 * keeps a complete multi-byte character ending exactly at the cut. */
static inline void picco_ai_copy_utf8(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src) return;
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        size_t i = n;
        while (i && ((unsigned char)src[i - 1] & 0xC0) == 0x80) i--;
        if (i == n) {           /* ends on ASCII or a lone lead byte */
            if (n && (unsigned char)src[n - 1] >= 0xC0) n--;
        } else if (!i) {
            n = 0;              /* nothing but continuation bytes */
        } else {
            unsigned char lead = (unsigned char)src[i - 1];
            if (lead < 0xC0) n = i;   /* orphan continuations */
            else {
                size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
                if (n - (i - 1) < need) n = i - 1;
            }
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Status line: one line of printable text (script error strings can
 * carry newlines/controls that render as tofu). UTF-8 safe cut. */
static inline void picco_ai_copy_status(char *dst, size_t cap, const char *src)
{
    picco_ai_copy_utf8(dst, cap, src ? src : "");
    for (char *p = dst; *p; p++)
        if ((unsigned char)*p < 0x20 || (unsigned char)*p == 0x7F) *p = ' ';
}
