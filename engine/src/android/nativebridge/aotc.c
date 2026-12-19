/* libaotc.so -- AOTC (ScarletNX official engine) behind Android's NativeBridgeItf.
 * Startup and the JIT cache use ONLY the official android_native_start():
 * set XDG_DATA_HOME to an app-writable folder; the official function derives
 * $XDG_DATA_HOME/scarletnx/cache/android-jit, creates it and calls bridge_init.
 * No engine logic is reimplemented here.  The JNI dispatch tables are built by
 * the official bridge_jni_bootstrap() (official make_tables()) in jni.c.
 */
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "native_bridge.h"
#include "android/bridge/bridge.h"
#include "android/bridge/linker.h"
#include "android/bridge/native.h"
#include "android/bridge/jni.h"
#include "android/bridge/fault.h"
#include "android/bridge/hle.h"

/* AOTC-NG guest library root. The installer writes Google-official ARM64 guest
 * libs here; the guest linker recompiles them at load time. Overridable at
 * build time so tests can point at a staging tree. */
#ifndef AOTC_GUEST_DIR
#define AOTC_GUEST_DIR "/system/lib64/aotc/guest"
#endif

static char g_error[1024];
/* A plain mutex, not pthread_once: pthread_once marks the init as done even
 * when start_engine() fails, permanently wedging the bridge in a failed state
 * with no in-process recovery. A mutex lets a later initialize() retry after a
 * transient failure (e.g. the cache dir not being ready yet). */
static pthread_mutex_t g_start_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_started;
static const char* g_libdir;
static void seterr(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(g_error, sizeof g_error, fmt, ap);
    va_end(ap);
}

/* Diagnostics to logcat, tag "aotc-diag".  A file sink was removed: under an
 * app's SELinux context /data/local/tmp is not writable, so it silently died
 * after the constructor line while logcat works from every process.
 * __android_log_write is resolved lazily via dlsym (no NDK link-time liblog
 * dependency); on failure we KEEP the sentinel so a later call retries -- the
 * constructor runs before liblog may be mapped, later calls succeed. */
typedef int (*aotc_logwrite_fn)(int, const char*, const char*);
static aotc_logwrite_fn aotc_logwrite(void) {
    static aotc_logwrite_fn lw = (aotc_logwrite_fn)-1;
    if (lw == (aotc_logwrite_fn)-1) {
        void* s = dlsym(RTLD_DEFAULT, "__android_log_write");
        if (s) lw = (aotc_logwrite_fn)s; /* else keep -1: retry on the next call */
    }
    return lw == (aotc_logwrite_fn)-1 ? NULL : lw;
}
static void idiag(const char* tag, const char* fmt, ...) {
    char buf[640];
    int n = snprintf(buf, sizeof buf, "[%s] ", tag);
    if (n < 0) n = 0;
    va_list ap; va_start(ap, fmt);
    int m = vsnprintf(buf + n, sizeof buf - (size_t)n, fmt, ap);
    va_end(ap);
    if (m > 0) n += m;
    if (n <= 0) return;
    if (n >= (int)sizeof buf) n = (int)sizeof buf - 1;

    aotc_logwrite_fn lw = aotc_logwrite();
    if (lw) (void)lw(4 /* ANDROID_LOG_INFO */, "aotc-diag", buf);
}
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
        if (*p == '/') { char c = *p; *p = '\0'; mkdir(buf, 0777); *p = c; }
    }
    mkdir(buf, 0777);
}

/* Choose a WORLD-WRITABLE cache root that every app process can write.
 * In system-bridge mode initialize() runs once in zygote; loadLibrary() and
 * the actual cache writes happen later inside each forked app process.  So
 * the path must be writable by ALL uids, not merely by zygote.  Ranking:
 *   1) AOTC_CACHE env override (explicit, absolute)
 *   2) /data/local/tmp/aotc-cache -- dedicated 0777 dir (init rc creates it)
 *   3) /data/local/tmp             -- already 0777 on Android, fallback
 * The engine appends scarletnx/cache/android-jit itself.  Cache keys are a
 * pure content hash (no PID/ASLR), so a module saved on first run is reused
 * on the second run by any app process. */
