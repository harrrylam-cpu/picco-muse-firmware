/* Host tests for muse_eink_font_scale.h. Not built into the firmware.
 *   cc -Wall -Wextra -Werror test_picco_font_scale.c -o /tmp/t && /tmp/t
 */
#include <assert.h>
#include <stdio.h>

#include "../../eink/muse_eink_font_scale.h"

int main(void)
{
    /* Identity at the Unifont base size. */
    assert(picco_cjk_scaled_dim(16, 16) == 16);
    assert(picco_cjk_scaled_dim(17, 16) == 17);   /* widest glyph */
    assert(picco_cjk_scaled_offset(-15, 16) == -15);
    assert(picco_cjk_scaled_advance(256, 16) == 16);
    assert(picco_cjk_scaled_advance(128, 16) == 8);   /* half-width */

    /* Reader sizes: Extra large 28, Huge 36, Giant 48. */
    assert(picco_cjk_scaled_advance(256, 28) == 28);
    assert(picco_cjk_scaled_advance(128, 28) == 14);
    assert(picco_cjk_scaled_dim(15, 28) == 26);
    assert(picco_cjk_scaled_dim(17, 48) == 51);
    assert(picco_cjk_scaled_offset(-15, 28) == -26);
    assert(picco_cjk_scaled_offset(4, 28) == 7);

    /* Pixel slot 8: shrinks to fit its line instead of overflowing. */
    assert(picco_cjk_scaled_dim(16, 8) == 8);
    assert(picco_cjk_scaled_advance(256, 8) == 8);
    assert(picco_cjk_scaled_offset(-15, 8) == -8);

    /* Degenerate inputs never divide by zero or vanish. */
    assert(picco_cjk_scaled_dim(0, 28) == 0);
    assert(picco_cjk_scaled_dim(1, 8) == 1);
    assert(picco_cjk_scaled_dim(16, 0) == 16);
    assert(picco_cjk_scaled_advance(0, 28) == 0);   /* combining mark */
    assert(picco_cjk_scaled_offset(0, 28) == 0);

    /* Nearest-neighbour source mapping stays in range, monotonic. */
    for (int dst = 1; dst <= 51; dst++) {
        int prev = 0;
        for (int i = 0; i < dst; i++) {
            int s = picco_cjk_src_index(i, 17, dst);
            assert(s >= prev && s < 17);
            prev = s;
        }
    }
    assert(picco_cjk_src_index(0, 16, 28) == 0);
    assert(picco_cjk_src_index(27, 16, 28) == 15);

    printf("all font scale tests passed\n");
    return 0;
}
