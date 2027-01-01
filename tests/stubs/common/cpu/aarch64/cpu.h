/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A self-contained CPU state for the args test, so the guest printf logic can
   be exercised without the ScarletNX tree. The fields match the upstream
   common/cpu/aarch64/cpu.h layout; only the declarations the test links
   against are here, with RtAPI forward-declared instead of pulled in. */
#ifndef AOTC_TEST_CPU_STUB_H
#define AOTC_TEST_CPU_STUB_H
#include <stdatomic.h>
#include <stdint.h>

typedef uint8_t u8;
typedef int8_t i8;
typedef uint16_t u16;
typedef int16_t i16;
typedef uint32_t u32;
typedef int32_t i32;
typedef uint64_t u64;
typedef int64_t i64;
typedef float f32;
typedef double f64;
#ifndef RESTRICT
#define RESTRICT restrict
#endif

typedef union V128 {
    u8 b[16];
    i8 sb[16];
    u16 h[8];
    i16 sh[8];
    u32 s[4];
    i32 ss[4];
    u64 d[2];
    i64 sd[2];
    f32 f[4];
    f64 df[2];
} V128;

struct RtAPI;
struct CPU;
typedef void (*GuestFn)(struct CPU* RESTRICT c, u64 entry);

typedef struct CPU {
    u64 x[32];
    u64 pc;
    u32 n, z, cf, vf;
    V128 v[32];
    u32 fpcr, fpsr;
    u64 tpidr, tpidrro;
    u64 excl_addr, excl_val, excl_val2;
    u32 excl_size;
    u32 excl_on;
    u8* mem;
    _Atomic(GuestFn)* disp;
    u64 code_lo, code_hi;
    const struct RtAPI* rt;
    void* thread;
    _Atomic(u32) poll;
} CPU;

#endif
