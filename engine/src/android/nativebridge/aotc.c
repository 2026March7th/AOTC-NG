/* Android NativeBridge v8. ART owns JNI_OnLoad and supplies the class loader. */
#include <android/dlext.h>
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <jni.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "native_bridge.h"
#include "trampoline.h"
#include "android/bridge/bridge.h"
#include "android/bridge/linker.h"
#include "android/bridge/native.h"
#include "android/bridge/jni.h"
#include "android/bridge/fault.h"
#include "android/bridge/hle.h"
#include "common/utilities/zip.h"

/* AOTC-NG guest library root. The installer writes Google-official ARM64 guest
 * libs here; the guest linker recompiles them at load time. Overridable at
 * build time so tests can point at a staging tree. */
#ifndef AOTC_GUEST_DIR
#define AOTC_GUEST_DIR "/system/lib64/aotc/guest"
#endif

static _Thread_local char g_error[1024];
/* A plain mutex, not pthread_once: pthread_once marks the init as done even
 * when start_engine() fails, permanently wedging the bridge in a failed state
 * with no in-process recovery. A mutex lets a later initialize() retry after a
 * transient failure (e.g. the cache dir not being ready yet). */
static pthread_mutex_t g_start_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic bool g_started;
static void seterr(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(g_error, sizeof g_error, fmt, ap);
    va_end(ap);
}

#include "android/bridge/log.h"
#define idiag(...) aotc_logf(4, "aotc-diag", __VA_ARGS__)
/* Fires on dlopen() itself -- the definitive proof the bridge .so was loaded. */
__attribute__((constructor)) static void aotc_ctor(void) {
    idiag("SO", "LOADED (dlopen reached constructor)");
}
static char g_cache_dir[512];

/* mkdir -p for the cache root; best effort, the engine creates its own subdirs. */
static void mkdir_p(const char* path) {
    char buf[512];
    size_t n = snprintf(buf, sizeof buf, "%s", path);
    if (n == 0 || n >= sizeof buf) return;
    for (char* p = buf + 1; *p; ++p) {
        if (*p == '/') { char c = *p; *p = '\0'; mkdir(buf, 0700); *p = c; }
    }
    mkdir(buf, 0700);
}

/* Do not put compiled code in a shared writable directory. */
static bool pick_cache_dir(const char* private_dir) {
    const char* override = getenv("AOTC_CACHE");
    const char* candidates[] = {override, private_dir, getenv("TMPDIR")};
    /* An explicit cache selects exactly one object repository. */
    if (override && *override) candidates[1] = candidates[2] = NULL;
    for (unsigned i = 0; i < sizeof candidates / sizeof candidates[0]; ++i) {
        const char* path = candidates[i];
        if (!path || path[0] != '/' || strlen(path) >= sizeof g_cache_dir) continue;
        struct stat st;
        if (lstat(path, &st)) mkdir_p(path);
        if (lstat(path, &st) || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() ||
            (st.st_mode & S_IWOTH) || access(path, W_OK | X_OK)) continue;
        strcpy(g_cache_dir, path);
        return true;
    }
    return false;
}

/* The system bridge may be loaded in a namespace where RTLD_DEFAULT cannot
 * see ART's JNI_GetCreatedJavaVMs. ART supplies the VM to JNI_OnLoad, or
 * the calling thread's JNIEnv to the first native method for libraries that
 * have no initializer. Publish the tables only after all exports are ready. */
