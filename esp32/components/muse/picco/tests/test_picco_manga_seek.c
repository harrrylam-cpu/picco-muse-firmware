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
    /* Sibling chapters share a parent; Fav/Recent neighbours don't */
    assert(picco_manga_same_parent("/sdcard/manga/Gantz/Ch 1",
                                   "/sdcard/manga/Gantz/Ch 2"));
    assert(picco_manga_same_parent("/sdcard/manga/Gantz/Ch 1",
                                   "/sdcard/manga/Gantz/Ch 2.cbz"));
    assert(!picco_manga_same_parent("/sdcard/manga/Gantz/Ch 1",
                                    "/sdcard/manga/Berserk/Ch 2"));
    assert(!picco_manga_same_parent("/sdcard/manga/Gantz",
                                    "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_same_parent(NULL, "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_same_parent("Ch 1", "Ch 2"));
    /* Shelf-level chapters of different series are not siblings */
    assert(!picco_manga_same_parent("/sdcard/manga/Gantz Ch 1.cbz",
                                    "/sdcard/manga/Berserk Ch 1.cbz"));
    assert(picco_manga_same_parent("/sdcard/manga/Gantz/Ch 1/",
                                   "/sdcard/manga/Gantz/Ch 2/"));
    /* Zoom key: series folder, shelf-level chapter, no prefix bleed */
    assert(picco_manga_zoom_key_matches("/sdcard/manga/Gantz",
                                        "/sdcard/manga/Gantz/Ch 1"));
    assert(picco_manga_zoom_key_matches("/sdcard/manga/Ch 1",
                                        "/sdcard/manga/Ch 1"));
    assert(!picco_manga_zoom_key_matches("/sdcard/manga/Gantz",
                                         "/sdcard/manga/Gantz2/Ch 1"));
    assert(!picco_manga_zoom_key_matches("", "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_zoom_key_matches(NULL, "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_zoom_key_matches("/sdcard/manga",
                                         "/sdcard/manga/Gantz/Ch 1"));
    assert(!picco_manga_zoom_key_matches("/sdcard",
                                         "/sdcard/manga/Gantz/Ch 1"));
    assert(picco_manga_zoom_key_matches("/sdcard/manga/Gantz/",
                                        "/sdcard/manga/Gantz/Ch 1"));
    /* Percent: first page is not 0%, last is 100%, wild clamps */
    assert(picco_manga_pct(0, 44) == 2);
    assert(picco_manga_pct(0, 1000) == 1);
    assert(picco_manga_pct(43, 44) == 100);
    assert(picco_manga_pct(0, 1) == 100);
    assert(picco_manga_pct(0, 0) == 0);
    assert(picco_manga_pct(-5, 44) == 2);
    assert(picco_manga_pct(9999, 44) == 100);
    assert(picco_manga_pct(INT_MAX, INT_MAX) == 100);
    /* Resume vs a shrunken chapter: opening while sync is partial
     * (saved page past the pages present) must clamp the display
     * but preserve the stored place, not persist the clamp over
     * it -- same wipe the book reader had (aeafec8). */
    {
        bool preserve = false;
        assert(picco_manga_resume_page(40, 12, &preserve) == 11);
        assert(preserve);
        /* Normal resume: exact page, nothing to preserve. */
        preserve = true;
        assert(picco_manga_resume_page(40, 44, &preserve) == 40);
        assert(!preserve);
        /* Saved on the real last page: finished, not preserved. */
        preserve = true;
        assert(picco_manga_resume_page(43, 44, &preserve) == 43);
        assert(!preserve);
        /* Absent/corrupt saved place and empty chapter. */
        preserve = true;
        assert(picco_manga_resume_page(0, 44, &preserve) == 0);
        assert(!preserve);
        assert(picco_manga_resume_page(-3, 44, &preserve) == 0);
        assert(!preserve);
        assert(picco_manga_resume_page(40, 0, &preserve) == 0);
        assert(!preserve);
        assert(picco_manga_resume_page(40, 12, NULL) == 11);
    }
    /* Zoom render failure: only drop+forget the per-series zoom
     * when the fit retry actually renders (zoom was the problem).
     * One corrupt page failing both must keep Harry's zoom. */
    assert(picco_manga_zoom_drop_on_fit(true, true));
    assert(!picco_manga_zoom_drop_on_fit(true, false));
    assert(!picco_manga_zoom_drop_on_fit(false, true));
    assert(!picco_manga_zoom_drop_on_fit(false, false));
    puts("manga_seek ok");
    return 0;
}
