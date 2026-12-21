/* Dash Estates — generic property-trading board, pure logic.
 *
 * Harry's property board pick, Vancouver-flavoured generic names
 * (no Monopoly IP). You vs 3 AI dash around a 36-space loop.
 *
 * Documented simplifications (also on the in-game RULES card):
 *  - 36 spaces, 3 stations, 1 utility; start $1500, GO pays $200.
 *  - Declining a buy starts an auction among all solvent players
 *    (decliner may bid too, as in the classic game).
 *  - BUILD adds one house/hotel to the lowest-built space of a
 *    complete unmortgaged set you own (even-building kept).
 *  - Mortgage pays half price; unmortgage costs 110% of that.
 *    No houses may stand anywhere in the group to mortgage.
 *  - Debt auto-liquidates: houses sell back at half, then
 *    properties mortgage, then bankruptcy hands everything left
 *    to the creditor (or back to the bank).
 *  - Free Rest pays nothing. Jail: pay $50, use a card, or roll
 *    doubles within 3 turns (then pay and move). Three doubles
 *    in a row goes to jail. No trading between players.
 *  - Game ends at last solvent player, or at the turn limit
 *    (40/80 player-turns, or endless) by net worth.
 */
#ifndef PICCO_ESTATES_H
#define PICCO_ESTATES_H

#include <stdint.h>
#include <string.h>
#include <stdio.h>

#define PICCO_EST_SPACES 36
#define PICCO_EST_CARDS 12
#define PICCO_EST_JAIL_POS 9
#define PICCO_EST_START_CASH 1500
#define PICCO_EST_SAVE_LEN 420

enum {
    PICCO_EST_OK = 0,
    PICCO_EST_ERR_PHASE = -1,
    PICCO_EST_ERR_CASH = -2,
    PICCO_EST_ERR_OWNER = -3,
    PICCO_EST_ERR_OVER = -4
};

enum {
    PICCO_EST_GO = 0, PICCO_EST_STREET, PICCO_EST_FUND, PICCO_EST_TAX,
    PICCO_EST_STATION, PICCO_EST_LUCK, PICCO_EST_JAIL, PICCO_EST_UTIL,
    PICCO_EST_REST, PICCO_EST_GOTOJAIL
};

enum {
    PICCO_EST_PH_ROLL = 0, PICCO_EST_PH_BUY, PICCO_EST_PH_AUCTION,
    PICCO_EST_PH_END, PICCO_EST_PH_OVER
};

enum {
    PICCO_EST_CARD_MONEY = 0,   /* bank pays amount (neg = you pay) */
    PICCO_EST_CARD_MOVE_TO,     /* advance to target, GO pays */
    PICCO_EST_CARD_BACK,        /* move back amount spaces */
    PICCO_EST_CARD_JAIL,
    PICCO_EST_CARD_GETOUT,
    PICCO_EST_CARD_REPAIRS,     /* amount/house, amount*4/hotel */
    PICCO_EST_CARD_COLLECT_EACH,
    PICCO_EST_CARD_PAY_EACH
};

typedef struct {
    const char *name;
    const char *abbr;
    int kind;
    int group;      /* street colour group 0..7, else -1 */
    int price;
    int rent0;
} picco_est_space_t;

typedef struct {
    const char *text;
    int type;
    int amount;
    int target;
} picco_est_card_t;

typedef struct {
    int cash;
    int pos;
    int jailed;
    int jail_turns;
    int bankrupt;
    int gojail;
} picco_est_player_t;

typedef struct {
    uint32_t rng;
    picco_est_player_t pl[4];
    int8_t owner[PICCO_EST_SPACES];
    uint8_t houses[PICCO_EST_SPACES];   /* 0..4 houses, 5 hotel */
    uint8_t mort[PICCO_EST_SPACES];
    int turn;
    int phase;
    int dice[2];
    int doubles;          /* consecutive doubles this turn */
    int extra_roll;       /* doubles: roll again after resolving */
    int auc_prop;
    int auc_bid;
    int auc_high;         /* high bidder or -1 */
    int auc_turn;
    uint8_t auc_active[4];
    uint8_t luck[PICCO_EST_CARDS];
    uint8_t fund[PICCO_EST_CARDS];
    int luck_ptr, fund_ptr;
    int turn_count;
    int limit;            /* player-turns, 0 = endless */
    int winner;
    char event[72];
} picco_est_t;

