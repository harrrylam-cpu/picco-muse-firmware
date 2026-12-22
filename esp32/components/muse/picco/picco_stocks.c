/* Stocks paper-trading game logic. See picco_stocks.h. */
#include "picco_stocks.h"

#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_attr.h"   /* EXT_RAM_BSS_ATTR: merge table in PSRAM */
#else
#define EXT_RAM_BSS_ATTR
#endif

/* Internal order: the original 8 first (v1 portfolio indices),
 * then the rest of the top 50 (largest US + Canadian names,
 * USD listings so no FX: SHOP/RY/TD/ENB/CNI/BAM/MFC are NYSE).
 * Display "Biggest" order is RANK below, not this order. */
static const char *const SYMBOLS[PICCO_STOCK_COUNT] = {
    "AAPL", "MSFT", "NVDA", "TSLA", "AMZN", "GOOGL", "SHOP", "RY",
    "META", "AVGO", "BRK.B", "JPM", "LLY", "WMT", "XOM", "V",
    "MA", "UNH", "COST", "PG", "JNJ", "HD", "ABBV", "BAC",
    "NFLX", "CRM", "ORCL", "AMD", "PEP", "KO", "CVX", "MRK",
    "WFC", "CSCO", "ACN", "MCD", "IBM", "GE", "CAT", "DIS",
    "TXN", "QCOM", "INTC", "TD", "ENB", "CNI", "BAM", "MFC",
    "PLTR", "UBER",
};
static const char *const NAMES[PICCO_STOCK_COUNT] = {
    "Apple", "Microsoft", "Nvidia", "Tesla",
    "Amazon", "Alphabet", "Shopify", "Royal Bank",
    "Meta", "Broadcom", "Berkshire", "JPMorgan",
    "Eli Lilly", "Walmart", "Exxon", "Visa",
    "Mastercard", "UnitedHealth", "Costco", "Procter",
    "J&J", "Home Depot", "AbbVie", "Bank of America",
    "Netflix", "Salesforce", "Oracle", "AMD",
    "Pepsi", "Coca-Cola", "Chevron", "Merck",
    "Wells Fargo", "Cisco", "Accenture", "McDonald's",
    "IBM", "GE Aerospace", "Caterpillar", "Disney",
    "Texas Instr", "Qualcomm", "Intel", "TD Bank",
    "Enbridge", "CN Rail", "Brookfield", "Manulife",
    "Palantir", "Uber",
};
/* Starter snapshot (Dec 2026, approximate, NOT live quotes): the
 * game is playable offline on these until a real price cache
 * lands in /sdcard/.picco_state/stocks.txt. */
static const int32_t SNAPSHOT_CENTS[PICCO_STOCK_COUNT] = {
    27450, 51230, 18640, 44280, 23810, 31560, 16890, 17240,
    66000, 35000, 50000, 30000, 80000, 10000, 12000, 34000,
    55000, 35000, 95000, 16000, 16000, 40000, 18000, 4500,
    10000, 33000, 25000, 22000, 15000, 7000, 15500, 10000,
    7500, 6000, 35000, 31000, 26000, 28000, 40000, 11500,
    19000, 17000, 3500, 8000, 5000, 10000, 6000, 3000,
    17000, 9000,
};
/* Biggest-first display order (approx market cap, Dec 2026):
 * RANK[i] = position of stock i, 0 = biggest. */
static const uint8_t RANK[PICCO_STOCK_COUNT] = {
    1, 2, 0, 7, 4, 3, 23, 36,
    5, 6, 8, 9, 10, 11, 12, 13,
    14, 15, 16, 17, 18, 19, 20, 21,
    22, 24, 25, 26, 27, 28, 29, 30,
    31, 32, 33, 34, 35, 37, 38, 39,
    40, 41, 44, 45, 46, 47, 48, 49,
    42, 43,
};

const char *picco_stocks_symbol(int i)
{
    if (i < 0 || i >= PICCO_STOCK_COUNT) i = 0;
    return SYMBOLS[i];
}

const char *picco_stocks_name(int i)
{
    if (i < 0 || i >= PICCO_STOCK_COUNT) return "";
    return NAMES[i];
}

