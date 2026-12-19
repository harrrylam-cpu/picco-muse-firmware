/* Manga slider seek arithmetic (pure, host-tested). */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define PICCO_MANGA_SLIDER_STEPS 40

/* Tap step 0..39 -> page, clamped. */
static inline int picco_manga_page_for_step(int step, int count)
{
    if (count <= 1) return 0;
    if (step < 0) step = 0;
    if (step >= PICCO_MANGA_SLIDER_STEPS)
        step = PICCO_MANGA_SLIDER_STEPS - 1;
    return (int)((long long)step * (count - 1) /
                 (PICCO_MANGA_SLIDER_STEPS - 1));
}

/* Jump by delta pages (Harry: -10/+10), clamped to the chapter. */
static inline int picco_manga_jump(int page, int delta, int count)
{
    if (count <= 0) return 0;
    long long t = (long long)page + delta;   /* no int overflow */
    if (t < 0) t = 0;
    if (t >= count) t = count - 1;
    return (int)t;
}

#ifdef __cplusplus
}
#endif
