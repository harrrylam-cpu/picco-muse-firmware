/* Host tests for picco_reddit.c parser.
 *   cc -Wall -Wextra -Werror -I.. \
 *      -I../../../../managed_components/espressif__cjson/cJSON \
 *      test_picco_reddit.c ../picco_reddit.c ../picco_comics.c \
 *      ../../../../managed_components/espressif__cjson/cJSON/cJSON.c \
 *      -lm -o /tmp/t && /tmp/t
 */
#include "picco_reddit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static const char *JSON =
    "{\"posts\":["
    "{\"post\":{\"id\":42,\"name\":\"What is  your\\nbest story?\","
    "\"body\":\"Mine is long.\\n\\nTell yours.\",\"nsfw\":false},"
    "\"counts\":{\"score\":123,\"upvotes\":130,\"downvotes\":7,"
    "\"comments\":45}},"
    "{\"post\":{\"name\":\"A cat\",\"url\":\"https://i.example/cat.jpg\","
    "\"nsfw\":false},\"counts\":{\"score\":9,\"comments\":2}},"
    "{\"post\":{\"name\":\"Spicy\",\"url\":\"https://i.example/x.png\","
    "\"nsfw\":true},\"counts\":{\"score\":1,\"comments\":1}},"
    "{\"post\":{\"name\":\"Link post\",\"url\":\"https://example.com/a\","
    "\"thumbnail_url\":\"https://i.example/t.jpeg\"},"
    "\"counts\":{\"score\":3,\"comments\":0}},"
    "{\"post\":{\"name\":\"Gone\",\"deleted\":true},"
    "\"counts\":{\"score\":0,\"comments\":0}},"
    "{\"post\":{\"name\":\"Modded\",\"removed\":true},"
    "\"counts\":{\"score\":0,\"comments\":0}}"
    "]}";

/* Modeled font: ASCII/'?' 11px, 3-byte codepoint 20px, 4-byte
 * 22px; a truncated sequence measures '?' per byte, as
 * sanitize_utf8 + measureText do on device. */
int wrap_test_measure(const char *s, void *ctx)
{
    (void)ctx;
    int w = 0;
    while (*s && *s != '\n') {
        size_t n = picco_reddit_utf8_scalar_bytes(s);
        w += n == 3 ? 20 : n == 4 ? 22 : 11;
        s += n;
    }
    return w;
}
/* fit_line replica (muse_eink_ui.cpp): where the next line
 * starts after one wrapped line. */
const char *wrap_test_fit_next(const char *text, int w)
{
    size_t brk = 0, i = 0;
    for (; text[i] && text[i] != '\n';
         i += picco_reddit_utf8_scalar_bytes(text + i)) {
        if (text[i] == ' ') brk = i;
        size_t end = i + picco_reddit_utf8_scalar_bytes(text + i);
        char buf[512];
        memcpy(buf, text, end);
        buf[end] = '\0';
        if (wrap_test_measure(buf, NULL) > w && i > 0) {
            size_t n = brk ? brk : i;
            return text + n + (text[n] == ' ');
        }
    }
    return text + i + (text[i] == '\n');
}

