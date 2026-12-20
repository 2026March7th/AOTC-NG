/* SPDX-License-Identifier: GPL-3.0-or-later
   Per-ELF diagnostics. The compiler joins its workers before returning.
   Keep only intervals the emitter attributed to a live ARM64 instruction.
   Nothing is inferred from nearby functions or loaded from an object cache. */
typedef struct {
    uint64_t function, guest;
    uint32_t first, end;
} SourceRange;

enum { MAX_SOURCE_RANGES = 1 << 18 };
static SourceRange* staging;
static _Atomic size_t staged;
_Atomic int aotc_mapping;

/* Workers reserve disjoint slots. The compiler lock serializes modules. */
void aotc_source_range(uint64_t function, uint64_t guest, size_t first, size_t end) {
    if (first >= end || end > UINT32_MAX) return;
    size_t i = atomic_fetch_add_explicit(&staged, 1, memory_order_relaxed);
    if (i < MAX_SOURCE_RANGES)
        staging[i] = (SourceRange){function, guest, (uint32_t)first, (uint32_t)end};
}

static void source_begin(const CodeRange* r) {
    if (!profile || !r->base || r->base != atomic_load_explicit(&trace_base, memory_order_acquire)) return;
    staging = calloc(MAX_SOURCE_RANGES, sizeof *staging);
    if (!staging) return;
    atomic_store_explicit(&staged, 0, memory_order_relaxed);
    atomic_store_explicit(&aotc_mapping, 1, memory_order_release);
}

static void source_finish(Module* m) {
    if (!staging) return;
    atomic_store_explicit(&aotc_mapping, 0, memory_order_release);
    size_t n = atomic_load_explicit(&staged, memory_order_relaxed);
    if (m && n && n <= MAX_SOURCE_RANGES) {
        /* Resolve F_<guest> against the installed descriptor. A function may
           have no public entry, in which case leave its instructions unmapped. */
        size_t used = 0;
        uint64_t last = 0;
        uintptr_t host = 0;
        for (size_t i = 0; i < n; ++i) {
            SourceRange item = staging[i];
            if (item.function != last) {
                last = item.function;
                size_t lo = 0, hi = m->count;
                while (lo < hi) {
                    size_t mid = lo + (hi - lo) / 2;
                    if (m->addresses[mid] < last) lo = mid + 1;
                    else hi = mid;
                }
                host = lo < m->count && m->addresses[lo] == last ?
                       (uintptr_t)atomic_load_explicit(&m->functions[lo], memory_order_relaxed) : 0;
            }
            if (!host) continue;
            item.function = host;
            staging[used++] = item;
        }
        if (used) {
            SourceRange* compact = realloc(staging, used * sizeof *staging);
            m->sources = compact ? compact : staging;
            m->source_count = used;
            staging = NULL;
        }
        aotc_logf(4, "aotc-diag", "MAP", "%s intervals=%zu/%zu", m->library, used, n);
    } else if (n > MAX_SOURCE_RANGES) {
        aotc_logf(5, "aotc-diag", "MAP", "interval limit exceeded");
    }
    free(staging);
    staging = NULL;
}

/* Signal context. Re-emission may give multiple candidates. Reject conflicts. */
static uint64_t source_at(const Module* m, uintptr_t host_pc) {
    uint64_t guest = 0;
    const SourceRange* source = m->sources;
    for (size_t i = 0; i < m->source_count; ++i) {
        uint64_t off = host_pc - source[i].function;
        if (off < source[i].first || off >= source[i].end) continue;
        if (guest && guest != source[i].guest) return 0;
        guest = source[i].guest;
    }
    return guest;
}
