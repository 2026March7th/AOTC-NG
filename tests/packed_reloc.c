/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "../engine/src/android/bridge/packed_reloc.h"
#include <assert.h>
#include <stdio.h>

static bool record(void* context, uint64_t offset, uint64_t info, int64_t addend) {
    unsigned* count = context;
    static const int expected[] = {-3, -3, 1, 0};
    assert(*count < 4 && offset == (*count + 1) * 8 && info == 17 && addend == expected[*count]);
    ++*count;
    return true;
}

static bool stop(void* context, uint64_t offset, uint64_t info, int64_t addend) {
    record(context, offset, info, addend);
    return false;
}

int main(void) {
    /* A grouped pair, one ungrouped addend, then a no-addend group. */
    const unsigned char stream[] = {'A','P','S','2', 4,0, 2,15,8,17,0x7d, 1,8,8,17,4, 1,0,8,17};
    unsigned count = 0;
    assert(aps_relocations(stream, sizeof stream, 4, record, &count) && count == 4);
    for (size_t n = 0; n < sizeof stream; ++n) {
        count = 0;
        assert(!aps_relocations(stream, n, 4, record, &count) && count < 4);
    }
    count = 0;
    assert(!aps_relocations(stream, sizeof stream, 3, record, &count) && count == 0);
    assert(!aps_relocations(stream, sizeof stream, 4, stop, &count) && count == 1);
    unsigned char edge[10];
    memset(edge, 0x80, sizeof edge);
    for (unsigned last = 0; last < 256; ++last) {
        edge[9] = last;
        ApsReader s = {edge, edge + sizeof edge, false};
        uint64_t value = aps_read(&s);
        if (last == 0) assert(!s.failed && !value);
        else if (last == 127) assert(!s.failed && value == (UINT64_C(1) << 63));
        else assert(s.failed);
    }
    puts("PASS: APS2 exact bounds, grouped deltas, cancellation and signed limits");
}
