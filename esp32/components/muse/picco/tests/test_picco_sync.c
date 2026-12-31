/* Host tests for picco_sync_parse.h pure guards. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_sync.c -o /tmp/t && /tmp/t
 */
#include "picco_sync_parse.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Ordinary synced paths pass, including nested manga and dots
     * inside a component. */
    CHECK(picco_http_body_feasible(0, PICCO_HTTP_BODY_MAX_BYTES - 1));
    CHECK(!picco_http_body_feasible(0, PICCO_HTTP_BODY_MAX_BYTES));
    CHECK(!picco_http_body_feasible(PICCO_HTTP_BODY_MAX_BYTES, 1));
    CHECK(picco_sync_rel_path_ok("news/2026-12-19.txt"));
    CHECK(picco_sync_rel_path_ok("manga/One Piece/Vol.01 Ch.0001/001.jpg"));
    CHECK(picco_sync_rel_path_ok("books/.hack.epub"));
    CHECK(picco_sync_rel_path_ok("maps/home.png"));

    /* Escapes, root files, and the device's own state never sync. */
    CHECK(!picco_sync_rel_path_ok("../etc/passwd"));
    CHECK(!picco_sync_rel_path_ok("books/../../x"));
    CHECK(!picco_sync_rel_path_ok("/books/x.epub"));
    CHECK(!picco_sync_rel_path_ok("books//x.epub"));
    CHECK(!picco_sync_rel_path_ok("books/"));
    CHECK(!picco_sync_rel_path_ok("picco_config.json"));
    CHECK(!picco_sync_rel_path_ok(".picco_state/sync_key.json"));
    CHECK(!picco_sync_rel_path_ok(".picco_state/library.idx"));
    CHECK(!picco_sync_rel_path_ok("books\\x.epub"));
    CHECK(!picco_sync_rel_path_ok(NULL));
    CHECK(!picco_sync_rel_path_ok(""));

    /* Names FAT can't store verbatim would re-download forever. */
    CHECK(!picco_sync_rel_path_ok("books/CON.epub"));
    CHECK(!picco_sync_rel_path_ok("manga/Aux/001.jpg"));
    CHECK(!picco_sync_rel_path_ok("news/what?.txt"));
    CHECK(!picco_sync_rel_path_ok("books/Dune.epub "));
    CHECK(!picco_sync_rel_path_ok("books/Dune."));
    CHECK(picco_sync_rel_path_ok("books/Console.epub"));

    /* Download swap suffixes would collide with a real file. */
    CHECK(!picco_sync_rel_path_ok("manga/S/001.jpg.part"));
    CHECK(!picco_sync_rel_path_ok("books/x.epub.bak"));
    CHECK(picco_sync_rel_path_ok("books/part.epub"));

    /* Over-long paths truncate into collisions: rejected whole. */
    {
        char big[300];
        memset(big, 'a', sizeof(big) - 1);
        big[sizeof(big) - 1] = '\0';
        memcpy(big, "books/", 6);
        CHECK(!picco_sync_rel_path_ok(big));
    }

    /* Manifest sizes: exact counts only. */
    CHECK(picco_sync_manifest_size(true, 0) == 0);
    CHECK(picco_sync_manifest_size(true, 123456) == 123456);
    CHECK(picco_sync_manifest_size(false, 123456) == -1);
    CHECK(picco_sync_manifest_size(true, 1.5) == -1);
    CHECK(picco_sync_manifest_size(true, -5) == -1);
    CHECK(picco_sync_manifest_size(true, 1e30) == -1);

    /* Manifest attempt plan (overnight logs 2026-12-30): Code.gs
     * serves its cached manifest only while <15 min old, so an
     * hourly quiet sync almost always pays the ~1 min Drive walk,
     * during which the script sends no bytes. The old quiet
     * 60 s per-op timeout therefore EAGAIN'd three times in a
     * row (manual fresh already had 120 s). First attempt gets
     * the rebuild budget either way; retries read the cache the
     * rebuild wrote, after a wait long enough for a timed-out
     * server execution to finish and write it; two silent
     * timeouts give up instead of burning a third. */
    CHECK(picco_sync_manifest_timeout_ms(0) == 120000);
    CHECK(picco_sync_manifest_timeout_ms(1) == 60000);
    CHECK(picco_sync_manifest_timeout_ms(2) == 60000);
    CHECK(picco_sync_manifest_wait_ms(1, true) == 20000);
    CHECK(picco_sync_manifest_wait_ms(2, true) == 20000);
    CHECK(picco_sync_manifest_wait_ms(1, false) == 3000);
    CHECK(picco_sync_manifest_wait_ms(2, false) == 8000);
    CHECK(picco_sync_manifest_retry(0, 1));
    CHECK(!picco_sync_manifest_retry(1, 2));
    CHECK(picco_sync_manifest_retry(1, 0));
    CHECK(picco_sync_manifest_retry(1, 1));
    CHECK(!picco_sync_manifest_retry(2, 0));

    /* Manifest epochs: sane range only, no UB casts. */
    CHECK(picco_sync_manifest_epoch(true, 1766000000) == 1766000000);
    CHECK(picco_sync_manifest_epoch(true, 1e30) == 0);
    CHECK(picco_sync_manifest_epoch(true, 123) == 0);
    CHECK(picco_sync_manifest_epoch(false, 1766000000) == 0);
    CHECK(picco_sync_manifest_epoch(true, NAN) == 0);
    CHECK(picco_sync_manifest_size(true, NAN) == -1);

    /* Query encoding: separators and spaces can't smuggle params. */
    {
        char out[64];
        CHECK(picco_sync_url_encode("abc-DEF_123", out, sizeof(out)));
        CHECK(strcmp(out, "abc-DEF_123") == 0);
        CHECK(picco_sync_url_encode("a&b#c d=e", out, sizeof(out)));
        CHECK(strcmp(out, "a%26b%23c%20d%3De") == 0);
        CHECK(!picco_sync_url_encode("abcdef", out, 4));
        CHECK(!picco_sync_url_encode(NULL, out, sizeof(out)));
    }

    /* GAS separator follows an existing query. */
    CHECK(picco_sync_gas_sep("https://script.google.com/macros/s/X/exec") == '?');
    CHECK(picco_sync_gas_sep("https://example.com/exec?usp=sharing") == '&');
    CHECK(picco_sync_gas_sep(NULL) == '?');

    /* Actions are internal names only. */
    CHECK(picco_sync_action_ok("manifest"));
    CHECK(picco_sync_action_ok("reddit_comments"));
    CHECK(!picco_sync_action_ok("manifest&token=x"));
    CHECK(!picco_sync_action_ok("Manifest"));
    CHECK(!picco_sync_action_ok(""));
    CHECK(!picco_sync_action_ok(NULL));

    /* GAS URL: https only, no fragment swallowing the query. */
    CHECK(picco_sync_gas_url_ok("https://script.google.com/macros/s/X/exec"));
    CHECK(picco_sync_gas_url_ok("https://example.com/exec?usp=sharing"));
    CHECK(picco_sync_gas_url_ok("HTTPS://script.google.com/macros/s/X/exec"));
    CHECK(!picco_sync_gas_url_ok("http://script.google.com/macros/s/X/exec"));
    CHECK(!picco_sync_gas_url_ok("https://example.com/exec#frag"));
    CHECK(!picco_sync_gas_url_ok("https://"));
    CHECK(!picco_sync_gas_url_ok("https:///exec"));
    CHECK(!picco_sync_gas_url_ok("https://exa mple.com/exec"));
    CHECK(!picco_sync_gas_url_ok(""));
    CHECK(!picco_sync_gas_url_ok(NULL));

    /* Item-only filter: folder boundary, not raw prefix. */
    CHECK(picco_sync_item_match("manga/One", "manga/One/Ch.1/001.jpg"));
    CHECK(picco_sync_item_match("manga/One/", "manga/One/Ch.1/001.jpg"));
    CHECK(picco_sync_item_match("books/Dune.epub", "books/Dune.epub"));
    CHECK(!picco_sync_item_match("manga/One", "manga/One Piece/Ch.1/001.jpg"));
    CHECK(!picco_sync_item_match("manga/One", "manga/OneX/Ch.1/001.jpg"));
    CHECK(!picco_sync_item_match("books/Dune.epub", "books/Dune.epub2"));
    CHECK(!picco_sync_item_match("", "books/Dune.epub"));
    CHECK(!picco_sync_item_match("books/Dune.epub", NULL));
    /* FAT is case-insensitive and the tapped prefix comes from the card
     * scan while manifest paths come from Drive: a case-only rename
     * must still match, or Download finishes having fetched nothing. */
    CHECK(picco_sync_item_match("manga/One Piece", "Manga/one piece/Ch.1/001.jpg"));
    CHECK(picco_sync_item_match("books/dune.epub", "Books/DUNE.EPUB"));
    CHECK(!picco_sync_item_match("manga/one", "Manga/One Piece/Ch.1/001.jpg"));

    /* Prune: below a library folder only, whatever its name length. */
    CHECK(picco_sync_prune_ok("/sdcard/manga/One Piece"));
    CHECK(picco_sync_prune_ok("/sdcard/comics/2026"));
    CHECK(!picco_sync_prune_ok("/sdcard/comics"));
    CHECK(!picco_sync_prune_ok("/sdcard/manga"));
    CHECK(!picco_sync_prune_ok("/sdcard/news"));
    CHECK(!picco_sync_prune_ok("/sdcard/"));
    CHECK(!picco_sync_prune_ok("/sdcard"));
    CHECK(!picco_sync_prune_ok(NULL));

    /* Synced-sizes lines: exact shape or no index entry. */
    CHECK(picco_sync_sizes_size("123\tbooks/a.epub", 16) == 123);
    CHECK(picco_sync_sizes_size("0\tmanga/S/001.png", 17) == 0);
    CHECK(picco_sync_sizes_size("x\tbooks/a.epub", 14) == -1);
    CHECK(picco_sync_sizes_size("-5\tbooks/a.epub", 15) == -1);
    CHECK(picco_sync_sizes_size("12x\tbooks/a.epub", 16) == -1);
    CHECK(picco_sync_sizes_size("99999999999\tbooks/a.epub", 24) == -1);
    CHECK(picco_sync_sizes_size("123 books/a.epub", 16) == -1);
    CHECK(picco_sync_sizes_size("123\t", 4) == -1);
    CHECK(picco_sync_sizes_size("", 0) == -1);
    CHECK(picco_sync_sizes_size(NULL, 0) == -1);

    /* Sizes lines carry the manifest "updated" epoch: a same-size
     * replacement in Drive (or a re-converted page, size 0) must
     * re-download, not trust size alone forever. Legacy lines have
     * no epoch: unknown, trusted once, baseline recorded then. */
    {
        int64_t sz = -1, upd = -1;
        size_t off = 0;
        const char *nl = "123\t1766700000\tbooks/a.epub";
        CHECK(picco_sync_sizes_parse(nl, strlen(nl), &sz, &upd, &off));
        CHECK(sz == 123 && upd == 1766700000);
        CHECK(strcmp(nl + off, "books/a.epub") == 0);
        const char *leg = "123\tbooks/a.epub";
        CHECK(picco_sync_sizes_parse(leg, strlen(leg), &sz, &upd, &off));
        CHECK(sz == 123 && upd == 0);
        CHECK(strcmp(leg + off, "books/a.epub") == 0);
        const char *bad = "123\t99999999999\tbooks/a.epub";
        CHECK(!picco_sync_sizes_parse(bad, strlen(bad), &sz, &upd, &off));
        const char *bad2 = "123\t1766700000\t";
        CHECK(!picco_sync_sizes_parse(bad2, strlen(bad2), &sz, &upd, &off));
    }
    CHECK(picco_sync_sizes_stale(1766700000, 1766703600));
    CHECK(!picco_sync_sizes_stale(1766700000, 1766700000));
    CHECK(!picco_sync_sizes_stale(0, 1766703600));   /* legacy: no baseline */
    CHECK(!picco_sync_sizes_stale(1766700000, 0));   /* old script */

    /* Mirror eligibility: news/maps/comics yes, books/manga never. */
    CHECK(picco_sync_mirror_eligible("news/2026-12-19.txt"));
    CHECK(picco_sync_mirror_eligible("comics/xkcd/1.png"));
    CHECK(!picco_sync_mirror_eligible("books/Dune.epub"));
    CHECK(!picco_sync_mirror_eligible("manga/One/Ch.1/001.jpg"));
    CHECK(!picco_sync_mirror_eligible("../news/x.txt"));
    CHECK(!picco_sync_mirror_eligible(NULL));

    /* Missing-id guard: a manifest entry with a valid path but no
     * string id is skipped by the download pass, so it must still
     * reach the seen list or mirror deletion treats its card copy
     * as gone from Drive. Valid-id entries take the normal path
     * (no duplicate seen record); news/ is the RSS purge's lane;
     * unsafe paths are never recorded. */
    CHECK(picco_sync_seen_guard(false, "comics/xkcd/1.png"));
    CHECK(picco_sync_seen_guard(false, "maps/home.png"));
    CHECK(picco_sync_seen_guard(false, "books/Dune.epub"));
    CHECK(!picco_sync_seen_guard(true, "comics/xkcd/1.png"));
    CHECK(!picco_sync_seen_guard(false, "news/2026-12-19.txt"));
    CHECK(!picco_sync_seen_guard(false, "NEWS/2026-12-19.txt"));
    CHECK(!picco_sync_seen_guard(false, "../comics/x.png"));
    CHECK(!picco_sync_seen_guard(false, ".picco_state/x.txt"));
    CHECK(!picco_sync_seen_guard(false, NULL));
    CHECK(!picco_sync_seen_guard(false, ""));

    /* Chunk bookkeeping: full, legacy, partial, malformed. */
    {
        picco_sync_chunk_t c;
        int64_t total = -1;
        const char *full = "{\"ok\":true,\"total\":1000,\"offset\":0,"
                           "\"length\":400,\"eof\":false,\"data_b64\":\"AA==\"}";
        CHECK(picco_sync_chunk_parse(full, &c) == 1);
        CHECK(c.total == 1000 && c.offset == 0 && c.length == 400 && !c.eof);
        CHECK(picco_sync_chunk_ok(1, &c, 0, 524288, 400, false, -1, &total));
        CHECK(total == 1000);
        /* Same total next chunk, landing exactly on eof. */
        const char *last = "{\"ok\":true,\"total\":1000,\"offset\":400,"
                           "\"length\":600,\"eof\":true,\"data_b64\":\"AA==\"}";
        CHECK(picco_sync_chunk_parse(last, &c) == 1);
        CHECK(picco_sync_chunk_ok(1, &c, 400, 524288, 600, true, 1000, &total));
        /* Total moved mid-file (changed in Drive): splice refused. */
        const char *moved = "{\"ok\":true,\"total\":1200,\"offset\":400,"
                            "\"length\":600,\"eof\":false,\"data_b64\":\"AA==\"}";
        CHECK(picco_sync_chunk_parse(moved, &c) == 1);
        CHECK(!picco_sync_chunk_ok(1, &c, 400, 524288, 600, false, 1000, &total));
        /* Wrong offset, over-limit, length mismatch, lying eof. */
        CHECK(!picco_sync_chunk_ok(1, &c, 0, 524288, 600, false, -1, &total));
        CHECK(picco_sync_chunk_parse(full, &c) == 1);
        CHECK(!picco_sync_chunk_ok(1, &c, 0, 100, 400, false, -1, &total));
        CHECK(!picco_sync_chunk_ok(1, &c, 0, 524288, 399, false, -1, &total));
        const char *lie = "{\"ok\":true,\"total\":1000,\"offset\":0,"
                          "\"length\":400,\"eof\":true,\"data_b64\":\"AA==\"}";
        CHECK(picco_sync_chunk_parse(lie, &c) == 1);
        CHECK(!picco_sync_chunk_ok(1, &c, 0, 524288, 400, true, -1, &total));
        /* Empty non-eof chunk is a stall, empty eof is a 0-byte file. */
        const char *stall = "{\"ok\":true,\"total\":1000,\"offset\":0,"
                            "\"length\":0,\"eof\":false,\"data_b64\":\"\"}";
        CHECK(picco_sync_chunk_parse(stall, &c) == 1);
        CHECK(!picco_sync_chunk_ok(1, &c, 0, 524288, 0, false, -1, &total));
        const char *empty = "{\"ok\":true,\"total\":0,\"offset\":0,"
                            "\"length\":0,\"eof\":true,\"data_b64\":\"\"}";
        CHECK(picco_sync_chunk_parse(empty, &c) == 1);
        CHECK(picco_sync_chunk_ok(1, &c, 0, 524288, 0, true, -1, &total));
        CHECK(total == 0);
        /* Legacy reply: no fields, eof-only; never after bookkeeping. */
        const char *legacy = "{\"ok\":true,\"data_b64\":\"AA==\"}";
        CHECK(picco_sync_chunk_parse(legacy, &c) == 0);
        CHECK(picco_sync_chunk_ok(0, &c, 0, 524288, 10, false, -1, &total));
        CHECK(!picco_sync_chunk_ok(0, &c, 0, 524288, 0, false, -1, &total));
        CHECK(picco_sync_chunk_ok(0, &c, 0, 524288, 0, true, -1, &total));
        CHECK(!picco_sync_chunk_ok(0, &c, 400, 524288, 10, false, 1000, &total));
        /* Partial/malformed bookkeeping is refused whole. */
        CHECK(picco_sync_chunk_parse("{\"total\":1000,\"data_b64\":\"\"}", &c) == -1);
        CHECK(picco_sync_chunk_parse(
            "{\"total\":1.5,\"offset\":0,\"length\":1,\"eof\":true,"
            "\"data_b64\":\"\"}", &c) == -1);
        CHECK(picco_sync_chunk_parse(
            "{\"total\":-5,\"offset\":0,\"length\":1,\"eof\":true,"
            "\"data_b64\":\"\"}", &c) == -1);
        CHECK(picco_sync_chunk_parse(NULL, &c) == -1);
        CHECK(!picco_sync_chunk_ok(-1, &c, 0, 524288, 10, true, -1, &total));
    }

    /* Torn status copy: NUL-ended, control-free, counts clamped. */
    {
        int downloaded = -3, total = 50, done = 999, eta = 999999, rate = -1;
        char status[16];
        memset(status, 'x', sizeof(status));   /* no NUL at all */
        status[3] = '\n';
        picco_sync_status_sane(&downloaded, &total, &done, &eta, &rate,
                               status, sizeof(status));
        CHECK(downloaded == 0 && total == 50 && done == 50);
        CHECK(eta == 86400 && rate == 0);
        CHECK(status[15] == '\0' && status[3] == ' ');
        CHECK(strlen(status) == 15);
    }

    /* RSS purge: only plain files under news/. */
    CHECK(picco_sync_rss_purge_ok("news/2026-12-19.txt"));
    CHECK(picco_sync_rss_purge_ok("news/feed/item.txt"));
    CHECK(!picco_sync_rss_purge_ok("books/Dune.epub"));
    CHECK(!picco_sync_rss_purge_ok("manga/One/001.jpg"));
    CHECK(!picco_sync_rss_purge_ok(".picco_state/dash-news.txt"));
    CHECK(!picco_sync_rss_purge_ok("news/../books/x.epub"));
    CHECK(!picco_sync_rss_purge_ok("news"));
    CHECK(!picco_sync_rss_purge_ok(NULL));
    /* FAT is case-insensitive: capitalised lanes get same guards. */
    CHECK(!picco_sync_rel_path_ok(".Picco_State/sync_key.json"));
    CHECK(!picco_sync_mirror_eligible("Books/Dune.epub"));
    CHECK(!picco_sync_mirror_eligible("MANGA/One/001.jpg"));
    CHECK(picco_sync_rss_purge_ok("News/2026-12-19.txt"));
    CHECK(picco_sync_rss_purge_ok("news/item.txt.part"));
    CHECK(picco_sync_rss_purge_ok("news/item.txt.bak"));
    CHECK(!picco_sync_rss_purge_ok("books/Dune.epub.part"));

    /* Seen-set identity is case-insensitive (FAT): a case-only
     * Drive rename must not read as "gone" to mirror deletion. */
    {
        const char *a = "Comics/Garfield/2026-12-22.jpg";
        const char *b = "comics/garfield/2026-12-22.JPG";
        CHECK(picco_sync_path_hash_ci(a, strlen(a)) ==
              picco_sync_path_hash_ci(b, strlen(b)));
        CHECK(picco_sync_path_hash_ci(a, strlen(a)) !=
              picco_sync_path_hash_ci("comics/garfield/2026-12-23.jpg",
                                      strlen("comics/garfield/2026-12-23.jpg")));
        CHECK(picco_sync_seen_match("Comics/Garfield/2026-12-22.jpg\n",
                                    b, strlen(b)));
        CHECK(!picco_sync_seen_match("Comics/Garfield/2026-12-22.jpg\n",
                                     "comics/garfield/2026-12-22.jp",
                                     strlen("comics/garfield/2026-12-22.jp")));
        CHECK(!picco_sync_seen_match("comics/garfield/2026-12-22.jpg.bak\n",
                                     b, strlen(b)));
        CHECK(!picco_sync_seen_match(NULL, b, strlen(b)));
    }

    /* Failed re-download: a non-empty old copy stays in the index
     * (recorded at its old size, so the next sync retries); no old
     * copy means the pass cannot prove the item, index incomplete. */
    CHECK(picco_sync_failed_keep_old(12345));
    CHECK(picco_sync_failed_keep_old(1));
    CHECK(!picco_sync_failed_keep_old(0));
    CHECK(!picco_sync_failed_keep_old(-1));

    /* Empty download (Drive file truncated to 0, or a page
     * conversion that produced nothing): never swap it over a
     * readable old copy. With no old copy the empty file lands
     * as before, so a genuinely empty new item still indexes. */
    CHECK(picco_sync_empty_keep_old(0, 12345));
    CHECK(picco_sync_empty_keep_old(0, 1));
    CHECK(!picco_sync_empty_keep_old(0, 0));
    CHECK(!picco_sync_empty_keep_old(0, -1));
    CHECK(!picco_sync_empty_keep_old(1, 12345));
    CHECK(!picco_sync_empty_keep_old(-1, 12345));

    /* Download abort streak: only transport/systemic failures
     * count. 20 per-file refusals (404/403/bad chunk reply) early
     * in the sorted queue aborted every sync at the same point,
     * so nothing behind them ever landed. */
    CHECK(picco_sync_dl_fail_counts(0, true, false));    /* no response */
    CHECK(picco_sync_dl_fail_counts(500, true, false));
    CHECK(picco_sync_dl_fail_counts(503, true, false));
    CHECK(picco_sync_dl_fail_counts(200, true, true));   /* card-full write */
    CHECK(!picco_sync_dl_fail_counts(404, true, false));
    CHECK(!picco_sync_dl_fail_counts(403, true, false));
    CHECK(!picco_sync_dl_fail_counts(410, true, false));
    CHECK(!picco_sync_dl_fail_counts(200, true, false)); /* bad chunk reply */
    CHECK(!picco_sync_dl_fail_counts(0, false, false));  /* dest folder etc */

    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("sync parse tests ok\n");
    return 0;
}
