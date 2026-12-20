/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* The native bridge's core (bridge.h). The JIT follows the GNU ABI runtime's (src/gnuabi/runtime/jit.c), with a lock:
   guest threads are host threads here, and one compiles at a time while the others that miss wait for it */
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
/* Limit one compilation to the current block. Reuse published callees through
   the dispatch table. The core cache key includes the actual function set. */
#define JIT_BLOCK     ((uint64_t)64 << 10)
#define JIT_STEP      65536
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

/* The fault handler walks compiled modules without taking the JIT lock.
   Publish a fully initialized node, never a reallocating array. */
typedef struct Module {
    uint64_t lo, hi;
    const uint64_t* addresses;
    const _Atomic GuestFn* functions;
    size_t count;
    struct snx_recompiled* code; /* owns the descriptor for the life of the process */
    struct Module* next;
    /* Only accessed under b.lock. Generated code can be republished after
       a permission change if the source instructions still match. */
    struct Module* live;
    unsigned char* source;
} Module;

typedef struct {
    uint64_t address;
    size_t size;
    Module* units;
    bool generated, suspended;
} CodeRange;

static struct {
    unsigned char* window; /* the reservation; a guest address is its host address */
    uint64_t lo, hi;       /* the window's guest addresses */
    uint64_t next;         /* the first free address for a library */
    _Atomic GuestFn* table;
    struct snx_recompiler* recompiler;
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
    pthread_mutex_t lock; /* the JIT, the exports and the ranges */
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
    unsigned char* stack;
    GuestSignals signals;
    /* bionic's TLS slots on arm64: TPIDR_EL0 points to slot 0, and slot -1 is bionic's own (tls_defines.h) */
    uint64_t tls[1 + 8];
} Thread;
static _Thread_local Thread* t_thread;

#include "android/bridge/log.h"
#define bdiag(...) aotc_logf(6, "aotc-fatal", NULL, __VA_ARGS__)
/* The Android adapter in scripts/recompiler.patch returns sparse entry tables.
   Only the bridge's dispatch table is needed for snx_recompile_from modules. */
void aotc_sparse(struct snx_recompiler*);
size_t aotc_entries(const struct snx_recompiled*, const uint64_t**, const _Atomic GuestFn**);

/* ---- the JIT ---- */

static int compiled(void* context, uint64_t address) {
    (void)context;
    return !(address & 3) && address >= b.lo && address < b.hi &&
           atomic_load_explicit(&b.table[(address - b.lo) >> 2], memory_order_relaxed);
}

static CodeRange* range_of(uint64_t pc) {
    for (size_t i = 0; i < b.range_count; ++i)
        if (pc >= b.ranges[i].address && pc - b.ranges[i].address < b.ranges[i].size) return &b.ranges[i];
    return NULL;
}

/* the code at pc compiled, with the lock held: false when it can't be */
typedef struct {
    uint64_t lo, hi;
} Block;
static int skip_callee(void* context, uint64_t address) {
    const Block* block = context;
    return address < block->lo || address >= block->hi || compiled(NULL, address);
}

/* Do not clear an entry subsequently replaced by a different unit. Restore
   newer units first and never overwrite their entries with older ones. */
static void publish(Module* m, bool enable) {
    for (size_t i = 0; i < m->count; ++i) {
        uint64_t a = m->addresses[i];
        if (a < m->lo || a >= m->hi || (a & 3)) continue;
        GuestFn f = atomic_load_explicit(&m->functions[i], memory_order_relaxed);
        if (!f) continue;
        GuestFn expected = enable ? NULL : f;
        atomic_compare_exchange_strong(&b.table[(a - b.lo) >> 2], &expected, enable ? f : NULL);
    }
}

/* One module for a statically discovered set of ELF entries, or a single dispatch miss.
   Both paths publish through the same table and share the object cache. */
