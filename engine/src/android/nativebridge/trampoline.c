/* Trampoline: SysV (ART calling a JNI native method) -> guest AAPCS64.
 *
 * aotc_stub.S (assembled by the toolchain) saves the SysV argument registers
 * into an AotcFrame and calls aotc_dispatch_c(), which sets up the guest CPU
 * exactly as the official jni.c invoke() (lines 796-870) does and then calls
 * bridge_call(fn, NULL, 0).
 *
 * Per native method we emit a 32-byte stub of three absolute imm64 moves and a
 * jmp, so there is NO relative-offset arithmetic that can be patched wrong:
 *   49 BA <guest_fn:8>   movabs r10, guest_fn
 *   49 BB <shorty_ptr:8> movabs r11, shorty
 *   48 B8 <aotc_stub:8>  movabs rax, aotc_stub
 *   FF E0               jmp rax
 */
#include "trampoline.h"
#include "android/bridge/bridge.h"
#include "android/bridge/jni.h"
#include "android/bridge/activity.h"
#include "common/cpu/aarch64/cpu.h"
#include <stdint.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/* Provided by aotc_stub.S (the shared stubs). */
extern void aotc_stub(void);
extern void aotc_onload_stub(void);

/* Frame written by aotc_stub.S -- offsets MUST match that file. */
typedef struct {
    uint64_t guest_fn;      /* 0x00 */
    uint64_t shorty;        /* 0x08 */
    void*    entry_rsp;     /* 0x10 */
    uint64_t gpr[6];        /* 0x18 rdi rsi rdx rcx r8 r9 */
    unsigned char xmm[128]; /* 0x48 .. 0xc8, 8 xmm 16B each */
} AotcFrame;

_Static_assert(offsetof(AotcFrame, entry_rsp) == 16 && offsetof(AotcFrame, gpr) == 24 &&
               offsetof(AotcFrame, xmm) == 72 && sizeof(AotcFrame) == 200, "aotc_stub.S layout");

/* Tags passed in the stub's private metadata slot; neither is a JNI shorty. */
static const char activity_tag, looper_tag;

/* The C half. Direct port of official jni.c invoke(). */
uint64_t aotc_dispatch_c(AotcFrame* f) {
    const char* shorty = (const char*)(uintptr_t)f->shorty;
    if (shorty == &activity_tag) {
        bridge_activity_create(f->guest_fn, (void*)(uintptr_t)f->gpr[0], (void*)(uintptr_t)f->gpr[1], f->gpr[2]);
        return 0;
    }
    if (shorty == &looper_tag) return bridge_call(f->guest_fn, f->gpr, 3);
    CPU* c = bridge_cpu();
    JNIEnv* env = (JNIEnv*)(uintptr_t)f->gpr[0];
    bool critical = shorty && *shorty == '!';
    if (critical) ++shorty;
    if (!critical && shorty && *shorty && !aotc_ensure_jni(NULL, env)) return 0;

    uint64_t saved[32];
    memcpy(saved, c->x, sizeof saved);
    V128 saved_v[8];
    memcpy(saved_v, c->v, sizeof saved_v);

    /* x0 = guest JNIEnv (host env in rdi), x1 = self/jclass (rsi) */
    if (!critical) {
        c->x[0] = bridge_jni_env(env);
        c->x[1] = f->gpr[1];
    }

    /* SysV spills integers after six registers, AAPCS64 after eight.
       Both spill floating point after eight. Spills of both classes share
       one ordered sequence in each ABI. ART limits the signature to 255 slots. */
    uint64_t stack[256];
    const uint64_t* spill = (const uint64_t*)f->entry_rsp + 1;
    unsigned nx = critical ? 0 : 2, nv = 0, ns = 0, gi = nx;
    for (const char* p = shorty && *shorty ? shorty + 1 : ""; *p; ++p) {
        uint64_t v;
        if (*p == 'F' || *p == 'D') {
            if (nv < 8) {
                memset(&c->v[nv], 0, sizeof c->v[nv]);
                memcpy(&c->v[nv], f->xmm + nv * 16, *p == 'F' ? 4 : 8);
                ++nv;
                continue;
            }
            v = *spill++;
        } else {
            v = gi < 6 ? f->gpr[gi++] : *spill++;
            if (nx < 8) {
                c->x[nx++] = v;
                continue;
            }
        }
        stack[ns++] = v;
    }

    uint64_t sp = c->x[31];
    if (ns) {
        c->x[31] = (sp - 8 * ns) & ~(uint64_t)15;
        memcpy((void*)(uintptr_t)c->x[31], stack, 8 * ns);
    }

    bridge_call(f->guest_fn, NULL, 0);
    c->x[31] = sp;

    uint64_t r = c->x[0];
    char ret = shorty ? shorty[0] : 'V';
    switch (ret) {
        case 'F': { float  x = c->v[0].f[0];  memcpy(&r, &x, 4); break; }
        case 'D': { double x = c->v[0].df[0]; memcpy(&r, &x, 8); break; }
        case 'Z': r = (r & 0xff) != 0; break;
        case 'B': r = (uint64_t)(int64_t)(int8_t)r;  break;
        case 'C': r &= 0xffff; break;
        case 'S': r = (uint64_t)(int64_t)(int16_t)r; break;
        case 'I': r = (uint64_t)(int64_t)(int32_t)r; break;
        default: break; /* J / L / [ / V */
    }

    memcpy(c->x, saved, sizeof saved);
    memcpy(c->v, saved_v, sizeof saved_v);
    return r;
}

