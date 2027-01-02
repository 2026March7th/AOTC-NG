/* x86-64 test driver. Exercise the public callbacks without modifying the device's zygote. */
#include "native_bridge.h"
#include "call_count.h"
#include <android/log.h>
#include <android/api-level.h>
#include <android/native_activity.h>
#include <dlfcn.h>
#include <jni.h>
#include <stdio.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <unistd.h>
#include "../../bridge/profile_format.h"

typedef int (*MaskProbe)(int);

static void* check_thread_mask(void* arg) {
    sigset_t set, original, after;
    if (sigemptyset(&set) || sigaddset(&set, SIGWINCH) || pthread_sigmask(SIG_BLOCK, &set, &original)) return NULL;
    int ok = (*(MaskProbe*)arg)(SIGWINCH);
    if (pthread_sigmask(SIG_SETMASK, &original, &after)) return NULL;
    return ok == 1 && sigismember(&after, SIGWINCH) == 1 ? arg : NULL;
}

static jmethodID combine, mix_float;
static const char* method_shorty(JNIEnv* env, jmethodID method) {
    (void)env;
    if (method == combine) return "IJDLL";
    if (method == mix_float) return "FFD";
    return NULL;
}

#define CHECK(test) do { if (!(test)) { \
    __android_log_print(ANDROID_LOG_ERROR, "AotcProbe", "FAIL %s (%s)", #test, entry); \
    goto done; \
} } while (0)

