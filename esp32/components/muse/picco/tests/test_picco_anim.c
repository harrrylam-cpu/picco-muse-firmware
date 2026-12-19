/* Host test: cc -I.. test_picco_anim.c ../picco_anim.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "picco_anim.h"

int main(void)
{
    assert(picco_anim_pack_name_ok("hero"));
    assert(picco_anim_pack_name_ok("dash wave 2"));
    assert(!picco_anim_pack_name_ok(""));
    assert(!picco_anim_pack_name_ok(".hidden"));
    assert(!picco_anim_pack_name_ok(".."));
    assert(!picco_anim_pack_name_ok("a/b"));
    assert(!picco_anim_pack_name_ok("a\\b"));
    char long_name[40];
    memset(long_name, 'x', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = 0;
    assert(!picco_anim_pack_name_ok(long_name));

    assert(picco_anim_frame_number("000.png") == 0);
    assert(picco_anim_frame_number("007.png") == 7);
    assert(picco_anim_frame_number("12.PNG") == 12);
    assert(picco_anim_frame_number("frame1.png") == -1);
    assert(picco_anim_frame_number("001.jpg") == -1);
    assert(picco_anim_frame_number(".png") == -1);
    assert(picco_anim_frame_number(NULL) == -1);

    int frames[8], count = 0;
    assert(picco_anim_frames_insert(frames, &count, 8, 5));
    assert(picco_anim_frames_insert(frames, &count, 8, 1));
    assert(picco_anim_frames_insert(frames, &count, 8, 3));
    assert(!picco_anim_frames_insert(frames, &count, 8, 3));   /* dupe */
    assert(count == 3 && frames[0] == 1 && frames[1] == 3 && frames[2] == 5);

    picco_anim_cfg_t cfg = picco_anim_parse_cfg("fps=4\nloop=pingpong\n");
    assert(cfg.fps == 4 && cfg.loop == PICCO_ANIM_PINGPONG);
    cfg = picco_anim_parse_cfg("fps=99\r\nloop=once\r\njunk=1\n");
    assert(cfg.fps == 8 && cfg.loop == PICCO_ANIM_ONCE);
    cfg = picco_anim_parse_cfg(NULL);
    assert(cfg.fps == 2 && cfg.loop == PICCO_ANIM_LOOP);
    assert(picco_anim_frame_ms(&cfg) == 500);

    cfg = (picco_anim_cfg_t){2, PICCO_ANIM_LOOP};
    assert(picco_anim_frame_at(4, &cfg, 0) == 0);
    assert(picco_anim_frame_at(4, &cfg, 499) == 0);
    assert(picco_anim_frame_at(4, &cfg, 500) == 1);
    assert(picco_anim_frame_at(4, &cfg, 2000) == 0);          /* wraps */
    assert(picco_anim_frame_at(0, &cfg, 0) == -1);
    assert(picco_anim_frame_at(1, &cfg, 99999) == 0);

    cfg.loop = PICCO_ANIM_PINGPONG;
    int seq[8];
    for (int i = 0; i < 8; i++) seq[i] = picco_anim_frame_at(4, &cfg, (uint32_t)i * 500);
    assert(seq[0] == 0 && seq[3] == 3 && seq[4] == 2 && seq[6] == 0 && seq[7] == 1);

    cfg.loop = PICCO_ANIM_ONCE;
    assert(picco_anim_frame_at(4, &cfg, 99999) == 3);         /* holds last */

    assert(picco_anim_idle_pose(0) == 0);
    assert(picco_anim_idle_pose(1) == 1);
    assert(picco_anim_idle_pose(8) == 0);
    assert(picco_anim_idle_pose(15) == 1);

    picco_tile3d_t big = picco_tile3d_plan(107, 108, false);
    picco_tile3d_t pressed = picco_tile3d_plan(107, 108, true);
    assert(big.shadow_dy > pressed.shadow_dy && big.bevel >= 2);
    picco_tile3d_t small = picco_tile3d_plan(40, 40, false);
    assert(small.shadow_dx < big.shadow_dx);

    /* earliest frames win when full, whatever readdir order */
    int f2[3], c2 = 0;
    picco_anim_frames_insert(f2, &c2, 3, 9);
    picco_anim_frames_insert(f2, &c2, 3, 7);
    picco_anim_frames_insert(f2, &c2, 3, 8);
    assert(picco_anim_frames_insert(f2, &c2, 3, 1));
    assert(c2 == 3 && f2[0] == 1 && f2[1] == 7 && f2[2] == 8);
    assert(!picco_anim_frames_insert(f2, &c2, 3, 20));
    assert(!picco_anim_pack_name_ok("pack."));
    assert(!picco_anim_pack_name_ok("pack "));
    cfg = picco_anim_parse_cfg("  fps=abc\nloop=pingpong\t\n");
    assert(cfg.fps == 2 && cfg.loop == PICCO_ANIM_PINGPONG);

    /* duplicate insert when full must not evict the largest */
    assert(!picco_anim_frames_insert(f2, &c2, 3, 7));
    assert(c2 == 3 && f2[2] == 8);
    cfg = picco_anim_parse_cfg("loop=once\nloop=garbage\n");
    assert(cfg.loop == PICCO_ANIM_ONCE);

    /* fps overflow/junk: no atoi UB, bad value keeps default */
    cfg = picco_anim_parse_cfg("fps=999999999999999999999\n");
    assert(cfg.fps == 8);
    cfg = picco_anim_parse_cfg("fps=3junk\n");
    assert(cfg.fps == 2);
    cfg = picco_anim_parse_cfg("fps=\n");
    assert(cfg.fps == 2);
    /* corrupt count must not read/write past cap */
    {
        int f3[3] = {1, 2, 3}, c3 = 99;
        assert(!picco_anim_frames_insert(f3, &c3, 3, 0));
        c3 = -1;
        assert(!picco_anim_frames_insert(f3, &c3, 3, 0));
    }
    cfg = (picco_anim_cfg_t){2, PICCO_ANIM_PINGPONG};
    assert(picco_anim_frame_at(2000000000, &cfg, 0) == 0);
    picco_tile3d_t zero = picco_tile3d_plan(0, -5, false);
    assert(zero.shadow_dx == 0 && zero.inner_inset == 0);

    puts("picco_anim OK");
    return 0;
}
