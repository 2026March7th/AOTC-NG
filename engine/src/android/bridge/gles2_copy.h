/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_GLES2_COPY_H
#define AOTC_GLES2_COPY_H

#include <stdbool.h>
#include <stdint.h>

/* A valid mip level never shrinks a nonempty dimension below one. */
static inline int copy_extent(int extent, unsigned level) {
    if (extent <= 0) return 0;
    int reduced = level < 31 ? extent >> level : 0;
    return reduced ? reduced : 1;
}

static inline bool copy_fits(int start, int length, int limit) {
    return start >= 0 && length > 0 && length <= limit && start <= limit - length;
}

/* Clip one source axis after validating the full destination. The remaining
   destination interval stays inside that original, representable interval. */
static inline bool clip_copy_axis(int* src, int* dst, int* length, uint32_t limit) {
    int64_t end = (int64_t)*src + *length;
    int64_t start = *src < 0 ? 0 : *src;
    if (end > limit) end = limit;
    if (start >= end || end > INT32_MAX) return false;
    *dst += (int)(start - *src);
    *src = (int)start;
    *length = (int)(end - start);
    return true;
}

#endif
