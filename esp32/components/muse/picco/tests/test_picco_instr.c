/* Host test: picco_instr sleep/wake ring, drain honesty, budgets. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../picco_instr.h"

static picco_instr_event_t ev(int64_t ts, int pct, int kind, int trusted)
{
    picco_instr_event_t e = {0};
    e.ts = ts; e.pct = (int16_t)pct; e.kind = (uint8_t)kind;
    e.trusted = (uint8_t)trusted;
    return e;
}

int main(void)
{
    /* Drain verdict honesty */
    assert(picco_instr_drain_x10(3600, 90, 89, true) == -1);      /* <6h */
    assert(picco_instr_drain_x10(8 * 3600, 90, 88, false) == -1); /* untrusted */
    assert(picco_instr_drain_x10(8 * 3600, -1, 88, true) == -1);
    assert(picco_instr_drain_x10(24 * 3600, 90, 83, true) == 70); /* 7.0%/day */
    assert(picco_instr_drain_x10(12 * 3600, 90, 95, true) == 0);  /* charging */
    assert(picco_instr_drain_x10(6 * 3600, 90, 90, true) == 0);

    /* Overnight interval -> aggregates */
    picco_instr_t st;
    picco_instr_init(&st);
    picco_instr_event_t s = ev(1000000, 90, PICCO_INSTR_SLEEP, 1);
    picco_instr_push(&st, &s);
    picco_instr_event_t w = ev(1000000 + 10 * 3600, 87, PICCO_INSTR_WAKE, 1);
    picco_instr_push(&st, &w);
    assert(st.agg.intervals == 1);
    assert(st.agg.longest_s == 10 * 3600);
    assert(st.agg.longest_from == 90 && st.agg.longest_to == 87);
    assert(st.agg.last_drain_x10 == 72); /* 3% / 10h = 7.2%/day */
    assert(st.agg.worst_drain_x10 == 72);
    assert(st.agg.total_sleep_s == 10 * 3600);

    /* Short cycle: raw only, verdict untouched */
    s = ev(2000000, 87, PICCO_INSTR_SLEEP, 1);
    picco_instr_push(&st, &s);
    w = ev(2000000 + 1800, 87, PICCO_INSTR_WAKE, 1);
    picco_instr_push(&st, &w);
    assert(st.agg.last_drain_x10 == 72);
    assert(st.agg.last_interval_s == 1800);

    /* Untrusted clock: no interval counted */
    s = ev(3000000, 80, PICCO_INSTR_SLEEP, 0);
    picco_instr_push(&st, &s);
    w = ev(3000000 + 20 * 3600, 50, PICCO_INSTR_WAKE, 1);
    picco_instr_push(&st, &w);
    assert(st.agg.intervals == 2); /* overnight + short trusted */
    assert(st.agg.worst_drain_x10 == 72);

    /* Reboot without sleeping (crash/OTA/manual): wake is recorded
     * every boot, but must not re-pair the already-paired sleep --
     * that would double-count the interval and stretch it over
     * awake time, fabricating a drain verdict. */
    picco_instr_t st3;
    picco_instr_init(&st3);
    s = ev(5000000, 90, PICCO_INSTR_SLEEP, 1);
    picco_instr_push(&st3, &s);
    w = ev(5000000 + 3600, 90, PICCO_INSTR_WAKE, 1);   /* 1 h sleep */
    picco_instr_push(&st3, &w);
    w = ev(5000000 + 10 * 3600, 80, PICCO_INSTR_WAKE, 1); /* reboot */
    picco_instr_push(&st3, &w);
    assert(st3.agg.intervals == 1);
    assert(st3.agg.total_sleep_s == 3600);
    assert(st3.agg.longest_s == 3600);
    assert(st3.agg.last_drain_x10 == -1);  /* no verdict from awake time */
    assert(st3.agg.last_interval_s == 3600);
    /* A later real sleep still pairs normally. */
    s = ev(5100000, 80, PICCO_INSTR_SLEEP, 1);
    picco_instr_push(&st3, &s);
    w = ev(5100000 + 8 * 3600, 78, PICCO_INSTR_WAKE, 1);
    picco_instr_push(&st3, &w);
    assert(st3.agg.intervals == 2);
    assert(st3.agg.last_drain_x10 == 60); /* 2% / 8h = 6.0%/day */

    /* Ring eviction cannot erase aggregates */
    for (int i = 0; i < 200; i++) {
        s = ev(4000000 + i * 100, 80, PICCO_INSTR_SLEEP, 1);
        picco_instr_push(&st, &s);
        w = ev(4000000 + i * 100 + 50, 80, PICCO_INSTR_WAKE, 1);
        picco_instr_push(&st, &w);
    }
    assert(st.count == PICCO_INSTR_EVENTS);
    assert(st.agg.longest_s == 10 * 3600);
    assert(st.agg.worst_drain_x10 == 72);

    /* Serialize/parse round-trip, no double-count on load */
    char buf[8192];
    int n = picco_instr_serialize(&st, buf, sizeof(buf));
    assert(n > 0);
    picco_instr_t st2;
    picco_instr_parse(&st2, buf);
    assert(st2.count == st.count);
    assert(st2.agg.longest_s == st.agg.longest_s);
    assert(st2.agg.worst_drain_x10 == 72);
    assert(st2.agg.intervals == st.agg.intervals);
    assert(st2.agg.total_sleep_s == st.agg.total_sleep_s);

    /* Torn/junk input tolerated */
    picco_instr_parse(&st2, "garbage\nagg 36000 90 87 36000 72 72 1800 87 87 2\nev xx\nev 123 50 0 1 0 0 5");
    assert(st2.agg.worst_drain_x10 == 72);
    assert(st2.count == 1);
    picco_instr_parse(&st2, NULL);
    assert(st2.count == 0 && st2.agg.last_drain_x10 == -1);

    /* Drain line wording */
    char line[128];
    picco_instr_drain_line(&st.agg, line, sizeof(line));
    assert(strstr(line, "7.2%/day") != NULL);
    picco_instr_t fresh; picco_instr_init(&fresh);
    picco_instr_drain_line(&fresh.agg, line, sizeof(line));
    assert(strstr(line, "no interval") != NULL);

    /* Budgets: cover cap 48K (named trim) holds 18 thumbs of 2688B, render fits */
    assert(picco_thumb_max_count(2688) == 18);
    assert(picco_thumb_max_count(2688) * 2688 <= (int)PICCO_CACHE_COVER_CAP);
    assert(PICCO_CACHE_COVER_CAP <= PICCO_CACHE_TOTAL_CAP);
    assert(PICCO_RENDER_BITMAP == 48000);
    assert(PICCO_RENDER_BITMAP < PICCO_RENDER_BUDGET);
    assert(picco_thumb_max_count(0) == 0);
    /* Margin policy: census peak 520,224 - flow 13,168 - apps 7,776
     * = 499,280 <= target; hard ceiling is the 512K cap. */
    assert(520224u - 13168u - 7776u <= PICCO_RETAINED_PEAK_TARGET);
    assert(PICCO_RETAINED_PEAK_TARGET < PICCO_RETAINED_PEAK_HARD);
    assert(PICCO_RETAINED_PEAK_HARD == PICCO_CACHE_TOTAL_CAP);

    printf("test_picco_instr OK\n");
    return 0;
}
