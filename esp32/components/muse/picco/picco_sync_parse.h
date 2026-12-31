/*
 * BOOX Picco — pure sync manifest/URL guards (host-testable).
 * picco_sync.c owns the network and the card.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>

#include "picco_sd.h"

/* HTTP body held whole in PSRAM beside retained caches: past
 * 2 MiB it can never fit the ~2.7 MB heap, so crossing the cap
 * is deterministic too-big, not transient OOM/retry. */
#define PICCO_HTTP_BODY_MAX_BYTES (2u * 1024u * 1024u)
static inline bool picco_http_body_feasible(size_t len, size_t add)
{
    return len <= PICCO_HTTP_BODY_MAX_BYTES &&
           add < PICCO_HTTP_BODY_MAX_BYTES - len;
}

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
    if (strncasecmp(rel, ".picco_state/", 13) == 0) return false;  /* FAT is case-insensitive */
    size_t len = strlen(rel);
    if ((len > 5 && strcasecmp(rel + len - 5, ".part") == 0) ||
        (len > 4 && strcasecmp(rel + len - 4, ".bak") == 0))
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
    if (!is_number || !(v >= 1e9) || v >= 4e9) return 0;  /* !(>=) also rejects NaN */
    return (int64_t)v;
}

/* Manifest attempt plan. Code.gs serves its cached manifest
 * only while <15 min old; past that the request itself pays
 * the Drive walk (~1 min, no bytes sent until it finishes),
 * so an hourly quiet sync almost always rebuilds. Giving
 * only manual fresh=1 the 120 s per-op budget left quiet
 * sync at 60 s: overnight logs 2026-12-30 show three
 * ESP_ERR_HTTP_EAGAIN (timed out before any data) in a row
 * on two builds, ~5.5 min awake holding link.register off
 * its 16K DMA block. First attempt gets the rebuild budget
 * manual or quiet; retries read the cache that rebuild
 * wrote. After a silent timeout, wait 20 s so the server
 * execution the client abandoned can finish and write that
 * cache (and DMA/link can recover) before retrying; two
 * silent timeouts give up -- a third identical wait only
 * burns battery, the next wake retries. Fast failures keep
 * the old 3-attempt/3 s/8 s shape. */
static inline int picco_sync_manifest_timeout_ms(int attempt)
{
    return attempt <= 0 ? 120000 : 60000;
}
static inline int picco_sync_manifest_wait_ms(int attempt,
                                              bool prev_timed_out)
{
    if (prev_timed_out) return 20000;
    return attempt <= 1 ? 3000 : 8000;
}
static inline bool picco_sync_manifest_retry(int attempt, int timeouts)
{
    return attempt < 2 && timeouts < 2;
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
    if (!url || strncasecmp(url, "https://", 8) != 0) return false;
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
 * "Dune.epub"), downloading a neighbour Harry never asked for.
 * Case-insensitive: FAT is, and the tapped prefix comes from the card
 * scan while manifest paths come from Drive — a case-only rename
 * matched nothing and Download "succeeded" fetching zero files. */
