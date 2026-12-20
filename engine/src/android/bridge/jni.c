/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* ART owns class lookup, references, strings and native registration. Translate
   the guest invocation tables and AArch64 variadic arguments at the boundary. */
#define _GNU_SOURCE
#include "android/bridge/args.h"
#include "android/bridge/bridge.h"
#include "android/bridge/hle.h"
#include "android/bridge/hle_impl.h"
#include "android/bridge/jni.h"
#include "android/bridge/linker.h"
#include "android/nativebridge/trampoline.h"
#include "common/utilities/common.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include "android/bridge/log.h"
#define jni_diag(...) aotc_logf(4, "aotc-jni", __VA_ARGS__)

/* the JNINativeInterface's functions, by index (jni.h, JNI 1.6 and Android's), the kind of each one's result
   (hle_call's), and whether it takes variable arguments (... or a va_list) */
typedef struct {
    const char* name;
    char kind;
    unsigned char variadic;
} JniFunction;
enum { JNI_FUNCTIONS = 233 };
static const JniFunction functions[JNI_FUNCTIONS] = {
    {"reserved", 'V', 0}, {"reserved", 'V', 0}, {"reserved", 'V', 0}, {"reserved", 'V', 0}, {"GetVersion", 'I', 0},
    {"DefineClass", 'I', 0}, {"FindClass", 'I', 0}, {"FromReflectedMethod", 'I', 0}, {"FromReflectedField", 'I', 0},
    {"ToReflectedMethod", 'I', 0}, {"GetSuperclass", 'I', 0}, {"IsAssignableFrom", 'I', 0},
    {"ToReflectedField", 'I', 0}, {"Throw", 'I', 0}, {"ThrowNew", 'I', 0}, {"ExceptionOccurred", 'I', 0},
    {"ExceptionDescribe", 'V', 0}, {"ExceptionClear", 'V', 0}, {"FatalError", 'V', 0}, {"PushLocalFrame", 'I', 0},
    {"PopLocalFrame", 'I', 0}, {"NewGlobalRef", 'I', 0}, {"DeleteGlobalRef", 'V', 0}, {"DeleteLocalRef", 'V', 0},
    {"IsSameObject", 'I', 0}, {"NewLocalRef", 'I', 0}, {"EnsureLocalCapacity", 'I', 0}, {"AllocObject", 'I', 0},
    {"NewObject", 'I', 1}, {"NewObjectV", 'I', 1}, {"NewObjectA", 'I', 0}, {"GetObjectClass", 'I', 0},
    {"IsInstanceOf", 'I', 0}, {"GetMethodID", 'I', 0}, {"CallObjectMethod", 'I', 1}, {"CallObjectMethodV", 'I', 1},
    {"CallObjectMethodA", 'I', 0}, {"CallBooleanMethod", 'I', 1}, {"CallBooleanMethodV", 'I', 1},
    {"CallBooleanMethodA", 'I', 0}, {"CallByteMethod", 'I', 1}, {"CallByteMethodV", 'I', 1},
    {"CallByteMethodA", 'I', 0}, {"CallCharMethod", 'I', 1}, {"CallCharMethodV", 'I', 1}, {"CallCharMethodA", 'I', 0},
    {"CallShortMethod", 'I', 1}, {"CallShortMethodV", 'I', 1}, {"CallShortMethodA", 'I', 0},
    {"CallIntMethod", 'I', 1}, {"CallIntMethodV", 'I', 1}, {"CallIntMethodA", 'I', 0}, {"CallLongMethod", 'I', 1},
    {"CallLongMethodV", 'I', 1}, {"CallLongMethodA", 'I', 0}, {"CallFloatMethod", 'F', 1},
    {"CallFloatMethodV", 'F', 1}, {"CallFloatMethodA", 'F', 0}, {"CallDoubleMethod", 'D', 1},
    {"CallDoubleMethodV", 'D', 1}, {"CallDoubleMethodA", 'D', 0}, {"CallVoidMethod", 'V', 1},
    {"CallVoidMethodV", 'V', 1}, {"CallVoidMethodA", 'V', 0}, {"CallNonvirtualObjectMethod", 'I', 1},
    {"CallNonvirtualObjectMethodV", 'I', 1}, {"CallNonvirtualObjectMethodA", 'I', 0},
    {"CallNonvirtualBooleanMethod", 'I', 1}, {"CallNonvirtualBooleanMethodV", 'I', 1},
    {"CallNonvirtualBooleanMethodA", 'I', 0}, {"CallNonvirtualByteMethod", 'I', 1},
    {"CallNonvirtualByteMethodV", 'I', 1}, {"CallNonvirtualByteMethodA", 'I', 0},
    {"CallNonvirtualCharMethod", 'I', 1}, {"CallNonvirtualCharMethodV", 'I', 1},
    {"CallNonvirtualCharMethodA", 'I', 0}, {"CallNonvirtualShortMethod", 'I', 1},
    {"CallNonvirtualShortMethodV", 'I', 1}, {"CallNonvirtualShortMethodA", 'I', 0},
    {"CallNonvirtualIntMethod", 'I', 1}, {"CallNonvirtualIntMethodV", 'I', 1}, {"CallNonvirtualIntMethodA", 'I', 0},
    {"CallNonvirtualLongMethod", 'I', 1}, {"CallNonvirtualLongMethodV", 'I', 1},
    {"CallNonvirtualLongMethodA", 'I', 0}, {"CallNonvirtualFloatMethod", 'F', 1},
    {"CallNonvirtualFloatMethodV", 'F', 1}, {"CallNonvirtualFloatMethodA", 'F', 0},
    {"CallNonvirtualDoubleMethod", 'D', 1}, {"CallNonvirtualDoubleMethodV", 'D', 1},
    {"CallNonvirtualDoubleMethodA", 'D', 0}, {"CallNonvirtualVoidMethod", 'V', 1},
    {"CallNonvirtualVoidMethodV", 'V', 1}, {"CallNonvirtualVoidMethodA", 'V', 0}, {"GetFieldID", 'I', 0},
    {"GetObjectField", 'I', 0}, {"GetBooleanField", 'I', 0}, {"GetByteField", 'I', 0}, {"GetCharField", 'I', 0},
    {"GetShortField", 'I', 0}, {"GetIntField", 'I', 0}, {"GetLongField", 'I', 0}, {"GetFloatField", 'F', 0},
    {"GetDoubleField", 'D', 0}, {"SetObjectField", 'V', 0}, {"SetBooleanField", 'V', 0}, {"SetByteField", 'V', 0},
    {"SetCharField", 'V', 0}, {"SetShortField", 'V', 0}, {"SetIntField", 'V', 0}, {"SetLongField", 'V', 0},
    {"SetFloatField", 'V', 0}, {"SetDoubleField", 'V', 0}, {"GetStaticMethodID", 'I', 0},
    {"CallStaticObjectMethod", 'I', 1}, {"CallStaticObjectMethodV", 'I', 1}, {"CallStaticObjectMethodA", 'I', 0},
    {"CallStaticBooleanMethod", 'I', 1}, {"CallStaticBooleanMethodV", 'I', 1}, {"CallStaticBooleanMethodA", 'I', 0},
    {"CallStaticByteMethod", 'I', 1}, {"CallStaticByteMethodV", 'I', 1}, {"CallStaticByteMethodA", 'I', 0},
    {"CallStaticCharMethod", 'I', 1}, {"CallStaticCharMethodV", 'I', 1}, {"CallStaticCharMethodA", 'I', 0},
    {"CallStaticShortMethod", 'I', 1}, {"CallStaticShortMethodV", 'I', 1}, {"CallStaticShortMethodA", 'I', 0},
    {"CallStaticIntMethod", 'I', 1}, {"CallStaticIntMethodV", 'I', 1}, {"CallStaticIntMethodA", 'I', 0},
    {"CallStaticLongMethod", 'I', 1}, {"CallStaticLongMethodV", 'I', 1}, {"CallStaticLongMethodA", 'I', 0},
    {"CallStaticFloatMethod", 'F', 1}, {"CallStaticFloatMethodV", 'F', 1}, {"CallStaticFloatMethodA", 'F', 0},
    {"CallStaticDoubleMethod", 'D', 1}, {"CallStaticDoubleMethodV", 'D', 1}, {"CallStaticDoubleMethodA", 'D', 0},
    {"CallStaticVoidMethod", 'V', 1}, {"CallStaticVoidMethodV", 'V', 1}, {"CallStaticVoidMethodA", 'V', 0},
    {"GetStaticFieldID", 'I', 0}, {"GetStaticObjectField", 'I', 0}, {"GetStaticBooleanField", 'I', 0},
    {"GetStaticByteField", 'I', 0}, {"GetStaticCharField", 'I', 0}, {"GetStaticShortField", 'I', 0},
    {"GetStaticIntField", 'I', 0}, {"GetStaticLongField", 'I', 0}, {"GetStaticFloatField", 'F', 0},
    {"GetStaticDoubleField", 'D', 0}, {"SetStaticObjectField", 'V', 0}, {"SetStaticBooleanField", 'V', 0},
    {"SetStaticByteField", 'V', 0}, {"SetStaticCharField", 'V', 0}, {"SetStaticShortField", 'V', 0},
    {"SetStaticIntField", 'V', 0}, {"SetStaticLongField", 'V', 0}, {"SetStaticFloatField", 'V', 0},
    {"SetStaticDoubleField", 'V', 0}, {"NewString", 'I', 0}, {"GetStringLength", 'I', 0}, {"GetStringChars", 'I', 0},
    {"ReleaseStringChars", 'V', 0}, {"NewStringUTF", 'I', 0}, {"GetStringUTFLength", 'I', 0},
    {"GetStringUTFChars", 'I', 0}, {"ReleaseStringUTFChars", 'V', 0}, {"GetArrayLength", 'I', 0},
    {"NewObjectArray", 'I', 0}, {"GetObjectArrayElement", 'I', 0}, {"SetObjectArrayElement", 'V', 0},
    {"NewBooleanArray", 'I', 0}, {"NewByteArray", 'I', 0}, {"NewCharArray", 'I', 0}, {"NewShortArray", 'I', 0},
    {"NewIntArray", 'I', 0}, {"NewLongArray", 'I', 0}, {"NewFloatArray", 'I', 0}, {"NewDoubleArray", 'I', 0},
    {"GetBooleanArrayElements", 'I', 0}, {"GetByteArrayElements", 'I', 0}, {"GetCharArrayElements", 'I', 0},
    {"GetShortArrayElements", 'I', 0}, {"GetIntArrayElements", 'I', 0}, {"GetLongArrayElements", 'I', 0},
    {"GetFloatArrayElements", 'I', 0}, {"GetDoubleArrayElements", 'I', 0}, {"ReleaseBooleanArrayElements", 'V', 0},
    {"ReleaseByteArrayElements", 'V', 0}, {"ReleaseCharArrayElements", 'V', 0}, {"ReleaseShortArrayElements", 'V', 0},
    {"ReleaseIntArrayElements", 'V', 0}, {"ReleaseLongArrayElements", 'V', 0}, {"ReleaseFloatArrayElements", 'V', 0},
    {"ReleaseDoubleArrayElements", 'V', 0}, {"GetBooleanArrayRegion", 'V', 0}, {"GetByteArrayRegion", 'V', 0},
    {"GetCharArrayRegion", 'V', 0}, {"GetShortArrayRegion", 'V', 0}, {"GetIntArrayRegion", 'V', 0},
    {"GetLongArrayRegion", 'V', 0}, {"GetFloatArrayRegion", 'V', 0}, {"GetDoubleArrayRegion", 'V', 0},
    {"SetBooleanArrayRegion", 'V', 0}, {"SetByteArrayRegion", 'V', 0}, {"SetCharArrayRegion", 'V', 0},
    {"SetShortArrayRegion", 'V', 0}, {"SetIntArrayRegion", 'V', 0}, {"SetLongArrayRegion", 'V', 0},
    {"SetFloatArrayRegion", 'V', 0}, {"SetDoubleArrayRegion", 'V', 0}, {"RegisterNatives", 'I', 0},
    {"UnregisterNatives", 'I', 0}, {"MonitorEnter", 'I', 0}, {"MonitorExit", 'I', 0}, {"GetJavaVM", 'I', 0},
    {"GetStringRegion", 'V', 0}, {"GetStringUTFRegion", 'V', 0}, {"GetPrimitiveArrayCritical", 'I', 0},
    {"ReleasePrimitiveArrayCritical", 'V', 0}, {"GetStringCritical", 'I', 0}, {"ReleaseStringCritical", 'V', 0},
    {"NewWeakGlobalRef", 'I', 0}, {"DeleteWeakGlobalRef", 'V', 0}, {"ExceptionCheck", 'I', 0},
    {"NewDirectByteBuffer", 'I', 0}, {"GetDirectBufferAddress", 'I', 0}, {"GetDirectBufferCapacity", 'I', 0},
    {"GetObjectRefType", 'I', 0},
};

