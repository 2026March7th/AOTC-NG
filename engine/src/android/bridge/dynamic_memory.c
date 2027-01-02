/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Only mappings made on behalf of this guest can become dynamic text.
   PROT_EXEC is guest metadata. The host can read the ARM words but can
   never branch to them. Serialize snapshots with mapping transitions,
   without holding the lock while compiling or running guest code. */
#include "android/bridge/dynamic_memory.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct {
    uint64_t lo, hi, generation;
    int prot;
} Span;

static struct {
    pthread_mutex_t lock;
    Span* spans;
    size_t count, capacity;
    uint64_t generation, page;
} memory = {.lock = PTHREAD_MUTEX_INITIALIZER};

_Atomic uint64_t dynamic_epoch = 1;

/* First interval whose end lies beyond addr. Intervals are disjoint. */
static size_t find(uint64_t addr) {
    size_t lo = 0, hi = memory.count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (memory.spans[mid].hi <= addr) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static bool owns(uint64_t lo, uint64_t hi) {
    for (size_t i = find(lo); i < memory.count && memory.spans[i].lo <= lo; ++i) {
        lo = memory.spans[i].hi;
        if (lo >= hi) return true;
    }
    return false;
}

static bool overlaps(uint64_t lo, uint64_t size) {
    size_t i = find(lo);
    return lo > UINT64_MAX - size || (i < memory.count && memory.spans[i].lo < lo + size);
}

static bool executable(uint64_t lo, uint64_t hi) {
    for (size_t i = find(lo); i < memory.count && memory.spans[i].lo < hi; ++i)
        if (memory.spans[i].prot & PROT_EXEC) return true;
    return false;
}

/* A replacement needs at most two edge fragments and the new span.
   Reserve for both source and destination before changing any mappings. */
static bool reserve(void) {
    if (memory.capacity - memory.count >= 4) return true;
    if (memory.capacity > SIZE_MAX / sizeof(Span) / 2) return false;
    size_t capacity = memory.capacity ? memory.capacity * 2 : 64;
    Span* spans = realloc(memory.spans, capacity * sizeof(Span));
    if (!spans) return false;
    memory.spans = spans;
    memory.capacity = capacity;
    return true;
}

/* prot < 0 forgets the interval. A successful replacement always gives
   the affected range a new identity, including same-address reuse. */
static void replace(uint64_t lo, uint64_t hi, int prot) {
    size_t first = find(lo), end = first, n = 0;
    Span* spans = memory.spans;
    Span next[3];
    while (end < memory.count && spans[end].lo < hi) ++end;
    if (end > first && spans[first].lo < lo) {
        next[n] = spans[first];
        next[n++].hi = lo;
    }
    if (prot >= 0) next[n++] = (Span){lo, hi, ++memory.generation, prot};
    if (end > first && spans[end - 1].hi > hi) {
        next[n] = spans[end - 1];
        next[n++].lo = hi;
    }
    memmove(spans + first + n, spans + end, (memory.count - end) * sizeof(Span));
    memcpy(spans + first, next, n * sizeof(Span));
    memory.count = first + n + (memory.count - end);
}

static bool span_size(uint64_t length, uint64_t* size) {
    uint64_t mask = memory.page - 1;
    if (!length || length > UINT64_MAX - mask) return false;
    *size = (length + mask) & ~mask;
    return true;
}

/* Removing the middle of a span adds one record. Reserve before
   splitting even when the caller did not allocate a new mapping.
   If allocation fails, retire that whole span rather than leaving a
   removed page reachable. Caller holds memory.lock. */
static void forget(uint64_t lo, uint64_t hi) {
    size_t i = find(lo);
    if (i == memory.count || memory.spans[i].lo >= hi) return;
    if (memory.spans[i].lo < lo && memory.spans[i].hi > hi && !reserve()) {
        lo = memory.spans[i].lo;
        hi = memory.spans[i].hi;
    }
    if (executable(lo, hi))
        atomic_fetch_add_explicit(&dynamic_epoch, 1, memory_order_release);
    replace(lo, hi, -1);
}

/* Track an existing page range whose protection the guest changed. */
bool dynamic_track(uint64_t address, uint64_t length, int prot) {
    if (!address || !length) return false;
    int saved = errno;
    pthread_mutex_lock(&memory.lock);
    if (!memory.page) memory.page = (uint64_t)getpagesize();
    uint64_t mask = memory.page - 1;
    bool ok = !(address & mask) && !(length & mask) && length <= UINT64_MAX - address;
    if (ok && !reserve()) {
        /* The kernel may already have removed read or execute access. */
        forget(address, address + length);
        ok = false;
    }
    if (ok) {
        if (executable(address, address + length))
            atomic_fetch_add_explicit(&dynamic_epoch, 1, memory_order_release);
        replace(address, address + length, prot);
    }
    pthread_mutex_unlock(&memory.lock);
    errno = saved;
    return ok;
}

void dynamic_untrack(uint64_t address, uint64_t length) {
    if (!length || length > UINT64_MAX - address) return;
    int saved = errno;
    pthread_mutex_lock(&memory.lock);
    if (!memory.page) memory.page = (uint64_t)getpagesize();
    uint64_t mask = memory.page - 1;
    uint64_t lo = address & ~mask;
    uint64_t end = address + length;
    uint64_t hi = end > UINT64_MAX - mask ? UINT64_MAX : (end + mask) & ~mask;
    forget(lo, hi);
    pthread_mutex_unlock(&memory.lock);
    errno = saved;
}

bool dynamic_tracked(uint64_t address, uint64_t size) {
    if (!size || size > UINT64_MAX - address) return false;
    pthread_mutex_lock(&memory.lock);
    bool tracked = overlaps(address, size);
    pthread_mutex_unlock(&memory.lock);
    return tracked;
}

bool dynamic_contains(uint64_t address, uint64_t size) {
    if (!address || !size || address > UINT64_MAX - size) return false;
    pthread_mutex_lock(&memory.lock);
    size_t i = find(address);
    bool ok = i < memory.count && memory.spans[i].lo <= address &&
              memory.spans[i].hi >= address + size && (memory.spans[i].prot & PROT_READ);
    pthread_mutex_unlock(&memory.lock);
    return ok;
}

bool dynamic_region(uint64_t address, uint64_t* lo, uint64_t* hi) {
    if (!address) return false;
    pthread_mutex_lock(&memory.lock);
    size_t i = find(address);
    bool ok = i < memory.count && memory.spans[i].lo <= address && address < memory.spans[i].hi &&
              (memory.spans[i].prot & PROT_READ);
    if (ok) {
        *lo = memory.spans[i].lo;
        *hi = memory.spans[i].hi;
    }
    pthread_mutex_unlock(&memory.lock);
    return ok;
}

static int host_prot(int prot) {
    return prot & PROT_EXEC ? (prot & ~PROT_EXEC) | PROT_READ : prot;
}

static long map_guest(const uint64_t a[6], uint64_t size, bool libc_call) {
    int prot = (int)a[2], flags = (int)a[3];
    bool anon = (flags & MAP_ANONYMOUS) && (flags & (MAP_PRIVATE | MAP_SHARED)) == MAP_PRIVATE;
    /* V8 remaps file-backed code pages read-execute through libc mmap. */
    bool file_exec = libc_call && !(flags & MAP_ANONYMOUS) &&
                     (flags & (MAP_PRIVATE | MAP_SHARED)) == MAP_PRIVATE && (prot & PROT_EXEC);
    if ((prot & PROT_EXEC) && (!(anon || file_exec) || (prot & ~(PROT_EXEC | PROT_READ | PROT_WRITE)))) return -EACCES;
    if ((flags & MAP_FIXED) && (!libc_call || (prot & PROT_EXEC)) && !owns(a[0], a[0] + size)) return -EACCES;
    void* p = mmap((void*)(uintptr_t)a[0], size, host_prot(prot), flags, (int)a[4], (off_t)a[5]);
    if (p == MAP_FAILED) return -errno;
    uint64_t lo = (uintptr_t)p;
    if (anon || file_exec || (flags & MAP_FIXED))
        replace(lo, lo + size, anon || file_exec ? prot : -1);
    return (long)lo;
}

static long remap_guest(const uint64_t a[6], uint64_t old_size) {
    uint64_t new_size;
    if (!span_size(a[2], &new_size)) return -EINVAL;
    int flags = (int)a[3];
    if (flags & ~(MREMAP_MAYMOVE | MREMAP_FIXED)) return -EINVAL;
    if ((flags & MREMAP_FIXED) && (a[4] > UINT64_MAX - new_size || !owns(a[4], a[4] + new_size))) return -EACCES;
    size_t i = find(a[0]);
    if (i == memory.count || a[0] < memory.spans[i].lo || a[0] + old_size > memory.spans[i].hi) return -EFAULT;
    int prot = memory.spans[i].prot;
    /* A non-executable source can replace an executable destination. */
    if ((flags & MREMAP_FIXED) && !(prot & PROT_EXEC) && executable(a[4], a[4] + new_size))
        atomic_fetch_add_explicit(&dynamic_epoch, 1, memory_order_release);
    void* p = mremap((void*)(uintptr_t)a[0], old_size, new_size, flags, (void*)(uintptr_t)a[4]);
    if (p == MAP_FAILED) return -errno;
    replace(a[0], a[0] + old_size, -1);
    replace((uintptr_t)p, (uintptr_t)p + new_size, prot);
    return (long)(uintptr_t)p;
}

bool dynamic_memory(long nr, const uint64_t a[6], bool libc_call, long* result) {
    if (nr != DYN_MAP && nr != DYN_UNMAP && nr != DYN_PROTECT && nr != DYN_REMAP && nr != DYN_ADVISE)
        return false;
    int saved = errno;
    pthread_mutex_lock(&memory.lock);
    if (!memory.page) memory.page = (uint64_t)getpagesize();
    bool handled = true;
    uint64_t lo = a[0], size;
    int prot = (int)a[2];
    if (!span_size(a[1], &size) || lo > UINT64_MAX - size || (nr != DYN_MAP && lo % memory.page)) {
        if (!a[1] && nr == DYN_PROTECT && !(lo % memory.page)) *result = 0;
        else *result = -EINVAL;
        goto done;
    }
    uint64_t hi = lo + size;
    /* Withdraw direct links before the kernel can change an existing page.
       The lock serializes snapshot publication with the transition. */
    if ((nr != DYN_MAP || (a[3] & MAP_FIXED)) && executable(lo, hi))
        atomic_fetch_add_explicit(&dynamic_epoch, 1, memory_order_release);
    if (nr == DYN_MAP && !libc_call && !(a[3] & MAP_ANONYMOUS)) {
        /* File descriptors for a raw SVC belong to the guest kernel. */
        if ((prot & PROT_EXEC) || (a[3] & MAP_FIXED)) *result = -EACCES;
        else handled = false;
    } else if (nr != DYN_MAP && !overlaps(lo, size)) {
        if (nr == DYN_PROTECT && (prot & PROT_EXEC)) *result = -EACCES;
        else if (nr == DYN_REMAP && (a[3] & MREMAP_FIXED) && overlaps(a[4], a[2]))
            *result = -EACCES;
        /* Keep unrelated libc operations serialized with address reuse. */
        else if (libc_call && nr == DYN_UNMAP)
            *result = munmap((void*)(uintptr_t)lo, size) ? -errno : 0;
        else if (libc_call && nr == DYN_PROTECT)
            *result = mprotect((void*)(uintptr_t)lo, size, prot) ? -errno : 0;
        else handled = false;
    } else if (!reserve()) {
        *result = -ENOMEM;
    } else if (nr == DYN_MAP) {
        *result = map_guest(a, size, libc_call);
    } else if (nr == DYN_REMAP) {
        *result = remap_guest(a, size);
    } else if (nr == DYN_UNMAP) {
        if (!libc_call && !owns(lo, hi)) *result = -EACCES;
        else if (munmap((void*)(uintptr_t)lo, size)) *result = -errno;
        else {
            replace(lo, hi, -1);
            *result = 0;
        }
    } else if (!owns(lo, hi)) {
        *result = -EACCES;
    } else if (nr == DYN_ADVISE) {
        int advice = (int)a[2];
#ifdef MADV_FREE
        /* These are private anonymous pages. Discard now, while links are
           withdrawn. A lazy discard could change an RX word after relinking. */
        if (advice == MADV_FREE) advice = MADV_DONTNEED;
#endif
        *result = madvise((void*)(uintptr_t)lo, size, advice) ? -errno : 0;
    } else if (prot & ~(PROT_EXEC | PROT_READ | PROT_WRITE)) {
        *result = -EINVAL;
    } else if (mprotect((void*)(uintptr_t)lo, size, host_prot(prot))) {
        *result = -errno;
    } else {
        replace(lo, hi, prot);
        *result = 0;
    }
done:
    pthread_mutex_unlock(&memory.lock);
    errno = saved;
    return handled;
}

/* Caller holds memory.lock and supplies an aligned instruction address. */
static const Span* code_at(uint64_t pc) {
    size_t i = find(pc);
    if (i == memory.count || memory.spans[i].lo > pc || !(memory.spans[i].prot & PROT_EXEC)) return NULL;
    return &memory.spans[i];
}

bool dynamic_executable(uint64_t pc) {
    if (!pc || (pc & 3)) return false;
    pthread_mutex_lock(&memory.lock);
    bool ok = code_at(pc) != NULL;
    pthread_mutex_unlock(&memory.lock);
    return ok;
}

bool dynamic_fetch(uint64_t pc, DynamicImage* image) {
    if (!pc || (pc & 3)) return false;
    pthread_mutex_lock(&memory.lock);
    const Span* span = code_at(pc);
    bool ok = span != NULL;
    if (ok) {
        image->pc = pc;
        image->generation = span->generation;
        image->link_epoch = atomic_load_explicit(&dynamic_epoch, memory_order_acquire);
        image->writable = (span->prot & PROT_WRITE) != 0;
        /* Never read the next page. A writable instruction can change even
           without an IC IVAU. Compare the actual word before each dispatch. */
        size_t bytes = memory.page - pc % memory.page;
        if (bytes > sizeof image->words) bytes = sizeof image->words;
        if (image->writable) {
            image->count = 1;
            image->words[0] = __atomic_load_n((const uint32_t*)(uintptr_t)pc, __ATOMIC_ACQUIRE);
        } else {
            image->count = bytes / 4;
            memcpy(image->words, (const void*)(uintptr_t)pc, bytes);
        }
    }
    pthread_mutex_unlock(&memory.lock);
    return ok;
}

/* A compile batch may borrow more words from the same writable page.
   Each word is an independent candidate, never one multi-word snapshot. */
size_t dynamic_words(uint64_t pc, uint64_t epoch, uint32_t* words, size_t capacity) {
    if (!pc || (pc & 3) || !capacity) return 0;
    pthread_mutex_lock(&memory.lock);
    const Span* span = code_at(pc);
    size_t n = 0;
    if (span && (span->prot & PROT_WRITE) && epoch == atomic_load_explicit(&dynamic_epoch, memory_order_acquire)) {
        n = (memory.page - pc % memory.page) / 4;
        if (n > capacity) n = capacity;
        const uint32_t* p = (const uint32_t*)(uintptr_t)pc;
        for (size_t j = 0; j < n; ++j) words[j] = __atomic_load_n(p + j, __ATOMIC_ACQUIRE);
    }
    pthread_mutex_unlock(&memory.lock);
    return n;
}

bool dynamic_word_matches(uint64_t pc, uint64_t epoch, uint32_t word) {
    uint32_t current;
    return dynamic_words(pc, epoch, &current, 1) && current == word;
}

bool dynamic_same(const DynamicImage* a, const DynamicImage* b) {
    return a->pc == b->pc && a->generation == b->generation && a->count == b->count &&
           !memcmp(a->words, b->words, a->count * sizeof(uint32_t));
}
