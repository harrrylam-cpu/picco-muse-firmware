/*
 * BOOX Picco — Stocks, a paper-trading game with dash as coach
 * (Harry: "Imagine you had a stock buy sell button based on real
 * life pricing / Lets make it a game tho / Read real stocks /
 * Buy sell hold starter cash", starter 5000).
 *
 * Paper only: $5,000 of pretend cash, Buy / Sell / Hold taps, no
 * brokerage, no real money, ever. Pure game logic only: no drawing,
 * no timers, no NVS, no network — the hub page in picco_ui.cpp owns
 * those, so this module host-tests as-is (tests/test_picco_stocks.c).
 *
 * Prices, honestly: there is no verified keyless stock-quote source
 * in 2026 (Stooq's CSV now needs a captcha-issued key, Yahoo's
 * endpoint is unofficial), so the game ships with a clearly
 * labelled starter snapshot and plays fully offline. Real prices
 * arrive through a cache file the hub reads on entry (and when it
 * changes): /sdcard/.picco_state/stocks.txt, one line per symbol,
 * "SYMBOL,price,epoch" (price in dollars, epoch = quote time).
 * A future Apps Script / keyed fetcher fills that file; until then
 * nothing here pretends to be live. All money is integer cents.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { PICCO_STOCK_COUNT = 50 };  /* Harry: top 50, 2026-12-21 */
enum { PICCO_STOCKS_STARTER_CENTS = 500000 };   /* Harry's $5,000 */

/* Where the shown prices came from. */
enum {
    PICCO_STOCKS_SRC_SNAPSHOT = 0,  /* built-in starter snapshot */
    PICCO_STOCKS_SRC_CACHE = 1,     /* stocks.txt cache file */
};

/* picco_stocks_buy/sell results. */
enum {
    PICCO_STOCKS_OK = 0,
    PICCO_STOCKS_NO_CASH = 1,    /* not enough pretend cash */
    PICCO_STOCKS_NO_SHARES = 2,  /* selling more than held */
    PICCO_STOCKS_BAD = 3,        /* bad index / qty / price */
};

enum { PICCO_STOCKS_CHANGE_UNKNOWN = -2147483647 - 1 };
typedef struct {
    int32_t price_cents[PICCO_STOCK_COUNT];
    int32_t change_bp[PICCO_STOCK_COUNT]; /* day change, bp; UNKNOWN */
    int64_t epoch;      /* stalest applied quote epoch (0 = snapshot) */
    int source;         /* PICCO_STOCKS_SRC_* */
    int applied;        /* unique symbols from cache (0 = snapshot) */
} picco_stock_prices_t;

/* Persisted as one NVS blob by the hub; magic + version + the
 * validate() range checks keep a torn/foreign blob from becoming
 * a portfolio. start_price is the price set when the game began,
 * for the buy-and-hold basket benchmark. */
typedef struct {
    uint32_t magic;                          /* PICCO_STOCKS_MAGIC */
    uint32_t version;                        /* 2 (v1 = 8 stocks) */
    int32_t cash_cents;
    int32_t shares[PICCO_STOCK_COUNT];
    int32_t avg_cost_cents[PICCO_STOCK_COUNT];
    int32_t start_price_cents[PICCO_STOCK_COUNT];
    int32_t realized_cents;                  /* locked-in sell P&L */
    int32_t trades;                          /* buys + sells */
    int32_t holds;
    int64_t started_epoch;                   /* 0 = clock unset */
} picco_stocks_game_t;

enum { PICCO_STOCKS_MAGIC = 0x53544B31 };    /* "STK1" */

/* The v1 (8-stock) persisted blob, for migration only. The first
 * 8 watchlist entries keep their v1 order forever so shares map
 * 1:1; "Biggest" display order is a rank table, not list order. */
typedef struct {
    uint32_t magic;
    uint32_t version;                        /* 1 */
    int32_t cash_cents;
    int32_t shares[8];
    int32_t avg_cost_cents[8];
    int32_t start_price_cents[8];
    int32_t realized_cents;
    int32_t trades;
    int32_t holds;
    int64_t started_epoch;
} picco_stocks_game_v1_t;

/* Sort orders (Harry: tap-cycled chip, persisted by the hub). */
enum {
    PICCO_STOCKS_SORT_BIGGEST = 0,
    PICCO_STOCKS_SORT_GAINERS = 1,   /* day % desc */
    PICCO_STOCKS_SORT_LOSERS = 2,    /* day % asc */
    PICCO_STOCKS_SORT_PRICE = 3,     /* price high to low */
    PICCO_STOCKS_SORT_AZ = 4,
    PICCO_STOCKS_SORT_COUNT = 5,
};

/* The watchlist (USD listings; SHOP/RY are the NYSE lines so the
 * game needs no FX). Out-of-range clamps to 0 / empty. */
