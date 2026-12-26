/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ARM64 thread exit, nested once initialization and concurrent system exports. */
#include <android/configuration.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <unistd.h>

typedef struct {
    int (*add)(void (*)(void*), void*, void*);
    pthread_key_t key;
    pid_t tid;
    int explicit_exit, order, failed;
} ExitCheck;

static void record(ExitCheck* state, int digit) {
    if (state->tid != gettid()) state->failed = 1;
    state->order = state->order * 10 + digit;
}
static void first(void* arg) { record(arg, 1); }
static void nested(void* arg) { record(arg, 3); }
static void key_end(void* arg) { record(arg, 4); }
static void second(void* arg) {
    ExitCheck* state = arg;
    record(state, 2);
    if (state->add(nested, state, NULL)) state->failed = 1;
}
static void* worker(void* arg) {
    ExitCheck* state = arg;
    state->tid = gettid();
    if (pthread_setspecific(state->key, state) || state->add(first, state, NULL) ||
        state->add(second, state, NULL)) return NULL;
    if (state->explicit_exit) pthread_exit(state);
    return state;
}

static pthread_once_t outer = PTHREAD_ONCE_INIT, inner = PTHREAD_ONCE_INIT;
static atomic_int calls;
static int initialized;

static void init_inner(void) {
    atomic_fetch_add(&calls, 1);
    initialized = 41;
}
static void init_outer(void) {
    atomic_fetch_add(&calls, 1);
    usleep(10000);
    if (!pthread_once(&inner, init_inner)) ++initialized;
}

typedef struct {
    void* library;
    AConfiguration* (*create)(void);
    void (*destroy)(AConfiguration*);
} ExportCheck;

static void* once_worker(void* arg) {
    ExportCheck* check = arg;
    for (int i = 0; i < 64; ++i) {
        if (pthread_once(&outer, init_outer) || initialized != 42) return NULL;
        AConfiguration* (*create)(void) = dlsym(check->library, "AConfiguration_new");
        void (*destroy)(AConfiguration*) = dlsym(check->library, "AConfiguration_delete");
        if (!create || !destroy || (i && (check->create != create || check->destroy != destroy))) return NULL;
        check->create = create;
        check->destroy = destroy;
        AConfiguration* config = create();
        if (!config) return NULL;
        destroy(config);
    }
    return arg;
}

static int check_once(void) {
    pthread_t threads[4];
    void* library = dlopen("libandroid.so", RTLD_NOW);
    if (!library) return 0;
    ExportCheck checks[4] = {0};
    size_t made = 0;
    for (; made < 4; ++made) {
        checks[made].library = library;
        if (pthread_create(&threads[made], NULL, once_worker, &checks[made])) break;
    }
    int ok = made == 4;
    for (size_t i = 0; i < made; ++i) {
        void* result = NULL;
        if (pthread_join(threads[i], &result) || result != &checks[i]) ok = 0;
    }
    if (dlclose(library)) return 0;
    if (!ok || atomic_load(&calls) != 2) return 0;
    for (size_t i = 1; i < made; ++i)
        if (checks[i].create != checks[0].create || checks[i].destroy != checks[0].destroy) return 0;
    return 1;
}

int check_thread_exit(void) {
    if (!check_once()) return 0;
    ExitCheck state = {.add = dlsym(RTLD_DEFAULT, "__cxa_thread_atexit_impl")};
    if (!state.add || pthread_key_create(&state.key, key_end)) return 0;
    int ok = 1;
    for (int i = 0; i < 2; ++i) {
        state.explicit_exit = i;
        state.order = 0;
        pthread_t thread;
        void* result = NULL;
        if (pthread_create(&thread, NULL, worker, &state) ||
            pthread_join(thread, &result) || result != &state || state.failed || state.order != 2314) {
            ok = 0;
            break;
        }
    }
    return !pthread_key_delete(state.key) && ok;
}