static const picco_est_space_t PICCO_EST_BOARD[PICCO_EST_SPACES] = {
    {"GO", "GO", PICCO_EST_GO, -1, 0, 0},
    {"Alder Lane", "ALDR", PICCO_EST_STREET, 0, 60, 4},
    {"Community Fund", "FUND", PICCO_EST_FUND, -1, 0, 0},
    {"Birch Lane", "BRCH", PICCO_EST_STREET, 0, 60, 4},
    {"City Tax", "TAX", PICCO_EST_TAX, -1, 0, 100},
    {"Granville Station", "GRAN", PICCO_EST_STATION, -1, 200, 25},
    {"Cedar Ave", "CEDR", PICCO_EST_STREET, 1, 100, 8},
    {"Lucky Draw", "LUCK", PICCO_EST_LUCK, -1, 0, 0},
    {"Fir Ave", "FIR", PICCO_EST_STREET, 1, 100, 8},
    {"Jail", "JAIL", PICCO_EST_JAIL, -1, 0, 0},
    {"Pine Ave", "PINE", PICCO_EST_STREET, 1, 120, 10},
    {"Hydro Works", "HYDR", PICCO_EST_UTIL, -1, 150, 0},
    {"Oak Street", "OAK", PICCO_EST_STREET, 2, 140, 12},
    {"Elm Street", "ELM", PICCO_EST_STREET, 2, 140, 12},
    {"Waterfront Station", "WTRF", PICCO_EST_STATION, -1, 200, 25},
    {"Willow Road", "WILW", PICCO_EST_STREET, 3, 180, 16},
    {"Community Fund", "FUND", PICCO_EST_FUND, -1, 0, 0},
    {"Aspen Road", "ASPN", PICCO_EST_STREET, 3, 180, 16},
    {"Free Rest", "REST", PICCO_EST_REST, -1, 0, 0},
    {"Juniper Road", "JUNP", PICCO_EST_STREET, 3, 200, 18},
    {"Spruce Blvd", "SPRC", PICCO_EST_STREET, 4, 220, 20},
    {"Lucky Draw", "LUCK", PICCO_EST_LUCK, -1, 0, 0},
    {"Hemlock Blvd", "HMLK", PICCO_EST_STREET, 4, 220, 20},
    {"Sequoia Blvd", "SEQU", PICCO_EST_STREET, 4, 240, 22},
    {"Commercial Station", "COMM", PICCO_EST_STATION, -1, 200, 25},
    {"Magnolia Cres", "MAGN", PICCO_EST_STREET, 5, 260, 24},
    {"Chestnut Cres", "CHST", PICCO_EST_STREET, 5, 260, 24},
    {"Go To Jail", "GOTO", PICCO_EST_GOTOJAIL, -1, 0, 0},
    {"Walnut Cres", "WLNT", PICCO_EST_STREET, 5, 280, 26},
    {"Dogwood Place", "DOGW", PICCO_EST_STREET, 6, 300, 28},
    {"Community Fund", "FUND", PICCO_EST_FUND, -1, 0, 0},
    {"Arbutus Place", "ARBT", PICCO_EST_STREET, 6, 320, 30},
    {"King Ed Station", "KING", PICCO_EST_STATION, -1, 200, 25},
    {"Lucky Draw", "LUCK", PICCO_EST_LUCK, -1, 0, 0},
    {"Point Grey", "PTGR", PICCO_EST_STREET, 7, 350, 35},
    {"Shaughnessy", "SHGH", PICCO_EST_STREET, 7, 400, 50},
};

static const int PICCO_EST_HOUSE_COST[8] =
    {50, 50, 100, 100, 150, 150, 200, 200};
static const int PICCO_EST_RENT_MULT[6] = {1, 5, 15, 40, 60, 75};

static const picco_est_card_t PICCO_EST_LUCK_CARDS[PICCO_EST_CARDS] = {
    {"Bank pays you $150", PICCO_EST_CARD_MONEY, 150, 0},
    {"Speeding fine $50", PICCO_EST_CARD_MONEY, -50, 0},
    {"Advance to GO", PICCO_EST_CARD_MOVE_TO, 0, 0},
    {"Advance to Shaughnessy", PICCO_EST_CARD_MOVE_TO, 0, 35},
    {"Advance to Granville Stn", PICCO_EST_CARD_MOVE_TO, 0, 5},
    {"Go back 3 spaces", PICCO_EST_CARD_BACK, 3, 0},
    {"Go to jail", PICCO_EST_CARD_JAIL, 0, 0},
    {"Get out of jail card", PICCO_EST_CARD_GETOUT, 0, 0},
    {"Repairs $25/house", PICCO_EST_CARD_REPAIRS, 25, 0},
    {"Collect $50 from each", PICCO_EST_CARD_COLLECT_EACH, 50, 0},
    {"Advance to Commercial Stn", PICCO_EST_CARD_MOVE_TO, 0, 24},
    {"Dividend $100", PICCO_EST_CARD_MONEY, 100, 0},
};
static const picco_est_card_t PICCO_EST_FUND_CARDS[PICCO_EST_CARDS] = {
    {"Fund pays you $100", PICCO_EST_CARD_MONEY, 100, 0},
    {"Tax refund $50", PICCO_EST_CARD_MONEY, 50, 0},
    {"School fees $50", PICCO_EST_CARD_MONEY, -50, 0},
    {"Doctor bill $50", PICCO_EST_CARD_MONEY, -50, 0},
    {"Inheritance $100", PICCO_EST_CARD_MONEY, 100, 0},
    {"Go to jail", PICCO_EST_CARD_JAIL, 0, 0},
    {"Get out of jail card", PICCO_EST_CARD_GETOUT, 0, 0},
    {"Advance to GO", PICCO_EST_CARD_MOVE_TO, 0, 0},
    {"Collect $10 from each", PICCO_EST_CARD_COLLECT_EACH, 10, 0},
    {"Repairs $15/house", PICCO_EST_CARD_REPAIRS, 15, 0},
    {"Art prize $50", PICCO_EST_CARD_MONEY, 50, 0},
    {"Pay $10 to each", PICCO_EST_CARD_PAY_EACH, 10, 0},
};

static const picco_est_space_t *picco_est_space(int i)
{
    if (i < 0 || i >= PICCO_EST_SPACES) return &PICCO_EST_BOARD[0];
    return &PICCO_EST_BOARD[i];
}
static const picco_est_card_t *picco_est_card(int fund, int i)
{
    i %= PICCO_EST_CARDS; if (i < 0) i += PICCO_EST_CARDS;
    return fund ? &PICCO_EST_FUND_CARDS[i] : &PICCO_EST_LUCK_CARDS[i];
}
static int picco_est_buyable(int i)
{
    int k = picco_est_space(i)->kind;
    return k == PICCO_EST_STREET || k == PICCO_EST_STATION ||
           k == PICCO_EST_UTIL;
}
static uint32_t picco_est_rand(picco_est_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}
static void picco_est_event(picco_est_t *g, const char *s)
{
    size_t n = strlen(s);
    if (n >= sizeof(g->event)) n = sizeof(g->event) - 1;
    memcpy(g->event, s, n); g->event[n] = '\0';
}
static const char *picco_est_pname(int p)
{
    static const char *N[4] = {"YOU", "DASH-1", "DASH-2", "DASH-3"};
    return N[p & 3];
}

