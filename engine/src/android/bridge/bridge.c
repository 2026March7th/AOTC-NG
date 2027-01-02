/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* Translate immutable ELF text before execution. Hybrid mode can recover
   an indirect landing site in an AOT module or dispatch a registered guest
   mapping outside the static window. */
#include "android/bridge/bridge.h"
#include "android/bridge/hle_impl.h"
#include "android/bridge/hle.h"
#include "android/bridge/hle_signal.h"
#include "android/bridge/host.h"
#include "android/bridge/linker.h"
#include "common/cpu/aarch64/a64_decoder.h"
#include "common/cpu/recompiler/mach/native.h"
#include "common/cpu/recompiler/snx_recompiler.h"
#include "common/utilities/common.h"
#include "gnuabi/kernel/kernel.h"
#include "common/platform/thread.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdatomic.h>
#ifdef __ANDROID__
#include <dlfcn.h>
#include "android/bridge/dynamic_memory.h"
#include "android/bridge/jni.h"
#include <errno.h>
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#endif
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#include <sanitizer/lsan_interface.h>
#define SNX_BRIDGE_LSAN 1
#endif
#endif

/* The window: 2 GiB of address space for the guest's code and its exports, its last 16 MiB the exports' addresses.
   The dispatch table has a slot for each 4 bytes of it */
#define WINDOW_SIZE    ((uint64_t)2 << 30)
#define WINDOW_ADDRESS ((uint64_t)256 << 30)
#define EXPORTS_SIZE  ((uint64_t)16 << 20)
#define TABLE_BYTES   (WINDOW_SIZE / 4 * sizeof(GuestFn))
/* a guest thread's stack */
#define STACK_SIZE    ((size_t)8 << 20)

typedef struct {
    char* name;
    BridgeHandler handler;
    void* data;
    _Atomic bool reported;
    _Atomic bool blocks; /* a signal can interrupt this call */
    uint32_t next; /* collision chain, one-based */
} Export;
/* the most exports: one for each 4 bytes of their addresses */
#define EXPORTS_MAX (EXPORTS_SIZE / 4)
#define EXPORT_BUCKETS 4096

/* The fault handler walks compiled modules without taking the loader lock.
   Publish a fully initialized node, never a reallocating array. */
typedef struct Module {
    uint64_t lo, hi, base;
    char library[96];
    const uint64_t* addresses;
    const _Atomic GuestFn* functions;
    size_t count;
    const void* sources;
    size_t source_count;
    struct snx_recompiled* code; /* owns the descriptor for the life of the process */
    struct Module* previous; /* previous unit for the same executable segment */
    struct Module* next;
} Module;

typedef struct {
    uint64_t address;
    size_t size;
    Module* module;
    bool immutable_text;
    uint64_t base;
    char library[96];
} CodeRange;

static struct {
    unsigned char* window; /* the reservation; a guest address is its host address */
    uint64_t lo, hi;       /* the window's guest addresses */
    uint64_t next;         /* the first free address for a library */
    _Atomic GuestFn* table;
    struct snx_recompiler* recompiler;
    bool prepare, load_only, hybrid, trace_imports;
    _Atomic uint64_t fallbacks;
    _Atomic uint64_t misses;
    _Atomic uint64_t guest_runs;
    _Atomic(Module*) modules;
    CodeRange* ranges;
    size_t range_count, range_capacity;
    /* by (address - exports' base) / 4: reserved whole, so that a call reads it while another thread adds one */
    Export* exports;
    _Atomic size_t export_count;
    uint32_t export_index[EXPORT_BUCKETS];
    uint64_t exports_base;
    uint64_t stop;      /* the address that ends a host call into guest code */
    uint64_t sigreturn; /* the address a guest signal handler returns to */
    uint64_t guard;
    bool verbose;      /* bridge_set_verbose's */
    RtAPI rt;
    pthread_mutex_t lock; /* the compiler, exports and ranges */
    /* a thread's ThreadState: a key's value, whose destructor runs in a thread of any library's */
    pthread_once_t end_once;
    pthread_key_t end_key;
    int end_error; /* pthread_key_create's */
} b = {.lock = PTHREAD_MUTEX_INITIALIZER, .end_once = PTHREAD_ONCE_INIT};

/* The recompiler normally keeps matching BL/RET pairs on the host stack.
   A VM can return indirectly and resume its interpreter via a tail branch.
   Bound the resulting chain of host frames at the next completed export. */
typedef struct {
    uintptr_t top;
    uint64_t resume;
} Dispatch;

/* the state of a host thread that runs guest code */
typedef struct {
    CPU cpu;
    Dispatch* dispatch;
#ifdef __ANDROID__
    struct DynamicLinks* links;
#endif
    unsigned char* stack;
    GuestSignals signals;
    /* Only the owning thread and its synchronous fault handler use these. */
    struct {
        _Atomic(Export*) entry;
        _Atomic uint64_t lr;
    } recent[8];
    _Atomic unsigned cursor;
    /* bionic arm64 reserves slots -3 through 7 relative to TPIDR_EL0. */
    uint64_t tls[3 + 8];
} Thread;
static _Thread_local Thread* t_thread;

#include "android/bridge/log.h"
#define bdiag(...) aotc_logf(6, "aotc-fatal", NULL, __VA_ARGS__)
/* Android adapter in scripts/recompiler.patch */
void aotc_sparse(struct snx_recompiler*);
void aotc_counts(const struct snx_recompiler*, uint64_t*, uint64_t*);
struct snx_recompiled* aotc_static(struct snx_recompiler*, const struct snx_code_range*,
                                  size_t, const uint64_t*, size_t, int, int);
