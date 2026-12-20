/*
 * BOOX Picco — decode downscale factor for big images. Pure, header
 * only, host-testable (tests/test_picco_comics.c includes it).
 *
 * The old rule only downscaled while BOTH dimensions stayed above
 * the target, so a wide-but-short comic (6000x800) or a tall strip
 * decoded at full size: a multi-MB gray buffer that could OOM in
 * PSRAM and report "didn't decode" after ages. The area/dimension
 * caps below bound the decode buffer (~1.5 MB) whatever the shape;
 * the fit-to-page step downscales the rest.
 */
#pragma once

static inline int picco_img_scale_factor(int w, int h, int min_w, int min_h)
{
    if (w <= 0 || h <= 0) return 1;
    if (min_w < 1) min_w = 1;   /* degenerate mins made quality always
                                 * true and shrank tiny images to 1x1 */
    if (min_h < 1) min_h = 1;
    int f = 1;
    while (f < 64) {
        int ow = w / f, oh = h / f;
        if (ow < 1) ow = 1;
        if (oh < 1) oh = 1;
        bool quality = w / (f + 1) >= min_w && h / (f + 1) >= min_h;
        bool too_big = (long long)ow * oh > 1500000LL || ow > 1920 || oh > 3840;
        if (!quality && !too_big) break;
        if (w / (f + 1) < 1 || h / (f + 1) < 1) break;
        f++;
    }
    return f;
}
