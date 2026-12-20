/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NativeActivity has a C entry point, not a JNI method. The two 64-bit ABIs
   share the NDK structure layout, but code pointers and VM handles differ. */
#include "android/bridge/activity.h"
#include "android/bridge/bridge.h"
#include "android/bridge/hle.h"
#include "android/bridge/hle_impl.h"
#include "android/bridge/jni.h"
#include "android/nativebridge/trampoline.h"
#include <android/native_activity.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    ANativeActivity guest;
    ANativeActivityCallbacks callbacks;
    ANativeActivity* host;
} Activity;

static uint64_t dispatch(Activity* a, uint64_t fn, uint64_t arg, unsigned count) {
    if (!fn) return 0;
    uint64_t args[] = {(uintptr_t)&a->guest, arg};
    bridge_jni_app_call_enter();
    uint64_t result = bridge_call(fn, args, count);
    bridge_jni_app_call_leave();
    return result;
}

#define SIMPLE(name) static void name(ANativeActivity* host) { \
    Activity* a = host->instance; \
    dispatch(a, (uintptr_t)a->callbacks.name, 0, 1); \
}
#define WITH_ARG(name, type) static void name(ANativeActivity* host, type arg) { \
    Activity* a = host->instance; \
    dispatch(a, (uintptr_t)a->callbacks.name, (uintptr_t)arg, 2); \
}
SIMPLE(onStart)
SIMPLE(onResume)
SIMPLE(onPause)
SIMPLE(onStop)
SIMPLE(onConfigurationChanged)
SIMPLE(onLowMemory)
WITH_ARG(onWindowFocusChanged, int)
WITH_ARG(onNativeWindowCreated, ANativeWindow*)
WITH_ARG(onNativeWindowResized, ANativeWindow*)
WITH_ARG(onNativeWindowRedrawNeeded, ANativeWindow*)
WITH_ARG(onNativeWindowDestroyed, ANativeWindow*)
WITH_ARG(onInputQueueCreated, AInputQueue*)
WITH_ARG(onInputQueueDestroyed, AInputQueue*)
WITH_ARG(onContentRectChanged, const ARect*)
#undef SIMPLE
#undef WITH_ARG

static void* onSaveInstanceState(ANativeActivity* host, size_t* size) {
    Activity* a = host->instance;
    *size = 0;
    return (void*)(uintptr_t)dispatch(a, (uintptr_t)a->callbacks.onSaveInstanceState, (uintptr_t)size, 2);
}

static void onDestroy(ANativeActivity* host) {
    Activity* a = host->instance;
    dispatch(a, (uintptr_t)a->callbacks.onDestroy, 0, 1);
    host->instance = NULL;
    free(a);
}

void bridge_activity_create(uint64_t fn, void* activity, void* saved_state, size_t size) {
    ANativeActivity* host = activity;
    if (!host || !host->callbacks || !aotc_ensure_jni(host->vm, host->env)) return;
    Activity* a = calloc(1, sizeof *a);
    if (!a) return;
    a->host = host;
    a->guest = *host;
    a->guest.callbacks = &a->callbacks;
    a->guest.vm = (JavaVM*)(uintptr_t)bridge_jni_guest_vm();
    a->guest.env = (JNIEnv*)(uintptr_t)bridge_jni_env(host->env);
    a->guest.instance = NULL;
    host->instance = a;
    *host->callbacks = (ANativeActivityCallbacks){
        .onStart = onStart, .onResume = onResume, .onSaveInstanceState = onSaveInstanceState,
        .onPause = onPause, .onStop = onStop, .onDestroy = onDestroy,
        .onWindowFocusChanged = onWindowFocusChanged,
        .onNativeWindowCreated = onNativeWindowCreated, .onNativeWindowResized = onNativeWindowResized,
        .onNativeWindowRedrawNeeded = onNativeWindowRedrawNeeded, .onNativeWindowDestroyed = onNativeWindowDestroyed,
        .onInputQueueCreated = onInputQueueCreated, .onInputQueueDestroyed = onInputQueueDestroyed,
        .onContentRectChanged = onContentRectChanged, .onConfigurationChanged = onConfigurationChanged,
        .onLowMemory = onLowMemory
    };
    uint64_t args[] = {(uintptr_t)&a->guest, (uintptr_t)saved_state, size};
    bridge_jni_app_call_enter();
    bridge_call(fn, args, 3);
    bridge_jni_app_call_leave();
}