static _Atomic bool g_jni_ready;
bool aotc_ensure_jni(JavaVM* vm, JNIEnv* env) {
    if (atomic_load_explicit(&g_jni_ready, memory_order_acquire)) return true;
    if (!vm && (!env || (*env)->GetJavaVM(env, &vm) != JNI_OK)) {
        idiag("JNI", "GetJavaVM failed");
        return false;
    }
    pthread_mutex_lock(&g_start_lock);
    if (!g_jni_ready && bridge_jni_bootstrap(vm)) {
        atomic_store_explicit(&g_jni_ready, true, memory_order_release);
        idiag("JNI", "BOOTSTRAP_OK via %s", env ? "JNIEnv" : "JavaVM");
    }
    pthread_mutex_unlock(&g_start_lock);
    return g_jni_ready;
}
static void start_engine(void) {
    char err[1024];
    if (!android_native_start_cached(NULL, g_cache_dir, err, sizeof err)) {
        seterr("AOTC android_native_start: %s", err);
        idiag("ENGINE", "START_FAIL %s", err);
        return;
    }
    /* AOTC-NG: point the guest linker at the installed Google-official guest
     * library root. Non-system NDK libs (libsqlite.so, libc++_shared.so, ...)
     * found there are recompiled by the official engine, so app imports bind to
     * real code instead of HLE stubs. System libs still resolve through HLE. */
    linker_set_extra_dir(AOTC_GUEST_DIR);
    idiag("ENGINE", "extra_dir=%s", AOTC_GUEST_DIR);
    fault_install();
    g_started = true;
    idiag("ENGINE", "START_OK");
}
static bool nb_initialize(const struct NativeBridgeRuntimeCallbacks* cbs,
                          const char* private_dir, const char* instruction_set) {
    idiag("INIT", "called isa=%s private_dir=%s",
          instruction_set ? instruction_set : "(null)",
          private_dir ? private_dir : "(null)");
    /* ART passes the HOST instruction set here (e.g. "x86_64" on x86-64
     * devices), NOT the guest ISA.  Whether a bridge is needed is already
     * decided by nativeloader.  Never reject on this string. */
    pthread_mutex_lock(&g_start_lock);
    if (g_started) {
        pthread_mutex_unlock(&g_start_lock);
        return true;
    }
    g_error[0] = 0;
    if (!pick_cache_dir(private_dir)) {
        seterr("no writable, process-owned code cache");
        pthread_mutex_unlock(&g_start_lock);
        return false;
    }
    bridge_jni_set_shorty(cbs ? cbs->getMethodShorty : NULL);
    start_engine();
    pthread_mutex_unlock(&g_start_lock);
    if (!g_started && !*g_error) seterr("AOTC failed to start");
    idiag("INIT", "result=%d err=%s", g_started ? 1 : 0, g_error);
    return g_started;
}
/* An ARM64 class loader can also request an extracted x86-64 JNI helper.
   Only handle explicit app files requested by ART. Guest DT_NEEDED and
   dlopen lookups stay in the guest linker. Keep the platform's namespace,
   file permission and SELinux checks, and pin the validated fd. */
typedef struct HostLibrary {
    struct HostLibrary* next;
    void* handle;
    unsigned references;
} HostLibrary;
static pthread_mutex_t host_lock = PTHREAD_MUTEX_INITIALIZER;
static HostLibrary* host_libs;

static bool host_elf(int fd, off_t offset) {
    Elf64_Ehdr eh;
    return pread(fd, &eh, sizeof eh, offset) == sizeof eh && !memcmp(eh.e_ident, ELFMAG, SELFMAG) &&
           eh.e_ident[EI_CLASS] == ELFCLASS64 && eh.e_ident[EI_DATA] == ELFDATA2LSB &&
           eh.e_machine == EM_X86_64 && eh.e_type == ET_DYN;
}

/* A stored x86-64 helper in the APK keeps its zip path (base.apk!/lib/...);
   pin the archive and hand bionic the validated member's offset. */
