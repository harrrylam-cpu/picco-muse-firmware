#include "picco_anim.h"
#include <string.h>
#include <strings.h>
#include <stdlib.h>

bool picco_anim_pack_name_ok(const char *name)
{
    if (!name || !name[0] || name[0] == '.') return false;
    size_t n = strlen(name);
    if (n >= PICCO_ANIM_NAME_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7F || c == '/' || c == '\\' || c == ':') return false;
    }
    if (strcmp(name, "..") == 0) return false;
    if (name[n - 1] == '.' || name[n - 1] == ' ') return false;  /* FAT strips them */
    return true;
}

int picco_anim_frame_number(const char *filename)
{
    if (!filename) return -1;
    size_t n = strlen(filename);
    if (n < 5) return -1;                       /* at least "0.png" */
    if (strcasecmp(filename + n - 4, ".png") != 0) return -1;
    long v = 0;
    for (size_t i = 0; i + 4 < n; i++) {
        if (filename[i] < '0' || filename[i] > '9') return -1;
        v = v * 10 + (filename[i] - '0');
        if (v > 99999) return -1;
    }
    return (int)v;
}

bool picco_anim_frames_insert(int *frames, int *count, int cap, int n)
{
    if (!frames || !count || n < 0 || cap <= 0 ||
        *count < 0 || *count > cap) return false;
    int i = 0;
    while (i < *count && frames[i] < n) i++;
    if (i < *count && frames[i] == n) return false;   /* dupe: evict nothing */
    if (*count >= cap) {
        /* Keep the earliest cap frames: a smaller n evicts the max,
         * so readdir order can't keep an arbitrary subset. */
        if (n >= frames[cap - 1]) return false;
        (*count)--;
    }
    for (int j = *count; j > i; j--) frames[j] = frames[j - 1];
    frames[i] = n;
    (*count)++;
    return true;
}

picco_anim_cfg_t picco_anim_parse_cfg(const char *text)
{
    picco_anim_cfg_t cfg = {2, PICCO_ANIM_LOOP};
    if (!text) return cfg;
    const char *p = text;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char line[64];
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        while (len && (line[len - 1] == '\r' || line[len - 1] == ' ' ||
                       line[len - 1] == '\t')) line[--len] = '\0';
        const char *kv = line;
        while (*kv == ' ' || *kv == '\t') kv++;
        if (strncmp(kv, "fps=", 4) == 0) {
            /* Strict digits, bounded as we go: atoi on a long digit
             * run is UB, and fps=3junk is not fps=3. A bad value
             * keeps the previous/default fps. */
            int fps = 0;
            bool ok = kv[4] != '\0';
            for (const char *d = kv + 4; ok && *d; d++) {
                if (*d < '0' || *d > '9') ok = false;
                else if (fps < 100) fps = fps * 10 + (*d - '0');
            }
            if (ok) cfg.fps = fps < 1 ? 1 : (fps > 8 ? 8 : fps);
        } else if (strncmp(kv, "loop=", 5) == 0) {
            if (strcmp(kv + 5, "pingpong") == 0) cfg.loop = PICCO_ANIM_PINGPONG;
            else if (strcmp(kv + 5, "once") == 0) cfg.loop = PICCO_ANIM_ONCE;
            else if (strcmp(kv + 5, "loop") == 0) cfg.loop = PICCO_ANIM_LOOP;
            /* loop=<garbage> keeps the previously parsed mode */
        }
        if (!eol) break;
        p = eol + 1;
    }
    return cfg;
}

uint32_t picco_anim_frame_ms(const picco_anim_cfg_t *cfg)
{
    int fps = cfg ? cfg->fps : 2;
    if (fps < 1) fps = 1;
    if (fps > 8) fps = 8;
    uint32_t ms = 1000u / (uint32_t)fps;
    return ms < 125 ? 125 : ms;
}

int picco_anim_frame_at(int frame_count, const picco_anim_cfg_t *cfg, uint32_t elapsed_ms)
{
    if (frame_count <= 0) return -1;
    if (frame_count == 1) return 0;
    uint32_t step = elapsed_ms / picco_anim_frame_ms(cfg);
    picco_anim_loop_t loop = cfg ? cfg->loop : PICCO_ANIM_LOOP;
    if (loop == PICCO_ANIM_ONCE)
        return step >= (uint32_t)frame_count ? frame_count - 1 : (int)step;
    if (loop == PICCO_ANIM_PINGPONG) {
        uint64_t period = 2u * (uint64_t)frame_count - 2u;
        uint64_t s = step % period;
        return s < (uint64_t)frame_count ? (int)s
                                          : (int)(period - s);
    }
    return (int)(step % (uint32_t)frame_count);
}

int picco_anim_idle_pose(uint32_t tick)
{
    /* 8 beats; blink lands on beats 1 and 7 so it never feels metronomic. */
    static const uint8_t POSES[8] = {0, 1, 2, 3, 4, 5, 6, 1};
    return POSES[tick % 8];
}

picco_tile3d_t picco_tile3d_plan(int w, int h, bool pressed)
{
    picco_tile3d_t p = {0, 0, 0, 0};
    if (w <= 0 || h <= 0) return p;
    int m = w < h ? w : h;
    p.shadow_dx = pressed ? 1 : (m >= 90 ? 5 : 3);
    p.shadow_dy = pressed ? 1 : (m >= 90 ? 6 : 4);
    p.bevel = m >= 90 ? 3 : 2;
    p.inner_inset = m >= 90 ? 6 : 4;
    if (p.inner_inset * 2 >= m) p.inner_inset = m > 2 ? m / 4 : 0;
    return p;
}