int picco_stocks_index(const char *symbol)
{
    if (!symbol) return -1;
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        const char *a = symbol, *b = SYMBOLS[i];
        while (*a && *b) {
            char ca = *a, cb = *b;
            if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
            if (ca != cb) break;
            a++; b++;
        }
        if (*a == '\0' && *b == '\0') return i;
    }
    return -1;
}

void picco_stocks_snapshot(picco_stock_prices_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        out->price_cents[i] = SNAPSHOT_CENTS[i];
        out->change_bp[i] = PICCO_STOCKS_CHANGE_UNKNOWN;
    }
    out->source = PICCO_STOCKS_SRC_SNAPSHOT;
}

const char *picco_stocks_snapshot_date(void) { return "Dec 2026"; }

/* "274.5" / "274.505" -> cents, rounded; -1 on junk. Bounded:
 * dollars capped well below int32 overflow. */
static int32_t parse_price_cents(const char *s, const char **end)
{
    int64_t dollars = 0;
    int digits = 0;
    while (*s >= '0' && *s <= '9') {
        dollars = dollars * 10 + (*s - '0');
        if (dollars > 1000000) return -1;   /* absurd quote */
        s++;
        digits++;
    }
    if (!digits) return -1;
    int cents = 0, places = 0, round_up = 0;
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') {
            if (places < 2) cents = cents * 10 + (*s - '0');
            else if (places == 2 && *s >= '5') round_up = 1;
            places++;
            s++;
        }
        if (!places) return -1;
        while (places < 2) { cents *= 10; places++; }
    }
    if (end) *end = s;
    int64_t total = dollars * 100 + cents + round_up;
    /* Cap at what trade/validate accept ($1,000,000.00): a quote
     * a cent over used to display but every trade rejected it. */
    return total > 0 && total <= 100000000 ? (int32_t)total : -1;
}