static int picco_est_group_size(int grp)
{
    int n = 0;
    for (int i = 0; i < PICCO_EST_SPACES; i++)
        if (picco_est_space(i)->kind == PICCO_EST_STREET &&
            picco_est_space(i)->group == grp) n++;
    return n;
}
static int picco_est_group_owned(const picco_est_t *g, int p, int grp)
{
    int n = 0;
    for (int i = 0; i < PICCO_EST_SPACES; i++)
        if (picco_est_space(i)->kind == PICCO_EST_STREET &&
            picco_est_space(i)->group == grp && g->owner[i] == p) n++;
    return n;
}
static int picco_est_owns_set(const picco_est_t *g, int p, int grp)
{
    return grp >= 0 &&
           picco_est_group_owned(g, p, grp) == picco_est_group_size(grp);
}
static int picco_est_rent(const picco_est_t *g, int i, int dice_total)
{
    const picco_est_space_t *s = picco_est_space(i);
    int o = g->owner[i];
    if (o < 0 || g->mort[i] || g->pl[o].bankrupt) return 0;
    if (s->kind == PICCO_EST_STATION) {
        int n = 0;
        for (int k = 0; k < PICCO_EST_SPACES; k++)
            if (picco_est_space(k)->kind == PICCO_EST_STATION &&
                g->owner[k] == o) n++;
        return 25 << (n > 0 ? n - 1 : 0);   /* 25/50/100/200 */
    }
    if (s->kind == PICCO_EST_UTIL) return dice_total * 4;
    if (s->kind != PICCO_EST_STREET) return 0;
    if (g->houses[i] > 0)
        return s->rent0 * PICCO_EST_RENT_MULT[g->houses[i]];
    if (picco_est_owns_set(g, o, s->group)) return s->rent0 * 2;
    return s->rent0;
}
static int picco_est_net_worth(const picco_est_t *g, int p)
{
    int w = g->pl[p].cash;
    for (int i = 0; i < PICCO_EST_SPACES; i++) {
        if (g->owner[i] != p) continue;
        const picco_est_space_t *s = picco_est_space(i);
        w += g->mort[i] ? s->price / 2 : s->price;
        if (s->kind == PICCO_EST_STREET)
            w += g->houses[i] * PICCO_EST_HOUSE_COST[s->group];
    }
    return w;
}

static void picco_est_check_over(picco_est_t *g)
{
    if (g->phase == PICCO_EST_PH_OVER) return;
    int alive = 0, last = -1;
    for (int p = 0; p < 4; p++)
        if (!g->pl[p].bankrupt) { alive++; last = p; }
    if (alive <= 1) {
        g->winner = last;
        g->phase = PICCO_EST_PH_OVER;
        char m[72];
        snprintf(m, sizeof(m), "%s WINS THE CITY!",
                 last >= 0 ? picco_est_pname(last) : "NOBODY");
        picco_est_event(g, m);
        return;
    }
    if (g->limit > 0 && g->turn_count >= g->limit) {
        int best = -1, bw = -1;
        for (int p = 0; p < 4; p++) {
            if (g->pl[p].bankrupt) continue;
            int w = picco_est_net_worth(g, p);
            if (w > bw) { bw = w; best = p; }
        }
        g->winner = best;
        g->phase = PICCO_EST_PH_OVER;
        char m[72];
        snprintf(m, sizeof(m), "TIME! %s WINS ON NET WORTH $%d",
                 picco_est_pname(best), bw);
        picco_est_event(g, m);
    }
}

/* Pay amount from payer to creditor (-1 bank). Auto-liquidates,
 * then bankruptcy. Returns amount actually paid. */
static int picco_est_pay(picco_est_t *g, int payer, int creditor,
                         int amount)
{
    if (amount <= 0 || g->pl[payer].bankrupt) return 0;
    /* Sell houses back at half, most-built first. */
    while (g->pl[payer].cash < amount) {
        int best = -1;
        for (int i = 0; i < PICCO_EST_SPACES; i++)
            if (g->owner[i] == payer && g->houses[i] > 0 &&
                (best < 0 || g->houses[i] > g->houses[best])) best = i;
        if (best < 0) break;
        g->houses[best]--;
        g->pl[payer].cash +=
            PICCO_EST_HOUSE_COST[picco_est_space(best)->group] / 2;
    }
    /* Mortgage cheapest first. */
    while (g->pl[payer].cash < amount) {
        int best = -1;
        for (int i = 0; i < PICCO_EST_SPACES; i++)
            if (g->owner[i] == payer && !g->mort[i] && picco_est_buyable(i) &&
                (best < 0 || picco_est_space(i)->price <
                             picco_est_space(best)->price)) best = i;
        if (best < 0) break;
        g->mort[best] = 1;
        g->pl[payer].cash += picco_est_space(best)->price / 2;
    }
    if (g->pl[payer].cash >= amount) {
        g->pl[payer].cash -= amount;
        if (creditor >= 0) g->pl[creditor].cash += amount;
        return amount;
    }
    /* Bankrupt: everything left to the creditor / bank. */
    int paid = g->pl[payer].cash;
    if (creditor >= 0) g->pl[creditor].cash += paid;
    g->pl[payer].cash = 0;
    g->pl[payer].bankrupt = 1;
    g->pl[payer].jailed = 0;
    for (int i = 0; i < PICCO_EST_SPACES; i++) {
        if (g->owner[i] != payer) continue;
        if (creditor >= 0) {
            g->owner[i] = (int8_t)creditor;
        } else {
            g->owner[i] = -1; g->houses[i] = 0; g->mort[i] = 0;
        }
    }
    char m[72];
    snprintf(m, sizeof(m), "%s IS BANKRUPT!", picco_est_pname(payer));
    picco_est_event(g, m);
    picco_est_check_over(g);
    return paid;
}

