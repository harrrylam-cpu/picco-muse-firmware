#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_court.h"

static void collect_all(picco_court_t *g)
{
    for (int s = 0; s < PICCO_CT_SCENES; s++) {
        assert(picco_court_scene(g, s));
        for (int h = 0; h < PICCO_CT_HOTSPOTS; h++)
            assert(picco_court_hotspot(g, h));
    }
    assert(picco_court_scene(g, PICCO_CT_TALK));
    for (int t = 0; t < PICCO_CT_TOPICS; t++)
        assert(picco_court_talk(g, t));
}

static void solve_case(picco_court_t *g, int idx)
{
    assert(picco_court_start(g, idx));
    assert(g->phase == PICCO_CT_INTRO);
    assert(picco_court_begin(g));
    assert(g->phase == PICCO_CT_INVEST);
    assert(!picco_court_can_court(g));
    assert(!picco_court_to_court(g));
    collect_all(g);
    assert(picco_court_can_court(g));
    assert(picco_court_to_court(g));
    assert(g->phase == PICCO_CT_COURT);
    const picco_ct_case_t *c = &PICCO_CT_CASES[idx];
    for (int stage = 0; stage < PICCO_CT_STAGES; stage++) {
        assert(g->stage == stage);
        /* press every statement: never penalised */
        for (int s = 0; s < PICCO_CT_STMTS; s++) {
            assert(picco_court_statement(g, s));
            assert(picco_court_press(g));
        }
        /* pressing never costs health */
        assert(g->health == PICCO_CT_HEALTH - 2 * stage);
        /* wrong evidence on the right statement: penalty */
        int wrong = (c->contra_ev[stage] + 1) % PICCO_CT_EVIDENCE;
        assert(picco_court_statement(g, c->contra_stmt[stage]));
        int hp = g->health;
        assert(!picco_court_present(g, wrong));
        assert(g->health == hp - 1);
        /* right evidence, wrong statement: penalty */
        int other = (c->contra_stmt[stage] + 1) % PICCO_CT_STMTS;
        assert(picco_court_statement(g, other));
        assert(!picco_court_present(g, c->contra_ev[stage]));
        assert(g->health == hp - 2);
        /* the contradiction */
        assert(picco_court_statement(g, c->contra_stmt[stage]));
        assert(picco_court_present(g, c->contra_ev[stage]));
    }
    assert(g->phase == PICCO_CT_VERDICT);
    assert(g->solved_mask & (1u << idx));
}