/* the guest's JNIEnv of a thread: its table, and the host's JNIEnv it stands for */
typedef struct {
    uint64_t table;
    JNIEnv* host;
} GuestEnv;
/* the guest's JavaVM */
typedef struct {
    uint64_t table;
} GuestVm;

static struct {
    JavaVM* vm;
    uint64_t env_table[JNI_FUNCTIONS];
    uint64_t vm_table[8];
    GuestVm guest_vm;
    pthread_mutex_t lock;
    /* the parameters of each method ID (one letter each: ZBCSIJFDL), open addressing by the ID */
    struct Method {
        jmethodID id;
        char* params;
    }* methods;
    size_t method_capacity, method_count;
    BridgeMethodShorty shorty;
    _Atomic bool started;
} j = {.lock = PTHREAD_MUTEX_INITIALIZER};

static _Thread_local GuestEnv* t_env;

/* ---- the guest's JNIEnv of this thread ---- */

static void env_end(void* what) {
    if (t_env == what) t_env = NULL;
    free(what);
}
static GuestEnv* guest_env(JNIEnv* host) {
    if (!t_env) {
        t_env = snx_alloc(sizeof *t_env);
        t_env->table = (uint64_t)(uintptr_t)j.env_table;
        bridge_thread_keep(env_end, t_env);
    }
    t_env->host = host;
    return t_env;
}
static JNIEnv* host_env(uint64_t guest) {
    return ((const GuestEnv*)(uintptr_t)guest)->host;
}
JNIEnv* bridge_jni_host(uint64_t guest_env) {
    return host_env(guest_env);
}
uint64_t bridge_jni_env(JNIEnv* host) { return (uint64_t)(uintptr_t)guest_env(host); }

