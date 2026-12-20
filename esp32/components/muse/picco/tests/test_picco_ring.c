#include "../picco_ring.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    char buf[8] = {0}, out[16];
    size_t head = 0, fill = 0;
    picco_ring_put(buf, 8, &head, &fill, "abc", 3);
    assert(head == 3 && fill == 3);
    assert(picco_ring_get(buf, 8, head, fill, out, sizeof(out)) == 3);
    assert(strcmp(out, "abc") == 0);
    /* Wrap: newest 8 of abcdefghij. */
    picco_ring_put(buf, 8, &head, &fill, "defghij", 7);
    assert(fill == 8);
    picco_ring_get(buf, 8, head, fill, out, sizeof(out));
    assert(strcmp(out, "cdefghij") == 0);
    /* Tail only: newest 5. */
    picco_ring_get(buf, 8, head, 5, out, sizeof(out));
    assert(strcmp(out, "fghij") == 0);
    /* Out cap truncates to the newest bytes that fit. */
    char small[4];
    assert(picco_ring_get(buf, 8, head, fill, small, sizeof(small)) == 3);
    assert(strcmp(small, "hij") == 0);
    /* One write longer than the ring keeps its tail. */
    head = fill = 0;
    picco_ring_put(buf, 8, &head, &fill, "0123456789ABC", 13);
    assert(fill == 8);
    picco_ring_get(buf, 8, head, fill, out, sizeof(out));
    assert(strcmp(out, "56789ABC") == 0);
    /* Exactly ring-sized, then one more byte. */
    picco_ring_put(buf, 8, &head, &fill, "Z", 1);
    picco_ring_get(buf, 8, head, fill, out, sizeof(out));
    assert(strcmp(out, "6789ABCZ") == 0);
    /* Corrupt metadata is clamped, never out of bounds. */
    picco_ring_get(buf, 8, 999, 999, out, sizeof(out));
    assert(strlen(out) == 8);
    assert(picco_ring_get(buf, 8, 0, 8, out, 0) == 0);
    assert(picco_ring_get(NULL, 8, 0, 8, out, sizeof(out)) == 0);
    picco_ring_put(NULL, 8, &head, &fill, "x", 1);
    picco_ring_put(buf, 0, &head, &fill, "x", 1);
    puts("ring ok");
    return 0;
}