/* A method can be resolved repeatedly and from several threads. ART can
   release its buffer immediately, so intern the bounded descriptor. */
const char* aotc_save_shorty(const char* shorty, uint32_t len) {
    typedef struct Signature { struct Signature* next; uint32_t len; char text[]; } Signature;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static Signature* buckets[256];
    if (!len) return "";
    if (!shorty || len > 256) return NULL;
    unsigned hash = 0;
    for (uint32_t i = 0; i < len; ++i) hash = hash * 31 + (unsigned char)shorty[i];
    Signature** bucket = &buckets[hash & 255];
    pthread_mutex_lock(&lock);
    Signature* p = *bucket;
    while (p && (p->len != len || memcmp(p->text, shorty, len))) p = p->next;
    if (!p && (p = malloc(sizeof *p + len + 1))) {
        p->len = len;
        memcpy(p->text, shorty, len);
        p->text[len] = 0;
        p->next = *bucket;
        *bucket = p;
    }
    pthread_mutex_unlock(&lock);
    return p ? p->text : NULL;
}

/* JNI_OnLoad(JavaVM*, void*) is called by ART with the HOST JavaVM* in rdi,
 * not a JNIEnv* as a JNI native method gets.  The generic dispatcher would
 * misinterpret it (and, worse, run FindClass with no app class-loader override
 * on the calling thread).  This dispatcher obtains the VM from the first argument
 * and hands the guest its OWN JavaVM* (official j.guest_vm, backed by the
 * tables built in bridge_jni_bootstrap), which is what the guest's JNI_OnLoad
 * expects; ART has already installed the app class-loader override around the
 * trampoline call, so JNI FindClass inside JNI_OnLoad resolves app classes. */
uint64_t aotc_dispatch_onload_c(AotcFrame* f) {
    if (!aotc_ensure_jni((JavaVM*)(uintptr_t)f->gpr[0], NULL)) return (uint64_t)(int64_t)JNI_ERR;
    CPU* c = bridge_cpu();
    uint64_t saved[32];
    memcpy(saved, c->x, sizeof saved);
    V128 saved_v[8];
    memcpy(saved_v, c->v, sizeof saved_v);

    /* x0 = guest JavaVM* (NOT host env), x1 = reserved (from rsi) */
    c->x[0] = bridge_jni_guest_vm();
    c->x[1] = f->gpr[1];

    /* AOTC-NG: guard JNI_OnLoad exactly like the official desktop native_load()
     * path does (t_app_calls++).  Inside JNI_OnLoad the guest calls FindClass
     * for its own classes and RegisterNatives; without this guard those lookups
     * fall back to the system loader and class-name resolution fails, so every
     * RegisterNatives method is silently dropped.  This is what made B站 TV's
     * libtf.so load "ok" yet register none of its 7 native methods. */
    bridge_jni_app_call_enter();
    bridge_call(f->guest_fn, NULL, 0);
    bridge_jni_app_call_leave();

    /* JNI_OnLoad returns jint (the JNI version); sign-extend from 32 bits. */
    uint64_t r = (uint64_t)(int64_t)(int32_t)c->x[0];
    memcpy(c->x, saved, sizeof saved);
    memcpy(c->v, saved_v, sizeof saved_v);
    return r;
}

