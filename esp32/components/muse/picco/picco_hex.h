/* Hex Settlers pure logic: a generic Catan-style island game
 * for Harry vs three dash settlers. 19 hexes, setup snake,
 * dice production, roads/towns/cities, bank trade 4:1 with
 * 3:1 and 2:1 ports (no player negotiation - bank only),
 * simplified dev cards (knights + victory points), robber
 * on 7 with discard/move/steal, longest road + largest
 * army, first to 10 VP. Header-only, host-tested.
 *
 * Geometry: pointy-top hexes on an integer lattice. Hex
 * centres (axial q,r, |q|,|r|,|q+r| <= 2) map to
 * X = 2q + r, Y = 3r; corner offsets (1,1),(0,2),(-1,1),
 * (-1,-1),(0,-2),(1,-1). Vertices/edges dedupe by those
 * coordinates: 54 vertices, 72 edges. */
#ifndef PICCO_HEX_LOGIC_H
#define PICCO_HEX_LOGIC_H

#include <stdint.h>
#include <string.h>

#define PICCO_HEX_HEXES 19
#define PICCO_HEX_VERTS 54
#define PICCO_HEX_EDGES 72
#define PICCO_HEX_PLAYERS 4
#define PICCO_HEX_SAVE_MAX 1024

enum {  /* resources / terrain */
    PICCO_HEX_WOOD = 0, PICCO_HEX_BRICK, PICCO_HEX_SHEEP,
    PICCO_HEX_WHEAT, PICCO_HEX_ORE, PICCO_HEX_DESERT
};
enum {
    PICCO_HEX_PORT_NONE = 0, PICCO_HEX_PORT_ANY = 1,
    /* 2..6 = 2:1 for resource (value - 2) */
};
enum {
    PICCO_HEX_SETUP_TOWN = 0, PICCO_HEX_SETUP_ROAD,
    PICCO_HEX_ROLL, PICCO_HEX_DISCARD, PICCO_HEX_ROBBER,
    PICCO_HEX_BUILD, PICCO_HEX_OVER
};
enum {  /* last-event codes for the UI message line */
    PICCO_HEX_EV_NONE = 0, PICCO_HEX_EV_SETUP_TOWN,
    PICCO_HEX_EV_SETUP_ROAD, PICCO_HEX_EV_ROLL,
    PICCO_HEX_EV_SEVEN, PICCO_HEX_EV_DISCARD,
    PICCO_HEX_EV_ROBBER, PICCO_HEX_EV_STEAL,
    PICCO_HEX_EV_ROAD, PICCO_HEX_EV_TOWN, PICCO_HEX_EV_CITY,
    PICCO_HEX_EV_DEV, PICCO_HEX_EV_KNIGHT, PICCO_HEX_EV_TRADE,
    PICCO_HEX_EV_PASS, PICCO_HEX_EV_WIN
};

typedef struct {
    uint8_t res[5];
    uint8_t towns;          /* settlements left (of 5) */
    uint8_t cities;         /* cities left (of 4) */
    uint8_t roads;          /* roads left (of 15) */
    uint8_t dev_knight;
    uint8_t dev_new_knight; /* bought this turn, unplayable */
    uint8_t dev_vp;
    uint8_t knights;        /* played */
} picco_hex_player_t;

typedef struct {
    uint32_t rng;
    uint8_t phase;
    int8_t current;         /* player to act */
    int8_t winner;
    uint8_t setup_idx;      /* 0..7 snake position */
    int8_t setup_town;      /* vertex awaiting its road */
    uint8_t dice1, dice2;
    uint8_t knight_played;  /* this turn */
    int8_t robber;          /* hex index */
    int8_t longest_holder;  /* -1 none */
    int8_t army_holder;
    uint8_t discard_left[PICCO_HEX_PLAYERS];
    uint8_t dev_deck[19];   /* 0 knight, 1 vp */
    uint8_t dev_left;
    uint16_t turn_count;
    uint16_t wins;          /* human meta, kept across games */
    uint16_t played;
    /* board */
    int8_t hex_q[PICCO_HEX_HEXES], hex_r[PICCO_HEX_HEXES];
    uint8_t hex_terrain[PICCO_HEX_HEXES];
    uint8_t hex_num[PICCO_HEX_HEXES];
    int8_t hex_v[PICCO_HEX_HEXES][6];
    int8_t hex_e[PICCO_HEX_HEXES][6];
    int8_t vx[PICCO_HEX_VERTS], vy[PICCO_HEX_VERTS];
    int8_t edge_v[PICCO_HEX_EDGES][2];
    uint8_t v_port[PICCO_HEX_VERTS];
    int8_t v_owner[PICCO_HEX_VERTS];   /* -1 empty */
    uint8_t v_level[PICCO_HEX_VERTS];  /* 1 town, 2 city */
    int8_t e_owner[PICCO_HEX_EDGES];
    uint8_t nv, ne;
    picco_hex_player_t pl[PICCO_HEX_PLAYERS];
    /* last event for UI */
    uint8_t ev;
    int8_t ev_player;
    int16_t ev_a, ev_b;
} picco_hex_t;

static uint32_t picco_hex_rand(picco_hex_t *g)
{
    uint32_t x = g->rng ? g->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g->rng = x;
    return x;
}
static int picco_hex_below(picco_hex_t *g, int n)
{
    return (int)(picco_hex_rand(g) % (uint32_t)n);
}