int picco_stocks_apply_cache(picco_stock_prices_t *p, const char *text,
                             int64_t now_epoch)
{
    if (!p || !text) return 0;
    /* A Windows-written cache starts with a UTF-8 BOM; without
     * this the first symbol silently stayed on starter prices. */
    if ((unsigned char)text[0] == 0xEF &&
        (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        text += 3;
    int applied = 0;             /* unique symbols, duplicates don't inflate */
    bool seen[PICCO_STOCK_COUNT] = {0};
    int64_t epochs[PICCO_STOCK_COUNT] = {0};
    const char *line = text;
    while (*line) {
        const char *nl = strchr(line, '\n');
        size_t len = nl ? (size_t)(nl - line) : strlen(line);
        char buf[96];
        if (len > 0 && len < sizeof(buf)) {
            memcpy(buf, line, len);
            buf[len] = '\0';
            /* Trim CR / spaces at both ends. */
            char *s = buf;
            while (*s == ' ' || *s == '\t' || *s == '\r') s++;
            char *e = s + strlen(s);
            while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
                *--e = '\0';
            if (*s && *s != '#') {
                char *c1 = strchr(s, ',');
                if (c1) {
                    *c1 = '\0';
                    /* Forgive " AAPL , 300.25 , epoch " by hand. */
                    char *se = s + strlen(s);
                    while (se > s && (se[-1] == ' ' || se[-1] == '\t'))
                        *--se = '\0';
                    const char *pp = c1 + 1;
                    while (*pp == ' ' || *pp == '\t') pp++;
                    int idx = picco_stocks_index(s);
                    const char *end = NULL;
                    int32_t cents = idx >= 0
                        ? parse_price_cents(pp, &end) : -1;
                    /* Spaces between price and its comma too. */
                    while (end && (*end == ' ' || *end == '\t')) end++;
                    if (idx >= 0 && cents > 0 && end && *end == ',') {
                        int64_t epoch = 0;
                        const char *q = end + 1;
                        while (*q == ' ' || *q == '\t') q++;
                        int edigits = 0;
                        while (*q >= '0' && *q <= '9') {
                            epoch = epoch * 10 + (*q - '0');
                            if (epoch > 4102444800LL) break;  /* 2100 */
                            q++;
                            edigits++;
                        }
                        while (*q == ' ' || *q == '\t') q++;
                        /* Optional 4th field: day change percent
                         * ("2.50" / "-1.25") from GOOGLEFINANCE
                         * changepct. Junk change = unknown, the
                         * quote itself still counts. */
                        int32_t change_bp = PICCO_STOCKS_CHANGE_UNKNOWN;
                        bool tail_ok = *q == '\0';
                        if (*q == ',') {
                            const char *r = q + 1;
                            while (*r == ' ' || *r == '\t') r++;
                            bool neg = false;
                            if (*r == '-' || *r == '+') { neg = *r == '-'; r++; }
                            int64_t whole = 0; int wd = 0;
                            while (*r >= '0' && *r <= '9') {
                                whole = whole * 10 + (*r - '0');
                                if (whole > 100000) break;
                                r++; wd++;
                            }
                            int frac = 0, fd = 0, round_up = 0;
                            if (*r == '.') {
                                r++;
                                while (*r >= '0' && *r <= '9') {
                                    if (fd < 2) frac = frac * 10 + (*r - '0');
                                    else if (fd == 2 && *r >= '5') round_up = 1;
                                    fd++; r++;
                                }
                                while (fd < 2) { frac *= 10; fd++; }
                            }
                            while (*r == ' ' || *r == '\t') r++;
                            if (wd && *r == '\0' && whole <= 100000) {
                                int64_t bp = whole * 100 + frac + round_up;
                                change_bp = (int32_t)(neg ? -bp : bp);
                                tail_ok = true;
                            }
                        }
                        bool future = now_epoch >= 1700000000LL &&
                                      epoch > now_epoch + 300;
                        if (edigits && tail_ok && !future &&
                            epoch >= 1700000000LL &&
                            (!seen[idx] || epoch >= epochs[idx])) {
                            /* Newest quote wins: a stale duplicate
                             * later in the file must not rewind
                             * the price (or the freshness epoch). */
                            p->price_cents[idx] = cents;
                            p->change_bp[idx] = change_bp;
                            epochs[idx] = epoch;
                            if (!seen[idx]) { seen[idx] = true; applied++; }
                        }
                    }
                }
            }
        }
        if (!nl) break;
        line = nl + 1;
    }
    if (applied > 0) {
        p->source = PICCO_STOCKS_SRC_CACHE;
        p->applied = applied;
        /* Freshness is the STALEST applied quote, not the newest:
         * epoch=max masked symbols that had not updated in days. */
        int64_t oldest = 0;
        for (int i = 0; i < PICCO_STOCK_COUNT; i++)
            if (seen[i] && (!oldest || epochs[i] < oldest))
                oldest = epochs[i];
        p->epoch = oldest;
    }
    return applied;
}

void picco_stocks_reset(picco_stocks_game_t *g,
                        const picco_stock_prices_t *p, int64_t now_epoch)
{
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->magic = PICCO_STOCKS_MAGIC;
    g->version = 2;
    g->cash_cents = PICCO_STOCKS_STARTER_CENTS;
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        int32_t px = p ? p->price_cents[i] : SNAPSHOT_CENTS[i];
        /* A zero/absurd anchor would fail validate() on reload and
         * wipe the new game; fall back to the snapshot price. */
        g->start_price_cents[i] =
            px > 0 && px <= 100000000 ? px : SNAPSHOT_CENTS[i];
    }
    /* Only a clock validate() would accept on reload: a wild
     * future/past stamp used to make the fresh game fail
     * validation next open and wipe itself. */
    g->started_epoch = now_epoch >= 1700000000LL &&
                               now_epoch <= 4102444800LL
                           ? now_epoch : 0;
}

bool picco_stocks_validate(const picco_stocks_game_t *g)
{
    if (!g || g->magic != PICCO_STOCKS_MAGIC || g->version != 2)
        return false;
    if (g->cash_cents < 0 || g->cash_cents > 2000000000) return false;
    if (g->realized_cents < -2000000000LL || g->realized_cents > 2000000000LL)
        return false;
    if (g->trades < 0 || g->trades > 1000000000 ||
        g->holds < 0 || g->holds > 1000000000) return false;
    if (g->started_epoch != 0 &&
        (g->started_epoch < 1700000000LL ||
         g->started_epoch > 4102444800LL)) return false;
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        if (g->shares[i] < 0 || g->shares[i] > 1000000) return false;
        if (g->avg_cost_cents[i] < 0 || g->avg_cost_cents[i] > 100000000) return false;
        if (g->shares[i] == 0 && g->avg_cost_cents[i] != 0) return false;
        /* Held shares with no cost basis only come from a torn
         * blob; they would book the whole value as profit. */
        if (g->shares[i] > 0 && g->avg_cost_cents[i] == 0) return false;
        if (g->start_price_cents[i] <= 0 ||
            g->start_price_cents[i] > 100000000) return false;
    }
    return true;
}