/* ---- method signatures ---- */

/* NativeBridge supplies getMethodShorty. The standalone loader can omit
   it, in which case remember signatures when guest code acquires method IDs. */
void bridge_jni_set_shorty(BridgeMethodShorty shorty) { j.shorty = shorty; }

static char descriptor(const char** cursor, bool result) {
    const char* p = *cursor;
    while (*p == '[') ++p;
    bool array = p != *cursor;
    char t = *p;
    if (t == 'L') {
        const char* end = strchr(p, ';');
        if (!end || end == p + 1) return 0;
        p = end;
    } else if (!t || (!strchr("ZBCSIJFD", t) && !(result && !array && t == 'V'))) return 0;
    *cursor = p + 1;
    return array ? 'L' : t;
}

static bool method_shorty(const char* sig, char out[257]) {
    if (!sig) return false;
    if (*sig == '!') ++sig;
    if (*sig++ != '(') return false;
    unsigned n = 1;
    while (*sig != ')') {
        if (n == 256 || !(out[n] = descriptor(&sig, false))) return false;
        ++n;
    }
    ++sig;
    out[n] = 0;
    out[0] = descriptor(&sig, true);
    return out[0] && !*sig;
}

static size_t method_slot(jmethodID id) {
    size_t mask = j.method_capacity - 1, i = (size_t)(((uintptr_t)id >> 3) * 0x9e3779b97f4a7c15ull) & mask;
    while (j.methods[i].id && j.methods[i].id != id) i = (i + 1) & mask;
    return i;
}
static void record_method(jmethodID id, const char* params) {
    pthread_mutex_lock(&j.lock);
    if ((j.method_count + 1) * 2 > j.method_capacity) {
        size_t capacity = j.method_capacity;
        size_t next = capacity ? capacity * 2 : 128;
        struct Method* table = calloc(next, sizeof *table);
        if (!table) goto done;
        struct Method* old = j.methods;
        j.methods = table;
        j.method_capacity = next;
        for (size_t i = 0; i < capacity; ++i)
            if (old[i].id) j.methods[method_slot(old[i].id)] = old[i];
        free(old);
    }
    size_t i = method_slot(id);
    if (!j.methods[i].id) {
        char* copy = strdup(params);
        if (copy) {
            j.methods[i] = (struct Method){id, copy};
            ++j.method_count;
        }
    }
done:
    pthread_mutex_unlock(&j.lock);
}
static const char* method_params(jmethodID id) {
    pthread_mutex_lock(&j.lock);
    const char* p = j.method_capacity ? j.methods[method_slot(id)].params : NULL;
    pthread_mutex_unlock(&j.lock);
    return p;
}