static void picco_est_to_jail(picco_est_t *g, int p)
{
    g->pl[p].pos = PICCO_EST_JAIL_POS;
    g->pl[p].jailed = 1;
    g->pl[p].jail_turns = 0;
    g->extra_roll = 0;
    char m[72];
    snprintf(m, sizeof(m), "%s GOES TO JAIL", picco_est_pname(p));
    picco_est_event(g, m);
}

static void picco_est_resolve(picco_est_t *g, int depth);

static void picco_est_draw_card(picco_est_t *g, int fund, int depth)
{
    int p = g->turn;
    int id = fund ? g->fund[g->fund_ptr] : g->luck[g->luck_ptr];
    if (fund) g->fund_ptr = (g->fund_ptr + 1) % PICCO_EST_CARDS;
    else g->luck_ptr = (g->luck_ptr + 1) % PICCO_EST_CARDS;
    const picco_est_card_t *c = picco_est_card(fund, id);
    char m[72];
    snprintf(m, sizeof(m), "%s: %s", picco_est_pname(p), c->text);
    picco_est_event(g, m);
    switch (c->type) {
    case PICCO_EST_CARD_MONEY:
        if (c->amount >= 0) g->pl[p].cash += c->amount;
        else picco_est_pay(g, p, -1, -c->amount);
        break;
    case PICCO_EST_CARD_MOVE_TO: {
        int from = g->pl[p].pos;
        g->pl[p].pos = c->target;
        if (c->target <= from) g->pl[p].cash += 200;  /* passed GO */
        if (depth < 3) picco_est_resolve(g, depth + 1);
        return;
    }
    case PICCO_EST_CARD_BACK:
        g->pl[p].pos = (g->pl[p].pos - c->amount + PICCO_EST_SPACES) %
                       PICCO_EST_SPACES;
        if (depth < 3) picco_est_resolve(g, depth + 1);
        return;
    case PICCO_EST_CARD_JAIL:
        picco_est_to_jail(g, p);
        break;
    case PICCO_EST_CARD_GETOUT:
        g->pl[p].gojail++;
        break;
    case PICCO_EST_CARD_REPAIRS: {
        int due = 0;
        for (int i = 0; i < PICCO_EST_SPACES; i++)
            if (g->owner[i] == p)
                due += g->houses[i] >= 5 ? c->amount * 4
                                         : g->houses[i] * c->amount;
        picco_est_pay(g, p, -1, due);
        break;
    }
    case PICCO_EST_CARD_COLLECT_EACH:
        for (int q = 0; q < 4; q++)
            if (q != p && !g->pl[q].bankrupt)
                picco_est_pay(g, q, p, c->amount);
        break;
    case PICCO_EST_CARD_PAY_EACH:
        for (int q = 0; q < 4; q++)
            if (q != p && !g->pl[q].bankrupt)
                picco_est_pay(g, p, q, c->amount);
        break;
    }
    if (g->phase != PICCO_EST_PH_OVER && !g->pl[p].bankrupt)
        g->phase = g->extra_roll ? PICCO_EST_PH_ROLL : PICCO_EST_PH_END;
    else if (g->phase != PICCO_EST_PH_OVER)
        g->phase = PICCO_EST_PH_END;
}

/* Resolve landing on pl[turn].pos. Sets phase BUY/ROLL/END/OVER. */
static void picco_est_resolve(picco_est_t *g, int depth)
{
    int p = g->turn;
    int i = g->pl[p].pos;
    const picco_est_space_t *s = picco_est_space(i);
    char m[72];
    if (g->pl[p].bankrupt) { g->phase = PICCO_EST_PH_END; return; }
    switch (s->kind) {
    case PICCO_EST_GOTOJAIL:
        picco_est_to_jail(g, p);
        g->phase = PICCO_EST_PH_END;
        return;
    case PICCO_EST_TAX:
        snprintf(m, sizeof(m), "%s PAYS $%d TAX", picco_est_pname(p),
                 s->rent0);
        picco_est_event(g, m);
        picco_est_pay(g, p, -1, s->rent0);
        break;
    case PICCO_EST_LUCK:
        picco_est_draw_card(g, 0, depth);
        return;
    case PICCO_EST_FUND:
        picco_est_draw_card(g, 1, depth);
        return;
    case PICCO_EST_STREET:
    case PICCO_EST_STATION:
    case PICCO_EST_UTIL:
        if (g->owner[i] < 0) {
            snprintf(m, sizeof(m), "%s FOR SALE $%d", s->name, s->price);
            picco_est_event(g, m);
            g->phase = PICCO_EST_PH_BUY;
            return;
        }
        if (g->owner[i] != p && !g->mort[i]) {
            int rent = picco_est_rent(g, i, g->dice[0] + g->dice[1]);
            snprintf(m, sizeof(m), "%s PAYS $%d RENT TO %s",
                     picco_est_pname(p), rent,
                     picco_est_pname(g->owner[i]));
            picco_est_event(g, m);
            picco_est_pay(g, p, g->owner[i], rent);
        } else {
            snprintf(m, sizeof(m), "%s AT %s%s", picco_est_pname(p),
                     s->name, g->mort[i] ? " (MORTGAGED)" : "");
            picco_est_event(g, m);
        }
        break;
    default:
        snprintf(m, sizeof(m), "%s AT %s", picco_est_pname(p), s->name);
        picco_est_event(g, m);
        break;
    }
    if (g->phase == PICCO_EST_PH_OVER) return;
    g->phase = (g->extra_roll && !g->pl[p].bankrupt && !g->pl[p].jailed)
                   ? PICCO_EST_PH_ROLL : PICCO_EST_PH_END;
}

