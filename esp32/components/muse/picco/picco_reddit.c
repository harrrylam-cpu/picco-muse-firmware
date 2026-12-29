/* See picco_reddit.h. Parser is pure; fetch/image are device-only. */
#include "picco_reddit.h"
#include "picco_store_text.h" /* picco_store_swap_in */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "picco_comics.h"   /* img ext sniff, shared with Comics */

#ifdef ESP_PLATFORM
#include "esp_attr.h"   /* EXT_RAM_BSS_ATTR: body scratch in PSRAM */
#else
#define EXT_RAM_BSS_ATTR
#endif


/* Reddit/Lemmy text carries HTML entities (&amp; &gt; &#39;
 * &hellip;): decode to the intended character instead of
 * printing the entity. Unknown / malformed stays literal, so
 * plain "R&D" is untouched. */
static bool entity_decode(const char *p, uint32_t *cp, size_t *len)
{
    static const struct { const char *name; uint32_t cp; } named[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'},
        {"apos", '\''}, {"nbsp", 0xA0}, {"hellip", 0x2026},
        {"mdash", 0x2014}, {"ndash", 0x2013}, {"lsquo", 0x2018},
        {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
        {"copy", 0xA9}, {"reg", 0xAE}, {"trade", 0x2122},
        {"deg", 0xB0}, {"middot", 0xB7}, {"laquo", 0xAB},
        {"raquo", 0xBB},
    };
    if (p[0] != '&') return false;
    /* Bounded scan: strchr over a huge post body for every '&'
     * with no ';' nearby made clean_copy quadratic. */
    const char *semi = NULL;
    for (int i = 1; i <= 12 && p[i]; i++)
        if (p[i] == ';') { semi = p + i; break; }
    if (!semi || semi == p + 1) return false;
    size_t n = (size_t)(semi - p - 1);
    if (p[1] == '#') {
        bool hex = p[2] == 'x' || p[2] == 'X';
        const char *d = p + (hex ? 3 : 2);
        if (d >= semi) return false;
        uint32_t v = 0;
        for (; d < semi; d++) {
            int digit;
            if (*d >= '0' && *d <= '9') digit = *d - '0';
            else if (hex && *d >= 'a' && *d <= 'f') digit = *d - 'a' + 10;
            else if (hex && *d >= 'A' && *d <= 'F') digit = *d - 'A' + 10;
            else return false;
            v = v * (hex ? 16u : 10u) + (uint32_t)digit;
            if (v > 0x10FFFF) return false;
        }
        if (!v || (v >= 0xD800 && v <= 0xDFFF)) return false;
        *cp = v;
    } else {
        bool found = false;
        for (size_t i = 0; i < sizeof(named) / sizeof(named[0]); i++)
            if (strlen(named[i].name) == n &&
                strncmp(p + 1, named[i].name, n) == 0) {
                *cp = named[i].cp;
                found = true;
                break;
            }
        if (!found) return false;
    }
    *len = n + 2;
    return true;
}
static size_t utf8_encode(char *dst, uint32_t cp)
{
    if (cp < 0x80) { dst[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        dst[0] = (char)(0xC0 | (cp >> 6));
        dst[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        dst[0] = (char)(0xE0 | (cp >> 12));
        dst[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        dst[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    dst[0] = (char)(0xF0 | (cp >> 18));
    dst[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    dst[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    dst[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* Length of the valid UTF-8 sequence at p, 0 when invalid
 * (stray continuation, overlong, surrogate, past U+10FFFF).
 * Remote JSON can carry raw invalid bytes; passing them through
 * rendered tofu and could split in the ellipsizer. */
static size_t utf8_seq_len(const unsigned char *p)
{
    if (p[0] < 0x80) return 1;
    if (p[0] >= 0xC2 && p[0] <= 0xDF)
        return (p[1] & 0xC0) == 0x80 ? 2 : 0;
    if (p[0] >= 0xE0 && p[0] <= 0xEF) {
        if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80) return 0;
        if (p[0] == 0xE0 && p[1] < 0xA0) return 0;   /* overlong */
        if (p[0] == 0xED && p[1] >= 0xA0) return 0;  /* surrogate */
        return 3;
    }
    if (p[0] >= 0xF0 && p[0] <= 0xF4) {
        if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 ||
            (p[3] & 0xC0) != 0x80) return 0;
        if (p[0] == 0xF0 && p[1] < 0x90) return 0;   /* overlong */
        if (p[0] == 0xF4 && p[1] >= 0x90) return 0;  /* > U+10FFFF */
        return 4;
    }
    return 0;
}
/* Drop a partial UTF-8 tail, then mark truncation with an
 * ellipsis so a capped title/body/comment never reads as whole. */
static size_t finish_copy(char *dst, size_t cap, size_t w,
                          bool truncated)
{
    size_t i = w;
    while (i > 0 && ((unsigned char)dst[i - 1] & 0xC0) == 0x80) i--;
    if (i > 0) {
        unsigned char lead = (unsigned char)dst[i - 1];
        size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3
                      : lead >= 0xC0 ? 2 : 1;
        if (lead >= 0xF8 || w - (i - 1) < want) w = i - 1;
    }
    if (truncated && cap >= 5) {
        while (w > 0 && w + 3 >= cap) w--;
        /* Re-trim in case the back-off split a sequence. */
        i = w;
        while (i > 0 && ((unsigned char)dst[i - 1] & 0xC0) == 0x80) i--;
        if (i > 0 && (unsigned char)dst[i - 1] >= 0xC0) {
            unsigned char lead = (unsigned char)dst[i - 1];
            size_t want = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
            if (w - (i - 1) < want) w = i - 1;
        }
        while (w > 0 && dst[w - 1] == ' ') w--;
        memcpy(dst + w, "\xe2\x80\xa6", 3);
        w += 3;
    }
    dst[w] = '\0';
    return w;
}

/* Blanks/invisibles Reddit's editor and copy-paste insert
 * (&#x200B; blank paragraphs, Unicode spaces, bidi marks):
 * no glyph on the panel, so they rendered as tofu. Unicode
 * blanks, NEL and LS/PS read as a space; ZWSP, BOM, word
 * joiner, soft hyphen, bidi marks/embeddings/overrides/
 * isolates, U+180E and C1 controls drop. Same classification
 * as comics/lock cards; ZWNJ/ZWJ stay (they join real script). */
static bool blank_cp(uint32_t cp)
{
    return cp == 0xA0 || cp == 0x85 || cp == 0x1680 ||
           (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 ||
           cp == 0x2029 || cp == 0x202F || cp == 0x205F ||
           cp == 0x3000;
}
static bool invisible_cp(uint32_t cp)
{
    return cp == 0x200B || cp == 0xFEFF ||
           (cp >= 0x2060 && cp <= 0x2064) ||
           cp == 0x00AD || cp == 0x180E || cp == 0x200E ||
           cp == 0x200F || cp == 0x061C ||
           (cp >= 0x202A && cp <= 0x202E) ||
           (cp >= 0x2066 && cp <= 0x206F) ||
           (cp >= 0xFE00 && cp <= 0xFE0F) ||
           (cp >= 0xFFF9 && cp <= 0xFFFB) ||
           (cp >= 0x80 && cp <= 0x9F && cp != 0x85);
}
static uint32_t utf8_decode(const unsigned char *p, size_t len)
{
    uint32_t cp = p[0] & (len == 2 ? 0x1F : len == 3 ? 0x0F : 0x07);
    for (size_t i = 1; i < len; i++) cp = (cp << 6) | (p[i] & 0x3F);
    return cp;
}

static void clean_copy(char *dst, size_t cap, const char *src)
{
    if (!cap) return;
    size_t w = 0;
    bool space = false, truncated = false;
    const char *p = src;
    for (; *p && w + 1 < cap; p++) {
        uint32_t cp;
        size_t elen;
        if (*p == '&' && entity_decode(p, &cp, &elen)) {
            p += elen - 1;
            if (cp == ' ' || cp < 0x20 || cp == 0x7F ||
                blank_cp(cp) || invisible_cp(cp)) {
                space = w > 0;
                continue;
            }
            if (space) {
                dst[w++] = ' ';
                space = false;
                if (w + 1 >= cap) { truncated = true; break; }
            }
            char enc[4];
            size_t en = utf8_encode(enc, cp);
            if (w + en >= cap) { truncated = true; break; }
            memcpy(dst + w, enc, en);
            w += en;
            continue;
        }
        unsigned char c = (unsigned char)*p;
        if (c == '\n' || c == '\r' || c == '\t' || c == ' ' ||
            c == '\v' || c == '\f') {
            space = w > 0;
            continue;
        }
        if (c < 0x20 || c == 0x7F) continue;  /* tofu controls */
        if (c >= 0x80) {
            size_t len = utf8_seq_len((const unsigned char *)p);
            if (len) {
                uint32_t cp = utf8_decode((const unsigned char *)p, len);
                if (blank_cp(cp) || invisible_cp(cp)) {
                    space = w > 0;
                    p += len - 1;
                    continue;
                }
            }
        }
        if (space) {
            dst[w++] = ' ';
            space = false;
            if (w + 1 >= cap) { truncated = true; break; }
        }
        if (c >= 0x80) {
            size_t len = utf8_seq_len((const unsigned char *)p);
            if (!len) { dst[w++] = '?'; continue; }
            if (w + len >= cap) { truncated = true; break; }
            memcpy(dst + w, p, len);
            w += len;
            p += len - 1;
            continue;
        }
        dst[w++] = (char)c;
    }
    if (!truncated && *p) {
        /* Cap reached with source left: only real content counts,
         * trailing spaces/controls do not earn an ellipsis. */
        for (const char *q = p; *q && q - p < 4096; q++)
            if (*q != ' ' && *q != '\n' && *q != '\r' &&
                *q != '\t' && (unsigned char)*q >= 0x20 &&
                (unsigned char)*q != 0x7F) { truncated = true; break; }
    }
    finish_copy(dst, cap, w, truncated);
}

static const char *str_field(const cJSON *obj, const char *key)
{
    const cJSON *v = obj ? cJSON_GetObjectItemCaseSensitive(obj, key) : NULL;
    return cJSON_IsString(v) && v->valuestring[0] ? v->valuestring : NULL;
}

/* Remote numbers are unbounded doubles: casting 1e30 (or inf from
 * 1e999) straight to int is UB and garbles the vote meta line.
 * Clamp to a sane vote range; counts never go negative. */
static int clamp_num(double d, bool nonneg)
{
    if (!(d == d)) return 0;            /* NaN */
    if (d > 10000000.0) d = 10000000.0;
    if (d < (nonneg ? 0.0 : -10000000.0)) d = nonneg ? 0.0 : -10000000.0;
    return (int)d;
}
/* Subscriber counts run past the vote cap (big subs ~60M). */
static int clamp_subs(double d)
{
    if (!(d == d) || d < 0) return 0;
    return d > 500000000.0 ? 500000000 : (int)d;
}
static int num_field(const cJSON *obj, const char *key, bool nonneg)
{
    const cJSON *v = obj ? cJSON_GetObjectItemCaseSensitive(obj, key)
                         : NULL;
    return cJSON_IsNumber(v) ? clamp_num(v->valuedouble, nonneg) : 0;
}
/* Post ids are identity, not votes: lemmy.world ids passed 56M
 * (2026-12), so the 10M vote clamp collapsed every fallback post
 * to id 10000000 — post_dup kept only the first and the read
 * lane shared one key. Keep the whole id; an out-of-range or
 * fractional value becomes 0 (title identity), never a clamp
 * another post can collide with. */
static int id_field(const cJSON *obj, const char *key)
{
    const cJSON *v = obj ? cJSON_GetObjectItemCaseSensitive(obj, key)
                         : NULL;
    if (!cJSON_IsNumber(v)) return 0;
    double d = v->valuedouble;
    if (!(d >= 1.0 && d <= 2000000000.0)) return 0;
    return (double)(int)d == d ? (int)d : 0;
}
/* Ids / sub names go into query strings and cache filenames, and a
 * truncated one silently targets the wrong post/sub: only accept
 * whole, plain [A-Za-z0-9_] values that fit. */
static bool id_fits(const char *s, size_t cap)
{
    size_t n = strlen(s);
    if (!n || n >= cap) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_'))
            return false;
    }
    return true;
}

/* Overlapping pages (sort shifting under endless scroll) and
 * duplicate rows in one reply must not show twice. Identity is
 * the rid / Lemmy id, falling back to the exact title. */
static bool post_dup(const picco_reddit_post_t *out, int n,
                     const picco_reddit_post_t *o)
{
    for (int i = 0; i < n; i++) {
        if (o->rid[0] && strcmp(out[i].rid, o->rid) == 0) return true;
        if (o->id > 0 && out[i].id == o->id) return true;
        if (!o->rid[0] && o->id <= 0 &&
            strcmp(out[i].title, o->title) == 0) return true;
    }
    return false;
}
static bool comment_dup(const picco_reddit_comment_t *out, int n,
                        const picco_reddit_comment_t *o)
{
    for (int i = 0; i < n; i++)
        if (strcmp(out[i].author, o->author) == 0 &&
            strcmp(out[i].text, o->text) == 0) return true;
    return false;
}

/* Defined with strip_links below (comment text size scratch). */
static void clean_body(char *dst, size_t cap, const char *src);

/* cJSON rejects the WHOLE document over one lone surrogate
 * escape, and Code.gs JSON.stringify emits exactly that for a
 * Reddit title/comment carrying a broken emoji (JS strings hold
 * unpaired surrogates) — one bad post emptied the entire feed
 * or comment batch. On parse failure, sanitize a copy (lone
 * surrogates and malformed escapes become U+FFFD, valid pairs
 * and escapes untouched) and retry once. Output is never
 * longer than the input. */
static int hex4(const char *p)
{
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}
static cJSON *parse_lenient(const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (root) return root;
    size_t len = strlen(json);
    char *copy = malloc(len + 1);
    if (!copy) return NULL;
    size_t o = 0;
    bool in_str = false;
    for (size_t i = 0; i < len; i++) {
        char c = json[i];
        if (!in_str) {
            copy[o++] = c;
            if (c == '"') in_str = true;
            continue;
        }
        if (c == '"') {
            copy[o++] = c;
            in_str = false;
            continue;
        }
        if (c != '\\' || i + 1 >= len) {
            copy[o++] = c;
            continue;
        }
        char e = json[i + 1];
        if (e == 'u') {
            int v = (i + 5 < len) ? hex4(json + i + 2) : -1;
            if (v >= 0xD800 && v <= 0xDBFF && i + 11 < len &&
                json[i + 6] == '\\' && json[i + 7] == 'u') {
                int w = hex4(json + i + 8);
                if (w >= 0xDC00 && w <= 0xDFFF) {
                    memcpy(copy + o, json + i, 12);
                    o += 12;
                    i += 11;
                    continue;
                }
            }
            if (v < 0 || (v >= 0xD800 && v <= 0xDFFF)) {
                /* A lone surrogate consumed 6 bytes, so the
                 * 6-byte replacement fits the len+1 copy; a
                 * malformed/truncated escape may have consumed
                 * as few as 2 ("\u" at a torn cache tail), and
                 * writing 6 there overflowed the heap copy.
                 * Malformed gets a single '?', never longer
                 * than what it replaces. */
                if (v >= 0) {
                    memcpy(copy + o, "\\ufffd", 6);
                    o += 6;
                } else {
                    copy[o++] = '?';
                }
                i += 1; /* skip 'u' */
                if (v >= 0) {
                    i += 4;
                } else { /* and any partial hex digits */
                    int skipped = 0;
                    while (skipped < 4 && i + 1 < len &&
                           strchr("0123456789abcdefABCDEF",
                                  json[i + 1])) {
                        i++;
                        skipped++;
                    }
                }
                continue;
            }
            memcpy(copy + o, json + i, 6);
            o += 6;
            i += 5;
            continue;
        }
        if (strchr("\"\\/bfnrt", e)) {
            copy[o++] = c;
            copy[o++] = e;
            i++;
            continue;
        }
        /* Malformed escape (\x, \', ...): keep the char itself,
         * unless it would end the string. */
        copy[o++] = (e == '"' || e == '\\') ? '?' : e;
        i++;
    }
    copy[o] = '\0';
    root = cJSON_Parse(copy);
    free(copy);
    return root;
}

int picco_reddit_parse(const char *json, bool want_images,
                       picco_reddit_post_t *out, int max_posts)
{
    if (!json || !out || max_posts <= 0) return 0;
    cJSON *root = parse_lenient(json);
    if (!root) return 0;
    const cJSON *posts = cJSON_GetObjectItemCaseSensitive(root, "posts");
    int n = 0;
    if (cJSON_IsArray(posts)) {
        const cJSON *item;
        cJSON_ArrayForEach(item, posts) {
            if (n >= max_posts) break;
            const cJSON *post =
                cJSON_GetObjectItemCaseSensitive(item, "post");
            const char *name = str_field(post, "name");
            if (!name) continue;
            const cJSON *nsfw =
                cJSON_GetObjectItemCaseSensitive(post, "nsfw");
            if (cJSON_IsTrue(nsfw)) continue;
            if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(
                    post, "deleted")) ||
                cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(
                    post, "removed")))
                continue;
            picco_reddit_post_t *o = &out[n];
            memset(o, 0, sizeof(*o));
            clean_copy(o->title, sizeof(o->title), name);
            if (!o->title[0]) continue;
            const char *body = str_field(post, "body");
            if (body) clean_body(o->body, sizeof(o->body), body);
            const char *img = str_field(post, "url");
            char ext[8];
            if (!img || !picco_comics_img_ext(img, ext, sizeof(ext))) {
                img = str_field(post, "thumbnail_url");
                if (!img || !picco_comics_img_ext(img, ext, sizeof(ext)))
                    img = NULL;
            }
            if (img) {
                size_t l = strlen(img);
                if (l < sizeof(o->imgs[0])) {
                    memcpy(o->imgs[0], img, l + 1);
                    o->img_count = 1;
                }
            }
            if (want_images && !o->img_count) continue;
            const cJSON *counts =
                cJSON_GetObjectItemCaseSensitive(item, "counts");
            o->id = id_field(post, "id");
            o->score = num_field(counts, "score", false);
            o->upvotes = num_field(counts, "upvotes", true);
            o->downvotes = num_field(counts, "downvotes", true);
            o->comments = num_field(counts, "comments", true);
            if (post_dup(out, n, o)) continue;
            n++;
        }
    }
    cJSON_Delete(root);
    return n;
}

/* Exact comment text: wording untouched, only CRs dropped and
 * 3+ blank lines collapsed so it fits the page. */
static void exact_copy(char *dst, size_t cap, const char *src)
{
    if (!cap) return;
    size_t w = 0;
    int newlines = 0;
    bool truncated = false;
    const char *p = src;
    for (; *p && w + 1 < cap; p++) {
        uint32_t cp;
        size_t elen;
        if (*p == '&' && entity_decode(p, &cp, &elen)) {
            p += elen - 1;
            /* Invisible blank: drop without resetting the
             * blank-line count, so a &#x200B; paragraph still
             * collapses to one blank line. */
            if (invisible_cp(cp)) continue;
            if (blank_cp(cp)) {
                /* A blank reads as a space mid-line; at a line
                 * start it is a blank paragraph, so drop it
                 * without resetting the blank-line count. */
                if (w && dst[w - 1] != '\n' && dst[w - 1] != ' ')
                    dst[w++] = ' ';
                continue;
            }
            if (cp == '\r') continue;
            if (cp == '\v' || cp == '\f') {
                if (w && dst[w - 1] != '\n' && dst[w - 1] != ' ')
                    dst[w++] = ' ';
                continue;
            }
            if (cp < 0x20 && cp != '\n' && cp != '\t') continue;
            if (cp == 0x7F) continue;
            if (cp == '\n') {
                if (++newlines > 2) continue;
                dst[w++] = '\n';
                continue;
            }
            newlines = 0;
            char enc[4];
            size_t en = utf8_encode(enc, cp);
            if (w + en >= cap) { truncated = true; break; }
            memcpy(dst + w, enc, en);
            w += en;
            continue;
        }
        if (*p == '\r') continue;
        if (*p == '\v' || *p == '\f') {
            if (w && dst[w - 1] != '\n' && dst[w - 1] != ' ')
                dst[w++] = ' ';
            continue;
        }
        if ((unsigned char)*p < 0x20 && *p != '\n' && *p != '\t')
            continue;
        if ((unsigned char)*p == 0x7F) continue;
        if (*p == '\n') {
            if (++newlines > 2) continue;
            dst[w++] = '\n';
            continue;
        }
        if ((unsigned char)*p >= 0x80) {
            size_t len = utf8_seq_len((const unsigned char *)p);
            if (len) {
                uint32_t cp = utf8_decode((const unsigned char *)p, len);
                if (invisible_cp(cp)) { p += len - 1; continue; }
                if (blank_cp(cp)) {
                    if (w && dst[w - 1] != '\n' && dst[w - 1] != ' ')
                        dst[w++] = ' ';
                    p += len - 1;
                    continue;
                }
            }
        }
        newlines = 0;
        if ((unsigned char)*p >= 0x80) {
            size_t len = utf8_seq_len((const unsigned char *)p);
            if (!len) { dst[w++] = '?'; continue; }
            if (w + len >= cap) { truncated = true; break; }
            memcpy(dst + w, p, len);
            w += len;
            p += len - 1;
            continue;
        }
        dst[w++] = *p;
    }
    if (!truncated && *p) {
        for (const char *q = p; *q && q - p < 4096; q++)
            if (*q != ' ' && *q != '\n' && *q != '\r' &&
                *q != '\t' && (unsigned char)*q >= 0x20 &&
                (unsigned char)*q != 0x7F) { truncated = true; break; }
    }
    while (w && (dst[w - 1] == '\n' || dst[w - 1] == ' ')) w--;
    finish_copy(dst, cap, w, truncated);
}

/* Inline HTML tag at p ("<sub>", "</sup>", "<br/>",
 * "<a href=\"...\">"), or its entity-encoded form
 * ("&lt;sub&gt;" -- post bodies are stripped before
 * clean_copy decodes entities, comments after, so both
 * forms reach here). Reddit allows <sub>/<sup> and pasted
 * comments carry <br>/<del>/<kbd>/<a>; the tags are syntax
 * and the inner words stay, like emphasis markers. Only
 * known tag names drop, so a heart <3, "a < b" and an
 * unknown <widget> stay as typed. Returns the tag length
 * to skip (0 = not a tag); *is_br marks <br> and the block
 * tags, which the caller turns into a space so words
 * never glue. */
static size_t html_tag_len(const char *p, bool *is_br)
{
    static const char *const tags[] = {
        "sub", "sup", "del", "s", "strike", "i", "em", "b",
        "strong", "u", "ins", "kbd", "code", "a", "span",
        "small", "big", "mark", "abbr", "cite", "q", "time",
        "samp", "var", "dfn", "ruby", "rt", "rp", "wbr",
        "font",
    };
    /* Block/structural tags pasted from the web (details/
     * summary spoilers, headings, lists, tables, figures):
     * syntax like the inline ones, but they separate words,
     * so they act like <br> -- dropping <li>one</li><li>two
     * plain would glue it to "onetwo", and an <img> left its
     * src="" husk behind. *is_br marks "space separator". */
    static const char *const block_tags[] = {
        "br", "p", "div", "details", "summary", "section",
        "article", "header", "footer", "nav", "main", "aside",
        "figure", "figcaption", "blockquote", "pre", "hr",
        "ul", "ol", "li", "dl", "dt", "dd", "table", "thead",
        "tbody", "tfoot", "tr", "td", "th", "caption", "h1",
        "h2", "h3", "h4", "h5", "h6", "address", "center",
        "fieldset", "legend", "img", "video", "audio",
        "source", "track", "iframe", "embed", "input",
        "button",
    };
    bool encoded = strncmp(p, "&lt;", 4) == 0;
    if (!encoded && p[0] != '<') return 0;
    const char *q = p + (encoded ? 4 : 1);
    if (*q == '/') q++;
    const char *name = q;
    while ((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') ||
           (*q >= '0' && *q <= '9'))
        q++;
    size_t n = (size_t)(q - name);
    if (!n || n > 10) return 0;   /* blockquote/figcaption */
    bool known = false;
    *is_br = false;
    for (int list = 0; list < 2 && !known; list++) {
        const char *const *tab = list ? block_tags : tags;
        size_t count = list
            ? sizeof(block_tags) / sizeof(block_tags[0])
            : sizeof(tags) / sizeof(tags[0]);
        for (size_t i = 0; i < count; i++) {
            if (strlen(tab[i]) != n) continue;
            size_t j = 0;
            while (j < n) {
                char c = name[j];
                if (c >= 'A' && c <= 'Z')
                    c = (char)(c - 'A' + 'a');
                if (c != tab[i][j]) break;
                j++;
            }
            if (j == n) {
                known = true;
                *is_br = list == 1;
                break;
            }
        }
    }
    if (!known) return 0;
    /* After the name: the closer, a self-close slash, or
     * attributes up to the closer on the same line. A '<'
     * inside means this was never one tag. */
    if (encoded) {
        if (strncmp(q, "&gt;", 4) == 0) return (size_t)(q + 4 - p);
        if (*q != ' ' && *q != '\t' && *q != '/') return 0;
        for (const char *r = q; *r && *r != '\n' && r - p < 512;
             r++) {
            if (strncmp(r, "&gt;", 4) == 0)
                return (size_t)(r + 4 - p);
            if (*r == '<' || strncmp(r, "&lt;", 4) == 0) return 0;
        }
        return 0;
    }
    if (*q == '>') return (size_t)(q + 1 - p);
    if (*q != ' ' && *q != '\t' && *q != '/') return 0;
    for (const char *r = q; *r && *r != '\n' && r - p < 512; r++) {
        if (*r == '>') return (size_t)(r + 1 - p);
        if (*r == '<') return 0;
    }
    return 0;
}

/* Hidden HTML block at p (<!-- note -->, <script>..</script>,
 * <style>..</style>, raw or entity-encoded like html_tag_len):
 * the whole block drops, content included -- dropping only the
 * tags would print the secret note / JS / CSS as comment words.
 * An unclosed block eats the rest (it is all hidden); a stray
 * closer drops alone. <scripture> is not a script tag: the
 * name must end at a delimiter. Returns bytes to skip, 0 when
 * p does not open a hidden block. */
static bool ci_starts(const char *p, const char *word)
{
    for (; *word; p++, word++) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != *word) return false;
    }
    return true;
}
static size_t html_hidden_len(const char *p)
{
    bool encoded = strncmp(p, "&lt;", 4) == 0;
    if (!encoded && p[0] != '<') return 0;
    const char *q = p + (encoded ? 4 : 1);
    const char *close = encoded ? "--&gt;" : "-->";
    if (strncmp(q, "!--", 3) == 0) {
        const char *e = strstr(q + 3, close);
        return e ? (size_t)(e + strlen(close) - p) : strlen(p);
    }
    bool stray = *q == '/';
    if (stray) q++;
    const char *name = ci_starts(q, "script") ? "script"
                       : ci_starts(q, "style") ? "style" : NULL;
    if (!name) return 0;
    const char *r = q + strlen(name);
    if (*r != ' ' && *r != '\t' && *r != '/' && *r != '\n' &&
        !(encoded ? strncmp(r, "&gt;", 4) == 0 : *r == '>'))
        return 0;
    /* End of the opening tag (attributes bounded like
     * html_tag_len); a '<' inside means it was never a tag. */
    const char *tag_end = NULL;
    bool self_close = false;
    for (const char *s = r; *s && s - p < 512; s++) {
        if (encoded ? strncmp(s, "&gt;", 4) == 0 : *s == '>') {
            tag_end = s + (encoded ? 4 : 1);
            self_close = s > r && s[-1] == '/';
            break;
        }
        if (*s == '<' || strncmp(s, "&lt;", 4) == 0) return 0;
    }
    if (!tag_end) return 0;
    if (stray || self_close) return (size_t)(tag_end - p);
    /* Content up to the matching closer, then the closer tag. */
    for (const char *s = tag_end; *s; s++) {
        const char *c = s + (encoded ? 4 : 1);
        if (!(encoded ? strncmp(s, "&lt;", 4) == 0 : *s == '<') ||
            *c != '/' || !ci_starts(c + 1, name))
            continue;
        const char *e = c + 1 + strlen(name);
        if (*e != ' ' && *e != '\t' && *e != '/' && *e != '\n' &&
            !(encoded ? strncmp(e, "&gt;", 4) == 0 : *e == '>'))
            continue;
        for (; *e && e - s < 512; e++)
            if (encoded ? strncmp(e, "&gt;", 4) == 0 : *e == '>')
                return (size_t)(e + (encoded ? 4 : 1) - p);
        return strlen(p);   /* closer never ends: rest hidden */
    }
    return strlen(p);       /* unclosed: rest is script/style */
}

/* Copy link text, dropping nested image markup whole (a linked
 * image [![alt](img)](url) must not leave ![alt](img) behind)
 * and keeping nested link text. Plain bracketed words copy as-is. */
static void copy_link_text(char *out, size_t *o, size_t cap,
                           const char *t, const char *close, int depth)
{
    while (t < close && *o + 1 < cap) {
        /* Inline HTML inside link text ([<b>bold</b>](url))
         * drops like the emphasis markers below. */
        {
            bool is_br = false;
            size_t tl = (*t == '<' || *t == '&')
                            ? html_tag_len(t, &is_br) : 0;
            if (tl && t + tl <= close) {
                if (is_br) {
                    if (*o && out[*o - 1] != ' ' &&
                        out[*o - 1] != '\n')
                        out[(*o)++] = ' ';
                    while (t + tl < close &&
                           (t[tl] == ' ' || t[tl] == '\t'))
                        tl++;
                }
                t += tl;
                continue;
            }
        }
        /* Emphasis markers inside link text ([**bold**](url))
         * are syntax like the brackets: drop ** __ ~~ pairs,
         * keep the words. Single * / _ stay (too ambiguous). */
        if (t + 1 < close &&
            ((t[0] == '*' && t[1] == '*') ||
             (t[0] == '_' && t[1] == '_') ||
             (t[0] == '~' && t[1] == '~'))) {
            t += 2;
            continue;
        }
        /* Escaped punctuation (\], \[) is a word character here,
         * not link syntax: emit it without the backslash. */
        if (t[0] == '\\' && t + 1 < close &&
            strchr("!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~", t[1])) {
            out[(*o)++] = t[1];
            t += 2;
            continue;
        }
        if (depth < 4 &&
            ((t[0] == '!' && t + 1 < close && t[1] == '[') ||
             t[0] == '[')) {
            bool img = t[0] == '!';
            const char *open = img ? t + 1 : t;
            const char *c = NULL;
            int d = 0;
            for (const char *q = open; q < close; q++) {
                if (*q == '\\' && q + 1 < close) { q++; continue; }
                if (*q == '[') d++;
                else if (*q == ']' && --d == 0) { c = q; break; }
            }
            if (c && c + 1 < close && c[1] == '(') {
                const char *e = c + 1;
                int pd = 0;
                bool ok = false;
                while (e < close) {
                    if (*e == '(') pd++;
                    else if (*e == ')' && --pd == 0) { ok = true; break; }
                    e++;
                }
                if (ok) {
                    if (!img)
                        copy_link_text(out, o, cap, open + 1, c,
                                       depth + 1);
                    t = e + 1;
                    continue;
                }
            }
        }
        out[(*o)++] = *t++;
    }
}

/* URL start of a "[label]: url" reference definition (close at
 * the ']'), or NULL when no URL follows. The destination may
 * sit on the next line ("[label]:\nhttps://..."), a form
 * markdown allows and commenters use for long URLs. Only one
 * newline, and only before any other word, so "[1]: note" with
 * a bare URL on the next line is not a definition. */
static const char *ref_url_start(const char *close)
{
    const char *u = close + 2;
    while (*u == ' ' || *u == '\t') u++;
    if (*u == '\n') {
        u++;
        while (*u == ' ' || *u == '\t') u++;
    }
    if (*u == '<') u++;
    if (strncmp(u, "http://", 7) == 0 ||
        strncmp(u, "https://", 8) == 0 ||
        strncmp(u, "www.", 4) == 0)
        return u;
    return NULL;
}

/* True when text holds a "[label]: <url>" reference definition
 * for label (ASCII case-insensitive, edge spaces ignored). Lets
 * a shortcut image ![alt] vanish only when it really resolves;
 * a stray ![gif] with no definition stays as typed. */
static bool ref_definition_exists(const char *text, const char *label,
                                  size_t len)
{
    while (len && (*label == ' ' || *label == '\t')) { label++; len--; }
    while (len && (label[len - 1] == ' ' || label[len - 1] == '\t'))
        len--;
    if (!len) return false;
    for (const char *p = text; *p; p++) {
        if (*p != '[') continue;
        const char *close = strchr(p + 1, ']');
        if (!close || close[1] != ':') continue;
        const char *l = p + 1;
        size_t n = (size_t)(close - l);
        while (n && (*l == ' ' || *l == '\t')) { l++; n--; }
        while (n && (l[n - 1] == ' ' || l[n - 1] == '\t')) n--;
        if (n != len) continue;
        size_t i = 0;
        while (i < len) {
            char a = label[i], b = l[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
            i++;
        }
        if (i != len) continue;
        if (ref_url_start(close)) return true;
    }
    return false;
}

/* Markdown table separator row ("|---|---:|", "---|---"): cells
 * of optional colon + hyphens + optional colon split by pipes.
 * At least one pipe and three hyphens total, so a plain "---"
 * rule and a typed "- | -" are not separators. On a match
 * *end_out points at the line's newline (or NUL). */
static bool table_sep_line(const char *p, const char **end_out)
{
    const char *q = p;
    int pipes = 0, hyphens = 0;
    while (*q == ' ' && q - p < 3) q++;
    if (*q == '|') { pipes++; q++; }
    for (;;) {
        while (*q == ' ' || *q == '\t') q++;
        if (*q == ':') q++;
        int cell = 0;
        while (*q == '-') { cell++; q++; }
        if (!cell) return false;
        hyphens += cell;
        if (*q == ':') q++;
        while (*q == ' ' || *q == '\t') q++;
        if (*q != '|') break;
        pipes++;
        q++;
        const char *r = q;
        while (*r == ' ' || *r == '\t') r++;
        if (*r == '\n' || !*r) { q = r; break; }
    }
    if (!pipes || hyphens < 3) return false;
    if (*q != '\n' && *q) return false;
    if (end_out) *end_out = q;
    return true;
}

/* Unescaped '|' on this line (a \| in a cell is a typed pipe,
 * handled by the backslash-escape branch, not a cell split). */
static bool line_has_pipe(const char *p)
{
    for (; *p && *p != '\n'; p++) {
        if (*p == '\\' && p[1] && p[1] != '\n') { p++; continue; }
        if (*p == '|') return true;
    }
    return false;
}

/* Strip URLs / markdown links / images from comment text (Harry:
 * skip images and links). [text](url) keeps text; bare URLs and
 * ![alt](url) vanish. Returns false if nothing readable remains
 * (link/image-only comment -> skipped). */
static bool strip_links(char *text)
{
    /* Same cap as comment text: a 640 scratch silently re-cut
     * every longer comment (Harry). Static: worker-task only. */
    static char out[sizeof(((picco_reddit_comment_t *)0)->text)];
    size_t o = 0;
    const char *p = text;
    int spoiler = 0;
    int spoiler_box = 0; /* ::: spoiler container depth (Lemmy) */
    int emph[5] = {0};   /* ** __ ~~ * _ open counts */
    int sup = 0;         /* ^(...) paren depth */
    bool in_table = false, table_row = false;
    const char *heading_end = NULL;  /* ATX line end, for ## close */
    while (*p && o + 1 < sizeof(out)) {
        /* Block markers at line start (## heading, --- rule,
         * ``` / ~~~ code fence): syntax, not words, like the
         * emphasis markers below. #hashtag (no space), C# and a
         * mid-sentence --- stay as typed. Fence/rule lines drop
         * whole including their newline; the code between
         * fences stays. */
        if (p == text || p[-1] == '\n') {
            /* Blockquote prefix ("> quoted", ">> deep", "> > deep"):
             * syntax, not words, like the heading/rule markers
             * below -- quoting the parent comment is the commonest
             * markdown in a thread and every line showed its '>'.
             * Strip it first so a quoted heading/fence/table is
             * then handled by the checks below. ">!spoiler!<" is
             * not a quote (the spoiler branch owns it), and a '>'
             * mid-line ("a > b") never reaches here. */
            {
                const char *q = p;
                bool quoted = false;
                while (*q == ' ' && q - p < 3) q++;
                /* Post bodies strip before entity decode, so
                 * Reddit's "&gt; quoted" form counts too. */
                for (;;) {
                    size_t gl = *q == '>' ? 1
                                : strncmp(q, "&gt;", 4) == 0 ? 4 : 0;
                    if (!gl || q[gl] == '!') break;
                    quoted = true;
                    q += gl;
                    if (*q == ' ' || *q == '\t') q++;
                }
                if (quoted) p = q;
            }
            /* Lemmy spoiler container ("::: spoiler Title" ...
             * ":::"): the fence lines are syntax like the >!
             * markers below -- no tap-to-reveal on ePaper, so
             * keep the title and the hidden words, drop the
             * fences. A bare ":::" line only closes an open
             * container, and a mid-line ":::" never reaches
             * here, so ordinary colons stay as typed. */
            {
                const char *q = p;
                while (*q == ' ' && q - p < 3) q++;
                if (q[0] == ':' && q[1] == ':' && q[2] == ':') {
                    const char *r = q;
                    while (*r == ':') r++;
                    const char *s = r;
                    while (*s == ' ' || *s == '\t') s++;
                    if (strncmp(s, "spoiler", 7) == 0 &&
                        (s[7] == ' ' || s[7] == '\t' ||
                         s[7] == ':' || s[7] == '\n' || !s[7])) {
                        spoiler_box++;
                        s += 7;
                        if (*s == ':') s++;
                        while (*s == ' ' || *s == '\t') s++;
                        if (*s == '\n' || !*s) {
                            p = *s ? s + 1 : s;
                        } else {
                            table_row = false;
                            p = s;   /* title words stay */
                        }
                        continue;
                    }
                    if (spoiler_box > 0 &&
                        (*s == '\n' || !*s)) {
                        spoiler_box--;
                        p = *s ? s + 1 : s;
                        continue;
                    }
                }
            }
            /* Table separator row drops whole like a rule; the
             * header line before it and data rows after it are
             * table rows, whose cell pipes become " · " below.
             * A pipe line is only a row in that context, so an
             * ordinary "a | b" choice stays as typed. */
            const char *sep_end = NULL;
            if (table_sep_line(p, &sep_end)) {
                in_table = true;
                table_row = false;
                p = *sep_end ? sep_end + 1 : sep_end;
                continue;
            }
            if (line_has_pipe(p)) {
                const char *nl = strchr(p, '\n');
                table_row = in_table ||
                    (nl && table_sep_line(nl + 1, NULL));
                if (table_row) in_table = true;
            } else {
                table_row = false;
                in_table = false;
            }
            const char *q = p;
            while (*q == ' ' && q - p < 3) q++;
            if (strncmp(q, "```", 3) == 0 ||
                strncmp(q, "~~~", 3) == 0) {
                const char *e = strchr(q, '\n');
                p = e ? e + 1 : q + strlen(q);
                continue;
            }
            if (*q == '#') {
                int n = 0;
                while (q[n] == '#') n++;
                if (n <= 6 && (q[n] == ' ' || q[n] == '\t')) {
                    q += n;
                    while (*q == ' ' || *q == '\t') q++;
                    heading_end = strchr(q, '\n');
                    if (!heading_end) heading_end = q + strlen(q);
                    p = q;
                    continue;
                }
            }
            /* Setext heading underline (Title / ===): syntax
             * like the --- form the rule branch below drops.
             * Only under a non-blank line and only a pure run
             * of '=', so an equation ("== 4") and a standalone
             * === divider stay as typed. */
            if (*q == '=' && p > text) {
                const char *r = q;
                while (*r == '=') r++;
                const char *e = r;
                while (*e == ' ' || *e == '\t') e++;
                bool prev_text = false;
                for (const char *b = p - 1; b > text && b[-1] != '\n';
                     b--)
                    if (b[-1] != ' ' && b[-1] != '\t') prev_text = true;
                if (r - q >= 2 && prev_text &&
                    (*e == '\n' || !*e)) {
                    p = *e ? e + 1 : e;
                    continue;
                }
            }
            if (*q == '-' || *q == '*' || *q == '_') {
                char c = *q;
                int n = 0;
                const char *r = q;
                while (*r == c || *r == ' ' || *r == '\t') {
                    if (*r == c) n++;
                    r++;
                }
                if (n >= 3 && (*r == '\n' || !*r)) {
                    p = *r ? r + 1 : r;
                    continue;
                }
            }
        }
        /* ATX closing sequence ("## Title ##"): a space, a run
         * of '#' and nothing else to end of the heading line is
         * syntax. Only on a line that opened as a heading, so
         * mid-text "C# notes ##" stays as typed. */
        if (heading_end && p >= heading_end) heading_end = NULL;
        if (heading_end && (*p == ' ' || *p == '\t')) {
            const char *q = p;
            while (*q == ' ' || *q == '\t') q++;
            const char *h = q;
            while (*h == '#') h++;
            const char *e = h;
            while (*e == ' ' || *e == '\t') e++;
            if (h > q && e == heading_end) {
                p = heading_end;
                heading_end = NULL;
                continue;
            }
        }
        /* Inline code span `code` / ``code``: drop the ticks,
         * keep the words verbatim (no link/emphasis stripping
         * inside code). An unmatched tick stays as typed. */
        if (*p == '`') {
            int n = 0;
            while (p[n] == '`') n++;
            if (n <= 2) {
                const char *q = p + n;
                bool found = false;
                while (*q) {
                    if (*q == '`') {
                        int m = 0;
                        while (q[m] == '`') m++;
                        if (m == n) { found = true; break; }
                        q += m;
                    } else q++;
                }
                if (found && q > p + n) {
                    for (const char *s = p + n; s < q &&
                         o + 1 < sizeof(out); s++)
                        out[o++] = *s;
                    p = q + n;
                    continue;
                }
            }
        }
        /* Spoiler >!...!<: no tap-to-reveal on ePaper, so keep
         * the words and drop the markers. Depth-tracked so an
         * unmatched !< in ordinary text stays as typed. */
        if ((p[0] == '>' && p[1] == '!') ||
            strncmp(p, "&gt;!", 5) == 0) {
            spoiler++;
            p += p[0] == '>' ? 2 : 5;
            continue;
        }
        if (spoiler > 0 &&
            ((p[0] == '!' && p[1] == '<') ||
             strncmp(p, "!&lt;", 5) == 0)) {
            spoiler--;
            p += p[1] == '<' ? 2 : 5;
            continue;
        }
        /* Backslash escape of punctuation (\[sic\], 50\%): the
         * backslash is syntax, and \[ must not open a link. A
         * backslash before a letter (paths, \n in code) stays. */
        if (p[0] == '\\' && p[1] &&
            strchr("!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~", p[1])) {
            out[o++] = p[1];
            p += 2;
            continue;
        }
        /* Table cell split: edge pipes drop, inner pipes read
         * as " · " between cells. */
        if (table_row && *p == '|') {
            const char *q = p + 1;
            while (*q == ' ' || *q == '\t') q++;
            while (o && out[o - 1] == ' ') o--;
            if (o && out[o - 1] != '\n' && *q && *q != '\n') {
                if (o + 4 < sizeof(out)) {
                    memcpy(out + o, " \xC2\xB7 ", 4);
                    o += 4;
                }
            }
            p = q;
            continue;
        }
        /* Emphasis / strikethrough markers (** __ ~~ * _): no
         * styled text on ePaper, so keep the words and drop the
         * markers, like spoilers. An opener needs a non-word
         * char before and a non-space after; a closer needs a
         * non-space before (single * / _ also a non-word after).
         * That leaves snake_case, "2 * 3", bullet "* item" and
         * intraword a**b as typed. */
        {
            int kind = -1, mlen = 0;
            if (p[0] == '*' && p[1] == '*') { kind = 0; mlen = 2; }
            else if (p[0] == '_' && p[1] == '_') { kind = 1; mlen = 2; }
            else if (p[0] == '~' && p[1] == '~') { kind = 2; mlen = 2; }
            else if (p[0] == '*') { kind = 3; mlen = 1; }
            else if (p[0] == '_') { kind = 4; mlen = 1; }
            /* ^_^ is an emoticon, not _emphasis_ between carets. */
            if (kind == 4 && p > text && p[-1] == '^' &&
                p[1] == '^')
                kind = -1;
            if (kind >= 0) {
                char prev = p > text ? p[-1] : '\0';
                char next = p[mlen];
                bool prev_word = (prev >= 'a' && prev <= 'z') ||
                                 (prev >= 'A' && prev <= 'Z') ||
                                 (prev >= '0' && prev <= '9');
                bool next_word = (next >= 'a' && next <= 'z') ||
                                 (next >= 'A' && next <= 'Z') ||
                                 (next >= '0' && next <= '9');
                bool can_open = next && next != ' ' &&
                                next != '\n' && next != '\t' &&
                                !prev_word;
                bool can_close = emph[kind] > 0 && prev &&
                                 prev != ' ' && prev != '\n' &&
                                 prev != '\t' &&
                                 (mlen == 2 || !next_word);
                if (can_close) {
                    emph[kind]--;
                    p += mlen;
                    continue;
                }
                if (can_open) {
                    emph[kind]++;
                    p += mlen;
                    continue;
                }
            }
        }
        /* Superscript ^word / ^(words), and the double form
         * ^^word / ^^(words): keep the words, drop the carets
         * (and the parens). ^^ and ^_^ emoticons stay: the
         * char after the carets is not a word char or '('. */
        if (p[0] == '^' && p[1] == '^' &&
            (p[2] == '(' ||
             (p[2] >= 'a' && p[2] <= 'z') ||
             (p[2] >= 'A' && p[2] <= 'Z') ||
             (p[2] >= '0' && p[2] <= '9'))) {
            p++;
            continue;
        }
        if (p[0] == '^' && p[1] == '(') {
            const char *q = p + 2;
            while (*q && *q != ')' && *q != '\n') q++;
            if (*q == ')' && q > p + 2) {
                sup = 1;
                p += 2;
                continue;
            }
        }
        if (sup > 0 && (*p == '(' || *p == ')')) {
            if (*p == '(') sup++;
            else if (--sup == 0) { p++; continue; }
        }
        if (p[0] == '^' &&
            ((p[1] >= 'a' && p[1] <= 'z') ||
             (p[1] >= 'A' && p[1] <= 'Z') ||
             (p[1] >= '0' && p[1] <= '9'))) {
            p++;
            continue;
        }
        if ((p[0] == '!' && p[1] == '[') || p[0] == '[') {
            bool img = p[0] == '!';
            const char *open = img ? p + 1 : p;
            /* Only a link/image when the MATCHING ']' (nested
             * '[' balanced, so [the [1] result](url) and linked
             * images [![alt](img)](url) close at the outer ']')
             * is immediately followed by '(' / '[' / ': '.
             * Searching for any later "](" ate everything between
             * a stray ![gif] / [not a link] and the next real
             * link in the comment. */
            const char *close = NULL;
            int bdepth = 0;
            for (const char *q = open; *q; q++) {
                /* \[ \] are escaped words, not bracket syntax:
                 * [a\]b](url) closes at the unescaped ']'. */
                if (*q == '\\' && q[1]) { q++; continue; }
                if (*q == '[') bdepth++;
                else if (*q == ']' && --bdepth == 0) { close = q; break; }
            }
            if (close && close[1] == '(') {
                /* Balance parens: Wikipedia .../Mercury_(planet)
                 * must not leave a stray ')' behind. */
                const char *end = close + 1;
                int depth = 0;
                while (*end) {
                    if (*end == '(') depth++;
                    else if (*end == ')' && --depth == 0) break;
                    end++;
                }
                if (!*end) end = NULL;
                if (end) {
                    if (!img)
                        copy_link_text(out, &o, sizeof(out),
                                       open + 1, close, 0);
                    p = end + 1;
                    continue;
                }
            }
            /* Reference-style [text][label] / ![alt][label] /
             * collapsed ![alt][]: links keep text, images
             * vanish whole like inline ![alt](url). */
            if (close && close[1] == '[') {
                const char *close2 = strchr(close + 2, ']');
                if (close2) {
                    if (!img)
                        copy_link_text(out, &o, sizeof(out),
                                       open + 1, close, 0);
                    p = close2 + 1;
                    continue;
                }
            }
            /* Shortcut image ![alt] with a matching definition
             * later (or earlier) in the text vanishes too. */
            if (close && img &&
                ref_definition_exists(text, open + 1,
                                      (size_t)(close - open - 1))) {
                p = close + 1;
                continue;
            }
            /* Reference definition [label]: url (+ optional
             * "title" / 'title' / (title)) vanishes whole instead
             * of leaving the "[1]:" husk. Only when a URL
             * actually follows, so ordinary "[1]: note" text
             * stays. */
            if (close && !img && close[1] == ':') {
                const char *u = ref_url_start(close);
                if (u) {
                    while (*u && *u != ' ' && *u != '\n' &&
                           *u != '\t' && *u != '>')
                        u++;
                    if (*u == '>') u++;
                    const char *t = u;
                    while (*t == ' ' || *t == '\t') t++;
                    if (*t == '"' || *t == '\'' || *t == '(') {
                        char endc = *t == '(' ? ')' : *t;
                        const char *qe = strchr(t + 1, endc);
                        const char *nl = strchr(t, '\n');
                        if (qe && (!nl || qe < nl)) u = qe + 1;
                    } else if (*t == '\n') {
                        /* Title on the next line, indented and
                         * alone on it ('  "Guide title"'):
                         * part of the definition, not a quoted
                         * sentence orphaned under it. Words
                         * after the quote keep the line. */
                        const char *s = t + 1;
                        int indent = 0;
                        while (*s == ' ' || *s == '\t') {
                            indent++;
                            s++;
                        }
                        if (indent >= 1 && indent <= 3 &&
                            (*s == '"' || *s == '\'' ||
                             *s == '(')) {
                            char endc = *s == '(' ? ')' : *s;
                            const char *qe = strchr(s + 1, endc);
                            const char *nl = strchr(s, '\n');
                            if (qe && (!nl || qe < nl)) {
                                const char *e = qe + 1;
                                while (*e == ' ' || *e == '\t')
                                    e++;
                                if (*e == '\n' || !*e)
                                    u = qe + 1;
                            }
                        }
                    }
                    p = u;
                    continue;
                }
            }
            /* Shortcut reference link [label] with a matching
             * definition keeps its words, brackets dropped, like
             * the full/collapsed forms. close[1] != ':' so a
             * definition (or "[label]: note") is never treated
             * as its own shortcut; undefined brackets stay. */
            if (close && !img && close[1] != ':' &&
                ref_definition_exists(text, open + 1,
                                      (size_t)(close - open - 1))) {
                copy_link_text(out, &o, sizeof(out),
                               open + 1, close, 0);
                p = close + 1;
                continue;
            }
        }
        /* Hidden HTML block (<!-- note -->, <script>/<style>):
         * drop whole, content included, separating glued
         * words like <br> does. */
        if (*p == '<' || *p == '&') {
            size_t hl = html_hidden_len(p);
            if (hl) {
                const char *after = p + hl;
                if (o && out[o - 1] != ' ' &&
                    out[o - 1] != '\n' && *after &&
                    *after != ' ' && *after != '\n' &&
                    *after != '\t' && o + 1 < sizeof(out))
                    out[o++] = ' ';
                else if (o && (out[o - 1] == ' ' ||
                               out[o - 1] == '\n'))
                    while (*after == ' ' || *after == '\t')
                        after++;
                p = after;
                continue;
            }
        }
        /* Inline HTML tag: drop it, keep the inner words
         * (<br> becomes a space). Before the autolink branch
         * so <a href="..."> loses its URL with the tag. */
        if (*p == '<' || *p == '&') {
            bool is_br = false;
            size_t tl = html_tag_len(p, &is_br);
            if (tl) {
                if (is_br) {
                    if (o && out[o - 1] != ' ' &&
                        out[o - 1] != '\n' &&
                        o + 1 < sizeof(out))
                        out[o++] = ' ';
                    while (p[tl] == ' ' || p[tl] == '\t') tl++;
                }
                p += tl;
                continue;
            }
        }
        /* Autolink <https://...>: drop the '<' too; the bare-URL
         * branch below drops the matching '>'. */
        if (*p == '<' &&
            (strncmp(p + 1, "http://", 7) == 0 ||
             strncmp(p + 1, "https://", 8) == 0 ||
             strncmp(p + 1, "www.", 4) == 0)) {
            p++;
            continue;
        }
        /* Encoded autolink in a post body ("&lt;https://..."):
         * drop the "&lt;" too or it decodes to a stray '<'
         * after the bare-URL branch eats the URL and "&gt;". */
        if (strncmp(p, "&lt;", 4) == 0 &&
            (strncmp(p + 4, "http://", 7) == 0 ||
             strncmp(p + 4, "https://", 8) == 0 ||
             strncmp(p + 4, "www.", 4) == 0)) {
            p += 4;
            continue;
        }
        /* Bare URLs only at a word boundary: "awww." / "xhttps://"
         * in ordinary text is not a link to eat, but a markdown
         * or quote prefix glued to the URL (">https://",
         * "**https://", "link:https://", "-https://") still is. */
        bool boundary = p == text ||
            !((p[-1] >= 'a' && p[-1] <= 'z') ||
              (p[-1] >= 'A' && p[-1] <= 'Z') ||
              (p[-1] >= '0' && p[-1] <= '9'));
        if (boundary &&
            (strncmp(p, "http://", 7) == 0 ||
             strncmp(p, "https://", 8) == 0 ||
             strncmp(p, "www.", 4) == 0)) {
            bool autolink = p > text && p[-1] == '<';
            int depth = 0;
            while (*p && *p != ' ' && *p != '\n' && *p != '\t' &&
                   *p != ']' && *p != '>' &&
                   *p != '"' && *p != '\'') {
                if (*p == '(') depth++;
                else if (*p == ')') {
                    if (depth == 0) break;
                    depth--;
                }
                p++;
            }
            if (autolink && *p == '>') p++;
            continue;
        }
        out[o++] = *p++;
    }
    out[o] = '\0';
    /* Dropping a rule/fence/link-only line can leave 3+ blank
     * lines where the input had at most one: squeeze to one. */
    {
        size_t r2 = 0, w2 = 0;
        int nl = 0;
        while (out[r2]) {
            if (out[r2] == '\n') {
                if (++nl > 2) { r2++; continue; }
            } else nl = 0;
            out[w2++] = out[r2++];
        }
        out[w2] = '\0';
        o = w2;
    }
    size_t w = o;
    while (w && (out[w - 1] == ' ' || out[w - 1] == '\n')) w--;
    out[w] = '\0';
    size_t lead = 0;
    while (out[lead] == ' ' || out[lead] == '\n') lead++;
    int readable = 0;
    for (size_t i = lead; out[i]; i++) {
        unsigned char c = (unsigned char)out[i];
        /* UTF-8 lead bytes count too: a CJK-only comment is real
         * text, not a link-only husk to drop. */
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c >= 0xC0)
            readable++;
    }
    if (readable < 1) return false;  /* "No"/"OK" are real comments */
    strlcpy(text, out + lead, sizeof(out));
    return true;
}

/* Post self-text gets the comment treatment: strip markdown
 * links/images and bare URLs BEFORE the 320-char body cap, or a
 * link-heavy post showed raw [text](https://...) syntax and the
 * URL ate the whole body, pushing the real text past the cap.
 * Strip on a comment-sized raw scratch (entities still encoded,
 * so clean_copy decodes exactly once), then clean/truncate. A
 * link/image-only body clears; the post itself still shows. */
static void clean_body(char *dst, size_t cap, const char *src)
{
    static EXT_RAM_BSS_ATTR char
        scratch[sizeof(((picco_reddit_comment_t *)0)->text)];
    if (!cap) return;
    strlcpy(scratch, src, sizeof(scratch));
    finish_copy(scratch, sizeof(scratch), strlen(scratch), false);
    if (!strip_links(scratch)) { dst[0] = '\0'; return; }
    clean_copy(dst, cap, scratch);
}

int picco_reddit_parse_comments(const char *json,
                                picco_reddit_comment_t *out,
                                int max_comments)
{
    if (!json || !out || max_comments <= 0) return 0;
    cJSON *root = parse_lenient(json);
    if (!root) return 0;
    const cJSON *comments =
        cJSON_GetObjectItemCaseSensitive(root, "comments");
    int n = 0;
    if (cJSON_IsArray(comments)) {
        const cJSON *item;
        cJSON_ArrayForEach(item, comments) {
            if (n >= max_comments) break;
            const cJSON *comment =
                cJSON_GetObjectItemCaseSensitive(item, "comment");
            if (!comment) continue;
            if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(
                    comment, "deleted")) ||
                cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(
                    comment, "removed")))
                continue;
            const char *content = str_field(comment, "content");
            if (!content) continue;
            picco_reddit_comment_t *o = &out[n];
            memset(o, 0, sizeof(*o));
            exact_copy(o->text, sizeof(o->text), content);
            if (!strip_links(o->text)) continue;
            if (!o->text[0]) continue;
            const cJSON *creator =
                cJSON_GetObjectItemCaseSensitive(item, "creator");
            const char *name = str_field(creator, "name");
            if (name) clean_copy(o->author, sizeof(o->author), name);
            const cJSON *counts =
                cJSON_GetObjectItemCaseSensitive(item, "counts");
            o->score = num_field(counts, "score", false);
            o->upvotes = num_field(counts, "upvotes", true);
            o->downvotes = num_field(counts, "downvotes", true);
            if (comment_dup(out, n, o)) continue;
            n++;
        }
    }
    cJSON_Delete(root);
    return n;
}


static int json_int(const cJSON *obj, const char *key)
{
    return num_field(obj, key, false);
}
static int json_count(const cJSON *obj, const char *key)
{
    return num_field(obj, key, true);
}

int picco_reddit_parse_gas(const char *json,
                           picco_reddit_post_t *out, int max_posts)
{
    if (!json || !out || max_posts <= 0) return 0;
    cJSON *root = parse_lenient(json);
    if (!root) return 0;
    int n = 0;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "ok"))) {
        const cJSON *posts =
            cJSON_GetObjectItemCaseSensitive(root, "posts");
        if (cJSON_IsArray(posts)) {
            const cJSON *item;
            cJSON_ArrayForEach(item, posts) {
                if (n >= max_posts) break;
                const char *title = str_field(item, "title");
                const char *rid = str_field(item, "id");
                if (!title || !rid || !id_fits(rid, sizeof(out[0].rid)))
                    continue;
                picco_reddit_post_t *o = &out[n];
                memset(o, 0, sizeof(*o));
                clean_copy(o->title, sizeof(o->title), title);
                if (!o->title[0]) continue;
                memcpy(o->rid, rid, strlen(rid) + 1);
                const char *body = str_field(item, "body");
                if (body) clean_body(o->body, sizeof(o->body), body);
                /* Whole decodable URL or none: a truncated one
                 * fetches the wrong thing, whitespace/controls
                 * break the proxy + request line, and an mp4/
                 * extensionless URL can never decode on device
                 * (it filled pics lists, then auto-skipped).
                 * picco_comics_img_ext enforces https + host +
                 * jpg/jpeg/png/gif (GIF first frame decodes
                 * since 2026-12-22; proxy converts to JPEG).
                 * Gallery posts
                 * carry "images" (every pic, Harry 2026-12-21);
                 * older Code.gs sends only "image". */
                char iext[8];
                const cJSON *images =
                    cJSON_GetObjectItemCaseSensitive(item, "images");
                if (cJSON_IsArray(images)) {
                    const cJSON *im;
                    cJSON_ArrayForEach(im, images) {
                        if (o->img_count >= PICCO_REDDIT_MAX_IMGS)
                            break;
                        if (!cJSON_IsString(im) || !im->valuestring)
                            continue;
                        const char *u = im->valuestring;
                        if (strlen(u) >= sizeof(o->imgs[0]) ||
                            !picco_comics_img_ext(u, iext,
                                                  sizeof(iext)))
                            continue;
                        bool dup = false;
                        for (int k = 0; k < o->img_count; k++)
                            if (strcmp(o->imgs[k], u) == 0) dup = true;
                        if (dup) continue;
                        memcpy(o->imgs[o->img_count], u,
                               strlen(u) + 1);
                        o->img_count++;
                    }
                }
                const char *image = str_field(item, "image");
                if (o->img_count == 0 && image &&
                    strlen(image) < sizeof(o->imgs[0]) &&
                    picco_comics_img_ext(image, iext, sizeof(iext))) {
                    memcpy(o->imgs[0], image, strlen(image) + 1);
                    o->img_count = 1;
                }
                o->score = json_int(item, "score");
                o->upvotes = json_count(item, "upvotes");
                o->downvotes = json_count(item, "downvotes");
                o->comments = json_count(item, "comments");
                if (post_dup(out, n, o)) continue;
                n++;
            }
        }
    }
    cJSON_Delete(root);
    return n;
}

