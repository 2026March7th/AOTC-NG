/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "android/bridge/gles2_copy.h"
#include <assert.h>
#include <limits.h>

int main(void) {
    assert(copy_extent(0, 0) == 0 && copy_extent(1, 5) == 1);
    assert(copy_extent(65, 2) == 16 && copy_extent(32, 32) == 1);
    assert(copy_fits(5, 3, 8) && !copy_fits(6, 3, 8));
    assert(!copy_fits(-1, 1, 12) && !copy_fits(4, 0, 12));
    assert(!copy_fits(INT_MAX, 1, 16) && !copy_fits(1, INT_MAX, INT_MAX));
    assert(copy_fits(INT_MAX - 1, 1, INT_MAX));

    const int offsets[] = {INT_MIN, -100, -9, -8, -4, -1, 0, 1, 7, 8, 9, INT_MAX - 1, INT_MAX};
    for (unsigned i = 0; i < sizeof offsets / sizeof *offsets; i++) {
        for (int width = 1; width <= 16; width++) {
            int src = offsets[i], dst = INT_MAX - width, size = width;
            int first = -1, count = 0;
            for (int p = 0; p < width; p++) {
                int64_t at = (int64_t)src + p;
                if (at >= 0 && at < 8) {
                    if (!count) first = p;
                    count++;
                }
            }
            assert(clip_copy_axis(&src, &dst, &size, 8) == (count != 0));
            if (!count) continue;
            assert(src == offsets[i] + first && dst == INT_MAX - width + first);
            assert(size == count && copy_fits(src, size, 8) && copy_fits(dst, size, INT_MAX));
        }
    }
    return 0;
}
