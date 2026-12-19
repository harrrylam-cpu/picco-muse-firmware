/* Host tests for picco_comics.c pure helpers. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_comics.c \
 *      ../picco_comics.c -o /tmp/t && /tmp/t
 */
#include "picco_comics.h"
#include "picco_img_scale.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    char ext[8];
    CHECK(picco_comics_img_ext("https://imgs.xkcd.com/comics/a.png",
                               ext, sizeof(ext)) && strcmp(ext, "png") == 0);
    CHECK(picco_comics_img_ext("https://imgs.xkcd.com/comics/a.JPG",
                               ext, sizeof(ext)) && strcmp(ext, "jpg") == 0);
    CHECK(picco_comics_img_ext("https://imgs.xkcd.com/comics/a.jpeg?v=2",
                               ext, sizeof(ext)) && strcmp(ext, "jpeg") == 0);
    CHECK(!picco_comics_img_ext("https://imgs.xkcd.com/comics/a.gif",
                                ext, sizeof(ext)) && ext[0] == '\0');
    CHECK(!picco_comics_img_ext("http://imgs.xkcd.com/comics/a.png",
                                ext, sizeof(ext)));
    CHECK(!picco_comics_img_ext("https://imgs.xkcd.com/comics/a",
                                ext, sizeof(ext)));
    CHECK(!picco_comics_img_ext("https://imgs.xkcd.com/a.png/comic",
                                ext, sizeof(ext)));
    CHECK(!picco_comics_img_ext(NULL, ext, sizeof(ext)));
    CHECK(picco_comics_img_ext("https://imgs.xkcd.com/comics/a.png#frag",
                               ext, sizeof(ext)) && strcmp(ext, "png") == 0);
    CHECK(!picco_comics_img_ext("https:///comics/a.png", ext, sizeof(ext)));
    CHECK(!picco_comics_img_ext("https://imgs.xkcd.com/co mics/a.png",
                                ext, sizeof(ext)));
    CHECK(!picco_comics_img_ext("https://imgs.xkcd.com/comics/a.png\"x",
                                ext, sizeof(ext)));
    /* Uppercase scheme is still https, not an unshowable format;
     * userinfo disguising the real host is refused. */
    CHECK(picco_comics_img_ext("HTTPS://imgs.xkcd.com/comics/a.png",
                               ext, sizeof(ext)) && strcmp(ext, "png") == 0);
    CHECK(!picco_comics_img_ext("https://imgs.xkcd.com@evil.example/a.png",
                                ext, sizeof(ext)));
    {
        char buf[8];
        picco_comics_copy_utf8(buf, sizeof(buf), "caf\xc3\xa9x");
        CHECK(strcmp(buf, "caf\xc3\xa9x") == 0);
        picco_comics_copy_utf8(buf, 5, "caf\xc3\xa9x");  /* split e-acute */
        CHECK(strcmp(buf, "caf") == 0);
        picco_comics_copy_utf8(buf, 6, "caf\xc3\xa9x");  /* whole e-acute */
        CHECK(strcmp(buf, "caf\xc3\xa9") == 0);
        picco_comics_copy_utf8(buf, sizeof(buf), NULL);
        CHECK(buf[0] == '\0');
        picco_comics_copy_utf8(buf, 1, "abc");
        CHECK(buf[0] == '\0');
        /* BOM from a Windows-written sidecar is not title text. */
        picco_comics_copy_utf8(buf, sizeof(buf), "\xef\xbb\xbfHi");
        CHECK(strcmp(buf, "Hi") == 0);
    }

    int num = 0;
    bool is_image = false;
    CHECK(picco_comics_cache_name("3338.png", &num, &is_image) &&
          num == 3338 && is_image);
    CHECK(picco_comics_cache_name("404.json", &num, &is_image) &&
          num == 404 && !is_image);
    CHECK(picco_comics_cache_name("123.bad", &num, &is_image) &&
          num == 123 && !is_image);
    CHECK(picco_comics_cache_name("1.jpg", &num, &is_image) && num == 1);
    CHECK(!picco_comics_cache_name("3338.png.part", &num, &is_image));
    CHECK(!picco_comics_cache_name("0.png", &num, &is_image));
    CHECK(!picco_comics_cache_name("-5.png", &num, &is_image));
    CHECK(!picco_comics_cache_name("abc.png", &num, &is_image));
    CHECK(!picco_comics_cache_name("3338.gif", &num, &is_image));
    CHECK(!picco_comics_cache_name("3338", &num, &is_image));
    CHECK(!picco_comics_cache_name("", &num, &is_image));
    /* Leading zeros never match the canonical probe/delete names. */
    CHECK(!picco_comics_cache_name("03338.png", &num, &is_image));
    CHECK(!picco_comics_cache_name("01.json", &num, &is_image));

    /* Tri-state render: only UNDECODABLE may be negative-cached, so
     * the three outcomes must stay distinct (OOM/short-read retry). */
    CHECK(PICCO_COMIC_RENDER_OK != PICCO_COMIC_RENDER_UNDECODABLE);
    CHECK(PICCO_COMIC_RENDER_OK != PICCO_COMIC_RENDER_TRANSIENT);
    CHECK(PICCO_COMIC_RENDER_UNDECODABLE != PICCO_COMIC_RENDER_TRANSIENT);

    /* Decode scale: normal xkcd stays full-size; wide/tall strips
     * are capped so the gray buffer cannot OOM ("didn't decode"). */
    CHECK(picco_img_scale_factor(740, 320, 480, 480) == 1);
    CHECK(picco_img_scale_factor(1500, 1200, 480, 480) == 2);
    {
        int f = picco_img_scale_factor(6000, 800, 480, 480);
        CHECK(f >= 3);
        CHECK((6000 / f) * (800 / f) <= 1500000);
        CHECK(6000 / f <= 1920);
    }
    {
        int f = picco_img_scale_factor(740, 6000, 480, 480);
        CHECK((740 / f) * (6000 / f) <= 1500000);
        CHECK(6000 / f <= 3840);
    }
    CHECK(picco_img_scale_factor(0, 100, 480, 480) == 1);
    CHECK(picco_img_scale_factor(100, 100, 480, 480) == 1);

    /* SMBC synced names: date-prefixed, slug, image/sidecar only. */
    {
        bool img = false;
        int y = 0, mo = 0, d = 0;
        CHECK(picco_comics_smbc_name("20261217-brain.png", &img, &y, &mo, &d));
        CHECK(img && y == 2026 && mo == 12 && d == 17);
        CHECK(picco_comics_smbc_name("20261217-brain-2.txt", &img, NULL, NULL, NULL));
        CHECK(!img);
        CHECK(picco_comics_smbc_name("20261216-a_b.jpg", &img, NULL, NULL, NULL) && img);
        CHECK(!picco_comics_smbc_name("20261217-brain.webp", &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name("20261217-brain.png.part", &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name("20261317-brain.png", &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name("brain.png", &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name("20261217-.png", &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name("20261217-Brain.png", &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name(NULL, &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name("2026", &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name("20260230-brain.png", &img, NULL, NULL, NULL));
        /* Exactly one dot: dotted stems double-count a strip. */
        CHECK(!picco_comics_smbc_name("20261217-brain.v2.png", &img, NULL, NULL, NULL));
        CHECK(!picco_comics_smbc_name("20261217-brain.png.txt", &img, NULL, NULL, NULL));
        CHECK(picco_comics_smbc_name("20280229-brain.png", &img, NULL, NULL, NULL));
        /* String sort = chronological (newest-first listing relies on it). */
        CHECK(strcmp("20261217-b.png", "20261216-z.png") > 0);
    }


    /* Same SMBC stem under two extensions = one strip. */
    CHECK(picco_comics_smbc_same_stem("20261217-brain.png",
                                      "20261217-brain.jpg"));
    CHECK(picco_comics_smbc_same_stem("20261217-brain.jpeg",
                                      "20261217-brain.txt"));
    CHECK(!picco_comics_smbc_same_stem("20261217-brain.png",
                                       "20261217-brains.png"));
    CHECK(!picco_comics_smbc_same_stem("20261217-brain.png",
                                       "20261218-brain.png"));
    CHECK(!picco_comics_smbc_same_stem("20261217-brain.png", NULL));
    CHECK(!picco_comics_smbc_same_stem("brain.png", "brain.jpg"));

    /* Control bytes in titles/alt: CR/DEL drop, others space,
     * newline (alt wrapping) stays. */
    {
        char buf[32];
        picco_comics_copy_utf8(buf, sizeof(buf), "a\rb\tc\x7f d\ne");
        CHECK(strcmp(buf, "ab c d\ne") == 0);
    }

    /* Prefetch follows the scroll direction, skips #404, and
     * never speculates past the known latest. */
    CHECK(picco_comics_prefetch_num(3000, 1, 3338) == 2999);
    CHECK(picco_comics_prefetch_num(3000, -1, 3338) == 3001);
    CHECK(picco_comics_prefetch_num(3338, -1, 3338) == 0);
    CHECK(picco_comics_prefetch_num(3338, -1, 0) == 0);
    CHECK(picco_comics_prefetch_num(405, 1, 3338) == 403);
    CHECK(picco_comics_prefetch_num(403, -1, 3338) == 405);
    CHECK(picco_comics_prefetch_num(1, 1, 3338) == 0);
    CHECK(picco_comics_prefetch_num(0, 1, 3338) == 0);

    /* Neighbour steps skip #404 both ways (turns/auto-skip). */
    CHECK(picco_comics_neighbor_num(405, 1) == 403);
    CHECK(picco_comics_neighbor_num(403, -1) == 405);
    CHECK(picco_comics_neighbor_num(404, 1) == 403);
    CHECK(picco_comics_neighbor_num(404, -1) == 405);
    CHECK(picco_comics_neighbor_num(2, 1) == 1);
    CHECK(picco_comics_neighbor_num(1, 1) == 0);
    CHECK(picco_comics_neighbor_num(0, -1) == 0);

    /* Invalid UTF-8 in a torn sidecar: one '?' per bad byte,
     * valid sequences (incl. CJK/emoji) pass through whole. */
    {
        char buf[32];
        picco_comics_copy_utf8(buf, sizeof(buf), "a\xff""b\xc3(");
        CHECK(strcmp(buf, "a?b?(") == 0);
        picco_comics_copy_utf8(buf, sizeof(buf), "\xe4\xb8\xad\xf0\x9f\x98\x80");
        CHECK(strcmp(buf, "\xe4\xb8\xad\xf0\x9f\x98\x80") == 0);
        picco_comics_copy_utf8(buf, sizeof(buf), "\xc0\x80"); /* overlong */
        CHECK(strcmp(buf, "??") == 0);
        picco_comics_copy_utf8(buf, sizeof(buf), "\xed\xa0\x80"); /* surrogate */
        CHECK(strcmp(buf, "???") == 0);
        picco_comics_copy_utf8(buf, sizeof(buf), "ok\xe4\xb8"); /* torn tail */
        CHECK(strcmp(buf, "ok") == 0);
    }

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("all comics tests passed\n");
    return 0;
}
