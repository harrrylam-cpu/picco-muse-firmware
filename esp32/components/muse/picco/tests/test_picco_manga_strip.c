/* Host test: cc -Wall -Wextra -Werror -I.. test_picco_manga_strip.c -o /tmp/t && /tmp/t
 * Strip decode: a manga JPEG page must render into the 48K bw1
 * bitmap from decoded row strips alone -- no 384K gray page buffer
 * (Harry 2026-12-23: PSRAM free ~135K at manga open, every page
 * ESP_ERR_NO_MEM). */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../picco_manga_strip.h"

static int ink_count(const uint8_t *bw1)
{
    int n = 0;
    for (int i = 0; i < 60 * 800; i++) {
        uint8_t b = bw1[i];
        while (b) { n += b & 1; b >>= 1; }
    }
    return n;
}

int main(void)
{
    /* 960x1600 page (2x screen), top half black, bottom white,
     * fed in 16-row strips like tjpgd MCU rows. */
    static uint8_t bw1[60 * 800];
    /* Scaled truncation crossing 1.2: unscaled passes, scaled
     * refuses — caller maps that to NOT_SUPPORTED (gray path). */
    assert(!picco_strip_refuses_landscape(1472, 1227));
    assert(picco_strip_refuses_landscape(736, 613));
    assert(!picco_strip_refuses_landscape(480, 800));
    picco_strip_t s;
    assert(picco_strip_init(&s, bw1, 960, 1600));
    uint8_t *strip = malloc(960 * 16);
    assert(strip);
    for (int top = 0; top < 1600; top += 16) {
        memset(strip, top < 800 ? 0 : 0xFF, 960 * 16);
        picco_strip_rows(&s, strip, 960, top, 16);
    }
    free(strip);
    assert(picco_strip_finish(&s));
    /* Top 400 screen rows all ink, bottom 400 none. */
    assert(ink_count(bw1) == 480 * 400);
    picco_strip_free(&s);

    /* Small page upscales and centres: 240x400 black -> dw=480
     * dh=800 exactly (aspect matches), all ink. */
    memset(bw1, 0, sizeof(bw1));
    assert(picco_strip_init(&s, bw1, 240, 400));
    uint8_t *row = malloc(240 * 8);
    assert(row);
    memset(row, 0, 240 * 8);
    for (int top = 0; top < 400; top += 8)
        picco_strip_rows(&s, row, 240, top, 8);
    free(row);
    assert(picco_strip_finish(&s));
    assert(ink_count(bw1) == 480 * 800);
    picco_strip_free(&s);

    /* Landscape spread: strip path refuses (caller falls back). */
    assert(!picco_strip_init(&s, bw1, 1600, 960));
    return 0;
}