static bool trade_args_ok(const picco_stocks_game_t *g,
                          const picco_stock_prices_t *p, int i, int qty)
{
    /* qty may reach the 1M share cap (Max sell of a full
     * position); price capped at what validate() accepts as an
     * average cost, so a moonshot quote cannot poison the blob. */
    return g && p && i >= 0 && i < PICCO_STOCK_COUNT && qty > 0 &&
           qty <= 1000000 && p->price_cents[i] > 0 &&
           p->price_cents[i] <= 100000000;
}

int picco_stocks_buy(picco_stocks_game_t *g,
                     const picco_stock_prices_t *p, int i, int qty)
{
    if (!trade_args_ok(g, p, i, qty)) return PICCO_STOCKS_BAD;
    int64_t cost = (int64_t)p->price_cents[i] * qty;
    if (cost > g->cash_cents) return PICCO_STOCKS_NO_CASH;
    if ((int64_t)g->shares[i] + qty > 1000000) return PICCO_STOCKS_BAD;
    int64_t held = g->shares[i];
    int64_t basis = held * g->avg_cost_cents[i] + cost;
    g->shares[i] += qty;
    g->avg_cost_cents[i] = (int32_t)(basis / g->shares[i]);
    g->cash_cents -= (int32_t)cost;
    if (g->trades < 1000000000) g->trades++;
    return PICCO_STOCKS_OK;
}

int picco_stocks_sell(picco_stocks_game_t *g,
                      const picco_stock_prices_t *p, int i, int qty)
{
    if (!trade_args_ok(g, p, i, qty)) return PICCO_STOCKS_BAD;
    if (qty > g->shares[i]) return PICCO_STOCKS_NO_SHARES;
    int64_t proceeds = (int64_t)p->price_cents[i] * qty;
    int64_t new_cash = (int64_t)g->cash_cents + proceeds;
    int64_t new_realized = (int64_t)g->realized_cents +
        ((int64_t)p->price_cents[i] - g->avg_cost_cents[i]) * qty;
    /* int64 math, int32 storage: a moonshot price must not wrap
     * cash/realized negative. Reject unchanged (validate() caps
     * cash at 2e9, so stay inside what a reload would accept). */
    if (new_cash > 2000000000LL || new_realized > 2000000000LL ||
        new_realized < -2000000000LL)
        return PICCO_STOCKS_BAD;
    g->realized_cents = (int32_t)new_realized;
    g->shares[i] -= qty;
    if (g->shares[i] == 0) g->avg_cost_cents[i] = 0;
    g->cash_cents = (int32_t)new_cash;
    if (g->trades < 1000000000) g->trades++;
    return PICCO_STOCKS_OK;
}

void picco_stocks_hold(picco_stocks_game_t *g)
{
    if (g && g->holds < 1000000000) g->holds++;
}

int picco_stocks_max_buy(const picco_stocks_game_t *g,
                         const picco_stock_prices_t *p, int i)
{
    if (!g || !p || i < 0 || i >= PICCO_STOCK_COUNT ||
        p->price_cents[i] <= 0 || p->price_cents[i] > 100000000 ||
        g->cash_cents <= 0 || g->shares[i] >= 1000000)
        return 0;
    /* Max must be a trade buy() will actually accept: capped by
     * cash AND the 1M-share position cap (a 1-cent stock with a
     * big cash pile used to offer billions, then reject). */
    int by_cash = g->cash_cents / p->price_cents[i];
    int headroom = 1000000 - (g->shares[i] > 0 ? g->shares[i] : 0);
    return by_cash < headroom ? by_cash : headroom;
}