static void picco_hex_event(picco_hex_t *g, int ev, int p, int a, int b)
{
    g->ev = (uint8_t)ev; g->ev_player = (int8_t)p;
    g->ev_a = (int16_t)a; g->ev_b = (int16_t)b;
}

/* ── board generation ───────────────────────────────────── */

static int picco_hex_find_v(picco_hex_t *g, int x, int y)
{
    for (int i = 0; i < g->nv; i++)
        if (g->vx[i] == x && g->vy[i] == y) return i;
    int i = g->nv++;
    g->vx[i] = (int8_t)x; g->vy[i] = (int8_t)y;
    return i;
}
static int picco_hex_find_e(picco_hex_t *g, int a, int b)
{
    for (int i = 0; i < g->ne; i++)
        if ((g->edge_v[i][0] == a && g->edge_v[i][1] == b) ||
            (g->edge_v[i][0] == b && g->edge_v[i][1] == a)) return i;
    int i = g->ne++;
    g->edge_v[i][0] = (int8_t)a; g->edge_v[i][1] = (int8_t)b;
    return i;
}

static int picco_hex_pips(int num)
{
    if (num < 2 || num > 12 || num == 7) return 0;
    return 6 - (num > 7 ? num - 7 : 7 - num);
}

static void picco_hex_gen_board(picco_hex_t *g)
{
    static const int8_t CO[6][2] = {
        {1,1},{0,2},{-1,1},{-1,-1},{0,-2},{1,-1}
    };
    g->nv = 0; g->ne = 0;
    int h = 0;
    for (int r = -2; r <= 2; r++)
        for (int q = -2; q <= 2; q++) {
            int s = q + r;
            if (s < -2 || s > 2) continue;
            g->hex_q[h] = (int8_t)q; g->hex_r[h] = (int8_t)r;
            int cx = 2 * q + r, cy = 3 * r;
            for (int i = 0; i < 6; i++)
                g->hex_v[h][i] = (int8_t)picco_hex_find_v(
                    g, cx + CO[i][0], cy + CO[i][1]);
            for (int i = 0; i < 6; i++)
                g->hex_e[h][i] = (int8_t)picco_hex_find_e(
                    g, g->hex_v[h][i], g->hex_v[h][(i + 1) % 6]);
            h++;
        }
    /* Terrain + tokens, retrying until no 6 touches an 8. */
    static const uint8_t TERRAIN[19] = {
        0,0,0,0, 1,1,1, 2,2,2,2, 3,3,3,3, 4,4,4, 5
    };
    static const uint8_t TOKENS[18] = {
        2,3,3,4,4,5,5,6,6,8,8,9,9,10,10,11,11,12
    };
    for (int attempt = 0; attempt < 200; attempt++) {
        uint8_t ter[19], tok[18];
        memcpy(ter, TERRAIN, 19); memcpy(tok, TOKENS, 18);
        for (int i = 18; i > 0; i--) {
            int j = picco_hex_below(g, i + 1);
            uint8_t t = ter[i]; ter[i] = ter[j]; ter[j] = t;
        }
        for (int i = 17; i > 0; i--) {
            int j = picco_hex_below(g, i + 1);
            uint8_t t = tok[i]; tok[i] = tok[j]; tok[j] = t;
        }
        int ti = 0;
        for (int i = 0; i < 19; i++) {
            g->hex_terrain[i] = ter[i];
            g->hex_num[i] = ter[i] == PICCO_HEX_DESERT ? 0 : tok[ti++];
            if (ter[i] == PICCO_HEX_DESERT) g->robber = (int8_t)i;
        }
        int bad = 0;
        for (int i = 0; i < 19 && !bad; i++) {
            if (g->hex_num[i] != 6 && g->hex_num[i] != 8) continue;
            for (int j = 0; j < 19 && !bad; j++) {
                if (j == i || (g->hex_num[j] != 6 && g->hex_num[j] != 8))
                    continue;
                for (int a = 0; a < 6 && !bad; a++)
                    for (int b = 0; b < 6; b++)
                        if (g->hex_e[i][a] == g->hex_e[j][b]) bad = 1;
            }
        }
        if (!bad) break;
    }
    /* Ports: 9 coastal edges spread around the rim; both
     * endpoint vertices carry the port. Five 2:1 (one per
     * resource), four 3:1 any. */
    memset(g->v_port, 0, sizeof(g->v_port));
    int coastal[PICCO_HEX_EDGES], nc = 0;
    for (int e = 0; e < g->ne; e++) {
        int touch = 0;
        for (int i = 0; i < 19; i++)
            for (int j = 0; j < 6; j++)
                if (g->hex_e[i][j] == e) touch++;
        if (touch == 1) coastal[nc++] = e;
    }
    static const uint8_t PORTS[9] = {2,1,3,1,4,1,5,1,6};
    int used_v[PICCO_HEX_VERTS];
    memset(used_v, 0, sizeof(used_v));
    int placed = 0;
    for (int k = 0; k < nc && placed < 9; k++) {
        int e = coastal[(k * nc / 9 + k) % nc];
        int a = g->edge_v[e][0], b = g->edge_v[e][1];
        if (used_v[a] || used_v[b]) continue;
        used_v[a] = used_v[b] = 1;
        g->v_port[a] = PORTS[placed];
        g->v_port[b] = PORTS[placed];
        placed++;
    }
    for (int k = 0; k < nc && placed < 9; k++) {
        int e = coastal[k];
        int a = g->edge_v[e][0], b = g->edge_v[e][1];
        if (g->v_port[a] || g->v_port[b]) continue;
        g->v_port[a] = PORTS[placed];
        g->v_port[b] = PORTS[placed];
        placed++;
    }
}

