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

    /* Feed auto-skip past an unshowable strip: step in the scroll
     * direction, at most twice, never off either end of the feed. */
    CHECK(picco_comics_feed_skip_target(3, 1, 20, 0) == 4);
    CHECK(picco_comics_feed_skip_target(3, -1, 20, 0) == 2);
    CHECK(picco_comics_feed_skip_target(0, -1, 20, 0) == -1);
    CHECK(picco_comics_feed_skip_target(19, 1, 20, 0) == -1);
    CHECK(picco_comics_feed_skip_target(3, 1, 20, 2) == -1);
    CHECK(picco_comics_feed_skip_target(3, 1, 0, 1) == 4);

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

    /* Feed sources: table + parser against live-verified shapes
     * (ComicCaster GoComics, Explosm, Oatmeal RSS 1.0, WordPress,
     * Wix), checked 2026-12-20. */
    CHECK(PICCO_COMIC_FEED_COUNT == 7);
    CHECK(strcmp(picco_comics_source_name(0), "xkcd") == 0);
    CHECK(strcmp(picco_comics_source_name(1), "SMBC") == 0);
    CHECK(strcmp(picco_comics_source_name(3), "Calvin") == 0);
    CHECK(strcmp(picco_comics_source_name(8), "Extra Fab") == 0);
    for (int i = 0; i < PICCO_COMIC_FEED_COUNT; i++) {
        CHECK(strncmp(picco_comics_feed_url(i), "https://", 8) == 0);
        CHECK(picco_comics_feed_slug(i)[0] != '\0');
    }
    {
        static const char calvin[] =
            "<rss><channel><title>Calvin and Hobbes</title>"
            "<item><title>Calvin and Hobbes - 2026-12-20</title>"
            "<link>https://www.gocomics.com/calvinandhobbes/2026/12/20</link>"
            "<description>&lt;img src=&quot;https://featureassets.gocomics.com/assets/1a021d00ca55013fd555005056a9545d?optimizer=image&amp;width=2800&amp;quality=85&quot;&gt;</description>"
            "<pubDate>Sun, 20 Dec 2026 00:00:00 +0000</pubDate></item>"
            "<item><title>Calvin and Hobbes - 2026-12-19</title>"
            "<link>https://www.gocomics.com/calvinandhobbes/2026/12/19</link>"
            "<enclosure url=\"https://featureassets.gocomics.com/assets/abc?width=2800\"/>"
            "<pubDate>Sat, 19 Dec 2026 00:00:00 +0000</pubDate></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[4];
        int n = picco_comics_feed_parse(calvin, items, 4);
        CHECK(n == 2);
        CHECK(items[0].year == 2026 && items[0].month == 12 &&
              items[0].day == 20);
        CHECK(strstr(items[0].img, "featureassets.gocomics.com") != NULL);
        CHECK(strstr(items[0].img, "width=1200") != NULL); /* shrunk */
        CHECK(strstr(items[1].img, "width=1200") != NULL);
    }
    {
        static const char explosm[] =
            "<rss><channel><item>"
            "<title><![CDATA[Comic for 2026.12.18 - Wise Men 2]]></title>"
            "<link>https://explosm.net/comics/wise-men-2</link>"
            "<pubDate>Fri, 18 Dec 2026 00:00:00 +0000</pubDate>"
            "</item></channel></rss>";
        picco_comic_feed_item_t items[2];
        int n = picco_comics_feed_parse(explosm, items, 2);
        CHECK(n == 1);
        CHECK(strcmp(items[0].title, "Wise Men 2") == 0);
        CHECK(items[0].img[0] == '\0');  /* page og:image instead */
        CHECK(items[0].day == 18);
    }
    {
        static const char oatmeal[] =
            "<rdf:RDF><channel><title>The Oatmeal</title></channel>"
            "<item rdf:about=\"http://theoatmeal.com/comics/oracle_scars\">"
            "<title>Scars</title>"
            "<link>http://theoatmeal.com/comics/oracle_scars</link>"
            "<description>&lt;img src=\"https://s3.amazonaws.com/theoatmeal-img/thumbnails/oracle_scars_big.png\" width=\"600\"&gt;</description>"
            "<dc:date>2026-07-10T00:00:00Z</dc:date></item></rdf:RDF>";
        picco_comic_feed_item_t items[2];
        int n = picco_comics_feed_parse(oatmeal, items, 2);
        CHECK(n == 1);
        CHECK(strncmp(items[0].link, "https://", 8) == 0); /* upgraded */
        CHECK(strstr(items[0].img, "oracle_scars_big.png") != NULL);
        CHECK(items[0].month == 7 && items[0].day == 10);
    }
    {
        static const char pdl[] =
            "<rss><channel><item><title>Something Crazy</title>"
            "<link>https://poorlydrawnlines.com/comic/something-crazy/</link>"
            "<pubDate>Wed, 09 Dec 2026 00:00:00 +0000</pubDate>"
            "<content:encoded><![CDATA[<p><img src=\"https://poorlydrawnlines.com/wp-content/uploads/2026/12/crazy.jpg\"/></p>]]></content:encoded>"
            "</item>"
            "<item><title>Something Crazy</title>"
            "<link>https://poorlydrawnlines.com/comic/something-crazy/</link>"
            "</item></channel></rss>";
        picco_comic_feed_item_t items[4];
        int n = picco_comics_feed_parse(pdl, items, 4);
        CHECK(n == 1);   /* duplicate link dropped */
        CHECK(strstr(items[0].img, "crazy.jpg") != NULL);
    }
    {
        /* Atom (Wix blog-feed shape) + junk image rejection. */
        static const char wix[] =
            "<feed><entry><title>87648</title>"
            "<link rel=\"self\" href=\"https://www.extrafabulouscomics.com/blog-feed.xml\"/>"
            "<link href=\"https://www.extrafabulouscomics.com/87648\"/>"
            "<published>2025-09-04T00:00:00Z</published>"
            "<content>&lt;img src=&quot;https://static.wixstatic.com/media/logo.png&quot;&gt;</content>"
            "</entry></feed>";
        picco_comic_feed_item_t items[2];
        int n = picco_comics_feed_parse(wix, items, 2);
        CHECK(n == 1);
        CHECK(strcmp(items[0].link,
                     "https://www.extrafabulouscomics.com/87648") == 0);
        CHECK(items[0].img[0] == '\0');  /* logo is not the strip */
        CHECK(items[0].year == 2025);
    }
    {
        char url[320];
        CHECK(picco_comics_og_image(
            "<meta property=\"og:image\" content=\"https://files.explosm.net/comics/Rob/wisemen.png\">",
            url, sizeof(url)));
        CHECK(strstr(url, "wisemen.png") != NULL);
        CHECK(picco_comics_og_image(
            "<meta content=\"https://static.wixstatic.com/media/904535_x~mv2.png/v1/fill/w_980,h_980,enc_avif,quality_auto/x.png\" property=\"og:image\">",
            url, sizeof(url)));
        CHECK(strstr(url, "enc_avif") == NULL);   /* AVIF dropped */
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" src=\"http://files.explosm.net/comics/a.jpg\">",
            url, sizeof(url)));
        CHECK(strncmp(url, "https://", 8) == 0);
        CHECK(!picco_comics_og_image("<html>no image</html>",
                                     url, sizeof(url)));
        CHECK(!picco_comics_og_image(NULL, url, sizeof(url)));
    }
    /* .bad reasons must survive read_bad's legacy-poison purge:
     * a fresh "didn't decode" verdict is stored canonically, or
     * the negative cache erases itself and every revisit
     * re-downloads/re-decodes the same undecodable strip. */
    CHECK(strcmp(picco_comics_bad_reason("This comic didn't decode"),
                 "Image format the Picco can't show") == 0);
    CHECK(strcmp(picco_comics_bad_reason("decode failed"),
                 "Image format the Picco can't show") == 0);
    CHECK(strcmp(picco_comics_bad_reason(NULL),
                 "Image format the Picco can't show") == 0);
    CHECK(strcmp(picco_comics_bad_reason(""),
                 "Image format the Picco can't show") == 0);
    CHECK(strcmp(picco_comics_bad_reason("Image too large to show"),
                 "Image too large to show") == 0);
    {
        /* Padded CDATA titles collapse like plain text; invalid
         * numeric entities stay literal instead of embedding a
         * NUL that truncates the rest of the title. */
        static const char padded[] =
            "<rss><channel>"
            "<item><title><![CDATA[\n  Hello\n   World  \n]]></title>"
            "<link>https://example.com/a</link></item>"
            "<item><title>Before &#0; After &#xZZ; End</title>"
            "<link>https://example.com/b</link></item>"
            "<item><title>Tom &amp; Jerry &#8212; pals</title>"
            "<link>https://example.com/c</link></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[4];
        int n = picco_comics_feed_parse(padded, items, 4);
        CHECK(n == 3);
        CHECK(strcmp(items[0].title, "Hello World") == 0);
        CHECK(strcmp(items[1].title,
                     "Before &#0; After &#xZZ; End") == 0);
        CHECK(strcmp(items[2].title,
                     "Tom & Jerry \xe2\x80\x94 pals") == 0);
    }
    {   /* Feb 30 is undated, never a cache stem that vanishes */
        const char *bad =
            "<rss><channel><item><title>X</title>"
            "<link>https://example.com/x</link>"
            "<pubDate>2026-02-30T00:00:00Z</pubDate></item>"
            "<item><title>Y</title>"
            "<link>https://example.com/y</link>"
            "<pubDate>Sun, 30 Feb 2026 00:00:00 GMT</pubDate></item>"
            "<item><title>Z</title>"
            "<link>https://example.com/z</link>"
            "<pubDate>2024-02-29T00:00:00Z</pubDate></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[4];
        CHECK(picco_comics_feed_parse(bad, items, 4) == 3);
        CHECK(items[0].year == 0 && items[1].year == 0);
        CHECK(items[2].year == 2024 && items[2].day == 29);
    }
    CHECK(picco_comics_feed_parse("", NULL, 0) == 0);
    CHECK(picco_comics_feed_parse(NULL, NULL, 4) == 0);
    {   /* Undated strips cache under the 21000101 sentinel stem
         * (sorts/prunes as newest); offline it must show no date,
         * not (2100-01-01). Real cached dates pass through. */
        int y = -1, m = -1, d = -1;
        picco_comics_feed_cache_date("21000101-deadbeef.jpg",
                                     &y, &m, &d);
        CHECK(y == 0 && m == 0 && d == 0);
        picco_comics_feed_cache_date("20261220-0123abcd.png",
                                     &y, &m, &d);
        CHECK(y == 2026 && m == 12 && d == 20);
        picco_comics_feed_cache_date("garbage.jpg", &y, &m, &d);
        CHECK(y == 0 && m == 0 && d == 0);
        picco_comics_feed_cache_date(NULL, &y, &m, &d);
        CHECK(y == 0 && m == 0 && d == 0);
    }

    /* Manifest merge + stem identity. */
    {
        char fresh[3][32] = {"20261222-aaaaaaaa","20261222-bbbbbbbb","21000101-cccccccc"};
        char old[3][32] = {"20261222-bbbbbbbb","20261220-dddddddd","20261222-aaaaaaaa"};
        char out[4][32];
        int n = picco_comics_manifest_merge(out, 4, fresh, 3, old, 3);
        CHECK(n == 4);
        CHECK(strcmp(out[0], fresh[0]) == 0 && strcmp(out[2], fresh[2]) == 0);
        CHECK(strcmp(out[3], "20261220-dddddddd") == 0); /* archive kept, undated stays mid */
        picco_comic_feed_item_t a = {0}, b = {0};
        a.year = b.year = 2026; a.month = b.month = 12; a.day = b.day = 22;
        strcpy(a.title, "Same"); strcpy(b.title, "Same");
        strcpy(a.img, "https://x/1.jpg"); strcpy(b.img, "https://x/2.jpg");
        char sa[32], sb[32];
        picco_comics_feed_stem(&a, sa, sizeof(sa));
        picco_comics_feed_stem(&b, sb, sizeof(sb));
        CHECK(strcmp(sa, sb) != 0);   /* no-link distinct img, distinct stem */
        /* Shown-strip identity: a prepended strip shifts the
         * shown index +1; missing/undated stems resolve sanely. */
        char order[4][32] = {"20261222-aaaaaaaa","20261222-bbbbbbbb",
                             "21000101-cccccccc","20261220-dddddddd"};
        CHECK(picco_comics_stem_index(order, 4, "20261222-bbbbbbbb") == 1);
        char shifted[5][32] = {"20261223-eeeeeeee","20261222-aaaaaaaa",
                               "20261222-bbbbbbbb","21000101-cccccccc",
                               "20261220-dddddddd"};
        CHECK(picco_comics_stem_index(shifted, 5, "20261222-bbbbbbbb") == 2);
        CHECK(picco_comics_stem_index(order, 4, "21000101-cccccccc") == 2);
        CHECK(picco_comics_stem_index(order, 4, "20260101-ffffffff") == -1);
        CHECK(picco_comics_stem_index(order, 0, "20261222-aaaaaaaa") == -1);
        CHECK(picco_comics_stem_index(NULL, 4, "20261222-aaaaaaaa") == -1);
        CHECK(picco_comics_stem_index(order, 4, NULL) == -1);
        CHECK(picco_comics_stem_index(order, 4, "") == -1);
    }

    /* Offline pick keeps manifest positions: a bad/undownloaded
     * newest stem must not compact the cached indices, or Older
     * from the second strip dead-ends before the oldest saved. */
    {
        char stems[3][32] = {"20261222-aaaaaaaa", "20261221-bbbbbbbb",
                             "20261220-cccccccc"};
        /* aaaa marked bad (image deleted); bbbb/cccc on card. */
        char imgs[2][32] = {"20261221-bbbbbbbb", "20261220-cccccccc"};
        int total = 0;
        CHECK(picco_comics_feed_cached_pick(stems, 3, imgs, 2, 0,
                                            &total) == -1);
        CHECK(total == 3);
        CHECK(picco_comics_feed_cached_pick(stems, 3, imgs, 2, 1,
                                            &total) == 0);
        CHECK(picco_comics_feed_cached_pick(stems, 3, imgs, 2, 2,
                                            &total) == 1);
        CHECK(picco_comics_feed_cached_pick(stems, 3, imgs, 2, 3,
                                            &total) == -2);
        /* Unlisted (pre-manifest) images follow the manifest. */
        char imgs2[3][32] = {"20261221-bbbbbbbb", "20261220-cccccccc",
                             "20261219-dddddddd"};
        CHECK(picco_comics_feed_cached_pick(stems, 3, imgs2, 3, 3,
                                            &total) == 2);
        CHECK(total == 4);
        /* No manifest: plain cached order. */
        CHECK(picco_comics_feed_cached_pick(NULL, 0, imgs, 2, 1,
                                            &total) == 1);
        CHECK(total == 2);
        CHECK(picco_comics_feed_cached_pick(NULL, 0, imgs, 2, 2,
                                            &total) == -2);
        CHECK(picco_comics_feed_cached_pick(stems, 3, NULL, 0, 0,
                                            &total) == -1);
        CHECK(total == 3);
    }

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("all comics tests passed\n");
    return 0;
}