size_t aotc_entries(const struct snx_recompiled*, const uint64_t**, const _Atomic GuestFn**);
struct snx_recompiled* aotc_recover(struct snx_recompiler*, const struct snx_code_range*, uint64_t);
struct snx_recompiled* aotc_words(struct snx_recompiler*, uint64_t, const uint32_t*, size_t);

__attribute__((visibility("default")))
uint64_t aotc_fallback_count(void) {
    return atomic_load_explicit(&b.fallbacks, memory_order_relaxed);
}

bool bridge_preparing(void) { return b.prepare; }

/* Public diagnostics for embedders, independent of the device's log filters. */
__attribute__((visibility("default")))
void aotc_translation_stats(uint64_t* builds, uint64_t* hits, uint64_t* misses, uint64_t* runs) {
    pthread_mutex_lock(&b.lock);
    if (b.recompiler) aotc_counts(b.recompiler, builds, hits);
    else *builds = *hits = 0;
    *misses = atomic_load_explicit(&b.misses, memory_order_relaxed);
    *runs = atomic_load_explicit(&b.guest_runs, memory_order_relaxed);
    pthread_mutex_unlock(&b.lock);
}

static bool compiled(uint64_t address) {
    return !(address & 3) && address >= b.lo && address < b.hi &&
           atomic_load_explicit(&b.table[(address - b.lo) >> 2], memory_order_relaxed);
}

static CodeRange* range_of(uint64_t pc) {
    for (size_t i = 0; i < b.range_count; ++i)
        if (pc >= b.ranges[i].address && pc - b.ranges[i].address < b.ranges[i].size) return &b.ranges[i];
    return NULL;
}

#include "android/bridge/profile.inc"
#include "android/bridge/static_entries.h"

/* Retire only entries owned by the module being unmapped. */
static void publish(Module* m, bool enable) {
    for (size_t i = 0; i < m->count; ++i) {
        uint64_t a = m->addresses[i];
        if (a < m->lo || a >= m->hi || (a & 3)) continue;
        GuestFn f = atomic_load_explicit(&m->functions[i], memory_order_relaxed);
        if (!f) continue;
        if (profile) {
            profile_publish((a - b.lo) >> 2, f, m->previous != NULL, enable);
            continue;
        }
        /* All writers hold b.lock. Avoid a locked read-modify-write per
           entry while keeping lock-free readers and first-writer wins. */
        _Atomic GuestFn* slot = &b.table[(a - b.lo) >> 2];
        if (atomic_load_explicit(slot, memory_order_relaxed) == (enable ? NULL : f))
            atomic_store_explicit(slot, enable ? f : NULL, memory_order_release);
    }
}

/* Only publish a complete module. In particular, a rejected AOT descriptor
   must never make a range eligible for recovery. Takes ownership of m. */
static size_t install_module(CodeRange* r, struct snx_recompiled* m, const uint64_t* roots, size_t n) {
    uint64_t lo, hi;
    const uint64_t* addresses;
    const _Atomic GuestFn* functions;
    snx_recompiled_range(m, &lo, &hi);
    size_t count = aotc_entries(m, &addresses, &functions);
    size_t ready = checked_roots(roots, n, lo, hi, addresses, functions, count);
    if (ready != n) {
        snx_recompiled_free(m);
        return ready;
    }
    Module* module = snx_alloc(sizeof *module);
    module->lo = lo;
    module->hi = hi;
    module->code = m;
    module->base = r->base;
    memcpy(module->library, r->library, sizeof module->library);
    module->count = count;
    module->source_count = 0;
    module->sources = NULL;
    module->addresses = addresses;
    module->functions = functions;
    module->previous = r->module;
    source_finish(module);
    r->module = module;
    module->next = atomic_load_explicit(&b.modules, memory_order_relaxed);
    atomic_store_explicit(&b.modules, module, memory_order_release);
    publish(module, true);
    return n;
}

static int compare_entry(const void* x, const void* y) {
    uint64_t a = *(const uint64_t*)x, b = *(const uint64_t*)y;
    return (a > b) - (a < b);
}

bool bridge_precompile(uint64_t address, size_t prefix, uint64_t* roots, size_t count, char* error, size_t capacity) {
    compiler_lock();
    CodeRange* r = range_of(address);
    bool ok = false;
    if (!r || r->module || r->address != address) {
        snprintf(error, capacity, "invalid executable segment at 0x%llx", (unsigned long long)address);
        goto done;
    }
    if (count > 1) qsort(roots, count, sizeof *roots, compare_entry);
    size_t n = 0;
    for (size_t i = 0; i < count; ++i)
        if (roots[i] - address < r->size && !(roots[i] & 3) && (!n || roots[i] != roots[n - 1]))
            roots[n++] = roots[i];

    struct snx_code_range range = {address, (const void*)(uintptr_t)address, r->size};
    uint64_t old_builds = 0, old_hits = 0;
    if (profile) aotc_counts(b.recompiler, &old_builds, &old_hits);
    double start = snx_seconds();
    source_begin(r);
    struct snx_recompiled* m = aotc_static(b.recompiler, &range, prefix, roots, n, b.prepare, b.load_only);
    if (!m) {
        snprintf(error, capacity, "static translation: %s", snx_recompiler_error(b.recompiler));
        goto done;
    }
    size_t ready = install_module(r, m, roots, n);
    if (ready != n) {
        snprintf(error, capacity, "missing static root %zu/%zu at 0x%llx", ready + 1, n,
                 (unsigned long long)roots[ready]);
        goto done;
    }
    uint64_t builds, hits;
    aotc_counts(b.recompiler, &builds, &hits);
    if (profile) {
        profile_count(&profile->builds, builds - old_builds);
        profile_count(&profile->hits, hits - old_hits);
        profile_count(hits > old_hits ? &profile->load_ns : &profile->build_ns, elapsed_ns(start));
    }
    aotc_logf(4, "aotc-diag", "AOT", "ready=%zu roots=%zu entries=%zu builds=%llu hits=%llu ms=%.1f",
              ready, n, r->module->count, (unsigned long long)builds, (unsigned long long)hits,
              (snx_seconds() - start) * 1000);
    ok = true;
done:
    source_finish(NULL);
    pthread_mutex_unlock(&b.lock);
    return ok;
}