int64_t picco_stocks_position_cents(const picco_stocks_game_t *g,
                                    const picco_stock_prices_t *p, int i)
{
    if (!g || !p || i < 0 || i >= PICCO_STOCK_COUNT) return 0;
    return (int64_t)g->shares[i] * p->price_cents[i];
}

int64_t picco_stocks_position_pnl_cents(const picco_stocks_game_t *g,
                                        const picco_stock_prices_t *p, int i)
{
    if (!g || !p || i < 0 || i >= PICCO_STOCK_COUNT) return 0;
    return (int64_t)g->shares[i] *
           (p->price_cents[i] - g->avg_cost_cents[i]);
}

int64_t picco_stocks_holdings_cents(const picco_stocks_game_t *g,
                                    const picco_stock_prices_t *p)
{
    int64_t total = 0;
    for (int i = 0; i < PICCO_STOCK_COUNT; i++)
        total += picco_stocks_position_cents(g, p, i);
    return total;
}

int64_t picco_stocks_total_cents(const picco_stocks_game_t *g,
                                 const picco_stock_prices_t *p)
{
    return (g ? g->cash_cents : 0) + picco_stocks_holdings_cents(g, p);
}

int64_t picco_stocks_pnl_cents(const picco_stocks_game_t *g,
                               const picco_stock_prices_t *p)
{
    return picco_stocks_total_cents(g, p) - PICCO_STOCKS_STARTER_CENTS;
}

int64_t picco_stocks_bench_cents(const picco_stocks_game_t *g,
                                 const picco_stock_prices_t *p)
{
    if (!g || !p) return PICCO_STOCKS_STARTER_CENTS;
    /* Equal-weight basket: each name gets starter/COUNT at its
     * start price; value scales by price/start, summed in ppm. */
    int64_t ppm = 0;
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        int32_t start = g->start_price_cents[i];
        if (start <= 0) start = SNAPSHOT_CENTS[i];
        if (p->price_cents[i] <= 0) continue;
        /* Cap each name at 100x: an absurd price/start pair must
         * not overflow the starter*ppm product below. */
        int64_t one = (int64_t)p->price_cents[i] * 1000000 / start;
        ppm += one > 100000000LL ? 100000000LL : one;
    }
    return (int64_t)PICCO_STOCKS_STARTER_CENTS * ppm /
           (1000000LL * PICCO_STOCK_COUNT);
}

const char *picco_stocks_coach(const picco_stocks_game_t *g,
                               const picco_stock_prices_t *p)
{
    static const char *const CALM[] = {
        "Steady. Boring is a strategy too.",
        "No FOMO on my watch. Check the basket line.",
        "Paper money, real patience practice.",
        "Hold is a button for a reason.",
    };
    if (!g || !p) return CALM[0];
    int64_t total = picco_stocks_total_cents(g, p);
    int64_t holdings = picco_stocks_holdings_cents(g, p);
    int64_t pnl = total - PICCO_STOCKS_STARTER_CENTS;
    if (holdings == 0 && g->trades == 0)
        return "Five grand, fifty stocks. Tap one and make a move.";
    if (holdings == 0)
        return "All cash. The basket is your opponent now.";
    /* One name over 60% of everything: concentration warning. */
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        if (total > 0 &&
            picco_stocks_position_cents(g, p, i) * 100 > total * 60)
            return "One stock is carrying the whole team. Risky!";
    }
    if (pnl > PICCO_STOCKS_STARTER_CENTS / 10)
        return "Up over 10 percent! Dash is impressed.";
    if (pnl < -PICCO_STOCKS_STARTER_CENTS / 10)
        return "Down over 10. Paper cuts heal. No panic taps.";
    if ((int64_t)g->cash_cents * 100 > total * 85)
        return "Mostly cash. Safe, but the basket may pass you.";
    if (total > picco_stocks_bench_cents(g, p))
        return "Beating the do-nothing basket. Keep it simple.";
    int64_t turns = (int64_t)g->trades + g->holds;
    if (turns < 0) turns = 0;   /* corrupt counters: no negative index */
    return CALM[turns % 4];
}

