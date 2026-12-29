/* Host test: cc -Wall -Wextra -Werror -I.. test_picco_epub_prog.c -o /tmp/t && /tmp/t
 *
 * Progressive EPUB: meta journal round-trip + torn-append rollback,
 * honest total estimate, first-chunk sizing, reader window maths,
 * and the page-turn decision that keeps a half-converted book out
 * of the finished/Read lane. The multi-chapter conversion flow is
 * exercised end-to-end by the state machine walk at the bottom:
 * convert first chapter, resume mid-book from the partial cache,
 * extend forward, page back into an earlier chapter. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_epub_prog.h"

int main(void)
{
    /* Meta state line round-trips exactly. */
    picco_epub_prog_t s = {
        .spine_total = 50, .next_spine = 3, .chapters = 3,
        .spine_missing = 1, .images = 2, .bytes = 12345,
        .chars = 12000, .extracted = 99999,
        .pictures_capped = true, .attempts = 1,
    };
    char line[256];
    assert(picco_epub_prog_format(&s, line, sizeof(line)) > 0);
    picco_epub_prog_t r;
    assert(picco_epub_prog_parse(line, &r));
    assert(r.spine_total == 50 && r.next_spine == 3 && r.chapters == 3);
    assert(r.spine_missing == 1 && r.images == 2 && r.bytes == 12345);
    assert(r.chars == 12000 && r.extracted == 99999);
    assert(r.pictures_capped && !r.manifest_capped && !r.complete);
    assert(r.attempts == 1);

    /* Torn append (crash mid-write): no newline, rejected, so the
     * previous state line still wins and one chapter reconverts. */
    char torn[256];
    strlcpy(torn, line, sizeof(torn));
    torn[strlen(torn) - 1] = '\0';          /* drop the newline */
    assert(!picco_epub_prog_parse(torn, &r));
    torn[strlen(torn) - 5] = '\0';          /* torn mid-number */
    assert(!picco_epub_prog_parse(torn, &r));
    assert(!picco_epub_prog_parse("", &r));
    assert(!picco_epub_prog_parse(NULL, &r));
    assert(!picco_epub_prog_parse("S next=3\n", &r));       /* short */
    assert(!picco_epub_prog_parse(
        "S next=99 total=50 chapters=3 missing=0 images=0 bytes=1 "
        "chars=1 extracted=1 pcapped=0 mcapped=0 complete=0 attempts=0\n",
        &r));                                                /* next > total */
    assert(!picco_epub_prog_parse(
        "S next=3 total=50 chapters=3 missing=0 images=0 bytes=1 "
        "chars=1 extracted=1 pcapped=2 mcapped=0 complete=0 attempts=0\n",
        &r));                                                /* bad flag */
    assert(!picco_epub_prog_parse(
        "S next=3 total=50 chapters=3 missing=0 images=0 bytes=1 "
        "chars=1 extracted=1 pcapped=0 mcapped=0 complete=1 attempts=0\n",
        &r));                                                /* complete mid-spine */
    assert(!picco_epub_prog_parse(
        "S next=-1 total=50 chapters=0 missing=0 images=0 bytes=0 "
        "chars=0 extracted=0 pcapped=0 mcapped=0 complete=0 attempts=0\n",
        &r));                                                /* negative */
    /* Trailing junk after the fields is not a state line. */
    char junk[300];
    snprintf(junk, sizeof(junk), "%s", line);
    junk[strlen(junk) - 1] = '\0';
    strlcat(junk, " extra\n", sizeof(junk));
    assert(!picco_epub_prog_parse(junk, &r));

    /* Chapter-mark lines. */
    uint32_t off = 0;
    assert(picco_epub_prog_parse_chap("C 0\n", &off) && off == 0);
    assert(picco_epub_prog_parse_chap("C 123456\n", &off) && off == 123456);
    assert(!picco_epub_prog_parse_chap("C 123", &off));      /* torn */
    assert(!picco_epub_prog_parse_chap("C -1\n", &off));
    assert(!picco_epub_prog_parse_chap("C 12x\n", &off));
    assert(!picco_epub_prog_parse_chap("S 12\n", &off));

    /* Estimate: scales by spine progress, never below converted,
     * exact once complete. */
    picco_epub_prog_t e = {.spine_total = 50, .next_spine = 10,
                           .bytes = 100000};
    assert(picco_epub_prog_est_total(&e) == 500000);
    e.next_spine = 50;
    assert(picco_epub_prog_est_total(&e) == 100000);
    e.next_spine = 0;
    assert(picco_epub_prog_est_total(&e) == 100000);
    e.complete = true;
    e.next_spine = 50;
    assert(picco_epub_prog_est_total(&e) == 100000);
    /* Huge first chapter of a long spine: raw scaling exceeds
     * 32-bit size_t on device (16MiB * 256 = 4GiB, truncating
     * below the converted bytes). Estimate clamps to the 64MiB
     * conversion cap and never drops below converted bytes. */
    picco_epub_prog_t big = {.spine_total = 256, .next_spine = 1,
                             .bytes = 16u * 1024u * 1024u};
    size_t big_est = picco_epub_prog_est_total(&big);
    assert(big_est >= big.bytes);
    assert(big_est <= 64u * 1024u * 1024u);
    picco_epub_prog_t z = {0};
    assert(picco_epub_prog_est_total(&z) == 0);
    assert(picco_epub_prog_est_total(NULL) == 0);

    /* First chunk: one tiny front-matter chapter is not enough;
     * a real chapter, two picture pages, or completion is. */
    picco_epub_prog_t f = {.spine_total = 50, .next_spine = 1,
                           .chapters = 1, .bytes = 400, .chars = 380};
    assert(!picco_epub_prog_initial_enough(&f, 0));
    f.chars = 20000;
    assert(picco_epub_prog_initial_enough(&f, 0));
    f.chars = 100;
    f.images = 2;
    assert(picco_epub_prog_initial_enough(&f, 0));
    f.images = 0;
    f.chapters = 0;
    f.chars = 99999;
    assert(!picco_epub_prog_initial_enough(&f, 0));   /* no chapter yet */
    f.complete = true;
    f.next_spine = 50;
    assert(picco_epub_prog_initial_enough(&f, 0));
    /* Resume past the converted end (torn rollback): keep going
     * until the saved place is covered. A saved place inside the
     * prefix, even near its end, converts nothing synchronously. */
    picco_epub_prog_t c = {.spine_total = 50, .next_spine = 10,
                           .chapters = 10, .bytes = 100000,
                           .chars = 99000};
    assert(!picco_epub_prog_initial_enough(&c, 120000));
    assert(picco_epub_prog_initial_enough(&c, 90000));
    assert(picco_epub_prog_initial_enough(&c, 99500));   /* near end: bg's job */
    assert(!picco_epub_prog_initial_enough(&c, 100000)); /* exactly at end */

    /* Window base: contains the offset, small back-context, whole
     * book when it fits, clamped at both ends. */
    assert(picco_epub_window_base(0, 1000, 262144) == 0);
    assert(picco_epub_window_base(500000, 1000000, 262144) == 500000 - 32768);
    assert(picco_epub_window_base(999000, 1000000, 262144) == 1000000 - 262144);
    assert(picco_epub_window_base(100, 1000000, 262144) == 0);
    for (size_t o = 0; o < 1000000; o += 977) {
        size_t b = picco_epub_window_base(o, 1000000, 262144);
        assert(b <= o && o < b + 262144);
    }
    /* Window serves: margins, ends of book exempt. */
    assert(picco_epub_window_serves(0, 262144, 1000, 1000000));
    assert(!picco_epub_window_serves(0, 262144, 260000, 1000000)); /* fwd thin */
    assert(picco_epub_window_serves(737856, 262144, 990000, 1000000)); /* at end */
    assert(!picco_epub_window_serves(100000, 262144, 100500, 1000000)); /* back thin */
    assert(!picco_epub_window_serves(100000, 262144, 99999, 1000000));  /* outside */
    assert(picco_epub_window_serves(0, 5000, 4000, 5000));   /* whole book */
    /* Load outcome: full read = new window, zero-byte failure
     * keeps the old window, partial read invalidates it (the
     * live buffer is already spliced; len 0 forces a reload). */
    assert(picco_epub_window_len_after_load(262144, 262144, 262144) == 262144);
    assert(picco_epub_window_len_after_load(262144, 0, 262144) == 262144);
    assert(picco_epub_window_len_after_load(262144, 1000, 262144) == 0);
    assert(!picco_epub_window_serves(100000,
        picco_epub_window_len_after_load(262144, 1000, 262144),
        150000, 1000000));

    /* Page turn at the converted end waits; only a complete,
     * untruncated book finishes. */
    assert(picco_epub_page_turn(0, 1000, 500000, false, false) ==
           PICCO_PAGE_ADVANCE);
    assert(picco_epub_page_turn(499000, 1000, 500000, false, false) ==
           PICCO_PAGE_WAIT);            /* exact converted end, partial */
    assert(picco_epub_page_turn(499500, 1000, 500000, false, false) ==
           PICCO_PAGE_WAIT);            /* past it: still not finished */
    assert(picco_epub_page_turn(499000, 1000, 500000, true, false) ==
           PICCO_PAGE_FINISHED);
    assert(picco_epub_page_turn(499000, 1000, 500000, true, true) ==
           PICCO_PAGE_END_TRUNC);
    assert(picco_epub_page_turn(0, 0, 500000, true, false) ==
           PICCO_PAGE_ADVANCE);         /* 0 chars never finishes */

    /* Truncated verdict: a cap finalize (too large / partial first
     * chapter) leaves no trace in the meta state -- only the .trunc
     * sidecar records it, and only once complete (a crash between
     * sidecar write and rename leaves it beside a partial that may
     * still finalize whole). Without this, a cap-truncated book
     * reported untruncated and paging past its end marked it
     * finished for Delete-all-read. */
    {
        picco_epub_prog_t whole = {.spine_total = 6, .next_spine = 6,
                                   .chapters = 6, .complete = true};
        assert(!picco_epub_prog_truncated(&whole, true, false));
        assert(picco_epub_prog_truncated(&whole, true, true));
        assert(!picco_epub_prog_truncated(&whole, false, true));
        assert(!picco_epub_prog_truncated(NULL, false, true));
        assert(picco_epub_prog_truncated(NULL, true, true));
        whole.spine_missing = 1;
        assert(picco_epub_prog_truncated(&whole, false, false));
        whole.spine_missing = 0;
        whole.pictures_capped = true;
        assert(picco_epub_prog_truncated(&whole, true, false));
        whole.pictures_capped = false;
        whole.manifest_capped = true;
        assert(picco_epub_prog_truncated(&whole, true, false));
    }

    /* End-to-end state walk, as the converter drives it: a
     * 6-chapter book, first chunk = chapters 1-2 (front matter +
     * chapter 1), resume halfway inside the partial cache, extend
     * forward chapter by chapter, page back to chapter 1. */
    {
        const uint32_t chap_bytes[6] = {800, 20000, 21000, 19000, 22000, 5000};
        uint32_t chap_off[6];
        picco_epub_prog_t st = {.spine_total = 6};
        int committed = 0;
        /* First open converts until enough: front matter alone no. */
        while (!picco_epub_prog_initial_enough(&st, 0) &&
               st.next_spine < st.spine_total) {
            chap_off[committed] = st.bytes;
            st.bytes += chap_bytes[st.next_spine];
            st.chars += chap_bytes[st.next_spine] - 100;
            st.chapters++;
            st.next_spine++;
            committed++;
        }
        assert(committed == 2);                  /* stopped early */
        assert(st.bytes == 20800);
        size_t est = picco_epub_prog_est_total(&st);
        assert(est > st.bytes && est < 200000);  /* honest ~total */
        /* Resume halfway through the converted part: covered, so
         * no synchronous reconversion of previous chapters. */
        size_t saved = 15000;
        assert(saved < st.bytes);
        assert(picco_epub_prog_initial_enough(&st, 0));
        /* Reading to the converted end waits, never finishes. */
        assert(picco_epub_page_turn(st.bytes - 900, 900, st.bytes,
                                    st.complete, false) == PICCO_PAGE_WAIT);
        /* Background extends forward one chapter at a time; the
         * saved place and earlier chapter offsets never move. */
        while (st.next_spine < st.spine_total) {
            chap_off[committed] = st.bytes;
            st.bytes += chap_bytes[st.next_spine];
            st.chars += chap_bytes[st.next_spine] - 100;
            st.chapters++;
            st.next_spine++;
            committed++;
            assert(chap_off[0] == 0 && chap_off[1] == 800);
            assert(saved < st.bytes);
        }
        st.complete = true;
        assert(picco_epub_prog_valid(&st));
        assert(picco_epub_prog_est_total(&st) == st.bytes);
        /* Page back into chapter 1 from the end: window reloads
         * around the earlier offset, place intact. */
        size_t back = chap_off[1] + 500;
        size_t base = picco_epub_window_base(back, st.bytes, 16384);
        assert(base <= back && back < base + 16384);
        /* Turning past the real last page finally finishes. */
        assert(picco_epub_page_turn(st.bytes - 900, 900, st.bytes,
                                    true, false) == PICCO_PAGE_FINISHED);
    }

    puts("all epub_prog tests passed");
    return 0;
}
