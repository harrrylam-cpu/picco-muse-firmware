/* Host tests for picco_chess.h (chess vs dash AI logic).
 * Build: cc -Wall -Wextra -Werror -I.. test_picco_chess.c -o /tmp/t && /tmp/t */
#include <stdio.h>
#include <string.h>
#include "picco_chess.h"

static int fails = 0;
#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); \
                   fails++; } \
} while (0)

/* sq(file 0..7 = a..h, rank 0..7 = 1..8) */
#define SQ(f, r) ((r) * 8 + (f))
static int has_move(const picco_chess_t *g, int from, int to)
{
    picco_chess_move_t mv[PICCO_CHESS_MAX_MOVES];
    int n = picco_chess_legal_moves(g, mv, PICCO_CHESS_MAX_MOVES);
    for (int i = 0; i < n; i++)
        if (mv[i].from == from && mv[i].to == to) return 1;
    return 0;
}
static int move_count(const picco_chess_t *g)
{
    picco_chess_move_t mv[PICCO_CHESS_MAX_MOVES];
    return picco_chess_legal_moves(g, mv, PICCO_CHESS_MAX_MOVES);
}
static int play(picco_chess_t *g, int from, int to)
{
    return picco_chess_apply(g, from, to, PICCO_CHESS_Q);
}
static void empty(picco_chess_t *g, int side)
{
    memset(g, 0, sizeof(*g));
    g->side = (int8_t)side;
    g->ep = -1;
    g->fullmove = 1;
    g->human = 1;
    g->difficulty = 1;
}
static void put(picco_chess_t *g, int sq, int piece)
{
    g->board[sq] = (int8_t)piece;
}