static void picco_hex_new_game(picco_hex_t *g, uint32_t seed)
{
    uint16_t wins = g->wins, played = g->played;
    memset(g, 0, sizeof(*g));
    g->wins = wins; g->played = played;
    g->rng = seed ? seed : 0x1234567u;
    g->winner = -1;
    g->longest_holder = -1;
    g->army_holder = -1;
    g->setup_town = -1;
    for (int i = 0; i < PICCO_HEX_VERTS; i++) g->v_owner[i] = -1;
    for (int i = 0; i < PICCO_HEX_EDGES; i++) g->e_owner[i] = -1;
    for (int p = 0; p < PICCO_HEX_PLAYERS; p++) {
        g->pl[p].towns = 5; g->pl[p].cities = 4; g->pl[p].roads = 15;
    }
    picco_hex_gen_board(g);
    /* Dev deck: 14 knights, 5 VP (simplified). */
    g->dev_left = 19;
    for (int i = 0; i < 19; i++) g->dev_deck[i] = i < 14 ? 0 : 1;
    for (int i = 18; i > 0; i--) {
        int j = picco_hex_below(g, i + 1);
        uint8_t t = g->dev_deck[i];
        g->dev_deck[i] = g->dev_deck[j]; g->dev_deck[j] = t;
    }
    g->phase = PICCO_HEX_SETUP_TOWN;
    g->current = 0;
    picco_hex_event(g, PICCO_HEX_EV_NONE, 0, 0, 0);
}

static void picco_hex_init(picco_hex_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    picco_hex_new_game(g, seed);
}

/* ── queries ────────────────────────────────────────────── */

static int picco_hex_hand(const picco_hex_t *g, int p)
{
    int n = 0;
    for (int r = 0; r < 5; r++) n += g->pl[p].res[r];
    return n;
}

static int picco_hex_vp(const picco_hex_t *g, int p)
{
    int vp = g->pl[p].dev_vp;
    for (int v = 0; v < g->nv; v++)
        if (g->v_owner[v] == p) vp += g->v_level[v];
    if (g->longest_holder == p) vp += 2;
    if (g->army_holder == p) vp += 2;
    return vp;
}

/* Longest continuous road trail (DFS, opponent towns block
 * passing through a vertex). */
static int picco_hex_road_dfs(const picco_hex_t *g, int p, int v,
                              uint8_t *used)
{
    int best = 0;
    for (int e = 0; e < g->ne; e++) {
        if (used[e] || g->e_owner[e] != p) continue;
        int a = g->edge_v[e][0], b = g->edge_v[e][1];
        int nxt = a == v ? b : b == v ? a : -1;
        if (nxt < 0) continue;
        used[e] = 1;
        int len = 1;
        if (g->v_owner[nxt] < 0 || g->v_owner[nxt] == p)
            len += picco_hex_road_dfs(g, p, nxt, used);
        used[e] = 0;
        if (len > best) best = len;
    }
    return best;
}
static int picco_hex_longest_road(const picco_hex_t *g, int p)
{
    int best = 0;
    for (int v = 0; v < g->nv; v++) {
        uint8_t used[PICCO_HEX_EDGES];
        memset(used, 0, sizeof(used));
        int len = picco_hex_road_dfs(g, p, v, used);
        if (len > best) best = len;
    }
    return best;
}

static void picco_hex_update_awards(picco_hex_t *g)
{
    int best = 4;   /* need 5+ */
    int holder = g->longest_holder;
    if (holder >= 0) best = picco_hex_longest_road(g, holder);
    if (best < 5) { holder = -1; best = 4; }
    for (int p = 0; p < PICCO_HEX_PLAYERS; p++) {
        if (p == holder) continue;
        int len = picco_hex_longest_road(g, p);
        if (len > best) { best = len; holder = p; }
    }
    g->longest_holder = (int8_t)holder;
    best = 2;       /* need 3+ knights */
    holder = g->army_holder;
    if (holder >= 0) best = g->pl[holder].knights;
    if (best < 3) { holder = -1; best = 2; }
    for (int p = 0; p < PICCO_HEX_PLAYERS; p++) {
        if (p == holder) continue;
        if (g->pl[p].knights > best) {
            best = g->pl[p].knights; holder = p;
        }
    }
    g->army_holder = (int8_t)holder;
}

static void picco_hex_check_win(picco_hex_t *g)
{
    if (g->phase == PICCO_HEX_OVER) return;
    if (g->phase == PICCO_HEX_SETUP_TOWN ||
        g->phase == PICCO_HEX_SETUP_ROAD) return;
    if (picco_hex_vp(g, g->current) >= 10) {
        g->winner = g->current;
        g->phase = PICCO_HEX_OVER;
        g->played++;
        if (g->winner == 0) g->wins++;
        picco_hex_event(g, PICCO_HEX_EV_WIN, g->winner,
                        picco_hex_vp(g, g->winner), 0);
    }
}