int picco_reddit_parse_gas_comments(const char *json,
                                    picco_reddit_comment_t *out,
                                    int max_comments)
{
    if (!json || !out || max_comments <= 0) return 0;
    cJSON *root = parse_lenient(json);
    if (!root) return 0;
    int n = 0;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "ok"))) {
        const cJSON *comments =
            cJSON_GetObjectItemCaseSensitive(root, "comments");
        if (cJSON_IsArray(comments)) {
            const cJSON *item;
            cJSON_ArrayForEach(item, comments) {
                if (n >= max_comments) break;
                const char *text = str_field(item, "text");
                if (!text) continue;
                picco_reddit_comment_t *o = &out[n];
                memset(o, 0, sizeof(*o));
                exact_copy(o->text, sizeof(o->text), text);
                if (!o->text[0] || !strip_links(o->text)) continue;
                const char *author = str_field(item, "author");
                if (author)
                    clean_copy(o->author, sizeof(o->author), author);
                o->score = json_int(item, "score");
                o->upvotes = json_count(item, "upvotes");
                o->downvotes = json_count(item, "downvotes");
                if (comment_dup(out, n, o)) continue;
                n++;
            }
        }
    }
    cJSON_Delete(root);
    return n;
}

int picco_reddit_parse_gas_subs(const char *json,
                                picco_reddit_sub_t *out, int max_subs)
{
    if (!json || !out || max_subs <= 0) return 0;
    cJSON *root = parse_lenient(json);
    if (!root) return 0;
    int n = 0;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "ok"))) {
        const cJSON *subs = cJSON_GetObjectItemCaseSensitive(root, "subs");
        if (cJSON_IsArray(subs)) {
            const cJSON *item;
            cJSON_ArrayForEach(item, subs) {
                if (n >= max_subs) break;
                const char *name = str_field(item, "name");
                if (!name || !id_fits(name, sizeof(out[0].name)))
                    continue;
                picco_reddit_sub_t *o = &out[n];
                memset(o, 0, sizeof(*o));
                memcpy(o->name, name, strlen(name) + 1);
                const char *desc = str_field(item, "desc");
                if (desc) clean_copy(o->desc, sizeof(o->desc), desc);
                {
                    const cJSON *sv = cJSON_GetObjectItemCaseSensitive(
                        item, "subscribers");
                    o->subscribers = cJSON_IsNumber(sv)
                                         ? clamp_subs(sv->valuedouble)
                                         : 0;
                }
                bool dup = false;
                for (int i = 0; i < n && !dup; i++) {
                    const char *a = out[i].name, *b = o->name;
                    dup = true;
                    for (; *a && *b; a++, b++) {
                        char x = *a, y = *b;
                        if (x >= 'A' && x <= 'Z') x += 32;
                        if (y >= 'A' && y <= 'Z') y += 32;
                        if (x != y) { dup = false; break; }
                    }
                    if (*a || *b) dup = false;
                }
                if (!dup) n++;
            }
        }
    }
    cJSON_Delete(root);
    return n;
}