void picco_stocks_format_cents(int64_t cents, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    bool neg = cents < 0;
    uint64_t v = neg ? (uint64_t)(-(cents + 1)) + 1 : (uint64_t)cents;
    uint64_t dollars = v / 100;
    unsigned rem = (unsigned)(v % 100);
    /* Dollar digits with thousands commas, built right to left. */
    char digits[24];
    int n = 0, group = 0;
    if (dollars == 0) digits[n++] = '0';
    while (dollars > 0) {
        if (group == 3) { digits[n++] = ','; group = 0; }
        digits[n++] = (char)('0' + dollars % 10);
        dollars /= 10;
        group++;
    }
    size_t w = 0;
    if (neg && w + 1 < cap) out[w++] = '-';
    if (w + 1 < cap) out[w++] = '$';
    for (int i = n - 1; i >= 0 && w + 1 < cap; i--) out[w++] = digits[i];
    if (w + 3 < cap) {
        out[w++] = '.';
        out[w++] = (char)('0' + rem / 10);
        out[w++] = (char)('0' + rem % 10);
    }
    out[w] = '\0';
}

int picco_stocks_rank(int i)
{
    if (i < 0 || i >= PICCO_STOCK_COUNT) return PICCO_STOCK_COUNT;
    return RANK[i];
}

const char *picco_stocks_sort_label(int mode)
{
    static const char *const LABELS[PICCO_STOCKS_SORT_COUNT] = {
        "Biggest", "Gainers", "Losers", "Price", "A-Z",
    };
    if (mode < 0 || mode >= PICCO_STOCKS_SORT_COUNT) mode = 0;
    return LABELS[mode];
}

/* Sort key: day change when known, else move since game start. */
static int64_t sort_change_bp(const picco_stock_prices_t *p,
                              const picco_stocks_game_t *g, int i)
{
    if (p && p->change_bp[i] != PICCO_STOCKS_CHANGE_UNKNOWN)
        return p->change_bp[i];
    if (p && g && g->start_price_cents[i] > 0)
        return ((int64_t)p->price_cents[i] - g->start_price_cents[i]) *
               10000 / g->start_price_cents[i];
    return 0;
}

static bool sort_before(int a, int b, const picco_stock_prices_t *p,
                        const picco_stocks_game_t *g, int mode)
{
    int64_t ka = 0, kb = 0;
    switch (mode) {
    case PICCO_STOCKS_SORT_GAINERS:
        ka = sort_change_bp(p, g, a); kb = sort_change_bp(p, g, b);
        if (ka != kb) return ka > kb;
        break;
    case PICCO_STOCKS_SORT_LOSERS:
        ka = sort_change_bp(p, g, a); kb = sort_change_bp(p, g, b);
        if (ka != kb) return ka < kb;
        break;
    case PICCO_STOCKS_SORT_PRICE:
        ka = p ? p->price_cents[a] : 0; kb = p ? p->price_cents[b] : 0;
        if (ka != kb) return ka > kb;
        break;
    case PICCO_STOCKS_SORT_AZ: {
        int c = strcmp(SYMBOLS[a], SYMBOLS[b]);
        if (c != 0) return c < 0;
        break;
    }
    default: break;   /* Biggest: rank decides below */
    }
    return RANK[a] < RANK[b];
}

void picco_stocks_sort_order(uint8_t order[PICCO_STOCK_COUNT],
                             const picco_stock_prices_t *p,
                             const picco_stocks_game_t *g, int mode)
{
    if (!order) return;
    if (mode < 0 || mode >= PICCO_STOCKS_SORT_COUNT)
        mode = PICCO_STOCKS_SORT_BIGGEST;
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) order[i] = (uint8_t)i;
    /* Insertion sort: 50 entries, stable, no allocation. */
    for (int i = 1; i < PICCO_STOCK_COUNT; i++) {
        uint8_t v = order[i];
        int j = i - 1;
        while (j >= 0 && sort_before(v, order[j], p, g, mode)) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = v;
    }
}