/* Distance rule + (outside setup) road connection. */
static int picco_hex_town_legal(const picco_hex_t *g, int p, int v,
                                int setup)
{
    if (v < 0 || v >= g->nv || g->v_owner[v] >= 0) return 0;
    if (g->pl[p].towns == 0) return 0;
    for (int e = 0; e < g->ne; e++) {
        int a = g->edge_v[e][0], b = g->edge_v[e][1];
        int other = a == v ? b : b == v ? a : -1;
        if (other >= 0 && g->v_owner[other] >= 0) return 0;
    }
    if (setup) return 1;
    for (int e = 0; e < g->ne; e++) {
        if (g->e_owner[e] != p) continue;
        if (g->edge_v[e][0] == v || g->edge_v[e][1] == v) return 1;
    }
    return 0;
}

static int picco_hex_road_legal(const picco_hex_t *g, int p, int e)
{
    if (e < 0 || e >= g->ne || g->e_owner[e] >= 0) return 0;
    if (g->pl[p].roads == 0) return 0;
    for (int i = 0; i < 2; i++) {
        int v = g->edge_v[e][i];
        if (g->v_owner[v] == p) return 1;
        if (g->v_owner[v] >= 0) continue;   /* blocked by rival */
        for (int e2 = 0; e2 < g->ne; e2++) {
            if (g->e_owner[e2] != p) continue;
            if (g->edge_v[e2][0] == v || g->edge_v[e2][1] == v)
                return 1;
        }
    }
    return 0;
}

static const uint8_t PICCO_HEX_COST[4][5] = {
    {1,1,0,0,0},    /* road */
    {1,1,1,1,0},    /* town */
    {0,0,0,2,3},    /* city */
    {0,0,1,1,1},    /* dev card */
};
static int picco_hex_afford(const picco_hex_t *g, int p, int what)
{
    for (int r = 0; r < 5; r++)
        if (g->pl[p].res[r] < PICCO_HEX_COST[what][r]) return 0;
    return 1;
}
static void picco_hex_pay(picco_hex_t *g, int p, int what)
{
    for (int r = 0; r < 5; r++) g->pl[p].res[r] -= PICCO_HEX_COST[what][r];
}

/* ── setup ──────────────────────────────────────────────── */

static const int8_t PICCO_HEX_SNAKE[8] = {0,1,2,3,3,2,1,0};

static int picco_hex_place_town(picco_hex_t *g, int v)
{
    if (g->phase != PICCO_HEX_SETUP_TOWN) return 0;
    int p = g->current;
    if (!picco_hex_town_legal(g, p, v, 1)) return 0;
    g->v_owner[v] = (int8_t)p;
    g->v_level[v] = 1;
    g->pl[p].towns--;
    g->setup_town = (int8_t)v;
    if (g->setup_idx >= 4) {
        /* second town pays starting resources */
        for (int h = 0; h < 19; h++) {
            if (g->hex_terrain[h] == PICCO_HEX_DESERT) continue;
            for (int j = 0; j < 6; j++)
                if (g->hex_v[h][j] == v)
                    g->pl[p].res[g->hex_terrain[h]]++;
        }
    }
    g->phase = PICCO_HEX_SETUP_ROAD;
    picco_hex_event(g, PICCO_HEX_EV_SETUP_TOWN, p, v, 0);
    return 1;
}

static int picco_hex_place_setup_road(picco_hex_t *g, int e)
{
    if (g->phase != PICCO_HEX_SETUP_ROAD) return 0;
    int p = g->current;
    if (e < 0 || e >= g->ne || g->e_owner[e] >= 0) return 0;
    if (g->edge_v[e][0] != g->setup_town &&
        g->edge_v[e][1] != g->setup_town) return 0;
    g->e_owner[e] = (int8_t)p;
    g->pl[p].roads--;
    g->setup_town = -1;
    g->setup_idx++;
    picco_hex_event(g, PICCO_HEX_EV_SETUP_ROAD, p, e, 0);
    if (g->setup_idx >= 8) {
        g->phase = PICCO_HEX_ROLL;
        g->current = 0;
    } else {
        g->phase = PICCO_HEX_SETUP_TOWN;
        g->current = PICCO_HEX_SNAKE[g->setup_idx];
    }
    return 1;
}

/* ── production / robber ────────────────────────────────── */

static void picco_hex_produce(picco_hex_t *g, int num)
{
    for (int h = 0; h < 19; h++) {
        if (g->hex_num[h] != num || h == g->robber) continue;
        int res = g->hex_terrain[h];
        if (res == PICCO_HEX_DESERT) continue;
        for (int j = 0; j < 6; j++) {
            int v = g->hex_v[h][j];
            if (g->v_owner[v] >= 0)
                g->pl[g->v_owner[v]].res[res] += g->v_level[v];
        }
    }
}

static void picco_hex_ai_discard(picco_hex_t *g, int p)
{
    while (g->discard_left[p] > 0) {
        int best = -1;
        for (int r = 0; r < 5; r++)
            if (g->pl[p].res[r] > 0 &&
                (best < 0 || g->pl[p].res[r] > g->pl[p].res[best]))
                best = r;
        if (best < 0) { g->discard_left[p] = 0; break; }
        g->pl[p].res[best]--;
        g->discard_left[p]--;
    }
}

/* Roll of 7 (also used directly by tests): set discards,
 * AI discards at once, human discards interactively. */
