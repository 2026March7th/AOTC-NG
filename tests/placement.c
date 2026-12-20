/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "../engine/src/android/bridge/placement.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    Placement p = {0};
    size_t n = 2 * sizeof(PlacementHint);
    assert(!placement_hint(&p.hints[0], "/tmp/libbad.so", 4096, 4096));
    assert(placement_hint(&p.hints[0], "libone.so", 4096, 4096));
    assert(placement_hint(&p.hints[1], "libtwo.so", 8192, 65536));
    assert(placement_plan(&p, n, 4096, 73728) == 73728);
    assert(!placement_take(&p, "libtwo.so", 4096, 65536));
    assert(!placement_take(&p, "libtwo.so", 8192, 4096));
    assert(placement_take(&p, "libtwo.so", 8192, 65536) == 65536);
    assert(placement_take(&p, "libone.so", 4096, 4096) == 4096);
    assert(!placement_take(&p, "libone.so", 4096, 4096));
    assert(placement_plan(&p, n - 1, 4096, UINT64_MAX) == 4096 && !p.count);
    assert(placement_plan(&p, n, 4096, 73727) == 4096 && !p.count);
    assert(placement_plan(&p, n, UINT64_MAX - 1, UINT64_MAX) == UINT64_MAX - 1 && !p.count);
    p.hints[1].align = 123;
    assert(placement_plan(&p, n, 4096, UINT64_MAX) == 4096 && !p.count);
    p.hints[1].align = 4096;
    p.hints[1].size = UINT64_MAX - 4095;
    assert(placement_plan(&p, n, 4096, UINT64_MAX) == 4096 && !p.count);
    p.hints[1].size = 4096;
    memset(p.hints[1].name, 'x', sizeof p.hints[1].name);
    assert(placement_plan(&p, n, 4096, UINT64_MAX) == 4096 && !p.count);
    puts("PASS: reordered library slots, address bounds and malformed placement files");
}
