/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* ART owns class lookup, references, strings and native registration. Translate
   the guest invocation tables and AArch64 variadic arguments at the boundary. */
#define _GNU_SOURCE
#include "android/bridge/args.h"
#include "android/bridge/art_stack.h"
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
#ifdef __ANDROID__
#include <android/api-level.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "android/bridge/log.h"
#define jni_diag(...) aotc_logf(4, "aotc-jni", __VA_ARGS__)

enum { JNI_FUNCTIONS = 233 };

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

/* Fixed calls use the target NDK signatures. Only guest varargs, method
   discovery and VM identity need handwritten argument conversion. */
typedef struct {
    const char* name;
    BridgeHandler handler;
} JniFunction;

static void jni_variadic(CPU*, void*);
static void jni_register_natives(CPU*, void*);
static void jni_get_java_vm(CPU*, void*);
#include "android/bridge/jni_calls.inc"

static void jni_get_method(CPU* c, void* data) {
    const char* sig = STR(3);
    functions[(uintptr_t)data].handler(c, data);
    char shorty[257];
    if (X(0) && method_shorty(sig, shorty)) record_method((jmethodID)PTR(0), shorty + 1);
}

/* Standalone fallback for Method and Constructor. Keep temporary references
   in a local frame and preserve any exceptions raised by ART. */
static void jni_from_reflected(CPU* c, void* data) {
    JNIEnv* env = host_env(X(0));
    jobject method = PTR(1);
    functions[(uintptr_t)data].handler(c, data);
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
    X(id_at + 1) = (uint64_t)(uintptr_t)values;
    unsigned a_form = i + (va ? 1 : 2);
    functions[a_form].handler(c, (void*)(uintptr_t)a_form);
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
        BridgeHandler h = functions[i].handler;
        if (!j.shorty && (!strcmp(name, "GetMethodID") || !strcmp(name, "GetStaticMethodID"))) h = jni_get_method;
        else if (!j.shorty && !strcmp(name, "FromReflectedMethod")) h = jni_from_reflected;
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
typedef void* (*CurrentThread)(void);
/* This is the VM's accessor, never the opaque pointer it returns. */
static _Atomic(CurrentThread) current_thread;
static bool owns_vm(const void* image) {
    Dl_info owner;
    return j.started && image && dladdr((const void*)(*j.vm)->GetEnv, &owner) && owner.dli_fbase == image;
}
static void art_current_thread(CPU* c, void* data) {
    CurrentThread current = (CurrentThread)data;
    atomic_store_explicit(&current_thread, current, memory_order_release);
    X(0) = (uintptr_t)current();
}

uint64_t bridge_jni_current_thread(const void* image, void* address) {
    if (!owns_vm(image) || !address) return 0;
    return bridge_export("ART::Thread::CurrentFromGdb", art_current_thread, address);
}

#ifdef __ANDROID__
/* Different linker namespaces can map the same system library twice.
   Compare the immutable system path or its filesystem identity. */
static bool same_platform_file(const char* a, const char* b) {
    if (!strcmp(a, b)) return true;
    if (strncmp(b, "/system/lib64/", 14) && strncmp(b, "/apex/", 6)) return false;
    struct stat x, y;
    return !stat(a, &x) && !stat(b, &y) &&
           S_ISREG(x.st_mode) && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

/* Send the text through the real platform cerr, including any redirection.
   Never dereference a guest ostream or call through a guest vtable. */
static const char* write_stack(JNIEnv* env, void* stream) {
    Dl_info owner, fn;
    if (!dladdr(stream, &owner) || !owner.dli_fname || !owner.dli_sname ||
        owner.dli_saddr != stream || strcmp(owner.dli_sname, "_ZNSt3__14cerrE")) return "stream";
    const char* file = owner.dli_fname;
    if ((strncmp(file, "/system/lib64/", 14) && strncmp(file, "/apex/", 6)) ||
        strcmp(strrchr(file, '/') + 1, "libc++.so")) return "library";
    void* lib = dlopen(file, RTLD_NOLOAD | RTLD_NOW | RTLD_LOCAL);
    if (!lib) return "namespace";
    typedef void* (*Write)(void*, const char*, long);
    const char* symbol = "_ZNSt3__113basic_ostreamIcNS_11char_traitsIcEEE5writeEPKcl";
    Write write_text = (Write)dlsym(lib, symbol);
    const char* error = NULL;
    if (!write_text) error = "missing writer";
    else if (!dladdr((void*)write_text, &fn) || !fn.dli_fname) error = "missing owner";
    else if (fn.dli_fbase != owner.dli_fbase && !same_platform_file(file, fn.dli_fname))
        error = "different file";
    else if (fn.dli_saddr != (void*)write_text || !fn.dli_sname || strcmp(fn.dli_sname, symbol)) error = "address";
    else {
        char* text;
        size_t size;
        error = "trace";
        if (art_stack_text(env, &text, &size)) {
            if (size <= INT64_MAX && write_text(stream, text, (long)size) == stream) error = NULL;
            free(text);
        }
    }
    dlclose(lib);
    return error;
}

/* Only the current thread without suspension checks or lock reporting.
   Recheck identity after possible detach and never dereference the peer. */
const char* bridge_jni_dump_stack(const void* image, uint64_t thread, uint64_t stream,
                                  uint8_t check_suspended, uint8_t dump_locks, unsigned* order) {
    int api = android_get_device_api_level();
    if (api < 36 || api > 37 || !owns_vm(image)) return "runtime";
    CurrentThread current = atomic_load_explicit(&current_thread, memory_order_acquire);
    if (!current) return "accessor";
    if (!art_stack_supported((uintptr_t)current(), thread, stream, check_suspended, dump_locks))
        return "arguments";
    JNIEnv* env = NULL;
    if ((*j.vm)->GetEnv(j.vm, (void**)&env, JNI_VERSION_1_6) != JNI_OK || !env) return "detached";
    const char* error = write_stack(env, (void*)(uintptr_t)stream);
    if (!error) {
        /* Approximate ART's lock-free DumpOrder using the process main
           thread. ART's JIT-sensitive thread flag is private. */
        *order = gettid() == getpid() ? 0 : 3;
    }
    return error;
}
#endif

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