static void picco_hex_roll_seven(picco_hex_t *g)
{
    for (int p = 0; p < PICCO_HEX_PLAYERS; p++) {
        int n = picco_hex_hand(g, p);
        g->discard_left[p] = n > 7 ? (uint8_t)(n / 2) : 0;
        if (p != 0) picco_hex_ai_discard(g, p);
    }
    picco_hex_event(g, PICCO_HEX_EV_SEVEN, g->current, 7, 0);
    g->phase = g->discard_left[0] ? PICCO_HEX_DISCARD
                                  : PICCO_HEX_ROBBER;
}

static int picco_hex_discard_one(picco_hex_t *g, int res)
{
    if (g->phase != PICCO_HEX_DISCARD) return 0;
    if (res < 0 || res > 4 || g->discard_left[0] == 0) return 0;
    if (g->pl[0].res[res] == 0) return 0;
    g->pl[0].res[res]--;
    g->discard_left[0]--;
    picco_hex_event(g, PICCO_HEX_EV_DISCARD, 0, res,
                    g->discard_left[0]);
    if (g->discard_left[0] == 0) g->phase = PICCO_HEX_ROBBER;
    return 1;
}

/* Move robber + steal from a random adjacent rival. After a
 * knight the phase returns to wherever it was (roll/build);
 * after a 7 it goes to build. */
static int picco_hex_move_robber(picco_hex_t *g, int hex)
{
    if (g->phase != PICCO_HEX_ROBBER) return 0;
    if (hex < 0 || hex >= 19 || hex == g->robber) return 0;
    g->robber = (int8_t)hex;
    int p = g->current;
    int victims[4], nv = 0;
    for (int j = 0; j < 6; j++) {
        int v = g->hex_v[hex][j];
        int o = g->v_owner[v];
        if (o >= 0 && o != p && picco_hex_hand(g, o) > 0) {
            int seen = 0;
            for (int k = 0; k < nv; k++) if (victims[k] == o) seen = 1;
            if (!seen) victims[nv++] = o;
        }
    }
    if (nv > 0) {
        int victim = victims[picco_hex_below(g, nv)];
        int pick = picco_hex_below(g, picco_hex_hand(g, victim));
        for (int r = 0; r < 5; r++) {
            if (pick < g->pl[victim].res[r]) {
                g->pl[victim].res[r]--;
                g->pl[p].res[r]++;
                picco_hex_event(g, PICCO_HEX_EV_STEAL, p, victim, r);
                break;
            }
            pick -= g->pl[victim].res[r];
        }
    } else {
        picco_hex_event(g, PICCO_HEX_EV_ROBBER, p, hex, 0);
    }
    /* Knight before rolling returns to ROLL (dice still 0);
     * a 7 already rolled, so build. */
    g->phase = (g->dice1 == 0) ? PICCO_HEX_ROLL : PICCO_HEX_BUILD;
    return 1;
}

static int picco_hex_play_knight(picco_hex_t *g)
{
    int p = g->current;
    if (g->phase != PICCO_HEX_ROLL && g->phase != PICCO_HEX_BUILD)
        return 0;
    if (g->knight_played) return 0;
    if (g->pl[p].dev_knight <= g->pl[p].dev_new_knight) return 0;
    g->pl[p].dev_knight--;
    g->pl[p].knights++;
    g->knight_played = 1;
    picco_hex_update_awards(g);
    picco_hex_event(g, PICCO_HEX_EV_KNIGHT, p, g->pl[p].knights, 0);
    g->phase = PICCO_HEX_ROBBER;
    return 1;
}

static int picco_hex_roll(picco_hex_t *g)
{
    if (g->phase != PICCO_HEX_ROLL) return 0;
    g->dice1 = (uint8_t)(1 + picco_hex_below(g, 6));
    g->dice2 = (uint8_t)(1 + picco_hex_below(g, 6));
    int sum = g->dice1 + g->dice2;
    if (sum == 7) {
        picco_hex_roll_seven(g);
    } else {
        picco_hex_produce(g, sum);
        picco_hex_event(g, PICCO_HEX_EV_ROLL, g->current, sum, 0);
        g->phase = PICCO_HEX_BUILD;
    }
    return sum;
}

/* ── building / trading ─────────────────────────────────── */

static int picco_hex_build_road(picco_hex_t *g, int e)
{
    int p = g->current;
    if (g->phase != PICCO_HEX_BUILD) return 0;
    if (!picco_hex_road_legal(g, p, e)) return 0;
    if (!picco_hex_afford(g, p, 0)) return 0;
    picco_hex_pay(g, p, 0);
    g->e_owner[e] = (int8_t)p;
    g->pl[p].roads--;
    picco_hex_update_awards(g);
    picco_hex_event(g, PICCO_HEX_EV_ROAD, p, e, 0);
    picco_hex_check_win(g);
    return 1;
}

static int picco_hex_build_town(picco_hex_t *g, int v)
{
    int p = g->current;
    if (g->phase != PICCO_HEX_BUILD) return 0;
    if (!picco_hex_town_legal(g, p, v, 0)) return 0;
    if (!picco_hex_afford(g, p, 1)) return 0;
    picco_hex_pay(g, p, 1);
    g->v_owner[v] = (int8_t)p;
    g->v_level[v] = 1;
    g->pl[p].towns--;
    picco_hex_update_awards(g);
    picco_hex_event(g, PICCO_HEX_EV_TOWN, p, v, 0);
    picco_hex_check_win(g);
    return 1;
}