/* ---- the JNIEnv functions ---- */

static void jni_generic(CPU* c, void* data) {
    unsigned i = (unsigned)(uintptr_t)data;
    JNIEnv* env = host_env(X(0));
    X(0) = (uint64_t)(uintptr_t)env;
    hle_call(c, ((void**)*env)[i], functions[i].kind, NULL);
}

static void jni_get_method(CPU* c, void* data) {
    const char* sig = STR(3);
    jni_generic(c, data);
    char shorty[257];
    if (X(0) && method_shorty(sig, shorty)) record_method((jmethodID)PTR(0), shorty + 1);
}

/* Standalone fallback for Method and Constructor. Keep temporary references
   in a local frame and preserve any exceptions raised by ART. */
static void jni_from_reflected(CPU* c, void* data) {
    JNIEnv* env = host_env(X(0));
    jobject method = PTR(1);
    jni_generic(c, data);
    jmethodID id = (jmethodID)PTR(0);
    if (!id || method_params(id) || (*env)->PushLocalFrame(env, 8) < 0) return;
    jclass type = (*env)->GetObjectClass(env, method);
    jmethodID get_types = type ? (*env)->GetMethodID(env, type, "getParameterTypes", "()[Ljava/lang/Class;") : NULL;
    jobjectArray types = get_types ? (*env)->CallObjectMethod(env, method, get_types) : NULL;
    if ((*env)->ExceptionCheck(env) || !types) goto done;
    jsize count = (*env)->GetArrayLength(env, types);
    char params[256];
    if ((size_t)count >= sizeof params) goto done;
    jclass cls = (*env)->FindClass(env, "java/lang/Class");
    jmethodID get_name = cls ? (*env)->GetMethodID(env, cls, "getName", "()Ljava/lang/String;") : NULL;
    if (!get_name) goto done;
    for (jsize i = 0; i < count; ++i) {
        jobject t = (*env)->GetObjectArrayElement(env, types, i);
        if (!t) goto done;
        jstring name = (*env)->CallObjectMethod(env, t, get_name);
        if ((*env)->ExceptionCheck(env) || !name) goto done;
        const char* str = (*env)->GetStringUTFChars(env, name, NULL);
        if (!str) goto done;
        static const char* const primitives[] = {"boolean", "byte", "char", "short", "int", "long", "float", "double"};
        params[i] = 'L';
        for (unsigned k = 0; k < sizeof primitives / sizeof *primitives; ++k)
            if (!strcmp(str, primitives[k])) params[i] = "ZBCSIJFD"[k];
        (*env)->ReleaseStringUTFChars(env, name, str);
        (*env)->DeleteLocalRef(env, name);
        (*env)->DeleteLocalRef(env, t);
    }
    params[count] = 0;
    record_method(id, params);
done:
    (*env)->PopLocalFrame(env, NULL);
}