static void picco_est_shuffle(uint8_t *deck, picco_est_t *g)
{
    for (int i = 0; i < PICCO_EST_CARDS; i++) deck[i] = (uint8_t)i;
    for (int i = PICCO_EST_CARDS - 1; i > 0; i--) {
        int j = (int)(picco_est_rand(g) % (uint32_t)(i + 1));
        uint8_t t = deck[i]; deck[i] = deck[j]; deck[j] = t;
    }
}
static void picco_est_new_game(picco_est_t *g, uint32_t seed, int limit)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x1234567u;
    for (int p = 0; p < 4; p++) g->pl[p].cash = PICCO_EST_START_CASH;
    for (int i = 0; i < PICCO_EST_SPACES; i++) g->owner[i] = -1;
    g->turn = 0;
    g->phase = PICCO_EST_PH_ROLL;
    g->limit = limit;
    g->winner = -1;
    g->auc_high = -1;
    picco_est_shuffle(g->luck, g);
    picco_est_shuffle(g->fund, g);
    picco_est_event(g, "NEW GAME - YOU ROLL FIRST");
}

static int picco_est_roll_dice(picco_est_t *g, int d1, int d2)
{
    if (g->phase == PICCO_EST_PH_OVER) return PICCO_EST_ERR_OVER;
    if (g->phase != PICCO_EST_PH_ROLL) return PICCO_EST_ERR_PHASE;
    int p = g->turn;
    if (g->pl[p].bankrupt) return PICCO_EST_ERR_PHASE;
    g->dice[0] = d1; g->dice[1] = d2;
    int total = d1 + d2;
    int doubles = d1 == d2;
    if (g->pl[p].jailed) {
        if (doubles) {
            g->pl[p].jailed = 0;
            g->pl[p].jail_turns = 0;
            g->extra_roll = 0;
            char m[72];
            snprintf(m, sizeof(m), "%s ROLLS DOUBLES - OUT OF JAIL",
                     picco_est_pname(p));
            picco_est_event(g, m);
        } else {
            g->pl[p].jail_turns++;
            if (g->pl[p].jail_turns < 3) {
                char m[72];
                snprintf(m, sizeof(m), "%s STAYS IN JAIL (%d/3)",
                         picco_est_pname(p), g->pl[p].jail_turns);
                picco_est_event(g, m);
                g->phase = PICCO_EST_PH_END;
                return PICCO_EST_OK;
            }
            picco_est_pay(g, p, -1, 50);
            g->pl[p].jailed = 0;
            g->pl[p].jail_turns = 0;
            g->extra_roll = 0;
            if (g->pl[p].bankrupt) {
                g->phase = g->phase == PICCO_EST_PH_OVER
                               ? PICCO_EST_PH_OVER : PICCO_EST_PH_END;
                return PICCO_EST_OK;
            }
        }
    } else if (doubles) {
        g->doubles++;
        if (g->doubles >= 3) {
            picco_est_to_jail(g, p);
            g->phase = PICCO_EST_PH_END;
            return PICCO_EST_OK;
        }
        g->extra_roll = 1;
    } else {
        g->extra_roll = 0;
    }
    int from = g->pl[p].pos;
    g->pl[p].pos = (from + total) % PICCO_EST_SPACES;
    if (from + total >= PICCO_EST_SPACES) {
        g->pl[p].cash += 200;
        char m[72];
        snprintf(m, sizeof(m), "%s PASSES GO +$200", picco_est_pname(p));
        picco_est_event(g, m);
    }
    picco_est_resolve(g, 0);
    return PICCO_EST_OK;
}
static int picco_est_roll(picco_est_t *g)
{
    int d1 = 1 + (int)(picco_est_rand(g) % 6);
    int d2 = 1 + (int)(picco_est_rand(g) % 6);
    return picco_est_roll_dice(g, d1, d2);
}

static int picco_est_buy(picco_est_t *g)
{
    if (g->phase != PICCO_EST_PH_BUY) return PICCO_EST_ERR_PHASE;
    int p = g->turn, i = g->pl[p].pos;
    const picco_est_space_t *s = picco_est_space(i);
    if (!picco_est_buyable(i) || g->owner[i] >= 0)
        return PICCO_EST_ERR_OWNER;
    if (g->pl[p].cash < s->price) return PICCO_EST_ERR_CASH;
    g->pl[p].cash -= s->price;
    g->owner[i] = (int8_t)p;
    char m[72];
    snprintf(m, sizeof(m), "%s BUYS %s $%d", picco_est_pname(p),
             s->name, s->price);
    picco_est_event(g, m);
    g->phase = g->extra_roll ? PICCO_EST_PH_ROLL : PICCO_EST_PH_END;
    return PICCO_EST_OK;
}