/* Called only after the static lookup misses. Never translate an arbitrary
   pointer, an anonymous mapping, or a segment whose static build failed.
   The compiler is shared. Recheck the slot after a competing thread wins. */
static GuestFn recover_entry(uint64_t pc) {
    if (!b.hybrid || (pc & 3) || pc < b.lo || pc >= b.exports_base) return NULL;
    compiler_lock();
    CodeRange* r = range_of(pc);
#ifdef __ANDROID__
    /* A protection change may have won the race to the compiler lock. */
    if (r && dynamic_tracked(pc, 4)) r = NULL;
#endif
    _Atomic GuestFn* slot = &b.table[(pc - b.lo) >> 2];
    GuestFn entry = atomic_load_explicit(slot, memory_order_acquire);
    if (!entry && r && r->immutable_text && r->module && r->size - (pc - r->address) >= 4) {
        /* A single indirect landing site, bounded even if a very large
           function has no return. Cross-window exits use normal dispatch. */
        const size_t window = 64 * 1024;
        uint64_t start = pc - (pc - r->address) % window;
        size_t length = r->size - (start - r->address);
        struct snx_code_range range = {start, (const void*)(uintptr_t)start, length < window ? length : window};
        double began = snx_seconds();
        struct snx_recompiled* unit = aotc_recover(b.recompiler, &range, pc);
        bool translated = unit != NULL;
        if (translated && install_module(r, unit, &pc, 1) == 1)
            entry = atomic_load_explicit(slot, memory_order_acquire);
        if (profile) {
            profile_count(&profile->recover_ns, elapsed_ns(began));
            if (entry) profile_count(&profile->fills, 1);
        }
        if (entry) {
            uint64_t n = atomic_fetch_add_explicit(&b.fallbacks, 1, memory_order_relaxed) + 1;
            if (n <= 8 || !(n & (n - 1)))
                aotc_logf(4, "aotc-diag", "JIT", "fills=%llu offset=0x%llx entries=%zu ms=%.2f",
                          (unsigned long long)n, (unsigned long long)(pc - r->address), r->module->count,
                          (snx_seconds() - began) * 1000);
        } else {
            bdiag("RECOVERY_FAILED pc=0x%llx %s", (unsigned long long)pc,
                  translated ? "missing entry" : snx_recompiler_error(b.recompiler));
        }
    }
    pthread_mutex_unlock(&b.lock);
    return entry;
}

#ifdef __ANDROID__
#include "android/bridge/dynamic_code.inc"

static void finish_export(CPU* c);

/* Native libraries can pass a process-local platform function pointer
   through shared data. Only resolve known entries through typed guest
   adapters. Unknown addresses must never be called or translated. */
static bool dispatch_platform(CPU* c, uint64_t pc, int saved) {
    Dl_info info;
    void* address = (void*)(uintptr_t)pc;
    if (!pc || !dladdr(address, &info) || !info.dli_fname || !info.dli_sname || info.dli_saddr != address)
        return false;
    const char* path = info.dli_fname;
    const char* file = strrchr(path, '/');
    file = file ? file + 1 : path;
    uint64_t target;
    if (!strcmp(file, "libart.so")) {
        if (!strcmp(info.dli_sname, "JNI_GetCreatedJavaVMs"))
            target = hle_symbol("JNI_GetCreatedJavaVMs");
        else if (!strcmp(info.dli_sname, "_ZN3art6Thread14CurrentFromGdbEv"))
            target = bridge_jni_current_thread(info.dli_fbase, address);
        else if (!strcmp(info.dli_sname, "_ZNK3art6Thread13DumpJavaStackERNSt3__1"
                                         "13basic_ostreamIcNS1_11char_traitsIcEEEEbb")) {
            if (!bridge_jni_dump_stack(info.dli_fbase, c->x)) return false;
            if (profile) aotc_logf(4, "aotc-diag", "ART", "DumpJavaStack self stderr order=%u", (unsigned)c->x[0]);
            errno = saved;
            finish_export(c);
            return true;
        } else return false;
    } else {
        if (strcmp(file, "libc.so") && strcmp(file, "libm.so") && strcmp(file, "libdl.so")) return false;
        const HleSymbol* s = hle_find(info.dli_sname);
        if (!s || !s->handler) return false;
        /* Confirm the address against our own bionic namespace as well. */
        if (s->handler == hle_pass ? s->data != address : dlsym(RTLD_DEFAULT, s->name) != address) return false;
        target = hle_symbol(s->name);
    }
    if (target < b.exports_base || target >= b.hi || !compiled(target)) return false;
    errno = saved;
    atomic_load_explicit(&b.table[(target - b.lo) >> 2], memory_order_acquire)(c, target);
    return true;
}
#endif

