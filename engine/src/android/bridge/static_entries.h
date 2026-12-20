/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_STATIC_ENTRIES_H
#define AOTC_STATIC_ENTRIES_H
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/* Both sequences are sorted and unique (ScarletNX library.c:entries).
   Validate against the candidate descriptor, never an older table slot.
   The result is the first missing root or n. */
static size_t checked_roots(const uint64_t* roots, size_t n, uint64_t lo, uint64_t hi,
                            const uint64_t* addresses, const _Atomic GuestFn* functions, size_t count) {
    size_t j = 0;
    for (size_t i = 0; i < n; ++i) {
        uint64_t a = roots[i];
        if (a < lo || a >= hi || (a & 3)) return i;
        while (j < count && addresses[j] < a) ++j;
        if (j == count || addresses[j] != a ||
            !atomic_load_explicit(&functions[j], memory_order_relaxed)) return i;
    }
    return n;
}
#endif
