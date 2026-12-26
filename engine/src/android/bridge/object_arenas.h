/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_OBJECT_ARENAS_H
#define AOTC_OBJECT_ARENAS_H
/* Included after ScarletNX's code_loader.h. All mutations are serialized
   by the compiler lock. Each module is privately linked against the runtime
   in its own arena. Cross-module calls use the guest dispatch table. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct AotcArena {
    SnxCodeLoader* loader;
    struct AotcArena* previous;
} AotcArena;

static void aotc_arenas_free(AotcArena* arena) {
    while (arena) {
        AotcArena* previous = arena->previous;
        snx_code_loader_free(arena->loader);
        free(arena);
        arena = previous;
    }
}

static int aotc_arenas_unshare(AotcArena* arena, char* error, size_t size) {
    for (; arena; arena = arena->previous)
        if (snx_code_loader_unshare(arena->loader, error, size)) return -1;
    return 0;
}

static int aotc_arena_load(AotcArena** head, const SnxLinkInput* runtime,
                           const SnxLinkInput* inputs, size_t count, const char* symbol,
                           SnxU64* address, char* error, size_t size) {
    if (*head) {
        int rc = snx_code_load_private((*head)->loader, inputs, count, &symbol, 1, address, error, size);
        if (rc != -ENOSPC) return rc;
    }
    /* Keep x86-64 displacements within a single 2 GiB reservation. A
       capacity miss occurs before loader writes. Try the same objects
       once in a new arena, preserving all previously published entries. */
    AotcArena* next = malloc(sizeof *next);
    if (!next) {
        snprintf(error, size, "cannot allocate object arena metadata");
        return -1;
    }
    next->loader = snx_code_loader_new((size_t)1 << 31, error, size);
    if (!next->loader || snx_code_load(next->loader, runtime, 1, NULL, 0, NULL, error, size) ||
        snx_code_load_private(next->loader, inputs, count, &symbol, 1, address, error, size)) {
        if (next->loader) snx_code_loader_free(next->loader);
        free(next);
        return -1;
    }
    next->previous = *head;
    *head = next;
    return 0;
}

#endif