/* a guest address with no function in the table */
static void miss(CPU* c, u64 pc) {
    GuestFn entry = NULL;
    if (!(pc & 3) && pc >= b.lo && pc < b.hi)
        entry = atomic_load_explicit(&b.table[(pc - b.lo) >> 2], memory_order_acquire);
#ifdef __ANDROID__
    /* Modified ELF pages inside the window are tracked dynamic code too. */
    if (!entry && b.hybrid && pc >= b.lo && pc < b.exports_base) {
        int saved = errno;
        if (dispatch_dynamic(c, pc, saved)) return;
        errno = saved;
    }
#endif
    if (!entry) entry = recover_entry(pc);
    if (entry) {
        entry(c, pc);
        return;
    }
#ifdef __ANDROID__
    /* An instruction fetch outside the guest code window faults on ARM.
       Let an installed guest handler inspect the original PC and si_addr.
       A missing translation inside the window remains a bridge error. */
    if (pc < b.lo || pc >= b.hi) {
        int saved = errno;
        if (b.hybrid && dispatch_dynamic(c, pc, saved)) return;
        if (dispatch_platform(c, pc, saved)) return;
        errno = saved;
        c->pc = pc;
        size_t page = (size_t)getpagesize();
        unsigned char resident;
        void* page_base = (void*)(uintptr_t)(pc & ~(uint64_t)(page - 1));
        bool unmapped = !page_base || (mincore(page_base, page, &resident) < 0 && errno == ENOMEM);
        errno = saved;
        if (pc & 3) {
            if (signals_fault(c, SIGBUS, BUS_ADRALN, pc)) return;
        } else if (signals_fault(c, SIGSEGV, unmapped ? SEGV_MAPERR : SEGV_ACCERR, pc)) return;
    }
#endif
    atomic_fetch_add_explicit(&b.misses, 1, memory_order_relaxed);
    const char *name, *symbol;
    uint64_t base, at;
    if (linker_address(pc, &name, &base, &symbol, &at))
        bdiag("NO_CODE %s+0x%llx LR=0x%llx", name, (unsigned long long)(pc - base),
              (unsigned long long)c->x[30]);
    else {
#ifdef __ANDROID__
        Dl_info info;
        if (dladdr((void*)(uintptr_t)pc, &info) && info.dli_fname) {
            const char* slash = strrchr(info.dli_fname, '/');
            bdiag("NO_CODE outside guest text: %s+0x%llx (%s) LR=0x%llx",
                  slash ? slash + 1 : info.dli_fname,
                  (unsigned long long)(pc - (uintptr_t)info.dli_fbase),
                  info.dli_sname ? info.dli_sname : "unknown", (unsigned long long)c->x[30]);
            abort();
        }
#endif
        bdiag("NO_CODE pc=0x%llx LR=0x%llx", (unsigned long long)pc, (unsigned long long)c->x[30]);
    }
    abort();
}

/* an undefined instruction is the guest's SIGILL, as on Linux: OpenSSL's CPU probes (armcap.c) run an instruction
   of each extension under a SIGILL handler that longjmps out, and take the extensions that did not fault */
static void undef(CPU* c, u64 pc, u32 word) {
    c->pc = pc;
    if (signals_fault(c, SNX_SIGILL, SNX_ILL_ILLOPC, pc)) return;
    char what[64];
    snx_a64_word_text(word, what, sizeof what);
    bdiag("UNDEF_INST 0x%08x at 0x%llx LR=0x%llx: %s", (unsigned)word, (unsigned long long)pc,
          (unsigned long long)c->x[30], what);
    abort();
}
static void guest_brk(CPU* c, u64 pc, u32 imm) {
    c->pc = pc;
    /* Linux AArch64 BRK reports SIGTRAP/TRAP_BRKPT at the faulting PC. */
    if (signals_fault(c, 5, 1, pc)) return;
    const char *name, *symbol;
    uint64_t base, at;
    if (linker_address(pc, &name, &base, &symbol, &at))
        bdiag("GUEST_BRK #%u at %s+0x%llx LR=0x%llx", (unsigned)imm, name,
              (unsigned long long)(pc - base), (unsigned long long)c->x[30]);
    else bdiag("GUEST_BRK #%u at 0x%llx", (unsigned)imm, (unsigned long long)pc);
    abort();
}
/* Linux AArch64 passes the number in x8 and returns raw negative errors.
   Use the guest kernel, never a host syscall number or libc errno. */
static void svc(CPU* c, u32 imm) {
    (void)imm;
    const uint64_t args[6] = {c->x[0], c->x[1], c->x[2], c->x[3], c->x[4], c->x[5]};
    int parked = signals_park(c);
    c->x[0] = (u64)hle_kernel_syscall((long)c->x[8], args, c, NULL);
    signals_unpark(parked);
    if (profile && atomic_load_explicit(&trace_base, memory_order_relaxed)) {
        char name[40];
        snprintf(name, sizeof name, "syscall-%lld", (long long)c->x[8]);
        profile_event(c->pc, name, c->x[0]);
    }
    signals_check(c);
}

/* ---- exports ---- */

static void finish_export(CPU* c) {
    c->pc = c->x[30];
    /* a signal the call raised or unblocked, or one that came during it, before the caller goes on */
    signals_check(c);
    Dispatch* frame = ((Thread*)c->thread)->dispatch;
    if (frame && frame->top > (uintptr_t)&frame + (256u << 10) && c->pc != b.stop) {
        /* A changed return PC makes generated callers unwind normally. The
           dispatch loop resumes the fully committed guest state. */
        frame->resume = c->pc;
        c->pc = b.stop;
    }
}

