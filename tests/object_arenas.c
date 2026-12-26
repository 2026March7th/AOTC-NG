/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A two-unit loader forces rollover without allocating gigabytes on CI. */
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t SnxU64;
typedef struct { unsigned units; } SnxLinkInput;
typedef struct { unsigned serial, used, unshared; } SnxCodeLoader;

static unsigned created, freed;
static int reject_runtime;

static SnxCodeLoader* snx_code_loader_new(size_t reserve, char* error, size_t size) {
    assert(reserve == (size_t)1 << 31 && error && size);
    SnxCodeLoader* loader = calloc(1, sizeof *loader);
    assert(loader);
    loader->serial = ++created;
    return loader;
}

static void snx_code_loader_free(SnxCodeLoader* loader) {
    ++freed;
    free(loader);
}

static int snx_code_loader_unshare(SnxCodeLoader* loader, char* error, size_t size) {
    assert(error && size);
    ++loader->unshared;
    return 0;
}

static int snx_code_load(SnxCodeLoader* loader, const SnxLinkInput* runtime, size_t count,
                         const char* const* names, size_t n, SnxU64* result, char* error, size_t size) {
    assert(runtime && count == 1 && !names && !n && !result && error && size && !loader->used);
    return reject_runtime ? -1 : 0;
}

static int snx_code_load_private(SnxCodeLoader* loader, const SnxLinkInput* input, size_t count,
                                 const char* const* names, size_t n, SnxU64* result, char* error, size_t size) {
    assert(count == 1 && n == 1 && !strcmp(*names, "descriptor") && error && size);
    if (!input->units) return -1;
    if (input->units > 2 - loader->used) return -ENOSPC;
    loader->used += input->units;
    *result = loader->serial;
    return 0;
}

#include "android/bridge/object_arenas.h"

static int load(AotcArena** head, unsigned units, SnxU64* address) {
    char error[64];
    SnxLinkInput input = {units}, runtime = {1};
    return aotc_arena_load(head, &runtime, &input, 1, "descriptor", address, error, sizeof error);
}

int main(void) {
    AotcArena* head = NULL;
    SnxU64 address = 0;
    assert(!load(&head, 1, &address) && address == 1);
    assert(!load(&head, 1, &address) && address == 1);
    AotcArena* first = head;
    assert(load(&head, 0, &address) && created == 1); /* bad object */
    assert(load(&head, 3, &address) && created == 2 && freed == 1); /* still too large */
    reject_runtime = 1;
    assert(load(&head, 1, &address) && created == 3 && freed == 2);
    assert(head == first && address == 1);
    reject_runtime = 0;
    assert(!load(&head, 2, &address) && address == 4 && head->previous == first);
    assert(!load(&head, 1, &address) && address == 5 && head->previous->previous == first);
    char error[64];
    assert(!aotc_arenas_unshare(head, error, sizeof error));
    for (AotcArena* a = head; a; a = a->previous) assert(a->loader->unshared == 1);
    assert(first->loader->serial == 1 && first->loader->used == 2);
    aotc_arenas_free(head);
    assert(freed == created);
    return 0;
}