static int host_file(const char* path, uint64_t* offset) {
    *offset = 0;
    bool system = !strncmp(path, "/system/lib64/", 14) || !strncmp(path, "/system/lib/", 12);
    if ((system ? strstr(path, "/..") != NULL : strncmp(path, "/data/", 6)) || strstr(path, "/../") ||
        geteuid() % 100000 < 10000)
        return -1;
    const char* sep = system ? NULL : strstr(path, "!/");
    char archive[512];
    const char* file = path;
    if (sep) {
        size_t n = (size_t)(sep - path);
        if (sep == path || n >= sizeof archive || !snx_zip_safe_name(sep + 2) || strstr(sep + 2, "!/")) return -1;
        memcpy(archive, path, n);
        archive[n] = 0;
        file = archive;
    }
    int fd = open(file, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return -1;
    struct stat st;
    bool installed = !strncmp(file, "/data/app/", 10);
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (st.st_mode & (S_IWGRP | S_IWOTH)) ||
        (system ? st.st_uid != 0 : installed ? st.st_uid != 1000 && st.st_uid != 0 : st.st_uid != geteuid())) {
        close(fd);
        return -1;
    }
    uint64_t at = 0;
    if (sep) {
        char descriptor[64], error[256];
        snprintf(descriptor, sizeof descriptor, "/proc/self/fd/%d", fd);
        SnxZip* zip = snx_zip_open(descriptor, error, sizeof error);
        uint32_t index = 0, size = 0;
        bool ok = zip && snx_zip_find(zip, sep + 2, &index) && snx_zip_stored_at(zip, index, &at) &&
                  !(at & 4095) && at <= (uint64_t)st.st_size && (size = snx_zip_size(zip, index)) <= (uint64_t)st.st_size - at &&
                  size >= sizeof(Elf64_Ehdr);
        if (zip) snx_zip_close(zip);
        if (!ok) {
            close(fd);
            return -1;
        }
    }
    if (!host_elf(fd, (off_t)at)) {
        close(fd);
        return -1;
    }
    *offset = at;
    return fd;
}

static void* load_host(const char* path, int fd, uint64_t offset) {
    android_dlextinfo ext = {.flags = ANDROID_DLEXT_USE_LIBRARY_FD, .library_fd = fd};
    if (offset) {
        ext.flags |= ANDROID_DLEXT_USE_LIBRARY_FD_OFFSET;
        ext.library_fd_offset = (off64_t)offset;
    }
    void* handle = android_dlopen_ext(path, RTLD_NOW | RTLD_LOCAL, &ext);
    close(fd);
    if (!handle) {
        seterr("native dlopen failed: %s", dlerror());
        idiag("HOST", "FAIL %s", g_error);
        return NULL;
    }
    pthread_mutex_lock(&host_lock);
    HostLibrary* lib = host_libs;
    while (lib && lib->handle != handle) lib = lib->next;
    if (!lib) {
        lib = calloc(1, sizeof *lib);
        if (lib) {
            lib->handle = handle;
            lib->next = host_libs;
            host_libs = lib;
        }
    }
    if (lib) ++lib->references;
    pthread_mutex_unlock(&host_lock);
    if (!lib) {
        dlclose(handle);
        seterr("out of memory recording host library");
        return NULL;
    }
    idiag("HOST", "OK %s", path);
    return lib;
}

static void* host_handle(void* wrapper) {
    pthread_mutex_lock(&host_lock);
    HostLibrary* lib = host_libs;
    while (lib && lib != wrapper) lib = lib->next;
    void* result = lib ? lib->handle : NULL;
    pthread_mutex_unlock(&host_lock);
    return result;
}

static void* nb_load_library(const char* path, int flag) {
    g_error[0] = 0;
    if (!path || !*path) { seterr("missing library path"); return NULL; }
    if (!g_started) { seterr("bridge not initialized"); idiag("LOAD", "NOT_STARTED %s", path); return NULL; }
    uint64_t offset = 0;
    int fd = bridge_preparing() ? -1 : host_file(path, &offset);
    if (fd >= 0) return load_host(path, fd, offset);
    char err[1024];
    idiag("LOAD", "enter %s", path);
    GuestLibrary* lib = linker_load_app(path, (flag & RTLD_GLOBAL) != 0, err, sizeof err);
    if (!lib) { seterr("dlopen failed: %s", err); idiag("LOAD", "FAIL %s %s", err, path); return NULL; }
    idiag("LOAD", "OK %s", path);
    /* ART invokes JNI_OnLoad with the right class loader via nb_get_trampoline. */
    return lib;
}
/* CriticalNative passes only primitive arguments, without JNIEnv and jclass. */
static const char* signature(const char* shorty, uint32_t len, AotcJniCallType type) {
    if (shorty && !len) len = (uint32_t)strlen(shorty);
    if (type != AOTC_JNI_CRITICAL) return aotc_save_shorty(shorty, len);
    char marked[256] = {'!'};
    if (!shorty || !len || len >= sizeof marked) return NULL;
    memcpy(marked + 1, shorty, len);
    return aotc_save_shorty(marked, len + 1);
}

