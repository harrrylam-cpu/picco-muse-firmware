/* Host tests for picco_stocks.c pure logic. Not built into firmware.
 *   cc -Wall -Wextra -Werror -I.. test_picco_stocks.c \
 *      ../picco_stocks.c -o /tmp/t && /tmp/t
 */
#include "picco_stocks.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

int main(void)
{
    /* Watchlist: 50 unique symbols, names present, lookup sane. */
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        CHECK(picco_stocks_symbol(i)[0]);
        CHECK(picco_stocks_name(i)[0]);
        CHECK(picco_stocks_index(picco_stocks_symbol(i)) == i);
        for (int j = i + 1; j < PICCO_STOCK_COUNT; j++)
            CHECK(strcmp(picco_stocks_symbol(i),
                         picco_stocks_symbol(j)) != 0);
    }
    CHECK(picco_stocks_index("ZZZZ") == -1);
    CHECK(picco_stocks_index(NULL) == -1);
    CHECK(picco_stocks_symbol(-1) == picco_stocks_symbol(0));
    CHECK(picco_stocks_name(99)[0] == '\0');

    /* Snapshot: labelled, positive, not pretending to be live. */
    picco_stock_prices_t p;
    picco_stocks_snapshot(&p);
    CHECK(p.source == PICCO_STOCKS_SRC_SNAPSHOT);
    CHECK(p.epoch == 0 && p.applied == 0);
    CHECK(picco_stocks_snapshot_date()[0]);
    for (int i = 0; i < PICCO_STOCK_COUNT; i++)
        CHECK(p.price_cents[i] > 0);

    /* Fresh game: $5,000 cash, nothing held, bench == starter. */
    picco_stocks_game_t g;
    picco_stocks_reset(&g, &p, 1766000000);
    CHECK(g.cash_cents == 500000);
    CHECK(picco_stocks_total_cents(&g, &p) == 500000);
    CHECK(picco_stocks_pnl_cents(&g, &p) == 0);
    CHECK(picco_stocks_bench_cents(&g, &p) == 500000);
    CHECK(picco_stocks_validate(&g));
    CHECK(strstr(picco_stocks_coach(&g, &p), "Five grand") != NULL);

    /* Buy math + average cost across two prices. */
    int aapl = picco_stocks_index("AAPL");
    int32_t px = p.price_cents[aapl];
    CHECK(picco_stocks_max_buy(&g, &p, aapl) == 500000 / px);
    CHECK(picco_stocks_buy(&g, &p, aapl, 5) == PICCO_STOCKS_OK);
    CHECK(g.shares[aapl] == 5);
    CHECK(g.cash_cents == 500000 - 5 * px);
    CHECK(g.avg_cost_cents[aapl] == px);
    CHECK(picco_stocks_total_cents(&g, &p) == 500000);
    p.price_cents[aapl] = px + 1000;              /* +$10 */
    CHECK(picco_stocks_buy(&g, &p, aapl, 5) == PICCO_STOCKS_OK);
    CHECK(g.avg_cost_cents[aapl] == px + 500);    /* weighted */
    CHECK(picco_stocks_position_pnl_cents(&g, &p, aapl) ==
          10 * 500);
    CHECK(g.trades == 2);

    /* Insufficient funds / shares / bad args change nothing. */
    int32_t cash = g.cash_cents;
    CHECK(picco_stocks_buy(&g, &p, aapl, 100000) ==
          PICCO_STOCKS_NO_CASH);
    CHECK(g.cash_cents == cash && g.shares[aapl] == 10);
    CHECK(picco_stocks_sell(&g, &p, aapl, 11) ==
          PICCO_STOCKS_NO_SHARES);
    CHECK(g.shares[aapl] == 10 && g.cash_cents == cash);
    CHECK(picco_stocks_buy(&g, &p, -1, 1) == PICCO_STOCKS_BAD);
    CHECK(picco_stocks_buy(&g, &p, aapl, 0) == PICCO_STOCKS_BAD);
    CHECK(picco_stocks_sell(&g, &p, 99, 1) == PICCO_STOCKS_BAD);

    /* Sell: realized P&L vs average, flat forgets the average. */
    CHECK(picco_stocks_sell(&g, &p, aapl, 4) == PICCO_STOCKS_OK);
    CHECK(g.realized_cents == 4 * 500);
    CHECK(g.shares[aapl] == 6);
    CHECK(g.avg_cost_cents[aapl] == px + 500);
    CHECK(picco_stocks_sell(&g, &p, aapl, 6) == PICCO_STOCKS_OK);
    CHECK(g.shares[aapl] == 0 && g.avg_cost_cents[aapl] == 0);
    CHECK(g.realized_cents == 10 * 500);
    CHECK(picco_stocks_pnl_cents(&g, &p) == 10 * 500);
    CHECK(picco_stocks_validate(&g));

    /* Hold counts, coach reacts to all-cash after trading. */
    picco_stocks_hold(&g);
    CHECK(g.holds == 1);
    CHECK(strstr(picco_stocks_coach(&g, &p), "All cash") != NULL);

    /* Benchmark moves with the basket, not with the player. */
    picco_stocks_snapshot(&p);
    picco_stocks_reset(&g, &p, 0);
    for (int i = 0; i < PICCO_STOCK_COUNT; i++)
        p.price_cents[i] *= 2;
    CHECK(picco_stocks_bench_cents(&g, &p) == 1000000);
    CHECK(picco_stocks_total_cents(&g, &p) == 500000);
    p.price_cents[0] = g.start_price_cents[0];   /* one flat name */
    int64_t bench = picco_stocks_bench_cents(&g, &p);
    CHECK(bench > 500000 && bench < 1000000);

    /* Concentration + big-move coach lines. */
    picco_stocks_snapshot(&p);
    picco_stocks_reset(&g, &p, 0);
    int shop = picco_stocks_index("SHOP");
    int maxq = picco_stocks_max_buy(&g, &p, shop);
    CHECK(picco_stocks_buy(&g, &p, shop, maxq) == PICCO_STOCKS_OK);
    CHECK(strstr(picco_stocks_coach(&g, &p), "carrying") != NULL);
    p.price_cents[shop] /= 2;                    /* crash */
    CHECK(picco_stocks_pnl_cents(&g, &p) < -50000);
    /* (concentration still wins the quip; sell down, then crash) */
    CHECK(picco_stocks_sell(&g, &p, shop, maxq - 1) ==
          PICCO_STOCKS_OK);
    CHECK(strstr(picco_stocks_coach(&g, &p), "Down over") != NULL);

    /* Cache parsing: good lines land, junk is ignored, epoch is
     * the newest quote, snapshot fills the rest. */
    picco_stocks_snapshot(&p);
    int32_t snap_msft = p.price_cents[picco_stocks_index("MSFT")];
    int applied = picco_stocks_apply_cache(&p,
        "# fetched by apps script\n"
        "AAPL,300.25,1766000000\n"
        "NVDA,200,1766003600\n"
        "ZZZZ,10.00,1766003600\n"        /* unknown symbol */
        "TSLA,-5,1766003600\n"           /* negative price */
        "AMZN,99999999,1766003600\n"     /* absurd price */
        "GOOGL,315.605,1766003600\n"     /* rounds to 31561 */
        "SHOP,168.90\n"                  /* missing epoch */
        "RY,172.40,notanumber\n"
        "\n"
        " MSFT , 520.00 , 1766000000 \n" /* spaces forgiven */
        , 1766100000);
    CHECK(applied == 4);
    CHECK(p.source == PICCO_STOCKS_SRC_CACHE);
    CHECK(p.applied == 4);
    CHECK(p.epoch == 1766000000);  /* stalest applied, not newest */
    CHECK(p.price_cents[aapl] == 30025);
    CHECK(p.price_cents[picco_stocks_index("NVDA")] == 20000);
    CHECK(p.price_cents[picco_stocks_index("GOOGL")] == 31561);
    CHECK(p.price_cents[picco_stocks_index("MSFT")] == 52000);
    (void)snap_msft;
    CHECK(picco_stocks_apply_cache(&p, "", 0) == 0);
    CHECK(picco_stocks_apply_cache(&p, NULL, 0) == 0);
    CHECK(picco_stocks_apply_cache(NULL, "AAPL,1,1\n", 0) == 0);

    /* A game reset at cached prices anchors the bench there. */
    picco_stocks_reset(&g, &p, 1766003600);
    CHECK(picco_stocks_bench_cents(&g, &p) == 500000);
    CHECK(g.started_epoch == 1766003600);

    /* Validate rejects torn/foreign blobs. */
    picco_stocks_game_t bad = g;
    bad.magic = 0;
    CHECK(!picco_stocks_validate(&bad));
    bad = g; bad.cash_cents = -1;
    CHECK(!picco_stocks_validate(&bad));
    bad = g; bad.shares[0] = -3;
    CHECK(!picco_stocks_validate(&bad));
    bad = g; bad.avg_cost_cents[0] = 100;   /* avg without shares */
    CHECK(!picco_stocks_validate(&bad));
    bad = g; bad.start_price_cents[0] = 0;
    CHECK(!picco_stocks_validate(&bad));
    CHECK(!picco_stocks_validate(NULL));

    /* Duplicate cache lines: last wins, counted once, epoch=stalest. */
    picco_stocks_snapshot(&p);
    applied = picco_stocks_apply_cache(&p,
        "AAPL,100.00,1766000000\n"
        "AAPL,110.00,1766007200\n"
        "AAPL,120.00,1766010800\n"
        "NVDA,200.00,1765990000\n", 1766100000);
    CHECK(applied == 2 && p.applied == 2);
    CHECK(p.price_cents[aapl] == 12000);
    CHECK(p.epoch == 1765990000);  /* NVDA stale, not masked by AAPL */

    /* Sell overflow: moonshot price rejects unchanged, no wrap. */
    picco_stocks_snapshot(&p);
    picco_stocks_reset(&g, &p, 0);
    g.shares[aapl] = 100000;
    g.avg_cost_cents[aapl] = 100;
    g.cash_cents = 1000000000;
    p.price_cents[aapl] = 2000000000;  /* $20M/share absurdity */
    int32_t cash_before = g.cash_cents;
    CHECK(picco_stocks_sell(&g, &p, aapl, 100000) == PICCO_STOCKS_BAD);
    CHECK(g.cash_cents == cash_before && g.shares[aapl] == 100000);
    CHECK(g.realized_cents == 0);
    /* Coach with huge cash: cash*100 must not overflow int32. */
    g.shares[aapl] = 1; g.avg_cost_cents[aapl] = 100;
    p.price_cents[aapl] = 100;
    g.cash_cents = 2000000000;
    CHECK(picco_stocks_coach(&g, &p)[0]);

    /* Money formatting. */
    char buf[32];
    picco_stocks_format_cents(500000, buf, sizeof(buf));
    CHECK(strcmp(buf, "$5,000.00") == 0);
    picco_stocks_format_cents(-1230, buf, sizeof(buf));
    CHECK(strcmp(buf, "-$12.30") == 0);
    picco_stocks_format_cents(5, buf, sizeof(buf));
    CHECK(strcmp(buf, "$0.05") == 0);
    picco_stocks_format_cents(123456789, buf, sizeof(buf));
    CHECK(strcmp(buf, "$1,234,567.89") == 0);
    picco_stocks_format_cents(500000, buf, 4);   /* truncates safely */
    CHECK(buf[3] == '\0');

    /* Old-epoch / trailing-junk cache lines are ignored. */
    picco_stocks_snapshot(&p);
    applied = picco_stocks_apply_cache(&p,
        "AAPL,100.00,123\n"
        "NVDA,200.00,1766000000 junk\n"
        "MSFT,300.00,1766000000 \n", 1766100000);
    CHECK(applied == 1);
    CHECK(p.price_cents[picco_stocks_index("MSFT")] == 30000);
    /* Reset with a zero anchor falls back, still validates. */
    picco_stocks_snapshot(&p);
    p.price_cents[0] = 0;
    picco_stocks_reset(&g, &p, 0);
    CHECK(picco_stocks_validate(&g));
    CHECK(g.start_price_cents[0] > 0);
    /* Bench cap: absurd price cannot overflow. */
    p.price_cents[0] = 2000000000;
    CHECK(picco_stocks_bench_cents(&g, &p) > 0);
    /* Counter saturation + max_buy with no cash. */
    g.trades = 1000000000; g.holds = 1000000000;
    picco_stocks_hold(&g);
    CHECK(g.holds == 1000000000);
    CHECK(picco_stocks_coach(&g, &p)[0]);
    g.cash_cents = 0;
    CHECK(picco_stocks_max_buy(&g, &p, aapl) == 0);
    bad = g; bad.trades = 2000000000;
    CHECK(!picco_stocks_validate(&bad));
    bad = g; bad.started_epoch = 123;
    CHECK(!picco_stocks_validate(&bad));
    /* INT64_MIN formatting does not UB. */
    picco_stocks_format_cents(-9223372036854775807LL - 1, buf, sizeof(buf));
    CHECK(buf[0] == '-');

    /* Stale duplicate must not rewind a fresh price; lowercase
     * symbol and future-dated quotes handled. */
    picco_stocks_snapshot(&p);
    applied = picco_stocks_apply_cache(&p,
        "aapl,120.00,1766010800\n"
        "AAPL,100.00,1766000000\n"      /* stale dup: ignored */
        "NVDA,200.00,1766200000\n"      /* future vs now: rejected */
        "MSFT,300.00,1766100300\n",     /* +300 s skew: allowed */
        1766100000);
    CHECK(applied == 2);
    CHECK(p.price_cents[aapl] == 12000);
    CHECK(p.epoch == 1766010800);
    /* Unset clock: no future check (cache may be the only truth). */
    picco_stocks_snapshot(&p);
    CHECK(picco_stocks_apply_cache(&p,
          "NVDA,200.00,1766200000\n", 0) == 1);

    /* Max buy is a trade buy() accepts: share-cap headroom and
     * the 1M qty ceiling, even with a 1-cent stock + huge cash. */
    picco_stocks_snapshot(&p);
    picco_stocks_reset(&g, &p, 0);
    g.cash_cents = 2000000000;
    p.price_cents[aapl] = 1;
    CHECK(picco_stocks_max_buy(&g, &p, aapl) == 1000000);
    CHECK(picco_stocks_buy(&g, &p, aapl, 1000000) == PICCO_STOCKS_OK);
    CHECK(picco_stocks_max_buy(&g, &p, aapl) == 0);
    CHECK(picco_stocks_sell(&g, &p, aapl, 1000000) == PICCO_STOCKS_OK);
    CHECK(g.shares[aapl] == 0);
    /* Moonshot price above the validate cap cannot trade. */
    p.price_cents[aapl] = 100000001;
    CHECK(picco_stocks_max_buy(&g, &p, aapl) == 0);
    CHECK(picco_stocks_buy(&g, &p, aapl, 1) == PICCO_STOCKS_BAD);

    /* Wild reset clock cannot make the fresh game self-wipe. */
    picco_stocks_snapshot(&p);
    picco_stocks_reset(&g, &p, 9999999999LL);
    CHECK(g.started_epoch == 0 && picco_stocks_validate(&g));
    picco_stocks_reset(&g, &p, 1000000000);
    CHECK(g.started_epoch == 0 && picco_stocks_validate(&g));
    CHECK(picco_stocks_index("aapl") == aapl);
    CHECK(picco_stocks_index("AAPLx") == -1);

    /* BOM cache: first symbol still lands. Price cap aligns with
     * trade/validate; held shares need a cost basis; corrupt
     * negative counters cannot index the coach table backwards. */
    picco_stocks_snapshot(&p);
    CHECK(picco_stocks_apply_cache(&p,
          "\xEF\xBB\xBF" "AAPL,120.00,1766010800\n", 1766100000) == 1);
    CHECK(p.price_cents[aapl] == 12000);
    picco_stocks_snapshot(&p);
    CHECK(picco_stocks_apply_cache(&p,
          "AAPL,1000000.00,1766010800\n"
          "NVDA,1000000.01,1766010800\n", 1766100000) == 1);
    CHECK(p.price_cents[aapl] == 100000000);
    picco_stocks_snapshot(&p);
    picco_stocks_reset(&g, &p, 0);
    bad = g; bad.shares[0] = 5; bad.avg_cost_cents[0] = 0;
    CHECK(!picco_stocks_validate(&bad));
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        g.shares[i] = 1;
        g.avg_cost_cents[i] = p.price_cents[i];
    }
    g.cash_cents = 500000 -
        (int32_t)picco_stocks_holdings_cents(&g, &p);
    g.trades = -5; g.holds = 0;
    CHECK(picco_stocks_coach(&g, &p)[0]);

    /* Top 50 + sort orders (Harry 2026-12-21). */
    CHECK(PICCO_STOCK_COUNT == 50);
    CHECK(picco_stocks_index("META") >= 0);
    CHECK(picco_stocks_index("TD") >= 0);
    CHECK(picco_stocks_index("BRK.B") >= 0);
    picco_stocks_snapshot(&p);
    picco_stocks_reset(&g, &p, 0);
    uint8_t order[PICCO_STOCK_COUNT];
    bool seen_o[PICCO_STOCK_COUNT] = {0};
    picco_stocks_sort_order(order, &p, &g, PICCO_STOCKS_SORT_BIGGEST);
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        CHECK(order[i] < PICCO_STOCK_COUNT && !seen_o[order[i]]);
        seen_o[order[i]] = true;
        if (i) CHECK(picco_stocks_rank(order[i-1]) < picco_stocks_rank(order[i]));
    }
    CHECK(strcmp(picco_stocks_symbol(order[0]), "NVDA") == 0);
    /* Day change drives Gainers/Losers; unknown falls back to
     * move since game start (all zero here, so known names lead). */
    p.change_bp[picco_stocks_index("AAPL")] = 500;
    p.change_bp[picco_stocks_index("MSFT")] = -300;
    p.change_bp[picco_stocks_index("NVDA")] = 900;
    picco_stocks_sort_order(order, &p, &g, PICCO_STOCKS_SORT_GAINERS);
    CHECK(strcmp(picco_stocks_symbol(order[0]), "NVDA") == 0);
    CHECK(strcmp(picco_stocks_symbol(order[1]), "AAPL") == 0);
    picco_stocks_sort_order(order, &p, &g, PICCO_STOCKS_SORT_LOSERS);
    CHECK(strcmp(picco_stocks_symbol(order[0]), "MSFT") == 0);
    picco_stocks_sort_order(order, &p, &g, PICCO_STOCKS_SORT_PRICE);
    for (int i = 1; i < PICCO_STOCK_COUNT; i++)
        CHECK(p.price_cents[order[i-1]] >= p.price_cents[order[i]]);
    picco_stocks_sort_order(order, &p, &g, PICCO_STOCKS_SORT_AZ);
    for (int i = 1; i < PICCO_STOCK_COUNT; i++)
        CHECK(strcmp(picco_stocks_symbol(order[i-1]),
                     picco_stocks_symbol(order[i])) < 0);
    CHECK(strcmp(picco_stocks_sort_label(PICCO_STOCKS_SORT_GAINERS),
                 "Gainers") == 0);
    /* Cache line with day change; old 3-field line still works. */
    picco_stocks_snapshot(&p);
    CHECK(picco_stocks_apply_cache(&p,
        "AAPL,300.00,1766000000,2.50\n"
        "MSFT,500.00,1766000000,-1.25\n"
        "NVDA,200.00,1766000000\n", 1766100000) == 3);
    CHECK(p.change_bp[aapl] == 250);
    CHECK(p.change_bp[picco_stocks_index("MSFT")] == -125);
    CHECK(p.change_bp[picco_stocks_index("NVDA")] ==
          PICCO_STOCKS_CHANGE_UNKNOWN);
    /* Merge: partial fresh fetch never downgrades other symbols,
     * stale line never rewinds a fresher cached quote. */
    char merged[4096];
    int mn = picco_stocks_merge_cache(
        "AAPL,100.00,1766000000,1.00\nMSFT,500.00,1766000000\n"
        "NVDA,200.00,1766010000\n",
        "AAPL,110.00,1766010000,2.00\nNVDA,190.00,1766000000\n",
        merged, sizeof(merged), 1766100000);
    CHECK(mn == 3);
    CHECK(strstr(merged, "AAPL,110.00,1766010000,2.00") != NULL);
    CHECK(strstr(merged, "MSFT,500.00,1766000000") != NULL);
    CHECK(strstr(merged, "NVDA,200.00,1766010000") != NULL);
    /* v1 (8-stock) portfolio migrates: cash/shares/cost preserved. */
    picco_stocks_game_v1_t old;
    memset(&old, 0, sizeof(old));
    old.magic = PICCO_STOCKS_MAGIC; old.version = 1;
    old.cash_cents = 400000; old.trades = 3; old.holds = 1;
    old.started_epoch = 1766000000;
    old.shares[0] = 2; old.avg_cost_cents[0] = 25000;
    for (int i = 0; i < 8; i++) old.start_price_cents[i] = 10000 + i;
    picco_stocks_snapshot(&p);
    CHECK(picco_stocks_migrate_v1(&old, sizeof(old), &p, &g));
    CHECK(g.version == 2 && g.cash_cents == 400000);
    CHECK(g.shares[aapl] == 2 && g.avg_cost_cents[aapl] == 25000);
    CHECK(g.start_price_cents[aapl] == 10000);
    CHECK(picco_stocks_validate(&g));
    CHECK(!picco_stocks_migrate_v1(&old, sizeof(old) - 1, &p, &g));

    if (failures) printf("%d failures\n", failures);
    else printf("all stocks tests passed\n");
    return failures ? 1 : 0;
}
