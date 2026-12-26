/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_FUNCTION_RUNS_H
#define AOTC_FUNCTION_RUNS_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* Each sorted ARM64 entry still has its own PC. Adjacent entries often
   dispatch to the same host function, which selects a block using that PC.
   Store one relocation per run in the read-only object. A zero run count
   selects the original pointer table, including for tiny recovery units. */
typedef struct {
    GuestFn function;
    uint64_t end; /* exclusive index in the address table */
} AotcFunctionRun;

static inline uint32_t aotc_run_count(const size_t* ids, size_t count) {
    size_t runs = 0;
    for (size_t i = 0; i < count; ++i)
        if (!i || ids[i] != ids[i - 1]) ++runs;
    return runs && runs <= UINT32_MAX && runs <= count / 2 ? (uint32_t)runs : 0;
}

static inline void aotc_run_bounds(AotcFunctionRun* out, const size_t* ids, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (i + 1 == count || ids[i] != ids[i + 1])
            *out++ = (AotcFunctionRun){NULL, i + 1};
}

/* The loader owns the expanded array. Never write into RELRO or publish
   partially decoded entries. The bridge validates roots before dispatch. */
static inline _Atomic GuestFn* aotc_expand_runs(const AotcFunctionRun* runs, size_t n, size_t count) {
    if (!runs || !n || n > count / 2 || count > SIZE_MAX / sizeof(_Atomic GuestFn)) return NULL;
    _Atomic GuestFn* table = malloc(count * sizeof *table);
    if (!table) return NULL;
    size_t first = 0;
    for (size_t i = 0; i < n; ++i) {
        AotcFunctionRun run = runs[i];
        if (!run.function || run.end <= first || run.end > count) break;
        while (first < run.end) atomic_init(&table[first++], run.function);
        if (i + 1 == n && first == count) return table;
    }
    free(table);
    return NULL;
}
#endif
