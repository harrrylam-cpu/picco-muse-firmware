#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_glasses.h"

int main(void)
{
    /* Brightness doc vector sum: FA 00 00 0E 01 01 0E 08 00 00 01 05 01 26 */
    uint8_t doc[] = {0xFA,0,0,0x0E,1,1,0x0E,8,0,0,1,5,1,0x26};
    assert(picco_gm_frame_valid(doc, sizeof(doc)));
    doc[11] ^= 1;
    assert(!picco_gm_frame_valid(doc, sizeof(doc)));

    uint8_t payload[256], logical[1024], frame[512];
    size_t pl = picco_gm_text_payload(1, 20, 40, 560, 270,
                                      "dash here, Harry!", payload,
                                      sizeof(payload));
    assert(pl == 11 + 17);
    assert(payload[5] == 0x02 && payload[6] == 0x30); /* w=560 BE */
    size_t n = picco_gm_build_app(7, PICCO_GM_CH_TEXT, payload, pl,
                                  logical, sizeof(logical));
    assert(n == 19 + pl);
    assert(logical[0] == 0xFA && logical[4] == 7 &&
           logical[5] == 0x0F && logical[6] == 0x28);
    assert(logical[7] == 0x07 && logical[11] == 0 && logical[12] == 2);
    assert(logical[13] == 0x01 && logical[16] == pl);
    assert(picco_gm_frame_valid(logical, n));

    /* Fragment at 20-byte BLE writes, reassemble body. */
    int frames = picco_gm_frame_count(n, 20);
    assert(frames > 1);
    uint8_t body[1024]; size_t bl = 0;
    for (int i = 0; i < frames; i++) {
        size_t fl = picco_gm_frame_at(logical, n, 20, i, frame,
                                      sizeof(frame));
        assert(fl <= 20 && picco_gm_frame_valid(frame, fl));
        memcpy(body + bl, frame + 7, fl - 9);
        bl += fl - 9;
    }
    assert(bl == n - 9 && memcmp(body, logical + 7, bl) == 0);
    assert(picco_gm_frame_at(logical, n, 20, frames, frame,
                             sizeof(frame)) == 0);

    pl = picco_gm_clear_payload(payload, sizeof(payload));
    n = picco_gm_build_app(8, PICCO_GM_CH_CLEAR, payload, pl,
                           logical, sizeof(logical));
    assert(n == 20 && picco_gm_frame_valid(logical, n));

    /* Share receiver: chunked link, validation. */
    picco_share_rx_t rx; picco_share_rx_init(&rx);
    const char *a = "https://maps.app.goo.gl/abc";
    assert(!picco_share_rx_feed(&rx, (const uint8_t *)a, strlen(a)));
    assert(picco_share_rx_feed(&rx, (const uint8_t *)"123\n", 4));
    assert(picco_share_valid(rx.buf));
    assert(picco_share_valid("Richmond Centre, BC"));
    assert(!picco_share_valid("https://evil.example/x"));
    assert(!picco_share_valid("javascript:alert(1)"));
    /* Host allowlist is parsed, not substring-matched. */
    assert(!picco_share_valid("https://evil.example/google.x"));
    assert(!picco_share_valid("https://evil.example/?q=maps.app.goo.gl"));
    assert(!picco_share_valid("https://google.evil.example/"));
    assert(!picco_share_valid("https://evilgoogle.com/"));
    assert(!picco_share_valid("https://google.com.evil.example/"));
    assert(!picco_share_valid("https://user@google.com@evil.example/"));
    assert(!picco_share_valid("https://google.com:443@evil.example/"));
    assert(picco_share_valid("https://www.google.com/maps"));
    assert(picco_share_valid("https://google.ca/maps"));
    assert(picco_share_valid("https://maps.google.co.uk/maps"));
    assert(picco_share_valid("https://goo.gl/maps/abc"));
    /* Partial line, then reset: next sender starts clean. */
    picco_share_rx_init(&rx);
    assert(!picco_share_rx_feed(&rx, (const uint8_t *)"junk", 4));
    picco_share_rx_init(&rx);
    assert(picco_share_rx_feed(&rx, (const uint8_t *)"Home\n", 5));
    assert(strcmp(rx.buf, "Home") == 0);
    assert(!picco_share_valid("x"));
    picco_share_rx_init(&rx);
    uint8_t big[600]; memset(big, 'a', sizeof(big));
    picco_share_rx_feed(&rx, big, sizeof(big));
    assert(rx.overflow && !picco_share_valid(rx.buf));

    printf("picco_glasses OK\n");
    return 0;
}
