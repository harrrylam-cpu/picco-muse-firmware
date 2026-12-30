/* Host tests: Dash Says, Daily Puzzle, drawing canvas/.pdr format.
 * cc -Wall -Wextra -Werror -I.. test_picco_play.c ../picco_play.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_play.h"

int main(void)
{
    /* Says: level grows, correct taps, wrong ends, cap holds. */
    picco_says_t g;
    picco_says_init(&g, 12345);
    assert(picco_says_next_level(&g) == 3);
    for (int i = 0; i < g.len; i++) {
        int r = picco_says_tap(&g, g.seq[i]);
        assert(r == (i == g.len - 1 ? 2 : 1));
    }
    assert(g.score > 0);
    picco_says_next_level(&g);
    assert(g.len == 4 && g.level == 2);
    int wrong = (g.seq[0] + 1) % PICCO_SAYS_PADS;
    assert(picco_says_tap(&g, wrong) == 0 && g.over);
    assert(picco_says_tap(&g, g.seq[0]) == -1);
    picco_says_init(&g, 999);
    for (int i = 0; i < 80; i++) picco_says_next_level(&g);
    assert(g.len <= PICCO_SAYS_MAX);
    for (int i = 0; i < g.len; i++) assert(g.seq[i] < PICCO_SAYS_PADS);

    /* Puzzle: deterministic, scramble != answer, answer once. */
    for (uint32_t seed = 20261218; seed < 20261218 + 60; seed++) {
        picco_puzzle_t a, b;
        picco_puzzle_make(&a, seed);
        picco_puzzle_make(&b, seed);
        assert(strcmp(a.answer, b.answer) == 0);
        assert(strcmp(a.scrambled, a.answer) != 0);
        assert(strlen(a.scrambled) == strlen(a.answer));
        int hits = 0;
        for (int i = 0; i < PICCO_PUZZLE_CHOICES; i++)
            if (strcmp(a.choices[i], a.answer) == 0) hits++;
        assert(hits == 1);
        assert(picco_puzzle_check(&a, a.answer_pos));
        assert(!picco_puzzle_check(&a, (a.answer_pos + 1) % 4));
    }
    assert(picco_puzzle_word_count() >= 40);
    /* Daily streak credit is first-try only: a wrong guess today
     * (try_day) or an already-solved today earns nothing, practice
     * and an unset clock never count. */
    assert(picco_puzzle_streak_credit(true, 20261219, 20261218, 20261218));
    assert(picco_puzzle_streak_credit(true, 20261219, 0, 0));
    assert(!picco_puzzle_streak_credit(true, 20261219, 0, 20261219));
    assert(!picco_puzzle_streak_credit(true, 20261219, 20261219, 0));
    assert(!picco_puzzle_streak_credit(false, 20261219, 0, 0));
    assert(!picco_puzzle_streak_credit(true, 0, 0, 0));
    /* Decoys hug the answer's length: the scramble's length alone
     * must not give the answer away. */
    for (uint32_t seed = 1; seed < 400; seed++) {
        picco_puzzle_t a;
        picco_puzzle_make(&a, seed * 7919u);
        int alen = (int)strlen(a.answer);
        for (int i = 0; i < PICCO_PUZZLE_CHOICES; i++) {
            int d = (int)strlen(a.choices[i]) - alen;
            assert(d >= -1 && d <= 1);
            for (int k = i + 1; k < PICCO_PUZZLE_CHOICES; k++)
                assert(strcmp(a.choices[i], a.choices[k]) != 0);
        }
    }
    /* Corrupt Says state recovers instead of wedging at 0 of 0. */
    picco_says_init(&g, 42);
    g.level = -10;
    g.len = 0;
    g.pos = 99;
    g.score = -50;
    assert(picco_says_next_level(&g) == 3 && g.level == 1);
    assert(g.pos == 0 && g.score == 0);
    g.seq[0] = 200;                     /* past the pads: 200 % 4 == 0 */
    assert(picco_says_tap(&g, 0) == 1);
    /* Score cap clamps after the +10, never overshoots. */
    picco_says_init(&g, 42);
    picco_says_next_level(&g);
    g.score = 99999995;
    assert(picco_says_tap(&g, g.seq[0]) == 1);
    assert(g.score == 100000000);
    /* Replay hands back this level's points: no farming by
     * tapping two pads, replaying, tapping them again. */
    picco_says_init(&g, 42);
    picco_says_next_level(&g);
    assert(picco_says_tap(&g, g.seq[0]) == 1 && g.score == 10);
    assert(picco_says_tap(&g, g.seq[1]) == 1 && g.score == 20);
    picco_says_replay(&g);
    assert(g.pos == 0 && g.score == 0);
    assert(picco_says_tap(&g, g.seq[0]) == 1 && g.score == 10);
    picco_says_replay(NULL);
    g.level = 2000000000;
    g.len = 999;
    assert(picco_says_next_level(&g) <= PICCO_SAYS_MAX);
    /* Replay after completing a level hands the bonus back too:
     * complete -> replay -> re-complete must net zero, not farm
     * level*5 per cycle. */
    picco_says_init(&g, 42);
    picco_says_next_level(&g);
    for (int i = 0; i < g.len; i++) picco_says_tap(&g, g.seq[i]);
    int done_score = g.score;   /* 3 taps + level-1 bonus */
    assert(done_score == 35);
    picco_says_replay(&g);
    assert(g.pos == 0 && g.score == 0);
    for (int i = 0; i < g.len; i++) picco_says_tap(&g, g.seq[i]);
    assert(g.score == done_score);
    /* Corrupt high level with a short sequence must not jump
     * straight to the cap: level derives from len below the cap. */
    picco_says_init(&g, 42);
    picco_says_next_level(&g);
    for (int i = 0; i < g.len; i++) picco_says_tap(&g, g.seq[i]);
    g.level = 50000;
    assert(picco_says_next_level(&g) == 4 && g.level == 2);
    /* Puzzle: future stamps (clock stepped back) earn no streak
     * credit; yesterday's stamps still do. Corrupt choices must
     * not mark a wrong word correct. */
    assert(picco_puzzle_streak_credit(true, 20261219, 20261218, 0));
    assert(picco_puzzle_streak_credit(true, 20261219, 0, 20261218));
    assert(!picco_puzzle_streak_credit(true, 20261219, 20261220, 0));
    assert(!picco_puzzle_streak_credit(true, 20261219, 0, 20261220));
    assert(!picco_puzzle_streak_credit(true, 20261219, 20261219, 0));
    {
        picco_puzzle_t p;
        picco_puzzle_make(&p, 20261219);
        assert(picco_puzzle_check(&p, p.answer_pos));
        strcpy(p.choices[p.answer_pos], "WRONG");
        assert(!picco_puzzle_check(&p, p.answer_pos));
        memset(p.answer, 'A', sizeof(p.answer));   /* no NUL */
        memset(p.choices[p.answer_pos], 'A',
               sizeof(p.choices[p.answer_pos]));
        assert(!picco_puzzle_check(&p, p.answer_pos));
    }

    /* Drawing: stamp/line/erase/ink, .pdr roundtrip + rejection. */
    static uint8_t bits[PICCO_DRAW_BYTES];
    static uint8_t bits2[PICCO_DRAW_BYTES];
    static uint8_t file[PICCO_DRAW_HEADER + PICCO_DRAW_BYTES];
    picco_draw_clear(bits);
    assert(picco_draw_ink_count(bits) == 0);
    picco_draw_stamp(bits, 100, 100, 3, true);
    assert(picco_draw_get(bits, 100, 100));
    assert(picco_draw_ink_count(bits) > 10);
    picco_draw_line(bits, 0, 0, 439, 519, 1, true);
    assert(picco_draw_get(bits, 220, 260) || picco_draw_get(bits, 219, 259) ||
           picco_draw_get(bits, 221, 261));
    picco_draw_stamp(bits, 100, 100, 3, false);
    assert(!picco_draw_get(bits, 100, 100));
    size_t n = picco_draw_serialize(bits, file, sizeof(file));
    assert(n == sizeof(file));
    assert(memcmp(file, "PDR1", 4) == 0);
    assert(picco_draw_parse(file, n, bits2));
    assert(memcmp(bits, bits2, PICCO_DRAW_BYTES) == 0);
    file[0] = 'X';
    memset(bits2, 0xA5, sizeof(bits2));
    assert(!picco_draw_parse(file, n, bits2));
    assert(bits2[0] == 0xA5);   /* untouched on failure */
    assert(!picco_draw_parse(file, 10, bits2));
    assert(picco_draw_serialize(bits, file, 10) == 0);
    /* Trailing junk (torn/concatenated write) is damage, not a drawing. */
    file[0] = 'P';
    memset(bits2, 0xA5, sizeof(bits2));
    assert(!picco_draw_parse(file, n + 1, bits2));
    assert(bits2[0] == 0xA5);
    /* Gallery names: whole, plain, .pdr only. */
    assert(picco_draw_name_valid("draw-20261219-044600.pdr"));
    assert(picco_draw_name_valid("a.PDR"));
    assert(!picco_draw_name_valid(NULL));
    assert(!picco_draw_name_valid(""));
    assert(!picco_draw_name_valid(".hidden.pdr"));
    assert(!picco_draw_name_valid(".pdr"));
    assert(!picco_draw_name_valid("draw.png"));
    assert(!picco_draw_name_valid("sub/draw.pdr"));
    assert(!picco_draw_name_valid("sub\\draw.pdr"));
    assert(!picco_draw_name_valid("draw\n.pdr"));
    /* FAT-illegal chars and FAT-stripped stem endings: the listed
     * name must be the file that actually opens. */
    assert(!picco_draw_name_valid("draw:1.pdr"));
    assert(!picco_draw_name_valid("draw?.pdr"));
    assert(!picco_draw_name_valid("draw*.pdr"));
    assert(!picco_draw_name_valid("draw .pdr"));
    assert(!picco_draw_name_valid("draw..pdr"));
    assert(!picco_draw_name_valid(" draw.pdr"));
    assert(picco_draw_name_valid("my draw 1.pdr"));
    /* Gallery order, newest first: same-second suffixes are numeric,
     * so -10 is newer than -2 and both are newer than the bare name
     * (plain strcmp put the bare name and -2 ahead of -10). */
    assert(picco_draw_name_cmp("draw-20261220-120000-10.pdr",
                               "draw-20261220-120000-2.pdr") < 0);
    assert(picco_draw_name_cmp("draw-20261220-120000-2.pdr",
                               "draw-20261220-120000.pdr") < 0);
    assert(picco_draw_name_cmp("draw-20261220-120001.pdr",
                               "draw-20261220-120000-999.pdr") < 0);
    assert(picco_draw_name_cmp("draw-20261220-120000.pdr",
                               "draw-20261220-120000.pdr") == 0);
    /* Mixed stamped/hand-named order is transitive: the old
     * numeric-vs-strcmp mix cycled bare < -1x (hand) < -10 < bare,
     * so insertion order decided the gallery. */
    assert(picco_draw_name_cmp("draw-20261220-120000-1x.pdr",
                               "draw-20261220-120000-10.pdr") < 0);
    assert(picco_draw_name_cmp("draw-20261220-120000-10.pdr",
                               "draw-20261220-120000.pdr") < 0);
    assert(picco_draw_name_cmp("draw-20261220-120000-1x.pdr",
                               "draw-20261220-120000.pdr") < 0);
    /* Hand-named files keep the old strcmp-descending order. */
    assert(picco_draw_name_cmp("my draw 1.pdr", "a.PDR") < 0);
    assert(picco_draw_name_cmp("a.PDR", "my draw 1.pdr") > 0);
    assert(picco_draw_name_cmp(NULL, "a.PDR") > 0);
    {
        char long_name[80];
        memset(long_name, 'a', sizeof(long_name));
        memcpy(long_name + 60, ".pdr", 5);   /* 64 chars: one too many */
        assert(!picco_draw_name_valid(long_name));
        memmove(long_name + 59, ".pdr", 5);  /* 63 chars: fits the slot */
        assert(picco_draw_name_valid(long_name));
    }
    /* NULL / wild-coordinate guards */
    picco_says_init(NULL, 1);
    assert(picco_says_next_level(NULL) == 0);
    assert(picco_says_tap(NULL, 0) == -1);
    picco_puzzle_make(NULL, 1);
    assert(!picco_puzzle_check(NULL, 0));
    picco_draw_clear(NULL);
    assert(!picco_draw_get(NULL, 0, 0));
    assert(picco_draw_ink_count(NULL) == 0);
    assert(picco_draw_serialize(NULL, file, sizeof(file)) == 0);
    assert(!picco_draw_parse(NULL, sizeof(file), bits2));
    picco_draw_stamp(bits, 2000000000, -2000000000, 3, true);
    picco_draw_line(bits, -2000000000, 0, 2000000000, 10, 1, true);

    /* Draft persistence: a clean draft is never rewritten on pause
     * (the old dirty flag never cleared, so every pause rewrote the
     * only draft copy through a delete-before-rename window); a
     * failed save/remove stays dirty for retry, success clears. */
    assert(picco_draw_draft_action(false, 100) == PICCO_DRAW_DRAFT_NONE);
    assert(picco_draw_draft_action(false, 0) == PICCO_DRAW_DRAFT_NONE);
    assert(picco_draw_draft_action(true, 100) == PICCO_DRAW_DRAFT_SAVE);
    assert(picco_draw_draft_action(true, 0) == PICCO_DRAW_DRAFT_REMOVE);
    assert(!picco_draw_draft_dirty_after(true, true));
    assert(picco_draw_draft_dirty_after(true, false));
    assert(!picco_draw_draft_dirty_after(false, false));

    /* Draft restore pick: a readable blank canonical (nothing to
     * protect) or a damaged canonical with a good .bak must not
     * latch draft saving off forever — the old open tried .bak
     * only when canonical fopen failed and marked any non-restored
     * draft unknown, so the next unsaved drawing was RAM-only and
     * lost on reboot, and the good .bak was never restored. */
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_INK,
                                 PICCO_DRAW_DRAFT_FILE_INK) ==
           PICCO_DRAW_DRAFT_PICK_CANONICAL);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_BLANK,
                                 PICCO_DRAW_DRAFT_FILE_INK) ==
           PICCO_DRAW_DRAFT_PICK_BAK);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_UNREADABLE,
                                 PICCO_DRAW_DRAFT_FILE_INK) ==
           PICCO_DRAW_DRAFT_PICK_BAK);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_ABSENT,
                                 PICCO_DRAW_DRAFT_FILE_INK) ==
           PICCO_DRAW_DRAFT_PICK_BAK);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_BLANK,
                                 PICCO_DRAW_DRAFT_FILE_ABSENT) ==
           PICCO_DRAW_DRAFT_PICK_NONE);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_ABSENT,
                                 PICCO_DRAW_DRAFT_FILE_BLANK) ==
           PICCO_DRAW_DRAFT_PICK_NONE);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_ABSENT,
                                 PICCO_DRAW_DRAFT_FILE_ABSENT) ==
           PICCO_DRAW_DRAFT_PICK_NONE);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_UNREADABLE,
                                 PICCO_DRAW_DRAFT_FILE_BLANK) ==
           PICCO_DRAW_DRAFT_PICK_UNKNOWN);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_BLANK,
                                 PICCO_DRAW_DRAFT_FILE_UNREADABLE) ==
           PICCO_DRAW_DRAFT_PICK_UNKNOWN);
    assert(picco_draw_draft_pick(PICCO_DRAW_DRAFT_FILE_UNREADABLE,
                                 PICCO_DRAW_DRAFT_FILE_ABSENT) ==
           PICCO_DRAW_DRAFT_PICK_UNKNOWN);

    /* Unreadable canonical + ink .bak: restoring the older .bak
     * must keep unknown protection, or the next pause swap demotes
     * the possibly-intact newer canonical to .bak and installs the
     * older drawing, which then wins every later pick until the
     * newer copy is overwritten. Blank/absent canonical holds
     * nothing to protect; canonical ink wins over an unreadable
     * older .bak. */
    assert(picco_draw_draft_unknown_on_pick(
        PICCO_DRAW_DRAFT_FILE_UNREADABLE, PICCO_DRAW_DRAFT_FILE_INK));
    assert(!picco_draw_draft_unknown_on_pick(
        PICCO_DRAW_DRAFT_FILE_BLANK, PICCO_DRAW_DRAFT_FILE_INK));
    assert(!picco_draw_draft_unknown_on_pick(
        PICCO_DRAW_DRAFT_FILE_ABSENT, PICCO_DRAW_DRAFT_FILE_INK));
    assert(!picco_draw_draft_unknown_on_pick(
        PICCO_DRAW_DRAFT_FILE_INK, PICCO_DRAW_DRAFT_FILE_UNREADABLE));
    assert(picco_draw_draft_unknown_on_pick(
        PICCO_DRAW_DRAFT_FILE_UNREADABLE, PICCO_DRAW_DRAFT_FILE_ABSENT));
    assert(picco_draw_draft_unknown_on_pick(
        PICCO_DRAW_DRAFT_FILE_BLANK, PICCO_DRAW_DRAFT_FILE_UNREADABLE));
    assert(!picco_draw_draft_unknown_on_pick(
        PICCO_DRAW_DRAFT_FILE_INK, PICCO_DRAW_DRAFT_FILE_INK));
    assert(!picco_draw_draft_unknown_on_pick(
        PICCO_DRAW_DRAFT_FILE_ABSENT, PICCO_DRAW_DRAFT_FILE_ABSENT));

    /* Unseen draft: opening the pad with SD unmounted (USB drive
     * on / card out) skips the restore probe; drawing then
     * remounting must not let the next pause overwrite the old
     * never-shown draft. Only a checked probe (or an explicit
     * Save/Clear/Load) clears the guard. */
    assert(picco_draw_draft_unseen(false, true));
    assert(!picco_draw_draft_unseen(false, false));
    assert(!picco_draw_draft_unseen(true, true));
    assert(!picco_draw_draft_unseen(true, false));

    /* Protected draft: a stroke never unprotects it (checked+
     * unknown is the unreadable-probe case; the file may be intact
     * behind a transient read/OOM failure), only explicit
     * Save/Clear/Load resolve it. */
    assert(picco_draw_draft_unknown_after(
        true, PICCO_DRAW_DRAFT_RESOLVE_STROKE));
    assert(!picco_draw_draft_unknown_after(
        true, PICCO_DRAW_DRAFT_RESOLVE_SAVE));
    assert(!picco_draw_draft_unknown_after(
        true, PICCO_DRAW_DRAFT_RESOLVE_CLEAR));
    assert(!picco_draw_draft_unknown_after(
        true, PICCO_DRAW_DRAFT_RESOLVE_LOAD));
    assert(!picco_draw_draft_unknown_after(
        false, PICCO_DRAW_DRAFT_RESOLVE_STROKE));

    printf("picco_play: all tests pass\n");
    return 0;
}