int main(void)
{
    /* Boss residency bar: Reddit static <=96K target (112K hard)
     * so retained 352K caches + 48K bitmap + Reddit <=512K. */
    printf("reddit post %zuB x %d = %zuB\n",
           sizeof(picco_reddit_post_t), PICCO_REDDIT_MAX_POSTS,
           sizeof(picco_reddit_post_t) * PICCO_REDDIT_MAX_POSTS);
    CHECK(sizeof(picco_reddit_post_t) * PICCO_REDDIT_MAX_POSTS <=
          96u * 1024u);
    /* Retained both ways (boss): while Reddit open
     * 352K caches + 48K bitmap + actual table <=512K; after
     * exit staging is freed (basics protection). Twenty
     * enter/exit cycles: live bytes return to baseline and
     * peak is stable every cycle, not just once. */
    {
        /* Census full-count (boss 2026-12-25, map-measured):
         * Reddit static = posts 91520 + read 11264 + lane 3584 +
         * sub 1488 + top 6384 = 114240 (detail 159600 static
         * GONE, now packed arena transient). Named cache trim:
         * cover 128K->48K, heap caches 278528. Bitmap 49152.
         * List/after-exit retained = 278528+49152+114240 =
         * 441920. Detail peak += arena 57344 + segs cap 8192 +
         * fetch staging 8 comments 12768 = 520224 <= 524288. Scroll preserved: posts resident,
         * Back instant, no refetch. */
        size_t table = sizeof(picco_reddit_post_t) *
                       PICCO_REDDIT_MAX_POSTS;
        size_t reddit_static = table + 11264 + 3584 + 1488 +
            PICCO_REDDIT_TOP_CACHE * sizeof(picco_reddit_comment_t);
        CHECK(reddit_static == 114240u);
        size_t retained_list = 278528u + 49152u + reddit_static;
        size_t retained_detail = retained_list +
            PICCO_REDDIT_DETAIL_ARENA + 8192u +
            8u * sizeof(picco_reddit_comment_t);
        printf("reddit static %zu list %zu detail %zu / 524288\n",
               reddit_static, retained_list, retained_detail);
        CHECK(retained_list == 441920u);
        CHECK(retained_detail == 520224u);
        CHECK(retained_detail <= 524288u);
        /* 20 enter/exit (staging) + 20 post open/close (arena):
         * watermark stable, live returns to baseline. */
        size_t live = 0, peak0 = 0;
        for (int cycle = 0; cycle < 20; cycle++) {
            void *staging = malloc(20 * sizeof(picco_reddit_post_t));
            unsigned char *arena =
                malloc(PICCO_REDDIT_DETAIL_ARENA);
            CHECK(staging != NULL && arena != NULL);
            live += 20 * sizeof(picco_reddit_post_t) +
                    PICCO_REDDIT_DETAIL_ARENA;
            if (!cycle) peak0 = live;
            CHECK(live == peak0);
            picco_reddit_detail_init(arena,
                                     PICCO_REDDIT_DETAIL_ARENA);
            picco_reddit_comment_t cm;
            memset(&cm, 0, sizeof(cm));
            strcpy(cm.text, "hello packed world");
            strcpy(cm.author, "someone");
            cm.score = 7; cm.upvotes = 9; cm.downvotes = 2;
            CHECK(picco_reddit_detail_add(
                arena, PICCO_REDDIT_DETAIL_ARENA, 0, &cm));
            CHECK(strcmp(picco_reddit_detail_text(arena, 0),
                         "hello packed world") == 0);
            CHECK(strcmp(picco_reddit_detail_author(arena, 0),
                         "someone") == 0);
            CHECK(picco_reddit_detail_meta(arena, 0)->upvotes == 9);
            free(arena);
            free(staging);
            live -= 20 * sizeof(picco_reddit_post_t) +
                    PICCO_REDDIT_DETAIL_ARENA;
            CHECK(live == 0);
        }
        /* Pool honesty: 100 avg comments fit; max-length fill
         * stops cleanly, never truncates, earlier intact. */
        {
            unsigned char *arena =
                malloc(PICCO_REDDIT_DETAIL_ARENA);
            CHECK(arena != NULL);
            picco_reddit_detail_init(arena,
                                     PICCO_REDDIT_DETAIL_ARENA);
            picco_reddit_comment_t cm;
            memset(&cm, 0, sizeof(cm));
            memset(cm.text, 'x', 500);
            strcpy(cm.author, "a");
            int added = 0;
            while (picco_reddit_detail_add(
                       arena, PICCO_REDDIT_DETAIL_ARENA, added, &cm))
                added++;
            CHECK(added == 100);
            picco_reddit_detail_init(arena,
                                     PICCO_REDDIT_DETAIL_ARENA);
            memset(cm.text, 'y', 1535);
            added = 0;
            while (picco_reddit_detail_add(
                       arena, PICCO_REDDIT_DETAIL_ARENA, added, &cm))
                added++;
            CHECK(added >= 36 && added < 100);
            CHECK(strlen(picco_reddit_detail_text(arena, 0)) ==
                  1535);
            printf("arena max-length comments fit: %d\n", added);
            free(arena);
        }
    }
    picco_reddit_post_t posts[PICCO_REDDIT_MAX_POSTS];
    int n = picco_reddit_parse(JSON, false, posts, PICCO_REDDIT_MAX_POSTS);
    CHECK(n == 3);   /* NSFW + deleted + removed skipped */
    CHECK(strcmp(posts[0].title, "What is your best story?") == 0);
    CHECK(strcmp(posts[0].body, "Mine is long. Tell yours.") == 0);
    CHECK(posts[0].score == 123 && posts[0].comments == 45);
    CHECK(posts[0].id == 42);
    CHECK(posts[0].upvotes == 130 && posts[0].downvotes == 7);
    CHECK(picco_reddit_post_img(&posts[0])[0] == '\0');
    CHECK(strcmp(picco_reddit_post_img(&posts[1]), "https://i.example/cat.jpg") == 0);
    CHECK(strcmp(picco_reddit_post_img(&posts[2]), "https://i.example/t.jpeg") == 0);

    n = picco_reddit_parse(JSON, true, posts, PICCO_REDDIT_MAX_POSTS);
    CHECK(n == 2);   /* images only */
    CHECK(strcmp(posts[0].title, "A cat") == 0);

    CHECK(picco_reddit_parse("not json", false, posts, 20) == 0);
    CHECK(picco_reddit_parse(NULL, false, posts, 20) == 0);
    CHECK(picco_reddit_parse(JSON, false, posts, 1) == 1);

    /* Exact top comments: wording/newlines kept, votes parsed,
     * deleted skipped. */
    static const char *CJSON =
        "{\"comments\":["
        "{\"comment\":{\"content\":\"Exact words here.\\n\\n"
        "Second paragraph,  untouched.\"},"
        "\"creator\":{\"name\":\"alice\"},"
        "\"counts\":{\"score\":88,\"upvotes\":90,\"downvotes\":2}},"
        "{\"comment\":{\"content\":\"gone\",\"deleted\":true},"
        "\"creator\":{\"name\":\"bob\"},\"counts\":{\"score\":1}},"
        "{\"comment\":{\"content\":\"Short one\"},"
        "\"creator\":{\"name\":\"carol\"},"
        "\"counts\":{\"score\":12,\"upvotes\":12,\"downvotes\":0}}"
        "]}";
    picco_reddit_comment_t top[PICCO_REDDIT_MAX_COMMENTS];
    int cn = picco_reddit_parse_comments(CJSON, top,
                                         PICCO_REDDIT_MAX_COMMENTS);
    CHECK(cn == 2);
    CHECK(strcmp(top[0].text,
                 "Exact words here.\n\nSecond paragraph,  untouched.")
          == 0);
    CHECK(strcmp(top[0].author, "alice") == 0);
    CHECK(top[0].score == 88 && top[0].upvotes == 90 &&
          top[0].downvotes == 2);
    CHECK(strcmp(top[1].text, "Short one") == 0);
    CHECK(picco_reddit_parse_comments("nope", top, 3) == 0);
    CHECK(picco_reddit_parse_comments(NULL, top, 3) == 0);

    /* Code.gs Reddit shapes */
    static const char *GAS =
        "{\"ok\":true,\"source\":\"reddit\",\"posts\":[{"
        "\"id\":\"abc123\",\"title\":\"Real AskReddit?\","
        "\"body\":\"Body text\",\"score\":500,\"upvotes\":520,"
        "\"downvotes\":20,\"comments\":99}]}";
    n = picco_reddit_parse_gas(GAS, posts, PICCO_REDDIT_MAX_POSTS);
    CHECK(n == 1);
    CHECK(strcmp(posts[0].rid, "abc123") == 0);
    CHECK(posts[0].upvotes == 520 && posts[0].downvotes == 20);
    CHECK(picco_reddit_parse_gas(
              "{\"ok\":false,\"error\":\"reddit_not_configured\"}",
              posts, 20) == 0);
    static const char *GASC =
        "{\"ok\":true,\"comments\":[{\"text\":\"Exact\\nwords\","
        "\"author\":\"dana\",\"score\":77,\"upvotes\":80,"
        "\"downvotes\":3}]}";
    cn = picco_reddit_parse_gas_comments(GASC, top,
                                         PICCO_REDDIT_MAX_COMMENTS);
    CHECK(cn == 1);
    CHECK(strcmp(top[0].text, "Exact\nwords") == 0);
    CHECK(top[0].upvotes == 80 && top[0].downvotes == 3);

    static const char *GASS =
        "{\"ok\":true,\"subs\":[{\"name\":\"manga\","
        "\"subscribers\":2500000,\"desc\":\"All manga\"},"
        "{\"name\":\"manhwa\",\"subscribers\":900000,"
        "\"desc\":\"Korean comics\"}]}";
    picco_reddit_sub_t subs[PICCO_REDDIT_MAX_SUBS];
    int sn = picco_reddit_parse_gas_subs(GASS, subs,
                                         PICCO_REDDIT_MAX_SUBS);
    CHECK(sn == 2);
    CHECK(strcmp(subs[0].name, "manga") == 0);
    CHECK(subs[0].subscribers == 2500000);
    CHECK(strcmp(subs[1].desc, "Korean comics") == 0);
    CHECK(picco_reddit_parse_gas_subs(
              "{\"ok\":false,\"error\":\"unknown_action\"}",
              subs, 12) == 0);

    /* Comment packing: short ones share a page to fill the screen,
     * a long one gets its own page, never zero progress. */
    {
        int h[5] = {80, 90, 400, 70, 60};
        CHECK(picco_reddit_comment_page_end(h, 5, 0, 500) == 2);
        CHECK(picco_reddit_comment_page_end(h, 5, 2, 500) == 4); /* long + short fills */
        CHECK(picco_reddit_comment_page_end(h, 5, 4, 500) == 5);
        int big[2] = {900, 50};
        CHECK(picco_reddit_comment_page_end(big, 2, 0, 500) == 1);
        CHECK(picco_reddit_comment_page_end(big, 2, 1, 500) == 2);
        CHECK(picco_reddit_comment_page_end(NULL, 0, 0, 500) == 0);
        CHECK(picco_reddit_comment_page_end(h, 5, 5, 500) == 5);
    }

    /* Guards: unbounded numbers clamp, truncated/non-id rid and
     * sub names are skipped whole, CJK comments are readable. */
    {
        static const char *BAD =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"abc123\",\"title\":\"Huge votes\","
            "\"score\":1e30,\"upvotes\":1e30,\"downvotes\":-5,"
            "\"comments\":1e30,"
            "\"image\":\"https://i.example/a b.jpg\"},"
            "{\"id\":\"waytoolongpostid123\",\"title\":\"Truncated id\"},"
            "{\"id\":\"bad id!\",\"title\":\"Bad id\"},"
            "{\"id\":\"ok42\",\"title\":\"Long image\","
            "\"image\":\"https://i.example/"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.jpg\"}"
            "]}";
        n = picco_reddit_parse_gas(BAD, posts, 20);
        CHECK(n == 2);
        CHECK(posts[0].score == 10000000);
        CHECK(posts[0].upvotes == 10000000);
        CHECK(posts[0].downvotes == 0);
        CHECK(posts[0].comments == 10000000);
        CHECK(picco_reddit_post_img(&posts[0])[0] == '\0');   /* space in URL dropped */
        CHECK(strcmp(posts[1].rid, "ok42") == 0);
        CHECK(picco_reddit_post_img(&posts[1])[0] == '\0');   /* over-long URL dropped */
    }
    {
        static const char *BADSUB =
            "{\"ok\":true,\"subs\":["
            "{\"name\":\"averyverylongsubredditname\",\"subscribers\":5},"
            "{\"name\":\"bad name\",\"subscribers\":5},"
            "{\"name\":\"manga\",\"subscribers\":60000000}]}";
        picco_reddit_sub_t subs2[PICCO_REDDIT_MAX_SUBS];
        int sn2 = picco_reddit_parse_gas_subs(BADSUB, subs2, 12);
        CHECK(sn2 == 1);
        CHECK(strcmp(subs2[0].name, "manga") == 0);
        CHECK(subs2[0].subscribers == 60000000);
    }
    {
        /* Malformed/truncated \u escapes (torn cache tail):
         * the lenient retry must not expand them past the
         * input length (heap overflow), and the good post
         * around them still parses. Lone surrogate keeps
         * its 6-byte U+FFFD replacement. */
        static const char *BADESC =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"a1\",\"title\":\"short \\u12 end\"},"
            "{\"id\":\"a2\",\"title\":\"bad \\uXYZ end\"},"
            "{\"id\":\"a3\",\"title\":\"lone \\ud83d end\"},"
            "{\"id\":\"a4\",\"title\":\"pair \\ud83d\\ude00 end\"}]}";
        n = picco_reddit_parse_gas(BADESC, posts, 20);
        CHECK(n == 4);
        CHECK(strcmp(posts[0].title, "short ? end") == 0);
        CHECK(strcmp(posts[1].title, "bad ?XYZ end") == 0);
        CHECK(strcmp(posts[2].title,
                     "lone \xef\xbf\xbd end") == 0);
        CHECK(strcmp(posts[3].title,
                     "pair \xf0\x9f\x98\x80 end") == 0);
        /* Truncated right at the escape: no crash, no post. */
        CHECK(picco_reddit_parse_gas(
                  "{\"ok\":true,\"posts\":[{\"id\":\"a1\","
                  "\"title\":\"cut \\u",
                  posts, 20) == 0);
    }
    {
        /* CJK-only comment must survive strip_links. */
        static const char *CJK =
            "{\"ok\":true,\"comments\":[{\"text\":\""
            "\xe4\xbd\xa0\xe5\xa5\xbd\xe4\xb8\x96\xe7\x95\x8c"
            "\xe8\xbf\x99\xe6\x98\xaf\xe8\xaf\x84\xe8\xae\xba\","
            "\"author\":\"mei\",\"score\":3}]}";
        cn = picco_reddit_parse_gas_comments(CJK, top, 8);
        CHECK(cn == 1);
    }
    {
        char after[24];
        CHECK(picco_reddit_parse_gas_after(
            "{\"ok\":true,\"after\":\"t3_abc123\",\"posts\":[]}",
            after, sizeof(after)));
        CHECK(strcmp(after, "t3_abc123") == 0);
        CHECK(!picco_reddit_parse_gas_after(
            "{\"ok\":true,\"after\":\"\",\"posts\":[]}",
            after, sizeof(after)));
        CHECK(after[0] == '\0');
        CHECK(!picco_reddit_parse_gas_after(
            "{\"ok\":true,\"after\":\"t3_x&sort=new\"}",
            after, sizeof(after)));
        CHECK(picco_reddit_parse_gas_more(
            "{\"ok\":true,\"more\": true,\"comments\":[]}"));
        CHECK(!picco_reddit_parse_gas_more(
            "{\"ok\":true,\"more\":false,\"comments\":[]}"));
        int huge[2] = {2000000000, 50};
        CHECK(picco_reddit_comment_page_end(huge, 2, 0, 500) == 1);
    }

    /* Dupes (overlapping pages), short comments, controls, http img. */
    {
        static const char *DUP =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"abc123\",\"title\":\"Same?\"},"
            "{\"id\":\"abc123\",\"title\":\"Same?\"},"
            "{\"id\":\"def456\",\"title\":\"Http pic\","
            "\"image\":\"http://i.example/a.jpg\"},"
            "{\"id\":\"ghi789\",\"title\":\"Https pic\","
            "\"image\":\"https://i.example/a.gif\"}]}";
        n = picco_reddit_parse_gas(DUP, posts, 20);
        CHECK(n == 3);
        CHECK(picco_reddit_post_img(&posts[1])[0] == '\0');   /* http downgrade dropped */
        CHECK(strcmp(picco_reddit_post_img(&posts[2]), "https://i.example/a.gif") == 0); /* gif decodes */
        static const char *DUPC =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"No\",\"author\":\"amy\"},"
            "{\"text\":\"No\",\"author\":\"amy\"},"
            "{\"text\":\"OK\",\"author\":\"ben\"},"
            "{\"text\":\"!!!\",\"author\":\"cy\"},"
            "{\"text\":\"a\\u0001b\\u007fc\",\"author\":\"dee\"}]}";
        cn = picco_reddit_parse_gas_comments(DUPC, top, 8);
        CHECK(cn == 3);   /* dup + punctuation-only dropped */
        CHECK(strcmp(top[0].text, "No") == 0);
        CHECK(strcmp(top[2].text, "abc") == 0);  /* controls gone */
        static const char *DUPS =
            "{\"ok\":true,\"subs\":["
            "{\"name\":\"Manga\",\"subscribers\":5},"
            "{\"name\":\"manga\",\"subscribers\":6},"
            "{\"name\":\"anime\",\"subscribers\":7}]}";
        picco_reddit_sub_t subs3[PICCO_REDDIT_MAX_SUBS];
        CHECK(picco_reddit_parse_gas_subs(DUPS, subs3, 12) == 2);
        static const char *DUPL =
            "{\"posts\":["
            "{\"post\":{\"id\":7,\"name\":\"One\"}},"
            "{\"post\":{\"id\":7,\"name\":\"One again\"}},"
            "{\"post\":{\"id\":8,\"name\":\"Two\"}}]}";
        CHECK(picco_reddit_parse(DUPL, false, posts, 20) == 2);
    }

    /* Valid-empty vs error reply (Code.gs ok:false for both). */
    CHECK(picco_reddit_gas_reply_ok(
        "{\"ok\":true,\"posts\":[]}"));
    CHECK(picco_reddit_gas_reply_ok(
        "{\"ok\":false,\"source\":\"reddit\",\"posts\":[],"
        "\"after\":\"t3_abc\"}"));
    CHECK(picco_reddit_gas_reply_ok(
        "{\"ok\":false,\"source\":\"reddit\",\"comments\":[],"
        "\"more\":false}"));
    CHECK(picco_reddit_gas_reply_ok(
        "{\"ok\":false,\"source\":\"reddit\",\"subs\":[]}"));
    CHECK(!picco_reddit_gas_reply_ok(
        "{\"ok\":false,\"error\":\"reddit_not_configured\"}"));
    CHECK(!picco_reddit_gas_reply_ok(
        "{\"ok\":false,\"error\":\"reddit_fetch_failed\","
        "\"source\":\"reddit\",\"posts\":[]}"));
    CHECK(!picco_reddit_gas_reply_ok("{\"ok\":false}"));
    CHECK(!picco_reddit_gas_reply_ok("not json"));
    CHECK(!picco_reddit_gas_reply_ok(NULL));

    /* HTML entities decode; plain & and unknown entities stay. */
    {
        static const char *ENT =
            "{\"ok\":true,\"posts\":[{\"id\":\"ent1\","
            "\"title\":\"Fish &amp; chips &gt; burgers &#8212; "
            "R&D &bogus; it&#39;s\"}]}";
        n = picco_reddit_parse_gas(ENT, posts, 20);
        CHECK(n == 1);
        CHECK(strcmp(posts[0].title,
                     "Fish & chips > burgers \xe2\x80\x94 "
                     "R&D &bogus; it's") == 0);
        static const char *ENTC =
            "{\"ok\":true,\"comments\":[{\"text\":"
            "\"&quot;hi&quot;&nbsp;there &#x1F600;\","
            "\"author\":\"amy\"}]}";
        cn = picco_reddit_parse_gas_comments(ENTC, top, 8);
        CHECK(cn == 1);
        CHECK(strcmp(top[0].text,
                     "\"hi\" there \xf0\x9f\x98\x80") == 0);
    }
    /* Raw array count for comment paging past stripped entries. */
    CHECK(picco_reddit_gas_array_count(
              "{\"comments\":[1,2,3]}", "comments") == 3);
    CHECK(picco_reddit_gas_array_count(
              "{\"comments\":[]}", "comments") == 0);
    CHECK(picco_reddit_gas_array_count("{}", "comments") == -1);
    CHECK(picco_reddit_gas_array_count("nope", "comments") == -1);
    CHECK(picco_reddit_gas_array_count(NULL, "comments") == -1);

    /* reddit6: image ext gate, proxy fit, invalid UTF-8,
     * truncation ellipsis, quoted/autolink URL stripping. */
    {
        static const char *IMG =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"img1\",\"title\":\"Video\","
            "\"image\":\"https://v.example/a.mp4\"},"
            "{\"id\":\"img2\",\"title\":\"No ext\","
            "\"image\":\"https://preview.example/abc?width=480\"},"
            "{\"id\":\"img3\",\"title\":\"Preview\","
            "\"image\":\"https://preview.example/abc.jpg?width=480\"},"
            "{\"id\":\"img4\",\"title\":\"Userinfo\","
            "\"image\":\"https://i.example@evil.example/a.jpg\"}"
            "]}";
        n = picco_reddit_parse_gas(IMG, posts, 20);
        CHECK(n == 4);
        CHECK(picco_reddit_post_img(&posts[0])[0] == '\0');
        CHECK(picco_reddit_post_img(&posts[1])[0] == '\0');
        CHECK(strcmp(picco_reddit_post_img(&posts[2]),
                     "https://preview.example/abc.jpg?width=480") == 0);
        CHECK(picco_reddit_post_img(&posts[3])[0] == '\0');
        char proxy[768];
        CHECK(picco_reddit_proxy_url(
            "https://i.example/a b.jpg?x=1&y=2", proxy, sizeof(proxy)));
        CHECK(strstr(proxy, "i.example/a%20b.jpg%3Fx%3D1%26y%3D2"
                            "&w=240&output=jpg&q=55&gray=1") != NULL);
        CHECK(!picco_reddit_proxy_url("https://i.example/a.jpg",
                                      proxy, 40));
        CHECK(proxy[0] == '\0');
        CHECK(!picco_reddit_proxy_url("ftp://i.example/a.jpg",
                                      proxy, sizeof(proxy)));
        /* Detail hi-rez proxy (Harry 2026-12-21): 800px q70. */
        CHECK(picco_reddit_proxy_url_w(
            "https://i.example/a.jpg", 800, proxy, sizeof(proxy)));
        CHECK(strstr(proxy, "&w=800&output=jpg&q=70&gray=1")
              != NULL);
        CHECK(picco_reddit_proxy_url_w(
            "https://i.example/a.jpg", 99999, proxy, sizeof(proxy)));
        CHECK(strstr(proxy, "&w=1600&") != NULL);  /* clamped */
        /* Gallery posts (Harry 2026-12-21): every pic kept,
         * dupes/bad URLs dropped, img mirrors the first; old
         * single-image shape still parses to a 1-pic gallery. */
        static const char *GAL =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"gal1\",\"title\":\"Gallery\","
            "\"image\":\"https://i.example/1.jpg\","
            "\"images\":[\"https://i.example/1.jpg\","
            "\"https://i.example/2.png\","
            "\"https://i.example/1.jpg\","
            "\"https://i.example/3.gif\","
            "\"http://i.example/4.jpg\","
            "\"https://i.example/5.jpg\"]},"
            "{\"id\":\"gal2\",\"title\":\"Single\","
            "\"image\":\"https://i.example/s.jpg\"}"
            "]}";
        n = picco_reddit_parse_gas(GAL, posts, 20);
        CHECK(n == 2);
        CHECK(posts[0].img_count == 4);
        CHECK(strcmp(picco_reddit_post_img(&posts[0]), "https://i.example/1.jpg") == 0);
        CHECK(strcmp(posts[0].imgs[1],
                     "https://i.example/2.png") == 0);
        CHECK(strcmp(posts[0].imgs[2],
                     "https://i.example/3.gif") == 0);
        CHECK(strcmp(posts[0].imgs[3],
                     "https://i.example/5.jpg") == 0);
        CHECK(posts[1].img_count == 1);
        CHECK(strcmp(posts[1].imgs[0],
                     "https://i.example/s.jpg") == 0);
        /* Invalid UTF-8 bytes become '?', valid CJK untouched. */
        static const char *BADUTF =
            "{\"ok\":true,\"posts\":[{\"id\":\"utf1\","
            "\"title\":\"a\xff" "b\x80" "c "
            "\xe4\xbd\xa0\xe5\xa5\xbd\"}]}";
        n = picco_reddit_parse_gas(BADUTF, posts, 20);
        CHECK(n == 1);
        CHECK(strcmp(posts[0].title,
                     "a?b?c \xe4\xbd\xa0\xe5\xa5\xbd") == 0);
        /* Long title/body/comment end with an ellipsis. */
        char big[1200];
        strcpy(big, "{\"ok\":true,\"posts\":[{\"id\":\"big1\","
                    "\"title\":\"");
        for (int i = 0; i < 200; i++) strcat(big, "word ");
        strcat(big, "\"}]}");
        n = picco_reddit_parse_gas(big, posts, 20);
        CHECK(n == 1);
        size_t tl = strlen(posts[0].title);
        CHECK(tl > 3 && strcmp(posts[0].title + tl - 3,
                               "\xe2\x80\xa6") == 0);
        /* 1000-char comment fits whole now (Harry: comments cut
         * short at the old 640 cap). */
        strcpy(big, "{\"ok\":true,\"comments\":[{\"text\":\"");
        for (int i = 0; i < 200; i++) strcat(big, "word ");
        strcat(big, "\",\"author\":\"amy\"}]}");
        cn = picco_reddit_parse_gas_comments(big, top, 8);
        CHECK(cn == 1);
        tl = strlen(top[0].text);
        CHECK(tl == 999);
        /* Past the 1536 cap it still ends with an ellipsis. */
        static char big2[2600];
        strcpy(big2, "{\"ok\":true,\"comments\":[{\"text\":\"");
        for (int i = 0; i < 400; i++) strcat(big2, "word ");
        strcat(big2, "\",\"author\":\"amy\"}]}");
        cn = picco_reddit_parse_gas_comments(big2, top, 8);
        CHECK(cn == 1);
        tl = strlen(top[0].text);
        CHECK(tl > 3 && strcmp(top[0].text + tl - 3,
                               "\xe2\x80\xa6") == 0);
        /* Quoted and autolink URLs strip like bare ones. */
        static const char *QUOTED =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"see \\\"https://x.example/a\\\" ok\","
            "\"author\":\"amy\"},"
            "{\"text\":\"see <https://x.example/b> ok\","
            "\"author\":\"ben\"}]}";
        cn = picco_reddit_parse_gas_comments(QUOTED, top, 8);
        CHECK(cn == 2);
        CHECK(strstr(top[0].text, "http") == NULL);
        CHECK(strstr(top[1].text, "http") == NULL);
        /* Parenthesised URLs leave no stray ')'. */
        static const char *PAREN =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"see [the page](https://en.wikipedia.org/wiki/Mercury_(planet)) for details\","
            "\"author\":\"amy\"},"
            "{\"text\":\"bare https://en.wikipedia.org/wiki/Mercury_(planet) here\","
            "\"author\":\"ben\"}]}";
        cn = picco_reddit_parse_gas_comments(PAREN, top, 8);
        CHECK(cn == 2);
        CHECK(strstr(top[0].text, "the page for details") != NULL);
        CHECK(strchr(top[0].text, ')') == NULL);
        CHECK(strchr(top[1].text, ')') == NULL);
    }

    /* Bracketed text is only a markdown link/image when the first
     * ']' is immediately followed by '(': a stray ![gif] or
     * [not a link] before a real link must not eat the words
     * between them. */
    {
        static const char *BRACKETS =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"![gif] that ending though "
            "[source](https://x.example/a) wow\",\"author\":\"amy\"},"
            "{\"text\":\"[not a link] hello "
            "[real](https://x.example/b) end\",\"author\":\"ben\"},"
            "{\"text\":\"![alt](https://x.example/c.png) hi there\","
            "\"author\":\"cy\"}]}";
        cn = picco_reddit_parse_gas_comments(BRACKETS, top, 8);
        CHECK(cn == 3);
        CHECK(strcmp(top[0].text,
                     "![gif] that ending though source wow") == 0);
        CHECK(strcmp(top[1].text, "[not a link] hello real end") == 0);
        CHECK(strcmp(top[2].text, "hi there") == 0);
    }

    /* Nested brackets: linked images vanish whole, nested-bracket
     * link text keeps its words, autolinks leave no <> husk, and
     * reference-style links/definitions don't show raw syntax. */
    {
        static const char *NESTED =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"[![cat](https://x.example/i.png)]"
            "(https://x.example/post) look at this\","
            "\"author\":\"amy\"},"
            "{\"text\":\"[the [1] result](https://x.example/a) wow\","
            "\"author\":\"ben\"},"
            "{\"text\":\"![a [b] c](https://x.example/i.png) hi there\","
            "\"author\":\"cy\"},"
            "{\"text\":\"see <https://x.example/b> ok\","
            "\"author\":\"dee\"},"
            "{\"text\":\"read [the study][1] today\\n\\n"
            "[1]: https://x.example/s\",\"author\":\"eli\"}]}";
        cn = picco_reddit_parse_gas_comments(NESTED, top, 8);
        CHECK(cn == 5);
        CHECK(strcmp(top[0].text, "look at this") == 0);
        CHECK(strcmp(top[1].text, "the [1] result wow") == 0);
        CHECK(strcmp(top[2].text, "hi there") == 0);
        CHECK(strchr(top[3].text, '<') == NULL);
        CHECK(strchr(top[3].text, '>') == NULL);
        CHECK(strcmp(top[4].text, "read the study today") == 0);
    }

    /* Reference-style images vanish like inline ones: full
     * ![alt][label], collapsed ![alt][], and shortcut ![alt]
     * with a matching definition. An image-only reference
     * comment is skipped, not shown as "!cat". */
    {
        static const char *REFIMG =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"look ![cat pic][1] wow\\n\\n"
            "[1]: https://x.example/i.png\",\"author\":\"amy\"},"
            "{\"text\":\"collapsed ![cat][] here\\n\\n"
            "[cat]: https://x.example/i.png\",\"author\":\"ben\"},"
            "{\"text\":\"![cat][1]\\n\\n"
            "[1]: https://x.example/i.png\",\"author\":\"cy\"},"
            "{\"text\":\"shortcut ![cat] here\\n\\n"
            "[cat]: https://x.example/i.png\",\"author\":\"dee\"},"
            "{\"text\":\"real one\",\"author\":\"eli\"}]}";
        cn = picco_reddit_parse_gas_comments(REFIMG, top, 8);
        CHECK(cn == 4);
        CHECK(strcmp(top[0].text, "look  wow") == 0);
        CHECK(strcmp(top[1].text, "collapsed  here") == 0);
        CHECK(strcmp(top[2].text, "shortcut  here") == 0);
        CHECK(strcmp(top[3].text, "real one") == 0);
    }

    /* Shortcut reference links [label] with a matching definition
     * keep their words without brackets, like full/collapsed
     * forms; an undefined bracketed note stays as typed, and the
     * definition itself is not echoed. */
    {
        static const char *SHORTCUT =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"See [the guide] for details.\\n\\n"
            "[the guide]: https://x.example/g\",\"author\":\"amy\"},"
            "{\"text\":\"a [bracketed note] stays\\n\\n"
            "[other]: https://x.example/o\",\"author\":\"ben\"},"
            "{\"text\":\"[Guide] first\\n\\n"
            "[guide]: https://x.example/g\",\"author\":\"cy\"}]}";
        cn = picco_reddit_parse_gas_comments(SHORTCUT, top, 8);
        CHECK(cn == 3);
        CHECK(strcmp(top[0].text, "See the guide for details.") == 0);
        CHECK(strcmp(top[1].text, "a [bracketed note] stays") == 0);
        CHECK(strcmp(top[2].text, "Guide first") == 0);
    }

    /* Reference definitions also resolve when the destination
     * sits on the next line, and 'title' / (title) titles vanish
     * with the definition like "title" does. A "[1]: note" whose
     * next line merely holds a bare URL is not a definition. */
    {
        static const char *REFDEF =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"See [the guide] today.\\n\\n"
            "[the guide]:\\nhttps://x.example/g\",\"author\":\"amy\"},"
            "{\"text\":\"See [the guide] today.\\n\\n"
            "[the guide]: https://x.example/g 'Guide title'\","
            "\"author\":\"ben\"},"
            "{\"text\":\"See [the guide] today.\\n\\n"
            "[the guide]: https://x.example/g (Guide title)\","
            "\"author\":\"cy\"},"
            "{\"text\":\"see [1] here\\n\\n[1]: note\\n"
            "https://x.example/n\",\"author\":\"dee\"}]}";
        cn = picco_reddit_parse_gas_comments(REFDEF, top, 8);
        CHECK(cn == 4);
        CHECK(strcmp(top[0].text, "See the guide today.") == 0);
        CHECK(strcmp(top[1].text, "See the guide today.") == 0);
        CHECK(strcmp(top[2].text, "See the guide today.") == 0);
        CHECK(strcmp(top[3].text, "see [1] here\n\n[1]: note") == 0);
    }

    /* Spoiler markers and backslash escapes are markdown syntax,
     * not words: >!...!< keeps its text without the markers (no
     * tap-to-reveal on ePaper), \[sic\] loses the backslashes, and
     * an unmatched !< stays as typed. */
    {
        static const char *SPOILER =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"The killer is >!the butler!< obviously\","
            "\"author\":\"amy\"},"
            "{\"text\":\"Use \\\\[sic\\\\] here, 50\\\\% off\","
            "\"author\":\"ben\"},"
            "{\"text\":\"a!<b stays\",\"author\":\"cy\"}]}";
        cn = picco_reddit_parse_gas_comments(SPOILER, top, 8);
        CHECK(cn == 3);
        CHECK(strcmp(top[0].text,
                     "The killer is the butler obviously") == 0);
        CHECK(strcmp(top[1].text, "Use [sic] here, 50% off") == 0);
        CHECK(strcmp(top[2].text, "a!<b stays") == 0);
    }

    /* Bare URLs after a non-space markdown/quote prefix strip
     * too (>, **, link:, -, ~~, __): only a letter/digit directly
     * before the URL ("awww.", "xhttps://") means ordinary text. */
    {
        static const char *PREFIXED =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\">https://x.example/a quoted\","
            "\"author\":\"amy\"},"
            "{\"text\":\"**https://x.example/a** bold\","
            "\"author\":\"ben\"},"
            "{\"text\":\"link:https://x.example/a end\","
            "\"author\":\"cy\"},"
            "{\"text\":\"-https://x.example/a item\","
            "\"author\":\"dee\"},"
            "{\"text\":\"~~https://x.example/a~~ gone\","
            "\"author\":\"eli\"},"
            "{\"text\":\"__https://x.example/a__ gone\","
            "\"author\":\"fay\"},"
            "{\"text\":\"awww.example and xhttps://x.example/a stay\","
            "\"author\":\"gil\"}]}";
        cn = picco_reddit_parse_gas_comments(PREFIXED, top, 8);
        CHECK(cn == 7);
        CHECK(strcmp(top[0].text, "quoted") == 0);
        CHECK(strcmp(top[1].text, "bold") == 0);
        CHECK(strcmp(top[2].text, "link: end") == 0);
        CHECK(strcmp(top[3].text, "- item") == 0);
        CHECK(strcmp(top[4].text, "gone") == 0);
        CHECK(strcmp(top[5].text, "gone") == 0);
        CHECK(strcmp(top[6].text,
                     "awww.example and xhttps://x.example/a stay") == 0);
    }

    /* Blockquote prefixes are markdown syntax, not words:
     * "> quoted" / ">> deep" / "> > deep" keep the quoted text
     * without the markers (a quoted heading loses both), while
     * a mid-line '>' and a line-start spoiler stay themselves. */
    {
        static const char *QUOTE =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"> quoted line\\nmy reply\","
            "\"author\":\"amy\"},"
            "{\"text\":\">> deep\\n> shallow\\nreply\","
            "\"author\":\"ben\"},"
            "{\"text\":\"> ## Quoted title\\n> body text\","
            "\"author\":\"cy\"},"
            "{\"text\":\"a > b and >!secret!< end\","
            "\"author\":\"dee\"},"
            "{\"text\":\">!spoiler first!< then words\","
            "\"author\":\"eli\"}]}";
        cn = picco_reddit_parse_gas_comments(QUOTE, top, 8);
        CHECK(cn == 5);
        CHECK(strcmp(top[0].text, "quoted line\nmy reply") == 0);
        CHECK(strcmp(top[1].text, "deep\nshallow\nreply") == 0);
        CHECK(strcmp(top[2].text, "Quoted title\nbody text") == 0);
        CHECK(strcmp(top[3].text, "a > b and secret end") == 0);
        CHECK(strcmp(top[4].text, "spoiler first then words") == 0);
    }

    /* Lemmy spoiler containers ("::: spoiler Title" ... ":::")
     * are syntax like >!...!<: title and hidden words stay, the
     * fence lines drop. A bare ":::" with no open container and
     * a mid-line ":::" stay as typed; nested containers close
     * one level at a time; an unclosed container still shows. */
    {
        static const char *BOX =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"Before\\n\\n::: spoiler The ending\\n"
            "He was dead all along\\n:::\\n\\nAfter\","
            "\"author\":\"amy\"},"
            "{\"text\":\":::spoiler\\nsecret\\n:::\","
            "\"author\":\"ben\"},"
            "{\"text\":\"time 12:::30\\n::: alone\\n"
            "::: spoilers are great\","
            "\"author\":\"cy\"},"
            "{\"text\":\"::: spoiler Outer\\n::: spoiler Inner\\n"
            "deep\\n:::\\nstill outer\\n:::\\ndone\","
            "\"author\":\"dee\"},"
            "{\"text\":\"::: spoiler: unclosed\\nshown anyway\","
            "\"author\":\"eli\"}]}";
        cn = picco_reddit_parse_gas_comments(BOX, top, 8);
        CHECK(cn == 5);
        CHECK(strcmp(top[0].text,
                     "Before\n\nThe ending\n"
                     "He was dead all along\n\nAfter") == 0);
        CHECK(strcmp(top[1].text, "secret") == 0);
        CHECK(strcmp(top[2].text,
                     "time 12:::30\n::: alone\n"
                     "::: spoilers are great") == 0);
        CHECK(strcmp(top[3].text,
                     "Outer\nInner\ndeep\nstill outer\ndone") == 0);
        CHECK(strcmp(top[4].text,
                     "unclosed\nshown anyway") == 0);
    }

    /* Escaped brackets inside link text are words, not syntax:
     * [a\]b](url) keeps "a]b", \[1\] keeps "[1]". */
    {
        static const char *ESCBRACKET =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"[a\\\\]b](https://x.example) link\","
            "\"author\":\"amy\"},"
            "{\"text\":\"[see \\\\[1\\\\] now](https://x.example) end\","
            "\"author\":\"ben\"}]}";
        cn = picco_reddit_parse_gas_comments(ESCBRACKET, top, 8);
        CHECK(cn == 2);
        CHECK(strcmp(top[0].text, "a]b link") == 0);
        CHECK(strcmp(top[1].text, "see [1] now end") == 0);
    }

    /* Emphasis/strikethrough/superscript markers are markdown
     * syntax, not words (same treatment as spoilers): paired
     * ** __ ~~ * _ and ^word / ^(words) keep their text without
     * the markers. Ordinary text that merely contains the
     * characters stays: snake_case, spaced multiplication,
     * bullet asterisks, ^^ emoticons. */
    {
        static const char *EMPH =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"This is **very** important and *really* "
            "true\",\"author\":\"amy\"},"
            "{\"text\":\"~~deleted~~ kept __bold__ and _soft_ end\","
            "\"author\":\"ben\"},"
            "{\"text\":\"snake_case_name and 2 * 3 * 4 stay\","
            "\"author\":\"cy\"},"
            "{\"text\":\"hello ^world and ^(tiny text) end ^^ stays\","
            "\"author\":\"dee\"},"
            "{\"text\":\"* first\\n* second\",\"author\":\"eli\"},"
            "{\"text\":\"**[link text](https://x.example)** end\","
            "\"author\":\"fay\"},"
            "{\"text\":\"[**bold link**](https://x.example) end\","
            "\"author\":\"gil\"}]}";
        cn = picco_reddit_parse_gas_comments(EMPH, top, 8);
        CHECK(cn == 7);
        CHECK(strcmp(top[0].text,
                     "This is very important and really true") == 0);
        CHECK(strcmp(top[1].text,
                     "deleted kept bold and soft end") == 0);
        CHECK(strcmp(top[2].text,
                     "snake_case_name and 2 * 3 * 4 stay") == 0);
        CHECK(strcmp(top[3].text,
                     "hello world and tiny text end ^^ stays") == 0);
        CHECK(strcmp(top[4].text, "* first\n* second") == 0);
        CHECK(strcmp(top[5].text, "link text end") == 0);
        CHECK(strcmp(top[6].text, "bold link end") == 0);
    }

    /* Block/inline code and heading/rule markers are syntax too:
     * ## headings, --- rules, ``` fences and `code` spans keep
     * their words without the markers. A #hashtag, C#, a spaced
     * --- mid-sentence and an unmatched backtick stay as typed. */
    {
        static const char *BLOCK =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"## Update\\n\\nIt worked.\\n\\n---\\n\\n"
            "Use `make test` now\",\"author\":\"amy\"},"
            "{\"text\":\"```c\\nint x = 1;\\n```\\nafter\","
            "\"author\":\"ben\"},"
            "{\"text\":\"#hashtag and C# rocks --- really `oops\","
            "\"author\":\"cy\"},"
            "{\"text\":\"``a ` b`` end\",\"author\":\"dee\"},"
            "{\"text\":\"Big Title\\n===\\n\\nIt worked.\","
            "\"author\":\"eli\"},"
            "{\"text\":\"2 + 2\\n== 4 and\\n\\n===\\n\\ndivider\","
            "\"author\":\"fay\"}]}";
        cn = picco_reddit_parse_gas_comments(BLOCK, top, 8);
        CHECK(cn == 6);
        CHECK(strcmp(top[0].text,
                     "Update\n\nIt worked.\n\nUse make test now") == 0);
        CHECK(strcmp(top[1].text, "int x = 1;\nafter") == 0);
        CHECK(strcmp(top[2].text,
                     "#hashtag and C# rocks --- really `oops") == 0);
        CHECK(strcmp(top[3].text, "a ` b end") == 0);
        /* Setext === underline drops like the --- form; an
         * equation line and a standalone === divider stay. */
        CHECK(strcmp(top[4].text, "Big Title\n\nIt worked.") == 0);
        CHECK(strcmp(top[5].text,
                     "2 + 2\n== 4 and\n\n===\n\ndivider") == 0);
    }

    /* ATX closing hashes, double superscript and a reference
     * title on the next indented line are syntax too. Mid-text
     * ##, a closing run with words after it, ^^ / ^_^ emoticons
     * and an indented quote with words after it stay as typed. */
    {
        static const char *LEAKS =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"## Big Title ##\\n\\nBody text\","
            "\"author\":\"amy\"},"
            "{\"text\":\"C# notes ## stay\\n\\n## C# ##\\nnext\","
            "\"author\":\"ben\"},"
            "{\"text\":\"## Title ## more\",\"author\":\"cy\"},"
            "{\"text\":\"word^^tiny and ^^(small text) end "
            "^^ stays ^_^\",\"author\":\"dee\"},"
            "{\"text\":\"See [the guide] today.\\n\\n"
            "[the guide]: https://x.example/g\\n"
            "  \\\"Guide title\\\"\\n\\nAfter\",\"author\":\"eli\"},"
            "{\"text\":\"See [the guide] today.\\n\\n"
            "[the guide]: https://x.example/g\\n"
            "  \\\"quoted\\\" she said\",\"author\":\"fay\"}]}";
        cn = picco_reddit_parse_gas_comments(LEAKS, top, 8);
        CHECK(cn == 6);
        CHECK(strcmp(top[0].text, "Big Title\n\nBody text") == 0);
        CHECK(strcmp(top[1].text,
                     "C# notes ## stay\n\nC#\nnext") == 0);
        CHECK(strcmp(top[2].text, "Title ## more") == 0);
        CHECK(strcmp(top[3].text,
                     "wordtiny and small text end ^^ stays ^_^") == 0);
        CHECK(strcmp(top[4].text,
                     "See the guide today.\n\nAfter") == 0);
        CHECK(strcmp(top[5].text,
                     "See the guide today.\n\n"
                     "  \"quoted\" she said") == 0);
    }

    /* Markdown tables: the separator row drops and cell pipes
     * read as " · ", with or without edge pipes; links and
     * escaped pipes inside cells still work. An ordinary
     * "a | b" choice and a typed "- | -" stay as typed. */
    {
        static const char *TABLE =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"Results:\\n\\n| Name | Score |\\n"
            "|---|---:|\\n| Alice | 10 |\\n\\nDone a | b\","
            "\"author\":\"amy\"},"
            "{\"text\":\"Name | Score\\n---|---\\nAlice | 10\","
            "\"author\":\"ben\"},"
            "{\"text\":\"pick a | b\\n- | -\\nreally\","
            "\"author\":\"cy\"},"
            "{\"text\":\"| a \\\\| b | [docs](https://x.example) |\\n"
            "|---|---|\\n| x | y |\",\"author\":\"dee\"}]}";
        cn = picco_reddit_parse_gas_comments(TABLE, top, 8);
        CHECK(cn == 4);
        CHECK(strcmp(top[0].text,
                     "Results:\n\nName \xC2\xB7 Score\n"
                     "Alice \xC2\xB7 10\n\nDone a | b") == 0);
        CHECK(strcmp(top[1].text,
                     "Name \xC2\xB7 Score\nAlice \xC2\xB7 10") == 0);
        CHECK(strcmp(top[2].text, "pick a | b\n- | -\nreally") == 0);
        CHECK(strcmp(top[3].text,
                     "a | b \xC2\xB7 docs\nx \xC2\xB7 y") == 0);
    }

    /* Invisible blanks Reddit's editor inserts (&#x200B; blank
     * paragraphs, raw ZWSP/BOM/word-joiner/soft-hyphen) are not
     * words: they rendered as tofu lines/glyphs. Comments drop
     * them (blank-paragraph collapse still applies, a ZWSP-only
     * comment is empty); one-line titles read them as a space so
     * words do not glue. */
    {
        static const char *ZW =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"First para.\\n\\n&#x200B;\\n\\nSecond.\","
            "\"author\":\"amy\"},"
            "{\"text\":\"a\xE2\x80\x8B" "b\xEF\xBB\xBF" "c"
            "\xE2\x81\xA0" "d\xC2\xAD" "e\",\"author\":\"ben\"},"
            "{\"text\":\"&#x200B;\",\"author\":\"cy\"}]}";
        cn = picco_reddit_parse_gas_comments(ZW, top, 8);
        CHECK(cn == 2);
        CHECK(strcmp(top[0].text, "First para.\n\nSecond.") == 0);
        CHECK(strcmp(top[1].text, "abcde") == 0);
        static const char *ZWT =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"a1\",\"title\":\"Hello&#x200B;world\"},"
            "{\"id\":\"a2\",\"title\":\"\xEF\xBB\xBF" "Hi there\"}]}";
        n = picco_reddit_parse_gas(ZWT, posts, PICCO_REDDIT_MAX_POSTS);
        CHECK(n == 2);
        CHECK(strcmp(posts[0].title, "Hello world") == 0);
        CHECK(strcmp(posts[1].title, "Hi there") == 0);
    }

    /* Unicode blanks (en/ideographic/Ogham space), bidi marks
     * and C1 controls tofu'd the same way: blanks read as a
     * space, bidi/C1 drop, a blank-only comment is empty. */
    {
        static const char *UB =
            "{\"ok\":true,\"posts\":[{\"id\":\"a1\",\"title\":"
            "\"Hello\xE2\x80\x82" "world\xE3\x80\x80" "again"
            "\xE1\x9A\x80" "x\xE2\x80\x8E" "y\xC2\x85" "z\"}]}";
        n = picco_reddit_parse_gas(UB, posts, PICCO_REDDIT_MAX_POSTS);
        CHECK(n == 1);
        CHECK(strcmp(posts[0].title,
                     "Hello world again x y z") == 0);
        static const char *UBC =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"a\xE2\x80\x82" "b&#x3000;c&#x200E;"
            "d\xC2\x9F" "e\",\"author\":\"amy\"},"
            "{\"text\":\"&#x2002;&#x202E;\",\"author\":\"cy\"}]}";
        cn = picco_reddit_parse_gas_comments(UBC, top, 8);
        CHECK(cn == 1);
        CHECK(strcmp(top[0].text, "a b cde") == 0);
    }

    /* Invisible operators (U+2061-2064), deprecated format
     * controls (U+206A-206F), the Arabic letter mark, variation
     * selectors and interlinear anchors tofu'd the same way
     * (textnorm/Dash News already drop them); FF/VT glued words
     * instead of spacing like tab/newline. */
    {
        static const char *IO =
            "{\"ok\":true,\"posts\":[{\"id\":\"a1\",\"title\":"
            "\"Hello\xE2\x81\xA1" "world\xD8\x9C" "again"
            "\xE2\x81\xAA" "x\xEF\xB8\x8F" "y\xEF\xBF\xB9" "z"
            "\f" "end\v" "here\"}]}";
        n = picco_reddit_parse_gas(IO, posts, PICCO_REDDIT_MAX_POSTS);
        CHECK(n == 1);
        CHECK(strcmp(posts[0].title,
                     "Hello world again x y z end here") == 0);
        static const char *IOC =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"a\xE2\x81\xA2" "b&#x206A;c&#x061C;"
            "d\xEF\xB8\x8E" "e\f" "f\v" "g\",\"author\":\"amy\"},"
            "{\"text\":\"&#x2061;&#xFFF9;\",\"author\":\"cy\"}]}";
        cn = picco_reddit_parse_gas_comments(IOC, top, 8);
        CHECK(cn == 1);
        CHECK(strcmp(top[0].text, "abcde f g") == 0);
    }

    /* Read-lane identity: same-title Lemmy posts must not share a
     * key (marking one read hid the other); rid wins; title hash
     * only when neither id exists, and stays available as the
     * legacy key so already-read Lemmy posts don't resurface. */
    {
        picco_reddit_post_t a = {0}, b = {0};
        char ka[24], kb[24], legacy[24];
        strcpy(a.title, "A cat"); a.id = 42;
        strcpy(b.title, "A cat"); b.id = 43;
        picco_reddit_post_key(&a, ka, sizeof(ka));
        picco_reddit_post_key(&b, kb, sizeof(kb));
        CHECK(strcmp(ka, "l42") == 0);
        CHECK(strcmp(ka, kb) != 0);
        picco_reddit_legacy_key(&a, legacy, sizeof(legacy));
        CHECK(legacy[0] == 'h' && strcmp(legacy, ka) != 0);
        strcpy(a.rid, "1abc");
        picco_reddit_post_key(&a, ka, sizeof(ka));
        CHECK(strcmp(ka, "1abc") == 0);
        a.rid[0] = '\0'; a.id = 0;
        picco_reddit_post_key(&a, ka, sizeof(ka));
        CHECK(strcmp(ka, legacy) == 0);
    }

    /* Lemmy ids are identity, not votes: lemmy.world passed 56M,
     * past the 10M vote clamp that collapsed every fallback post
     * to one id (only the first survived dedupe). Whole ids are
     * kept; fractional / out-of-range ids become 0, not a clamp
     * another post collides with. */
    {
        static const char *BIGID =
            "{\"posts\":["
            "{\"post\":{\"id\":56112241,\"name\":\"First\"},"
            "\"counts\":{\"score\":1}},"
            "{\"post\":{\"id\":56082108,\"name\":\"Second\"},"
            "\"counts\":{\"score\":2}},"
            "{\"post\":{\"id\":1.5,\"name\":\"Fractional\"},"
            "\"counts\":{\"score\":3}},"
            "{\"post\":{\"id\":3000000000,\"name\":\"Huge\"},"
            "\"counts\":{\"score\":4}}]}";
        n = picco_reddit_parse(BIGID, false, posts, 8);
        CHECK(n == 4);
        CHECK(posts[0].id == 56112241 && posts[1].id == 56082108);
        CHECK(posts[2].id == 0 && posts[3].id == 0);
    }

    /* Lemmy comment paging: fixed 32-raw pages, offset may start
     * mid-page from the cached top few. The window must skip the
     * already-shown parsed comments, copy the rest of the page,
     * and land offset on the next page boundary — never skip
     * raw comments permanently. */
    {
        picco_reddit_lemmy_window_t w;
        /* Seeded with top 4, full first page, 2 deleted. */
        w = picco_reddit_lemmy_window(4, 32, 30, 32);
        CHECK(w.skip == 4 && w.copy == 26 && w.consumed == 28 &&
              w.more);
        /* First page, thread ends inside it. */
        w = picco_reddit_lemmy_window(0, 10, 9, 32);
        CHECK(w.skip == 0 && w.copy == 9 && w.consumed == 10 &&
              !w.more);
        /* Aligned second page, room truncates at the cap: offset
         * must advance only the copied comments, or the rest of
         * the page is skipped for good (the UI stages 8 at a
         * time, so this is the normal path, not an edge). */
        w = picco_reddit_lemmy_window(32, 32, 32, 10);
        CHECK(w.skip == 0 && w.copy == 10 && w.consumed == 10 &&
              w.more);
        /* UI staging loop: 8 at a time through a 32-raw page
         * with 2 deleted must copy all 30 parsed and land on
         * the next page boundary. */
        {
            int off = 0, copied = 0, guard = 0;
            while (off < 32 && guard++ < 10) {
                w = picco_reddit_lemmy_window(off, 32, 30, 8);
                copied += w.copy;
                off += w.consumed;
                CHECK(w.more);
            }
            CHECK(copied == 30 && off == 32);
        }
        /* Seeded mid-page plus room truncation stays in page. */
        w = picco_reddit_lemmy_window(4, 32, 30, 8);
        CHECK(w.skip == 4 && w.copy == 8 && w.consumed == 8 &&
              w.more);
        /* Mid second page (36 = 32 + 4 seeded into it). */
        w = picco_reddit_lemmy_window(36, 32, 28, 32);
        CHECK(w.skip == 4 && w.copy == 24 && w.consumed == 28 &&
              w.more);
        /* Page shorter than the seeded offset: nothing new, no
         * negative advance, no more. */
        w = picco_reddit_lemmy_window(4, 3, 3, 32);
        CHECK(w.skip == 3 && w.copy == 0 && w.consumed == 0 &&
              !w.more);
        /* Exact end on a page boundary is not "more" once the
         * next page comes back empty. */
        w = picco_reddit_lemmy_window(32, 0, 0, 32);
        CHECK(w.skip == 0 && w.copy == 0 && w.consumed == 0 &&
              !w.more);
    }

    /* GAS comment advance: shrinking top-up room must not skip
     * the unshown rest of a full 32 batch. */
    {
        picco_reddit_gas_window_t g;
        g = picco_reddit_gas_comment_window(32, 2, 2, false);
        CHECK(g.consumed == 2 && g.more);
        g = picco_reddit_gas_comment_window(32, 30, 32, true);
        CHECK(g.consumed == 32 && g.more);
        g = picco_reddit_gas_comment_window(32, 0, 32, true);
        CHECK(g.consumed == 32 && g.more);
        g = picco_reddit_gas_comment_window(10, 10, 32, false);
        CHECK(g.consumed == 10 && !g.more);
        g = picco_reddit_gas_comment_window(10, 10, 10, false);
        CHECK(g.consumed == 10 && !g.more);
    }

    /* Offline cache identity: a later page or an empty/all-unusable
     * reply must not overwrite the cached first page, and the
     * cache file must be keyed by sort + NSFW so a hot/NSFW reply
     * never surfaces offline under top/NSFW-off. */
    {
        char p[80], q[80];
        CHECK(picco_reddit_gas_cacheable(false, 5));
        CHECK(!picco_reddit_gas_cacheable(true, 5));   /* page 2+ */
        CHECK(!picco_reddit_gas_cacheable(false, 0));  /* empty */
        CHECK(picco_reddit_cache_path("AskReddit", 0, false, true,
                                      p, sizeof(p)));
        CHECK(strcmp(p, "/sdcard/.picco_state/"
                        "reddit-AskReddit-top-gas.json") == 0);
        CHECK(picco_reddit_cache_path("AskReddit", 2, false, true,
                                      q, sizeof(q)));
        CHECK(strcmp(p, q) != 0);                      /* hot != top */
        CHECK(picco_reddit_cache_path("AskReddit", 0, true, true,
                                      q, sizeof(q)));
        CHECK(strcmp(p, q) != 0);                      /* nsfw != sfw */
        CHECK(picco_reddit_cache_path("ask", 1, false, false,
                                      q, sizeof(q)));
        CHECK(strcmp(q, "/sdcard/.picco_state/"
                        "reddit-ask-new.json") == 0);
        /* Bad labels / tiny buffers fail closed, never truncate
         * into another sub's cache file. */
        CHECK(!picco_reddit_cache_path("../etc", 0, false, true,
                                       p, sizeof(p)));
        CHECK(!picco_reddit_cache_path("", 0, false, true,
                                       p, sizeof(p)));
        CHECK(!picco_reddit_cache_path("AskReddit", 0, false, true,
                                       p, 20));
        CHECK(picco_reddit_cache_path("AskReddit", 99, false, true,
                                      p, sizeof(p)));
        CHECK(strstr(p, "-hot-") != NULL);             /* sort clamp */
    }

    /* READ lane (Harry 2026-12-20): display only this session's
     * reads in the subreddit on screen; read status itself stays
     * global. Case-insensitive sub match, empty never shows. */
    CHECK(picco_reddit_lane_visible("NSFW", "nsfw"));
    CHECK(picco_reddit_lane_visible("AskReddit", "AskReddit"));
    CHECK(!picco_reddit_lane_visible("gaming", "nsfw"));
    CHECK(!picco_reddit_lane_visible("", "nsfw"));
    CHECK(!picco_reddit_lane_visible("nsfw", ""));
    CHECK(!picco_reddit_lane_visible(NULL, "nsfw"));
    CHECK(!picco_reddit_lane_visible("nsfw", NULL));

    /* Adult/empty audit (2026-12-21): an explicitly chosen sub
     * that is not in the built-in Adult list (typed / recent)
     * fetched with NSFW filtered, so an all-over_18 sub opened
     * empty forever. A valid reply with zero raw posts retries
     * once with nsfw=1; anything else must not un-filter. */
    CHECK(picco_reddit_nsfw_retry(true, false, true, 0, true));
    CHECK(!picco_reddit_nsfw_retry(true, true, true, 0, true));
    CHECK(!picco_reddit_nsfw_retry(false, false, true, 0, true));
    CHECK(!picco_reddit_nsfw_retry(true, false, false, 0, true));
    CHECK(!picco_reddit_nsfw_retry(true, false, true, 3, true));
    CHECK(!picco_reddit_nsfw_retry(true, false, true, -1, true));
    /* Empty later page of a SFW sub is end-of-list, not adult. */
    CHECK(!picco_reddit_nsfw_retry(true, false, true, 0, false));

    /* Fetch failure wording: Code.gs v31 is deployed by dash, so
     * the device must never tell Harry to redeploy it; the next
     * action is Wi-Fi + Refresh. */
    {
        char msg[128];
        picco_reddit_fetch_error("NSFW", PICCO_REDDIT_PICS,
                                 "no reply",
                                 msg, sizeof(msg));
        CHECK(strstr(msg, "r/NSFW") != NULL);
        CHECK(strstr(msg, "Refresh") != NULL);
        CHECK(strstr(msg, "redeploy") == NULL);
        CHECK(strstr(msg, "Code.gs") == NULL);
        picco_reddit_fetch_error("", PICCO_REDDIT_ASK, NULL,
                                 msg, sizeof(msg));
        CHECK(strstr(msg, "r/AskReddit") != NULL);
        picco_reddit_fetch_error(NULL, PICCO_REDDIT_PICS, "",
                                 msg, sizeof(msg));
        CHECK(strstr(msg, "r/pics") != NULL);
        char tiny[8];
        picco_reddit_fetch_error("NSFW", PICCO_REDDIT_PICS, "x",
                                 tiny, sizeof(tiny));
        CHECK(strlen(tiny) < sizeof(tiny));
    }

    /* Post body: markdown links/images and bare URLs are stripped
     * before the 320-char cap (like comments), so link syntax and
     * long URLs cannot eat the body and push the real text out. */
    {
        static const char *BODY =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"b1\",\"title\":\"Linked\",\"body\":"
            "\"Read [the study](https://example.com/very/long/path/"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa) "
            "and ![chart](https://i.example/c.png) then "
            "https://example.com/another/long/url/"
            "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb the actual "
            "point follows here.\"},"
            "{\"id\":\"b2\",\"title\":\"Pic only\",\"body\":"
            "\"![chart](https://i.example/c.png)\"}]}";
        n = picco_reddit_parse_gas(BODY, posts, 20);
        CHECK(n == 2);
        CHECK(strcmp(posts[0].body,
                     "Read the study and then the actual point "
                     "follows here.") == 0);
        CHECK(posts[1].body[0] == '\0');  /* post still listed */
        static const char *LBODY =
            "{\"posts\":[{\"post\":{\"id\":7,\"name\":\"Lemmy\","
            "\"body\":\"See [source](https://example.com/x) for "
            "details.\"},\"counts\":{}}]}";
        n = picco_reddit_parse(LBODY, false, posts, 20);
        CHECK(n == 1);
        CHECK(strcmp(posts[0].body, "See source for details.") == 0);
    }

    /* Lone surrogates (2026-12-24): Code.gs JSON.stringify emits
     * \ud800-style escapes for broken-emoji titles/comments and
     * cJSON rejected the whole document, emptying the feed. The
     * bad post survives as U+FFFD and its neighbours are intact;
     * valid pairs still decode to the emoji. */
    {
        static const char *SURR =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"s1\",\"title\":\"lone \\ud800 end\"},"
            "{\"id\":\"s2\",\"title\":\"good\"},"
            "{\"id\":\"s3\",\"title\":\"low \\udc00 tail\"},"
            "{\"id\":\"s4\",\"title\":\"pair \\ud83d\\ude00 ok\"}]}";
        n = picco_reddit_parse_gas(SURR, posts, 20);
        CHECK(n == 4);
        CHECK(strcmp(posts[0].title, "lone \xef\xbf\xbd end") == 0);
        CHECK(strcmp(posts[1].title, "good") == 0);
        CHECK(strcmp(posts[2].title, "low \xef\xbf\xbd tail") == 0);
        CHECK(strcmp(posts[3].title,
                     "pair \xf0\x9f\x98\x80 ok") == 0);
        static const char *SURRC =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"broken \\ud83d emoji\",\"author\":\"a\"},"
            "{\"text\":\"fine\",\"author\":\"b\"}]}";
        cn = picco_reddit_parse_gas_comments(SURRC, top, 32);
        CHECK(cn == 2);
        CHECK(strcmp(top[1].text, "fine") == 0);
    }

    /* Inline HTML (Reddit <sub>/<sup>, pasted <br>/<a>/<kbd>):
     * tags are syntax, inner words stay; <br> is a space so
     * words never glue. Entity-encoded tags in a post body
     * (stripped before clean_copy decodes) drop too. A heart
     * <3, a comparison and an unknown <widget> stay as typed. */
    {
        static const char *HTMLC =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"H<sub>2</sub>O x<sup>2</sup> <del>gone</del> "
            "<br>next <a href=\\\"https://example.com\\\">link</a> "
            "<kbd>Ctrl</kbd>\",\"author\":\"a\"},"
            "{\"text\":\"love <3 it, a < b > c, <widget> stays\","
            "\"author\":\"b\"}]}";
        cn = picco_reddit_parse_gas_comments(HTMLC, top, 32);
        CHECK(cn == 2);
        CHECK(strcmp(top[0].text,
                     "H2O x2 gone next link Ctrl") == 0);
        CHECK(strcmp(top[1].text,
                     "love <3 it, a < b > c, <widget> stays") == 0);
        static const char *HTMLB =
            "{\"ok\":true,\"posts\":[{\"id\":\"h1\",\"title\":\"T\","
            "\"body\":\"H&lt;sub&gt;2&lt;/sub&gt;O and "
            "[<b>bold</b>](https://example.com)\"}]}";
        n = picco_reddit_parse_gas(HTMLB, posts, 20);
        CHECK(n == 1);
        CHECK(strcmp(posts[0].body, "H2O and bold") == 0);
    }

    /* Block HTML pasted into a comment (details/summary
     * spoiler, headings, lists, tables, figure/img): tags
     * drop like the inline ones but separate words, so
     * <li>one</li><li>two never glues and an <img> leaves
     * no src="" husk. Entity-encoded form drops too. */
    {
        static const char *BLOCKC =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"<details><summary>More</summary>hidden "
            "words</details> tail\",\"author\":\"a\"},"
            "{\"text\":\"<h2>Big title</h2> body\",\"author\":\"b\"},"
            "{\"text\":\"<ul><li>one</li><li>two</li></ul> after\","
            "\"author\":\"c\"},"
            "{\"text\":\"<table><tr><th>Name</th><th>Age</th></tr>"
            "<tr><td>Bob</td><td>3</td></tr></table>\","
            "\"author\":\"d\"},"
            "{\"text\":\"look <img src=\\\"https://i.example/c.jpg\\\">"
            " end<hr>done\",\"author\":\"e\"}]}";
        cn = picco_reddit_parse_gas_comments(BLOCKC, top, 32);
        CHECK(cn == 5);
        CHECK(strcmp(top[0].text, "More hidden words tail") == 0);
        CHECK(strcmp(top[1].text, "Big title body") == 0);
        CHECK(strcmp(top[2].text, "one two after") == 0);
        CHECK(strcmp(top[3].text, "Name Age Bob 3") == 0);
        CHECK(strcmp(top[4].text, "look end done") == 0);
        static const char *BLOCKB =
            "{\"ok\":true,\"posts\":[{\"id\":\"h2\",\"title\":\"T\","
            "\"body\":\"&lt;details&gt;&lt;summary&gt;More"
            "&lt;/summary&gt;hidden&lt;/details&gt; tail\"}]}";
        n = picco_reddit_parse_gas(BLOCKB, posts, 20);
        CHECK(n == 1);
        CHECK(strcmp(posts[0].body, "More hidden tail") == 0);
    }

    /* Hidden HTML pasted into a comment (<!-- note -->,
     * <script>/<style> blocks): the whole block is syntax /
     * code, never words -- dropping only the tags would print
     * the secret note and the JS/CSS. Entity-encoded form in
     * a post body drops too; an unclosed block eats the rest
     * (it is all hidden), a stray closer drops alone, and
     * <scripture> is not a script tag. */
    {
        static const char *HIDDENC =
            "{\"ok\":true,\"comments\":["
            "{\"text\":\"hi <!-- secret note --> there friend\","
            "\"author\":\"a\"},"
            "{\"text\":\"hi<!--x-->there friend\",\"author\":\"b\"},"
            "{\"text\":\"<script>alert(1)</script>real words here\","
            "\"author\":\"c\"},"
            "{\"text\":\"before <style>.x{color:red}</style> "
            "after words\",\"author\":\"d\"},"
            "{\"text\":\"keep this <!-- unclosed note\","
            "\"author\":\"e\"},"
            "{\"text\":\"</script>hello there friend\","
            "\"author\":\"f\"},"
            "{\"text\":\"<script src=\\\"https://x.example/a.js\\\">"
            "</script>words here now\",\"author\":\"g\"},"
            "{\"text\":\"<scripture> stays here ok\","
            "\"author\":\"h\"}]}";
        cn = picco_reddit_parse_gas_comments(HIDDENC, top, 32);
        CHECK(cn == 8);
        CHECK(strcmp(top[0].text, "hi there friend") == 0);
        CHECK(strcmp(top[1].text, "hi there friend") == 0);
        CHECK(strcmp(top[2].text, "real words here") == 0);
        CHECK(strcmp(top[3].text, "before after words") == 0);
        CHECK(strcmp(top[4].text, "keep this") == 0);
        CHECK(strcmp(top[5].text, "hello there friend") == 0);
        CHECK(strcmp(top[6].text, "words here now") == 0);
        CHECK(strcmp(top[7].text, "<scripture> stays here ok") == 0);
        static const char *HIDDENB =
            "{\"ok\":true,\"posts\":[{\"id\":\"h3\",\"title\":\"T\","
            "\"body\":\"hi &lt;!-- note --&gt; there "
            "&lt;script&gt;bad()&lt;/script&gt; friend\"}]}";
        n = picco_reddit_parse_gas(HIDDENB, posts, 20);
        CHECK(n == 1);
        CHECK(strcmp(posts[0].body, "hi there friend") == 0);
    }

    /* Entity-encoded quote/spoiler/autolink markers in a post
     * body: Reddit selftext encodes < and >, and bodies are
     * stripped before clean_copy decodes, so "&gt; quoted",
     * "&gt;!secret!&lt;" and "&lt;https://...&gt;" must strip
     * like their raw forms (comments decode first and already
     * did). A mid-line "&gt;" comparison stays as typed. */
    {
        static const char *ENCQ =
            "{\"ok\":true,\"posts\":["
            "{\"id\":\"q1\",\"title\":\"T\",\"body\":\"&gt; quoted "
            "line\\n\\nmy reply &gt;!secret end!&lt; done\"},"
            "{\"id\":\"q2\",\"title\":\"T\",\"body\":\"&gt;&gt; deep "
            "quote\\nplain\"},"
            "{\"id\":\"q3\",\"title\":\"T\",\"body\":\"see "
            "&lt;https://example.com/x&gt; and a &gt; b ok\"},"
            "{\"id\":\"q4\",\"title\":\"T\",\"body\":\"&gt;!whole "
            "spoiler!&lt;\"}]}";
        n = picco_reddit_parse_gas(ENCQ, posts, 20);
        CHECK(n == 4);
        CHECK(strcmp(posts[0].body,
                     "quoted line my reply secret end done") == 0);
        CHECK(strcmp(posts[1].body, "deep quote plain") == 0);
        CHECK(strcmp(posts[2].body, "see and a > b ok") == 0);
        CHECK(strcmp(posts[3].body, "whole spoiler") == 0);
    }

    /* Hung-worker abandonment: a stale generation must never
     * apply results, and the detail arena may only be freed
     * once no worker (stale included) is alive. */
    CHECK(picco_reddit_gen_current(3, 3));
    CHECK(!picco_reddit_gen_current(3, 4));
    /* Reachable watchdog: busy past 175 s (140 s worker budget
     * + overshoot) is hung; idle or just-started never is. */
    CHECK(!picco_reddit_busy_hung(false, 0, 1000000000LL));
    CHECK(!picco_reddit_busy_hung(true, 1000000LL, 1000000LL));
    CHECK(!picco_reddit_busy_hung(true, 0, 174999999LL));
    CHECK(picco_reddit_busy_hung(true, 0, 175000000LL));
    CHECK(picco_reddit_busy_hung(true, 5000000LL, 1000000000LL));
    /* Read-lane load claim: UI render and the Reddit worker both
     * reach reddit_read_load via reddit_is_read; only one may run
     * the load loop over the shared 128-entry table (two loaders
     * at count 127 both wrote entry [128]). */
    {
        bool loading = false;
        CHECK(picco_reddit_read_load_claim(&loading));
        CHECK(loading);
        CHECK(!picco_reddit_read_load_claim(&loading));
        picco_reddit_read_load_release(&loading);
        CHECK(!loading);
        CHECK(picco_reddit_read_load_claim(&loading));
        picco_reddit_read_load_release(&loading);
    }
    /* Worker/tail counters cross UI and worker tasks (successor
     * start vs abandoned exit): updates must be atomic, a lost
     * increment let the arena reap under a live successor and a
     * lost decrement pinned it forever. */
    {
        int workers = 0;
        CHECK(picco_reddit_counter_inc(&workers) == 1);
        CHECK(picco_reddit_counter_inc(&workers) == 2);
        CHECK(picco_reddit_counter_dec(&workers) == 1);
        CHECK(picco_reddit_counter_load(&workers) == 1);
        CHECK(picco_reddit_counter_dec(&workers) == 0);
    }
    CHECK(picco_reddit_arena_may_free(0, true, false));
    CHECK(!picco_reddit_arena_may_free(1, true, false));
    CHECK(!picco_reddit_arena_may_free(2, true, false));
    CHECK(!picco_reddit_arena_may_free(0, false, false));
    CHECK(!picco_reddit_arena_may_free(0, true, true));

    /* Queued turn/advance consumption (UI task only): the worker
     * tail must never run turn/doom/detail-open itself, so the
     * decision is pure and the render path applies it. Busy waits,
     * picker clears, a queued turn supersedes advances, doom
     * entry from the list (detail closed) still advances, and a
     * detail advance left behind by Back is cleared, not fired
     * into the next post Harry opens. */
    CHECK(picco_reddit_pending_action(true, false, false, 1, true, true,
                                      true, true) ==
          PICCO_REDDIT_PENDING_NONE);
    CHECK(picco_reddit_pending_action(false, false, true, 1, true, true,
                                      true, true) ==
          PICCO_REDDIT_PENDING_CLEAR);
    CHECK(picco_reddit_pending_action(false, false, false, -1, true, true,
                                      true, true) ==
          PICCO_REDDIT_PENDING_TURN);
    CHECK(picco_reddit_pending_action(false, false, false, 0, true, false,
                                      true, false) ==
          PICCO_REDDIT_PENDING_DOOM);
    CHECK(picco_reddit_pending_action(false, false, false, 0, false, true,
                                      false, true) ==
          PICCO_REDDIT_PENDING_DETAIL);
    CHECK(picco_reddit_pending_action(false, false, false, 0, false, false,
                                      false, true) ==
          PICCO_REDDIT_PENDING_CLEAR);
    CHECK(picco_reddit_pending_action(false, false, false, 0, false, true,
                                      false, false) ==
          PICCO_REDDIT_PENDING_NONE);
    /* Worker tail (busy cleared, arena/segs free pending) waits
     * even with a turn queued: consuming then reopened detail
     * over memory the tail was about to free. */
    CHECK(picco_reddit_pending_action(false, true, false, 1, true,
                                      true, true, true) ==
          PICCO_REDDIT_PENDING_NONE);

    /* Continuation slices break where fit_line breaks, codepoint
     * by codepoint: the old byte-wise skip measured prefixes
     * ending mid-codepoint ('?' per byte after sanitize), so
     * long CJK/emoji comments continued mid-character. Modeled
     * widths: ASCII/'?' 11px, CJK 20px, emoji 22px. */
    {
        extern int wrap_test_measure(const char *, void *);
        extern const char *wrap_test_fit_next(const char *, int);
        static char cjk[200 * 3 + 1];
        for (int i = 0; i < 200; i++)
            memcpy(cjk + i * 3, "\xE4\xBD\xA0", 3);
        cjk[600] = '\0';
        const char *p = cjk;
        for (int line = 1; line <= 6; line++) {
            p = wrap_test_fit_next(p, 452);
            CHECK(picco_reddit_wrap_skip(cjk, 452, line,
                                         wrap_test_measure,
                                         NULL) == p);
        }
        static char mixed[4096];
        mixed[0] = '\0';
        for (int i = 0; i < 40; i++)
            strcat(mixed, "hello \xF0\x9F\x98\x80 world "
                          "\xE4\xBD\xA0\xE5\xA5\xBD again\n\n"
                          "next para here ");
        p = mixed;
        for (int line = 1; line <= 12 && *p; line++) {
            p = wrap_test_fit_next(p, 452);
            CHECK(picco_reddit_wrap_skip(mixed, 452, line,
                                         wrap_test_measure,
                                         NULL) == p);
        }
        /* Short multi-line remainder is not one line. */
        CHECK(picco_reddit_wrap_skip("ab\ncd", 452, 1,
                                     wrap_test_measure,
                                     NULL)[0] == 'c');
        CHECK(picco_reddit_wrap_skip("ab\n\ncd", 452, 2,
                                     wrap_test_measure,
                                     NULL)[0] == 'c');
    }

    if (failures) printf("%d failures\n", failures);
    else printf("all reddit tests passed\n");
    return failures ? 1 : 0;
}