enum Kind { PLAIN, FLOAT_RESULT, ACTIVITY, ENV, ADD_FD, ATTACH_QUEUE, POLL };
typedef struct {
    const char* name;
    enum Kind kind;
    void* fn;
} Entry;

/* Only NDK functions with matching 64-bit data layouts. In particular do
   not pass arbitrary callbacks or a guest JNIEnv through to libandroid. */
#define N(fn) {#fn, PLAIN}
#define F(fn) {#fn, FLOAT_RESULT}
static Entry entries[] = {
    {"ANativeActivity_finish", ACTIVITY}, {"ANativeActivity_setWindowFlags", ACTIVITY},
    {"ANativeActivity_setWindowFormat", ACTIVITY}, {"ANativeActivity_hideSoftInput", ACTIVITY},
    {"ANativeActivity_showSoftInput", ACTIVITY},
    {"AndroidBitmap_getInfo", ENV}, {"AndroidBitmap_lockPixels", ENV},
    {"AndroidBitmap_unlockPixels", ENV}, {"AndroidBitmap_getHardwareBuffer", ENV},
    {"AndroidBitmap_getDataSpace", ENV},
    {"AAssetManager_fromJava", ENV}, {"ANativeWindow_fromSurface", ENV},
    N(AAssetManager_open), N(AAssetManager_openDir), N(AAssetDir_close), N(AAssetDir_getNextFileName),
    N(AAssetDir_rewind), N(AAsset_close), N(AAsset_getBuffer), N(AAsset_getLength), N(AAsset_getLength64),
    N(AAsset_getRemainingLength), N(AAsset_getRemainingLength64), N(AAsset_isAllocated), N(AAsset_openFileDescriptor),
    N(AAsset_openFileDescriptor64), N(AAsset_read), N(AAsset_seek), N(AAsset_seek64),
    N(AConfiguration_new), N(AConfiguration_delete), N(AConfiguration_fromAssetManager), N(AConfiguration_copy),
    N(AConfiguration_getCountry), N(AConfiguration_getLanguage), N(AConfiguration_getDensity),
    N(AConfiguration_getOrientation), N(AConfiguration_getKeyboard), N(AConfiguration_getScreenSize),
    N(AConfiguration_getTouchscreen), N(AConfiguration_getSdkVersion),
    N(ALooper_prepare), N(ALooper_forThread), N(ALooper_acquire), N(ALooper_release), N(ALooper_wake),
    N(ALooper_removeFd), {"ALooper_addFd", ADD_FD}, {"ALooper_pollOnce", POLL}, {"ALooper_pollAll", POLL},
    {"AInputQueue_attachLooper", ATTACH_QUEUE}, N(AInputQueue_detachLooper), N(AInputQueue_finishEvent),
    N(AInputQueue_getEvent), N(AInputQueue_hasEvents), N(AInputQueue_preDispatchEvent),
    N(AInputEvent_getType), N(AInputEvent_getDeviceId), N(AInputEvent_getSource),
    N(AKeyEvent_getAction), N(AKeyEvent_getDownTime), N(AKeyEvent_getEventTime), N(AKeyEvent_getFlags),
    N(AKeyEvent_getKeyCode), N(AKeyEvent_getMetaState), N(AKeyEvent_getRepeatCount), N(AKeyEvent_getScanCode),
    N(AMotionEvent_getAction), N(AMotionEvent_getPointerCount), N(AMotionEvent_getPointerId),
    N(AMotionEvent_getDownTime), N(AMotionEvent_getEventTime), N(AMotionEvent_getMetaState),
    N(AMotionEvent_getFlags), N(AMotionEvent_getEdgeFlags), N(AMotionEvent_getHistorySize),
    N(AMotionEvent_getHistoricalEventTime), N(AMotionEvent_getToolType), N(AMotionEvent_getButtonState),
    F(AMotionEvent_getX), F(AMotionEvent_getY), F(AMotionEvent_getRawX), F(AMotionEvent_getRawY),
    F(AMotionEvent_getPressure), F(AMotionEvent_getOrientation), F(AMotionEvent_getSize), F(AMotionEvent_getAxisValue),
    F(AMotionEvent_getTouchMajor), F(AMotionEvent_getTouchMinor),
    F(AMotionEvent_getHistoricalTouchMajor), F(AMotionEvent_getHistoricalTouchMinor),
    F(AMotionEvent_getHistoricalOrientation), F(AMotionEvent_getHistoricalSize), F(AMotionEvent_getHistoricalAxisValue),
    F(AMotionEvent_getHistoricalX), F(AMotionEvent_getHistoricalY), F(AMotionEvent_getHistoricalPressure),
    N(ANativeWindow_acquire), N(ANativeWindow_release), N(ANativeWindow_getWidth), N(ANativeWindow_getHeight),
    N(ANativeWindow_getFormat), N(ANativeWindow_setBuffersTransform), N(ANativeWindow_setBuffersDataSpace),
    N(AHardwareBuffer_allocate), N(AHardwareBuffer_acquire), N(AHardwareBuffer_release),
    N(AHardwareBuffer_describe), N(AHardwareBuffer_lock), N(AHardwareBuffer_unlock),
    N(ANativeWindow_setBuffersGeometry), N(ANativeWindow_lock), N(ANativeWindow_unlockAndPost),
    {"AMidiDevice_fromJava", ENV}, N(AMidiDevice_release), N(AMidiDevice_getType),
    N(AMidiDevice_getDefaultProtocol), N(AMidiDevice_getNumInputPorts), N(AMidiDevice_getNumOutputPorts),
    N(AMidiInputPort_open), N(AMidiInputPort_close), N(AMidiInputPort_send),
    N(AMidiInputPort_sendFlush), N(AMidiInputPort_sendWithTimestamp),
    N(AMidiOutputPort_open), N(AMidiOutputPort_close), N(AMidiOutputPort_receive)
};
#undef N
#undef F

