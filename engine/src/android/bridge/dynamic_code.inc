/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Included by bridge.c on Android. Dynamic text uses the same native
   GuestFn ABI as ELF entries. Its compiler owns a separate disposable
   arena. No guest-created code can enter the persistent AOT cache. */
#include "android/bridge/dynamic_memory.h"

static bool touches_window(uint64_t addr, uint64_t size) {
    return addr < b.hi && (addr >= b.lo || size > b.lo - addr);
}

bool bridge_dynamic_memory(long nr, const uint64_t a[6], bool libc_call, long* result) {
    if (!b.hybrid) return false;
    if (nr == DYN_REMAP && (a[3] & MREMAP_FIXED) && touches_window(a[4], a[2])) {
        *result = -EACCES;
        return true;
    }
    if ((nr != DYN_MAP || (a[3] & MAP_FIXED)) && touches_window(a[0], a[1])) {
        /* An operation spanning both domains cannot be made atomic by
           applying half to the ELF loader and half to the guest map. */
        if (a[0] < b.lo || a[1] > b.hi - a[0]) {
            *result = -EACCES;
            return true;
        }
        return false;
    }
    return dynamic_memory(nr, a, libc_call, result);
}

enum { DYNAMIC_UNITS = 512, DYNAMIC_BUCKETS = 1024 };
typedef struct DynamicUnit {
    DynamicImage image;
    struct snx_recompiled* object;
    GuestFn fn;
    struct DynamicUnit* next;
} DynamicUnit;

typedef struct {
    struct snx_recompiler* compiler;
    DynamicUnit* buckets[DYNAMIC_BUCKETS];
    size_t count, users;
    DynamicUnit units[DYNAMIC_UNITS];
} DynamicArena;

static struct {
    pthread_mutex_t lock;
    DynamicArena* arena;
    uint64_t translations, calls, changes;
} dynamic = {.lock = PTHREAD_MUTEX_INITIALIZER};

__attribute__((visibility("default")))
void aotc_dynamic_stats(uint64_t* translations, uint64_t* calls, uint64_t* changes) {
    pthread_mutex_lock(&dynamic.lock);
    *translations = dynamic.translations;
    *calls = dynamic.calls;
    *changes = dynamic.changes;
    pthread_mutex_unlock(&dynamic.lock);
}

/* A nested call may retire the arena containing its own return address.
   Reclaim only after all executing users return. */
static void release_arena(DynamicArena* arena) {
    if (arena == dynamic.arena || arena->users) return;
    for (size_t i = 0; i < arena->count; ++i) snx_recompiled_free(arena->units[i].object);
    snx_recompiler_free(arena->compiler);
    free(arena);
}

static DynamicArena* new_arena(void) {
    DynamicArena* arena = calloc(1, sizeof *arena);
    if (!arena) return NULL;
    arena->compiler = snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE);
    if (!arena->compiler || snx_recompiler_set_a64_target(arena->compiler, SNX_RECOMPILER_A64_ANDROID)) {
        release_arena(arena);
        return NULL;
    }
    aotc_sparse(arena->compiler);
    DynamicArena* old = dynamic.arena;
    dynamic.arena = arena;
    if (old) release_arena(old);
    return arena;
}

/* The newest entry for a PC supersedes all its previous versions. A
   changed word cannot revive a stale pointer by changing back later. */
static GuestFn resolve_dynamic(const DynamicImage* image) {
    uint64_t pc = image->pc;
    size_t slot = ((pc >> 2) ^ (pc >> 12)) % DYNAMIC_BUCKETS;
    DynamicArena* arena = dynamic.arena;
    if (arena) {
        for (DynamicUnit* u = arena->buckets[slot]; u; u = u->next) {
            if (u->image.pc != pc) continue;
            if (dynamic_same(&u->image, image)) return u->fn;
            ++dynamic.changes;
            break;
        }
    }
    if (!arena || arena->count == DYNAMIC_UNITS) arena = new_arena();
    if (!arena) return NULL;
    struct snx_code_range range = {pc, image->words, image->count * sizeof(uint32_t)};
    compiler_lock();
    struct snx_recompiled* object = aotc_recover(arena->compiler, &range, pc);
    pthread_mutex_unlock(&b.lock);
    if (!object) {
        bdiag("DYNAMIC_COMPILE_FAILED %s", snx_recompiler_error(arena->compiler));
        return NULL;
    }
    const uint64_t* addresses;
    const _Atomic GuestFn* functions;
    size_t count = aotc_entries(object, &addresses, &functions);
    if (!count || addresses[0] != pc || !atomic_load_explicit(&functions[0], memory_order_acquire)) {
        snx_recompiled_free(object);
        return NULL;
    }
    DynamicUnit* u = &arena->units[arena->count++];
    u->image = *image;
    u->object = object;
    u->fn = atomic_load_explicit(&functions[0], memory_order_acquire);
    u->next = arena->buckets[slot];
    arena->buckets[slot] = u;
    ++dynamic.translations;
    if (profile && (dynamic.translations <= 4 || !(dynamic.translations & (dynamic.translations - 1))))
        aotc_logf(4, "aotc-diag", "DYNAMIC", "translations=%llu calls=%llu changes=%llu words=%zu",
                   (unsigned long long)dynamic.translations, (unsigned long long)dynamic.calls,
                   (unsigned long long)dynamic.changes, image->count);
    return u->fn;
}

static bool dispatch_dynamic(CPU* c, uint64_t pc, int saved_errno) {
    DynamicImage image = {0}, current = {0};
    if (!dynamic_fetch(pc, &image)) return false;
    Dispatch* frame = ((Thread*)c->thread)->dispatch;
    if (frame && frame->top > (uintptr_t)&frame + (256u << 10)) {
        frame->resume = pc;
        c->pc = b.stop;
        errno = saved_errno;
        return true;
    }
    pthread_mutex_lock(&dynamic.lock);
    GuestFn fn = NULL;
    for (;;) {
        fn = resolve_dynamic(&image);
        if (!fn || !dynamic_fetch(pc, &current)) {
            pthread_mutex_unlock(&dynamic.lock);
            return false;
        }
        /* A writer or a replacement could win while the compiler ran.
           The last validated fetch defines the instruction being run. */
        if (dynamic_same(&image, &current)) break;
        image = current;
    }
    DynamicArena* arena = dynamic.arena;
    ++arena->users;
    ++dynamic.calls;
    pthread_mutex_unlock(&dynamic.lock);
    errno = saved_errno;
    fn(c, pc);
    int after = errno;
    pthread_mutex_lock(&dynamic.lock);
    --arena->users;
    release_arena(arena);
    pthread_mutex_unlock(&dynamic.lock);
    errno = after;
    return true;
}