static int picco_hex_build_city(picco_hex_t *g, int v)
{
    int p = g->current;
    if (g->phase != PICCO_HEX_BUILD) return 0;
    if (v < 0 || v >= g->nv) return 0;
    if (g->v_owner[v] != p || g->v_level[v] != 1) return 0;
    if (g->pl[p].cities == 0) return 0;
    if (!picco_hex_afford(g, p, 2)) return 0;
    picco_hex_pay(g, p, 2);
    g->v_level[v] = 2;
    g->pl[p].cities--;
    g->pl[p].towns++;       /* town piece returns */
    picco_hex_event(g, PICCO_HEX_EV_CITY, p, v, 0);
    picco_hex_check_win(g);
    return 1;
}

static int picco_hex_buy_dev(picco_hex_t *g)
{
    int p = g->current;
    if (g->phase != PICCO_HEX_BUILD) return 0;
    if (g->dev_left == 0) return 0;
    if (!picco_hex_afford(g, p, 3)) return 0;
    picco_hex_pay(g, p, 3);
    int card = g->dev_deck[--g->dev_left];
    if (card == 0) {
        g->pl[p].dev_knight++;
        g->pl[p].dev_new_knight++;
    } else {
        g->pl[p].dev_vp++;
    }
    picco_hex_event(g, PICCO_HEX_EV_DEV, p, card, 0);
    picco_hex_check_win(g);
    return 1;
}

static int picco_hex_trade_rate(const picco_hex_t *g, int p, int give)
{
    int rate = 4;
    for (int v = 0; v < g->nv; v++) {
        if (g->v_owner[v] != p) continue;
        if (g->v_port[v] == PICCO_HEX_PORT_ANY && rate > 3) rate = 3;
        if (g->v_port[v] == give + 2) rate = 2;
    }
    return rate;
}

static int picco_hex_bank_trade(picco_hex_t *g, int give, int get)
{
    int p = g->current;
    if (g->phase != PICCO_HEX_BUILD) return 0;
    if (give < 0 || give > 4 || get < 0 || get > 4 || give == get)
        return 0;
    int rate = picco_hex_trade_rate(g, p, give);
    if (g->pl[p].res[give] < rate) return 0;
    g->pl[p].res[give] -= (uint8_t)rate;
    g->pl[p].res[get]++;
    picco_hex_event(g, PICCO_HEX_EV_TRADE, p, give, get);
    return 1;
}

static int picco_hex_end_turn(picco_hex_t *g)
{
    if (g->phase != PICCO_HEX_BUILD) return 0;
    picco_hex_check_win(g);
    if (g->phase == PICCO_HEX_OVER) return 1;
    g->pl[g->current].dev_new_knight = 0;
    g->knight_played = 0;
    g->dice1 = g->dice2 = 0;
    g->current = (int8_t)((g->current + 1) % PICCO_HEX_PLAYERS);
    if (g->current == 0) g->turn_count++;
    g->phase = PICCO_HEX_ROLL;
    picco_hex_event(g, PICCO_HEX_EV_PASS, g->current, 0, 0);
    return 1;
}

/* ── AI ─────────────────────────────────────────────────── */

/* Vertex value: pips, resource diversity, port bonus. */
static int picco_hex_vertex_score(const picco_hex_t *g, int p, int v)
{
    int score = 0;
    uint8_t seen[5] = {0};
    for (int h = 0; h < 19; h++) {
        for (int j = 0; j < 6; j++) {
            if (g->hex_v[h][j] != v) continue;
            score += picco_hex_pips(g->hex_num[h]) * 2;
            int t = g->hex_terrain[h];
            if (t < 5 && !seen[t]) { seen[t] = 1; score += 3; }
            if (h == g->robber) score -= 4;
        }
    }
    if (g->v_port[v] == PICCO_HEX_PORT_ANY) score += 4;
    else if (g->v_port[v] >= 2) score += 5;
    (void)p;
    return score;
}

static int picco_hex_ai_town(const picco_hex_t *g, int p)
{
    int setup = g->phase == PICCO_HEX_SETUP_TOWN;
    int best = -1, best_score = -1000;
    for (int v = 0; v < g->nv; v++) {
        if (!picco_hex_town_legal(g, p, v, setup)) continue;
        int s = picco_hex_vertex_score(g, p, v);
        if (s > best_score) { best_score = s; best = v; }
    }
    return best;
}

static int picco_hex_ai_road(const picco_hex_t *g, int p)
{
    int best = -1, best_score = -1000;
    for (int e = 0; e < g->ne; e++) {
        if (!picco_hex_road_legal(g, p, e)) continue;
        int s = 0;
        for (int i = 0; i < 2; i++) {
            int v = g->edge_v[e][i];
            if (g->v_owner[v] < 0 &&
                picco_hex_town_legal(g, p, v, 1))
                s += picco_hex_vertex_score(g, p, v);
            else if (g->v_owner[v] == p) s += 2;
        }
        /* longest-road race nudge */
        if (picco_hex_longest_road(g, p) >= 4) s += 6;
        if (s > best_score) { best_score = s; best = e; }
    }
    return best;
}

