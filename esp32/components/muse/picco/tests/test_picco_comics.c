/* Host tests for picco_comics.c pure helpers. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_comics.c \
 *      ../picco_comics.c -o /tmp/t && /tmp/t
 */
#include "picco_comics.h"
#include "picco_img_scale.h"

#include <stdio.h>
#include <stdlib.h>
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
    CHECK(picco_comics_img_ext("https://imgs.xkcd.com/comics/a.gif",
                               ext, sizeof(ext)) &&
          strcmp(ext, "gif") == 0);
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
    CHECK(picco_comics_cache_name("3338.gif", &num, &is_image) && is_image);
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

    /* Prefetch heavy-claim token: +gen prefetching, -gen taken
     * over by a tap. A zoom/refusal hand-back restores +gen so
     * the prefetch worker releases; if the prefetch already
     * cleared -gen, the hand-back releases itself. A delayed
     * prefetch finish must never touch a successor's token. */
    CHECK(picco_comics_prefetch_next_gen(0) == 1);
    CHECK(picco_comics_prefetch_next_gen(41) == 42);
    CHECK(picco_comics_prefetch_next_gen(1 << 30) == 1);
    CHECK(picco_comics_prefetch_finish_action(7, 7) ==
          PICCO_COMICS_TOKEN_CLEAR_RELEASE);
    CHECK(picco_comics_prefetch_finish_action(-7, 7) ==
          PICCO_COMICS_TOKEN_CLEAR_NO_RELEASE);
    CHECK(picco_comics_prefetch_finish_action(8, 7) ==
          PICCO_COMICS_TOKEN_TOUCH_NOTHING);
    CHECK(picco_comics_prefetch_finish_action(-8, 7) ==
          PICCO_COMICS_TOKEN_TOUCH_NOTHING);
    CHECK(picco_comics_prefetch_finish_action(0, 7) ==
          PICCO_COMICS_TOKEN_TOUCH_NOTHING);
    CHECK(picco_comics_claim_handback_action(-7, 7) ==
          PICCO_COMICS_TOKEN_RESTORE_PREFETCH);
    CHECK(picco_comics_claim_handback_action(0, 7) ==
          PICCO_COMICS_TOKEN_RELEASE_ONLY);
    CHECK(picco_comics_claim_handback_action(0, 0) ==
          PICCO_COMICS_TOKEN_RELEASE_ONLY);
    CHECK(picco_comics_claim_handback_action(8, 7) ==
          PICCO_COMICS_TOKEN_TOUCH_NOTHING);
    CHECK(picco_comics_claim_handback_action(-8, 7) ==
          PICCO_COMICS_TOKEN_TOUCH_NOTHING);
    CHECK(picco_comics_claim_handback_action(7, 7) ==
          PICCO_COMICS_TOKEN_TOUCH_NOTHING);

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

    /* Online display total spans feed + manifest archive: with a
     * 20-strip feed and 60 manifest stems, Older must not dead-end
     * at 19 while the card holds 40 older strips (offline total
     * already counted them). A short/absent manifest never shrinks
     * the total below the feed itself. */
    CHECK(picco_comics_feed_display_total(20, 60) == 60);
    CHECK(picco_comics_feed_display_total(20, 20) == 20);
    CHECK(picco_comics_feed_display_total(20, 0) == 20);
    CHECK(picco_comics_feed_display_total(20, -1) == 20);
    CHECK(picco_comics_feed_display_total(0, 60) == 60);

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

    /* Invisible blanks in feed titles/alt (&#x200B; blank paragraphs,
     * raw NBSP): NBSP/narrow NBSP read as a space, ZWSP/BOM/word
     * joiner/soft hyphen drop instead of drawing tofu; ZWNJ/ZWJ
     * (real joining behaviour) stay. */
    {
        char buf[64];
        picco_comics_copy_utf8(buf, sizeof(buf),
                               "a\xc2\xa0" "b\xe2\x80\xaf" "c");
        CHECK(strcmp(buf, "a b c") == 0);
        picco_comics_copy_utf8(buf, sizeof(buf),
            "a\xe2\x80\x8b" "b\xef\xbb\xbf" "c\xe2\x81\xa0" "d\xc2\xad" "e");
        CHECK(strcmp(buf, "abcde") == 0);
        picco_comics_copy_utf8(buf, sizeof(buf),
                               "a\xe2\x80\x8c" "b\xe2\x80\x8d" "c");
        CHECK(strcmp(buf, "a\xe2\x80\x8c" "b\xe2\x80\x8d" "c") == 0);
        /* Unicode blanks (Ogham/en/em/thin/medium-math/ideographic),
         * NEL and LS/PS read as a space, not tofu. */
        picco_comics_copy_utf8(buf, sizeof(buf),
            "a\xe1\x9a\x80" "b\xe2\x80\x82" "c\xe2\x80\x83" "d"
            "\xe2\x80\x89" "e\xe2\x81\x9f" "f\xe3\x80\x80" "g"
            "\xc2\x85" "h\xe2\x80\xa8" "i\xe2\x80\xa9" "j");
        CHECK(strcmp(buf, "a b c d e f g h i j") == 0);
        /* Bidi marks/embeddings/overrides/isolates, U+180E and C1
         * controls drop instead of drawing tofu in the title. */
        picco_comics_copy_utf8(buf, sizeof(buf),
            "a\xe2\x80\x8e" "b\xe2\x80\x8f" "c\xe2\x80\xaa" "d"
            "\xe2\x80\xae" "e\xe2\x81\xa6" "f\xe2\x81\xa9" "g"
            "\xe1\xa0\x8e" "h\xc2\x9b" "i");
        CHECK(strcmp(buf, "abcdefghi") == 0);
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
        CHECK(strstr(items[0].img, "width=0720") != NULL); /* shrunk */
        CHECK(strstr(items[1].img, "width=0720") != NULL);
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
        /* Lazy-load feed imgs: the first src= is a spacer or a
         * data: placeholder and the real strip sits in data-src=
         * in the same tag; alt text may even contain "src="
         * before the real attribute. Every candidate in the tag
         * gets tried, not just the first. */
        static const char lazy[] =
            "<rss><channel>"
            "<item><title>A</title>"
            "<link>https://example.com/a</link>"
            "<description><![CDATA[<img src=\"https://cdn.example.com/spacer.gif\" data-src=\"https://cdn.example.com/strip-a.jpg\">]]></description></item>"
            "<item><title>B</title>"
            "<link>https://example.com/b</link>"
            "<description><![CDATA[<img src=\"data:image/gif;base64,R0lGOD\" data-src=\"https://cdn.example.com/strip-b.jpg\">]]></description></item>"
            "<item><title>C</title>"
            "<link>https://example.com/c</link>"
            "<description><![CDATA[<img alt=\"src=none\" src=\"https://cdn.example.com/strip-c.jpg\">]]></description></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[4];
        int n = picco_comics_feed_parse(lazy, items, 4);
        CHECK(n == 3);
        CHECK(strstr(items[0].img, "strip-a.jpg") != NULL);
        CHECK(strstr(items[1].img, "strip-b.jpg") != NULL);
        CHECK(strstr(items[2].img, "strip-c.jpg") != NULL);
    }
    {
        /* Script/style/font URLs are not strips: a src-less <img>
         * followed by a <script src=...> in the scan window, an
         * <img src=...css>, and a .js enclosure used to pass as
         * the strip image, download, fail the sniff and negative-
         * cache instead of trying the og:image fallback. And a
         * srcset-only strip (or spacer src + real srcset) yielded
         * img="" forcing that fallback fetch; srcset is the
         * second pass, after every src/data-src candidate, so a
         * real src still beats it. Commas inside a Wix transform
         * URL survive; only the candidate-separator comma goes. */
        static const char assets[] =
            "<rss><channel>"
            "<item><title>A</title><link>https://example.com/a</link>"
            "<description><![CDATA[<img alt=\"x\"><script src=\"https://cdn.example.com/app.js\"></script>]]></description></item>"
            "<item><title>B</title><link>https://example.com/b</link>"
            "<description><![CDATA[<img src=\"https://cdn.example.com/style.css\">]]></description></item>"
            "<item><title>C</title><link>https://example.com/c</link>"
            "<enclosure url=\"https://cdn.example.com/app.js\" type=\"text/javascript\"/>"
            "<media:thumbnail url=\"https://cdn.example.com/strip-c.jpg\"/></item>"
            "<item><title>D</title><link>https://example.com/d</link>"
            "<description><![CDATA[<img srcset=\"https://cdn.example.com/strip-d.jpg 980w, https://cdn.example.com/strip-d2.jpg 480w\">]]></description></item>"
            "<item><title>E</title><link>https://example.com/e</link>"
            "<description><![CDATA[<img src=\"https://cdn.example.com/spacer.gif\" srcset=\"https://cdn.example.com/strip-e.jpg 980w\">]]></description></item>"
            "<item><title>F</title><link>https://example.com/f</link>"
            "<description><![CDATA[<img srcset=\"https://cdn.example.com/other-f.jpg 980w\" src=\"https://cdn.example.com/strip-f.jpg\">]]></description></item>"
            "<item><title>G</title><link>https://example.com/g</link>"
            "<description><![CDATA[<img srcset=\"https://static.wixstatic.com/media/x~mv2.png/v1/fill/w_980,h_980,quality_auto/x.png 980w\">]]></description></item>"
            "<item><title>H</title><link>https://example.com/h</link>"
            "<description><![CDATA[<img srcset=\"https://cdn.example.com/strip-h.jpg,\">]]></description></item>"
            /* Conventional ascending srcset: first candidate is
             * the smallest, blurry on zoom. Pick the largest
             * width up to ~1000w, wherever it sits. */
            "<item><title>I</title><link>https://example.com/i</link>"
            "<description><![CDATA[<img srcset=\"https://cdn.example.com/strip-i-480.jpg 480w, https://cdn.example.com/strip-i-980.jpg 980w, https://cdn.example.com/strip-i-1960.jpg 1960w\">]]></description></item>"
            "<item><title>J</title><link>https://example.com/j</link>"
            "<description><![CDATA[<img srcset=\"https://cdn.example.com/strip-j-1960.jpg 1960w, https://cdn.example.com/strip-j-1200.jpg 1200w\">]]></description></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[10];
        int n = picco_comics_feed_parse(assets, items, 10);
        CHECK(n == 10);
        CHECK(items[0].img[0] == '\0');
        CHECK(items[1].img[0] == '\0');
        CHECK(strstr(items[2].img, "strip-c.jpg") != NULL);
        CHECK(strcmp(items[3].img,
                     "https://cdn.example.com/strip-d.jpg") == 0);
        CHECK(strstr(items[4].img, "strip-e.jpg") != NULL);
        CHECK(strstr(items[5].img, "strip-f.jpg") != NULL);
        CHECK(strstr(items[6].img, ",quality_auto/x.png") != NULL);
        CHECK(strcmp(items[7].img,
                     "https://cdn.example.com/strip-h.jpg") == 0);
        CHECK(strcmp(items[8].img,
                     "https://cdn.example.com/strip-i-980.jpg") == 0);
        /* All candidates above the cap: smallest above wins. */
        CHECK(strcmp(items[9].img,
                     "https://cdn.example.com/strip-j-1200.jpg") == 0);
    }
    {
        /* Img value scanning is quote-aware like attr_value: an
         * apostrophe inside a double-quoted URL must not truncate
         * it to an extensionless URL that passes feed_img_ok and
         * negative-caches; spaces/newline around '=' and an
         * unquoted value (ending at '>') still parse. */
        static const char quoted[] =
            "<rss><channel>"
            "<item><title>A</title><link>https://example.com/a</link>"
            "<description><![CDATA[<img src=\"https://cdn.example.com/strip's-day.jpg\">]]></description></item>"
            "<item><title>B</title><link>https://example.com/b</link>"
            "<description><![CDATA[<img src = \"https://cdn.example.com/strip-b.jpg\">]]></description></item>"
            "<item><title>C</title><link>https://example.com/c</link>"
            "<description><![CDATA[<img src=https://cdn.example.com/strip-c.jpg>]]></description></item>"
            "<item><title>D</title><link>https://example.com/d</link>"
            "<description><![CDATA[<img src=\n\"https://cdn.example.com/strip-d.jpg\">]]></description></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[4];
        int n = picco_comics_feed_parse(quoted, items, 4);
        CHECK(n == 4);
        CHECK(strstr(items[0].img, "strip's-day.jpg") != NULL);
        CHECK(strstr(items[1].img, "strip-b.jpg") != NULL);
        CHECK(strstr(items[2].img, "strip-c.jpg") != NULL);
        CHECK(strstr(items[3].img, "strip-d.jpg") != NULL);
    }
    {
        /* CRLF/FF tag whitespace: XML allows CR, HTML adds FF, so
         * a wrapped long tag ("<item\r\n>", url=\r\n"...",
         * src=\r\n"...", srcset=\r\n"...") is the same strip.
         * Knowing only space/tab/LF dropped the image, the title
         * or the whole item; og:image content=\r\n likewise. */
        static const char crlf[] =
            "<rss><channel>"
            "<item\r\n><title\r\n>A</title>"
            "<link>https://example.com/a</link>"
            "<enclosure url=\r\n\"https://cdn.example.com/strip-a.jpg\""
            " type=\"image/jpeg\"/></item>"
            "<item><title>B</title><link>https://example.com/b</link>"
            "<description><![CDATA[<img src=\r\n"
            "\"https://cdn.example.com/strip-b.jpg\">]]></description></item>"
            "<item><title>C</title><link>https://example.com/c</link>"
            "<description><![CDATA[<img srcset=\r\n"
            "\"https://cdn.example.com/strip-c.jpg 800w\">]]>"
            "</description></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[3];
        int n = picco_comics_feed_parse(crlf, items, 3);
        CHECK(n == 3);
        CHECK(strcmp(items[0].title, "A") == 0);
        CHECK(strstr(items[0].img, "strip-a.jpg") != NULL);
        CHECK(strstr(items[1].img, "strip-b.jpg") != NULL);
        CHECK(strstr(items[2].img, "strip-c.jpg") != NULL);
        char out[256];
        CHECK(picco_comics_og_image(
                  "<meta property=\"og:image\" content=\r\n"
                  "\"https://cdn.example.com/strip-og.jpg\">",
                  out, sizeof(out)) &&
              strstr(out, "strip-og.jpg") != NULL);
        CHECK(picco_comics_og_image(
                  "<meta property=\"og:image\"\fcontent=\f"
                  "\"https://cdn.example.com/strip-ff.jpg\">",
                  out, sizeof(out)) &&
              strstr(out, "strip-ff.jpg") != NULL);
    }
    {
        /* A long alt/class before src= pushes it past the old
         * 600-char scan window and the strip was missed; the
         * scan is bounded by the img tag itself instead, so a
         * src-less img still cannot borrow a following tag's
         * src (script/icon), raw or entity-escaped. */
        static const char longalt[] =
            "<rss><channel>"
            "<item><title>A</title><link>https://example.com/a</link>"
            "<description><![CDATA[<img alt=\""
            "panel one the hero walks into a very long caption that "
            "keeps going with more descriptive text about the scene "
            "and the characters and what they are saying to each "
            "other in this particular strip which the author wrote "
            "out in full for accessibility purposes so screen "
            "readers can describe every panel in detail including "
            "the background details and the facial expressions and "
            "the joke at the end which lands much better when you "
            "can actually see the image that follows this text"
            " and there is still more caption after that because "
            "the author is thorough and the transcript runs long"
            " panel two continues the conversation at some length "
            "with additional dialogue and stage directions that "
            "push the actual image source well past any fixed "
            "scan window a parser might reasonably choose here"
            "\" src=\"https://cdn.example.com/strip-long.jpg\">]]></description></item>"
            "<item><title>B</title><link>https://example.com/b</link>"
            "<description><![CDATA[<img alt=\"x\"><script src=\"https://cdn.example.com/icon.png\"></script>]]></description></item>"
            "<item><title>C</title><link>https://example.com/c</link>"
            "<description>&lt;img alt=&quot;x&quot;&gt;&lt;script src=&quot;https://cdn.example.com/icon2.png&quot;&gt;</description></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[3];
        int n = picco_comics_feed_parse(longalt, items, 3);
        CHECK(n == 3);
        CHECK(strstr(items[0].img, "strip-long.jpg") != NULL);
        CHECK(items[1].img[0] == '\0');
        CHECK(items[2].img[0] == '\0');
    }
    {
        char url[320];
        /* og:image:alt / twitter:image:alt are descriptions,
         * not images: a URL-like alt content must not win over
         * the real image meta that follows. :secure_url is a
         * real image and still counts. */
        CHECK(picco_comics_og_image(
            "<meta name=\"twitter:image:alt\" content=\"https://cdn.example.com/alt-text.jpg\">"
            "<meta name=\"twitter:image\" content=\"https://cdn.example.com/real-tw.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "real-tw.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<meta property=\"og:image:alt\" content=\"https://cdn.example.com/alt-og.jpg\">"
            "<meta property=\"og:image\" content=\"https://cdn.example.com/real-og.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "real-og.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<meta property=\"og:image:secure_url\" content=\"https://cdn.example.com/secure.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "secure.jpg") != NULL);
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
        /* A '>' inside a quoted attribute before the wanted one
         * is not the tag end: alt/title text like "a>b" used to
         * truncate the tag and hide src/content after it. An
         * apostrophe in an unquoted value must not swallow the
         * real tag end either. */
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" alt=\"a>b\" src=\"https://files.explosm.net/comics/gt.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "gt.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<meta property=\"og:image\" data-x=\"a>b\" content=\"https://cdn.example.com/og-gt.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "og-gt.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" alt=don't src=\"https://files.explosm.net/comics/apos.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "apos.jpg") != NULL);
        CHECK(!picco_comics_og_image(NULL, url, sizeof(url)));
        /* Wix webp original behind a transform path (no .webp at
         * the URL tail) is still webp: fall through to twitter. */
        CHECK(picco_comics_og_image(
            "<meta property=\"og:image\" content=\"https://static.wixstatic.com/media/abc_x~mv2.webp/v1/fill/w_980,h_980,quality_auto\">"
            "<meta name=\"twitter:image\" content=\"https://cdn.example.com/tw.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "tw.jpg") != NULL);
        /* A CSS/JS mention of main-comic before the real tag must
         * not kill the fallback: try every occurrence. */
        CHECK(picco_comics_og_image(
            "<style>#main-comic{border:0}</style>"
            "<img id=\"main-comic\" src=\"https://files.explosm.net/comics/b.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "b.jpg") != NULL);
        /* Protocol-relative og:image upgrades to https. */
        CHECK(picco_comics_og_image(
            "<meta property=\"og:image\" content=\"//cdn.example.com/c.jpg\">",
            url, sizeof(url)));
        CHECK(strcmp(url, "https://cdn.example.com/c.jpg") == 0);
        /* Lazy-loaded main-comic: spacer src, real strip in
         * data-src. */
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" src=\"https://cdn.example.com/spacer.gif\""
            " data-src=\"https://files.explosm.net/comics/d.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "d.jpg") != NULL);
        /* Srcset-only main-comic (the feed path got this second
         * pass in 94f0da1, the page path did not): spacer src +
         * srcset and data-srcset land too, a real src still
         * beats srcset wherever it sits in the tag, and a
         * multi-candidate srcset longer than the img buffer
         * still yields its first token whole. */
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" srcset=\"https://files.explosm.net/comics/e.jpg 980w, https://files.explosm.net/comics/e2.jpg 480w\">",
            url, sizeof(url)));
        CHECK(strstr(url, "/e.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" src=\"https://cdn.example.com/spacer.gif\""
            " srcset=\"https://files.explosm.net/comics/f.jpg 980w\">",
            url, sizeof(url)));
        CHECK(strstr(url, "/f.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" data-srcset=\"https://files.explosm.net/comics/g.jpg 980w\">",
            url, sizeof(url)));
        CHECK(strstr(url, "/g.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" srcset=\"https://files.explosm.net/comics/other.jpg 980w\""
            " src=\"https://files.explosm.net/comics/h.jpg\">",
            url, sizeof(url)));
        CHECK(strstr(url, "/h.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" srcset=\"https://files.explosm.net/comics/i.jpg 980w,"
            " https://files.explosm.net/comics/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.jpg 480w\">",
            url, sizeof(url)));
        CHECK(strstr(url, "/i.jpg") != NULL);
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" srcset=\"https://files.explosm.net/comics/j.jpg,\">",
            url, sizeof(url)));
        CHECK(strcmp(url, "https://files.explosm.net/comics/j.jpg") == 0);
        /* Formatted srcset values lead with newline/indent and
         * separate the descriptor with a tab, like the feed
         * path already handles. */
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" srcset=\"\n\t https://files.explosm.net/comics/k.jpg\t980w\">",
            url, sizeof(url)));
        CHECK(strcmp(url, "https://files.explosm.net/comics/k.jpg") == 0);
        /* Ascending srcset on the page path too: not the
         * smallest first candidate. */
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" srcset=\"https://files.explosm.net/comics/l-480.jpg 480w, https://files.explosm.net/comics/l-980.jpg 980w, https://files.explosm.net/comics/l-1960.jpg 1960w\">",
            url, sizeof(url)));
        CHECK(strcmp(url,
                     "https://files.explosm.net/comics/l-980.jpg") == 0);
        /* A rejected preferred candidate (980w WebP the Picco
         * can't decode) must not hide the usable candidate in
         * the same srcset, on the page path or the feed path. */
        CHECK(picco_comics_og_image(
            "<img id=\"main-comic\" srcset=\"https://cdn.example.com/strip.webp 980w, https://cdn.example.com/strip.png 480w\">",
            url, sizeof(url)));
        CHECK(strcmp(url, "https://cdn.example.com/strip.png") == 0);
        {
            picco_comic_feed_item_t items[2];
            int n = picco_comics_feed_parse(
                "<rss><channel><item><title>T</title>"
                "<link>https://example.com/c/1</link>"
                "<description><![CDATA[<img srcset=\"https://cdn.example.com/strip.webp 980w, https://cdn.example.com/strip.png 480w\">]]></description>"
                "</item></channel></rss>", items, 2);
            CHECK(n == 1);
            CHECK(strcmp(items[0].img,
                         "https://cdn.example.com/strip.png") == 0);
        }
        /* Furniture words are filename tokens, not substrings:
         * a strip slug containing one is still the strip, while
         * logo.png / site-logo / banner-ad stay furniture. */
        CHECK(picco_comics_og_image(
            "<meta property=\"og:image\" content=\"https://cdn.example.com/the-logo-strip.png\">",
            url, sizeof(url)));
        CHECK(picco_comics_og_image(
            "<meta property=\"og:image\" content=\"https://cdn.example.com/banner-day.png\">",
            url, sizeof(url)));
        CHECK(!picco_comics_og_image(
            "<meta property=\"og:image\" content=\"https://cdn.example.com/site-logo.png\">",
            url, sizeof(url)));
        CHECK(!picco_comics_og_image(
            "<meta property=\"og:image\" content=\"https://cdn.example.com/banner-ad.jpg\">",
            url, sizeof(url)));
        CHECK(!picco_comics_og_image(
            "<meta property=\"og:image\" content=\"https://cdn.example.com/favicon-32x32.png\">",
            url, sizeof(url)));
        /* Explosm's comic page (live 2026-12-25) has no og:image
         * and no main-comic id: the strip is the hero image the
         * page preloads. That preload is the last-resort signal,
         * after og/twitter/main-comic; a font/script preload or a
         * furniture image preload is not the strip. */
        CHECK(picco_comics_og_image(
            "<link rel=\"preload\" as=\"font\" href=\"https://cdn.example.com/f.woff2\"/>"
            "<link rel=\"preload\" as=\"image\" href=\"https://static.explosm.net/2026/12/24183819/hello.png\"/>",
            url, sizeof(url)) &&
            strcmp(url, "https://static.explosm.net/2026/12/24183819/hello.png") == 0);
        CHECK(picco_comics_og_image(
            "<link href=\"https://cdn.example.com/strip.jpg\" as=\"image\" rel=\"preload\">",
            url, sizeof(url)) &&
            strcmp(url, "https://cdn.example.com/strip.jpg") == 0);
        CHECK(!picco_comics_og_image(
            "<link rel=\"preload\" as=\"image\" href=\"https://cdn.example.com/site-logo.png\">",
            url, sizeof(url)));
        CHECK(!picco_comics_og_image(
            "<link rel=\"stylesheet\" as=\"image\" href=\"https://cdn.example.com/strip.png\">",
            url, sizeof(url)));
        /* og:image still beats a preload (the preload may be a
         * different hero on pages that declare both). */
        CHECK(picco_comics_og_image(
            "<link rel=\"preload\" as=\"image\" href=\"https://cdn.example.com/hero.png\">"
            "<meta property=\"og:image\" content=\"https://cdn.example.com/real.png\">",
            url, sizeof(url)) &&
            strcmp(url, "https://cdn.example.com/real.png") == 0);
    }
    {   /* '>' inside a quoted attribute before url/href is not
         * the tag end (feed twins of the og:image case above):
         * the enclosure strip and the whole Atom item used to
         * vanish. */
        picco_comic_feed_item_t items[2];
        int n = picco_comics_feed_parse(
            "<rss><channel><item><title>S</title>"
            "<link>https://example.com/c</link>"
            "<enclosure title=\"a>b\" url=\"https://cdn.example.com/enc-gt.png\" type=\"image/png\"/>"
            "</item></channel></rss>", items, 2);
        CHECK(n == 1);
        CHECK(strstr(items[0].img, "enc-gt.png") != NULL);
        n = picco_comics_feed_parse(
            "<feed><entry><title>S</title>"
            "<link title=\"a>b\" rel=\"alternate\" href=\"https://example.com/c/1\"/>"
            "</entry></feed>", items, 2);
        CHECK(n == 1);
        CHECK(strcmp(items[0].link, "https://example.com/c/1") == 0);
    }
    {   /* An attribute name inside an earlier quoted value is
         * that value's text, not an attribute: title="see
         * url=…/wrong.png" shadowed the real enclosure url=,
         * and the Atom twin lost the item's link. An apostrophe
         * in an unquoted value must not swallow the tag. */
        picco_comic_feed_item_t items[2];
        int n = picco_comics_feed_parse(
            "<rss><channel><item><title>S</title>"
            "<link>https://example.com/c</link>"
            "<enclosure title=\"see url=https://cdn.example.com/wrong.png here\" "
            "url=\"https://cdn.example.com/right.png\" type=\"image/png\"/>"
            "</item></channel></rss>", items, 2);
        CHECK(n == 1);
        CHECK(strstr(items[0].img, "right.png") != NULL);
        n = picco_comics_feed_parse(
            "<feed><entry><title>S</title>"
            "<link title=\"go href=https://example.com/wrong\" "
            "href=\"https://example.com/right\"/>"
            "<content><![CDATA[<img src=\"https://cdn.example.com/s.png\">]]></content>"
            "</entry></feed>", items, 2);
        CHECK(n == 1);
        CHECK(strcmp(items[0].link, "https://example.com/right") == 0);
        n = picco_comics_feed_parse(
            "<rss><channel><item><title>S</title>"
            "<link>https://example.com/c</link>"
            "<enclosure title=don't url=\"https://cdn.example.com/apos.png\" "
            "type=\"image/png\"/>"
            "</item></channel></rss>", items, 2);
        CHECK(n == 1);
        CHECK(strstr(items[0].img, "apos.png") != NULL);
        char url[512];
        CHECK(picco_comics_og_image(
            "<meta title=\"content=https://cdn.example.com/wrong.png\" "
            "property=\"og:image\" "
            "content=\"https://cdn.example.com/og-right.png\">",
            url, sizeof(url)));
        CHECK(strstr(url, "og-right.png") != NULL);
    }
    {   /* Unshowable enclosure (tiff/audio) must not shadow the
         * usable thumbnail/img fallback: it used to download,
         * fail the sniff and negative-cache the strip. */
        static const char encl[] =
            "<rss><channel><item><title>X</title>"
            "<link>https://example.com/x</link>"
            "<enclosure url=\"https://cdn.example.com/strip.tiff\" type=\"image/tiff\"/>"
            "<media:thumbnail url=\"https://cdn.example.com/strip.jpg\"/>"
            "</item>"
            "<item><title>Y</title><link>https://example.com/y</link>"
            "<enclosure url=\"https://cdn.example.com/episode.mp3\" type=\"audio/mpeg\"/>"
            "<description>&lt;img src=&quot;https://cdn.example.com/y.png&quot;&gt;</description>"
            "</item></channel></rss>";
        picco_comic_feed_item_t items[4];
        int n = picco_comics_feed_parse(encl, items, 4);
        CHECK(n == 2);
        CHECK(strstr(items[0].img, "strip.jpg") != NULL);
        CHECK(strstr(items[1].img, "y.png") != NULL);
    }
    {   /* Extensionless enclosure/media URLs pass feed_img_ok
         * (GoComics assets), so the declared type/medium is the
         * only signal an audio/video/webp candidate is not the
         * strip: it must not shadow the thumbnail/img fallback
         * and negative-cache on the sniff. A showable image
         * type (or ambiguous octet-stream) still wins. */
        static const char typed[] =
            "<rss><channel>"
            "<item><title>A</title><link>https://example.com/a</link>"
            "<enclosure url=\"https://cdn.example.com/episode42\" type=\"audio/mpeg\"/>"
            "<media:thumbnail url=\"https://cdn.example.com/a.jpg\"/></item>"
            "<item><title>B</title><link>https://example.com/b</link>"
            "<media:content url=\"https://cdn.example.com/clip42\" type=\"video/mp4\" medium=\"video\"/>"
            "<description>&lt;img src=&quot;https://cdn.example.com/b.png&quot;&gt;</description></item>"
            "<item><title>C</title><link>https://example.com/c</link>"
            "<enclosure url=\"https://cdn.example.com/asset42\" type=\"image/webp\"/>"
            "<media:thumbnail url=\"https://cdn.example.com/c.jpg\"/></item>"
            "<item><title>D</title><link>https://example.com/d</link>"
            "<media:content url=\"https://cdn.example.com/movie42\" medium=\"video\"/>"
            "<media:thumbnail url=\"https://cdn.example.com/d.jpg\"/></item>"
            "<item><title>E</title><link>https://example.com/e</link>"
            "<enclosure url=\"https://cdn.example.com/asset43\" type=\"image/png\"/>"
            "<media:thumbnail url=\"https://cdn.example.com/e-thumb.jpg\"/></item>"
            "<item><title>F</title><link>https://example.com/f</link>"
            "<enclosure url=\"https://cdn.example.com/asset44\" type=\"application/octet-stream\"/>"
            "<media:thumbnail url=\"https://cdn.example.com/f-thumb.jpg\"/></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[8];
        int n = picco_comics_feed_parse(typed, items, 8);
        CHECK(n == 6);
        CHECK(strstr(items[0].img, "a.jpg") != NULL);
        CHECK(strstr(items[1].img, "b.png") != NULL);
        CHECK(strstr(items[2].img, "c.jpg") != NULL);
        CHECK(strstr(items[3].img, "d.jpg") != NULL);
        CHECK(strstr(items[4].img, "asset43") != NULL);
        CHECK(strstr(items[5].img, "asset44") != NULL);
    }
    {   /* Atom enclosure is a link, not an <enclosure> tag:
         * <link rel="enclosure" type="image/png" href=...> is
         * the strip image. Missing it forced the og:image page
         * fetch (erroring when that failed). An audio enclosure
         * link must not shadow the img fallback. */
        static const char atom[] =
            "<feed>"
            "<entry><title>S</title>"
            "<link rel=\"alternate\" href=\"https://example.com/s\"/>"
            "<link rel=\"enclosure\" type=\"image/png\" "
            "href=\"https://cdn.example.com/s-strip.png\"/></entry>"
            "<entry><title>T</title>"
            "<link rel=\"alternate\" href=\"https://example.com/t\"/>"
            "<link rel=\"enclosure\" type=\"audio/mpeg\" "
            "href=\"https://cdn.example.com/episode42\"/>"
            "<content>&lt;img src=&quot;https://cdn.example.com/t.png&quot;&gt;</content>"
            "</entry></feed>";
        picco_comic_feed_item_t items[4];
        int n = picco_comics_feed_parse(atom, items, 4);
        CHECK(n == 2);
        CHECK(strcmp(items[0].link, "https://example.com/s") == 0);
        CHECK(strstr(items[0].img, "s-strip.png") != NULL);
        CHECK(strstr(items[1].img, "t.png") != NULL);
    }
    {   /* rel/as are case-insensitive keywords: " Alternate "
         * from a generator must not drop the strip link (the
         * enclosure/preload checks already fold case; the
         * alternate check was a lone strcmp). Padding is
         * already trimmed by decode_range. Near-miss tokens
         * "alternates"/"enclosures" still do not count. */
        static const char atom[] =
            "<feed><entry><title>U</title>"
            "<link rel=\" Alternate \" href=\"https://example.com/u\"/>"
            "<link rel=\" enclosure \" type=\"image/png\" "
            "href=\"https://cdn.example.com/u-strip.png\"/></entry>"
            "<entry><title>V</title>"
            "<link rel=\"alternates\" href=\"https://example.com/v\"/>"
            "<link rel=\"enclosures\" type=\"image/png\" "
            "href=\"https://cdn.example.com/v-strip.png\"/>"
            "<content>&lt;img src=&quot;https://cdn.example.com/v.png&quot;&gt;</content>"
            "</entry></feed>";
        picco_comic_feed_item_t items[4];
        int n = picco_comics_feed_parse(atom, items, 4);
        CHECK(n == 2);
        CHECK(strcmp(items[0].link, "https://example.com/u") == 0);
        CHECK(strstr(items[0].img, "u-strip.png") != NULL);
        CHECK(items[1].link[0] == '\0');
        CHECK(strstr(items[1].img, "v.png") != NULL);
        char out[320];
        CHECK(picco_comics_og_image(
            "<link rel=\" preload \" as=\" image \" "
            "href=\"https://cdn.example.com/hero.png\">",
            out, sizeof(out)) &&
            strcmp(out, "https://cdn.example.com/hero.png") == 0);
    }
    {   /* A signed-CDN URL longer than img[320]/link[224] must be
         * rejected whole, never truncated: the cut lands
         * extensionless, feed_img_ok/feed_link_ok accept it, it
         * shadows the next candidate / og fallback and the broken
         * URL negative-caches. Titles still truncate freely. */
        char pad[340];
        memset(pad, 'a', sizeof(pad) - 1);
        pad[sizeof(pad) - 1] = '\0';
        char feed[4096];
        picco_comic_feed_item_t items[4];
        /* Long enclosure falls through to the thumbnail. */
        snprintf(feed, sizeof(feed),
                 "<rss><channel><item><title>X</title>"
                 "<link>https://example.com/x</link>"
                 "<enclosure url=\"https://cdn.example.com/%s.jpg?sig=1\"/>"
                 "<media:thumbnail url=\"https://cdn.example.com/thumb.jpg\"/>"
                 "</item></channel></rss>", pad);
        CHECK(picco_comics_feed_parse(feed, items, 4) == 1);
        CHECK(strstr(items[0].img, "thumb.jpg") != NULL);
        /* Long img src falls through to data-src in the same tag. */
        snprintf(feed, sizeof(feed),
                 "<rss><channel><item><title>X</title>"
                 "<link>https://example.com/x</link>"
                 "<description><![CDATA[<img src=\"https://cdn.example.com/%s.jpg?sig=1\""
                 " data-src=\"https://cdn.example.com/real.jpg\">]]></description>"
                 "</item></channel></rss>", pad);
        CHECK(picco_comics_feed_parse(feed, items, 4) == 1);
        CHECK(strstr(items[0].img, "real.jpg") != NULL);
        /* Long og:image falls through to twitter:image. */
        char html[2048], url[320];
        snprintf(html, sizeof(html),
                 "<meta property=\"og:image\" content=\"https://cdn.example.com/%s.jpg?sig=1\">"
                 "<meta name=\"twitter:image\" content=\"https://cdn.example.com/tw.jpg\">",
                 pad);
        CHECK(picco_comics_og_image(html, url, sizeof(url)));
        CHECK(strstr(url, "tw.jpg") != NULL);
        /* Long RSS link: item stands on its image, link cleared;
         * long link alone drops the item. */
        snprintf(feed, sizeof(feed),
                 "<rss><channel>"
                 "<item><title>WithImg</title>"
                 "<link>https://example.com/%s</link>"
                 "<enclosure url=\"https://example.com/1.png\"/></item>"
                 "<item><title>LinkOnly</title>"
                 "<link>https://example.com/%s</link></item>"
                 "</channel></rss>", pad, pad);
        CHECK(picco_comics_feed_parse(feed, items, 4) == 1);
        CHECK(strcmp(items[0].title, "WithImg") == 0);
        CHECK(items[0].link[0] == '\0' && items[0].img[0]);
        /* Long Atom href falls through to the next alternate. */
        snprintf(feed, sizeof(feed),
                 "<feed><entry><title>A</title>"
                 "<link rel=\"alternate\" href=\"https://example.com/%s\"/>"
                 "<link rel=\"alternate\" href=\"https://example.com/a\"/>"
                 "</entry></feed>", pad);
        CHECK(picco_comics_feed_parse(feed, items, 4) == 1);
        CHECK(strcmp(items[0].link, "https://example.com/a") == 0);
        /* Exactly-fitting img URL (319 chars) is kept whole. */
        char fit[300];
        memset(fit, 'b', sizeof(fit) - 1);
        fit[sizeof(fit) - 1] = '\0';   /* 24 + 291 + 4 = 319 */
        fit[291] = '\0';
        snprintf(feed, sizeof(feed),
                 "<rss><channel><item><title>X</title>"
                 "<link>https://example.com/x</link>"
                 "<enclosure url=\"https://cdn.example.com/%s.jpg\"/>"
                 "</item></channel></rss>", fit);
        CHECK(picco_comics_feed_parse(feed, items, 4) == 1);
        CHECK(strlen(items[0].img) == 319);
        /* Long title truncates, item kept. */
        snprintf(feed, sizeof(feed),
                 "<rss><channel><item><title>%s</title>"
                 "<link>https://example.com/x</link></item>"
                 "</channel></rss>", pad);
        CHECK(picco_comics_feed_parse(feed, items, 4) == 1);
        CHECK(items[0].title[0] == 'a');
    }
    /* .bad reasons must survive read_bad's legacy-poison purge:
     * a fresh "didn't decode" verdict is stored canonically, or
     * the negative cache erases itself and every revisit
     * re-downloads/re-decodes the same undecodable strip. */
    CHECK(strcmp(picco_comics_bad_reason("This comic didn't decode"),
                 "Image format the Picco can't show yet") == 0);
    CHECK(strcmp(picco_comics_bad_reason("decode failed"),
                 "Image format the Picco can't show yet") == 0);
    CHECK(strcmp(picco_comics_bad_reason(NULL),
                 "Image format the Picco can't show yet") == 0);
    CHECK(strcmp(picco_comics_bad_reason(""),
                 "Image format the Picco can't show yet") == 0);
    /* Pre-GIF-decoder .bad verdicts (Calvin/Garfield strips
     * visited before 2026-12-22) are stale: purge + retry.
     * Fresh generic + specific format verdicts stay cached. */
    CHECK(picco_comics_bad_stale(
        "Image format the Picco can't show"));
    CHECK(picco_comics_bad_stale("This comic didn't decode"));
    CHECK(!picco_comics_bad_stale(
        "Image format the Picco can't show yet"));
    CHECK(!picco_comics_bad_stale(
        "WebP - can't show this one"));
    CHECK(!picco_comics_bad_stale(NULL));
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
    {   /* Common named entities in feed titles decode, not print
         * literally (same set Reddit/EPUB already handle). */
        static const char named[] =
            "<rss><channel><item>"
            "<title>It&rsquo;s &ldquo;fine&rdquo; &mdash; wait&hellip; "
            "5&deg; &copy; &unknown;</title>"
            "<link>https://example.com/n</link></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[2];
        CHECK(picco_comics_feed_parse(named, items, 2) == 1);
        CHECK(strcmp(items[0].title,
                     "It\xe2\x80\x99s \xe2\x80\x9c""fine\xe2\x80\x9d "
                     "\xe2\x80\x94 wait\xe2\x80\xa6 5\xc2\xb0 "
                     "\xc2\xa9 &unknown;") == 0);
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
    {   /* Img-only items dedupe on the image (no link to key on);
         * full month names date the strip instead of the 2100
         * sentinel; a non-entry <entrypoint> must not swallow the
         * first real Atom entry. */
        const char *feed =
            "<feed><entrypoint>junk</entrypoint>"
            "<entry><title>A</title>"
            "<link href=\"https://example.com/a\"/>"
            "<published>December 20, 2026</published></entry>"
            "<entry><title>B</title>"
            "<link href=\"https://example.com/b\"/>"
            "<published>21 December 2026</published></entry>"
            "</feed>"
            "<rss><channel>"
            "<item><title>C</title><enclosure "
            "url=\"https://example.com/c.png\"/></item>"
            "<item><title>C again</title><enclosure "
            "url=\"https://example.com/c.png\"/></item>"
            "<item><title>D</title><enclosure "
            "url=\"https://example.com/d.png\"/></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[6];
        int n = picco_comics_feed_parse(feed, items, 6);
        CHECK(n == 4);
        CHECK(strcmp(items[0].title, "A") == 0);
        CHECK(items[0].year == 2026 && items[0].month == 12 &&
              items[0].day == 20);
        CHECK(items[1].year == 2026 && items[1].month == 12 &&
              items[1].day == 21);
        CHECK(strcmp(items[2].title, "C") == 0);
        CHECK(strcmp(items[3].title, "D") == 0);
    }
    {   /* Hostile feed dates: 20-digit numbers must saturate to
         * undated, never signed-overflow. */
        const char *feed =
            "<rss><channel>"
            "<item><title>X</title><link>https://e.com/x</link>"
            "<pubDate>Dec 99999999999999999999, 2026</pubDate></item>"
            "<item><title>Y</title><link>https://e.com/y</link>"
            "<pubDate>99999999999999999999 Dec 2026</pubDate></item>"
            "<item><title>Z</title><link>https://e.com/z</link>"
            "<pubDate>99999999999999999999-12-20</pubDate></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[3];
        CHECK(picco_comics_feed_parse(feed, items, 3) == 3);
        CHECK(items[0].year == 0 && items[1].year == 0);
    }
    {   /* A link the device can never fetch (relative, non-https
         * scheme, userinfo, empty host) must not survive parsing:
         * link-only feeds fetch it for og:image, so a kept bad
         * link is a strip that errors on every visit and never
         * negative-caches. With an image the strip stays, keyed
         * on the image; without one the item drops. */
        const char *feed =
            "<rss><channel>"
            "<item><title>RelImg</title><link>/comics/1</link>"
            "<enclosure url=\"https://example.com/1.png\"/></item>"
            "<item><title>RelOnly</title><link>/comics/2</link></item>"
            "<item><title>JsOnly</title>"
            "<link>javascript:alert(1)</link></item>"
            "<item><title>Userinfo</title>"
            "<link>https://user@example.com/comics/3</link></item>"
            "<item><title>NoHost</title>"
            "<link>https:///comics/4</link></item>"
            "<item><title>ProtoRel</title>"
            "<link>//explosm.net/comics/5</link></item>"
            "<item><title>Good</title>"
            "<link>https://example.com/comics/6</link></item>"
            "</channel></rss>";
        picco_comic_feed_item_t items[8];
        int n = picco_comics_feed_parse(feed, items, 8);
        CHECK(n == 3);
        CHECK(strcmp(items[0].title, "RelImg") == 0);
        CHECK(items[0].link[0] == '\0' && items[0].img[0]);
        CHECK(strcmp(items[1].title, "ProtoRel") == 0);
        CHECK(strcmp(items[1].link,
                     "https://explosm.net/comics/5") == 0);
        CHECK(strcmp(items[2].title, "Good") == 0);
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
        /* Bare manifest stem (unsaved-strip placeholder path):
         * same date, sentinel still hidden, garbage still 0. */
        picco_comics_feed_cache_date("20261220-0123abcd", &y, &m, &d);
        CHECK(y == 2026 && m == 12 && d == 20);
        picco_comics_feed_cache_date("21000101-deadbeef", &y, &m, &d);
        CHECK(y == 0 && m == 0 && d == 0);
        picco_comics_feed_cache_date("20261340-0123abcd", &y, &m, &d);
        CHECK(y == 0 && m == 0 && d == 0);
        picco_comics_feed_cache_date("garbage", &y, &m, &d);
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

    /* Manifest read verdict (census C): only proven-absent or a
     * complete read is known. A failed/partial/torn/over-cap read
     * used to collapse to 0/fewer stems, so the merge rewrote the
     * manifest fresh-only and the swap deleted the .bak holding
     * the archive; prune with ns=0 then ranked by filename and
     * deleted manifest-protected strips. Unknown must block both
     * the merge-write and the feed prune. */
    {
        /* bak settled, proven absent: fresh manifest, known. */
        CHECK(picco_comics_manifest_read_known(true, true, false,
                                               false, false, false));
        /* bak settled, present, opened, complete to EOF: known. */
        CHECK(picco_comics_manifest_read_known(true, false, true,
                                               false, false, false));
        /* .bak restore blocked (unprobed): unknown. */
        CHECK(!picco_comics_manifest_read_known(false, true, false,
                                                false, false, false));
        CHECK(!picco_comics_manifest_read_known(false, false, true,
                                                false, false, false));
        /* Present but fopen failed: unknown, not empty. */
        CHECK(!picco_comics_manifest_read_known(true, false, false,
                                                false, false, false));
        /* Partial read (ferror mid-file): unknown. */
        CHECK(!picco_comics_manifest_read_known(true, false, true,
                                                true, false, false));
        /* Torn tail (no trailing newline / over-long line). */
        CHECK(!picco_comics_manifest_read_known(true, false, true,
                                                false, true, false));
        /* More valid stems than the buffer held: unknown. */
        CHECK(!picco_comics_manifest_read_known(true, false, true,
                                                false, false, true));
        /* Merge-write only on a known read with buffers in hand. */
        CHECK(picco_comics_manifest_merge_may(true, true));
        CHECK(!picco_comics_manifest_merge_may(false, true));
        CHECK(!picco_comics_manifest_merge_may(true, false));
        /* Feed prune: unknown read or OOM stems never prunes. */
        CHECK(picco_comics_feed_prune_may(true, true, true, 40));
        CHECK(picco_comics_feed_prune_may(true, true, true, 0));
        CHECK(!picco_comics_feed_prune_may(false, true, true, 0));
        CHECK(!picco_comics_feed_prune_may(false, true, true, 40));
        CHECK(!picco_comics_feed_prune_may(true, false, true, 0));
        /* Scratch OOM with a nonempty manifest: filename rank
         * would delete protected strips, so no prune. With a
         * known-empty manifest filename rank is the order. */
        CHECK(!picco_comics_feed_prune_may(true, true, false, 40));
        CHECK(picco_comics_feed_prune_may(true, true, false, 0));
        /* Cached-first only for a stale-RAM tap: the prefetch
         * stale-manifest refresh forces online, or it serves the
         * cached newest strip and new strips never appear. */
        CHECK(picco_comics_feed_try_cache_first(false, false));
        CHECK(!picco_comics_feed_try_cache_first(false, true));
        CHECK(!picco_comics_feed_try_cache_first(true, false));
        CHECK(!picco_comics_feed_try_cache_first(true, true));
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

    /* Cache prune victims follow display (manifest) order, not
     * filename rank: an old-dated throwback at the head of the
     * manifest ranks oldest by filename and the old filename-rank
     * prune deleted it right after download, while undated
     * 21000101-sentinel stems sorted newest and survived. */
    {
        char stems[3][32] = {"20200101-aaaaaaaa", "20261222-bbbbbbbb",
                             "20261221-cccccccc"};
        /* Filename order, newest first: sentinel, then dated. */
        char imgs[4][32] = {"21000101-dddddddd", "20261222-bbbbbbbb",
                            "20261221-cccccccc", "20200101-aaaaaaaa"};
        /* Keep 3: manifest strips survive, unlisted sentinel goes. */
        CHECK(!picco_comics_cache_prune_victim(stems, 3, imgs, 4, 3,
                                               3, NULL));
        CHECK(!picco_comics_cache_prune_victim(stems, 3, imgs, 4, 1,
                                               3, NULL));
        CHECK(!picco_comics_cache_prune_victim(stems, 3, imgs, 4, 2,
                                               3, NULL));
        CHECK(picco_comics_cache_prune_victim(stems, 3, imgs, 4, 0,
                                              3, NULL));
        /* The strip being shown is never pruned, even past cap. */
        CHECK(!picco_comics_cache_prune_victim(stems, 3, imgs, 4, 0,
                                               3, "21000101-dddddddd"));
        /* Manifest stems with no image don't eat keep slots. */
        char stems2[4][32] = {"20261223-eeeeeeee", "20261222-bbbbbbbb",
                              "20261221-cccccccc", "20261220-ffffffff"};
        char imgs2[3][32] = {"20261222-bbbbbbbb", "20261221-cccccccc",
                             "20261220-ffffffff"};
        CHECK(!picco_comics_cache_prune_victim(stems2, 4, imgs2, 3, 0,
                                               2, NULL));
        CHECK(!picco_comics_cache_prune_victim(stems2, 4, imgs2, 3, 1,
                                               2, NULL));
        CHECK(picco_comics_cache_prune_victim(stems2, 4, imgs2, 3, 2,
                                              2, NULL));
        /* No manifest (SMBC): plain filename order past the cap. */
        CHECK(!picco_comics_cache_prune_victim(NULL, 0, imgs, 4, 2,
                                               3, NULL));
        CHECK(picco_comics_cache_prune_victim(NULL, 0, imgs, 4, 3,
                                              3, NULL));
        /* Out-of-range index is never a victim. */
        CHECK(!picco_comics_cache_prune_victim(stems, 3, imgs, 4, 4,
                                               3, NULL));
        CHECK(!picco_comics_cache_prune_victim(stems, 3, imgs, 4, -1,
                                               3, NULL));
    }

    /* GIF fit: file + 6 B/px scratch + LZW must stay feasible.
     * A 1.5 MB strip at 480x500 used to alloc-fail NO_MEM and
     * retry forever; decode reduced instead. Past the cap is a
     * deterministic reject (.bad), never a retry. */
    {
        int rdw = 0, rdh = 0;
        CHECK(picco_comics_gif_fit(100 * 1024, 480, 500, &rdw, &rdh) &&
              rdw == 480 && rdh == 500);
        CHECK(picco_comics_gif_fit(1536 * 1024, 480, 500, &rdw, &rdh) &&
              rdw > 0 && rdw < 480 && rdh > 0 && rdh < 500 &&
              1536u * 1024u + 6u * (unsigned)(rdw * rdh) +
                  PICCO_COMICS_GIF_LZW_BYTES <= 1792u * 1024u);
        CHECK(!picco_comics_gif_fit(2 * 1024 * 1024, 480, 500,
                                    &rdw, &rdh));
        CHECK(!picco_comics_gif_fit(0, 480, 500, &rdw, &rdh));
    }

    /* Garfield-like GIF strip (720x206, left black right white):
     * decodes fitted, never OOM-blank. Harry 2026-12-22.
     * Rotated to fit 480x500: left half lands in the top band,
     * right half in the bottom band, full fitted height. The old
     * rx/ry mapping dropped columns past ih, so the bottom band
     * stayed blank white and the strip squished at the top. */
    {
        static const uint8_t gif[] = {71,73,70,56,55,97,208,2,206,0,129,0,0,0,0,0,255,255,255,0,0,0,0,0,0,44,0,0,0,0,208,2,206,0,64,8,255,0,1,8,28,72,176,160,193,131,8,19,42,92,200,176,161,195,135,16,35,74,156,72,177,162,197,139,24,51,106,76,24,160,163,199,143,32,67,138,28,73,178,164,201,147,40,83,170,92,201,178,165,203,151,48,99,202,156,73,179,38,201,141,56,115,234,220,201,179,167,207,159,64,131,34,180,73,180,168,209,163,72,147,42,93,202,180,233,72,161,80,163,74,157,74,181,170,85,156,78,179,106,221,202,181,171,215,175,68,175,138,29,75,182,172,217,179,17,193,170,93,203,182,173,219,183,44,209,202,157,75,183,174,221,141,112,243,234,221,203,183,175,205,187,128,3,11,30,60,215,175,225,195,136,19,235,37,204,184,177,227,199,58,21,75,158,76,185,178,81,200,152,51,107,222,92,208,178,231,207,160,67,131,228,76,186,180,105,187,162,83,171,94,221,247,180,235,215,176,167,178,158,77,187,54,215,216,184,115,235,214,104,187,183,239,223,53,119,11,31,78,92,33,240,227,200,147,151,44,206,188,185,112,229,208,163,31,119,78,189,250,105,233,216,179,179,182,206,189,59,100,237,224,195,91,255,246,78,190,60,96,241,232,211,27,54,207,190,189,89,245,240,227,187,117,79,191,190,108,249,248,243,111,181,207,191,127,79,253,0,6,152,148,127,4,22,136,145,128,8,38,56,147,129,12,54,248,144,130,16,70,168,146,131,20,86,104,144,132,24,102,24,146,133,28,86,168,225,135,25,118,40,34,131,32,150,8,225,136,40,250,103,226,138,2,166,232,98,125,44,198,152,223,139,52,178,39,227,141,240,213,168,163,119,56,246,40,222,142,64,86,231,227,144,217,5,105,36,115,68,38,9,221,145,76,62,167,228,147,192,53,41,37,110,80,86,217,219,148,88,186,102,229,150,179,101,233,37,105,92,134,153,218,151,100,102,38,230,153,159,149,169,166,99,104,182,73,217,154,112,14,230,230,156,137,197,105,231,93,116,230,233,215,157,124,22,166,231,159,121,245,41,232,123,128,22,218,214,160,136,138,101,232,162,106,37,234,40,85,140,70,218,213,163,148,66,37,233,165,89,85,170,233,79,152,118,186,212,166,160,238,228,233,168,71,133,106,42,94,164,166,26,220,169,172,90,164,234,171,50,181,255,42,235,68,176,214,234,210,172,184,62,104,235,174,41,229,234,235,66,188,6,107,210,175,196,30,36,236,177,34,21,171,236,64,200,54,235,209,178,203,58,235,44,180,202,74,219,44,181,197,90,139,44,182,196,106,123,44,183,191,122,43,44,184,190,138,27,44,185,185,154,203,43,186,184,170,187,43,187,179,186,107,43,188,178,202,91,43,189,173,218,11,43,190,172,234,251,42,191,167,250,171,42,192,166,10,156,42,193,161,26,76,42,194,160,42,60,42,195,155,58,236,41,196,154,74,220,41,197,149,90,140,41,198,148,106,124,41,199,143,122,44,41,200,142,138,28,41,201,137,154,204,40,202,136,170,188,40,203,131,186,108,40,204,130,202,92,40,205,125,218,12,40,206,124,234,252,39,207,119,250,172,39,208,118,10,157,39,209,113,26,77,39,210,112,42,61,39,211,107,58,237,38,212,106,74,221,38,213,101,90,141,38,214,100,106,125,38,215,95,122,45,38,216,94,138,29,38,217,89,154,205,37,218,88,170,189,37,219,83,186,109,37,220,82,202,93,37,221,77,218,13,37,222,76,234,255,253,36,223,71,250,173,36,224,70,10,158,36,225,65,26,78,36,226,64,42,62,36,227,59,58,238,35,228,58,74,222,35,229,53,90,142,35,230,52,106,126,35,231,47,122,46,35,232,46,138,30,35,233,41,154,206,34,234,40,170,190,34,235,35,186,110,34,236,34,202,94,34,237,29,218,14,34,238,28,234,254,33,239,22,250,174,33,240,30,10,143,33,241,20,26,127,60,242,13,42,47,33,243,205,59,127,34,244,6,74,63,61,245,4,90,175,32,246,5,106,159,32,247,217,123,223,34,248,253,137,63,62,249,246,153,31,32,250,252,169,15,32,251,233,187,63,35,252,244,201,63,63,253,237,217,143,31,254,238,233,47,31,255,249,243,95,142,0,104,30,1,14,144,128,228,49,160,122,16,88,30,5,166,135,129,9,116,224,143,32,216,29,9,78,144,130,214,177,96,120,48,200,29,13,130,135,131,25,244,96,145,64,72,29,17,142,144,132,205,49,33,118,80,232,28,21,74,135,133,41,116,225,146,96,88,28,25,206,144,134,195,177,161,114,112,72,28,29,38,135,135,57,244,225,116,255,128,184,27,33,14,145,136,185,49,98,148,144,152,68,37,250,134,137,77,116,162,109,160,72,37,41,78,145,138,176,177,226,21,177,168,37,45,210,134,139,175,241,226,23,193,120,29,49,110,135,140,166,49,227,25,209,8,38,53,170,134,141,165,113,227,27,225,200,25,57,142,137,142,155,177,163,104,240,152,71,61,130,134,143,154,241,227,31,1,137,25,65,166,137,144,223,49,228,120,16,249,24,69,46,146,145,141,113,100,101,32,201,38,73,78,134,146,145,180,164,100,48,201,24,77,110,146,147,114,242,100,157,64,41,24,81,142,146,148,231,49,229,97,80,25,24,85,174,146,149,120,114,229,158,96,137,26,89,182,134,150,117,177,229,45,113,233,39,93,46,134,151,189,244,37,92,128,25,76,97,206,135,152,104,49,102,160,144,121,22,101,14,147,153,132,114,230,161,160,89,22,105,30,147,154,99,177,230,52,177,169,40,109,174,133,155,217,244,102,163,192,121,21,113,142,147,156,85,49,39,88,208,105,21,117,126,133,157,233,116,231,164,224,121,31,121,238,135,158,82,177,231,109,240,25,82,21,125,222,147,159,66,241,167,86,0,106,41,129,58,133,160,1,53,104,83,16,26,20,133,46,148,161,156,114,232,167,32,234,19,137,78,148,162,60,177,168,82,48,250,31,141,34,133,163,25,245,104,169,64,26,25,145,94,134,164,57,49,233,73,81,138,42,149,254,133,165,45,117,41,77,96,26,83,153,202,36,32,0,59};
        static uint8_t gray[480 * 500];
        static uint32_t sums[480 * 500];
        static uint16_t counts[480 * 500];
        static uint8_t lzw[PICCO_COMICS_GIF_LZW_BYTES];
        CHECK(picco_comics_gif_gray(gif, sizeof(gif), gray, 480, 500,
                                    sums, counts, lzw));
        /* No LZW scratch = clean reject, never a stack fallback:
         * the tables as locals overflowed the worker stacks. */
        CHECK(!picco_comics_gif_gray(gif, sizeof(gif), gray, 480, 500,
                                     sums, counts, NULL));
        int dark = 0, light = 0;
        for (int i = 0; i < 480 * 500; i++) {
            if (gray[i] < 64) dark++;
            if (gray[i] > 192) light++;
        }
        CHECK(dark > 10000 && light > 10000);
        /* Band coverage at the fitted column centre (x=240):
         * top band black (left half), bottom band white but
         * actually covered — hole-fill must not leave the fitted
         * rect blank, and no black may leak into the bottom. */
        int top_dark = 0, bot_dark = 0, bot_light = 0;
        int top_covered = 0, bot_covered = 0;
        for (int y = 10; y < 110; y++) {
            if (gray[y * 480 + 240] < 64) top_dark++;
            if (counts[y * 480 + 240]) top_covered++;
        }
        for (int y = 390; y < 490; y++) {
            if (gray[y * 480 + 240] < 64) bot_dark++;
            if (gray[y * 480 + 240] > 192) bot_light++;
            /* White-on-white: counts prove the bottom band was
             * actually painted, not just left blank. */
            if (counts[y * 480 + 240]) bot_covered++;
        }
        CHECK(top_dark > 90 && top_covered > 90);
        CHECK(bot_dark == 0 && bot_light > 90 && bot_covered > 90);
        /* Whole fitted rect (x 168..311, full height) covered:
         * no white holes inside the black top half. */
        int holes = 0;
        for (int y = 0; y < 240; y++)
            for (int x = 175; x < 305; x++)
                if (gray[y * 480 + x] > 192) holes++;
        CHECK(holes == 0);
        CHECK(!picco_comics_gif_gray(gif, 40, gray, 480, 500,
                                     sums, counts, lzw));
        char url[160] =
            "https://featureassets.gocomics.com/assets/x"
            "?optimizer=image&width=2800&quality=85";
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strstr(url, "width=0720") != NULL);
        CHECK(strstr(url, "quality=70") != NULL);
        /* quality=100 is three digits: the two-digit check let
         * it through uncapped. Only whole query params rewrite:
         * "maxwidth=" / a path "width=" must not eat the cap (or
         * be mangled) while the real width= stays 2800. An
         * uppercase HTTP scheme upgrades like lowercase. */
        strcpy(url, "https://featureassets.gocomics.com/assets/x"
                    "?optimizer=image&width=2800&quality=100");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strstr(url, "quality=070") != NULL);
        strcpy(url, "https://example.com/a.jpg"
                    "?maxwidth=2800&width=2800&quality=85");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strstr(url, "maxwidth=2800") != NULL);
        CHECK(strstr(url, "&width=0720") != NULL);
        strcpy(url, "https://example.com/width=2800-strip.jpg");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strcmp(url,
                     "https://example.com/width=2800-strip.jpg") == 0);
        strcpy(url, "HTTP://example.com/strip.jpg");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strcmp(url, "https://example.com/strip.jpg") == 0);
        /* A hostile digit run must not overflow the value. */
        strcpy(url, "https://example.com/a.jpg?width="
                    "99999999999999999999999999&quality="
                    "99999999999999999999999999");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strstr(url, "width=00000000000000000000000720") != NULL);
        CHECK(strstr(url, "quality=00000000000000000000000070") != NULL);
        /* Wix path transforms (Extra Fab feed, real URL shape)
         * bypassed the cap: w_1000,h_1000,q_80 downloaded
         * 536KB where the capped 720/q70 is 356KB. Cap w_/h_
         * at 720 and q_ at 70, scaling w/h together so a
         * fill crop keeps its aspect instead of cutting the
         * strip. Filenames/slugs that merely look like params
         * (w_1000.png, w_1000-strip) must not rewrite. */
        strcpy(url, "https://static.wixstatic.com/media/904535_x~mv2.png"
                    "/v1/fit/w_1000,h_1000,al_c,q_80/file.png");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strstr(url, "/fit/w_0720,h_0720,al_c,q_70/") != NULL);
        strcpy(url, "https://static.wixstatic.com/media/x.jpg"
                    "/v1/fill/w_1200,h_600,al_c,q_85,enc_avif/file.jpg");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strstr(url, "/fill/w_0720,h_360,al_c,q_70/") != NULL);
        strcpy(url, "https://static.wixstatic.com/media/x.png"
                    "/v1/fit/w_400,h_300,q_60/file.png");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strstr(url, "/fit/w_400,h_300,q_60/") != NULL);
        strcpy(url, "https://example.com/comics/w_1000.png");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strcmp(url, "https://example.com/comics/w_1000.png") == 0);
        strcpy(url, "https://example.com/comics/w_1000-strip,q_99.png");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strcmp(url,
                     "https://example.com/comics/w_1000-strip,q_99.png") == 0);
        /* enc_avif removal frees the room the scheme upgrade
         * needs: a near-cap http Wix URL must still upgrade
         * instead of being rejected as not-https. */
        {
            char tight[70];   /* exactly full: no room to upgrade */
            strcpy(tight, "http://static.wixstatic.com/media/x.png"
                          "/v1/fill/enc_avif,w_1000/x.png");
            picco_comics_img_url_fix(tight, sizeof(tight));
            CHECK(strncmp(tight, "https://", 8) == 0);
            CHECK(strstr(tight, "enc_avif") == NULL);
        }
        /* Sole enc_avif transform has no comma to key on; it
         * survived and Wix served undecodable AVIF. */
        strcpy(url, "https://static.wixstatic.com/media/x~mv2.png"
                    "/v1/fill/enc_avif/x.png");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strcmp(url, "https://static.wixstatic.com/media/"
                          "x~mv2.png/v1/fill/x.png") == 0);
        /* Duplicated optimizer params resolve last-wins on
         * common CDNs: cap every occurrence, not just the
         * first, or width=100&width=2800 still fetches huge. */
        strcpy(url, "https://example.com/a.jpg?width=100&width=2800"
                    "&quality=50&quality=100");
        picco_comics_img_url_fix(url, sizeof(url));
        CHECK(strstr(url, "width=2800") == NULL);
        CHECK(strstr(url, "quality=100") == NULL);
        CHECK(strstr(url, "width=100&width=0720") != NULL);
    }

    /* Transparent GIF (100x100, left black, right transparent)
     * upscaled to 200x200: transparency composites on white, it
     * must not be hole-filled from the black left neighbour
     * (hole-fill smeared black across the whole right half). */
    {
        static const uint8_t gif[] = {
            71,73,70,56,57,97,100,0,100,0,129,0,0,0,0,0,
            255,255,255,0,0,0,0,0,0,33,249,4,1,0,0,1,
            0,44,0,0,0,0,100,0,100,0,64,8,255,0,1,8,
            28,72,176,160,193,131,8,19,22,12,192,176,161,195,135,16,
            35,74,156,248,80,161,197,139,24,9,82,220,200,177,163,195,
            140,32,67,46,244,72,178,228,71,145,40,51,154,92,73,50,
            165,75,139,44,99,110,124,73,243,160,204,155,17,107,234,28,
            136,179,103,195,157,59,125,250,4,170,83,104,79,162,53,141,
            226,68,74,83,233,77,166,47,157,202,132,234,82,106,76,170,
            41,173,178,196,138,82,235,74,174,34,189,154,4,27,82,108,
            73,178,32,205,182,68,139,81,173,71,182,109,221,114,132,123,
            81,238,92,186,10,237,206,196,155,80,47,69,190,125,253,74,
            4,140,80,240,96,194,6,13,231,68,60,82,241,73,198,60,
            29,63,134,12,64,242,100,200,150,127,82,22,152,153,225,102,
            206,157,63,87,14,253,185,115,0,209,166,81,147,222,156,186,
            244,106,202,173,89,191,198,60,155,113,108,216,181,17,223,166,
            157,89,117,111,215,191,101,7,199,61,156,183,101,223,199,129,
            39,23,190,156,120,115,227,146,145,71,87,62,157,121,117,231,
            215,161,59,150,190,157,122,119,235,223,177,135,88,215,174,152,
            123,121,239,231,193,167,23,191,158,188,97,243,239,209,199,87,
            63,159,125,125,247,130,225,231,151,191,159,126,127,251,255,225,
            231,151,126,3,242,87,160,127,7,2,152,160,128,122,17,216,
            160,129,15,34,24,161,130,19,50,104,151,131,23,66,152,161,
            132,27,82,216,161,133,114,97,24,162,134,35,114,88,162,135,
            39,130,232,86,64,0,59,
        };
        static uint8_t gray[200 * 200];
        static uint32_t sums[200 * 200];
        static uint16_t counts[200 * 200];
        static uint8_t lzw[PICCO_COMICS_GIF_LZW_BYTES];
        CHECK(picco_comics_gif_gray(gif, sizeof(gif), gray, 200, 200,
                                    sums, counts, lzw));
        CHECK(gray[100 * 200 + 50] < 64);    /* opaque black left */
        CHECK(gray[100 * 200 + 150] > 192);  /* transparent = white */
        CHECK(gray[100 * 200 + 199] > 192);
    }

    /* Tiny interlaced GIFs (ih 2/3/4, rows 0/64/128/192,
     * PIL-validated): pass starts 4 and 2 fall past the image,
     * so the pass advance must skip whole passes. A single
     * if-advance mapped ih=4 stream rows to y 0,4,2,1 — row 3
     * hole-filled from row 2 and the 192 row lost. */
    {
        static const uint8_t gif2[] = {
            71,73,70,56,55,97,2,0,2,0,129,0,0,0,0,0,
            64,64,64,0,0,0,0,0,0,44,0,0,0,0,2,0,
            2,0,64,8,7,0,1,0,8,16,32,32,0,59};
        static const uint8_t gif3[] = {
            71,73,70,56,55,97,2,0,3,0,129,0,0,0,0,0,
            64,64,64,128,128,128,0,0,0,44,0,0,0,0,2,0,
            3,0,64,8,9,0,1,0,16,32,32,64,128,128,0,59};
        static const uint8_t gif4[] = {
            71,73,70,56,55,97,2,0,4,0,129,0,0,0,0,0,
            64,64,64,128,128,128,192,192,192,44,0,0,0,0,2,0,
            4,0,64,8,12,0,1,0,16,32,32,64,128,1,3,2,
            2,0,59};
        uint8_t gray[8];
        uint32_t sums[8];
        uint16_t counts[8];
        static uint8_t lzw[PICCO_COMICS_GIF_LZW_BYTES];
        CHECK(picco_comics_gif_gray(gif2, sizeof(gif2), gray, 2, 2,
                                    sums, counts, lzw));
        CHECK(gray[0] == 0 && gray[2] == 64);
        CHECK(picco_comics_gif_gray(gif3, sizeof(gif3), gray, 2, 3,
                                    sums, counts, lzw));
        CHECK(gray[0] == 0 && gray[2] == 64 && gray[4] == 128);
        CHECK(picco_comics_gif_gray(gif4, sizeof(gif4), gray, 2, 4,
                                    sums, counts, lzw));
        CHECK(gray[0] == 0 && gray[2] == 64 && gray[4] == 128 &&
              gray[6] == 192);
    }

    {   /* Sniff keep/reject: a baseline JPEG whose SOF sits past
         * the 64 KB head (one max-size EXIF segment) sniffs
         * UNKNOWN; rejecting it .bad-cached a good strip forever.
         * Keep on SOI magic (render verdict still mark-bads a
         * truly progressive/corrupt file); proven-progressive and
         * non-image bytes still reject. */
        static const uint8_t soi[2] = {0xFF, 0xD8};
        static const uint8_t png_magic[2] = {0x89, 'P'};
        static const uint8_t html[2] = {'<', '!'};
        CHECK(picco_comics_sniff_decodable(PICCO_IMG_JPEG, false,
                                           soi, 2));
        CHECK(picco_comics_sniff_decodable(PICCO_IMG_PNG, false,
                                           png_magic, 2));
        CHECK(picco_comics_sniff_decodable(PICCO_IMG_PNG_INTERLACED,
                                           false, png_magic, 2));
        CHECK(picco_comics_sniff_decodable(PICCO_IMG_UNKNOWN, true,
                                           html, 2)); /* GIF */
        CHECK(picco_comics_sniff_decodable(PICCO_IMG_UNKNOWN, false,
                                           soi, 2));
        CHECK(!picco_comics_sniff_decodable(PICCO_IMG_JPEG_OTHER,
                                            false, soi, 2));
        CHECK(!picco_comics_sniff_decodable(PICCO_IMG_UNKNOWN, false,
                                            html, 2));
        CHECK(!picco_comics_sniff_decodable(PICCO_IMG_UNKNOWN, false,
                                            soi, 1));
        CHECK(!picco_comics_sniff_decodable(PICCO_IMG_UNKNOWN, false,
                                            NULL, 0));
        /* picco_img_sniff itself (moved from the excised
         * manga-download module 2026-12-29, behaviour identical):
         * baseline vs progressive SOF, PNG interlace byte, GIF,
         * truncated/NULL heads. */
        static const uint8_t jpg_base[6] = {0xFF, 0xD8, 0xFF, 0xC0, 0, 8};
        static const uint8_t jpg_prog[6] = {0xFF, 0xD8, 0xFF, 0xC2, 0, 8};
        uint8_t png[29] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
                           0, 0, 0, 13, 'I', 'H', 'D', 'R'};
        static const uint8_t gif[13] = "GIF89a\x01\x00\x01\x00\x00\x00\x00";
        CHECK(picco_img_sniff(jpg_base, 6) == PICCO_IMG_JPEG);
        CHECK(picco_img_sniff(jpg_prog, 6) == PICCO_IMG_JPEG_OTHER);
        CHECK(picco_img_sniff(png, 29) == PICCO_IMG_PNG);
        png[28] = 1;
        CHECK(picco_img_sniff(png, 29) == PICCO_IMG_PNG_INTERLACED);
        CHECK(picco_img_sniff(gif, 13) == PICCO_IMG_GIF);
        CHECK(picco_img_sniff(soi, 2) == PICCO_IMG_UNKNOWN);
        /* Fill bytes walking the marker to the head's last byte:
         * the segment length is past the buffer, and sniff read
         * it anyway (heap OOB on the 64 KB caller buffer).
         * Exact-size malloc so ASan catches a regression. */
        uint8_t *fill = malloc(6);
        static const uint8_t fill_src[6] =
            {0xFF, 0xD8, 0xFF, 0xFF, 0xFF, 0xC0};
        memcpy(fill, fill_src, 6);
        CHECK(picco_img_sniff(fill, 6) == PICCO_IMG_UNKNOWN);
        free(fill);
        CHECK(picco_img_sniff(NULL, 0) == PICCO_IMG_UNKNOWN);
        CHECK(picco_img_sniff(html, 2) == PICCO_IMG_UNKNOWN);
    }

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("all comics tests passed\n");
    return 0;
}