/* Call<Type>Method, CallNonvirtual..., CallStatic... and NewObject with ... or a va_list: the arguments read by the
   method's signature into jvalues, then the A form, which is two entries (...) or one (V) after */
static void jni_variadic(CPU* c, void* data) {
    unsigned i = (unsigned)(uintptr_t)data;
    const char* name = functions[i].name;
    bool va = name[strlen(name) - 1] == 'V';
    bool nonvirtual = !strncmp(name, "CallNonvirtual", 14);
    unsigned id_at = nonvirtual ? 3 : 2;
    jmethodID id = (jmethodID)(uintptr_t)X(id_at);
    JNIEnv* env = host_env(X(0));
    const char* shorty = j.shorty && id ? j.shorty(env, id) : NULL;
    const char* params = j.shorty ? (shorty && *shorty ? shorty + 1 : NULL) : method_params(id);
    if (!params || strnlen(params, 256) >= 256) {
        if (!(*env)->ExceptionCheck(env)) {
            jclass err = (*env)->FindClass(env, "java/lang/IllegalStateException");
            if (err) {
                (*env)->ThrowNew(env, err, "AOTC cannot resolve JNI method parameters");
                (*env)->DeleteLocalRef(env, err);
            }
        }
        X(0) = 0;
        memset(&c->v[0], 0, sizeof c->v[0]);
        return;
    }
    GuestArgs a;
    if (va) args_from_va_list(&a, X(id_at + 1));
    else args_from_registers(&a, c, id_at + 1, 0);
    size_t n = strlen(params);
    jvalue* values = alloca((n ? n : 1) * sizeof *values);
    for (size_t k = 0; k < n; ++k) {
        switch (params[k]) {
        case 'Z': values[k].z = (jboolean)args_int(&a); break;
        case 'B': values[k].b = (jbyte)args_int(&a); break;
        case 'C': values[k].c = (jchar)args_int(&a); break;
        case 'S': values[k].s = (jshort)args_int(&a); break;
        case 'I': values[k].i = (jint)args_int(&a); break;
        case 'J': values[k].j = (jlong)args_int(&a); break;
        case 'F': values[k].f = (jfloat)args_double(&a); break; /* a variadic float comes as a double */
        case 'D': values[k].d = args_double(&a); break;
        default: values[k].l = (jobject)(uintptr_t)args_int(&a); break;
        }
    }
    X(0) = (uint64_t)(uintptr_t)env;
    X(id_at + 1) = (uint64_t)(uintptr_t)values;
    unsigned a_form = i + (va ? 1 : 2);
    hle_call(c, ((void**)*env)[a_form], functions[a_form].kind, NULL);
}