static void picco_est_auction_advance(picco_est_t *g)
{
    /* Award when only the high bidder remains active. */
    int active = 0, last = -1;
    for (int p = 0; p < 4; p++)
        if (g->auc_active[p]) { active++; last = p; }
    if (active == 0 || (active == 1 && g->auc_high == last)) {
        char m[72];
        if (g->auc_high >= 0) {
            g->pl[g->auc_high].cash -= g->auc_bid;
            g->owner[g->auc_prop] = (int8_t)g->auc_high;
            snprintf(m, sizeof(m), "%s WINS %s FOR $%d",
                     picco_est_pname(g->auc_high),
                     picco_est_space(g->auc_prop)->name, g->auc_bid);
        } else {
            snprintf(m, sizeof(m), "NO BIDS - %s UNSOLD",
                     picco_est_space(g->auc_prop)->name);
        }
        picco_est_event(g, m);
        g->phase = (g->extra_roll && !g->pl[g->turn].bankrupt)
                       ? PICCO_EST_PH_ROLL : PICCO_EST_PH_END;
        return;
    }
    int nxt = g->auc_turn;
    for (int k = 0; k < 4; k++) {
        nxt = (nxt + 1) % 4;
        if (g->auc_active[nxt] && nxt != g->auc_high) break;
    }
    g->auc_turn = nxt;
}
static int picco_est_decline(picco_est_t *g)
{
    if (g->phase != PICCO_EST_PH_BUY) return PICCO_EST_ERR_PHASE;
    int i = g->pl[g->turn].pos;
    g->auc_prop = i;
    g->auc_bid = 0;
    g->auc_high = -1;
    for (int p = 0; p < 4; p++)
        g->auc_active[p] = !g->pl[p].bankrupt && g->pl[p].cash >= 10;
    g->auc_turn = g->turn;   /* advance moves to next bidder */
    g->phase = PICCO_EST_PH_AUCTION;
    char m[72];
    snprintf(m, sizeof(m), "AUCTION: %s (LIST $%d)",
             picco_est_space(i)->name, picco_est_space(i)->price);
    picco_est_event(g, m);
    picco_est_auction_advance(g);
    return PICCO_EST_OK;
}
static int picco_est_auction_bid(picco_est_t *g, int inc)
{
    if (g->phase != PICCO_EST_PH_AUCTION) return PICCO_EST_ERR_PHASE;
    int p = g->auc_turn;
    int bid = g->auc_bid + inc;
    if (inc <= 0 || bid > g->pl[p].cash) return PICCO_EST_ERR_CASH;
    g->auc_bid = bid;
    g->auc_high = p;
    char m[72];
    snprintf(m, sizeof(m), "%s BIDS $%d FOR %s", picco_est_pname(p),
             bid, picco_est_space(g->auc_prop)->name);
    picco_est_event(g, m);
    picco_est_auction_advance(g);
    return PICCO_EST_OK;
}
static int picco_est_auction_pass(picco_est_t *g)
{
    if (g->phase != PICCO_EST_PH_AUCTION) return PICCO_EST_ERR_PHASE;
    g->auc_active[g->auc_turn] = 0;
    picco_est_auction_advance(g);
    return PICCO_EST_OK;
}

/* Build one house/hotel: lowest-built space of a complete set.
 * Returns space built on, or -1. */
static int picco_est_build(picco_est_t *g, int p)
{
    int best = -1, best_cost = 0;
    for (int grp = 0; grp < 8; grp++) {
        if (!picco_est_owns_set(g, p, grp)) continue;
        int cost = PICCO_EST_HOUSE_COST[grp];
        if (g->pl[p].cash < cost) continue;
        for (int i = 0; i < PICCO_EST_SPACES; i++) {
            const picco_est_space_t *s = picco_est_space(i);
            if (s->kind != PICCO_EST_STREET || s->group != grp) continue;
            if (g->mort[i] || g->houses[i] >= 5) continue;
            if (best < 0 || g->houses[i] < g->houses[best] ||
                (g->houses[i] == g->houses[best] && cost < best_cost)) {
                best = i; best_cost = cost;
            }
        }
    }
    if (best < 0) return -1;
    /* Even building: never exceed group minimum + 1. */
    int grp = picco_est_space(best)->group, mn = 5;
    for (int i = 0; i < PICCO_EST_SPACES; i++)
        if (picco_est_space(i)->kind == PICCO_EST_STREET &&
            picco_est_space(i)->group == grp && g->houses[i] < mn)
            mn = g->houses[i];
    if (g->houses[best] > mn) return -1;
    g->pl[p].cash -= best_cost;
    g->houses[best]++;
    char m[72];
    snprintf(m, sizeof(m), "%s BUILDS ON %s (%s)", picco_est_pname(p),
             picco_est_space(best)->name,
             g->houses[best] >= 5 ? "HOTEL" : "HOUSE");
    picco_est_event(g, m);
    return best;
}
static int picco_est_mortgage_toggle(picco_est_t *g, int p, int i)
{
    if (i < 0 || i >= PICCO_EST_SPACES || g->owner[i] != p ||
        !picco_est_buyable(i)) return PICCO_EST_ERR_OWNER;
    const picco_est_space_t *s = picco_est_space(i);
    char m[72];
    if (!g->mort[i]) {
        if (s->kind == PICCO_EST_STREET)
            for (int k = 0; k < PICCO_EST_SPACES; k++)
                if (picco_est_space(k)->kind == PICCO_EST_STREET &&
                    picco_est_space(k)->group == s->group &&
                    g->houses[k] > 0) return PICCO_EST_ERR_OWNER;
        g->mort[i] = 1;
        g->pl[p].cash += s->price / 2;
        snprintf(m, sizeof(m), "%s MORTGAGES %s +$%d",
                 picco_est_pname(p), s->name, s->price / 2);
    } else {
        int cost = s->price / 2 * 11 / 10;
        if (g->pl[p].cash < cost) return PICCO_EST_ERR_CASH;
        g->pl[p].cash -= cost;
        g->mort[i] = 0;
        snprintf(m, sizeof(m), "%s UNMORTGAGES %s -$%d",
                 picco_est_pname(p), s->name, cost);
    }
    picco_est_event(g, m);
    return PICCO_EST_OK;
}
static int picco_est_jail_pay(picco_est_t *g)
{
    int p = g->turn;
    if (g->phase != PICCO_EST_PH_ROLL || !g->pl[p].jailed)
        return PICCO_EST_ERR_PHASE;
    picco_est_pay(g, p, -1, 50);
    if (!g->pl[p].bankrupt) {
        g->pl[p].jailed = 0;
        g->pl[p].jail_turns = 0;
        char m[72];
        snprintf(m, sizeof(m), "%s PAYS $50 OUT OF JAIL",
                 picco_est_pname(p));
        picco_est_event(g, m);
    } else {
        g->phase = g->phase == PICCO_EST_PH_OVER ? PICCO_EST_PH_OVER
                                                 : PICCO_EST_PH_END;
    }
    return PICCO_EST_OK;
}
static int picco_est_jail_card(picco_est_t *g)
{
    int p = g->turn;
    if (g->phase != PICCO_EST_PH_ROLL || !g->pl[p].jailed ||
        g->pl[p].gojail <= 0) return PICCO_EST_ERR_PHASE;
    g->pl[p].gojail--;
    g->pl[p].jailed = 0;
    g->pl[p].jail_turns = 0;
    char m[72];
    snprintf(m, sizeof(m), "%s USES GET-OUT CARD", picco_est_pname(p));
    picco_est_event(g, m);
    return PICCO_EST_OK;
}
static int picco_est_end_turn(picco_est_t *g)
{
    if (g->phase == PICCO_EST_PH_OVER) return PICCO_EST_ERR_OVER;
    if (g->phase != PICCO_EST_PH_END) return PICCO_EST_ERR_PHASE;
    g->turn_count++;
    g->doubles = 0;
    g->extra_roll = 0;
    picco_est_check_over(g);
    if (g->phase == PICCO_EST_PH_OVER) return PICCO_EST_OK;
    int nxt = g->turn;
    for (int k = 0; k < 4; k++) {
        nxt = (nxt + 1) % 4;
        if (!g->pl[nxt].bankrupt) break;
    }
    g->turn = nxt;
    g->phase = PICCO_EST_PH_ROLL;
    char m[72];
    snprintf(m, sizeof(m), "%s TO ROLL%s", picco_est_pname(nxt),
             g->pl[nxt].jailed ? " (IN JAIL)" : "");
    picco_est_event(g, m);
    return PICCO_EST_OK;
}