int picco_reddit_comment_page_end(const int *heights, int n,
                                  int start, int budget_px)
{
    if (!heights || n <= 0 || start < 0 || start >= n) return start;
    int used = 0, end = start;
    while (end < n) {
        int h = heights[end] > 0 ? heights[end] : 1;
        if (h > 100000) h = 100000;   /* used+h must not overflow */
        if (end > start && h > budget_px - used) break;
        used += h;
        end++;
    }
    return end;
}

/* Pagination cursor / more flag, parsed properly: a strstr scan
 * could match look-alike text inside a post and missed spaced
 * JSON ("more": true). Cursor must be a plain fullname id. */
bool picco_reddit_parse_gas_after(const char *json, char *out,
                                  size_t cap)
{
    if (!out || !cap) return false;
    out[0] = '\0';
    if (!json) return false;
    cJSON *root = parse_lenient(json);
    if (!root) return false;
    const char *after = str_field(root, "after");
    bool ok = after && id_fits(after, cap);
    if (ok) memcpy(out, after, strlen(after) + 1);
    cJSON_Delete(root);
    return ok;
}

bool picco_reddit_parse_gas_more(const char *json)
{
    if (!json) return false;
    cJSON *root = parse_lenient(json);
    if (!root) return false;
    bool more = cJSON_IsTrue(
        cJSON_GetObjectItemCaseSensitive(root, "more"));
    cJSON_Delete(root);
    return more;
}