static void pick_cache_dir(void) {
    const char* env = getenv("AOTC_CACHE");
    if (env && env[0] == '/') {
        snprintf(g_cache_dir, sizeof g_cache_dir, "%s", env);
        mkdir_p(g_cache_dir);
        return;
    }
    snprintf(g_cache_dir, sizeof g_cache_dir, "/data/local/tmp/aotc-cache");
    mkdir_p(g_cache_dir);
    chmod(g_cache_dir, 0777);
    if (access(g_cache_dir, W_OK) != 0)
        snprintf(g_cache_dir, sizeof g_cache_dir, "/data/local/tmp");
}

/* NativeBridgeItf callbacks carry no JNIEnv, but the official JNI dispatch
 * tables (j.env_table / j.vm_table / j.guest_vm in jni.c) are only built by
 * make_tables(), reached on the desktop start(env,...) path.  Get the process's
 * JavaVM through the standard JNI Invocation API (libart exports it into the
 * global symbol namespace) and hand it to the official bridge_jni_bootstrap().
 * dlsym(RTLD_DEFAULT,...) needs no NDK link-time dependency on libart.so. */
typedef jint (*get_created_vms_fn)(JavaVM**, jsize, jsize*);
static JavaVM* get_host_javavm(void) {
    void* sym = dlsym(RTLD_DEFAULT, "JNI_GetCreatedJavaVMs");
    if (!sym) { idiag("JNI", "JNI_GetCreatedJavaVMs not found"); return NULL; }
    get_created_vms_fn fn = (get_created_vms_fn)(uintptr_t)sym;
    JavaVM* vm = NULL;
    jsize n = 0;
    jint r = fn(&vm, 1, &n);
    idiag("JNI", "GetCreatedJavaVMs r=%d n=%d vm=%p", (int)r, (int)n, (void*)vm);
    return (r == JNI_OK && n > 0) ? vm : NULL;
}
static bool g_jni_ready;
static void bootstrap_jni(void) {
    JavaVM* vm = get_host_javavm();
    if (!vm) { idiag("JNI", "BOOTSTRAP_FAIL no JavaVM"); return; }
    if (!bridge_jni_bootstrap(vm)) { idiag("JNI", "BOOTSTRAP_FAIL official bootstrap returned false"); return; }
    g_jni_ready = true;
    idiag("JNI", "BOOTSTRAP_OK env_table/vm_table/guest_vm built by official make_tables");
}
static void start_engine(void) {
    char err[1024];
    setenv("XDG_DATA_HOME", g_cache_dir, 1);
    /* TMPDIR is set per-process in nb_initialize() before this runs. */
    idiag("ENGINE", "start g_libdir=%s XDG_DATA_HOME=%s TMPDIR=%s",
          g_libdir ? g_libdir : "(null)", g_cache_dir, getenv("TMPDIR"));
    if (!android_native_start(g_libdir, err, sizeof err)) {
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
    /* bridge_init() (inside android_native_start) has set up bridge_export's
     * table, so the official make_tables() can now export the JNI handlers. */
    bootstrap_jni();
    g_started = true;
    idiag("ENGINE", "START_OK");
}
static bool nb_initialize(const struct NativeBridgeRuntimeCallbacks* cbs,
                          const char* private_dir, const char* instruction_set) {
    (void)cbs;
    idiag("INIT", "called isa=%s private_dir=%s",
          instruction_set ? instruction_set : "(null)",
          private_dir ? private_dir : "(null)");
    /* ART passes the HOST instruction set here (e.g. "x86_64" on x86-64
     * devices), NOT the guest ISA.  Whether a bridge is needed is already
     * decided by nativeloader.  Never reject on this string. */
    g_libdir = private_dir && *private_dir ? private_dir : NULL;
    pick_cache_dir();
    /* The official recompiler (API 24, no SNX_MEMFD) falls back to TMPDIR for
     * JIT module files; Android has no /tmp.  Point it at this process's app
     * private_dir (code_cache), the only place writable under an app's SELinux
     * label.  Set it on EVERY initialize: the bridge is initialized once per
     * app process, so a forked app must not inherit zygote's TMPDIR. */
    {
        const char* tmp = g_libdir ? g_libdir : g_cache_dir;
        mkdir_p(tmp);
        setenv("TMPDIR", tmp, 1);
        idiag("INIT", "TMPDIR=%s", getenv("TMPDIR"));
    }
    pthread_mutex_lock(&g_start_lock);
    if (!g_started) start_engine(); /* retry on a prior failure */
    pthread_mutex_unlock(&g_start_lock);
    if (!g_started && !*g_error) seterr("AOTC failed to start");
    idiag("INIT", "result=%d err=%s", g_started ? 1 : 0, g_error);
    return g_started;
}
static bool is_arm64_elf(const char* path) {
    if (!path) return false;
    /* ELF64 header: e_ident[16] + e_type(2) + e_machine(2).  e_machine at 18. */
    unsigned char h[20] = {0};
    FILE* f = fopen(path, "rb");
    if (!f) { idiag("SUPPORT", "fopen FAIL %s", path); return false; }
    size_t n = fread(h, 1, sizeof h, f);
    fclose(f);
    if (n != sizeof h || memcmp(h, "\177ELF", 4) || h[4] != 2) {
        idiag("SUPPORT", "not ELF64 n=%zu path=%s", n, path);
        return false;
    }
    unsigned machine = (unsigned)h[18] | ((unsigned)h[19] << 8);
    bool ok = (machine == 183);  /* EM_AARCH64 */
    idiag("SUPPORT", "machine=%u ret=%d %s", machine, ok ? 1 : 0, path);
    return ok;
}
/* ART calls loadLibrary() with the app library's real absolute path (e.g.
 * /data/app/.../lib/arm64/libblog.so, or ReLinker's app_lib copy).  The guest
 * linker resolves DT_NEEDED bare names (libc++_shared.so, libc++_shared.so's
 * own deps, app-private .so) against g.library_dir.  initialize() runs once in
 * zygote with a system private_dir, which is NOT the app's lib folder, so those
 * deps are not found -> "library \"libc++_shared.so\" not found" and every NDK
 * C++ app using the shared STL fails to load.  Point the guest linker at the
 * directory of the concrete library we are asked to load, so its sibling
 * DT_NEEDED libraries resolve.  This mirrors bionic's per-namespace soname
 * search and needs no change to the official linker/engine. */
static void set_libdir_from_path(const char* path) {
    if (!path) return;
    const char* slash = strrchr(path, '/');
    if (!slash || slash == path) return;      /* no directory component */
    size_t n = (size_t)(slash - path);
    char dir[1024];
    if (n >= sizeof dir) return;
    memcpy(dir, path, n);
    dir[n] = '\0';
    linker_set_library_dir(dir);
    idiag("LOAD", "libdir=%s", dir);
}

static void* nb_load_library(const char* path, int flag) {
    (void)flag;
    if (!g_started) { seterr("bridge not initialized"); idiag("LOAD", "NOT_STARTED %s", path); return NULL; }
    char err[1024];
    idiag("LOAD", "enter %s", path);
    set_libdir_from_path(path);
    GuestLibrary* lib = linker_load(path, err, sizeof err);
    if (!lib) { seterr("dlopen failed: %s", err); idiag("LOAD", "FAIL %s %s", err, path); return NULL; }
    idiag("LOAD", "OK %s", path);
    /* Do NOT call JNI_OnLoad here.  AOSP's JavaVMExt::LoadNativeLibrary calls it
     * itself, right after loadLibrary() returns, and wraps that call in
     *   self->SetClassLoaderOverride(class_loader);   // the app's loader
     *   jni_on_load(&vm, nullptr);                     // via getTrampoline
     *   self->SetClassLoaderOverride(old);
     * That override is exactly what makes JNI FindClass inside JNI_OnLoad find
     * the app's own classes (e.g. com.dragon.read...).  Calling JNI_OnLoad from
     * this loadLibrary callback instead runs it with no class-loader override:
     * FindClass falls back to the system loader, fails, official jni.c throws
     * ClassNotFoundException, the guest leaves it pending, and the next JNI
     * call aborts in art::Thread::AssertNoPendingException.  So we only load the
     * library here; ART invokes JNI_OnLoad in the correct context via the
     * trampoline returned by nb_get_trampoline() below.
     * (The official desktop path native_load() calls JNI_OnLoad itself only
     * because there ART's LoadNativeLibrary is not involved.)
     * We still build the guest VM tables so vm->GetEnv() in JNI_OnLoad works. */
    if (!g_jni_ready) idiag("LOAD", "JNI tables NOT ready %s", path);
    return lib;
}
#include "trampoline.h"
static void* nb_get_trampoline(void* handle, const char* name,
                               const char* shorty, uint32_t len) {
    if (!handle || !name) return NULL;
    GuestLibrary* lib = (GuestLibrary*)handle;
    uint64_t fn = linker_symbol(lib, name);
    if (!fn) {
        /* A native method may be implemented in a SIBLING guest library, not
         * the one whose handle ART passed.  The official desktop path
         * (native_function) looks up linker_symbol(NULL, name) across all
         * libraries; do the same here so a static "Java_..." export in any
         * loaded library is found.  Short and long JNI names are both tried. */
        fn = bridge_jni_symbol_by_jni_name(name);
        if (fn) idiag("TRAMP", "CROSS_LIB %s", name);
    }
    if (!fn) {
        /* RegisterNatives-registered methods (e.g. MMKV, libblkv) have no
         * exported "Java_..." ELF symbol.  ART still asks getTrampoline by the
         * JNI name, so fall back to the official engine's own native-method
         * table, keyed by the very same JNI name derived with mangle(). */
        fn = bridge_jni_native_by_jni_name(name);
        if (fn) idiag("TRAMP", "REGISTERED %s", name);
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
    if (shorty && len == 0) len = (uint32_t)strlen(shorty);
    const char* saved = aotc_save_shorty(shorty, len);
    if (!strcmp(name, "JNI_OnLoad")) {
        /* ART calls this as jint(JavaVM*, void*) with the HOST JavaVM in the
         * first argument slot and, crucially, with SetClassLoaderOverride(app)
         * in place.  The dedicated stub maps the first argument to the guest
         * JavaVM* and lets the guest's JNI_OnLoad FindClass resolve app classes
         * (a generic method stub would both misread the argument and run
         * FindClass with no override, which aborts on ART). */
        idiag("TRAMP", "JNI_OnLoad stub %s", name);
        return aotc_make_onload_trampoline(fn, saved);
    }
    return aotc_make_trampoline(name, fn, saved);
}
static bool nb_is_supported(const char* path) { return is_arm64_elf(path); }
static const struct NativeBridgeRuntimeValues* nb_get_app_env(const char* instruction_set) {
    static const char* abis[] = {"arm64-v8a", NULL};
    static const struct NativeBridgeRuntimeValues env = { "arm64", "arm64-v8a", "", abis, 1 };
    (void)instruction_set;
    return &env;
}
/* NativeBridgeItf declares version 3 (NAMESPACE_VERSION); callbacks beyond v3
 * (getVendorNamespace/getExportedNamespace/preZygoteFork) are NULL.  Accept only
 * versions we actually provide -- claiming v4+ would make ART call unimplemented
 * callbacks.  AOSP's load-time check passes 3. */
static bool nb_is_compatible(uint32_t v) { return v != 0 && v <= 3; }
static NativeBridgeSignalHandlerFn nb_get_signal_handler(int signal) { (void)signal; return NULL; }
static int nb_unload_library(void* handle) { if (!handle) return -1; return 0; }
static const char* nb_get_error(void) { return g_error; }
static bool nb_is_path_supported(const char* p) { (void)p; return true; }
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
__attribute__((visibility("default")))
const char* aotc_cache_dir(void) { return g_cache_dir; }
__attribute__((visibility("default")))
const NativeBridgeCallbacks NativeBridgeItf = {
    3, nb_initialize, nb_load_library, nb_get_trampoline, nb_is_supported,
    nb_get_app_env, nb_is_compatible, nb_get_signal_handler, nb_unload_library,
    nb_get_error, nb_is_path_supported, nb_init_ns, nb_create_ns, nb_link_ns,
    nb_load_ext, nb_get_vendor_ns, NULL, NULL
};
