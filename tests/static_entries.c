/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../engine/src/android/bridge/function_name.h"
typedef void (*GuestFn)(void);
#include "../engine/src/android/bridge/function_runs.h"
#include "../engine/src/android/bridge/static_entries.h"

static void dummy(void) {}
static void other(void) {}

static void check_runs(void) {
    const size_t ids[] = {0, 0, 1, 0, 0, 0};
    const size_t distinct[] = {1, 2, 3};
    assert(!aotc_run_count(NULL, 0));
    assert(!aotc_run_count(distinct, 3));
    assert(aotc_run_count(ids, 6) == 3);
    AotcFunctionRun runs[3];
    aotc_run_bounds(runs, ids, 6);
    assert(runs[0].end == 2 && runs[1].end == 3 && runs[2].end == 6);
    assert(!aotc_expand_runs(runs, 3, 6));
    runs[0].function = runs[2].function = dummy;
    runs[1].function = other;
    _Atomic GuestFn* fn = aotc_expand_runs(runs, 3, 6);
    assert(fn);
    for (size_t i = 0; i < 6; ++i) assert(atomic_load(&fn[i]) == (ids[i] ? other : dummy));
    free(fn);
    assert(!aotc_expand_runs(runs, 3, SIZE_MAX));
    assert(!aotc_expand_runs(runs, 3, 7));
    assert(!aotc_expand_runs(runs, 2, 6));
    runs[1].end = runs[0].end;
    assert(!aotc_expand_runs(runs, 3, 6));
    runs[1].end = 7;
    assert(!aotc_expand_runs(runs, 3, 6));
    runs[0].end = 6;
    assert(!aotc_expand_runs(runs, 3, 6));
}

static void check_name(uint64_t n) {
    char reference[19], result[19];
    snprintf(reference, sizeof reference, "F_%llX", (unsigned long long)n);
    aotc_function_name(result, n);
    assert(!strcmp(result, reference));
}

int main(void) {
    check_runs();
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