static inline bool picco_sync_item_match(const char *prefix, const char *path)
{
    if (!prefix || !prefix[0] || !path) return false;
    size_t n = strlen(prefix);
    while (n > 1 && prefix[n - 1] == '/') n--;   /* folder tap may carry one */
    return strncasecmp(path, prefix, n) == 0 &&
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

/* One synced-sizes line "<size>\t<updated>\t<path>" (len excludes
 * the newline); legacy lines are "<size>\t<path>" with updated 0
 * (unknown). Size alone trusted forever meant a same-size
 * replacement in Drive -- or any re-converted page, manifest size
 * 0 -- never re-downloaded. A corrupt line used to strtoll to 0,
 * and a converted file (manifest size 0) then "matched" a copy
 * that was never on the card. */
static inline bool picco_sync_sizes_parse(const char *line, size_t len,
                                          int64_t *size_out,
                                          int64_t *updated_out,
                                          size_t *path_off_out)
{
    if (!line || len < 3) return false;
    size_t i = 0;
    int64_t v = 0;
    while (i < len && line[i] >= '0' && line[i] <= '9') {
        v = v * 10 + (line[i] - '0');
        if (v > 2147483647LL) return false;
        i++;
    }
    if (i == 0 || i >= len || line[i] != '\t' || i + 1 >= len) return false;
    size_t path = i + 1;
    int64_t updated = 0;
    /* Optional epoch field: digits then a second tab. A legacy
     * path cannot contain a tab (control char, rejected below),
     * so this is unambiguous. */
    size_t j = path;
    int64_t u = 0;
    while (j < len && line[j] >= '0' && line[j] <= '9') {
        u = u * 10 + (line[j] - '0');
        if (u >= 4000000000LL) return false;
        j++;
    }
    if (j > path && j < len && line[j] == '\t') {
        if (j + 1 >= len) return false;
        updated = u;
        path = j + 1;
    }
    for (size_t k = path; k < len; k++) {
        unsigned char c = (unsigned char)line[k];
        if (c < ' ' || c == 0x7f) return false;
    }
    if (size_out) *size_out = v;
    if (updated_out) *updated_out = updated;
    if (path_off_out) *path_off_out = path;
    return true;
}

static inline int64_t picco_sync_sizes_size(const char *line, size_t len)
{
    int64_t v = -1;
    return picco_sync_sizes_parse(line, len, &v, NULL, NULL) ? v : -1;
}

/* The card copy predates the Drive file: re-download even at the
 * same size. No baseline (legacy line) or no manifest epoch (old
 * script) trusts the copy -- never mass re-download the library
 * on an index-format upgrade. */
static inline bool picco_sync_sizes_stale(int64_t stored_updated,
                                          int64_t manifest_updated)
{
    return stored_updated > 0 && manifest_updated > stored_updated;
}

/* Mirror deletion eligibility: only files sync itself manages
 * outside the book/manga lanes (Harry: those are a manual deletion
 * queue, Drive gaps must never wipe them). The wrong-list guard
 * counts these only — a renamed manga series used to count as
 * hundreds of "missing" files and block news cleanup forever. */
static inline bool picco_sync_mirror_eligible(const char *rel)
{
    if (!rel) return false;
    if (strncasecmp(rel, "books/", 6) == 0 ||
        strncasecmp(rel, "manga/", 6) == 0) return false;  /* FAT case-insensitive */
    return picco_sync_rel_path_ok(rel);
}

/* Missing-id seen guard: a manifest entry with a valid path but a
 * missing/non-string id is skipped by the download pass (queue and
 * direct loop alike) before its seen_add, so mirror deletion read
 * the card copy as gone from Drive and deleted it (comics/maps/
 * inbox eligible; one bad entry trips no wrong-list guard). Such
 * an entry must still reach the seen list. Valid-id entries take
 * the normal path (no duplicate seen record); news/ belongs to
 * the RSS purge, not the seen list; unsafe paths never record. */
static inline bool picco_sync_seen_guard(bool id_is_string, const char *rel)
{
    if (id_is_string || !rel) return false;
    if (strncasecmp(rel, "news/", 5) == 0) return false;
    return picco_sync_rel_path_ok(rel);
}

/* RSS-era news files (Harry cleanup): Dash News replaced the RSS
 * lane, so a full sync purges /sdcard/news instead of downloading
 * more of it. Only plain files under news/ qualify -- never
 * books/manga (manual deletion queue), never .picco_state (Dash
 * News archive/read state lives there), never escapes. */
static inline bool picco_sync_rss_purge_ok(const char *rel)
{
    if (!rel || strncasecmp(rel, "news/", 5) != 0) return false;
    /* Interrupted RSS downloads leave .part/.bak behind: purge
     * those too (validate the name with the suffix stripped). */
    size_t len = strlen(rel);
    if ((len > 5 && strcasecmp(rel + len - 5, ".part") == 0) ||
        (len > 4 && strcasecmp(rel + len - 4, ".bak") == 0)) {
        char buf[256];
        size_t cut = len - (rel[len - 1] == 't' || rel[len - 1] == 'T' ? 5 : 4);
        if (cut >= sizeof(buf)) return false;
        memcpy(buf, rel, cut);
        buf[cut] = '\0';
        return picco_sync_rel_path_ok(buf);
    }
    return picco_sync_rel_path_ok(rel);
}

/* One download chunk reply's own bookkeeping (Code.gs sends
 * total/offset/length/eof beside data_b64). The client used to
 * trust only eof and the decoded length, so a file changed in
 * Drive mid-download spliced two versions into one card copy, and
 * a reply that ignored offset/limit could loop a sync for hours. */
typedef struct {
    int64_t total;
    int64_t offset;
    int64_t length;
    bool eof;
} picco_sync_chunk_t;

static inline const char *picco_sync_field_(const char *resp,
                                            const char *end,
                                            const char *name)
{
    size_t n = strlen(name);
    for (const char *p = resp; p + n <= end; p++)
        if (memcmp(p, name, n) == 0) return p + n;
    return NULL;
}

static inline bool picco_sync_field_int_(const char *p, const char *end,
                                         int64_t *out)
{
    while (p < end && *p == ' ') p++;
    if (p >= end || *p < '0' || *p > '9') return false;
    int64_t v = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        if (v > 512LL * 1024 * 1024) return false;
        p++;
    }
    if (p < end && *p != ',' && *p != '}' && *p != ' ') return false;
    *out = v;
    return true;
}