int main(void)
{
    /* Content sanity: every case fully written, contradictions
     * reference collectable evidence, gate is satisfiable. */
    for (int i = 0; i < PICCO_CT_CASES_N; i++) {
        const picco_ct_case_t *c = &PICCO_CT_CASES[i];
        assert(c->title[0] && c->client[0] && c->charge[0]);
        assert(c->intro[0][0] && c->intro[1][0]);
        assert(c->verdict[0][0] && c->verdict[1][0]);
        for (int s = 0; s < PICCO_CT_SCENES; s++) {
            assert(c->scene_name[s][0] && c->scene_desc[s][0][0]);
            for (int h = 0; h < PICCO_CT_HOTSPOTS; h++) {
                int ev = s * PICCO_CT_HOTSPOTS + h;
                assert(c->hotspot[s][h][0]);
                assert(c->ev_name[ev][0] && c->ev_desc[ev][0]);
                assert(c->hot_text[s][h][0]);
            }
        }
        assert(c->witness[0]);
        for (int t = 0; t < PICCO_CT_TOPICS; t++) {
            assert(c->topic[t][0] && c->topic_text[t][0]);
        }
        for (int st = 0; st < PICCO_CT_STAGES; st++) {
            assert(c->contra_stmt[st] < PICCO_CT_STMTS);
            assert(c->contra_ev[st] < PICCO_CT_EVIDENCE);
            /* contradiction evidence must be required, so the
             * player always holds it in court */
            assert(c->req_ev_mask & (1u << c->contra_ev[st]));
            assert(c->break_text[st][0]);
            for (int s = 0; s < PICCO_CT_STMTS; s++) {
                assert(c->stmt[st][s][0]);
                assert(c->press[st][s][0]);
            }
        }
        assert(c->req_ev_mask != 0);
        assert(c->req_talk_mask != 0);
    }

    picco_court_t g;
    picco_court_init(&g);
    assert(g.phase == PICCO_CT_MENU);
    assert(g.solved_mask == 0);
    /* locked cases refuse */
    assert(!picco_court_start(&g, 1));
    assert(!picco_court_start(&g, 2));
    assert(!picco_court_start(&g, -1));
    assert(!picco_court_start(&g, PICCO_CT_CASES_N));

    solve_case(&g, 0);
    assert(g.solved_mask == 1);
    /* next case unlocked, third still locked */
    assert(!picco_court_start(&g, 2));
    /* menu keeps progress */
    assert(picco_court_menu(&g));
    assert(g.phase == PICCO_CT_MENU);
    assert(g.solved_mask == 1);

    solve_case(&g, 1);
    solve_case(&g, 2);
    assert(g.solved_mask == 0x7);
    assert(g.wins == 3);

    /* Evidence gating detail: required talk alone is not enough,
     * required evidence alone is not enough. */
    picco_court_init(&g);
    assert(picco_court_start(&g, 0));
    assert(picco_court_begin(&g));
    const picco_ct_case_t *c0 = &PICCO_CT_CASES[0];
    assert(picco_court_scene(&g, PICCO_CT_TALK));
    for (int t = 0; t < PICCO_CT_TOPICS; t++)
        assert(picco_court_talk(&g, t));
    assert(!picco_court_can_court(&g));
    /* collect only non-required evidence if any exist */
    for (int s = 0; s < PICCO_CT_SCENES; s++) {
        assert(picco_court_scene(&g, s));
        for (int h = 0; h < PICCO_CT_HOTSPOTS; h++) {
            int ev = s * PICCO_CT_HOTSPOTS + h;
            if (!(c0->req_ev_mask & (1u << ev)))
                assert(picco_court_hotspot(&g, h));
        }
    }
    assert(!picco_court_can_court(&g));
    assert(picco_court_missing(&g) > 0);
    collect_all(&g);
    assert(picco_court_missing(&g) == 0);
    assert(picco_court_can_court(&g));

    /* Re-tapping a hotspot/talk is harmless, no double count. */
    uint8_t ev_before = g.ev_mask;
    assert(picco_court_scene(&g, 0));
    assert(picco_court_hotspot(&g, 0));
    assert(g.ev_mask == ev_before);

    /* Health out: court restarts the stage, health refilled,
     * evidence and stage kept. */
    assert(picco_court_to_court(&g));
    int wrong = (c0->contra_ev[0] + 1) % PICCO_CT_EVIDENCE;
    for (int i = 0; i < PICCO_CT_HEALTH; i++)
        assert(!picco_court_present(&g, wrong));
    assert(g.phase == PICCO_CT_COURT);
    assert(g.stage == 0);
    assert(g.health == PICCO_CT_HEALTH);
    assert(g.retries == 1);
    assert(g.ev_mask == ev_before);

    /* Presenting uncollected evidence refuses without penalty.
     * (Fresh case: collect gate only via collect_all, so instead
     * verify out-of-range refuses.) */
    int hp = g.health;
    assert(!picco_court_present(&g, -1));
    assert(!picco_court_present(&g, PICCO_CT_EVIDENCE));
    assert(g.health == hp);

    /* Save roundtrip mid-court + corruption rejection. */
    assert(picco_court_statement(&g, 2));
    assert(picco_court_press(&g));
    uint8_t buf[PICCO_CT_SAVE_MAX];
    int len = picco_court_pack(&g, buf, sizeof(buf));
    assert(len > 0 && len <= PICCO_CT_SAVE_MAX);
    picco_court_t g2;
    memset(&g2, 0, sizeof(g2));
    assert(picco_court_unpack(&g2, buf, len));
    assert(g2.phase == g.phase && g2.case_idx == g.case_idx);
    assert(g2.ev_mask == g.ev_mask && g2.talk_mask == g.talk_mask);
    assert(g2.stage == g.stage && g2.stmt == g.stmt);
    assert(g2.health == g.health && g2.solved_mask == g.solved_mask);
    assert(g2.retries == g.retries);
    buf[len / 2] ^= 0xFF;
    assert(!picco_court_unpack(&g2, buf, len));
    assert(!picco_court_unpack(&g2, buf, len - 1));
    assert(!picco_court_unpack(&g2, buf, 0));

    /* Determinism: same actions, same state. */
    picco_court_t a, b;
    picco_court_init(&a);
    picco_court_init(&b);
    solve_case(&a, 0);
    solve_case(&b, 0);
    assert(a.solved_mask == b.solved_mask && a.wins == b.wins);
    assert(a.health == b.health && a.penalties == b.penalties);

    printf("all court tests passed\n");
    return 0;
}
