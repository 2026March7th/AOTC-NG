/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "android/bridge/dynamic_memory.h"
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

enum { RW = PROT_READ | PROT_WRITE, RX = PROT_READ | PROT_EXEC, RWX = RW | PROT_EXEC,
       ANON = MAP_PRIVATE | MAP_ANONYMOUS };
static size_t page;
static long request(long nr, uint64_t lo, uint64_t size, uint64_t third, int flags, uint64_t dest) {
    uint64_t a[6] = {lo, size, third, flags, dest, 0};
    long result;
    errno = EBUSY;
    assert(dynamic_memory(nr, a, true, &result));
    assert(errno == EBUSY);
    return result;
}
static void protect(uint64_t lo, uint64_t size, int prot) {
    assert(!request(DYN_PROTECT, lo, size, prot, 0, 0));
}
static uint64_t allocate(size_t size, int prot) {
    long lo = request(DYN_MAP, 0, size, prot, ANON, -1);
    assert(lo > 0 && !(lo % page));
    return (uint64_t)lo;
}
static void release(uint64_t lo, size_t size) {
    assert(!request(DYN_UNMAP, lo, size, 0, 0, 0));
}

static void no_host_exec(uint64_t pc) {
    FILE* file = fopen("/proc/self/maps", "r");
    assert(file);
    char line[256], perm[5];
    unsigned long lo, hi;
    int found = 0;
    while (fgets(line, sizeof line, file)) {
        if (sscanf(line, "%lx-%lx %4s", &lo, &hi, perm) == 3 && pc >= lo && pc < hi) {
            assert(perm[0] == 'r' && perm[2] == '-');
            found = 1;
        }
    }
    fclose(file);
    assert(found);
}

static atomic_bool stop;
static void* observer(void* arg) {
    DynamicImage snapshot;
    uint64_t pc = (uintptr_t)arg;
    while (!atomic_load(&stop)) {
        if (!dynamic_fetch(pc, &snapshot)) continue;
        assert(snapshot.words[0] == 41 || snapshot.words[0] == 42);
        /* Protection can change between taking a snapshot and validating. */
        if (dynamic_word_matches(pc, snapshot.link_epoch, snapshot.words[0])) assert(snapshot.writable);
    }
    return NULL;
}

