/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Test ARM64 arithmetic only. Change the successor of the store between
   invocations, so re-executing the prefix or using old code both fail. */
static uint32_t add_w0(unsigned n) {
    return 0x11000000u | (n << 10); /* add w0, w0, #n */
}

static long raw_protect(void* page, size_t count, int prot) {
    register long id __asm__("x8") = 226;
    register long start __asm__("x0") = (long)page;
    register long length __asm__("x1") = (long)count;
    register long flags __asm__("x2") = prot;
    __asm__ volatile("svc #0" : "+r"(start) : "r"(id), "r"(length), "r"(flags) : "memory", "cc");
    return start;
}

static int dynamic_arithmetic(void) {
    const size_t page = (size_t)getpagesize();
    enum { RW = PROT_READ | PROT_WRITE, RX = PROT_READ | PROT_EXEC, ANON = MAP_ANONYMOUS | MAP_PRIVATE };
    const uint32_t ret = 0xd65f03c0;
    typedef int (*Compute)(int);
    uint32_t* code = mmap(NULL, 2 * page, RW, ANON, -1, 0);
    if (code == MAP_FAILED) return -1;
    code[0] = add_w0(2);
    code[1] = ret;
    Compute fn = (Compute)code;
    if (mprotect(code, page, RX)) return -2;
    if (fn(40) != 42 || fn(41) != 43) return -3;
    if (raw_protect(code, page, RW)) return -4;
    code[0] = add_w0(3);
    if (syscall(226, code, page, RX) || fn(40) != 43) return -5;
    if (mprotect(code, page, RW)) return -6;
    uint32_t* edge = code + page / 4 - 1;
    edge[0] = add_w0(2);
    edge[1] = ret;
    if (mprotect(code, page * 2, RX) || ((Compute)edge)(40) != 42) return -7;
    if (munmap(code, page * 2)) return -8;

    code = mmap(NULL, page, RW | PROT_EXEC, ANON, -1, 0);
    if (code == MAP_FAILED) return -9;
    code[0] = add_w0(1);
    code[1] = 0xb9000022; /* str w2, [x1] */
    code[2] = add_w0(10);
    code[3] = ret;
    typedef int (*Patch)(int, uint32_t*, uint32_t);
    Patch patch = (Patch)code;
    if (patch(40, code + 2, add_w0(1)) != 42) return -10;
    if (patch(40, code + 2, add_w0(2)) != 43) return -11;
    if (patch(40, code + 2, add_w0(2)) != 43) return -12;
    return munmap(code, page) ? -13 : 2;
}