/* ART resolves overloads and class loaders by identity. Hand it host entry
   points for the exact methods instead of guessing from a short JNI name. */
static void* registered_entry(const JNINativeMethod* method) {
    if (!method->name || !method->signature || !method->fnPtr) return NULL;
    char shorty[257];
    if (!method_shorty(method->signature, shorty)) return NULL;
    const char* saved = aotc_save_shorty(shorty, (uint32_t)strlen(shorty));
    return saved ? aotc_make_trampoline("", (uintptr_t)method->fnPtr, saved) : NULL;
}

static void jni_register_natives(CPU* c, void* data) {
    (void)data;
    JNIEnv* env = host_env(X(0));
    jclass type = (jclass)PTR(1);
    const JNINativeMethod* guest = PTR(2);
    int32_t count = (int32_t)X(3);
    X(0) = (uint64_t)(int64_t)JNI_ERR;
    if (!type || count < 0 || (count && !guest) || (*env)->ExceptionCheck(env)) return;
    if (!count) { X(0) = JNI_OK; return; }
    JNINativeMethod* methods = calloc((size_t)count, sizeof *methods);
    if (!methods) return;
    for (int32_t i = 0; i < count; ++i) {
        methods[i] = guest[i];
        methods[i].fnPtr = registered_entry(&guest[i]);
        if (!methods[i].fnPtr) {
            free(methods);
            return;
        }
    }
    jint result = (*env)->RegisterNatives(env, type, methods, count);
    free(methods);
    if (result != JNI_OK) jni_diag("REGN", "ART registration failed: %d", result);
    X(0) = (uint64_t)(int64_t)result;
}

static void jni_get_java_vm(CPU* c, void* data) {
    (void)data;
    uint64_t vm = (uint64_t)(uintptr_t)&j.guest_vm;
    memcpy(PTR(1), &vm, sizeof vm);
    X(0) = 0;
}

/* ---- the JavaVM functions ---- */

static void vm_destroy(CPU* c, void* data) {
    (void)data;
    X(0) = (uint64_t)(int64_t)JNI_ERR;
}
static void vm_attach(CPU* c, void* data) {
    bool daemon = data != NULL;
    JNIEnv* env;
    JNIEnv** out = &env;
    jint r = daemon ? (*j.vm)->AttachCurrentThreadAsDaemon(j.vm, out, PTR(2))
                    : (*j.vm)->AttachCurrentThread(j.vm, out, PTR(2));
    if (r == JNI_OK) {
        uint64_t g = (uint64_t)(uintptr_t)guest_env(env);
        memcpy(PTR(1), &g, sizeof g);
    }
    X(0) = (uint64_t)(int64_t)r;
}
static void vm_detach(CPU* c, void* data) {
    (void)data;
    X(0) = (uint64_t)(int64_t)(*j.vm)->DetachCurrentThread(j.vm);
}
static void vm_get_env(CPU* c, void* data) {
    (void)data;
    JNIEnv* env;
    jint r = (*j.vm)->GetEnv(j.vm, (void**)&env, (jint)X(2));
    uint64_t guest = r == JNI_OK ? (uint64_t)(uintptr_t)guest_env(env) : 0;
    memcpy(PTR(1), &guest, sizeof guest);
    X(0) = (uint64_t)(int64_t)r;
}