static bool translate(const uint64_t* entries, size_t count, bool ahead) {
    uint64_t pc = entries[0];
    if (pc < b.lo || pc >= b.exports_base || (pc & 3)) return false;
    CodeRange* r = range_of(pc);
    if (!r || r->suspended) {
        bdiag("COMPILE_NO_RANGE pc=0x%llx (not in any bridge_add_code range)", (unsigned long long)pc);
        return false;
    }
    /* the library's tables cover at most 1 GiB: the part of the range around pc */
    struct snx_code_range range = {r->address, (const void*)(uintptr_t)r->address, r->size};
    /* Keep generated traces local. A single branch into another JIT trace
       can otherwise pull most of a VM's code buffer into each translation. */
    const size_t most = r->generated ? 4096 : (size_t)1 << 30;
    if (range.size > most) {
        uint64_t start = pc - (pc - r->address) % (r->generated ? most : most / 2);
        range.address = start;
        range.code = (const void*)(uintptr_t)start;
        range.size = r->address + r->size - start < most ? (size_t)(r->address + r->size - start) : most;
    }
    double started = b.verbose ? snx_seconds() : 0;
    /* before the compile too: a unit that crashes the compile is the last one said */
    const char* mode = ahead ? "AOT" : "JIT";
    if (b.verbose) fprintf(stderr, "scarletnx-android: %s 0x%llx: compiling\n", mode, (unsigned long long)pc);
    Block block = {pc & ~(JIT_BLOCK - 1), (pc & ~(JIT_BLOCK - 1)) + JIT_BLOCK};
    if (ahead) block = (Block){range.address, range.address + range.size};
    struct snx_recompiled* m = snx_recompile_from(b.recompiler, &range, 1, entries, count,
                                                  ahead ? 16384 : JIT_STEP, skip_callee, &block);
    if (!m) {
        if (ahead) {
            aotc_logf(5, "aotc-diag", "AOT", "deferred: %s", snx_recompiler_error(b.recompiler));
            return false;
        }
        bdiag("COMPILE_FAIL pc=0x%llx range=0x%llx+0x%llx: %s", (unsigned long long)pc,
              (unsigned long long)r->address, (unsigned long long)r->size,
              snx_recompiler_error(b.recompiler));
        return false;
    }
    uint64_t lo, hi;
    snx_recompiled_range(m, &lo, &hi);
    Module* module = snx_alloc(sizeof *module);
    module->lo = lo;
    module->hi = hi;
    module->code = m;
    module->count = aotc_entries(m, &module->addresses, &module->functions);
    module->source = NULL;
    if (r->generated && hi > lo && lo >= range.address && hi <= range.address + range.size) {
        module->source = malloc(hi - lo);
        if (module->source) memcpy(module->source, (const void*)(uintptr_t)lo, hi - lo);
    }
    module->live = r->units;
    r->units = module;
    module->next = atomic_load_explicit(&b.modules, memory_order_relaxed);
    atomic_store_explicit(&b.modules, module, memory_order_release);
    publish(module, true);
    if (b.verbose)
        fprintf(stderr, "scarletnx-android: %s 0x%llx: 0x%llx-0x%llx, %.2f s\n", mode, (unsigned long long)pc,
                (unsigned long long)lo, (unsigned long long)hi, snx_seconds() - started);
    return compiled(NULL, pc);
}

static bool compile(uint64_t pc) {
    return translate(&pc, 1, false);
}

static int compare_entry(const void* x, const void* y) {
    uint64_t a = *(const uint64_t*)x, b = *(const uint64_t*)y;
    return (a > b) - (a < b);
}