int picco_stocks_merge_cache(const char *old_text,
                             const char *new_text,
                             char *out, size_t cap, int64_t now_epoch)
{
    if (!out || cap == 0) return -1;
    out[0] = '\0';
    /* Static, not stack: 50 lines is ~4 KB and the caller is the
     * apicards fetch task. Single caller, not reentrant. */
    static EXT_RAM_BSS_ATTR char lines[PICCO_STOCK_COUNT][80];
    static EXT_RAM_BSS_ATTR int64_t epochs[PICCO_STOCK_COUNT];
    static EXT_RAM_BSS_ATTR bool have[PICCO_STOCK_COUNT];
    memset(have, 0, sizeof(have));
    const char *texts[2] = { old_text, new_text };
    for (int t = 0; t < 2; t++) {
        const char *text = texts[t];
        if (!text) continue;
        if ((unsigned char)text[0] == 0xEF &&
            (unsigned char)text[1] == 0xBB &&
            (unsigned char)text[2] == 0xBF)
            text += 3;
        const char *line = text;
        while (*line) {
            const char *nl = strchr(line, '\n');
            size_t len = nl ? (size_t)(nl - line) : strlen(line);
            char buf[96];
            if (len > 0 && len < sizeof(buf)) {
                memcpy(buf, line, len);
                buf[len] = '\0';
                char *e = buf + strlen(buf);
                while (e > buf && (e[-1] == ' ' || e[-1] == '\t' ||
                                   e[-1] == '\r'))
                    *--e = '\0';
                /* Validate exactly as the reader would: apply
                 * this one line to a scratch snapshot. */
                char one[112];
                size_t bl = strlen(buf);
                if (bl + 2 < sizeof(one)) {
                    memcpy(one, buf, bl);
                    one[bl] = '\n'; one[bl + 1] = '\0';
                    picco_stock_prices_t scratch;
                    picco_stocks_snapshot(&scratch);
                    if (picco_stocks_apply_cache(&scratch, one,
                                                 now_epoch) == 1) {
                        /* Which symbol + its epoch (field 3). */
                        char sym[16];
                        const char *c1 = strchr(buf, ',');
                        size_t sl = c1 ? (size_t)(c1 - buf) : 0;
                        if (sl > 0 && sl < sizeof(sym)) {
                            memcpy(sym, buf, sl);
                            sym[sl] = '\0';
                            int idx = picco_stocks_index(sym);
                            const char *c2 = c1 ? strchr(c1 + 1, ',')
                                                : NULL;
                            int64_t epoch = 0;
                            if (c2) {
                                const char *q = c2 + 1;
                                while (*q >= '0' && *q <= '9') {
                                    epoch = epoch * 10 + (*q - '0');
                                    q++;
                                }
                            }
                            if (idx >= 0 && bl < sizeof(lines[0]) &&
                                (!have[idx] || epoch >= epochs[idx])) {
                                memcpy(lines[idx], buf, bl + 1);
                                epochs[idx] = epoch;
                                have[idx] = true;
                            }
                        }
                    }
                }
            }
            if (!nl) break;
            line = nl + 1;
        }
    }
    int count = 0;
    size_t w = 0;
    for (int i = 0; i < PICCO_STOCK_COUNT; i++) {
        if (!have[i]) continue;
        size_t ll = strlen(lines[i]);
        if (w + ll + 2 > cap) return -1;
        memcpy(out + w, lines[i], ll);
        w += ll;
        out[w++] = '\n';
        out[w] = '\0';
        count++;
    }
    return count;
}

bool picco_stocks_migrate_v1(const void *blob, size_t len,
                             const picco_stock_prices_t *p,
                             picco_stocks_game_t *out)
{
    if (!blob || !out || len != sizeof(picco_stocks_game_v1_t))
        return false;
    picco_stocks_game_v1_t old;
    memcpy(&old, blob, sizeof(old));
    if (old.magic != PICCO_STOCKS_MAGIC || old.version != 1)
        return false;
    picco_stocks_reset(out, p, old.started_epoch);
    out->cash_cents = old.cash_cents;
    out->realized_cents = old.realized_cents;
    out->trades = old.trades;
    out->holds = old.holds;
    out->started_epoch = old.started_epoch;
    for (int i = 0; i < 8; i++) {
        out->shares[i] = old.shares[i];
        out->avg_cost_cents[i] = old.avg_cost_cents[i];
        out->start_price_cents[i] = old.start_price_cents[i];
    }
    return picco_stocks_validate(out);
}