/* AI valuation for buy/auction. */
static int picco_est_ai_value(const picco_est_t *g, int p, int i)
{
    const picco_est_space_t *s = picco_est_space(i);
    int v = s->price;
    if (s->kind == PICCO_EST_STREET) {
        int owned = picco_est_group_owned(g, p, s->group);
        if (owned == picco_est_group_size(s->group) - 1) v = v * 3 / 2;
        else if (owned > 0) v = v * 5 / 4;
    }
    if (s->kind == PICCO_EST_STATION) v = v * 3 / 4;
    if (s->kind == PICCO_EST_UTIL) v = v / 2;
    return v;
}
/* One AI action. Call only when an AI must act (its turn, or its
 * auction bid). Returns 1 if it acted. */
static int picco_est_auto_step(picco_est_t *g)
{
    if (g->phase == PICCO_EST_PH_OVER) return 0;
    if (g->phase == PICCO_EST_PH_AUCTION) {
        int p = g->auc_turn;
        if (p == 0) return 0;
        int v = picco_est_ai_value(g, p, g->auc_prop);
        int cap = g->pl[p].cash - 100;
        if (v > cap) v = cap;
        if (g->auc_bid + 10 <= v) picco_est_auction_bid(g, 10);
        else picco_est_auction_pass(g);
        return 1;
    }
    int p = g->turn;
    if (p == 0 || g->pl[p].bankrupt) return 0;
    switch (g->phase) {
    case PICCO_EST_PH_ROLL:
        if (g->pl[p].jailed) {
            if (g->pl[p].gojail > 0) { picco_est_jail_card(g); return 1; }
            if (g->pl[p].cash > 400 ||
                (g->limit > 0 && g->turn_count > g->limit / 2 &&
                 g->pl[p].cash > 150)) {
                picco_est_jail_pay(g);
                return 1;
            }
            picco_est_roll(g);
            return 1;
        }
        /* Build before rolling when comfortably rich. */
        if (g->pl[p].cash > 500 && picco_est_build(g, p) >= 0) return 1;
        picco_est_roll(g);
        return 1;
    case PICCO_EST_PH_BUY: {
        int i = g->pl[p].pos;
        int price = picco_est_space(i)->price;
        int v = picco_est_ai_value(g, p, i);
        if (g->pl[p].cash >= price &&
            (g->pl[p].cash - price >= 150 || v > price ||
             price <= 120))
            picco_est_buy(g);
        else
            picco_est_decline(g);
        return 1;
    }
    case PICCO_EST_PH_END:
        if (g->pl[p].cash > 600 && picco_est_build(g, p) >= 0) return 1;
        picco_est_end_turn(g);
        return 1;
    }
    return 0;
}

