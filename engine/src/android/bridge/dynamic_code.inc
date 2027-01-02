/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Included by bridge.c on Android. Dynamic text uses the same native
   GuestFn ABI as ELF entries. Its compiler owns a separate disposable
   arena. No guest-created code can enter the persistent AOT cache. */
#include "android/bridge/dynamic_memory.h"

static bool touches_window(uint64_t addr, uint64_t size) {
    return addr < b.hi && (addr >= b.lo || size > b.lo - addr);
}

bool bridge_dynamic_memory(long nr, const uint64_t a[6], bool libc_call, long* result) {
    if (!b.hybrid) {
        /* Static and cache-only modes cannot serve new executable memory.
           Reasserting RX on existing ELF text is still valid. */
        if ((a[2] & PROT_EXEC) && (nr == DYN_MAP ||
            (nr == DYN_PROTECT && ((a[2] & PROT_WRITE) || !bridge_covers_code(a[0], a[1]))))) {
            *result = -EACCES;
            return true;
        }
        return false;
    }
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

/* Start with one 4 KiB instruction page. Grow only when replacing a
   full arena. Never resize a live arena: callers can still refer to it. */
enum { INITIAL_UNITS = 1024, MAX_UNITS = 4096, DYNAMIC_BUCKETS = 2048 };
typedef struct DynamicUnit {
    DynamicImage image;
    struct snx_recompiled* object;
    GuestFn fn;
    struct DynamicUnit* next;
} DynamicUnit;

typedef struct {
    struct snx_recompiler* compiler;
    DynamicUnit* buckets[DYNAMIC_BUCKETS];
    size_t count, capacity, users;
    DynamicUnit units[];
} DynamicArena;

static struct {
    pthread_mutex_t lock;
    DynamicArena* arena;
    uint64_t translations, changes;
    _Atomic uint64_t calls;
} dynamic = {.lock = PTHREAD_MUTEX_INITIALIZER};

__attribute__((visibility("default")))
void aotc_dynamic_stats(uint64_t* translations, uint64_t* calls, uint64_t* changes) {
    pthread_mutex_lock(&dynamic.lock);
    *translations = dynamic.translations;
    *calls = atomic_load_explicit(&dynamic.calls, memory_order_relaxed);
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

/* One reference per thread with active links. On a nested miss the old
   arena can still contain the return address of a linked call. */
enum { LINK_COUNT = 1024 };
typedef struct {
    uint64_t pc, epoch;
    GuestFn fn;
    uint32_t word;
    bool writable;
} DynamicLink;
typedef struct DynamicLinks {
    DynamicArena* owner;
    unsigned depth;
    DynamicLink slots[LINK_COUNT];
} DynamicLinks;

static void drop_links(DynamicLinks* links) {
    if (!links) return;
    pthread_mutex_lock(&dynamic.lock);
    --links->owner->users;
    release_arena(links->owner);
    pthread_mutex_unlock(&dynamic.lock);
    free(links);
}

static size_t link_slot(uint64_t pc) {
    return ((pc >> 2) ^ (pc >> 12)) % LINK_COUNT;
}

static void link_dynamic(Thread* t, const DynamicImage* image, GuestFn fn) {
    if (!image->link_epoch) return;
    if (!t->links) t->links = calloc(1, sizeof *t->links);
    DynamicLinks* links = t->links;
    if (!links) return;
    if (links->owner != dynamic.arena) {
        if (links->depth) return;
        if (links->owner) {
            --links->owner->users;
            release_arena(links->owner);
        }
        memset(links->slots, 0, sizeof links->slots);
        links->owner = dynamic.arena;
        ++links->owner->users;
    }
    links->slots[link_slot(image->pc)] =
        (DynamicLink){image->pc, image->link_epoch, fn, image->words[0], image->writable};
}

static void dynamic_flush(CPU* c, uint64_t addr) {
    if (addr < c->code_lo || addr >= c->code_hi)
        atomic_fetch_add_explicit(&dynamic_epoch, 1, memory_order_release);
}

static void miss(CPU* c, u64 pc);

static inline void count_dynamic(bool linked) {
    atomic_fetch_add_explicit(&dynamic.calls, 1, memory_order_relaxed);
    if (profile) {
        profile_count(&profile->jit, 1);
        profile_count(&profile->dynamic_calls, 1);
        if (linked) profile_count(&profile->dynamic_links, 1);
    }
}

/* The generated BLR already supplies the same CPU and PC as an ELF entry.
   An RX hit needs no lock. An RWX hit must still observe a guest store,
   including a store in the immediately preceding instruction. */
static void hybrid_miss(CPU* c, u64 pc) {
    Thread* t = c->thread;
    DynamicLinks* links = t->links;
    if (links) {
        const DynamicLink* link = &links->slots[link_slot(pc)];
        Dispatch* frame = t->dispatch;
        if (link->pc == pc && link->fn && link->epoch == atomic_load_explicit(&dynamic_epoch, memory_order_acquire)
            && (!frame || frame->top <= (uintptr_t)&frame + (256u << 10))
            && (!link->writable || dynamic_word_matches(pc, link->epoch, link->word))) {
            ++links->depth;
            count_dynamic(true);
            link->fn(c, pc);
            --links->depth;
            return;
        }
    }
    miss(c, pc);
}

static DynamicArena* new_arena(void) {
    DynamicArena* old = dynamic.arena;
    size_t capacity = old ? old->capacity * 2 : INITIAL_UNITS;
    if (capacity > MAX_UNITS) capacity = MAX_UNITS;
    DynamicArena* arena;
    for (;;) {
        arena = calloc(1, sizeof *arena + capacity * sizeof(DynamicUnit));
        if (arena) break;
        if (capacity == INITIAL_UNITS) return NULL;
        capacity /= 2;
    }
    arena->capacity = capacity;
    arena->compiler = snx_recompiler_new(SNX_RECOMPILER_FLAG_NATIVE);
    if (!arena->compiler || snx_recompiler_set_a64_target(arena->compiler, SNX_RECOMPILER_A64_ANDROID)) {
        release_arena(arena);
        return NULL;
    }
    aotc_sparse(arena->compiler);
    dynamic.arena = arena;
    if (old) release_arena(old);
    return arena;
}

static size_t dynamic_slot(uint64_t pc) {
    return ((pc >> 2) ^ (pc >> 12)) % DYNAMIC_BUCKETS;
}

static DynamicUnit* latest(DynamicArena* arena, uint64_t pc) {
    for (DynamicUnit* u = arena->buckets[dynamic_slot(pc)]; u; u = u->next)
        if (u->image.pc == pc) return u;
    return NULL;
}

/* Amortize backend setup over a straight-line prefix on first discovery.
   Stop after the first non-integer-data-processing instruction (notably
   before speculating past a store). An existing PC is never recompiled
   just because its neighbour changed. */
static size_t candidate_words(DynamicArena* arena, const DynamicImage* image, uint32_t words[16]) {
    size_t limit = arena->capacity - arena->count;
    if (limit > 16) limit = 16;
    size_t n = dynamic_words(image->pc, image->link_epoch, words, limit);
    if (!n || words[0] != image->words[0]) return 1;
    for (size_t i = 1; i < n; ++i) {
        unsigned group = (words[i - 1] >> 25) & 15;
        if ((group != 5 && group != 8 && group != 9 && group != 13) ||
            latest(arena, image->pc + 4 * i)) return i;
    }
    return n;
}

static bool valid_entries(struct snx_recompiled* object, uint64_t pc, size_t n,
                          const _Atomic GuestFn** functions) {
    const uint64_t* addresses;
    if (!object || aotc_entries(object, &addresses, functions) < n) return false;
    for (size_t i = 0; i < n; ++i)
        if (addresses[i] != pc + 4 * i || !atomic_load_explicit(&(*functions)[i], memory_order_acquire))
            return false;
    return true;
}

/* Only the newest entry for this PC can satisfy a cache lookup. */
static GuestFn resolve_dynamic(const DynamicImage* image) {
    uint64_t pc = image->pc;
    DynamicArena* arena = dynamic.arena;
    DynamicUnit* prior = arena ? latest(arena, pc) : NULL;
    bool changed = prior != NULL;
    if (changed) {
        if (dynamic_same(&prior->image, image)) return prior->fn;
        ++dynamic.changes;
        if (profile) profile_count(&profile->dynamic_changes, 1);
    }
    if (!arena || arena->count == arena->capacity) arena = new_arena();
    if (!arena) return NULL;
    struct snx_code_range range = {pc, image->words, image->count * sizeof(uint32_t)};
    uint32_t words[16];
    size_t n = image->writable && !changed ? candidate_words(arena, image, words) : 1;
    const _Atomic GuestFn* functions;
    struct snx_recompiled* object = NULL;
    compiler_lock();
    double start = profile ? snx_seconds() : 0;
    if (n > 1) {
        object = aotc_words(arena->compiler, pc, words, n);
        if (!valid_entries(object, pc, n, &functions)) {
            snx_recompiled_free(object);
            n = 1;
        }
    }
    if (n == 1) object = aotc_recover(arena->compiler, &range, pc);
    if (profile) profile_count(&profile->dynamic_ns, elapsed_ns(start));
    pthread_mutex_unlock(&b.lock);
    if (!object) {
        bdiag("DYNAMIC_COMPILE_FAILED %s", snx_recompiler_error(arena->compiler));
        return NULL;
    }
    if (n == 1 && !valid_entries(object, pc, 1, &functions)) {
        snx_recompiled_free(object);
        return NULL;
    }
    DynamicUnit* first = &arena->units[arena->count];
    for (size_t i = 0; i < n; ++i) {
        DynamicUnit* u = &arena->units[arena->count++];
        u->image = *image;
        u->image.pc += 4 * i;
        if (i) u->image.words[0] = words[i];
        u->object = i ? NULL : object;
        u->fn = atomic_load_explicit(&functions[i], memory_order_acquire);
        size_t slot = dynamic_slot(u->image.pc);
        u->next = arena->buckets[slot];
        arena->buckets[slot] = u;
    }
    dynamic.translations += n;
    if (profile) profile_count(&profile->dynamic_builds, n);
    if (profile && (dynamic.translations <= 4 || !(dynamic.translations & (dynamic.translations - 1))))
        aotc_logf(4, "aotc-diag", "DYNAMIC", "translations=%llu calls=%llu changes=%llu words=%zu entries=%zu",
                   (unsigned long long)dynamic.translations, (unsigned long long)dynamic.calls,
                   (unsigned long long)dynamic.changes, image->count, n);
    return first->fn;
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
    link_dynamic(c->thread, &current, fn);
    ++arena->users;
    count_dynamic(false);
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