static void call_export(CPU* c, u64 entry) {
    Export* e = &b.exports[(entry - b.exports_base) >> 2];
    if (b.trace_imports) fprintf(stderr, "guest import: %s\n", e->name);
    if (profile) {
        Thread* t = c->thread;
        unsigned i = atomic_load_explicit(&t->cursor, memory_order_relaxed);
        atomic_store_explicit(&t->recent[i & 7].entry, e, memory_order_relaxed);
        atomic_store_explicit(&t->recent[i & 7].lr, c->x[30], memory_order_relaxed);
        atomic_store_explicit(&t->cursor, i + 1, memory_order_release);
    }
    signals_in_export(entry);
    hle_errno_begin();
    if (e->blocks) {
        int parked = signals_park(c);
        e->handler(c, e->data);
        signals_unpark(parked);
    } else
        e->handler(c, e->data);
    hle_errno_end();
    if (profile) profile_event(c->x[30], e->name, c->x[0]);
    signals_in_export(0);
    finish_export(c);
}

/* the end of a run of guest code: <stop> for a host call, <sigreturn> for a signal handler */
static void stop(CPU* c, u64 entry) {
    c->pc = entry;
}

/* generated code reached a poll: a guest signal, the only reason the bridge sets CPU.poll */
static void poll(CPU* c) {
    atomic_store_explicit(&c->poll, 0, memory_order_relaxed);
    signals_check(c);
}

/* One diagnostic per unresolved import, shared by all importing modules.
   Export names and entries have stable addresses for the process lifetime. */
static void missing(CPU* c, void* data) {
    Export* e = data;
    if (!atomic_load_explicit(&e->reported, memory_order_relaxed) &&
        !atomic_exchange_explicit(&e->reported, true, memory_order_relaxed))
        aotc_logf(5, "aotc-guest", "missing", "%s called from 0x%llx",
                  e->name, (unsigned long long)c->x[30]);
    c->x[0] = 0;
    c->v[0] = (V128){0};
}

uint64_t hle_missing(const char* name) {
    return bridge_export(name, missing, NULL);
}

uint64_t bridge_export(const char* name, BridgeHandler handler, void* data) {
    uint32_t hash = 0;
    for (const unsigned char* p = (const unsigned char*)name; *p; ++p) hash = hash * 31 + *p;
    uint32_t* bucket = &b.export_index[hash % EXPORT_BUCKETS];
    pthread_mutex_lock(&b.lock);
    for (uint32_t id = *bucket; id; id = b.exports[id - 1].next)
        if (!strcmp(b.exports[id - 1].name, name)) {
            pthread_mutex_unlock(&b.lock);
            return b.exports_base + 4 * (id - 1);
        }
    size_t i = b.export_count;
    if (i + 1 > EXPORTS_MAX) {
        pthread_mutex_unlock(&b.lock);
        return 0;
    }
    size_t n = strlen(name) + 1;
    b.exports[i].name = snx_alloc(n);
    memcpy(b.exports[i].name, name, n);
    b.exports[i].handler = handler;
    b.exports[i].data = handler == missing ? &b.exports[i] : data;
    b.exports[i].next = *bucket;
    *bucket = (uint32_t)i + 1;
    b.export_count = i + 1;
    uint64_t address = b.exports_base + 4 * i;
    atomic_store_explicit(&b.table[(address - b.lo) >> 2], call_export, memory_order_release);
    pthread_mutex_unlock(&b.lock);
    return address;
}

void bridge_export_blocks(uint64_t address) {
    if (address >= b.exports_base && address < b.exports_base + 4 * b.export_count && !(address & 3))
        b.exports[(address - b.exports_base) >> 2].blocks = true;
}

const char* bridge_export_name(uint64_t address) {
    if (address < b.exports_base || address >= b.exports_base + 4 * b.export_count || (address & 3)) return NULL;
    return b.exports[(address - b.exports_base) >> 2].name;
}

/* ---- the window ---- */

void bridge_set_verbose(bool verbose) {
    b.verbose = verbose;
}

#include "android/bridge/placement.inc"

bool bridge_init(const char* cache, char* error, size_t error_size) {
    if (b.window) return true;
    /* before anything of the bridge is kept: b.window says it started, and a start that failed is tried whole again */
    const char* mode = getenv("AOTC_MODE");
    b.prepare = mode && !strcmp(mode, "prepare");
    b.load_only = mode && !strcmp(mode, "load-only");
    b.hybrid = !mode || !*mode || !strcmp(mode, "hybrid");
    const char* trace = getenv("AOTC_TRACE_IMPORTS");
    b.trace_imports = trace && !strcmp(trace, "1");
    if (!b.hybrid && !b.prepare && !b.load_only && strcmp(mode, "static")) {
        snprintf(error, error_size, "unknown AOTC_MODE");
        return false;
    }
    struct snx_recompiler* recompiler = snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE);
    if (!recompiler) {
        if (!snx_native_refused(error, error_size))
            snprintf(error, error_size, "no recompiler for this host: its native back end (%s) makes none",
                     snx_native_name());
        return false;
    }
    /* the window at the same address on every run: the compiled code's cache is keyed by the code's addresses */
    void* w = plat_mem_reserve_at(WINDOW_ADDRESS, WINDOW_SIZE);
    if (!w) {
        fprintf(stderr, "scarletnx-android: the code window's address is taken: no compiled code is kept\n");
        w = plat_mem_reserve(WINDOW_SIZE, 0);
    }
    void* t = plat_mem_alloc(TABLE_BYTES);
    void* e = plat_mem_alloc(EXPORTS_MAX * sizeof(Export));
    bool ready = w && t && e;
#ifdef __ANDROID__
    /* Guest function pointers may be read as data. Keep the reserved
       zero pages (A64 UDF #0) read-only and non-executable. Calls still
       dispatch through the table, never through a host function pointer. */
    if (ready && plat_mem_protect((char*)w + WINDOW_SIZE - EXPORTS_SIZE, EXPORTS_SIZE, HOST_READ))
        ready = false;