static void* nb_typed_trampoline(void* handle, const char* name, const char* shorty, uint32_t len,
                                 AotcJniCallType type) {
    if (bridge_preparing() || !handle || !name) return NULL;
    void* host = host_handle(handle);
    if (host) {
        void* symbol = dlsym(host, name);
        if (!symbol) seterr("no such native symbol %s", name);
        return symbol;
    }
    GuestLibrary* lib = (GuestLibrary*)handle;
    bool vm_callback = !strcmp(name, "JNI_OnLoad") || !strcmp(name, "JNI_OnUnload");
    uint64_t fn = linker_symbol(lib, name);
    if (!fn && !vm_callback) {
        /* A native method may be implemented in a SIBLING guest library, not
         * the one whose handle ART passed.  The official desktop path
         * (native_function) looks up linker_symbol(NULL, name) across all
         * libraries; do the same here so a static "Java_..." export in any
         * loaded library is found.  Short and long JNI names are both tried. */
        fn = bridge_jni_symbol_by_jni_name(name);
        if (fn) idiag("TRAMP", "CROSS_LIB %s", name);
    }
    /* No implementation found.  Return NULL so ART takes its normal path:
     * for a JNI method that means UnsatisfiedLinkError, for an ART control
     * symbol (JNI_OnLoad/Unload, ...) it means "no initializer, load OK".
     * Returning a zero stub here would make ART call it as JNI_OnLoad, see
     * version 0, and fail to load the ENTIRE library -- breaking every app. */
    if (!fn) {
        seterr("no such symbol %s", name);
        idiag("TRAMP", "NO_SYM %s -> NULL", name);
        return NULL;
    }
    /* ART passes a JNI shorty plus a length that is ZERO on the native-bridge
     * path (java_vm_ext FindSymbolWithNativeBridge: uint32_t len = 0).  The
     * shorty itself IS NUL-terminated (ArtMethod::GetShorty()); recover its
     * real length so argument conversion is not silently disabled.  Save a
     * persistent copy: ART's buffer may not outlive this call. */
    /* Android 17 requests JNI_OnLoad through the typed slot with a NULL
     * shorty and CRITICAL as a placeholder. The dedicated VM dispatcher does
     * not decode JNI method arguments, so this is not a signature failure. */
    const char* saved = vm_callback ? "" : signature(shorty, len, type);
    if (!saved) {
        seterr("invalid or unavailable JNI signature");
        return NULL;
    }
    if (vm_callback) {
        /* ART calls this as jint(JavaVM*, void*) with the HOST JavaVM in the
         * first argument slot and, crucially, with SetClassLoaderOverride(app)
         * in place.  The dedicated stub maps the first argument to the guest
         * JavaVM* and lets the guest's JNI_OnLoad FindClass resolve app classes
         * (a generic method stub would both misread the argument and run
         * FindClass with no override, which aborts on ART). */
        idiag("TRAMP", "JavaVM callback %s", name);
        return aotc_make_onload_trampoline(fn, saved);
    }
    return aotc_make_trampoline(name, fn, saved);
}
static void* nb_get_trampoline(void* handle, const char* name, const char* shorty, uint32_t len) {
    return nb_typed_trampoline(handle, name, shorty, len, AOTC_JNI_REGULAR);
}

static bool nb_guest_pointer(const void* method) {
    return atomic_load_explicit(&g_started, memory_order_acquire) && bridge_is_guest_code((uintptr_t)method);
}

/* ART may request this for every method in a bridged class loader, including
   host methods and the x86-64 stubs already supplied by jni_register_natives. */