static void* allocate_stub(uint64_t guest_fn, const char* shorty,
                                  void* stub_addr) {
    long ps = sysconf(_SC_PAGESIZE);
    if (ps <= 0) ps = 4096;
    void* p = mmap(NULL, ps, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return NULL;

    /* 32-byte stub: 49 BA [8] 49 BB [8] 48 B8 [8] FF E0 */
    unsigned char tpl[32] = {
        0x49,0xBA,0,0,0,0,0,0,0,0,
        0x49,0xBB,0,0,0,0,0,0,0,0,
        0x48,0xB8,0,0,0,0,0,0,0,0,
        0xFF,0xE0
    };
    memcpy(tpl + 2,  &guest_fn, 8);
    uint64_t sh = (uint64_t)(uintptr_t)shorty;
    memcpy(tpl + 12, &sh, 8);
    uint64_t stub = (uint64_t)(uintptr_t)stub_addr;
    memcpy(tpl + 22, &stub, 8);

    memcpy(p, tpl, sizeof tpl);
    if (mprotect(p, (size_t)ps, PROT_READ | PROT_EXEC) != 0) { munmap(p, ps); return NULL; }
    __builtin___clear_cache((char*)p, (char*)p + sizeof tpl);
    return p;
}

/* Code pages are immutable once published. An interned shorty and function
   identify a trampoline for the lifetime of this process. */
typedef struct Stub {
    uint64_t fn;
    const char* shorty;
    void* body;
    void* entry;
    struct Stub* next;
} Stub;
static pthread_mutex_t stub_lock = PTHREAD_MUTEX_INITIALIZER;
static Stub* stubs[1024];

/* Only used when ART identifies an already wrapped registration as CriticalNative. */
uint64_t aotc_stub_target(const void* entry) {
    uint64_t target = 0;
    pthread_mutex_lock(&stub_lock);
    for (size_t i = 0; !target && i < 1024; ++i)
        for (Stub* p = stubs[i]; p; p = p->next)
            if (p->entry == entry && p->body == &aotc_stub) {
                target = p->fn;
                break;
            }
    pthread_mutex_unlock(&stub_lock);
    return target;
}

static void* make_stub_trampoline(uint64_t fn, const char* shorty, void* body) {
    Stub** bucket = &stubs[(fn >> 2) & 1023];
    pthread_mutex_lock(&stub_lock);
    Stub* p = *bucket;
    while (p && (p->fn != fn || p->shorty != shorty || p->body != body)) p = p->next;
    if (!p && (p = malloc(sizeof *p))) {
        *p = (Stub){fn, shorty, body, allocate_stub(fn, shorty, body), *bucket};
        if (p->entry) *bucket = p;
        else { free(p); p = NULL; }
    }
    pthread_mutex_unlock(&stub_lock);
    return p ? p->entry : NULL;
}

void* aotc_make_trampoline(const char* name, uint64_t guest_fn,
                           const char* shorty) {
    if (!strcmp(name, "ANativeActivity_onCreate")) shorty = &activity_tag;
    return make_stub_trampoline(guest_fn, shorty, &aotc_stub);
}

void* aotc_make_looper_trampoline(uint64_t guest_fn) {
    return make_stub_trampoline(guest_fn, &looper_tag, &aotc_stub);
}

void* aotc_make_onload_trampoline(uint64_t guest_fn, const char* shorty) {
    return make_stub_trampoline(guest_fn, shorty, &aotc_onload_stub);
}
