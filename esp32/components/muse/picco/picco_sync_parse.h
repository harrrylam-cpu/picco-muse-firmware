/*
 * BOOX Picco — pure sync manifest/URL guards (host-testable).
 * picco_sync.c owns the network and the card.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "picco_sd.h"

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
        if (!slash) break;
        p = slash + 1;
    }
    /* Names FAT can't store verbatim (illegal chars, trailing
     * dot/space, CON/AUX/...): the download would fail or land
     * under a stripped name the synced list never matches, so the
     * item re-downloads every sync forever. Skip it whole. */
    return picco_fat_rel_path_ok(rel);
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

/* The stored Apps Script URL: https with a host, no fragment (the
 * query would land after '#' and never reach the script), no
 * spaces/controls/backslash. An http URL would send the sync token
 * in plaintext on the first hop, so it is refused like Ask's. */
static inline bool picco_sync_gas_url_ok(const char *url)
{
    if (!url || strncmp(url, "https://", 8) != 0) return false;
    const char *host = url + 8;
    if (!*host || *host == '/' || *host == '?' || *host == '#') return false;
    for (const char *q = url; *q; ++q) {
        unsigned char c = (unsigned char)*q;
        if (c <= ' ' || c == '#' || c == '"' || c == '<' || c == '>' ||
            c == '\\' || c == 0x7f)
            return false;
    }
    return true;
}

/* Item-only download filter: the tapped book file itself, or files
 * under the tapped series/chapter folder. A raw prefix also matched
 * "manga/One Piece" for a "manga/One" tap (and "Dune.epub2" for
 * "Dune.epub"), downloading a neighbour Harry never asked for. */
static inline bool picco_sync_item_match(const char *prefix, const char *path)
{
    if (!prefix || !prefix[0] || !path) return false;
    size_t n = strlen(prefix);
    while (n > 1 && prefix[n - 1] == '/') n--;   /* folder tap may carry one */
    return strncmp(path, prefix, n) == 0 &&
           (path[n] == '\0' || path[n] == '/');
}

/* Mirror-delete folder pruning may only remove folders BELOW a
 * library folder: "/sdcard/comics" itself (14 chars, longer than
 * "/sdcard/manga") used to be rmdir'd when its last synced file
 * went, because the old guard compared lengths, not depth. */
static inline bool picco_sync_prune_ok(const char *dir)
{
    if (!dir || strncmp(dir, "/sdcard/", 8) != 0) return false;
    const char *rest = dir + 8;
    const char *slash = strchr(rest, '/');
    return slash && slash != rest && slash[1] != '\0';
}

/* One synced-sizes line "<size>\t<path>" (len excludes the newline):
 * the size, or -1 when the line is not exactly that shape. A corrupt
 * line used to strtoll to 0, and a converted file (manifest size 0)
 * then "matched" a copy that was never on the card. */
static inline int64_t picco_sync_sizes_size(const char *line, size_t len)
{
    if (!line || len < 3) return -1;
    size_t i = 0;
    int64_t v = 0;
    while (i < len && line[i] >= '0' && line[i] <= '9') {
        v = v * 10 + (line[i] - '0');
        if (v > 2147483647LL) return -1;
        i++;
    }
    if (i == 0 || i >= len || line[i] != '\t' || i + 1 >= len) return -1;
    for (size_t j = i + 1; j < len; j++) {
        unsigned char c = (unsigned char)line[j];
        if (c < ' ' || c == 0x7f) return -1;
    }
    return v;
}
