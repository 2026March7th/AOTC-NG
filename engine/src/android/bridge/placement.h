/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_PLACEMENT_H
#define AOTC_PLACEMENT_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Optional prepare-time hints. The cache never supplies pointers, guest
   addresses, executable bytes or permissions. Recompute every address from
   the actual window cursor and still verify the full static object key. */
enum { PLACEMENT_LIMIT = 128, PLACEMENT_NAME = 112 };
typedef struct {
    uint64_t size;
    uint64_t align;
    char name[PLACEMENT_NAME];
} PlacementHint;

typedef struct {
    PlacementHint hints[PLACEMENT_LIMIT];
    uint64_t at[PLACEMENT_LIMIT];
    size_t count;
} Placement;

static bool placement_hint(PlacementHint* h, const char* name, size_t size, size_t align) {
    if (!name || !*name || strlen(name) >= sizeof h->name || strchr(name, '/') ||
        !size || !align || (align & (align - 1))) return false;
    *h = (PlacementHint){.size = size, .align = align};
    memcpy(h->name, name, strlen(name) + 1);
    return true;
}

/* Validate every hint before claiming any space. Fall back to the ordinary
   bump allocator on short records, wraparound, impossible or oversized plans. */
static uint64_t placement_plan(Placement* p, size_t bytes, uint64_t first, uint64_t limit) {
    p->count = 0;
    if (!first || first >= limit || !bytes || bytes > sizeof p->hints || bytes % sizeof(PlacementHint))
        return first;
    size_t count = bytes / sizeof(PlacementHint);
    uint64_t next = first;
    for (size_t i = 0; i < count; ++i) {
        PlacementHint* h = &p->hints[i];
        if (!h->name[0] || !memchr(h->name, 0, sizeof h->name) || strchr(h->name, '/') ||
            !h->size || (h->size & 4095) || h->align < 4096 || (h->align & (h->align - 1)))
            return first;
        uint64_t pad = (-next) & (h->align - 1);
        if (pad > limit - next || h->size > limit - next - pad) return first;
        p->at[i] = next + pad;
        next = p->at[i] + h->size;
    }
    p->count = count;
    return next;
}

/* Single use, including on dlclose. Never let a second mapping alias a
   previous reservation. Different APKs with the same leaf still go through
   normal ELF parsing, relocation, the cache key and publication checks. */
static uint64_t placement_take(Placement* p, const char* name, size_t size, size_t align) {
    if (!name) return 0;
    for (size_t i = 0; i < p->count; ++i) {
        const PlacementHint* h = &p->hints[i];
        if (p->at[i] && size == h->size && align == h->align && !strcmp(name, h->name)) {
            uint64_t at = p->at[i];
            p->at[i] = 0;
            return at;
        }
    }
    return 0;
}
#endif