#endif
    if (!ready) {
        snprintf(error, error_size, "cannot reserve the native bridge's code window");
        if (w) plat_mem_release(w, WINDOW_SIZE);
        if (t) plat_mem_release(t, TABLE_BYTES);
        if (e) plat_mem_release(e, EXPORTS_MAX * sizeof(Export));
        snx_recompiler_free(recompiler);
        return false;
    }
    aotc_sparse(recompiler);
    /* Calls and tail branches between AOT functions go through the dispatch
       table so withdrawing entries after mprotect takes effect for them too. */
    snx_recompiler_set_hook_direct_calls(recompiler, 1);
    snx_recompiler_set_verbose(recompiler, b.verbose);
    b.recompiler = recompiler;
    b.window = w;
    b.table = t;
    b.exports = e;
#ifdef SNX_BRIDGE_LSAN
    /* the exports keep their names, malloc's, in this mapped table, which LeakSanitizer does not search */
    __lsan_register_root_region(e, EXPORTS_MAX * sizeof(Export));
#endif
    b.lo = (uint64_t)(uintptr_t)w;
    b.hi = b.lo + WINDOW_SIZE;
    b.next = b.lo + 0x10000; /* address 0 of the window stays unmapped */
    b.exports_base = b.hi - EXPORTS_SIZE;
    /* a phone's CPU: Armv8.2, without pointer authentication (getauxval's HWCAP says the same) */
    snx_recompiler_set_a64_target(b.recompiler, SNX_RECOMPILER_A64_ANDROID);
    if (cache) {
        if (snx_recompiler_set_cache(b.recompiler, cache)) {
            fprintf(stderr, "scarletnx-android: %s; compiling without a cache\n", snx_recompiler_error(b.recompiler));
        }
#ifdef __ANDROID__
        else placement_open(cache);
#endif
    }
    profile_open(cache);
    snx_runtime_defaults(&b.rt);
    b.rt.svc = svc;
    b.rt.undef = undef;
    b.rt.brk = guest_brk;
    b.rt.miss = miss;
#ifdef __ANDROID__
    if (b.hybrid) {
        b.rt.miss = hybrid_miss;
        b.rt.code_changed = dynamic_flush;
    }
#endif
    b.rt.poll = poll;
    /* the guest's stack guard: random, as the kernel's AT_RANDOM gives bionic, with a zero low byte as glibc's */
    if (gnu_random_bytes(&b.guard, sizeof b.guard)) b.guard = 0x5ca7105ca7100ull;
    b.guard &= ~(uint64_t)0xff;
    b.stop = bridge_export("<stop>", NULL, NULL);
    atomic_store_explicit(&b.table[(b.stop - b.lo) >> 2], stop, memory_order_relaxed);
    b.sigreturn = bridge_export("<sigreturn>", NULL, NULL);
    atomic_store_explicit(&b.table[(b.sigreturn - b.lo) >> 2], stop, memory_order_relaxed);
    signals_init();
    return true;
}

uint64_t bridge_window_reserve(size_t size, size_t align) {
    return bridge_library_reserve(NULL, size, align);
}

uint64_t bridge_library_reserve(const char* path, size_t size, size_t align) {
    if (!size || !align || (align & (align - 1)) || align > WINDOW_SIZE) return 0;
    pthread_mutex_lock(&b.lock);
#ifdef __ANDROID__
    if (path) {
        uint64_t slot = placement_lookup(path, size, align);
        if (slot) {
            pthread_mutex_unlock(&b.lock);
            return slot;
        }
    }
#else
    (void)path;
#endif
    uint64_t at = (b.next + align - 1) & ~(uint64_t)(align - 1);
    uint64_t address = at <= b.exports_base && size <= b.exports_base - at ? at : 0;
    if (address) b.next = at + size;
    pthread_mutex_unlock(&b.lock);
    return address;
}

static void append_range(CodeRange range) {
    if (b.range_count == b.range_capacity) {
        b.range_capacity = b.range_capacity ? b.range_capacity * 2 : 32;
        b.ranges = snx_realloc(b.ranges, b.range_capacity * sizeof *b.ranges);
    }
    b.ranges[b.range_count++] = range;
}

void bridge_add_code(uint64_t address, size_t size, bool immutable_text, uint64_t base, const char* library) {
    if (!size || address < b.lo || address >= b.exports_base || size > b.exports_base - address) return;
    pthread_mutex_lock(&b.lock);
    CodeRange range = {.address = address, .size = size, .immutable_text = immutable_text, .base = base};
    if (profile && library) snprintf(range.library, sizeof range.library, "%s", library);
    if (profile) profile_select(&range);
    append_range(range);
    pthread_mutex_unlock(&b.lock);
}

/* A replaced or unmapped text range invalidates its entire static object.
   Never translate newly allocated pages from a dispatch miss. */
static void invalidate_locked(uint64_t address, size_t size) {
    for (size_t i = b.range_count; i-- > 0;) {
        CodeRange* r = &b.ranges[i];
        if (address >= r->address + r->size || address + size <= r->address) continue;
        for (Module* m = r->module; m; m = m->previous) publish(m, false);
        b.ranges[i] = b.ranges[--b.range_count];
    }
#ifdef __ANDROID__
    if (b.hybrid) dynamic_untrack(address, size);
#endif
}

void bridge_invalidate(uint64_t address, size_t size) {
    if (!bridge_in_window(address, size)) return;
    pthread_mutex_lock(&b.lock);
    invalidate_locked(address, size);
    pthread_mutex_unlock(&b.lock);
}