const char *picco_stocks_symbol(int i);      /* "AAPL" */
const char *picco_stocks_name(int i);        /* "Apple" */
int picco_stocks_index(const char *symbol);  /* -1 unknown */
int picco_stocks_rank(int i);   /* 0 = biggest; out-of-range = last */
const char *picco_stocks_sort_label(int mode);
/* Fill order[] with a permutation of 0..COUNT-1 for mode.
 * Gainers/Losers use day change; unknown day change falls back
 * to move since game start (g may be NULL: then 0). Ties keep
 * Biggest rank. Pure. */
void picco_stocks_sort_order(uint8_t order[PICCO_STOCK_COUNT],
                             const picco_stock_prices_t *p,
                             const picco_stocks_game_t *g, int mode);
/* Merge a fresh (possibly partial) quote fetch over the cached
 * text: per symbol the newest epoch wins, symbols missing from
 * the fetch keep their cached line — a partial reply can never
 * downgrade the cache to starter prices. Output lines in
 * watchlist order. Returns symbol count, -1 if out too small. */
int picco_stocks_merge_cache(const char *old_text,
                             const char *new_text,
                             char *out, size_t cap, int64_t now_epoch);
/* Migrate a v1 blob to v2 in *out (new names anchor at current
 * prices). False on wrong size/magic/version/ranges. Pure. */
bool picco_stocks_migrate_v1(const void *blob, size_t len,
                             const picco_stock_prices_t *p,
                             picco_stocks_game_t *out);

/* Starter snapshot prices + their label date ("Dec 2026"). */
void picco_stocks_snapshot(picco_stock_prices_t *out);
const char *picco_stocks_snapshot_date(void);

/* Apply cache text ("SYMBOL,price,epoch[,changepct]" lines, '#' comments and
 * blank lines skipped, unknown symbols ignored, absurd prices
 * rejected) over the snapshot in *p. Spaces around fields and a
 * lowercase symbol are forgiven (a hand-edited cache file).
 * Returns unique symbols applied (duplicate lines: the newest
 * quote wins, counted once — a stale duplicate appended later
 * must not overwrite a fresh price); when >0 the source becomes
 * CACHE and epoch is the stalest applied quote, so a fresh symbol
 * cannot mask a stale one. Quotes dated after now_epoch + 300 s
 * are rejected when now_epoch is a sane clock (>= 2023-11); pass
 * 0 when the clock is unset. Pure. */
int picco_stocks_apply_cache(picco_stock_prices_t *p, const char *text,
                             int64_t now_epoch);

/* Fresh game: $5,000 cash, nothing held, benchmark anchored at
 * the given prices. */
void picco_stocks_reset(picco_stocks_game_t *g,
                        const picco_stock_prices_t *p, int64_t now_epoch);

/* A loaded blob is sane enough to play (magic, version, ranges). */
bool picco_stocks_validate(const picco_stocks_game_t *g);

/* Trade qty shares of stock i at the shown price. Average cost is
 * share-weighted; selling locks in realized P&L against it and a
 * flat position forgets its average. Rejections change nothing. */
int picco_stocks_buy(picco_stocks_game_t *g,
                     const picco_stock_prices_t *p, int i, int qty);
int picco_stocks_sell(picco_stocks_game_t *g,
                      const picco_stock_prices_t *p, int i, int qty);
void picco_stocks_hold(picco_stocks_game_t *g);   /* a decision too */

int picco_stocks_max_buy(const picco_stocks_game_t *g,
                         const picco_stock_prices_t *p, int i);

/* Values in cents. Total = cash + holdings; P&L is vs the $5,000
 * starter. Benchmark = $5,000 split evenly across the watchlist at
 * game-start prices, held (the "do nothing" opponent). */
int64_t picco_stocks_holdings_cents(const picco_stocks_game_t *g,
                                    const picco_stock_prices_t *p);
int64_t picco_stocks_total_cents(const picco_stocks_game_t *g,
                                 const picco_stock_prices_t *p);
int64_t picco_stocks_pnl_cents(const picco_stocks_game_t *g,
                               const picco_stock_prices_t *p);
int64_t picco_stocks_bench_cents(const picco_stocks_game_t *g,
                                 const picco_stock_prices_t *p);
int64_t picco_stocks_position_cents(const picco_stocks_game_t *g,
                                    const picco_stock_prices_t *p, int i);
int64_t picco_stocks_position_pnl_cents(const picco_stocks_game_t *g,
                                        const picco_stock_prices_t *p,
                                        int i);

/* Dash the coach: one short quip for the current portfolio shape
 * (all cash, big win/loss, one-stock concentration, ...). */
const char *picco_stocks_coach(const picco_stocks_game_t *g,
                               const picco_stock_prices_t *p);

/* "$1,234.56" / "-$12.30" / "$0.05". Truncates safely. */
void picco_stocks_format_cents(int64_t cents, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
