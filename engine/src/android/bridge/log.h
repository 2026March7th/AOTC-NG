/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_LOG_H
#define AOTC_LOG_H
#include <stdarg.h>
#include <stdio.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif

static inline int aotc_log_line(int priority, const char* tag, const char* text) {
#ifdef __ANDROID__
    return __android_log_write(priority, tag, text);
#else
    return fprintf(stderr, "%d/%s: %s\n", priority, tag, text);
#endif
}

static inline void aotc_logf(int priority, const char* tag, const char* area, const char* fmt, ...) {
    char buf[768];
    int start = area ? snprintf(buf, sizeof buf, "[%s] ", area) : 0;
    if (start < 0 || (size_t)start >= sizeof buf) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf + start, sizeof buf - (size_t)start, fmt, ap);
    va_end(ap);
    aotc_log_line(priority, tag, buf);
}
#endif