/* 1 = all four fields present and well-formed, 0 = none present
 * (an old script: legacy eof-only handling), -1 = partial or
 * malformed (never guess). Fields are read only before data_b64,
 * whose alphabet cannot contain them. */
static inline int picco_sync_chunk_parse(const char *resp,
                                         picco_sync_chunk_t *out)
{
    if (!resp || !out) return -1;
    memset(out, 0, sizeof(*out));
    const char *data = strstr(resp, "\"data_b64\"");
    const char *end = data ? data : resp + strlen(resp);
    const char *tp = picco_sync_field_(resp, end, "\"total\":");
    const char *op = picco_sync_field_(resp, end, "\"offset\":");
    const char *lp = picco_sync_field_(resp, end, "\"length\":");
    const char *ep = picco_sync_field_(resp, end, "\"eof\":");
    int have = (tp != NULL) + (op != NULL) + (lp != NULL) + (ep != NULL);
    if (have == 0) return 0;
    if (have != 4) return -1;
    if (!picco_sync_field_int_(tp, end, &out->total) ||
        !picco_sync_field_int_(op, end, &out->offset) ||
        !picco_sync_field_int_(lp, end, &out->length))
        return -1;
    while (ep < end && *ep == ' ') ep++;
    if (ep + 4 <= end && memcmp(ep, "true", 4) == 0 &&
        (ep + 4 == end || ep[4] == ',' || ep[4] == '}' || ep[4] == ' '))
        out->eof = true;
    else if (ep + 5 <= end && memcmp(ep, "false", 5) == 0 &&
             (ep + 5 == end || ep[5] == ',' || ep[5] == '}' || ep[5] == ' '))
        out->eof = false;
    else
        return -1;
    return 1;
}

/* A chunk the client may write: it answers the offset asked, stays
 * within the limit asked, agrees with the total every earlier chunk
 * named (known_total, -1 = none yet), and eof means exactly the
 * end. A changed-in-Drive file still downloads whole: its total
 * simply differs from the manifest size, consistently. */
static inline bool picco_sync_chunk_ok(int parse_rc,
                                       const picco_sync_chunk_t *c,
                                       int64_t req_offset, int64_t limit,
                                       int64_t dec_len, bool legacy_eof,
                                       int64_t known_total,
                                       int64_t *total_out)
{
    if (total_out) *total_out = known_total;
    if (dec_len < 0 || limit <= 0 || dec_len > limit) return false;
    if (parse_rc < 0) return false;
    if (parse_rc == 0) {
        /* Legacy reply after a bookkeeping one is a different
         * script mid-file: refuse the splice. */
        if (known_total >= 0) return false;
        return legacy_eof || dec_len > 0;
    }
    if (!c) return false;
    if (c->offset != req_offset || c->length != dec_len) return false;
    if (c->total < req_offset + dec_len) return false;
    if (known_total >= 0 && c->total != known_total) return false;
    if (c->eof != (req_offset + dec_len == c->total)) return false;
    if (dec_len == 0 && !c->eof) return false;
    if (total_out) *total_out = c->total;
    return true;
}

