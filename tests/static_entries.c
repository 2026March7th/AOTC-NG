/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
typedef void (*GuestFn)(void);
#include "../engine/src/android/bridge/static_entries.h"

static void dummy(void) {}

int main(void) {
    const uint64_t addresses[] = {4, 12, 16, 32};
    _Atomic GuestFn table[] = {dummy, dummy, dummy, dummy};
    const uint64_t valid[] = {4, 16, 32};
    const uint64_t gap[] = {4, 8, 16};
    const uint64_t unaligned[] = {5};
    assert(checked_roots(NULL, 0, 4, 36, NULL, NULL, 0) == 0);
    assert(checked_roots(valid, 3, 4, 36, addresses, table, 4) == 3);
    assert(checked_roots(gap, 3, 4, 36, addresses, table, 4) == 1);
    assert(checked_roots(valid, 3, 4, 32, addresses, table, 4) == 2);
    assert(checked_roots(valid, 3, 4, 36, addresses, table, 3) == 2);
    assert(checked_roots(unaligned, 1, 4, 36, addresses, table, 4) == 0);
    assert(checked_roots(valid, 3, 4, 36, NULL, NULL, 0) == 0);
    atomic_store(&table[2], NULL);
    assert(checked_roots(valid, 3, 4, 36, addresses, table, 4) == 1);
    return 0;
}
