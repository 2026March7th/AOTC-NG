/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* The HLE libraries' symbols (hle.h), found by name through one sorted index of every table */
#include "android/bridge/hle.h"
#include "android/bridge/activity.h"
#ifdef __ANDROID__
#include "android/bridge/graphics.h"
#include "android/bridge/jni.h"
#include "android/bridge/hle_impl.h"
#include <dlfcn.h>
#endif
#include "android/bridge/gles2.h"
#include "android/bridge/hle_vulkan.h"
#include "common/utilities/common.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the system libraries an app links to, which the HLE answers (Android's NDK stable libraries) */
static const char* const system_libraries[] = {
    "libc.so",     "libm.so",       "libdl.so",      "liblog.so",       "libandroid.so",    "libz.so",
    "libEGL.so",   "libGLESv1_CM.so", "libGLESv2.so", "libGLESv3.so",    "libvulkan.so",     "libOpenSLES.so",
    "libaaudio.so", "libmediandk.so", "libjnigraphics.so", "libnativewindow.so", "libstdc++.so", "libc++.so",
    "libsync.so",  "libbinder_ndk.so", "libcamera2ndk.so", "libOpenMAXAL.so", "libneuralnetworks.so", "libamidi.so",
};

bool hle_is_system_library(const char* name) {
    for (size_t i = 0; i < sizeof system_libraries / sizeof *system_libraries; ++i)
        if (!strcmp(system_libraries[i], name)) return true;
    return false;
}

static const HleSymbol* const tables[] = {hle_libc, hle_libm,  hle_posix,        hle_thread,        hle_sync,
                                          hle_dl,   hle_sles,  hle_media,        hle_android,       hle_egl,
                                          hle_gles, hle_gles2, hle_gles2_object, hle_gles2_program, hle_gles2_draw,
                                          hle_zlib, hle_signal};

/* a name that GLES 1.1 (hle_gles) and GLES 2 (gles2*.c) both have: one export, which calls the current context's */
typedef struct {
    HleSymbol symbol;        /* the export's: gles_either with this pair */
    const HleSymbol* gles1;
    const HleSymbol* gles2;
} HleEither;

static struct {
    const HleSymbol** sorted;
    size_t count;
    HleEither* either;
    pthread_once_t once;
} h = {.once = PTHREAD_ONCE_INIT};

static void gles_either(CPU* c, void* data) {
    const HleEither* e = data;
    const HleSymbol* s = gles2_current() ? e->gles2 : e->gles1;
    s->handler(c, s->data);
}
static bool in_table(const HleSymbol* s, const HleSymbol* table) {
    for (const HleSymbol* t = table; t->name[0]; ++t)
        if (t == s) return true;
    return false;
}

static int by_name(const void* a, const void* b) {
    return strcmp((*(const HleSymbol* const*)a)->name, (*(const HleSymbol* const*)b)->name);
}

static void index_tables(void) {
    hle_posix_init();
    for (size_t t = 0; t < sizeof tables / sizeof *tables; ++t)
        for (const HleSymbol* s = tables[t]; s->name[0]; ++s) ++h.count;
    h.sorted = snx_alloc((h.count ? h.count : 1) * sizeof *h.sorted);
    size_t n = 0;
    for (size_t t = 0; t < sizeof tables / sizeof *tables; ++t)
        for (const HleSymbol* s = tables[t]; s->name[0]; ++s) h.sorted[n++] = s;
    qsort(h.sorted, h.count, sizeof *h.sorted, by_name);
    /* the names of both GLES libraries: the pair as one entry */
    size_t pairs = 0;
    for (size_t i = 1; i < h.count; ++i) pairs += !strcmp(h.sorted[i - 1]->name, h.sorted[i]->name);
    h.either = snx_alloc((pairs ? pairs : 1) * sizeof *h.either);
    size_t kept = 0, made = 0;
    for (size_t i = 0; i < h.count; ++i) {
        const HleSymbol* a = h.sorted[i];
        const HleSymbol* b = i + 1 < h.count ? h.sorted[i + 1] : NULL;
        bool duplicate = b && !strcmp(a->name, b->name);
        bool first_gles1 = duplicate && in_table(a, hle_gles);
        if (duplicate && (first_gles1 || in_table(b, hle_gles))) {
            HleEither* e = &h.either[made++];
            e->gles1 = first_gles1 ? a : b;
            e->gles2 = first_gles1 ? b : a;
            e->symbol = (HleSymbol){a->name, gles_either, e};
            h.sorted[kept++] = &e->symbol;
            ++i;
            continue;
        }
        h.sorted[kept++] = h.sorted[i];
    }
    h.count = kept;
}

/* the functions that can wait as long as another thread or the system makes them: a guest signal runs its handler
   during the wait, as Linux interrupts it (a garbage collector stops each thread with one) */