bool bridge_in_window(uint64_t address, size_t size) {
    return size && address >= b.lo && address < b.exports_base && size <= b.exports_base - address;
}

/* An ELF executable segment can begin or end part-way through a page. */
static bool covers_pages(const CodeRange* r, uint64_t lo, uint64_t hi) {
    return r->module && lo >= (r->address & ~UINT64_C(4095)) &&
           hi <= ((r->address + r->size + 4095) & ~UINT64_C(4095));
}

#ifdef __ANDROID__
/* The guest changed page protection inside the code window. Text pages may
   be rewritten in place (packers decrypt code after mprotect): withdraw their
   static entries and serve them as dynamic code, validated per word. */
void bridge_code_protect(uint64_t address, size_t size, int prot, bool replaced) {
    if (!bridge_in_window(address, size)) return;
    uint64_t lo = address & ~(uint64_t)4095;
    uint64_t hi = (address + size + 4095) & ~(uint64_t)4095;
    if (hi > b.exports_base) hi = b.exports_base;
    if (hi <= lo) return;
    if (!b.hybrid) {
        if (replaced || (prot & PROT_WRITE) || !(prot & PROT_EXEC))
            bridge_invalidate(lo, hi - lo);
        return;
    }
    pthread_mutex_lock(&b.lock);
    /* Reasserting execute permission on unchanged immutable ELF text
       must not demote its AOT entries. A mapping replacement or *any*
       previously tracked page rules out this fast path. */
    if (!replaced && (prot & PROT_EXEC) && !(prot & PROT_WRITE) && !dynamic_tracked(lo, hi - lo)) {
        for (size_t i = 0; i < b.range_count; ++i) {
            const CodeRange* r = &b.ranges[i];
            if (r->immutable_text && covers_pages(r, lo, hi)) {
                pthread_mutex_unlock(&b.lock);
                return;
            }
        }
    }
    for (size_t i = 0; i < b.range_count; ++i) {
        CodeRange* r = &b.ranges[i];
        if (lo >= r->address + r->size || hi <= r->address) continue;
        uint64_t a0 = lo > r->address ? lo : r->address;
        uint64_t a1 = hi < r->address + r->size ? hi : r->address + r->size;
        for (Module* m = r->module; m; m = m->previous) {
            for (size_t k = 0; k < m->count; ++k) {
                uint64_t a = m->addresses[k];
                if (a < a0 || a >= a1 || (a & 3)) continue;
                GuestFn f = atomic_load_explicit(&m->functions[k], memory_order_relaxed);
                if (!f) continue;
                if (profile) {
                    profile_publish((a - b.lo) >> 2, f, m->previous != NULL, false);
                    continue;
                }
                _Atomic GuestFn* slot = &b.table[(a - b.lo) >> 2];
                if (atomic_load_explicit(slot, memory_order_relaxed) == f)
                    atomic_store_explicit(slot, NULL, memory_order_release);
            }
        }
    }
    /* Publish the ownership change before recovery can inspect this range. */
    if (!dynamic_track(lo, hi - lo, prot)) invalidate_locked(lo, hi - lo);
    pthread_mutex_unlock(&b.lock);
}
#endif

void bridge_map_code(uint64_t address, const void* code, size_t size) {
    size_t span = (size + 0xfff) & ~(size_t)0xfff;
    if (plat_mem_commit((void*)(uintptr_t)address, span)) return;
    memcpy((void*)(uintptr_t)address, code, size);
    plat_mem_protect((void*)(uintptr_t)address, span, HOST_READ);
    bridge_add_code(address, (size + 3) & ~(size_t)3, false, address, "<bridge>");
}

uint64_t bridge_stack_guard(void) {
    return b.guard;
}

/* ---- threads and calls ---- */

static void thread_end(void* what) {
    Thread* t = what;
#ifdef __ANDROID__
    drop_links(t->links);
#endif
    signals_thread_end(&t->signals);
    if (t_thread == t) t_thread = NULL;
    plat_mem_release(t->stack, STACK_SIZE);
    free(t);
}
CPU* bridge_cpu(void) {
    if (t_thread) return &t_thread->cpu;
    Thread* t = snx_alloc(sizeof *t);
    memset(t, 0, sizeof *t);
    t->stack = plat_mem_alloc(STACK_SIZE);
    if (!t->stack) {
        fprintf(stderr, "scarletnx-android: no memory for a guest stack\n");
        abort();
    }
    /* the lowest page a guard, as a thread's stack has */
    plat_mem_protect(t->stack, 4096, HOST_NONE);
    uint64_t* tp = t->tls + 3;
    tp[5] = b.guard; /* TLS_SLOT_STACK_GUARD */
#ifdef __ANDROID__
    tp[1] = (uint64_t)pthread_self(); /* TLS_SLOT_THREAD_ID is pthread_t, not gettid(). */
#else
    tp[1] = plat_tid();
#endif
    CPU* c = &t->cpu;
    c->mem = NULL;
    c->rt = &b.rt;
    c->disp = b.table;
    c->code_lo = b.lo;
    c->code_hi = b.hi;
    c->thread = t;
    c->tpidr = (uint64_t)(uintptr_t)tp;
    c->x[31] = ((uint64_t)(uintptr_t)t->stack + STACK_SIZE) & ~(uint64_t)15;
    t_thread = t;
    signals_thread_start(&t->signals, c);
    bridge_thread_keep(thread_end, t);
    return c;
}

void bridge_stack(uint64_t* base, size_t* size) {
    bridge_cpu();
    *base = (uint64_t)(uintptr_t)t_thread->stack;
    *size = STACK_SIZE;
}