int picco_reddit_gas_array_count(const char *json, const char *key)
{
    if (!json || !key) return -1;
    cJSON *root = parse_lenient(json);
    if (!root) return -1;
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, key);
    int n = cJSON_IsArray(arr) ? cJSON_GetArraySize(arr) : -1;
    cJSON_Delete(root);
    return n;
}

bool picco_reddit_gas_reply_ok(const char *json)
{
    if (!json) return false;
    cJSON *root = parse_lenient(json);
    if (!root) return false;
    bool ok = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "ok"));
    if (!ok && !str_field(root, "error")) {
        /* Code.gs sends ok:false for an empty result too, but with
         * source + the (empty) array and no error field. */
        const char *src = str_field(root, "source");
        ok = src && strcmp(src, "reddit") == 0 &&
             (cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(
                  root, "posts")) ||
              cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(
                  root, "comments")) ||
              cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(
                  root, "subs")));
    }
    cJSON_Delete(root);
    return ok;
}

bool picco_reddit_proxy_url(const char *img, char *out, size_t cap)
{
    return picco_reddit_proxy_url_w(img, 240, out, cap);
}

bool picco_reddit_proxy_url_w(const char *img, int width,
                              char *out, size_t cap)
{
    if (!img || !out || !cap) return false;
    out[0] = '\0';
    if (width < 64) width = 64;
    if (width > 1600) width = 1600;
    const char *src = img;
    if (strncmp(src, "https://", 8) == 0) src += 8;
    else if (strncmp(src, "http://", 7) == 0) src += 7;
    else return false;
    if (!*src) return false;
    static const char pre[] = "https://images.weserv.nl/?url=";
    char suf[48];
    snprintf(suf, sizeof(suf), "&w=%d&output=jpg&q=%d&gray=1",
             width, width <= 240 ? 55 : 70);
    static const char hex[] = "0123456789ABCDEF";
    size_t need = sizeof(pre) - 1 + strlen(suf) + 1;
    for (const char *p = src; *p; p++) {
        unsigned char c = (unsigned char)*p;
        bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '.' || c == '-' ||
                    c == '_' || c == '/' || c == '~';
        need += keep ? 1 : 3;
        if (need > cap) return false;   /* whole or none */
    }
    size_t w = 0;
    memcpy(out, pre, sizeof(pre) - 1);
    w += sizeof(pre) - 1;
    for (const char *p = src; *p; p++) {
        unsigned char c = (unsigned char)*p;
        bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '.' || c == '-' ||
                    c == '_' || c == '/' || c == '~';
        if (keep) out[w++] = (char)c;
        else {
            out[w++] = '%';
            out[w++] = hex[c >> 4];
            out[w++] = hex[c & 15];
        }
    }
    memcpy(out + w, suf, strlen(suf));
    w += strlen(suf);
    out[w] = '\0';
    return true;
}