int main(void)
{
    picco_chess_t g;

    /* Start position: 20 legal moves, white to move. */
    picco_chess_init(&g, 1, 1);
    CHECK(g.side == 1);
    CHECK(move_count(&g) == 20);
    CHECK(g.board[SQ(4, 0)] == PICCO_CHESS_K);
    CHECK(g.board[SQ(4, 7)] == -PICCO_CHESS_K);
    CHECK(has_move(&g, SQ(4, 1), SQ(4, 3)));       /* e2-e4 */
    CHECK(!has_move(&g, SQ(4, 1), SQ(4, 4)));      /* no triple */
    CHECK(!has_move(&g, SQ(0, 0), SQ(0, 2)));      /* rook blocked */

    /* Fool's mate: f3 e5 g4 Qh4# */
    CHECK(play(&g, SQ(5, 1), SQ(5, 2)));
    CHECK(play(&g, SQ(4, 6), SQ(4, 4)));
    CHECK(play(&g, SQ(6, 1), SQ(6, 3)));
    CHECK(play(&g, SQ(3, 7), SQ(7, 3)));
    CHECK(picco_chess_status(&g) == PICCO_CHESS_MATE);
    CHECK(move_count(&g) == 0);
    /* Undo the whole round twice gets back to start. */
    CHECK(picco_chess_undo(&g));
    CHECK(picco_chess_undo(&g));
    CHECK(picco_chess_undo(&g));
    CHECK(picco_chess_undo(&g));
    CHECK(g.side == 1 && g.hist_n == 0);
    CHECK(move_count(&g) == 20);
    CHECK(!picco_chess_undo(&g));

    /* Knight / bishop / rook / queen / king move shapes. */
    empty(&g, 1);
    put(&g, SQ(4, 0), PICCO_CHESS_K);
    put(&g, SQ(4, 7), -PICCO_CHESS_K);
    put(&g, SQ(3, 3), PICCO_CHESS_N);
    CHECK(has_move(&g, SQ(3, 3), SQ(4, 5)));
    CHECK(has_move(&g, SQ(3, 3), SQ(2, 1)));
    CHECK(!has_move(&g, SQ(3, 3), SQ(3, 4)));
    g.board[SQ(3, 3)] = PICCO_CHESS_B;
    CHECK(has_move(&g, SQ(3, 3), SQ(7, 7)));
    CHECK(!has_move(&g, SQ(3, 3), SQ(3, 7)));
    g.board[SQ(3, 3)] = PICCO_CHESS_R;
    CHECK(has_move(&g, SQ(3, 3), SQ(3, 7)));
    CHECK(!has_move(&g, SQ(3, 3), SQ(7, 7)));
    g.board[SQ(3, 3)] = PICCO_CHESS_Q;
    CHECK(has_move(&g, SQ(3, 3), SQ(7, 7)));
    CHECK(has_move(&g, SQ(3, 3), SQ(3, 7)));
    /* Own piece blocks and cannot be captured. */
    put(&g, SQ(3, 5), PICCO_CHESS_P);
    CHECK(has_move(&g, SQ(3, 3), SQ(3, 4)));
    CHECK(!has_move(&g, SQ(3, 3), SQ(3, 5)));
    CHECK(!has_move(&g, SQ(3, 3), SQ(3, 6)));
    /* Enemy piece can be captured, nothing beyond it. */
    g.board[SQ(3, 5)] = -PICCO_CHESS_P;
    CHECK(has_move(&g, SQ(3, 3), SQ(3, 5)));
    CHECK(!has_move(&g, SQ(3, 3), SQ(3, 6)));

    /* Pawn captures diagonally only, promotes with choice. */
    empty(&g, 1);
    put(&g, SQ(4, 0), PICCO_CHESS_K);
    put(&g, SQ(4, 7), -PICCO_CHESS_K);
    put(&g, SQ(4, 4), PICCO_CHESS_P);
    put(&g, SQ(3, 5), -PICCO_CHESS_N);
    CHECK(has_move(&g, SQ(4, 4), SQ(4, 5)));
    CHECK(has_move(&g, SQ(4, 4), SQ(3, 5)));
    CHECK(!has_move(&g, SQ(4, 4), SQ(5, 5)));      /* nothing to take */
    empty(&g, 1);
    put(&g, SQ(4, 0), PICCO_CHESS_K);
    put(&g, SQ(0, 7), -PICCO_CHESS_K);
    put(&g, SQ(1, 6), PICCO_CHESS_P);
    CHECK(picco_chess_is_promo(&g, SQ(1, 6), SQ(1, 7)));
    CHECK(picco_chess_apply(&g, SQ(1, 6), SQ(1, 7), PICCO_CHESS_N));
    CHECK(g.board[SQ(1, 7)] == PICCO_CHESS_N);
    CHECK(picco_chess_undo(&g));
    CHECK(g.board[SQ(1, 6)] == PICCO_CHESS_P);

    /* En passant: legal right after the double push, gone later,
     * and the captured pawn leaves the board (undo restores it). */
    picco_chess_init(&g, 1, 1);
    CHECK(play(&g, SQ(4, 1), SQ(4, 3)));            /* e4 */
    CHECK(play(&g, SQ(0, 6), SQ(0, 5)));            /* a6 */
    CHECK(play(&g, SQ(4, 3), SQ(4, 4)));            /* e5 */
    CHECK(play(&g, SQ(3, 6), SQ(3, 4)));            /* d5 */
    CHECK(has_move(&g, SQ(4, 4), SQ(3, 5)));        /* exd6 e.p. */
    CHECK(play(&g, SQ(4, 4), SQ(3, 5)));
    CHECK(g.board[SQ(3, 4)] == 0);
    CHECK(g.board[SQ(3, 5)] == PICCO_CHESS_P);
    CHECK(picco_chess_undo(&g));
    CHECK(g.board[SQ(3, 4)] == -PICCO_CHESS_P);
    CHECK(g.board[SQ(4, 4)] == PICCO_CHESS_P);

    /* Castling: both wings, rook follows; illegal through check,
     * out of check, or after king/rook moved. */
    empty(&g, 1);
    put(&g, SQ(4, 0), PICCO_CHESS_K);
    put(&g, SQ(0, 0), PICCO_CHESS_R);
    put(&g, SQ(7, 0), PICCO_CHESS_R);
    put(&g, SQ(4, 7), -PICCO_CHESS_K);
    g.castle = 1 | 2;
    CHECK(has_move(&g, SQ(4, 0), SQ(6, 0)));
    CHECK(has_move(&g, SQ(4, 0), SQ(2, 0)));
    CHECK(play(&g, SQ(4, 0), SQ(6, 0)));
    CHECK(g.board[SQ(6, 0)] == PICCO_CHESS_K);
    CHECK(g.board[SQ(5, 0)] == PICCO_CHESS_R);
    CHECK(g.board[SQ(7, 0)] == 0);
    CHECK(picco_chess_undo(&g));
    CHECK(g.board[SQ(4, 0)] == PICCO_CHESS_K);
    CHECK(g.board[SQ(7, 0)] == PICCO_CHESS_R);
    put(&g, SQ(5, 7), -PICCO_CHESS_R);              /* covers f1 */
    CHECK(!has_move(&g, SQ(4, 0), SQ(6, 0)));       /* through check */
    CHECK(has_move(&g, SQ(4, 0), SQ(2, 0)));
    g.board[SQ(5, 7)] = 0;
    put(&g, SQ(4, 7), -PICCO_CHESS_R);              /* check on e-file */
    put(&g, SQ(0, 7), -PICCO_CHESS_K);
    CHECK(picco_chess_in_check(&g, 1));
    CHECK(!has_move(&g, SQ(4, 0), SQ(6, 0)));       /* out of check */
    CHECK(!has_move(&g, SQ(4, 0), SQ(2, 0)));
    /* Rights lost when rook captured/moved. */
    picco_chess_init(&g, 1, 1);
    CHECK(play(&g, SQ(7, 1), SQ(7, 3)));            /* h4 */
    CHECK(play(&g, SQ(0, 6), SQ(0, 4)));            /* a5 */
    CHECK(play(&g, SQ(7, 0), SQ(7, 2)));            /* Rh3 */
    CHECK((g.castle & 1) == 0);                     /* WK right gone */
    CHECK((g.castle & 2) != 0);

    /* Pinned piece cannot expose the king; check must be answered. */
    empty(&g, 1);
    put(&g, SQ(4, 0), PICCO_CHESS_K);
    put(&g, SQ(4, 1), PICCO_CHESS_N);               /* pinned by rook */
    put(&g, SQ(4, 7), -PICCO_CHESS_R);
    put(&g, SQ(0, 7), -PICCO_CHESS_K);
    CHECK(!has_move(&g, SQ(4, 1), SQ(3, 3)));
    CHECK(!has_move(&g, SQ(4, 1), SQ(5, 3)));
    g.board[SQ(4, 1)] = PICCO_CHESS_R;              /* rook can stay on file */
    CHECK(has_move(&g, SQ(4, 1), SQ(4, 7)));
    CHECK(!has_move(&g, SQ(4, 1), SQ(0, 1)));

    /* Stalemate and insufficient material are draws. */
    empty(&g, 1);
    put(&g, SQ(0, 7), PICCO_CHESS_K);
    put(&g, SQ(1, 5), -PICCO_CHESS_Q);
    put(&g, SQ(2, 6), -PICCO_CHESS_K);
    CHECK(picco_chess_status(&g) == PICCO_CHESS_STALEMATE);
    empty(&g, 1);
    put(&g, SQ(4, 0), PICCO_CHESS_K);
    put(&g, SQ(4, 7), -PICCO_CHESS_K);
    CHECK(picco_chess_status(&g) == PICCO_CHESS_DRAW);
    put(&g, SQ(0, 0), PICCO_CHESS_B);
    CHECK(picco_chess_status(&g) == PICCO_CHESS_DRAW);
    put(&g, SQ(7, 0), PICCO_CHESS_P);
    CHECK(picco_chess_status(&g) == PICCO_CHESS_PLAYING);

    /* Fifty-move and threefold repetition draws. */
    picco_chess_init(&g, 1, 1);
    g.halfmove = 99;
    CHECK(play(&g, SQ(6, 0), SQ(5, 2)));            /* Nf3, half=100 */
    CHECK(picco_chess_status(&g) == PICCO_CHESS_DRAW);
    picco_chess_init(&g, 1, 1);
    for (int i = 0; i < 2; i++) {
        CHECK(play(&g, SQ(6, 0), SQ(5, 2)));
        CHECK(play(&g, SQ(6, 7), SQ(5, 5)));
        CHECK(play(&g, SQ(5, 2), SQ(6, 0)));
        CHECK(play(&g, SQ(5, 5), SQ(6, 7)));
    }
    CHECK(picco_chess_status(&g) == PICCO_CHESS_DRAW);

    /* AI: mate in one found at every difficulty. */
    for (int d = 0; d < 3; d++) {
        empty(&g, -1);
        put(&g, SQ(6, 0), PICCO_CHESS_K);           /* Kg1 boxed by pawns */
        put(&g, SQ(5, 1), PICCO_CHESS_P);
        put(&g, SQ(6, 1), PICCO_CHESS_P);
        put(&g, SQ(7, 1), PICCO_CHESS_P);
        put(&g, SQ(0, 0), -PICCO_CHESS_R);          /* Ra1# next */
        put(&g, SQ(4, 7), -PICCO_CHESS_K);
        g.difficulty = (int8_t)d;
        picco_chess_move_t m;
        CHECK(picco_chess_ai_move(&g, &m));
        CHECK(picco_chess_apply(&g, m.from, m.to, m.promo));
        CHECK(picco_chess_status(&g) == PICCO_CHESS_MATE);
    }
    /* AI wins a hanging queen (medium+). */
    for (int d = 1; d < 3; d++) {
        empty(&g, -1);
        put(&g, SQ(4, 0), PICCO_CHESS_K);
        put(&g, SQ(3, 3), PICCO_CHESS_Q);           /* Qd4 hanging */
        put(&g, SQ(3, 7), -PICCO_CHESS_R);
        put(&g, SQ(0, 7), -PICCO_CHESS_K);
        g.difficulty = (int8_t)d;
        picco_chess_move_t m;
        CHECK(picco_chess_ai_move(&g, &m));
        CHECK(m.to == SQ(3, 3));
    }
    /* AI returns a legal move from the start, bounded nodes. */
    picco_chess_init(&g, 1, 2);
    CHECK(play(&g, SQ(4, 1), SQ(4, 3)));
    picco_chess_move_t m;
    CHECK(picco_chess_ai_move(&g, &m));
    CHECK(has_move(&g, m.from, m.to));
    CHECK(picco_chess_ai_nodes() > 0);
    CHECK(picco_chess_ai_nodes() <= PICCO_CHESS_NODE_CAP + 512);

    /* Captured list + material from the board. */
    picco_chess_init(&g, 1, 1);
    CHECK(play(&g, SQ(4, 1), SQ(4, 3)));
    CHECK(play(&g, SQ(3, 6), SQ(3, 4)));
    CHECK(play(&g, SQ(4, 3), SQ(3, 4)));            /* exd5 */
    int8_t cap[16];
    CHECK(picco_chess_captured(&g, -1, cap) == 1 && cap[0] == PICCO_CHESS_P);
    CHECK(picco_chess_captured(&g, 1, cap) == 0);
    CHECK(picco_chess_material(&g) == 100);

    /* Move notation for the list: e4, exd5, O-O, Qh4#. */
    char buf[16];
    picco_chess_init(&g, 1, 1);
    picco_chess_move_t mm = { SQ(4, 1), SQ(4, 3), 0 };
    picco_chess_notation(&g, mm, buf, sizeof(buf));
    CHECK(strcmp(buf, "e4") == 0);
    CHECK(play(&g, SQ(5, 1), SQ(5, 2)));
    CHECK(play(&g, SQ(4, 6), SQ(4, 4)));
    CHECK(play(&g, SQ(6, 1), SQ(6, 3)));
    mm.from = SQ(3, 7); mm.to = SQ(7, 3); mm.promo = 0;
    picco_chess_notation(&g, mm, buf, sizeof(buf));
    CHECK(strcmp(buf, "Qh4#") == 0);

    /* Save pack/unpack round trip incl. undo history; corruption
     * and truncation rejected. */
    picco_chess_init(&g, -1, 2);                    /* human black, hard */
    CHECK(play(&g, SQ(4, 1), SQ(4, 3)));
    CHECK(play(&g, SQ(4, 6), SQ(4, 4)));
    CHECK(play(&g, SQ(6, 0), SQ(5, 2)));
    uint8_t save[PICCO_CHESS_SAVE_MAX];
    int len = picco_chess_pack(&g, save, sizeof(save));
    CHECK(len > 0 && len <= PICCO_CHESS_SAVE_MAX);
    picco_chess_t g2;
    CHECK(picco_chess_unpack(&g2, save, len));
    CHECK(g2.side == g.side && g2.human == -1 && g2.difficulty == 2);
    CHECK(memcmp(g2.board, g.board, 64) == 0);
    CHECK(g2.hist_n == 3);
    CHECK(picco_chess_undo(&g2));
    CHECK(g2.board[SQ(6, 0)] == PICCO_CHESS_N);
    save[10] ^= 0xFF;
    picco_chess_t g2_before = g2;
    CHECK(!picco_chess_unpack(&g2, save, len));
    CHECK(memcmp(&g2, &g2_before, sizeof(g2)) == 0); /* untouched */
    save[10] ^= 0xFF;
    CHECK(!picco_chess_unpack(&g2, save, len - 1));
    CHECK(!picco_chess_unpack(&g2, save, 4));

    if (fails) printf("%d FAILURES\n", fails);
    else printf("all chess tests passed\n");
    return fails != 0;
}
