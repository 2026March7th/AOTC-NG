/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_ANDROID_GRAPHICS_H
#define AOTC_ANDROID_GRAPHICS_H

#include "android/bridge/bridge.h"
#include "android/bridge/hle_impl.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

/* Android supplies both the native window and its EGL implementation.
   Resolve only declared scalar/handle entry points, including calls via
   eglGetProcAddress. Never expose a host function address to ARM code. */
enum GraphicsLib { ES1, ES3, EGL, EXT };
typedef struct {
    const char* name;
    enum GraphicsLib lib;
    unsigned count;
    void* fn;
} GraphicsEntry;

static GraphicsEntry graphics_api[] = {
#include "gfx_abi.inc"
};

static void load_graphics(void) {
    void* libs[] = {
        dlopen("libGLESv1_CM.so", RTLD_LOCAL | RTLD_NOW),
        dlopen("libGLESv3.so", RTLD_LOCAL | RTLD_NOW),
        dlopen("libEGL.so", RTLD_LOCAL | RTLD_NOW),
    };
    if (!libs[ES3]) libs[ES3] = dlopen("libGLESv2.so", RTLD_LOCAL | RTLD_NOW);
    if (!libs[EGL]) return;
    void* (*get_proc)(const char*) = dlsym(libs[EGL], "eglGetProcAddress");
    for (size_t i = 0; i < sizeof graphics_api / sizeof *graphics_api; ++i) {
        GraphicsEntry* e = &graphics_api[i];
        if (e->lib == EXT) {
            if (get_proc) e->fn = get_proc(e->name);
        } else if (libs[e->lib]) {
            e->fn = dlsym(libs[e->lib], e->name);
        }
    }
}

static void graphics_call(CPU* c, void* data) {
    const GraphicsEntry* e = data;
    if (e->count <= 6) hle_call(c, e->fn, 'I', NULL);
    else hle_call_wide(c, e->fn, 'I', "IIIIIIIIIIII" + (12 - e->count));
}

static int graphics_compare(const void* key, const void* item) {
    return strcmp(key, ((const GraphicsEntry*)item)->name);
}

static uint64_t android_graphics(const char* name) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    GraphicsEntry* e = bsearch(name, graphics_api, sizeof graphics_api / sizeof *graphics_api,
                               sizeof *graphics_api, graphics_compare);
    if (!e) return 0;
    pthread_once(&once, load_graphics);
    return e->fn ? bridge_export(name, graphics_call, e) : 0;
}
#endif
