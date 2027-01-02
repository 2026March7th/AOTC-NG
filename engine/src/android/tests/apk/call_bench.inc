/* SPDX-License-Identifier: GPL-3.0-or-later */
/* One position-independent A64 loop and leaf. Both copies use the same
   registers, BLR, arithmetic and RET. No logging inside timed intervals. */
#include <time.h>
#include "call_count.h"

#ifndef AOTC_PROBE_TIMED
#define AOTC_PROBE_TIMED 1
#endif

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

static uint64_t call_time(clockid_t clock) {
    struct timespec ts;
    if (clock_gettime(clock, &ts)) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

static int call_benchmark(int phase) {
    enum { REPEATS = AOTC_CALL_COUNT, ROUNDS = 14 };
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
            uint64_t begin = AOTC_PROBE_TIMED ? call_time(CLOCK_MONOTONIC) : 0;
            uint64_t cpu = AOTC_PROBE_TIMED ? call_time(CLOCK_THREAD_CPUTIME_ID) : 0;
            uint32_t value = loops[pair >> 1](REPEATS, leaves[pair & 1], round);
            uint64_t done = AOTC_PROBE_TIMED ? call_time(CLOCK_THREAD_CPUTIME_ID) : 0;
            uint64_t end = AOTC_PROBE_TIMED ? call_time(CLOCK_MONOTONIC) : 0;
            uint32_t expected = round + 7 * REPEATS;
            if (value != expected) {
                __android_log_print(ANDROID_LOG_ERROR, "AotcProbe",
                    "FAIL call result phase=%d round=%u slot=%u pair=%u value=%u expected=%u",
                    phase, round, i, pair, value, expected);
                result = -23;
                break;
            }
            if (!AOTC_PROBE_TIMED) continue;
            if (!begin || end <= begin || !cpu || done <= cpu) {
                __android_log_print(ANDROID_LOG_ERROR, "AotcProbe",
                    "CALL_CLOCK_INVALID phase=%d round=%u slot=%u pair=%u count=%d value=%u "
                    "wall_begin=%llu wall_end=%llu cpu_begin=%llu cpu_end=%llu",
                    phase, round, i, pair, REPEATS, value, (unsigned long long)begin,
                    (unsigned long long)end, (unsigned long long)cpu, (unsigned long long)done);
                result = -29;
                break;
            }
            __android_log_print(ANDROID_LOG_INFO, "AotcProbe",
                "CALL phase=%d round=%u slot=%u pair=%u count=%d ns=%llu value=%u thread_ns=%llu",
                phase, round, i, pair, REPEATS, (unsigned long long)(end - begin), value,
                (unsigned long long)(done - cpu));
        }
    }
    if (copy && munmap(copy, page)) return -24;
    return result;
}

/* Time a single changed word separately from redispatch of stable words.
   Each call traverses the entire sequence, including after arena turnover. */
static int mutable_benchmark(void) {
    enum { WORDS = 96, REPEATS = 500, ROUNDS = 14, COPIES = 13 };
    size_t bytes = WORDS * COPIES * sizeof(uint32_t);
    uint32_t* code = mmap(NULL, bytes, PROT_READ | PROT_WRITE | PROT_EXEC,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (code == MAP_FAILED) return -26;
    for (unsigned i = 0; i < WORDS * COPIES; ++i)
        code[i] = (i + 1) % WORDS ? add_w0(1) : 0xd65f03c0; /* ret */
    LeafFn leaf = (LeafFn)code;
    int result = -27;
    for (unsigned round = 0; round < ROUNDS; ++round) {
        code[WORDS / 2] = add_w0(round + 2);
        uint64_t begin = AOTC_PROBE_TIMED ? call_time(CLOCK_MONOTONIC) : 0;
        uint32_t first = leaf(round);
        uint64_t ready = AOTC_PROBE_TIMED ? call_time(CLOCK_MONOTONIC) : 0;
        uint32_t value = 0;
        for (unsigned i = 0; i < REPEATS; ++i) value = leaf(value);
        uint64_t end = AOTC_PROBE_TIMED ? call_time(CLOCK_MONOTONIC) : 0;
        if (first != WORDS + 2 * round || value != (WORDS + round) * REPEATS) goto done;
        if (!AOTC_PROBE_TIMED) continue;
        if (!begin || ready <= begin || end <= ready) {
            __android_log_print(ANDROID_LOG_ERROR, "AotcProbe",
                "MUTABLE_CLOCK_INVALID round=%u words=%d count=%d first=%u value=%u "
                "wall_begin=%llu wall_ready=%llu wall_end=%llu",
                round, WORDS, REPEATS, first, value, (unsigned long long)begin,
                (unsigned long long)ready, (unsigned long long)end);
            result = -29;
            goto done;
        }
        __android_log_print(ANDROID_LOG_INFO, "AotcProbe",
            "MUTABLE round=%u words=%d count=%d first_ns=%llu ns=%llu value=%u",
            round, WORDS, REPEATS, (unsigned long long)(ready - begin), (unsigned long long)(end - ready), value);
    }
    /* More than 1024 distinct PCs. Re-enter the first sequence afterwards. */
    for (unsigned i = 1; i < COPIES; ++i)
        if (((LeafFn)(code + i * WORDS))(1) != WORDS) goto done;
    if (leaf(1) == WORDS + ROUNDS) result = 2;
done:
    return munmap(code, bytes) ? -28 : result;
}

/* A working set larger than the initial translation arena. The different
   first instructions also check that an entry cannot alias another PC. */
static int reuse_benchmark(void) {
    enum { WORDS = 64, COPIES = 24, ROUNDS = 14 };
    size_t bytes = WORDS * COPIES * sizeof(uint32_t);
    uint32_t* code = mmap(NULL, bytes, PROT_READ | PROT_WRITE | PROT_EXEC,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (code == MAP_FAILED) return -30;
    for (unsigned i = 0; i < COPIES; ++i) {
        uint32_t* entry = code + i * WORDS;
        entry[0] = add_w0(i + 1);
        for (unsigned j = 1; j < WORDS - 1; ++j) entry[j] = add_w0(1);
        entry[WORDS - 1] = 0xd65f03c0; /* ret */
    }
    int result = -31;
    for (unsigned round = 0; round < ROUNDS; ++round) {
        uint32_t value = round;
        uint64_t before = AOTC_PROBE_TIMED ? call_time(CLOCK_MONOTONIC) : 0;
        for (unsigned i = 0; i < COPIES; ++i) {
            value = ((LeafFn)(code + i * WORDS))(value);
            if (value != round + (i + 1) * (WORDS - 1) + i * (i + 1) / 2) goto done;
        }
        if (!AOTC_PROBE_TIMED) continue;
        uint64_t after = call_time(CLOCK_MONOTONIC);
        if (!before || after <= before) goto done;
        __android_log_print(ANDROID_LOG_INFO, "AotcProbe",
                            "REUSE round=%u words=%d ns=%llu value=%u",
                            round, WORDS * COPIES, (unsigned long long)(after - before), value);
    }
    result = 2;
done:
    return munmap(code, bytes) ? -32 : result;
}
