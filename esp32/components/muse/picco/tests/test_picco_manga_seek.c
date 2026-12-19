#include "../picco_manga_seek.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

int main(void)
{
    /* Slider ends and middle */
    assert(picco_manga_page_for_step(0, 100) == 0);
    assert(picco_manga_page_for_step(39, 100) == 99);
    assert(picco_manga_page_for_step(20, 100) == 50);
    assert(picco_manga_page_for_step(-3, 100) == 0);
    assert(picco_manga_page_for_step(99, 100) == 99);
    assert(picco_manga_page_for_step(20, 1) == 0);
    assert(picco_manga_page_for_step(20, 0) == 0);
    /* Small chapter: every step lands in range */
    for (int s = 0; s < 40; s++) {
        int pg = picco_manga_page_for_step(s, 44);
        assert(pg >= 0 && pg < 44);
    }
    assert(picco_manga_page_for_step(39, 44) == 43);
    /* Jump 10 clamps */
    assert(picco_manga_jump(43, 10, 100) == 53);
    assert(picco_manga_jump(43, -10, 100) == 33);
    assert(picco_manga_jump(95, 10, 100) == 99);
    assert(picco_manga_jump(5, -10, 100) == 0);
    assert(picco_manga_jump(0, 10, 0) == 0);
    /* Wild inputs clamp, never overflow */
    assert(picco_manga_jump(INT_MAX, INT_MAX, 100) == 99);
    assert(picco_manga_jump(INT_MIN, INT_MIN, 100) == 0);
    assert(picco_manga_page_for_step(39, INT_MAX) == INT_MAX - 1);
    puts("manga_seek ok");
    return 0;
}