static void initialize_entries(void) {
    void* android = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    void* bitmap = dlopen("libjnigraphics.so", RTLD_NOW | RTLD_LOCAL);
    void* midi = dlopen("libamidi.so", RTLD_NOW | RTLD_LOCAL);
    for (size_t i = 0; i < sizeof entries / sizeof *entries; ++i) {
        const char* name = entries[i].name;
        void* lib = !strncmp(name, "AndroidBitmap_", 14) ? bitmap :
                    !strncmp(name, "AMidi", 5) ? midi : android;
        if (lib) entries[i].fn = dlsym(lib, entries[i].name);
    }
}

static void call_android(CPU* c, void* data) {
    const Entry* entry = data;
    if (entry->kind == ACTIVITY && X(0)) X(0) = (uintptr_t)((Activity*)PTR(0))->host;
    if (entry->kind == ENV && X(0)) X(0) = (uintptr_t)bridge_jni_host(X(0));
    if (entry->kind == ADD_FD || entry->kind == ATTACH_QUEUE) {
        unsigned slot = entry->kind == ADD_FD ? 4 : 3;
        if (X(slot) && !(X(slot) = (uintptr_t)aotc_make_looper_trampoline(X(slot)))) {
            X(0) = UINT64_MAX;
            return;
        }
    }
    if (entry->kind == FLOAT_RESULT) hle_call(c, entry->fn, 'F', NULL);
    else hle_pass(c, entry->fn);
}

uint64_t bridge_activity_symbol(const char* name) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    for (size_t i = 0; i < sizeof entries / sizeof *entries; ++i) {
        Entry* entry = &entries[i];
        if (strcmp(name, entry->name)) continue;
        pthread_once(&once, initialize_entries);
        if (!entry->fn) return 0;
        uint64_t address = bridge_export(name, call_android, entry);
        if (entry->kind == POLL) bridge_export_blocks(address);
        return address;
    }
    return 0;
}
