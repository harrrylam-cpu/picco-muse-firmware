/* Byte ring for the log tail (picco_logs.c): newest bytes win,
 * a write longer than the ring keeps its tail only. Pure/host-tested. */
#pragma once

#include <stddef.h>
#include <string.h>

static inline void picco_ring_put(char *buf, size_t cap, size_t *head,
                                  size_t *fill, const char *t, size_t n)
{
    if (!buf || cap == 0 || !head || !fill || !t) return;
    if (*head >= cap) *head %= cap;
    if (n >= cap) { t += n - cap; n = cap; }
    size_t first = cap - *head < n ? cap - *head : n;
    memcpy(buf + *head, t, first);
    if (n > first) memcpy(buf, t + first, n - first);
    *head = (*head + n) % cap;
    *fill = (*fill + n > cap) ? cap : *fill + n;
}

/* Copy the newest min(fill, out_cap-1) bytes, NUL-terminated. */
static inline size_t picco_ring_get(const char *buf, size_t cap, size_t head,
                                    size_t fill, char *out, size_t out_cap)
{
    if (!buf || !out || out_cap == 0 || cap == 0) return 0;
    if (fill > cap) fill = cap;
    head %= cap;
    size_t n = fill < out_cap - 1 ? fill : out_cap - 1;
    size_t start = (head + cap - n) % cap;
    size_t first = cap - start < n ? cap - start : n;
    memcpy(out, buf + start, first);
    if (n > first) memcpy(out + first, buf, n - first);
    out[n] = '\0';
    return n;
}