int main(void) {
    page = (size_t)getpagesize();
    DynamicImage a, b, end;
    uint64_t lo = allocate(3 * page, RW);
    uint64_t pc = lo + page;
    uint32_t* words = (uint32_t*)(uintptr_t)pc;
    words[0] = 41;
    assert(!dynamic_executable(pc) && !dynamic_executable((uintptr_t)&main));
    assert(!dynamic_fetch(pc, &a));
    assert(!dynamic_fetch(UINT64_MAX - 3, &a));
    assert(request(DYN_MAP, 0, page, RX, MAP_SHARED | MAP_ANONYMOUS, -1) == -EACCES);
    assert(request(DYN_MAP, 0, page, RX, MAP_PRIVATE, -1) == -EACCES);
    assert(request(DYN_PROTECT, pc + 1, page, RX, 0, 0) == -EINVAL);
    assert(request(DYN_PROTECT, pc, UINT64_MAX, RX, 0, 0) == -EINVAL);
    assert(request(DYN_PROTECT, (uintptr_t)&a & ~(page - 1), page, RX, 0, 0) == -EACCES);
    protect(pc, 1, RX);
    assert(dynamic_executable(pc) && !dynamic_executable(pc + 1) && !dynamic_executable(pc + page));
    assert(!dynamic_fetch(lo, &a) && !dynamic_fetch(pc + page, &a) && !dynamic_fetch(pc + 1, &a));
    assert(dynamic_fetch(pc, &a) && a.count > 1 && a.words[0] == 41 && !a.writable);
    assert(!dynamic_word_matches(pc, a.link_epoch, 41));
    assert(dynamic_fetch(pc + page - 4, &end) && end.count == 1);
    no_host_exec(pc);
    /* Unrelated allocator activity must not evict executable links. */
    uint64_t data = allocate(page, RW);
    protect(data, page, PROT_READ);
    protect(data, page, RW);
    assert(!request(DYN_ADVISE, data, page, MADV_DONTNEED, 0, 0));
    release(data, page);
    assert(atomic_load(&dynamic_epoch) == a.link_epoch);
    protect(pc, page, PROT_NONE);
    assert(!dynamic_executable(pc));
    assert(atomic_load(&dynamic_epoch) != a.link_epoch);
    assert(!dynamic_fetch(pc, &b));
    protect(pc, page, RX);
    assert(dynamic_fetch(pc, &b) && !dynamic_same(&a, &b));
    protect(lo, 3 * page, RWX);
    no_host_exec(pc);
    assert(dynamic_fetch(pc, &a) && a.count == 1 && a.writable);
    assert(dynamic_word_matches(pc, a.link_epoch, 41));
    uint32_t window[16];
    assert(dynamic_words(pc, a.link_epoch, window, 16) == 16 && window[0] == 41);
    assert(dynamic_words(pc + page - 4, a.link_epoch, window, 16) == 1);
    assert(!dynamic_words(pc, a.link_epoch, window, 0));
    assert(!dynamic_word_matches(pc + 1, a.link_epoch, 41));
    assert(!dynamic_word_matches(UINT64_MAX - 3, a.link_epoch, 0));
    assert(dynamic_fetch(pc + 4, &end));
    words[0] = 42;
    assert(!dynamic_word_matches(pc, a.link_epoch, 41));
    assert(dynamic_word_matches(pc + 4, end.link_epoch, end.words[0]));
    assert(dynamic_fetch(pc, &b) && !dynamic_same(&a, &b) && b.words[0] == 42);
    assert(dynamic_fetch(pc + 4, &b) && dynamic_same(&end, &b));
    assert(!request(DYN_ADVISE, pc, page, MADV_DONTNEED, 0, 0));
    assert(!dynamic_word_matches(pc, a.link_epoch, 0));
    assert(dynamic_fetch(pc, &b) && !b.words[0]);
#ifdef MADV_FREE
    words[0] = 42;
    assert(!request(DYN_ADVISE, pc, page, MADV_FREE, 0, 0));
    assert(dynamic_fetch(pc, &b) && !b.words[0]);
#endif
    release(pc, 1);
    assert(!dynamic_executable(pc));
    assert(!dynamic_word_matches(pc, b.link_epoch, 0));
    assert(!dynamic_word_matches(pc, atomic_load(&dynamic_epoch), 0));
    assert(!dynamic_fetch(pc, &b) && dynamic_fetch(lo, &a) && dynamic_fetch(pc + page, &b));
    assert(request(DYN_PROTECT, lo, page * 3, RX, 0, 0) == -EACCES);
    assert(request(DYN_MAP, lo, page, RWX, ANON | MAP_FIXED, -1) == (long)lo);
    assert(!dynamic_word_matches(lo, a.link_epoch, 0));
    assert(dynamic_fetch(lo, &b) && !dynamic_same(&a, &b));
    release(lo, 3 * page);

    /* A plain data source moved onto an executable destination must
       still revoke the old code. Check both ends of the move. */
    data = allocate(page, RW);
    lo = allocate(page, RX);
    assert(dynamic_fetch(lo, &a));
    *(uint32_t*)(uintptr_t)data = 42;
    assert(request(DYN_REMAP, data, page, page, MREMAP_MAYMOVE | MREMAP_FIXED, lo) == (long)lo);
    assert(atomic_load(&dynamic_epoch) != a.link_epoch);
    assert(!dynamic_fetch(lo, &a) && !dynamic_fetch(data, &b));
    protect(lo, page, RX);
    assert(dynamic_fetch(lo, &a) && a.words[0] == 42);
    release(lo, page);

    lo = allocate(page, RW);
    *(uint32_t*)(uintptr_t)lo = 41;
    long moved = request(DYN_REMAP, lo, page, 2 * page, MREMAP_MAYMOVE, 0);
    assert(moved > 0);
    pc = (uint64_t)moved;
    protect(pc, page, RX);
    assert(dynamic_fetch(pc, &a) && a.words[0] == 41);
    pthread_t reader;
    assert(!pthread_create(&reader, NULL, observer, (void*)(uintptr_t)pc));
    for (int i = 0; i < 5000; ++i) {
        protect(pc, page, RW);
        *(uint32_t*)(uintptr_t)pc = 41 + (i & 1);
        protect(pc, page, (i & 1) ? RX : RWX);
    }
    atomic_store(&stop, true);
    assert(!pthread_join(reader, NULL));
    release(pc, 2 * page);
    uint64_t raw[6] = {0, page, RWX, ANON, (uint64_t)-1, 0};
    long result;
    assert(dynamic_memory(DYN_MAP, raw, false, &result) && result > 0);
    assert(dynamic_fetch(result, &a));
    release(result, page);
    puts("PASS guest mapping transitions, instruction snapshots and concurrent fetch");
}
