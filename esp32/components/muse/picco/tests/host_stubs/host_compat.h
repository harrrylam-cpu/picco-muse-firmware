/* Force-included on host: BSD string helpers the firmware gets
 * from ESP-IDF newlib. */
#pragma once
#include <stddef.h>
#include <string.h>
static inline size_t picco_host_strlcpy(char *dst, const char *src, size_t cap)
{
    size_t n = strlen(src);
    if (cap) {
        size_t c = n < cap - 1 ? n : cap - 1;
        memcpy(dst, src, c);
        dst[c] = '\0';
    }
    return n;
}
static inline size_t picco_host_strlcat(char *dst, const char *src, size_t cap)
{
    size_t d = strnlen(dst, cap);
    size_t n = strlen(src);
    if (d < cap) picco_host_strlcpy(dst + d, src, cap - d);
    return d + n;
}
#define strlcpy picco_host_strlcpy
#define strlcat picco_host_strlcat