static void* nb_pointer_trampoline(const void* method, const char* shorty, uint32_t len, AotcJniCallType type) {
    uint64_t fn = nb_guest_pointer(method) ? (uintptr_t)method : 0;
    if (!fn && type == AOTC_JNI_CRITICAL) fn = aotc_stub_target(method);
    if (!fn) return (void*)method;
    const char* saved = signature(shorty, len, type);
    return saved ? aotc_make_trampoline("", fn, saved) : NULL;
}

static bool nb_is_supported(const char* path) {
    bool ok = linker_is_supported(path);
    idiag("SUPPORT", "ret=%d %s", ok, path ? path : "(null)");
    return ok;
}
static const struct NativeBridgeRuntimeValues* nb_get_app_env(const char* instruction_set) {
    static const char* abis[] = {"arm64-v8a", NULL};
    static const struct NativeBridgeRuntimeValues env = { "arm64", "arm64-v8a", "", abis, 1 };
    (void)instruction_set;
    return &env;
}
static bool nb_is_compatible(uint32_t v) { return v != 0 && v <= 8; }
static NativeBridgeSignalHandlerFn nb_get_signal_handler(int signal) { (void)signal; return NULL; }
static int nb_unload_library(void* handle) {
    if (!handle) return -1;
    pthread_mutex_lock(&host_lock);
    HostLibrary** link = &host_libs;
    while (*link && *link != handle) link = &(*link)->next;
    HostLibrary* lib = *link;
    void* native = lib ? lib->handle : NULL;
    if (lib && !--lib->references) {
        *link = lib->next;
        free(lib);
    }
    pthread_mutex_unlock(&host_lock);
    return native ? dlclose(native) : 0;
}
static const char* nb_get_error(void) { return g_error; }
/* ART also asks about class-loader search paths, including the system
   WebView provider. Let the platform linker own explicitly host-only paths. */
static bool nb_is_path_supported(const char* path) {
    if (!path || !*path) return false;
    bool host = false;
    for (const char* p = path; *p;) {
        p += strspn(p, "/:");
        size_t n = strcspn(p, "/:");
        if ((n == 5 && !memcmp(p, "arm64", 5)) || (n == 9 && !memcmp(p, "arm64-v8a", 9))) return true;
        if ((n == 3 && !memcmp(p, "x86", 3)) || (n == 6 && !memcmp(p, "x86_64", 6))) host = true;
        p += n;
    }
    return !host;
}
static bool nb_init_ns(const char* a, const char* b) { (void)a; (void)b; return true; }
static struct native_bridge_namespace_t* nb_create_ns(const char* name, const char* lp, const char* dp,
                          uint64_t type, const char* pw, struct native_bridge_namespace_t* parent) {
    (void)name; (void)lp; (void)dp; (void)type; (void)pw; (void)parent;
    return (struct native_bridge_namespace_t*)1;
}
static bool nb_link_ns(struct native_bridge_namespace_t* from, struct native_bridge_namespace_t* to, const char* libs) {
    (void)from; (void)to; (void)libs; return true;
}
static void* nb_load_ext(const char* path, int flag, struct native_bridge_namespace_t* ns) {
    (void)ns; return nb_load_library(path, flag);
}
static struct native_bridge_namespace_t* nb_get_vendor_ns(void) { return (struct native_bridge_namespace_t*)1; }
static struct native_bridge_namespace_t* nb_exported_ns(const char* name) {
    return name && *name ? nb_get_vendor_ns() : NULL;
}
/* Compilation is synchronous. No compiler worker needs draining before fork. */
static void nb_pre_fork(void) {}
__attribute__((visibility("default")))
const char* aotc_cache_dir(void) { return g_cache_dir; }
__attribute__((visibility("default")))
const NativeBridgeCallbacks NativeBridgeItf = {
    8, nb_initialize, nb_load_library, nb_get_trampoline, nb_is_supported,
    nb_get_app_env, nb_is_compatible, nb_get_signal_handler, nb_unload_library,
    nb_get_error, nb_is_path_supported, nb_init_ns, nb_create_ns, nb_link_ns,
    nb_load_ext, nb_get_vendor_ns, nb_exported_ns, nb_pre_fork,
    nb_typed_trampoline, nb_pointer_trampoline, nb_guest_pointer
};
