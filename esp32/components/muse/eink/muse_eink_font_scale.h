#pragma once
/* Scaling the 16 px Unifont CJK bitmaps to a font slot's pixel size.
 * Pure C; host-tested (picco/tests/test_picco_font_scale.c). The CJK
 * fallback used to ignore the slot size entirely: Chinese in the
 * 28/36/48 px reader sizes drew at 16 px in a tall line, and in the
 * 8 px pixel slot it overflowed the line. Nearest-neighbour scaling
 * keeps the 1-bit bitmaps crisp on e-paper. */
#include <stdint.h>

#define PICCO_CJK_BASE_PX 16

/* A bitmap dimension (box_w/box_h) at px: rounded, never 0 for a
 * non-empty glyph, identity at the base size. */
static inline int picco_cjk_scaled_dim(int v, int px)
{
    if (v <= 0) return 0;
    if (px <= 0) px = PICCO_CJK_BASE_PX;
    int out = (v * px + PICCO_CJK_BASE_PX / 2) / PICCO_CJK_BASE_PX;
    return out < 1 ? 1 : out;
}

/* A signed offset (bearing / yoff) at px: rounded half away from
 * zero so a scaled glyph stays centred on its advance. */
static inline int picco_cjk_scaled_offset(int v, int px)
{
    if (px <= 0) px = PICCO_CJK_BASE_PX;
    int n = v * px;
    return (n + (n >= 0 ? PICCO_CJK_BASE_PX / 2 : -PICCO_CJK_BASE_PX / 2)) /
           PICCO_CJK_BASE_PX;
}

/* Advance from lv_font's adv_w (1/16 px at the base size) to px.
 * Full-width 256 -> px, half-width 128 -> px/2. */
static inline int picco_cjk_scaled_advance(int adv_w, int px)
{
    if (adv_w <= 0) return 0;
    if (px <= 0) px = PICCO_CJK_BASE_PX;
    return (adv_w * px + 128) / 256;
}

/* Source pixel for destination index i when scaling src_n -> dst_n
 * (nearest neighbour, both >= 1). */
static inline int picco_cjk_src_index(int i, int src_n, int dst_n)
{
    if (src_n <= 1 || dst_n <= 1) return 0;
    int s = (i * src_n) / dst_n;
    return s < src_n ? s : src_n - 1;
}
