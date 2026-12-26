/* SPDX-License-Identifier: GPL-3.0-or-later */
/* One position-independent A64 loop and leaf. Both copies use the same
   registers, BLR, arithmetic and RET. No logging inside timed intervals. */
#include <time.h>

typedef uint32_t (*LeafFn)(uint32_t);
typedef uint32_t (*LoopFn)(uint32_t, LeafFn, uint32_t);
extern uint32_t bench_loop(uint32_t, LeafFn, uint32_t);
extern uint32_t bench_leaf(uint32_t);
extern const unsigned char bench_end[];

__asm__(".pushsection .text.bench,\"ax\",%progbits\n"
        ".balign 16\n"
        ".global bench_loop\n"
        ".hidden bench_loop\n"
        ".type bench_loop,%function\n"
        "bench_loop:\n"
        "stp x19,x20,[sp,#-32]!\n"
        "str x30,[sp,#16]\n"
        "mov w19,w0\n"
        "mov x20,x1\n"
        "mov w0,w2\n"
        "1: blr x20\n"
        "subs w19,w19,#1\n"
        "b.ne 1b\n"
        "ldr x30,[sp,#16]\n"
        "ldp x19,x20,[sp],#32\n"
        "ret\n"
        ".size bench_loop,.-bench_loop\n"
        ".global bench_leaf\n"
        ".hidden bench_leaf\n"
        ".type bench_leaf,%function\n"
        "bench_leaf:\n"
        "add w0,w0,#7\n"
        "ret\n"
        ".size bench_leaf,.-bench_leaf\n"
        ".global bench_end\n"
        ".hidden bench_end\n"
        "bench_end:\n"
        ".popsection\n");

static uint64_t call_time(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts)) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

static int call_benchmark(int phase) {
    enum { REPEATS = 50000, ROUNDS = 14 };
    size_t page = (size_t)getpagesize();
    size_t bytes = (uintptr_t)bench_end - (uintptr_t)bench_loop;
    size_t offset = (uintptr_t)bench_leaf - (uintptr_t)bench_loop;
    if (bytes > page || offset >= bytes) return -20;
    unsigned char* copy = NULL;
    LoopFn loops[] = {bench_loop, NULL};
    LeafFn leaves[] = {bench_leaf, NULL};
    unsigned ways = phase == 5 ? 4 : 1;
    if (ways == 4) {
        copy = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (copy == MAP_FAILED) return -21;
        memcpy(copy, (const void*)bench_loop, bytes);
        if (mprotect(copy, page, PROT_READ | PROT_EXEC)) return -22;
        loops[1] = (LoopFn)copy;
        leaves[1] = (LeafFn)(copy + offset);
    }
    int result = 2;
    unsigned seed = 1729;
    for (unsigned round = 0; round < ROUNDS && result == 2; ++round) {
        unsigned order[] = {0, 1, 2, 3};
        for (unsigned i = ways; i > 1; --i) {
            seed = seed * 1664525u + 1013904223u;
            unsigned j = (seed >> 8) % i, tmp = order[i - 1];
            order[i - 1] = order[j];
            order[j] = tmp;
        }
        for (unsigned i = 0; i < ways; ++i) {
            unsigned pair = order[i];
            uint64_t begin = call_time();
            uint32_t value = loops[pair >> 1](REPEATS, leaves[pair & 1], round);
            uint64_t end = call_time();
            if (!begin || end <= begin || value != round + 7 * REPEATS) {
                result = -23;
                break;
            }
            __android_log_print(ANDROID_LOG_INFO, "AotcProbe",
                "CALL phase=%d round=%u slot=%u pair=%u count=%d ns=%llu value=%u",
                phase, round, i, pair, REPEATS, (unsigned long long)(end - begin), value);
        }
    }
    if (copy && munmap(copy, page)) return -24;
    return result;
}
