/* SPDX-License-Identifier: GPL-3.0-or-later
   Optional per-process trace for the Android store driver. No extra lookup
   on the normal execution path. The counters measure table dispatches only,
   not direct branches, instructions, or time spent in native helpers. */
#ifdef __ANDROID__
#include <fcntl.h>
#include <sys/stat.h>
#endif

#include "android/bridge/profile_format.h"
static Profile* profile;
static _Atomic GuestFn* targets;
static char trace_marker[640];
static _Atomic uint64_t trace_base;
static _Atomic unsigned trace_events;
static _Atomic uint64_t trace_seen[1024];
#include "android/bridge/source_map.inc"

/* A second explicit opt-in selects one soname for startup tracing. Do not
   print app strings, arguments, absolute addresses or return values. */
static void profile_select(const CodeRange* range) {
#ifdef __ANDROID__
    if (!trace_marker[0] || !range->library[0] || strchr(range->library, '/') ||
        atomic_load_explicit(&trace_base, memory_order_relaxed)) return;
    char path[768];
    int n = snprintf(path, sizeof path, "%s/trace-%s", trace_marker, range->library);
    struct stat st;
    if (n > 0 && (size_t)n < sizeof path && !lstat(path, &st) && S_ISDIR(st.st_mode))
        atomic_store_explicit(&trace_base, range->base, memory_order_release);
#endif
}

static void profile_event(uint64_t caller, const char* event, uint64_t value) {
    uint64_t base = atomic_load_explicit(&trace_base, memory_order_acquire);
    if (!base || caller < base || atomic_load_explicit(&trace_events, memory_order_relaxed) >= 512) return;
    for (Module* m = atomic_load_explicit(&b.modules, memory_order_acquire); m; m = m->next) {
        if (m->base != base || caller < m->lo || caller >= m->hi) continue;
        /* A tight file or string scan can emit thousands of identical
           events before the next constructor. Keep the first occurrence
           of each call site, symbol and result class. */
        uint32_t kind = !value ? 1 : value == UINT64_MAX ? 2 : 3;
        uint32_t tag = 2166136261u;
        for (const char* s = event; *s; ++s) tag = (tag ^ (uint8_t)*s) * 16777619u;
        uint64_t key = (caller - base) << 32 | (tag & ~3u) | kind;
        unsigned i = ((uint32_t)((caller - base) >> 2) ^ tag ^ kind) & 1023;
        for (unsigned n = 0; n < 1024; ++n, i = (i + 1) & 1023) {
            uint64_t old = atomic_load_explicit(&trace_seen[i], memory_order_relaxed);
            if (!old && atomic_compare_exchange_strong_explicit(&trace_seen[i], &old, key,
                                                                 memory_order_relaxed, memory_order_relaxed)) {
                if (atomic_fetch_add_explicit(&trace_events, 1, memory_order_relaxed) < 512)
                    aotc_logf(4, "aotc-diag", "ABI", "%s+0x%llx %s %s", m->library,
                              (unsigned long long)(caller - base), event,
                              kind == 1 ? "zero" : kind == 2 ? "minus-one" : "nonzero");
                return;
            }
            if (old == key) return;
        }
        return;
    }
}

