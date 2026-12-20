/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_FUNCTION_NAME_H
#define AOTC_FUNCTION_NAME_H
#include <stdint.h>

/* Match ScarletNX's F_%llX exactly, including F_0. One descriptor can
   contain millions of entries. Avoid invoking the printf parser per row. */
static inline void aotc_function_name(char out[19], uint64_t start) {
    unsigned digits = 16 - (unsigned)__builtin_clzll(start | 1ULL) / 4;
    out[0] = 'F';
    out[1] = '_';
    out[2 + digits] = 0;
    do {
        out[1 + digits] = "0123456789ABCDEF"[start & 15];
        start >>= 4;
    } while (--digits);
}
#endif