void bridge_precompile(uint64_t address, const uint64_t* entries, size_t count) {
    if (!count || count > BRIDGE_ENTRY_LIMIT) return;
    pthread_mutex_lock(&b.lock);
    CodeRange* r = range_of(address);
    if (r && !r->generated && !r->suspended && r->address == address && r->size <= ((size_t)1 << 30)) {
        uint64_t hints[BRIDGE_ENTRY_LIMIT];
        size_t n = 0, unique = 0;
        for (size_t i = 0; i < count; ++i) {
            uint64_t pc = entries[i];
            if (!(pc & 3) && pc - address < r->size && !compiled(NULL, pc)) hints[n++] = pc;
        }
        qsort(hints, n, sizeof *hints, compare_entry);
        for (size_t i = 0; i < n; ++i)
            if (!i || hints[i] != hints[i - 1]) hints[unique++] = hints[i];
        if (unique) {
            translate(hints, unique, true);
            size_t ready = 0;
            for (size_t i = 0; i < unique; ++i) ready += compiled(NULL, hints[i]) != 0;
            aotc_logf(4, "aotc-diag", "AOT", "ready=%zu roots=%zu", ready, unique);
        }
    }
    pthread_mutex_unlock(&b.lock);
}

/* a guest address with no function in the table */
static void miss(CPU* c, u64 pc) {
    pthread_mutex_lock(&b.lock);
    GuestFn entry = NULL;
    if (compiled(NULL, pc) || compile(pc))
        entry = atomic_load_explicit(&b.table[(pc - b.lo) >> 2], memory_order_relaxed);
    pthread_mutex_unlock(&b.lock);
    if (!entry) {
        bdiag("NO_CODE guest jumped to 0x%llx (no code) from LR 0x%llx",
              (unsigned long long)pc, (unsigned long long)c->x[30]);
        abort();
    }
    entry(c, pc);
}

/* an undefined instruction is the guest's SIGILL, as on Linux: OpenSSL's CPU probes (armcap.c) run an instruction
   of each extension under a SIGILL handler that longjmps out, and take the extensions that did not fault */
static void undef(CPU* c, u64 pc, u32 word) {
    c->pc = pc;
    if (signals_fault(c, SNX_SIGILL, SNX_ILL_ILLOPC, pc)) return;
    char what[64];
    snx_a64_word_text(word, what, sizeof what);
    bdiag("UNDEF_INST 0x%08x at 0x%llx: %s", (unsigned)word, (unsigned long long)pc, what);
    abort();
}
static void guest_brk(CPU* c, u64 pc, u32 imm) {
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
    signals_check(c);
}

/* ---- exports ---- */