static void profile_open(const char* cache) {
#ifdef __ANDROID__
    if (!cache || !*cache || b.prepare) return;
    const char* opt = getenv("AOTC_PROFILE");
    /* ART may not expose debug.* properties to application processes.
       A marker directory in this app's private cache selects just this
       package. The driver creates it before the first launch. */
    char path[640];
    if (!opt) {
        struct stat st;
        int n = snprintf(path, sizeof path, "%s/../.aotc-profile", cache);
        if (n < 0 || (size_t)n >= sizeof path || lstat(path, &st) || !S_ISDIR(st.st_mode)) return;
        memcpy(trace_marker, path, (size_t)n + 1);
    } else if (strcmp(opt, "1")) return;
    int n = snprintf(path, sizeof path, "%s/aotc-profile-%d.bin", cache, getpid());
    if (n < 0 || (size_t)n >= sizeof path) return;
    int fd = open(path, O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        aotc_logf(5, "aotc-diag", "PROFILE", "open failed errno=%d", errno);
        return;
    }
    Profile* p = MAP_FAILED;
    if (!ftruncate(fd, sizeof *p))
        p = mmap(NULL, sizeof *p, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (p != MAP_FAILED) {
        targets = plat_mem_alloc(TABLE_BYTES);
        if (targets) {
            p->pid = getpid();
            p->version = 4;
            profile = p;
            aotc_logf(4, "aotc-diag", "PROFILE", "dispatch counters enabled");
            return;
        }
        munmap(p, sizeof *p);
    }
    aotc_logf(5, "aotc-diag", "PROFILE", "mapping failed errno=%d", errno);
    unlink(path);
#endif
}

static inline void profile_count(_Atomic uint64_t* count, uint64_t n) {
    atomic_fetch_add_explicit(count, n, memory_order_relaxed);
}

static void profile_aot(CPU* c, u64 pc) {
    GuestFn f = atomic_load_explicit(&targets[(pc - b.lo) >> 2], memory_order_acquire);
    if (!f) return c->rt->miss(c, pc);
    profile_count(&profile->aot, 1);
    __attribute__((musttail)) return f(c, pc);
}

static void profile_jit(CPU* c, u64 pc) {
    GuestFn f = atomic_load_explicit(&targets[(pc - b.lo) >> 2], memory_order_acquire);
    if (!f) return c->rt->miss(c, pc);
    profile_count(&profile->jit, 1);
    __attribute__((musttail)) return f(c, pc);
}

/* Publication and retirement are serialized by b.lock. The original
   function is stored before the counter thunk becomes reachable. */
static void profile_publish(size_t i, GuestFn f, bool jit, bool enable) {
    if (enable) {
        if (atomic_load_explicit(&b.table[i], memory_order_relaxed)) return;
        atomic_store_explicit(&targets[i], f, memory_order_release);
        atomic_store_explicit(&b.table[i], jit ? profile_jit : profile_aot, memory_order_release);
    } else if (atomic_load_explicit(&targets[i], memory_order_relaxed) == f) {
        atomic_store_explicit(&b.table[i], NULL, memory_order_release);
        atomic_store_explicit(&targets[i], NULL, memory_order_release);
    }
}

static uint64_t elapsed_ns(double since) {
    double seconds = snx_seconds() - since;
    return seconds > 0 ? (uint64_t)(seconds * 1e9) : 0;
}

static void compiler_lock(void) {
    double start = profile ? snx_seconds() : 0;
    pthread_mutex_lock(&b.lock);
    if (profile) profile_count(&profile->wait_ns, elapsed_ns(start));
}

/* No logging, allocation or linker calls in signal context. Module nodes,
   their descriptors and the copied soname live for the process lifetime.
   Report the nearest published block as a hint, never as an exact guest PC. */
bool bridge_profile_fault(const CPU* c, uintptr_t pc, uintptr_t address) {
    Profile* p = profile;
    if (!p) return false;
    uint64_t empty = 0;
    if (!pc || !atomic_compare_exchange_strong_explicit(&p->fault, &empty, 1,
                                                       memory_order_relaxed, memory_order_relaxed)) return true;
    uintptr_t best = 0;
    const Module* found = NULL;
    uint64_t entry = 0;
    for (Module* m = atomic_load_explicit(&b.modules, memory_order_acquire); m; m = m->next) {
        for (size_t i = 0; i < m->count; ++i) {
            uintptr_t f = (uintptr_t)atomic_load_explicit(&m->functions[i], memory_order_relaxed);
            if (f && f <= pc && f > best) {
                best = f;
                found = m;
                entry = m->addresses[i];
            }
        }
    }
    p->host = pc;
    p->address = address;
    p->guest = c->pc;
    p->lr = c->x[30];
    uint64_t source = found ? source_at(found, pc) : 0;
    if (found && (source || pc - best < 65536)) {
        p->source_pc = source;
        p->host_entry = best;
        p->guest_entry = entry;
        p->elf_base = found->base;
        p->recovered = found->previous != NULL;
        for (size_t i = 0; i < sizeof p->library; ++i) p->library[i] = found->library[i];
    }
    Thread* t = c->thread;
    unsigned cursor = atomic_load_explicit(&t->cursor, memory_order_acquire);
    for (unsigned j = 0; j < 8; ++j) {
        unsigned i = (cursor + j) & 7;
        Export* e = atomic_load_explicit(&t->recent[i].entry, memory_order_relaxed);
        if (!e) continue;
        p->callers[j] = atomic_load_explicit(&t->recent[i].lr, memory_order_relaxed);
        for (size_t k = 0; k + 1 < sizeof p->imports[j] && e->name[k]; ++k)
            p->imports[j][k] = e->name[k];
    }
    atomic_store_explicit(&p->fault, 2, memory_order_release);
    return true;
}