static const char* const blocking[] = {
    "__cxa_guard_acquire", "pthread_cond_wait", "pthread_cond_timedwait", "pthread_cond_clockwait", "pthread_cond_timedwait_monotonic_np",
    "pthread_mutex_lock", "pthread_mutex_timedlock", "pthread_mutex_lock_timeout_np", "pthread_rwlock_rdlock",
    "pthread_rwlock_wrlock", "pthread_rwlock_timedrdlock", "pthread_rwlock_timedwrlock", "pthread_join",
    "pthread_barrier_wait", "sem_wait", "sem_timedwait", "sem_clockwait", "nanosleep", "clock_nanosleep", "usleep",
    "sleep", "poll", "ppoll", "ppoll64", "eventfd_read", "eventfd_write", "select", "pselect",
    "epoll_wait", "epoll_pwait", "epoll_pwait64", "read", "readv", "pread", "pread64",
    "write", "writev", "__read_chk", "__write_chk", "__pread_chk", "__pread64_chk",
    "recv", "recvfrom", "recvmsg", "recvmmsg", "send", "sendto", "sendmsg", "sendmmsg", "accept", "accept4", "connect",
    "waitpid", "wait", "wait4", "flock", "syscall", "ALooper_pollOnce", "ALooper_pollAll",
};
static bool blocks(const char* name) {
    for (size_t i = 0; i < sizeof blocking / sizeof *blocking; ++i)
        if (!strcmp(blocking[i], name)) return true;
    return false;
}

const HleSymbol* hle_find(const char* name) {
    pthread_once(&h.once, index_tables);
    HleSymbol key = {name, NULL, NULL};
    const HleSymbol* k = &key;
    const HleSymbol** found = bsearch(&k, h.sorted, h.count, sizeof *h.sorted, by_name);
    return found ? *found : NULL;
}

#ifdef __ANDROID__
/* The NDK's system libstdc++ exposes the same LP64 allocation and
   static-initializer ABI on both sides. Never return a host code pointer
   to the guest, and keep application-provided C++ runtimes in ELF scope. */
static pthread_once_t cpp_once = PTHREAD_ONCE_INIT;
static void* cpp_library;
static void open_cpp(void) {
    cpp_library = dlopen("libstdc++.so", RTLD_NOW | RTLD_LOCAL);
}
static uint64_t system_cpp(const char* name) {
    static const char* const api[] = {
        "_Znwm", "_Znam", "_ZdlPv", "_ZdaPv",
        "_ZnwmRKSt9nothrow_t", "_ZnamRKSt9nothrow_t", "_ZdlPvRKSt9nothrow_t", "_ZdaPvRKSt9nothrow_t",
        "__cxa_guard_acquire", "__cxa_guard_release", "__cxa_guard_abort", "__cxa_pure_virtual"
    };
    for (size_t i = 0; i < sizeof api / sizeof *api; ++i) {
        if (strcmp(api[i], name)) continue;
        pthread_once(&cpp_once, open_cpp);
        void* fn = cpp_library ? dlsym(cpp_library, name) : NULL;
        if (!fn) return 0;
        uint64_t address = bridge_export(name, hle_pass, fn);
        if (blocks(name)) bridge_export_blocks(address);
        return address;
    }
    return 0;
}
#endif

uint64_t hle_symbol(const char* name) {
#ifdef __ANDROID__
    if (!strcmp(name, "JNI_GetCreatedJavaVMs")) return bridge_jni_created_vms();
    if (!strncmp(name, "AMedia", 6) || !strncmp(name, "AMEDIAFORMAT_KEY_", 17))
        return hle_media_symbol(name);
    if (name[0] == '_' && (name[1] == 'Z' || !strncmp(name, "__cxa_", 6))) {
        uint64_t cpp = system_cpp(name);
        if (cpp) return cpp;
    }
    /* eglGetProcAddress itself stays on the guest-side resolver. */
    if ((!strncmp(name, "egl", 3) && strcmp(name, "eglGetProcAddress")) ||
        (!strncmp(name, "gl", 2) && name[2] >= 'A' && name[2] <= 'Z'))
        return android_graphics(name);
    if (*name == 'A') {
        uint64_t activity = bridge_activity_symbol(name);
        if (activity) return activity;
    }
#endif
    uint64_t code = hle_code_symbol(name);
    if (code) return code;
    const HleSymbol* s = hle_find(name);
    if (!s) return hle_vulkan_symbol(name);
    if (!s->handler) return (uint64_t)(uintptr_t)s->data;
    uint64_t address = bridge_export(s->name, s->handler, s->data);
    if (blocks(s->name)) bridge_export_blocks(address);
    return address;
}
