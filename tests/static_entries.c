/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../engine/src/android/bridge/function_name.h"
typedef void (*GuestFn)(void);
#include "../engine/src/android/bridge/static_entries.h"

static void dummy(void) {}

static void check_name(uint64_t n) {
    char reference[19], result[19];
    snprintf(reference, sizeof reference, "F_%llX", (unsigned long long)n);
    aotc_function_name(result, n);
    assert(!strcmp(result, reference));
}

int main(void) {
    check_name(0);
    check_name(UINT64_MAX);
    for (unsigned i = 0; i < 64; ++i) {
        check_name(UINT64_C(1) << i);
        check_name((UINT64_C(1) << i) - 1);
    }
    for (uint64_t i = 0; i < 10000; ++i) check_name(i * UINT64_C(0x9e3779b97f4a7c15));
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
