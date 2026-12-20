/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#define aotc_logf(...) ((void)0)
typedef void (*GuestFn)(void);
typedef struct {
    uint64_t* addresses;
    _Atomic GuestFn* functions;
    size_t count;
    const void* sources;
    size_t source_count;
} Module;
typedef struct { uint64_t base; } CodeRange;
static int profile;
static _Atomic uint64_t trace_base;
#include "../engine/src/android/bridge/source_map.inc"

static void dummy(void) {}

int main(void) {
    uint64_t entries[] = {0x1000, 0x1020};
    _Atomic GuestFn funcs[] = {NULL, dummy};
    Module m = {.addresses = entries, .functions = funcs, .count = 2};
    CodeRange range = {0x1000};
    trace_base = range.base;
    source_begin(&range);
    assert(!aotc_mapping && !staging);
    profile = 1;
    source_begin(&range);
    assert(aotc_mapping && staging);
    aotc_source_range(0x1000, 0x1010, 0, 5);
    aotc_source_range(0x1010, 0x1014, 0, 5);
    aotc_source_range(0x1020, 0x1020, 0, 0);
    aotc_source_range(0x1020, 0x1024, 0, 5);
    aotc_source_range(0x1020, 0x1028, 5, 9);
    aotc_source_range(0x1020, 0x102c, 7, 10);
    source_finish(&m);
    assert(!aotc_mapping && !staging && m.source_count == 3);
    uintptr_t host = (uintptr_t)dummy;
    assert(!source_at(&m, host - 1));
    assert(source_at(&m, host) == 0x1024);
    assert(source_at(&m, host + 4) == 0x1024);
    assert(source_at(&m, host + 5) == 0x1028);
    assert(!source_at(&m, host + 7));
    assert(source_at(&m, host + 9) == 0x102c);
    assert(!source_at(&m, host + 10));
    free((void*)m.sources);
    source_begin(&range);
    source_finish(NULL);
    assert(!aotc_mapping && !staging);
    return 0;
}
