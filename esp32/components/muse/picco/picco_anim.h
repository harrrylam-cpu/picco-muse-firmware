/* Dash animation packs on the SD card + idle-animation timing.
 * Pure logic, host-tested (tests/test_picco_anim.c).
 *
 * A pack is /sdcard/dash-anim/<pack>/NNN.png frames (000.png, 001.png,
 * ... any zero-padded or plain number works) plus an optional
 * pack.txt with lines like:
 *   fps=2        frames per second, clamped 1..8 (e-ink friendly)
 *   loop=pingpong   loop | pingpong | once   (default loop)
 * Frames stream one at a time; nothing here touches the filesystem. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_ANIM_DIR "/sdcard/dash-anim"
#define PICCO_ANIM_MAX_PACKS 12
#define PICCO_ANIM_MAX_FRAMES 240
#define PICCO_ANIM_NAME_MAX 32

typedef enum { PICCO_ANIM_LOOP = 0, PICCO_ANIM_PINGPONG, PICCO_ANIM_ONCE } picco_anim_loop_t;

typedef struct {
    int fps;                 /* 1..8 */
    picco_anim_loop_t loop;
} picco_anim_cfg_t;

/* A pack folder name is safe to join into a path: no separators, no
 * dotfiles, bounded length, printable. */
bool picco_anim_pack_name_ok(const char *name);

/* "007.png" / "7.PNG" -> 7. Anything else -> -1. */
int picco_anim_frame_number(const char *filename);

/* Insert frame number n into sorted frames[0..*count), deduped,
 * capped at cap. Returns false when full or duplicate. */
bool picco_anim_frames_insert(int *frames, int *count, int cap, int n);

/* Parse pack.txt contents over defaults (fps 2, loop). Unknown lines
 * ignored; values clamped. */
picco_anim_cfg_t picco_anim_parse_cfg(const char *text);

/* Frame index to show elapsed_ms into the animation. frame_count<=0
 * -> -1. Pingpong never repeats the end frames back-to-back. */
int picco_anim_frame_at(int frame_count, const picco_anim_cfg_t *cfg, uint32_t elapsed_ms);

/* Milliseconds until the frame changes (for the UI tick), >= 125. */
uint32_t picco_anim_frame_ms(const picco_anim_cfg_t *cfg);

/* Longer vector idle: an 8-beat pose cycle (bob, blink, wave, hop,
 * look, sparkle, settle, blink). Returns pose 0..7 for a tick count. */
int picco_anim_idle_pose(uint32_t tick);

/* 3D tile shading plan: shadow offset + bevel widths for a tile of
 * w x h, pressed or not. Pure so layout tests can pin it. */
typedef struct { int shadow_dx, shadow_dy, bevel, inner_inset; } picco_tile3d_t;
picco_tile3d_t picco_tile3d_plan(int w, int h, bool pressed);

#ifdef __cplusplus
}
#endif