static int picco_hex_ai_setup_road(picco_hex_t *g)
{
    int p = g->current, best = -1, best_score = -1000;
    for (int e = 0; e < g->ne; e++) {
        if (g->e_owner[e] >= 0) continue;
        int a = g->edge_v[e][0], b = g->edge_v[e][1];
        int other = a == g->setup_town ? b
                  : b == g->setup_town ? a : -1;
        if (other < 0) continue;
        int s = picco_hex_vertex_score(g, p, other);
        if (s > best_score) { best_score = s; best = e; }
    }
    return best;
}

static int picco_hex_ai_robber_hex(const picco_hex_t *g, int p)
{
    int best = -1, best_score = -1000;
    for (int h = 0; h < 19; h++) {
        if (h == g->robber) continue;
        int s = 0;
        for (int j = 0; j < 6; j++) {
            int v = g->hex_v[h][j];
            int o = g->v_owner[v];
            if (o >= 0 && o != p)
                s += picco_hex_pips(g->hex_num[h]) * g->v_level[v] * 2
                   + picco_hex_vp(g, o);
            if (o == p) s -= 20;
        }
        if (s > best_score) { best_score = s; best = h; }
    }
    return best;
}

/* What the AI wants most: returns cost index 0..3 or -1. */
static int picco_hex_ai_want(const picco_hex_t *g, int p)
{
    if (picco_hex_ai_town(g, p) >= 0 && g->pl[p].towns > 0) return 1;
    for (int v = 0; v < g->nv; v++)
        if (g->v_owner[v] == p && g->v_level[v] == 1 &&
            g->pl[p].cities > 0) return 2;
    if (g->dev_left > 0) return 3;
    return 0;
}

/* One AI action. Returns 1 if it did something. Used for AI
 * turns and for the full-game simulation (human seat too). */
static int picco_hex_ai_step(picco_hex_t *g)
{
    int p = g->current;
    switch (g->phase) {
    case PICCO_HEX_SETUP_TOWN: {
        int v = picco_hex_ai_town(g, p);
        return v >= 0 && picco_hex_place_town(g, v);
    }
    case PICCO_HEX_SETUP_ROAD: {
        int e = picco_hex_ai_setup_road(g);
        return e >= 0 && picco_hex_place_setup_road(g, e);
    }
    case PICCO_HEX_DISCARD:
        /* Only the human discards interactively; in sim the
         * human seat is AI too. */
        if (g->discard_left[0] > 0) {
            int best = -1;
            for (int r = 0; r < 5; r++)
                if (g->pl[0].res[r] > 0 &&
                    (best < 0 || g->pl[0].res[r] > g->pl[0].res[best]))
                    best = r;
            return best >= 0 && picco_hex_discard_one(g, best);
        }
        g->phase = PICCO_HEX_ROBBER;
        return 1;
    case PICCO_HEX_ROBBER: {
        int h = picco_hex_ai_robber_hex(g, p);
        return h >= 0 && picco_hex_move_robber(g, h);
    }
    case PICCO_HEX_ROLL:
        /* Knight if robber sits on my production or army race. */
        if (g->pl[p].dev_knight > g->pl[p].dev_new_knight &&
            !g->knight_played) {
            int mine = 0;
            for (int j = 0; j < 6; j++)
                if (g->v_owner[g->hex_v[g->robber][j]] == p) mine = 1;
            if (mine || g->pl[p].knights >= 2)
                return picco_hex_play_knight(g);
        }
        return picco_hex_roll(g) > 0;
    case PICCO_HEX_BUILD: {
        /* City first, then town, dev, road; trade toward the
         * want when a surplus pile can pay the bank rate. */
        for (int v = 0; v < g->nv; v++)
            if (g->v_owner[v] == p && g->v_level[v] == 1 &&
                picco_hex_afford(g, p, 2) && g->pl[p].cities > 0)
                return picco_hex_build_city(g, v);
        int tv = picco_hex_ai_town(g, p);
        if (tv >= 0 && picco_hex_afford(g, p, 1))
            return picco_hex_build_town(g, tv);
        if (picco_hex_afford(g, p, 3) && g->dev_left > 0 &&
            (tv < 0 || picco_hex_hand(g, p) >= 7))
            return picco_hex_buy_dev(g);
        int e = picco_hex_ai_road(g, p);
        if (e >= 0 && picco_hex_afford(g, p, 0) &&
            (tv < 0 || picco_hex_hand(g, p) >= 8 ||
             picco_hex_longest_road(g, p) >= 4))
            return picco_hex_build_road(g, e);
        /* Bank trade: give surplus, get what's missing. */
        int want = picco_hex_ai_want(g, p);
        if (want >= 0 && !picco_hex_afford(g, p, want)) {
            for (int get = 0; get < 5; get++) {
                if (g->pl[p].res[get] >= PICCO_HEX_COST[want][get])
                    continue;
                for (int give = 0; give < 5; give++) {
                    if (give == get) continue;
                    int keep = PICCO_HEX_COST[want][give];
                    int rate = picco_hex_trade_rate(g, p, give);
                    if (g->pl[p].res[give] - keep >= rate)
                        return picco_hex_bank_trade(g, give, get);
                }
            }
        }
        if (picco_hex_afford(g, p, 3) && g->dev_left > 0)
            return picco_hex_buy_dev(g);
        if (e >= 0 && picco_hex_afford(g, p, 0) &&
            picco_hex_hand(g, p) >= 9)
            return picco_hex_build_road(g, e);
        return picco_hex_end_turn(g);
    }
    default:
        return 0;
    }
}

