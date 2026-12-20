#ifndef AOTC_NATIVE_BRIDGE_H
#define AOTC_NATIVE_BRIDGE_H
#include <stdbool.h>
#include <stdint.h>
#include <signal.h>
#include <jni.h>
#ifdef __cplusplus
extern "C" {
#endif
struct NativeBridgeRuntimeCallbacks {
    const char* (*getMethodShorty)(JNIEnv*, jmethodID);
    uint32_t (*getNativeMethodCount)(JNIEnv*, jclass);
    uint32_t (*getNativeMethods)(JNIEnv*, jclass, JNINativeMethod*, uint32_t);
};
struct NativeBridgeRuntimeValues {
    const char* os_arch; const char* cpu_abi; const char* cpu_abi2;
    const char** supported_abis; int32_t abi_count;
};
struct native_bridge_namespace_t;
/* Exact AOSP signature (system/core/include/nativebridge/native_bridge.h):
 * bool (*)(int, siginfo_t*, void*). */
typedef bool (*NativeBridgeSignalHandlerFn)(int, siginfo_t*, void*);
typedef enum { AOTC_JNI_REGULAR = 1, AOTC_JNI_CRITICAL = 2 } AotcJniCallType;
typedef struct NativeBridgeCallbacks {
    uint32_t version;
    bool (*initialize)(const struct NativeBridgeRuntimeCallbacks*, const char*, const char*);
    void* (*loadLibrary)(const char*, int);
    void* (*getTrampoline)(void*, const char*, const char*, uint32_t);
    bool (*isSupported)(const char*);
    const struct NativeBridgeRuntimeValues* (*getAppEnv)(const char*);
    bool (*isCompatibleWith)(uint32_t);
    NativeBridgeSignalHandlerFn (*getSignalHandler)(int);
    int (*unloadLibrary)(void*);
    const char* (*getError)(void);
    bool (*isPathSupported)(const char*);
    bool (*initAnonymousNamespace)(const char*, const char*);
    struct native_bridge_namespace_t* (*createNamespace)(const char*, const char*, const char*, uint64_t, const char*, struct native_bridge_namespace_t*);
    bool (*linkNamespaces)(struct native_bridge_namespace_t*, struct native_bridge_namespace_t*, const char*);
    void* (*loadLibraryExt)(const char*, int, struct native_bridge_namespace_t*);
    struct native_bridge_namespace_t* (*getVendorNamespace)(void);
    struct native_bridge_namespace_t* (*getExportedNamespace)(const char*);
    void (*preZygoteFork)(void);
    void* (*getTrampolineWithJNICallType)(void*, const char*, const char*, uint32_t, AotcJniCallType);
    void* (*getTrampolineForFunctionPointer)(const void*, const char*, uint32_t, AotcJniCallType);
    bool (*isNativeBridgeFunctionPointer)(const void*);
} NativeBridgeCallbacks;
#ifdef __cplusplus
}
#endif
#endif