/* ─── Save pack/unpack (versioned, FNV checksum) ────────────────── */
static uint32_t picco_est_fnv(const uint8_t *b, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; }
    return h;
}
static void picco_est_put32(uint8_t *b, int *o, int v)
{
    uint32_t u = (uint32_t)v;
    b[(*o)++] = (uint8_t)u; b[(*o)++] = (uint8_t)(u >> 8);
    b[(*o)++] = (uint8_t)(u >> 16); b[(*o)++] = (uint8_t)(u >> 24);
}
static int picco_est_get32(const uint8_t *b, int *o)
{
    uint32_t u = b[*o] | ((uint32_t)b[*o + 1] << 8) |
                 ((uint32_t)b[*o + 2] << 16) |
                 ((uint32_t)b[*o + 3] << 24);
    *o += 4;
    return (int)u;
}
static int picco_est_pack(const picco_est_t *g, uint8_t *buf, int cap)
{
    if (cap < PICCO_EST_SAVE_LEN) return -1;
    int o = 0;
    buf[o++] = 'E'; buf[o++] = 'S'; buf[o++] = 1;
    picco_est_put32(buf, &o, (int)g->rng);
    for (int p = 0; p < 4; p++) {
        picco_est_put32(buf, &o, g->pl[p].cash);
        buf[o++] = (uint8_t)g->pl[p].pos;
        buf[o++] = (uint8_t)g->pl[p].jailed;
        buf[o++] = (uint8_t)g->pl[p].jail_turns;
        buf[o++] = (uint8_t)g->pl[p].bankrupt;
        buf[o++] = (uint8_t)g->pl[p].gojail;
    }
    for (int i = 0; i < PICCO_EST_SPACES; i++) {
        buf[o++] = (uint8_t)(g->owner[i] + 1);
        buf[o++] = g->houses[i];
        buf[o++] = g->mort[i];
    }
    buf[o++] = (uint8_t)g->turn;
    buf[o++] = (uint8_t)g->phase;
    buf[o++] = (uint8_t)g->dice[0];
    buf[o++] = (uint8_t)g->dice[1];
    buf[o++] = (uint8_t)g->doubles;
    buf[o++] = (uint8_t)g->extra_roll;
    buf[o++] = (uint8_t)g->auc_prop;
    picco_est_put32(buf, &o, g->auc_bid);
    buf[o++] = (uint8_t)(g->auc_high + 1);
    buf[o++] = (uint8_t)g->auc_turn;
    for (int p = 0; p < 4; p++) buf[o++] = g->auc_active[p];
    for (int i = 0; i < PICCO_EST_CARDS; i++) buf[o++] = g->luck[i];
    for (int i = 0; i < PICCO_EST_CARDS; i++) buf[o++] = g->fund[i];
    buf[o++] = (uint8_t)g->luck_ptr;
    buf[o++] = (uint8_t)g->fund_ptr;
    picco_est_put32(buf, &o, g->turn_count);
    picco_est_put32(buf, &o, g->limit);
    buf[o++] = (uint8_t)(g->winner + 1);
    memcpy(buf + o, g->event, sizeof(g->event));
    o += (int)sizeof(g->event);
    uint32_t h = picco_est_fnv(buf, o);
    picco_est_put32(buf, &o, (int)h);
    return o;
}
static int picco_est_unpack(picco_est_t *g, const uint8_t *buf, int len)
{
    /* Exact length from pack layout. */
    picco_est_t tmp;
    uint8_t probe[PICCO_EST_SAVE_LEN];
    memset(&tmp, 0, sizeof(tmp));
    int want = picco_est_pack(&tmp, probe, sizeof(probe));
    if (len != want || buf[0] != 'E' || buf[1] != 'S' || buf[2] != 1)
        return 0;
    int o = len - 4;
    uint32_t stored = (uint32_t)picco_est_get32(buf, &o);
    if (stored != picco_est_fnv(buf, len - 4)) return 0;
    memset(g, 0, sizeof(*g));
    o = 3;
    g->rng = (uint32_t)picco_est_get32(buf, &o);
    for (int p = 0; p < 4; p++) {
        g->pl[p].cash = picco_est_get32(buf, &o);
        g->pl[p].pos = buf[o++];
        g->pl[p].jailed = buf[o++];
        g->pl[p].jail_turns = buf[o++];
        g->pl[p].bankrupt = buf[o++];
        g->pl[p].gojail = buf[o++];
        if (g->pl[p].cash < 0 || g->pl[p].cash > 100000 ||
            g->pl[p].pos >= PICCO_EST_SPACES || g->pl[p].jailed > 1 ||
            g->pl[p].jail_turns > 3 || g->pl[p].bankrupt > 1 ||
            g->pl[p].gojail > 4) return 0;
    }
    for (int i = 0; i < PICCO_EST_SPACES; i++) {
        g->owner[i] = (int8_t)(buf[o++] - 1);
        g->houses[i] = buf[o++];
        g->mort[i] = buf[o++];
        if (g->owner[i] < -1 || g->owner[i] > 3 || g->houses[i] > 5 ||
            g->mort[i] > 1) return 0;
        if (g->houses[i] > 0 &&
            picco_est_space(i)->kind != PICCO_EST_STREET) return 0;
        if (g->owner[i] >= 0 && !picco_est_buyable(i)) return 0;
    }
    g->turn = buf[o++];
    g->phase = buf[o++];
    g->dice[0] = buf[o++];
    g->dice[1] = buf[o++];
    g->doubles = buf[o++];
    g->extra_roll = buf[o++];
    g->auc_prop = buf[o++];
    g->auc_bid = picco_est_get32(buf, &o);
    g->auc_high = buf[o++] - 1;
    g->auc_turn = buf[o++];
    for (int p = 0; p < 4; p++) g->auc_active[p] = buf[o++];
    for (int i = 0; i < PICCO_EST_CARDS; i++) g->luck[i] = buf[o++];
    for (int i = 0; i < PICCO_EST_CARDS; i++) g->fund[i] = buf[o++];
    g->luck_ptr = buf[o++];
    g->fund_ptr = buf[o++];
    g->turn_count = picco_est_get32(buf, &o);
    g->limit = picco_est_get32(buf, &o);
    g->winner = buf[o++] - 1;
    memcpy(g->event, buf + o, sizeof(g->event));
    g->event[sizeof(g->event) - 1] = '\0';
    if (g->turn > 3 || g->phase > PICCO_EST_PH_OVER ||
        g->dice[0] > 6 || g->dice[1] > 6 || g->doubles > 3 ||
        g->extra_roll > 1 || g->auc_prop >= PICCO_EST_SPACES ||
        g->auc_bid < 0 || g->auc_bid > 100000 || g->auc_high < -1 ||
        g->auc_high > 3 || g->auc_turn > 3 || g->luck_ptr >= PICCO_EST_CARDS ||
        g->fund_ptr >= PICCO_EST_CARDS || g->turn_count < 0 ||
        g->limit < 0 || g->limit > 10000 || g->winner < -1 ||
        g->winner > 3) return 0;
    for (int i = 0; i < PICCO_EST_CARDS; i++)
        if (g->luck[i] >= PICCO_EST_CARDS ||
            g->fund[i] >= PICCO_EST_CARDS) return 0;
    return 1;
}

#endif