/* what the thread keeps (bridge_thread_keep) */
enum { KEPT = 16 };
typedef struct {
    struct {
        void (*end)(void* what);
        void* what;
    } part[KEPT];
} ThreadState;
static void state_end(void* p) {
    ThreadState* s = p;
    for (size_t i = 0; i < KEPT; ++i) {
        void* what = s->part[i].what;
        s->part[i].what = NULL;
        if (what) s->part[i].end(what);
    }
    free(s);
}
static void make_end_key(void) {
    b.end_error = pthread_key_create(&b.end_key, state_end);
    if (b.end_error)
        fprintf(stderr,
                "scarletnx-android: no pthread key for the threads' end (%s): the state of a thread that the "
                "guest did not make stays after it\n",
                strerror(b.end_error));
}
void bridge_thread_keep(void (*end)(void* what), void* what) {
    pthread_once(&b.end_once, make_end_key);
    if (b.end_error) return;
    ThreadState* s = pthread_getspecific(b.end_key);
    if (!s && !what) return;
    if (!s) {
        s = snx_alloc(sizeof *s);
        *s = (ThreadState){0};
        int r = pthread_setspecific(b.end_key, s);
        if (r) {
            fprintf(stderr, "scarletnx-android: the end of thread %u is not noted (%s): its state stays after it\n",
                    (unsigned)plat_tid(), strerror(r));
            free(s);
            return;
        }
    }
    size_t i = 0;
    while (i < KEPT && s->part[i].end && s->part[i].end != end) ++i;
    if (i == KEPT) {
        fprintf(stderr, "scarletnx-android: a thread keeps more than %d kinds of state\n", KEPT);
        abort();
    }
    s->part[i].end = end;
    s->part[i].what = what;
}
void bridge_thread_end(void) {
    pthread_once(&b.end_once, make_end_key);
    ThreadState* s = b.end_error ? NULL : pthread_getspecific(b.end_key);
    if (!s) return;
    (void)pthread_setspecific(b.end_key, NULL);
    state_end(s);
}

static void run_guest(CPU* c, uint64_t at, bool handler) {
    if (b.prepare) {
        bdiag("unexpected guest execution during static preparation");
        abort();
    }
    atomic_fetch_add_explicit(&b.guest_runs, 1, memory_order_relaxed);
    Thread* t = c->thread;
    if (profile) profile_event(at, "enter", 0);
    Dispatch* outer = t->dispatch;
    Dispatch frame = {(uintptr_t)&frame, 0};
    t->dispatch = &frame;
    while (at != b.stop && (!handler || at != b.sigreturn)) {
        snx_lookup(c, at)(c, at);
        if (frame.resume) {
            c->pc = frame.resume;
            frame.resume = 0;
        }
        at = c->pc;
    }
    t->dispatch = outer;
}

uint64_t bridge_call(uint64_t fn, const uint64_t* args, unsigned count) {
    CPU* c = bridge_cpu();
    /* the caller's guest state that the callee may change: a host function called from guest code calls back into
       it, and returns to its own caller after */
    uint64_t pc = c->pc, lr = c->x[30];
    for (unsigned i = 0; i < count && i < 8; ++i) c->x[i] = args[i];
    c->x[30] = b.stop;
    hle_locale_enter();
    signals_enter();
    run_guest(c, fn, false);
    signals_leave();
    hle_locale_leave();
    uint64_t result = c->x[0];
    c->pc = pc;
    c->x[30] = lr;
    return result;
}

uint64_t bridge_guest_of_host(uintptr_t host) {
    uintptr_t best = 0;
    uint64_t guest = 0;
    for (Module* m = atomic_load_explicit(&b.modules, memory_order_acquire); m; m = m->next) {
        for (size_t i = 0; i < m->count; ++i) {
            uint64_t a = m->addresses[i];
            uintptr_t f = (uintptr_t)atomic_load_explicit(&m->functions[i], memory_order_relaxed);
            if (f && f <= host && f > best) {
                best = f;
                guest = a;
            }
        }
    }
    return guest;
}

uint64_t bridge_sigreturn(void) {
    return b.sigreturn;
}

bool bridge_run_handler(CPU* c) {
    run_guest(c, c->pc, true);
    return c->pc == b.sigreturn;
}

/* mprotect operates on whole pages, while ELF text can start mid-page. */
bool bridge_covers_code(uint64_t address, size_t size) {
    if (!size || address < b.lo || address >= b.exports_base || size > b.exports_base - address) return false;
    bool covered = false;
    pthread_mutex_lock(&b.lock);
    for (size_t i = 0; i < b.range_count; ++i) {
        const CodeRange* r = &b.ranges[i];
        if (covers_pages(r, address, address + size)) {
            covered = true;
            break;
        }
    }
    pthread_mutex_unlock(&b.lock);
    return covered;
}

bool bridge_is_guest_code(uint64_t address) {
#ifdef __ANDROID__
    /* ART also asks about direct method pointers before their first call.
       Recognize only the guest's executable mappings, never host stubs.
       The trampoline re-enters dispatch and validates the current bytes. */
    if (b.hybrid && (address < b.lo || address >= b.hi)) return dynamic_executable(address);
#endif
    if ((address & 3) || address < b.lo || address >= b.exports_base) return false;
    pthread_mutex_lock(&b.lock);
    const CodeRange* range = range_of(address);
    bool code = range && range->module && compiled(address);
    pthread_mutex_unlock(&b.lock);
#ifdef __ANDROID__
    if (!code && b.hybrid) code = dynamic_executable(address);
#endif
    return code;
}