void picco_reddit_legacy_key(const picco_reddit_post_t *post, char *out,
                             size_t cap)
{
    uint32_t h = 2166136261u;
    for (const char *c = post->title; *c; c++) {
        h ^= (uint8_t)*c;
        h *= 16777619u;
    }
    snprintf(out, cap, "h%08lx", (unsigned long)h);
}
void picco_reddit_post_key(const picco_reddit_post_t *post, char *out,
                           size_t cap)
{
    if (post->rid[0]) { snprintf(out, cap, "%s", post->rid); return; }
    if (post->id > 0) { snprintf(out, cap, "l%d", post->id); return; }
    picco_reddit_legacy_key(post, out, cap);
}

picco_reddit_lemmy_window_t picco_reddit_lemmy_window(int offset,
                                                      int raw,
                                                      int parsed,
                                                      int room)
{
    picco_reddit_lemmy_window_t w = {0, 0, 0, false};
    if (offset < 0) offset = 0;
    if (raw < 0) raw = 0;
    if (parsed < 0) parsed = 0;
    if (room < 0) room = 0;
    int in_page = offset % PICCO_REDDIT_MAX_COMMENTS;
    w.skip = in_page < parsed ? in_page : parsed;
    int avail = parsed - w.skip;
    w.copy = avail < room ? avail : room;
    /* Room truncated the copy (the UI stages 8 at a time):
     * advance only past the copied comments so the next call
     * re-reads this page at skip+copy. Advancing to the page
     * boundary here permanently skipped the unshown rest --
     * the same bug the GAS window already guards. Only a
     * fully-copied page advances past its raw tail (deleted
     * entries included) to the next boundary. */
    bool truncated = w.copy < avail;
    w.consumed = truncated ? w.copy
                           : (raw > in_page ? raw - in_page : 0);
    w.more = truncated || raw >= PICCO_REDDIT_MAX_COMMENTS;
    return w;
}

