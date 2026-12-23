/*
 * BOOX Picco — deleted-path ("gone list") matching, pure and host-testable.
 *
 * The card is FAT (case-insensitive) and sync matches manifest paths
 * case-insensitively, so gone records must too: deleting
 * books/Dune.epub on device must block a manifest Books/dune.epub,
 * or sync resurrects it. ASCII fold only; other bytes compare exact.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

static inline bool picco_gone_prefix_ci(const char *s, const char *prefix,
                                        size_t len)
{
    for (size_t i = 0; i < len; i++) {
        unsigned char a = (unsigned char)s[i];
        unsigned char b = (unsigned char)prefix[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b - 'A' + 'a');
        if (a != b) return false;   /* also stops at a NUL mismatch */
    }
    return true;
}

/* Exact record match: line[0..len) equals rel, case-folded. */
static inline bool picco_gone_exact(const char *line, size_t len,
                                    const char *rel)
{
    return strlen(rel) == len && picco_gone_prefix_ci(rel, line, len);
}

/* A gone line covers rel: folder lines ("manga/Series/") cover
 * everything inside them, other lines must match exactly. */
static inline bool picco_gone_line_covers(const char *line, size_t len,
                                          const char *rel)
{
    if (!len) return false;
    if (line[len - 1] == '/') return picco_gone_prefix_ci(rel, line, len);
    return picco_gone_exact(line, len, rel);
}

/* Undelete: should this gone line be dropped for rel? Exact always;
 * folder coverage either direction only when !exact_only. */
static inline bool picco_gone_drop(const char *line, size_t len,
                                   const char *rel, size_t rel_len,
                                   bool exact_only)
{
    if (!len) return false;
    if (picco_gone_exact(line, len, rel)) return true;
    if (exact_only) return false;
    if (line[len - 1] == '/' && picco_gone_prefix_ci(rel, line, len))
        return true;
    if (rel_len && rel[rel_len - 1] == '/' &&
        picco_gone_prefix_ci(line, rel, rel_len))
        return true;
    return false;
}
