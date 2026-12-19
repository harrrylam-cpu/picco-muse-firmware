/*
 * BOOX Picco — pure sync manifest/URL guards (host-testable).
 * picco_sync.c owns the network and the card.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Manifest/synced.txt paths are joined under /sdcard/ into 256-byte
 * buffers: reject anything that could escape the card root, truncate
 * (two long paths truncating onto one file would collide), land in
 * the device's own state folder (a manifest entry must never
 * overwrite or mirror-delete sync_key/library.idx/favorites), or
 * collide with the .part/.bak names a download swaps through. A
 * synced file always lives under a folder (news/, books/, ...). */
static inline bool picco_sync_rel_path_ok(const char *rel)
{
    if (!rel || !rel[0] || strlen(rel) > 240) return false;
    if (rel[0] == '/' || strchr(rel, '\\')) return false;
    if (!strchr(rel, '/')) return false;            /* folder/file, never a root file */
    if (strncmp(rel, ".picco_state/", 13) == 0) return false;
    size_t len = strlen(rel);
    if ((len > 5 && strcmp(rel + len - 5, ".part") == 0) ||
        (len > 4 && strcmp(rel + len - 4, ".bak") == 0))
        return false;
    const char *p = rel;
    for (;;) {
        const char *slash = strchr(p, '/');
        size_t n = slash ? (size_t)(slash - p) : strlen(p);
        if (n == 0) return false;                    /* "//" or trailing "/" */
        if ((n == 1 && p[0] == '.') ||
            (n == 2 && p[0] == '.' && p[1] == '.')) return false;
        if (!slash) return true;
        p = slash + 1;
    }
}

/* A manifest "size" as an exact byte count, or -1 when it isn't one
 * (missing, fractional, negative, absurd): casting 1e30 to int64 is
 * UB, and a fractional size can never match the card copy, so it
 * would re-download forever. 0 stays 0: the script converts those. */
static inline int64_t picco_sync_manifest_size(bool is_number, double v)
{
    if (!is_number || !(v >= 0) || v > 512.0 * 1024 * 1024) return -1;
    int64_t n = (int64_t)v;
    return (double)n == v ? n : -1;
}

/* A manifest "added"/"updated" epoch worth stamping, or 0. Bounded
 * like the library index: (time_t)1e30 is UB, not a date. */
static inline int64_t picco_sync_manifest_epoch(bool is_number, double v)
{
    if (!is_number || v < 1e9 || v >= 4e9) return 0;
    return (int64_t)v;
}

/* Percent-encode a query value (token, Drive file id): a raw '&' or
 * '#' in either would split the query and smuggle parameters.
 * False when it doesn't fit whole — never fetch a cut value. */
static inline bool picco_sync_url_encode(const char *in, char *out, size_t cap)
{
    if (!in || !out || cap == 0) return false;
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
        bool safe = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                    (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' ||
                    *p == '.' || *p == '~';
        if (safe) {
            if (o + 1 >= cap) return false;
            out[o++] = (char)*p;
        } else {
            if (o + 3 >= cap) return false;
            out[o++] = '%';
            out[o++] = hex[*p >> 4];
            out[o++] = hex[*p & 15];
        }
    }
    out[o] = '\0';
    return true;
}

/* Separator before action=...: a GAS URL that already carries a
 * query (a pasted deployment URL with ?usp=sharing and the like)
 * needs '&', not a second '?'. */
static inline char picco_sync_gas_sep(const char *gas_url)
{
    return (gas_url && strchr(gas_url, '?')) ? '&' : '?';
}

/* Actions are internal names ([a-z0-9_]); anything else in the URL
 * unencoded could smuggle a second parameter. */
static inline bool picco_sync_action_ok(const char *action)
{
    if (!action || !action[0] || strlen(action) > 32) return false;
    for (const char *p = action; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') ||
              *p == '_'))
            return false;
    return true;
}