picco_reddit_gas_window_t picco_reddit_gas_comment_window(
    int raw, int gn, int room, bool gas_more)
{
    if (raw < 0) raw = 0;
    if (gn < 0) gn = 0;
    if (room < 0) room = 0;
    bool truncated = room > 0 && gn >= room && raw > gn;
    picco_reddit_gas_window_t w;
    w.consumed = truncated ? gn : (raw > gn ? raw : gn);
    w.more = gas_more || truncated;
    return w;
}

bool picco_reddit_lane_visible(const char *entry_sub,
                               const char *current_sub)
{
    if (!entry_sub || !current_sub || !entry_sub[0] ||
        !current_sub[0])
        return false;
    while (*entry_sub && *current_sub) {
        char a = *entry_sub++, b = *current_sub++;
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return false;
    }
    return *entry_sub == *current_sub;
}

bool picco_reddit_gas_cacheable(bool has_after, int usable_posts)
{
    return !has_after && usable_posts > 0;
}

bool picco_reddit_cache_path(const char *label, int sort,
                             bool allow_nsfw, bool gas, char *out,
                             size_t cap)
{
    if (!label || !label[0] || strlen(label) > 23 || !out || !cap)
        return false;
    for (const char *c = label; *c; c++) {
        bool ok = (*c >= 'a' && *c <= 'z') ||
                  (*c >= 'A' && *c <= 'Z') ||
                  (*c >= '0' && *c <= '9') || *c == '_';
        if (!ok) return false;
    }
    sort = sort < 0 ? 0 : sort > 2 ? 2 : sort;
    int n = snprintf(out, cap,
                     "/sdcard/.picco_state/reddit-%s-%s%s%s.json",
                     label,
                     sort == 1 ? "new" : sort == 2 ? "hot" : "top",
                     allow_nsfw ? "-nsfw" : "",
                     gas ? "-gas" : "");
    return n > 0 && (size_t)n < cap;
}

bool picco_reddit_nsfw_retry(bool has_sub, bool allow_nsfw,
                             bool reply_ok, int raw_posts,
                             bool first_page)
{
    return has_sub && !allow_nsfw && reply_ok && raw_posts == 0 &&
           first_page;
}

void picco_reddit_fetch_error(const char *sub, int mode,
                              const char *why, char *out,
                              size_t cap)
{
    if (!out || !cap) return;
    if (!sub || !sub[0])
        sub = mode == PICCO_REDDIT_PICS ? "pics" : "AskReddit";
    if (!why || !why[0]) why = "no reply";
    /* Callers pass a plain-English why ("no reply"); Harry gets
     * the action that can help, not the plumbing. */
    snprintf(out, cap,
             "Couldn't fetch r/%s (%s) - check Wi-Fi, tap Refresh",
             sub, why);
}

#ifdef ESP_PLATFORM
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "picco_http.h"
#include "picco_heavy.h"
#include "picco_sync.h"   /* picco_http_get */

static const char *TAG = "picco.reddit";

static const char *const URLS[2] = {
    "https://lemmy.world/api/v3/post/list"
    "?community_name=asklemmy&sort=TopDay&limit=20",
    "https://lemmy.world/api/v3/post/list"
    "?community_name=pics&sort=TopDay&limit=20",
};
static char *read_cache_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || sz > 512 * 1024 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    char *buf = heap_caps_malloc((size_t)sz + 1,
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(buf); return NULL; }  /* torn read */
    buf[got] = '\0';
    return buf;
}

static char *read_cache(const char *path)
{
    char *buf = read_cache_file(path);
    if (buf) return buf;
    /* Crash mid-swap parks the last good cache in .bak. */
    char bak[96];
    if (snprintf(bak, sizeof(bak), "%s.bak", path) >= (int)sizeof(bak))
        return NULL;
    return read_cache_file(bak);
}

static void write_cache(const char *path, const char *json)
{
    mkdir("/sdcard/.picco_state", 0775);
    char tmp[96], bak[96];
    if (snprintf(tmp, sizeof(tmp), "%s.part", path) >=
            (int)sizeof(tmp) ||
        snprintf(bak, sizeof(bak), "%s.bak", path) >= (int)sizeof(bak))
        return;
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    size_t len = strlen(json);
    bool ok = fwrite(json, 1, len, f) == len;
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp); return; }
    /* Shared swap: FAT rename does not overwrite (a plain rename
     * pinned stale posts), and a .bak-only cache survives until
     * the new copy lands. */
    if (!picco_store_swap_in(tmp, path, bak)) remove(tmp);
}