static void make_tables(void) {
    for (unsigned i = 0; i < JNI_FUNCTIONS; ++i) {
        const char* name = functions[i].name;
        BridgeHandler h = functions[i].variadic ? jni_variadic : jni_generic;
        if (!j.shorty && (!strcmp(name, "GetMethodID") || !strcmp(name, "GetStaticMethodID"))) h = jni_get_method;
        else if (!j.shorty && !strcmp(name, "FromReflectedMethod")) h = jni_from_reflected;
        else if (!strcmp(name, "RegisterNatives")) h = jni_register_natives;
        else if (!strcmp(name, "GetJavaVM")) h = jni_get_java_vm;
        char* export = snx_format("JNIEnv::%s#%u", name, i);
        j.env_table[i] = i < 4 ? 0 : bridge_export(export, h, (void*)(uintptr_t)i);
        free(export);
    }
    j.vm_table[3] = bridge_export("JavaVM::DestroyJavaVM", vm_destroy, NULL);
    j.vm_table[4] = bridge_export("JavaVM::AttachCurrentThread", vm_attach, NULL);
    j.vm_table[5] = bridge_export("JavaVM::DetachCurrentThread", vm_detach, NULL);
    j.vm_table[6] = bridge_export("JavaVM::GetEnv", vm_get_env, NULL);
    j.vm_table[7] = bridge_export("JavaVM::AttachCurrentThreadAsDaemon", vm_attach, (void*)1);
    j.guest_vm.table = (uint64_t)(uintptr_t)j.vm_table;
}

bool bridge_jni_bootstrap(JavaVM* vm) {
    if (!vm) return false;
    if (!j.started) {
        j.vm = vm;
        make_tables();
        j.started = true;
    }
    return true;
}
uint64_t bridge_jni_guest_vm(void) {
    return (uint64_t)(uintptr_t)&j.guest_vm;
}

/* ART exposes one VM. Report only a published guest invocation table,
   including when this entry was obtained by native symbol lookup. */
static void created_vms(CPU* c, void* data) {
    (void)data;
    jsize capacity = (jsize)X(1);
    jsize* count = PTR(2);
    if (!count || capacity < 0 || (capacity && !X(0))) {
        X(0) = (uint64_t)(int64_t)JNI_EINVAL;
        return;
    }
    *count = capacity && j.started ? 1 : 0;
    if (*count) *(uint64_t*)PTR(0) = bridge_jni_guest_vm();
    X(0) = JNI_OK;
}

uint64_t bridge_jni_created_vms(void) {
    return bridge_export("JNI_GetCreatedJavaVMs", created_vms, NULL);
}

/* ART runtime/thread.h declares static Thread* CurrentFromGdb(). Preserve
   the opaque identity (including null on detached threads) without guessing
   a TLS offset. platform_entry already checked the exact symbol and address.
   Require the same loaded image that services this VM's GetEnv. */
static _Thread_local uint64_t current_art_thread;

bool bridge_jni_is_current(uint64_t thread) {
    return thread && thread == current_art_thread;
}

static void art_current_thread(CPU* c, void* data) {
    typedef void* (*CurrentThread)(void);
    current_art_thread = X(0) = (uintptr_t)((CurrentThread)data)();
}

uint64_t bridge_jni_current_thread(const void* image, void* address) {
    Dl_info owner;
    if (!j.started || !image || !address ||
        !dladdr((const void*)(*j.vm)->GetEnv, &owner) || owner.dli_fbase != image) return 0;
    return bridge_export("ART::Thread::CurrentFromGdb", art_current_thread, address);
}

uint64_t bridge_jni_symbol_by_jni_name(const char* jni_name) {
    if (!jni_name) return 0;
    uint64_t fn = linker_symbol(NULL, jni_name);
    if (fn) return fn;
    /* If ART gave the short name, the ELF may export the long name (overloaded
     * methods) -- but we cannot recover the argument signature from a short
     * name alone, so nothing more to try.  If ART gave the LONG name
     * ("...__argsig"), also try the short name: the common single-symbol case
     * exports only the short form. */
    const char* dunder = strstr(jni_name, "__");
    if (dunder) {
        char short_name[2048];
        size_t n = (size_t)(dunder - jni_name);
        if (n && n < sizeof short_name) {
            memcpy(short_name, jni_name, n);
            short_name[n] = 0;
            fn = linker_symbol(NULL, short_name);
            if (fn) return fn;
        }
    }
    return 0;
}