/* A status copy the UI may print: the sync task writes the struct
 * while the UI copies it, so a torn copy must still be NUL-ended,
 * control-free, and carry counts a progress bar can divide by. */
static inline void picco_sync_status_sane(int *downloaded, int *total,
                                          int *done, int *eta_s,
                                          int *rate_x10,
                                          char *status, size_t cap)
{
    if (downloaded && (*downloaded < 0 || *downloaded > 1000000))
        *downloaded = *downloaded < 0 ? 0 : 1000000;
    if (total && (*total < 0 || *total > 1000000))
        *total = *total < 0 ? 0 : 1000000;
    if (done) {
        if (*done < 0) *done = 0;
        if (total && *total > 0 && *done > *total) *done = *total;
        if (*done > 1000000) *done = 1000000;
    }
    if (eta_s && *eta_s < -1) *eta_s = -1;
    if (eta_s && *eta_s > 86400) *eta_s = 86400;
    if (rate_x10 && (*rate_x10 < 0 || *rate_x10 > 100000))
        *rate_x10 = *rate_x10 < 0 ? 0 : 100000;
    if (status && cap) {
        status[cap - 1] = '\0';
        for (size_t i = 0; status[i]; i++) {
            unsigned char ch = (unsigned char)status[i];
            if (ch < ' ' || ch == 0x7f) status[i] = ' ';
        }
    }
}

/* Seen-set identity for mirror deletion: FAT is case-insensitive,
 * so a case-only rename in Drive ("Comics/..." this sync,
 * "comics/..." in synced.txt) is the same card file. Exact-case
 * matching read it as gone and mirror-deleted the file sync had
 * just proven present (or, past 20 files, tripped the wrong-list
 * guard and blocked cleanup + the synced-list rewrite every sync).
 * Hash and compare both fold ASCII case; the sizes index shares
 * the hash but still compares exact, so case variants there just
 * probe past each other. */
static inline uint32_t picco_sync_path_hash_ci(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

/* One seen-blob line (path bytes, then '\n') vs a synced.txt path. */
static inline bool picco_sync_seen_match(const char *seen_line,
                                         const char *rel, size_t n)
{
    return seen_line && rel &&
           strncasecmp(seen_line, rel, n) == 0 && seen_line[n] == '\n';
}

/* A download that failed (or landed unprovable): a non-empty old
 * copy on the card is still readable, so it stays in the library
 * index and sizes index at its OLD size — stored != manifest size,
 * so the next sync retries the download. With no old copy the pass
 * cannot prove the item either way, so the index must stay
 * incomplete and keep the previous one instead of replacing it
 * minus items that may still be on the card. */
static inline bool picco_sync_failed_keep_old(int64_t old_size)
{
    return old_size > 0;
}

/* Whether a failed download counts toward the 20-in-a-row abort
 * streak. Only transport/systemic failures do: no HTTP response,
 * a 5xx from the script, or a local write failure (card full --
 * every later file fails the same way). A per-file refusal
 * (4xx, a 200 whose chunk reply disagrees, a dest folder) must
 * not: the queue is sorted, so 20 persistently bad files early
 * in it aborted every sync at the same point and nothing behind
 * them ever landed, hourly retries burning awake time. */
static inline bool picco_sync_dl_fail_counts(int http_code,
                                             bool http_attempted,
                                             bool local_systemic)
{
    if (local_systemic) return true;
    if (!http_attempted) return false;
    return http_code == 0 || http_code >= 500;
}

/* A download that landed empty (the Drive file was truncated to
 * 0 after the manifest, or a page conversion produced nothing)
 * must not swap over a readable old copy: the swap removes the
 * .bak, so the good book/page would be gone whole. With no old
 * copy the empty file lands as before — a genuinely empty new
 * item still indexes, and its size-0 record never size-hits, so
 * a later non-empty Drive version is picked up. */
static inline bool picco_sync_empty_keep_old(int64_t downloaded,
                                             int64_t old_size)
{
    return downloaded == 0 && old_size > 0;
}