static char s_reddit_sub[24];
void picco_reddit_set_sub(const char *sub)
{
    if (!sub) sub = "";
    /* Over-long names must not truncate into a different sub. */
    if (strlen(sub) >= sizeof(s_reddit_sub)) sub = "";
    size_t i = 0;
    for (; sub[i] && i + 1 < sizeof(s_reddit_sub); i++) {
        char c = sub[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_';
        s_reddit_sub[i] = ok ? c : '_';
    }
    s_reddit_sub[i] = '\0';
}

static int s_reddit_sort = 0;   /* 0 top, 1 new, 2 hot */
static bool s_reddit_allow_nsfw = false;
void picco_reddit_set_allow_nsfw(bool allow) { s_reddit_allow_nsfw = allow; }
void picco_reddit_set_sort(int sort)
{
    s_reddit_sort = sort < 0 ? 0 : sort > 2 ? 2 : sort;
}

int picco_reddit_fetch(int mode, picco_reddit_post_t *out, int max_posts,
                       char *err, size_t err_cap, bool *from_reddit)
{
    return picco_reddit_fetch_page(mode, out, max_posts, err, err_cap,
                                   from_reddit, NULL, NULL, 0, 0);
}

int picco_reddit_fetch_page(int mode, picco_reddit_post_t *out,
                            int max_posts, char *err, size_t err_cap,
                            bool *from_reddit, const char *after_in,
                            char *after_out, size_t after_cap,
                            int64_t deadline_us)
{
    if (mode < 0 || mode > 1) mode = 0;
    if (from_reddit) *from_reddit = false;
    const char *gas_why = "no reply";
    for (int attempt = 0; attempt < 2; attempt++) {
        /* Real Reddit first via Code.gs (Harry's installed app,
         * client ID in Script Properties); Lemmy is the fallback.
         * Attempt 2 is the NSFW retry below (explicit sub whose
         * filtered reply was valid but empty). */
        char extra[96];
        const char *action = "reddit_ask";
        if (s_reddit_sub[0]) action = "reddit_sub";
        else if (mode == PICCO_REDDIT_PICS) action = "reddit_pics";
        /* Cursor goes into the query unencoded: plain id only. */
        bool after_ok = after_in && after_in[0] &&
                        id_fits(after_in, 24);
        snprintf(extra, sizeof(extra), "%s%s&sort=%s%s%s%s",
                 s_reddit_sub[0] ? "&sub=" : "",
                 s_reddit_sub[0] ? s_reddit_sub : "",
                 s_reddit_sort == 1 ? "new"
                 : s_reddit_sort == 2 ? "hot" : "top",
                 after_ok ? "&after=" : "",
                 after_ok ? after_in : "",
                 s_reddit_allow_nsfw ? "&nsfw=1" : "");
        const char *ex = extra;
        if (after_out && after_cap) after_out[0] = '\0';
        ESP_LOGI(TAG, "fetch %s sub=%s mode=%d", action,
                 s_reddit_sub, mode);
        char *gas = picco_gas_get_deadline(action, ex, 25000,
                                           deadline_us);
        if (gas) gas_why = "reply had no posts";
        ESP_LOGI(TAG, "gas %s: %s", action,
                 gas ? "reply" : "no reply");
        bool reply_ok = gas && picco_reddit_gas_reply_ok(gas);
        int raw = gas ? picco_reddit_gas_array_count(gas, "posts")
                      : -1;
        if (attempt == 0 &&
            picco_reddit_nsfw_retry(s_reddit_sub[0] != '\0',
                                    s_reddit_allow_nsfw,
                                    reply_ok, raw, !after_ok)) {
            /* Harry explicitly chose this sub but it is not in
             * the built-in Adult list (typed / recent), so NSFW
             * was filtered and an all-over_18 sub read as empty.
             * Retry the same page unfiltered; the flag stays on
             * for paging this session, and open_reddit re-derives
             * it from the sub on the next open/Refresh so it can
             * never leak into a later SFW sub. */
            ESP_LOGI(TAG, "empty filtered reply: retry r/%s nsfw",
                     s_reddit_sub);
            free(gas);
            s_reddit_allow_nsfw = true;
            continue;
        }
        int gn = gas ? picco_reddit_parse_gas(gas, out, max_posts) : 0;
        if (gas && after_out && after_cap)
            picco_reddit_parse_gas_after(gas, after_out, after_cap);
        if (gn > 0 && mode == PICCO_REDDIT_PICS) {
            /* Keep only decodable image posts, like Lemmy pics. */
            int w = 0;
            for (int i = 0; i < gn; i++)
                if (out[i].img_count) out[w++] = out[i];
            gn = w;
        }
        if (reply_ok) {
            /* A real reply (even empty / all-video) is the truth:
             * cache it and report -1 when nothing is usable, so
             * the caller advances the cursor instead of falling
             * back to stale Lemmy/cache posts under this sub. */
            ESP_LOGI(TAG, "reddit posts: %d", gn);
            /* Only a usable first page replaces the offline
             * cache: paging or an empty refresh used to erase it,
             * so the next offline open showed page 2 or nothing. */
            char cpath[80];
            if (picco_reddit_gas_cacheable(after_ok, gn) &&
                picco_reddit_cache_path(
                    s_reddit_sub[0] ? s_reddit_sub
                    : mode == PICCO_REDDIT_PICS ? "pics" : "AskReddit",
                    s_reddit_sort, s_reddit_allow_nsfw, true,
                    cpath, sizeof(cpath)))
                write_cache(cpath, gas);
            free(gas);
            if (from_reddit) *from_reddit = true;
            if (gn == 0 && err && err_cap)
                snprintf(err, err_cap, "%s",
                         mode == PICCO_REDDIT_PICS
                             ? "No image posts here - Next > or Refresh"
                             : "No posts here - Refresh");
            return gn > 0 ? gn : -1;
        }
        free(gas);
        break;
    }
    /* Lemmy fallback only matches AskReddit/pics; other subs get
     * their own cached Reddit JSON below, never the wrong feed. */
    bool lemmy_ok = !s_reddit_sub[0] ||
                    (mode == PICCO_REDDIT_ASK &&
                     strcmp(s_reddit_sub, "AskReddit") == 0) ||
                    (mode == PICCO_REDDIT_PICS &&
                     strcmp(s_reddit_sub, "pics") == 0);
    ESP_LOGI(TAG, "lemmy fallback mode=%d ok=%d", mode, (int)lemmy_ok);
    char lemmy_url[192];
    snprintf(lemmy_url, sizeof(lemmy_url), "%s%s", URLS[mode],
             "");   /* base carries TopDay; swap below for new/hot */
    if (s_reddit_sort != 0) {
        char *td = strstr(lemmy_url, "TopDay");
        if (td) memcpy(td, s_reddit_sort == 1 ? "New   " : "Hot   ", 6);
        /* trim spaces introduced by the in-place swap */
        char *sp = strchr(lemmy_url, ' ');
        if (sp) memmove(sp, sp + 3, strlen(sp + 3) + 1);
    }
    char *json = lemmy_ok && !(after_in && after_in[0])
                     ? picco_http_get_deadline(lemmy_url, 15000,
                                               deadline_us) : NULL;
    int n = json ? picco_reddit_parse(json, mode == PICCO_REDDIT_PICS,
                                      out, max_posts)
                 : 0;
    /* Lemmy cache keyed by sort too: a hot/new fetch used to
     * overwrite the file an offline Top open then read. */
    char lpath[80];
    bool lpath_ok = picco_reddit_cache_path(
        mode == PICCO_REDDIT_PICS ? "pics" : "ask", s_reddit_sort,
        false, false, lpath, sizeof(lpath));
    if (n > 0) {
        if (lpath_ok) write_cache(lpath, json);
        free(json);
        return n;
    }
    free(json);
    /* First-page caches never serve an append: with a cursor set
     * they re-served page 1 as fresh and the UI discarded it as
     * dupes, silently stalling doomscroll offline. */
    bool append = after_in && after_in[0];
    json = lemmy_ok && lpath_ok && !append ? read_cache(lpath) : NULL;
    n = json ? picco_reddit_parse(json, mode == PICCO_REDDIT_PICS,
                                  out, max_posts)
             : 0;
    free(json);
    if (n > 0) {
        if (err && err_cap)
            snprintf(err, err_cap, "Offline - showing cached posts");
        return n;
    }
    {
        char cpath[80];
        json = !append && picco_reddit_cache_path(
                   s_reddit_sub[0] ? s_reddit_sub
                   : mode == PICCO_REDDIT_PICS ? "pics" : "AskReddit",
                   s_reddit_sort, s_reddit_allow_nsfw, true,
                   cpath, sizeof(cpath))
                   ? read_cache(cpath)
                   : NULL;
        n = json ? picco_reddit_parse_gas(json, out, max_posts) : 0;
        free(json);
        if (n > 0 && mode == PICCO_REDDIT_PICS) {
            /* Cached text/video posts must not fill a pics list. */
            int w = 0;
            for (int i = 0; i < n; i++)
                if (out[i].img_count) out[w++] = out[i];
            n = w;
        }
        if (n > 0) {
            if (from_reddit) *from_reddit = true;
            if (err && err_cap)
                snprintf(err, err_cap,
                         "Offline - showing cached Reddit posts");
            return n;
        }
    }
    if (err && err_cap)
        picco_reddit_fetch_error(s_reddit_sub, mode, gas_why,
                                 err, err_cap);
    ESP_LOGW(TAG, "fetch mode %d: no network, no cache", mode);
    return 0;
}

/* Keep the hash-named image cache bounded: after a fresh download,
 * if more than 64 files sit in /sdcard/reddit, delete oldest (by
 * mtime) until 48 remain, never the just-written file. Bounded
 * single pass; a huge backlog drains over successive downloads. */
static void prune_image_cache(const char *keep_path)
{
    const char *slash = strrchr(keep_path, '/');
    const char *keep = slash ? slash + 1 : keep_path;
    typedef struct { char name[32]; time_t mtime; } ent_t;
    ent_t *ents = heap_caps_malloc(128 * sizeof(ent_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!ents) return;
    DIR *d = opendir("/sdcard/reddit");
    if (!d) { free(ents); return; }
    int n = 0, total = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        total++;
        if (n >= 128 || strlen(e->d_name) >= sizeof(ents[0].name))
            continue;
        char path[64];
        snprintf(path, sizeof(path), "/sdcard/reddit/%s", e->d_name);
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        strcpy(ents[n].name, e->d_name);
        ents[n].mtime = st.st_mtime;
        n++;
    }
    closedir(d);
    int excess = total - 48;
    if (total > 64 && excess > 0) {
        for (int i = 0; i < excess; i++) {
            int oldest = -1;
            for (int j = 0; j < n; j++) {
                if (!ents[j].name[0] ||
                    strcmp(ents[j].name, keep) == 0) continue;
                if (oldest < 0 || ents[j].mtime < ents[oldest].mtime)
                    oldest = j;
            }
            if (oldest < 0) break;
            char path[64];
            snprintf(path, sizeof(path), "/sdcard/reddit/%s",
                     ents[oldest].name);
            remove(path);
            ents[oldest].name[0] = '\0';
        }
    }
    free(ents);
}

/* Next/Prev tap cancels an in-flight image fetch (Harry). */
static volatile bool s_img_cancel;
void picco_reddit_image_cancel(void) { s_img_cancel = true; }

/* One download attempt: caller budget (<=8 s), 1.5 MB cap,
 * cancel-aware. Logs host/size/time. Writes tmp only on a
 * validated image. */
static bool image_attempt(const char *url, const char *tmp,
                          const char *what, int budget_ms,
                          int64_t deadline_us)
{
    int64_t t0 = esp_timer_get_time();
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = budget_ms,
        .max_redirection_count = 5,
        .buffer_size = 8192,
        .buffer_size_tx = 2048,
    };
    const char *host = strstr(url, "://");
    host = host ? host + 3 : url;
    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    bool ok = false;
    size_t total = 0;
    int status = 0;
    if (cli) {
        status = picco_http_open_follow_deadline(
            cli, picco_heavy_deadline_min(
                     t0 + (int64_t)budget_ms * 1000, deadline_us));
        if (status == 200) {
            int64_t want = esp_http_client_get_content_length(cli);
            if (want > 1536 * 1024) {
                ESP_LOGW(TAG, "image %s too big %lld, skipping",
                         what, (long long)want);
            } else {
                char *buf = heap_caps_malloc(
                    8192, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                unsigned char head[8];
                size_t head_len = 0;
                ok = buf != NULL;
                while (ok) {
                    if (s_img_cancel ||
                        esp_timer_get_time() - t0 >
                            (int64_t)budget_ms * 1000) {
                        ESP_LOGW(TAG, "image %s %s at %uB",
                                 what,
                                 s_img_cancel ? "cancelled"
                                              : "budget hit",
                                 (unsigned)total);
                        ok = false;
                        break;
                    }
                    int r = esp_http_client_read(cli, buf, 8192);
                    if (r < 0) { ok = false; break; }
                    if (r == 0) break;
                    if (head_len < sizeof(head)) {
                        size_t take = sizeof(head) - head_len;
                        if (take > (size_t)r) take = (size_t)r;
                        memcpy(head + head_len, buf, take);
                        head_len += take;
                    }
                    total += (size_t)r;
                    if (total > 1536 * 1024 ||
                        fwrite(buf, 1, (size_t)r, f) != (size_t)r)
                        ok = false;
                }
                free(buf);
                /* Chunked (want < 0) dropped mid-stream reads as
                 * EOF: without this a truncated image with a valid
                 * header passes magic, gets cached, and the
                 * header-only cache sniff returns it forever. */
                bool complete =
                    esp_http_client_is_complete_data_received(cli);
                static const unsigned char png_sig[8] = {
                    0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
                bool magic = (head_len >= 2 && head[0] == 0xFF &&
                              head[1] == 0xD8) ||
                             (head_len == sizeof(png_sig) &&
                              memcmp(head, png_sig,
                                     sizeof(png_sig)) == 0);
                ok = ok && total > 0 && magic &&
                     (want >= 0 || complete) &&
                     (want < 0 || total == (size_t)want);
                if (!ok)
                    ESP_LOGW(TAG,
                             "image %s rejected total %u want %lld "
                             "magic %d",
                             what, (unsigned)total, (long long)want,
                             (int)magic);
            }
        }
        esp_http_client_cleanup(cli);
    }
    if (fclose(f) != 0) ok = false;
    ESP_LOGI(TAG, "image %s host=%.40s http=%d bytes=%u time=%lldms ok=%d",
             what, host, status, (unsigned)total,
             (long long)((esp_timer_get_time() - t0) / 1000),
             (int)ok);
    if (!ok) remove(tmp);
    return ok;
}

bool picco_reddit_image(const picco_reddit_post_t *post,
                        char *img_path, size_t img_cap)
{
    if (!post) return false;
    return picco_reddit_image_url(picco_reddit_post_img(post),
                                  240, img_path, img_cap, 0);
}

bool picco_reddit_image_url(const char *url, int width,
                            char *img_path, size_t img_cap,
                            int64_t deadline_us)
{
    if (!url || !url[0] || !img_path || img_cap < 64)
        return false;
    if (width < 64) width = 64;
    if (width > 1600) width = 1600;
    char ext[8];
    if (!picco_comics_img_ext(url, ext, sizeof(ext)))
        return false;
    s_img_cancel = false;
    /* Cache key includes the proxy width so the 240px list copy
     * and the 800px detail copy (Harry: higher rez on tap-in)
     * never alias, and old huge originals cached under the bare
     * hash are never reused. */
    uint32_t h = 2166136261u;
    for (const char *p = url; *p; p++) {
        h ^= (unsigned char)*p;
        h *= 16777619u;
    }
    h ^= (uint32_t)width;
    mkdir("/sdcard/reddit", 0775);
    snprintf(img_path, img_cap, "/sdcard/reddit/%08lx.jpg",
             (unsigned long)h);
    struct stat st;
    if (stat(img_path, &st) == 0) {
        if (st.st_size > 0 && st.st_size <= 1536 * 1024) {
            FILE *sf = fopen(img_path, "rb");
            uint8_t *head = heap_caps_malloc(65536, MALLOC_CAP_SPIRAM);
            size_t hn = (sf && head) ? fread(head, 1, 65536, sf) : 0;
            if (sf) fclose(sf);
            picco_img_t kind = picco_img_sniff(head, hn);
            free(head);
            if (kind != PICCO_IMG_JPEG_OTHER) /* Adam7 decodes */
                return true;
            ESP_LOGW(TAG, "cached image undecodable kind=%d, refetch",
                     (int)kind);
        }
        /* Zero/oversize/undecodable cache file: drop it and fetch
         * fresh now. Returning false skipped the post, and a
         * rename onto the existing file would fail on FAT. */
        remove(img_path);
    }
    char tmp[160];
    snprintf(tmp, sizeof(tmp), "%s.part", img_path);
    /* Harry: compress to pixels - wsrv.nl proxy grayscale
     * baseline JPEG (240px q55 list, 800px q70 detail).
     * Firmware-side so it works with huge original URLs.
     * Direct is the fallback. */
    char proxy[768];
    bool have_proxy = picco_reddit_proxy_url_w(url, width, proxy,
                                               sizeof(proxy));
    /* Proxy then direct share one 16 s budget (the worker's
     * 20 s auto-skip budget must not be blown by one post), and
     * an undecodable proxy result (progressive/interlaced)
     * still gets the direct try instead of skipping the post. */
    int64_t img_t0 = esp_timer_get_time();
    bool ok = false;
    for (int attempt = 0; attempt < 2 && !ok && !s_img_cancel;
         attempt++) {
        int64_t spent_ms = (esp_timer_get_time() - img_t0) / 1000;
        int budget = (int)(16000 - spent_ms);
        if (budget > 8000) budget = 8000;
        if (budget < 2000) break;
        if (attempt == 0 && !have_proxy) continue;
        ok = image_attempt(attempt == 0 ? proxy : url, tmp,
                           attempt == 0 ? "proxy" : "direct",
                           budget, deadline_us);
        if (!ok) continue;
        remove(img_path);   /* FAT rename does not overwrite */
        if (rename(tmp, img_path) != 0) {
            remove(tmp);
            ok = false;
            continue;
        }
        FILE *sf = fopen(img_path, "rb");
        uint8_t *head = heap_caps_malloc(65536, MALLOC_CAP_SPIRAM);
        size_t hn = (sf && head) ? fread(head, 1, 65536, sf) : 0;
        if (sf) fclose(sf);
        picco_img_t kind = picco_img_sniff(head, hn);
        free(head);
        ESP_LOGI(TAG, "image sniff kind=%d", (int)kind);
        if (kind == PICCO_IMG_JPEG_OTHER) {
            ESP_LOGW(TAG, "image undecodable kind=%d, %s",
                     (int)kind,
                     attempt == 0 ? "trying direct" : "skipping");
            remove(img_path);
            ok = false;
        }
    }
    if (!ok) {
        remove(tmp);
        return false;
    }
    ESP_LOGI(TAG, "image saved %s", img_path);
    prune_image_cache(img_path);
    return true;
}
int picco_reddit_fetch_comments_page(picco_reddit_post_t *post,
                                     picco_reddit_comment_t *out,
                                     int max_comments, int offset,
                                     bool *more, int *consumed,
                                     int64_t deadline_us)
{
    if (more) *more = false;
    if (consumed) *consumed = 0;
    if (!post || !out || max_comments <= 0) return 0;
    if (offset < 0) offset = 0;
    if (post->rid[0]) {
        bool rid_ok = true;
        for (const char *p = post->rid; *p; p++) {
            bool id_char = (*p >= 'A' && *p <= 'Z') ||
                           (*p >= 'a' && *p <= 'z') ||
                           (*p >= '0' && *p <= '9') || *p == '_';
            if (!id_char) { rid_ok = false; break; }
        }
        if (!rid_ok) return 0;
        char extra[64];
        snprintf(extra, sizeof(extra), "&id=%.15s&offset=%d",
                 post->rid, offset);
        char *gas = picco_gas_get_deadline("reddit_comments", extra,
                                           25000, deadline_us);
        if (!gas) return -1;
        if (!picco_reddit_gas_reply_ok(gas)) { free(gas); return -1; }
        int gn = picco_reddit_parse_gas_comments(gas, out, max_comments);
        /* Raw batch size: link-only/dup comments parse away, but
         * the offset must still advance past them, and a batch
         * that parsed short is not the end when Code.gs says
         * more exist. */
        int raw = picco_reddit_gas_array_count(gas, "comments");
        picco_reddit_gas_window_t gw = picco_reddit_gas_comment_window(
            raw, gn, max_comments, picco_reddit_parse_gas_more(gas));
        if (consumed) *consumed = gw.consumed;
        if (more && gw.more) *more = true;
        else if (more && raw >= max_comments && offset == 0 &&
                 !strstr(gas, "\"more\""))
            *more = true;   /* old Code.gs: full batch, assume more */
        free(gas);
        return gn > 0 ? gn : 0;
    }
    if (post->id <= 0) return 0;
    /* Fixed-size Lemmy pages: limit must not follow the caller's
     * shrinking room, or page windows misalign and raw comments
     * are skipped for good. Offset may start mid-page (cached
     * top few), so parse the whole page and copy the window. */
    char url[192];
    snprintf(url, sizeof(url),
             "https://lemmy.world/api/v3/comment/list"
             "?post_id=%d&sort=Top&limit=%d&page=%d&type_=All",
             post->id, PICCO_REDDIT_MAX_COMMENTS,
             offset / PICCO_REDDIT_MAX_COMMENTS + 1);
    char *json = picco_http_get_deadline(url, 15000, deadline_us);
    if (!json) return -1;
    picco_reddit_comment_t *tmp = heap_caps_malloc(
        PICCO_REDDIT_MAX_COMMENTS * sizeof(*tmp),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tmp) { free(json); return -1; }
    int parsed = picco_reddit_parse_comments(
        json, tmp, PICCO_REDDIT_MAX_COMMENTS);
    int raw = picco_reddit_gas_array_count(json, "comments");
    free(json);
    if (raw < parsed) raw = parsed;
    picco_reddit_lemmy_window_t w =
        picco_reddit_lemmy_window(offset, raw, parsed, max_comments);
    if (w.copy > 0)
        memcpy(out, tmp + w.skip, w.copy * sizeof(*out));
    free(tmp);
    if (consumed) *consumed = w.consumed;
    if (more) *more = w.more;
    return w.copy;
}

int picco_reddit_fetch_comments(picco_reddit_post_t *post,
                                picco_reddit_comment_t *out,
                                int max_comments, bool *loaded,
                                int64_t deadline_us)
{
    if (loaded) *loaded = false;
    if (!post || !out || max_comments <= 0) return 0;
    if (post->rid[0]) {
        /* Real Reddit exact top comments via Code.gs. rid comes from
         * remote JSON and goes into the query unencoded, so only
         * accept plain id characters. */
        bool rid_ok = true;
        for (const char *p = post->rid; *p; p++) {
            bool id_char = (*p >= 'A' && *p <= 'Z') ||
                           (*p >= 'a' && *p <= 'z') ||
                           (*p >= '0' && *p <= '9') || *p == '_';
            if (!id_char) { rid_ok = false; break; }
        }
        if (!rid_ok) {
            if (loaded) *loaded = true;  /* malformed: never retry */
            return 0;
        }
        char extra[48];
        snprintf(extra, sizeof(extra), "&id=%.15s", post->rid);
        char *gas = picco_gas_get_deadline("reddit_comments", extra,
                                           25000, deadline_us);
        if (!gas || !picco_reddit_gas_reply_ok(gas)) {
            /* Transport/error reply: leave top_loaded false so
             * revisiting the post retries (UI fetches on
             * navigation, not a timer). A valid empty reply
             * below still marks loaded. */
            free(gas);
            return 0;
        }
        int gn = picco_reddit_parse_gas_comments(gas, out,
                                                 max_comments);
        free(gas);
        if (loaded) *loaded = true;
        return gn > 0 ? gn : 0;
    }
    if (post->id <= 0) return 0;
    char url[160];
    snprintf(url, sizeof(url),
             "https://lemmy.world/api/v3/comment/list"
             "?post_id=%d&sort=Top&limit=%d&type_=All",
             post->id, max_comments);
    char *json = picco_http_get_deadline(url, 15000, deadline_us);
    if (!json) {
        /* Transport failure: leave top_loaded false so revisiting the
         * post retries (UI fetches on navigation, not a timer). */
        ESP_LOGW(TAG, "comments post %d: fetch failed, will retry",
                 post->id);
        return 0;
    }
    int n = picco_reddit_parse_comments(json, out, max_comments);
    free(json);
    if (loaded) *loaded = true;
    if (!n) ESP_LOGW(TAG, "comments post %d: none fetched", post->id);
    return n;
}

int picco_reddit_search_subs(const char *query,
                             picco_reddit_sub_t *out, int max_subs)
{
    if (!query || !query[0] || !out || max_subs <= 0) return 0;
    char extra[192];
    size_t w = 0;
    const char *pre = "&q=";
    while (*pre && w + 1 < sizeof(extra)) extra[w++] = *pre++;
    const char *p = query;
    for (; *p && w + 4 < sizeof(extra); p++) {
        unsigned char c = (unsigned char)*p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (ok) extra[w++] = (char)c;
        else {
            static const char hex[] = "0123456789ABCDEF";
            extra[w++] = '%'; extra[w++] = hex[c >> 4];
            extra[w++] = hex[c & 15];
        }
    }
    extra[w] = '\0';
    /* Encoded query did not fit whole: searching a prefix would
     * return subs for a different query. */
    if (*p) return 0;
    char *gas = picco_gas_get("reddit_sub_search", extra, 25000);
    int n = gas ? picco_reddit_parse_gas_subs(gas, out, max_subs) : 0;
    if (gas && n == 0 && picco_reddit_gas_reply_ok(gas)) n = -1;
    free(gas);
    return n;
}

#endif /* ESP_PLATFORM */
