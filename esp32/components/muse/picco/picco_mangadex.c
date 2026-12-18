/* MangaDex slice 1a pure core — see picco_mangadex.h. */
#include "picco_mangadex.h"

#include <stdio.h>
#include <string.h>

/* Is candidate a better release of the same chapter than current? */
static bool better(const picco_md_chapter_t *cand,
                   const picco_md_chapter_t *cur)
{
    bool cand_dl = !cand->external && cand->pages > 0;
    bool cur_dl = !cur->external && cur->pages > 0;
    if (cand_dl != cur_dl) return cand_dl;
    return cand->pages > cur->pages;
}

size_t picco_md_dedupe_chapters(picco_md_chapter_t *ch, size_t count)
{
    if (!ch) return 0;
    size_t out = 0;
    for (size_t i = 0; i < count; i++) {
        if (ch[i].chapter[0] == '\0') { /* oneshot: never collapsed */
            ch[out++] = ch[i];
            continue;
        }
        size_t slot = out;
        for (size_t j = 0; j < out; j++) {
            if (strcmp(ch[j].chapter, ch[i].chapter) == 0) { slot = j; break; }
        }
        if (slot == out) {
            ch[out++] = ch[i];
        } else if (better(&ch[i], &ch[slot])) {
            ch[slot] = ch[i];
        }
    }
    return out;
}

/* Chapter number x100, or -1 when not numeric. "10.5" -> 1050. */
static int32_t chapter_x100(const char *s)
{
    if (!s || !*s) return -1;
    int32_t whole = 0;
    bool any = false;
    while (*s >= '0' && *s <= '9') {
        whole = whole * 10 + (*s - '0');
        if (whole > 100000) return -1;
        s++;
        any = true;
    }
    if (!any) return -1;
    int32_t frac = 0;
    if (*s == '.') {
        s++;
        int digits = 0;
        while (*s >= '0' && *s <= '9' && digits < 2) {
            frac = frac * 10 + (*s - '0');
            s++;
            digits++;
        }
        if (digits == 1) frac *= 10;
        while (*s >= '0' && *s <= '9') s++; /* extra precision ignored */
    }
    if (*s != '\0') return -1;
    return whole * 100 + frac;
}

void picco_md_sort_chapters(picco_md_chapter_t *ch, size_t count)
{
    if (!ch) return;
    /* Insertion sort: chapter lists are small and stability matters. */
    for (size_t i = 1; i < count; i++) {
        picco_md_chapter_t key = ch[i];
        int32_t kx = chapter_x100(key.chapter);
        size_t j = i;
        while (j > 0) {
            int32_t jx = chapter_x100(ch[j - 1].chapter);
            bool before = (kx >= 0 && jx < 0) ||
                          (kx >= 0 && jx >= 0 && kx < jx);
            if (!before) break;
            ch[j] = ch[j - 1];
            j--;
        }
        ch[j] = key;
    }
}

size_t picco_md_safe_name(const char *in, char *out, size_t cap)
{
    if (!out || cap == 0) return 0;
    size_t n = 0;
    bool pending_space = false;
    if (in) {
        for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
            unsigned char c = *p;
            if (c < 0x20 || c == 0x7f) continue;
            if (strchr("/\\:*?\"<>|", c)) continue;
            if (c == ' ' || c == '\t') {
                pending_space = n > 0;
                continue;
            }
            if (pending_space && n + 1 < cap) out[n++] = ' ';
            pending_space = false;
            if (n + 1 >= cap) break;
            out[n++] = (char)c;
        }
    }
    while (n > 0 && (out[n - 1] == '.' || out[n - 1] == ' ')) n--;
    size_t start = 0;
    while (start < n && (out[start] == '.' || out[start] == ' ')) start++;
    if (start > 0) {
        memmove(out, out + start, n - start);
        n -= start;
    }
    if (n == 0) {
        const char *fallback = "Unknown";
        size_t fl = strlen(fallback);
        if (fl >= cap) fl = cap - 1;
        memcpy(out, fallback, fl);
        n = fl;
    }
    out[n] = '\0';
    return n;
}

bool picco_md_chapter_folder(const picco_md_chapter_t *ch,
                             char *out, size_t cap)
{
    if (!ch || !out || cap == 0) return false;
    char group[48];
    picco_md_safe_name(ch->group, group, sizeof(group));
    bool has_group = ch->group[0] != '\0';
    int32_t cx = chapter_x100(ch->chapter);
    int w;
    if (cx < 0) {
        w = has_group ? snprintf(out, cap, "Oneshot (en) [%s]", group)
                      : snprintf(out, cap, "Oneshot (en)");
    } else if (ch->volume[0]) {
        int vol = 0;
        /* Volume is display-only here; non-numeric volumes pass raw
         * through safe_name instead of atoi mangling. */
        bool numeric = true;
        for (const char *p = ch->volume; *p; p++) {
            if (*p < '0' || *p > '9') { numeric = false; break; }
            vol = vol * 10 + (*p - '0');
        }
        char volbuf[16];
        if (numeric) snprintf(volbuf, sizeof(volbuf), "%02d", vol);
        else picco_md_safe_name(ch->volume, volbuf, sizeof(volbuf));
        if (cx % 100 == 0)
            w = has_group
                ? snprintf(out, cap, "Vol.%s Ch.%04d (en) [%s]",
                           volbuf, (int)(cx / 100), group)
                : snprintf(out, cap, "Vol.%s Ch.%04d (en)",
                           volbuf, (int)(cx / 100));
        else
            w = has_group
                ? snprintf(out, cap, "Vol.%s Ch.%04d.%02d (en) [%s]",
                           volbuf, (int)(cx / 100), (int)(cx % 100), group)
                : snprintf(out, cap, "Vol.%s Ch.%04d.%02d (en)",
                           volbuf, (int)(cx / 100), (int)(cx % 100));
    } else if (cx % 100 == 0) {
        w = has_group
            ? snprintf(out, cap, "Ch.%04d (en) [%s]", (int)(cx / 100), group)
            : snprintf(out, cap, "Ch.%04d (en)", (int)(cx / 100));
    } else {
        w = has_group
            ? snprintf(out, cap, "Ch.%04d.%02d (en) [%s]",
                       (int)(cx / 100), (int)(cx % 100), group)
            : snprintf(out, cap, "Ch.%04d.%02d (en)",
                       (int)(cx / 100), (int)(cx % 100));
    }
    if (w < 0 || (size_t)w >= cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static bool single_component(const char *s)
{
    if (!s || !*s) return false;
    if (strcmp(s, ".") == 0 || strcmp(s, "..") == 0) return false;
    for (const char *p = s; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == '?' || *p == '#') return false;
        if ((unsigned char)*p < 0x20) return false;
    }
    return true;
}

bool picco_md_page_url(const char *base, const char *hash,
                       const char *file, char *out, size_t cap)
{
    if (!base || !out || cap == 0) return false;
    if (strncmp(base, "https://", 8) != 0) return false;
    if (!single_component(hash) || !single_component(file)) return false;
    size_t bl = strlen(base);
    while (bl > 8 && base[bl - 1] == '/') bl--;
    int w = snprintf(out, cap, "%.*s/data-saver/%s/%s",
                     (int)bl, base, hash, file);
    if (w < 0 || (size_t)w >= cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}