static void call_export(CPU* c, u64 entry) {
    Export* e = &b.exports[(entry - b.exports_base) >> 2];
    signals_in_export(entry);
    hle_errno_begin();
    if (e->blocks) {
        int parked = signals_park(c);
        e->handler(c, e->data);
        signals_unpark(parked);
    } else
        e->handler(c, e->data);
    hle_errno_end();
    signals_in_export(0);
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

bool bridge_init(const char* cache, char* error, size_t error_size) {
    if (b.window) return true;
    /* before anything of the bridge is kept: b.window says it started, and a start that failed is tried whole again */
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
    if (!w || !t || !e) {
        snprintf(error, error_size, "cannot reserve the native bridge's code window");
        if (w) plat_mem_release(w, WINDOW_SIZE);
        if (t) plat_mem_release(t, TABLE_BYTES);
        if (e) plat_mem_release(e, EXPORTS_MAX * sizeof(Export));
        snx_recompiler_free(recompiler);
        return false;
    }
    aotc_sparse(recompiler);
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
    if (cache && snx_recompiler_set_cache(b.recompiler, cache))
        fprintf(stderr, "scarletnx-android: %s; compiling without a cache\n", snx_recompiler_error(b.recompiler));
    snx_runtime_defaults(&b.rt);
    b.rt.svc = svc;
    b.rt.undef = undef;
    b.rt.brk = guest_brk;
    b.rt.miss = miss;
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
    if (!size || !align || (align & (align - 1)) || align > WINDOW_SIZE) return 0;
    pthread_mutex_lock(&b.lock);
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

void bridge_add_code(uint64_t address, size_t size) {
    if (!size || address < b.lo || address >= b.exports_base || size > b.exports_base - address) return;
    pthread_mutex_lock(&b.lock);
    append_range((CodeRange){.address = address, .size = size});
    pthread_mutex_unlock(&b.lock);
}

/* LuaJIT toggles a whole buffer between RW and RX to append a trace.
   Withdraw entry points while the buffer is writable. On RX only retire
   units whose instructions changed. In-flight host code stays mapped. */
static void protect_range(CodeRange* r, bool executable) {
    Module** link = &r->units;
    while (*link) {
        Module* m = *link;
        bool keep = m->source && (!executable ||
                    !memcmp(m->source, (const void*)(uintptr_t)m->lo, m->hi - m->lo));
        if (!r->suspended && (!keep || !executable)) publish(m, false);
        if (keep) {
            if (r->suspended && executable) publish(m, true);
            link = &m->live;
        } else {
            *link = m->live;
            free(m->source);
            m->source = NULL;
        }
    }
    r->suspended = !executable;
}

void bridge_remap_code(uint64_t address, size_t size, bool executable, bool protect) {
    if (!size || address < b.lo || address >= b.exports_base || size > b.exports_base - address) return;
    uint64_t end = address + size;
    pthread_mutex_lock(&b.lock);
    for (size_t i = b.range_count; i-- > 0;) {
        CodeRange r = b.ranges[i];
        uint64_t limit = r.address + r.size;
        if (address >= limit || end <= r.address) continue;
        if (protect && r.generated && address == r.address && end == limit) {
            protect_range(&b.ranges[i], executable);
            pthread_mutex_unlock(&b.lock);
            return;
        }
        b.ranges[i] = b.ranges[--b.range_count];
        CodeRange left = r, right = r;
        left.units = right.units = NULL;
        for (Module* m = r.units; m;) {
            Module* next = m->live;
            CodeRange* side = m->hi <= address ? &left : m->lo >= end ? &right : NULL;
            if (side) {
                m->live = side->units;
                side->units = m;
            } else {
                if (!r.suspended) publish(m, false);
                free(m->source);
                m->source = NULL;
            }
            m = next;
        }
        if (address > r.address) {
            left.size = address - r.address;
            append_range(left);
        }
        if (limit > end) {
            right.address = end;
            right.size = limit - end;
            append_range(right);
        }
    }
    if (executable) append_range((CodeRange){.address = address, .size = size, .generated = true});
    pthread_mutex_unlock(&b.lock);
}

void bridge_map_code(uint64_t address, const void* code, size_t size) {
    size_t span = (size + 0xfff) & ~(size_t)0xfff;
    if (plat_mem_commit((void*)(uintptr_t)address, span)) return;
    memcpy((void*)(uintptr_t)address, code, size);
    plat_mem_protect((void*)(uintptr_t)address, span, HOST_READ);
    bridge_add_code(address, (size + 3) & ~(size_t)3);
}

uint64_t bridge_stack_guard(void) {
    return b.guard;
}

/* ---- threads and calls ---- */

static void thread_end(void* what) {
    Thread* t = what;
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
    t->tls[1 + 5] = b.guard;          /* TLS_SLOT_STACK_GUARD */
    t->tls[1 + 1] = plat_tid(); /* TLS_SLOT_THREAD_ID: bionic keeps its pthread there, read through its API */
    CPU* c = &t->cpu;
    c->mem = NULL;
    c->rt = &b.rt;
    c->disp = b.table;
    c->code_lo = b.lo;
    c->code_hi = b.hi;
    c->thread = t;
    c->tpidr = (uint64_t)(uintptr_t)&t->tls[1];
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
    Thread* t = c->thread;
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

bool bridge_is_guest_code(uint64_t address) {
    if ((address & 3) || address < b.lo || address >= b.exports_base) return false;
    pthread_mutex_lock(&b.lock);
    const CodeRange* range = range_of(address);
    bool code = range && !range->suspended;
    pthread_mutex_unlock(&b.lock);
    return code;
}

void bridge_prepare(uint64_t address) {
    if (address < b.lo || address >= b.exports_base || compiled(NULL, address)) return;
    pthread_mutex_lock(&b.lock);
    if (!compiled(NULL, address)) compile(address);
    pthread_mutex_unlock(&b.lock);
}
