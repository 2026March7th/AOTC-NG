/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_LOG_H
#define AOTC_LOG_H
#include <stdarg.h>
#include <stdio.h>
#ifdef __ANDROID__
#include <dlfcn.h>
#include <stdatomic.h>
#endif

/* liblog can appear after the library constructor. Cache successes only. */
static inline int aotc_log_line(int priority, const char* tag, const char* text) {
#ifdef __ANDROID__
    typedef int (*Write)(int, const char*, const char*);
    static _Atomic(Write) writer;
    Write fn = atomic_load_explicit(&writer, memory_order_relaxed);
    if (!fn) {
        fn = (Write)dlsym(RTLD_DEFAULT, "__android_log_write");
        if (fn) atomic_store_explicit(&writer, fn, memory_order_relaxed);
    }
    if (fn) return fn(priority, tag, text);
#endif
    return fprintf(stderr, "%d/%s: %s\n", priority, tag, text);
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