JNIEXPORT jint JNICALL Java_org_aotc_probe_Probe_run(JNIEnv* env, jclass cls, jstring apk, jstring cache, jint phase) {
    const char* path = (*env)->GetStringUTFChars(env, apk, NULL);
    if (!path) return -1;
    const char* dir = (*env)->GetStringUTFChars(env, cache, NULL);
    if (!dir) {
        (*env)->ReleaseStringUTFChars(env, apk, path);
        return -1;
    }
    int result = -1;
    char entry[4096] = "libaotc.so";
    void* bridge = dlopen("libaotc.so", RTLD_NOW);
    const NativeBridgeCallbacks* nb = bridge ? dlsym(bridge, "NativeBridgeItf") : NULL;
    if (!nb) __android_log_print(ANDROID_LOG_ERROR, "AotcProbe", "%s", dlerror());
    CHECK(nb && nb->version == 8 && nb->isCompatibleWith(3) && nb->isCompatibleWith(8));
    CHECK(!nb->isCompatibleWith(9) && !nb->isCompatibleWith(0));
    setenv("AOTC_CACHE", dir, 1);
    setenv("AOTC_PROFILE", phase == 3 ? "1" : "0", 1);
    void (*stats)(uint64_t*, uint64_t*, uint64_t*, uint64_t*) = dlsym(bridge, "aotc_translation_stats");
    uint64_t (*fills)(void) = dlsym(bridge, "aotc_fallback_count");
    CHECK(stats && fills && !fills());
    uint64_t builds, hits, misses, runs;
    if (phase == 3) unsetenv("AOTC_MODE");
    else if (phase == 5 || phase == 6 || phase == 7) setenv("AOTC_MODE", "hybrid", 1);
    else if (phase == 4) setenv("AOTC_MODE", "static", 1);
    else setenv("AOTC_MODE", phase == 1 ? "prepare" : "load-only", 1);
    static const struct NativeBridgeRuntimeCallbacks art_callbacks = {.getMethodShorty = method_shorty};
    if (phase == 3) {
        combine = (*env)->GetStaticMethodID(env, cls, "combine", "(JDLjava/lang/String;[I)I");
        CHECK(combine);
        mix_float = (*env)->GetStaticMethodID(env, cls, "mixFloat", "(FD)F");
        CHECK(mix_float);
    }
    bool started = nb->initialize(phase == 3 ? &art_callbacks : NULL, dir, "x86_64");
    if (phase == 0) {
        const char* error = nb->getError();
        CHECK(!started && error && strstr(error, "static object missing"));
        stats(&builds, &hits, &misses, &runs);
        CHECK(!builds && !hits && !misses && !runs);
        result = 0;
        goto done;
    }
    if (!started) __android_log_print(ANDROID_LOG_ERROR, "AotcProbe", "%s", nb->getError());
    CHECK(started);
    CHECK(!nb->isPathSupported("/product/app/WebView.apk!/lib/x86_64"));
    CHECK(nb->isPathSupported("/data/app/a/base.apk!/lib/arm64-v8a:/system/lib64"));
    CHECK(nb->isPathSupported("/data/app/a/lib/arm64"));
    snprintf(entry, sizeof entry, "%s!/lib/x86_64/libprobe.so", path);
    CHECK(!nb->isSupported(entry));
    snprintf(entry, sizeof entry, "%s!/lib/arm64-v8a/libmissing.so", path);
    CHECK(!nb->isSupported(entry));
    CHECK(!nb->loadLibrary(entry, RTLD_NOW));
    snprintf(entry, sizeof entry, "%s!/assets/truncated.bin", path);
    CHECK(!nb->loadLibrary(entry, RTLD_NOW));
    snprintf(entry, sizeof entry, "%s!/assets/compressed.bin", path);
    CHECK(!nb->isSupported(entry));
    CHECK(!nb->loadLibrary(entry, RTLD_NOW));
    snprintf(entry, sizeof entry, "%s!/lib/arm64-v8a/libanswer.so", path);
    CHECK(nb->isSupported(entry));
    void* lib = nb->loadLibraryExt(entry, RTLD_NOW, NULL);
    if (!lib) __android_log_print(ANDROID_LOG_ERROR, "AotcProbe", "%s", nb->getError());
    CHECK(lib);
    CHECK(nb->loadLibrary(entry, RTLD_NOW) == lib);
    if (phase == 1) {
        CHECK(!nb->getTrampoline(lib, "JNI_OnLoad", NULL, 0));
        snprintf(entry, sizeof entry, "%s/liblocal.so", dir);
        CHECK(!nb->loadLibrary(entry, RTLD_NOW));
        snprintf(entry, sizeof entry, "%s!/lib/arm64-v8a/libactivity.so", path);
        CHECK(nb->loadLibrary(entry, RTLD_NOW));
        snprintf(entry, sizeof entry, "%s!/lib/arm64-v8a/liboptional.so", path);
        CHECK(nb->loadLibrary(entry, RTLD_NOW));
        stats(&builds, &hits, &misses, &runs);
        __android_log_print(ANDROID_LOG_INFO, "AotcProbe", "prepare builds=%" PRIu64 " guest=%" PRIu64, builds, runs);
        CHECK(builds >= 4 && !hits && !misses && !runs);
        result = 1;
        goto done;
    }
    JavaVM* vm = NULL;
    CHECK((*env)->GetJavaVM(env, &vm) == JNI_OK);
    typedef jint (*OnLoad)(JavaVM*, void*);
    OnLoad on_load = (OnLoad)nb->getTrampolineWithJNICallType(
        lib, "JNI_OnLoad", NULL, 0, AOTC_JNI_CRITICAL);
    CHECK(on_load);
    CHECK(nb->getTrampoline(lib, "JNI_OnLoad", NULL, 0) == (void*)on_load);
    CHECK(on_load(vm, NULL) == JNI_VERSION_1_6);
    void* sibling = nb->loadLibrary("libsibling.so", RTLD_NOW);
    CHECK(sibling && !nb->getTrampoline(sibling, "JNI_OnLoad", NULL, 0));
    typedef jint (*Answer)(JNIEnv*, jclass, jint);
    snprintf(entry, sizeof entry, "%s/liblocal.so", dir);
    CHECK(!nb->isSupported(entry));
    void* local = nb->loadLibraryExt(entry, RTLD_NOW, NULL);
    CHECK(local && nb->loadLibrary(entry, RTLD_NOW) == local);
    CHECK(!nb->getTrampoline(local, "Java_org_aotc_probe_Probe_answer", "II", 2));
    CHECK(!nb->unloadLibrary(local));
    Answer local_fn = (Answer)nb->getTrampoline(local, "Java_org_aotc_probe_Probe_local", "II", 2);
    CHECK(local_fn && !nb->isNativeBridgeFunctionPointer((void*)local_fn) && local_fn(env, cls, 41) == 42);
    CHECK(!nb->unloadLibrary(local));
    Answer answer = (Answer)nb->getTrampoline(lib, "Java_org_aotc_probe_Probe_answer", "II", 0);
    CHECK(answer);
    CHECK(!nb->getTrampolineWithJNICallType(
        lib, "Java_org_aotc_probe_Probe_answer", NULL, 0, AOTC_JNI_CRITICAL));
    CHECK(answer(env, cls, 3) == 12);
    CHECK(answer(env, cls, 3) == 12); /* the same AOT entry after mprotect */
    typedef jint (*Platform)(jlong);
    Platform platform = (Platform)nb->getTrampolineWithJNICallType(
        lib, "Java_org_aotc_probe_Probe_platform", "IJ", 2, AOTC_JNI_CRITICAL);
    void* parse = dlsym(RTLD_DEFAULT, "atoi");
    CHECK(platform && parse && platform((jlong)(uintptr_t)parse) == 42);
    CHECK(!nb->isNativeBridgeFunctionPointer((void*)answer));
    CHECK(nb->getTrampolineForFunctionPointer((void*)answer, "II", 2, AOTC_JNI_REGULAR) == (void*)answer);
    typedef jint (*Critical)(int, int, int, int, int, int, int, int, int);
    const char* symbol = "Java_org_aotc_probe_Probe_critical";
    Critical critical = (Critical)nb->getTrampolineWithJNICallType(lib, symbol, "IIIIIIIIII", 10, AOTC_JNI_CRITICAL);
    CHECK(critical && critical(1, 2, 3, 4, 5, 6, 7, 8, 9) == 45);
    void* wrapped = nb->getTrampoline(lib, symbol, "IIIIIIIIII", 10);
    CHECK(wrapped && nb->getTrampolineForFunctionPointer(wrapped, "IIIIIIIIII", 10,
                                                         AOTC_JNI_CRITICAL) == (void*)critical);
    snprintf(entry, sizeof entry, "%s!/lib/arm64-v8a/libactivity.so", path);
    void* activity_lib = nb->loadLibrary(entry, RTLD_NOW);
    CHECK(activity_lib);
    ANativeActivity_createFunc* create = (ANativeActivity_createFunc*)nb->getTrampoline(
        activity_lib, "ANativeActivity_onCreate", NULL, 0);
    CHECK(create);
    ANativeActivityCallbacks callbacks = {0};
    ANativeActivity activity = {.callbacks = &callbacks, .vm = vm, .env = env, .internalDataPath = dir,
                                .sdkVersion = android_get_device_api_level()};
    int state[2] = {0, phase};
    create(&activity, state, sizeof state);
    CHECK(state[0] == 1 && callbacks.onStart && callbacks.onDestroy);
    callbacks.onStart(&activity);
    if (state[0] != 2) __android_log_print(ANDROID_LOG_ERROR, "AotcProbe", "activity step %d", state[0]);
    CHECK(state[0] == 2);
    callbacks.onDestroy(&activity);
    CHECK(state[0] == 3 && !activity.instance);
    MaskProbe mask_probe = (MaskProbe)nb->getTrampolineWithJNICallType(
        activity_lib, "Java_org_aotc_probe_Probe_threadMask", "II", 2, AOTC_JNI_CRITICAL);
    pthread_t worker;
    void* mask_result = NULL;
    CHECK(mask_probe && !pthread_create(&worker, NULL, check_thread_mask, &mask_probe));
    CHECK(!pthread_join(worker, &mask_result) && mask_result == &mask_probe);
    void (*dynamic)(uint64_t*, uint64_t*, uint64_t*) = dlsym(bridge, "aotc_dynamic_stats");
    CHECK(dynamic);
    uint64_t compiled, calls, changed;
    dynamic(&compiled, &calls, &changed);
    __android_log_print(ANDROID_LOG_INFO, "AotcProbe", "phase=%d dynamic=%" PRIu64 " calls=%" PRIu64
                        " changes=%" PRIu64, phase, compiled, calls, changed);
    if (phase == 3) {
        /* Two RX versions, two cross-page entries and four mutable words.
           Only the changed successor needs one more translation. */
        CHECK(compiled == 9 && calls == 17 && changed >= 2);
    } else if (phase == 5) {
        /* One dynamic loop and one dynamic leaf. Two ways use each. */
        CHECK(compiled == 2 && calls == 2 * 14 * (AOTC_CALL_COUNT + 1) && !changed);
    } else if (phase == 6) {
        /* 14 timed sequences, twelve new ones, then revisit the first. */
        CHECK(calls == 96 * (14 * 501 + 13) && changed == 13);
        CHECK(compiled == 14 * 96 + 13);
    } else if (phase == 7) {
        /* Timed comparisons may include an older bridge with more churn. */
        CHECK(calls == 14 * 1536 && compiled >= 1536 && compiled <= calls && !changed);
    } else CHECK(!compiled && !calls && !changed);
    stats(&builds, &hits, &misses, &runs);
    __android_log_print(ANDROID_LOG_INFO, "AotcProbe", "phase=%d builds=%" PRIu64 " hits=%" PRIu64
                        " misses=%" PRIu64 " guest=%" PRIu64, phase, builds, hits, misses, runs);
    CHECK(!builds && hits >= 4 && !misses && runs && !fills());
    if (phase == 3) {
        typedef jint (*Intermediate)(int);
        Intermediate jump = (Intermediate)nb->getTrampolineWithJNICallType(
            lib, "Java_org_aotc_probe_Probe_intermediate", "II", 2, AOTC_JNI_CRITICAL);
        CHECK(jump && jump(0) == 41 && !fills());
        CHECK(jump(1) == 42 && jump(5) == 46 && !fills());
        CHECK(jump(6) == 47 && fills() == 1);
        CHECK(jump(6) == 47 && jump(1) == 42 && jump(0) == 41 && fills() == 1);
        stats(&builds, &hits, &misses, &runs);
        CHECK(builds == 1 && !misses);
        snprintf(entry, sizeof entry, "%s/android-aot/aotc-profile-%d.bin", dir, getpid());
        FILE* file = fopen(entry, "rb");
        CHECK(file != NULL);
        Profile snapshot;
        size_t n = fread(&snapshot, 1, sizeof snapshot, file);
        fclose(file);
        CHECK(n == sizeof snapshot && snapshot.version == 4 && snapshot.pid == (uint64_t)getpid());
        CHECK(snapshot.aot && snapshot.hits >= 4 && !snapshot.builds);
        CHECK(snapshot.dynamic_builds == compiled && snapshot.dynamic_calls == calls);
        /* One RX hit, then 3 unchanged RWX words and finally all 4. */
        CHECK(snapshot.dynamic_links == 8 && snapshot.dynamic_changes == changed);
        CHECK(snapshot.fills == 1 && snapshot.jit >= calls + 2 && !snapshot.fault);
        __android_log_print(ANDROID_LOG_INFO, "AotcProbe", "hybrid fills=1 reused=1 aot=%" PRIu64
                            " jit=%" PRIu64, (uint64_t)snapshot.aot, (uint64_t)snapshot.jit);
        typedef jlong (*Configure)(jint);
        Configure configure = (Configure)nb->getTrampolineWithJNICallType(
            lib, "Java_org_aotc_probe_Probe_callback", "JI", 2, AOTC_JNI_CRITICAL);
        CHECK(configure);
        void* raw = (void*)(uintptr_t)configure(0);
        CHECK(raw && !nb->isNativeBridgeFunctionPointer(raw));
        CHECK(!configure(1) && nb->isNativeBridgeFunctionPointer(raw));
        CHECK(!nb->isNativeBridgeFunctionPointer((char*)raw + 1));
        void* stub = nb->getTrampolineForFunctionPointer(raw, "II", 2, AOTC_JNI_CRITICAL);
        CHECK(stub && stub != raw && !nb->isNativeBridgeFunctionPointer(stub));
        Intermediate callback = (Intermediate)stub;
        CHECK(callback(40) == 41 && callback(41) == 42);
        CHECK(!configure(2) && nb->isNativeBridgeFunctionPointer(raw) && callback(40) == 42);
        CHECK(!configure(3) && callback(40) == 43);
        CHECK(!configure(4) && !nb->isNativeBridgeFunctionPointer(raw));
        CHECK(!configure(5) && !nb->isNativeBridgeFunctionPointer(raw));
        __android_log_print(ANDROID_LOG_INFO, "AotcProbe", "anonymous JNI callback 41 42 43 revoked");
        Intermediate rewrite = (Intermediate)nb->getTrampolineWithJNICallType(
            lib, "Java_org_aotc_probe_Probe_rewrite", "II", 2, AOTC_JNI_CRITICAL);
        CHECK(rewrite && rewrite(0) == 4141);
        dynamic(&compiled, &calls, &changed);
        uint64_t before = calls;
        CHECK(rewrite(1) == 4242 && rewrite(0) == 4242);
        dynamic(&compiled, &calls, &changed);
        CHECK(calls >= before + 4);
        __android_log_print(ANDROID_LOG_INFO, "AotcProbe", "rewritten ELF direct and tail calls 4141 4242 4242");
    }
    if (phase >= 2 && phase <= 4) {
        typedef jint (*FileCode)(jlong, jint);
        FileCode file_code = (FileCode)nb->getTrampolineWithJNICallType(
            activity_lib, "Java_org_aotc_probe_Probe_fileCode", "IJI", 3, AOTC_JNI_CRITICAL);
        dynamic(&compiled, &calls, &changed);
        uint64_t prior = calls;
        CHECK(file_code && file_code((jlong)(uintptr_t)dir, phase == 3) == 1);
        dynamic(&compiled, &calls, &changed);
        CHECK(phase == 3 ? calls >= prior + 3 : !compiled && !calls && !changed);
        __android_log_print(ANDROID_LOG_INFO, "AotcProbe", "phase=%d private file mapping OK", phase);
    }
    CHECK(answer(env, cls, 18) == 42);
    typedef void (*OnUnload)(JavaVM*, void*);
    OnUnload unload = (OnUnload)nb->getTrampolineWithJNICallType(
        lib, "JNI_OnUnload", NULL, 0, AOTC_JNI_CRITICAL);
    int marker = 0;
    CHECK(unload);
    CHECK(nb->getTrampoline(lib, "JNI_OnUnload", NULL, 0) == (void*)unload);
    unload(vm, &marker);
    CHECK(marker == 42);
    result = marker;
done:
    (*env)->ReleaseStringUTFChars(env, apk, path);
    (*env)->ReleaseStringUTFChars(env, cache, dir);
    return result;
}