/* Hint for the human: fills mode/target. Modes mirror the
 * UI buttons: 0 road, 1 town, 2 city, 3 dev, 4 knight,
 * 5 trade (target = give*5+get), 6 roll/end. */
static int picco_hex_hint(picco_hex_t *g, int *mode, int *target)
{
    int p = 0;
    *target = -1;
    if (g->phase == PICCO_HEX_SETUP_TOWN) {
        *mode = 1; *target = picco_hex_ai_town(g, p);
        return *target >= 0;
    }
    if (g->phase == PICCO_HEX_SETUP_ROAD) {
        *mode = 0; *target = picco_hex_ai_setup_road(g);
        return *target >= 0;
    }
    if (g->phase == PICCO_HEX_ROBBER) {
        *mode = 4; *target = picco_hex_ai_robber_hex(g, p);
        return *target >= 0;
    }
    if (g->phase != PICCO_HEX_BUILD) { *mode = 6; return 1; }
    for (int v = 0; v < g->nv; v++)
        if (g->v_owner[v] == p && g->v_level[v] == 1 &&
            picco_hex_afford(g, p, 2)) {
            *mode = 2; *target = v; return 1;
        }
    int tv = picco_hex_ai_town(g, p);
    if (tv >= 0 && picco_hex_afford(g, p, 1)) {
        *mode = 1; *target = tv; return 1;
    }
    if (tv < 0) {
        int e = picco_hex_ai_road(g, p);
        if (e >= 0 && picco_hex_afford(g, p, 0)) {
            *mode = 0; *target = e; return 1;
        }
    }
    if (picco_hex_afford(g, p, 3) && g->dev_left > 0) {
        *mode = 3; return 1;
    }
    int want = picco_hex_ai_want(g, p);
    if (want >= 0 && !picco_hex_afford(g, p, want)) {
        for (int get = 0; get < 5; get++) {
            if (g->pl[p].res[get] >= PICCO_HEX_COST[want][get])
                continue;
            for (int give = 0; give < 5; give++) {
                if (give == get) continue;
                int rate = picco_hex_trade_rate(g, p, give);
                if (g->pl[p].res[give] -
                    PICCO_HEX_COST[want][give] >= rate) {
                    *mode = 5; *target = give * 5 + get; return 1;
                }
            }
        }
    }
    int e = picco_hex_ai_road(g, p);
    if (e >= 0 && picco_hex_afford(g, p, 0)) {
        *mode = 0; *target = e; return 1;
    }
    *mode = 6;
    return 1;
}

/* ── save ───────────────────────────────────────────────── */

#define PICCO_HEX_SAVE_MAGIC 0x48583100u  /* "HX1" */

static uint32_t picco_hex_fnv(const uint8_t *buf, int len)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < len; i++) { h ^= buf[i]; h *= 16777619u; }
    return h;
}

static int picco_hex_pack(const picco_hex_t *g, uint8_t *buf, int cap)
{
    int need = 8 + (int)sizeof(picco_hex_t);
    if (cap < need) return -1;
    uint32_t magic = PICCO_HEX_SAVE_MAGIC;
    memcpy(buf, &magic, 4);
    memcpy(buf + 8, g, sizeof(*g));
    uint32_t sum = picco_hex_fnv(buf + 8, (int)sizeof(*g));
    memcpy(buf + 4, &sum, 4);
    return need;
}

static int picco_hex_unpack(picco_hex_t *g, const uint8_t *buf, int len)
{
    if (len != 8 + (int)sizeof(picco_hex_t)) return 0;
    uint32_t magic, sum;
    memcpy(&magic, buf, 4);
    memcpy(&sum, buf + 4, 4);
    if (magic != PICCO_HEX_SAVE_MAGIC) return 0;
    if (picco_hex_fnv(buf + 8, (int)sizeof(*g)) != sum) return 0;
    picco_hex_t tmp;
    memcpy(&tmp, buf + 8, sizeof(tmp));
    if (tmp.phase > PICCO_HEX_OVER || tmp.current < 0 ||
        tmp.current >= PICCO_HEX_PLAYERS) return 0;
    if (tmp.nv != PICCO_HEX_VERTS || tmp.ne != PICCO_HEX_EDGES)
        return 0;
    if (tmp.robber < 0 || tmp.robber >= 19) return 0;
    if (tmp.dev_left > 19 || tmp.setup_idx > 8) return 0;
    for (int v = 0; v < PICCO_HEX_VERTS; v++) {
        if (tmp.v_owner[v] < -1 || tmp.v_owner[v] >= 4) return 0;
        if (tmp.v_level[v] > 2) return 0;
        if (tmp.v_owner[v] < 0 && tmp.v_level[v] != 0) return 0;
    }
    for (int e = 0; e < PICCO_HEX_EDGES; e++)
        if (tmp.e_owner[e] < -1 || tmp.e_owner[e] >= 4) return 0;
    for (int h = 0; h < 19; h++) {
        if (tmp.hex_terrain[h] > PICCO_HEX_DESERT) return 0;
        if (tmp.hex_num[h] > 12) return 0;
    }
    *g = tmp;
    return 1;
}

#endif
