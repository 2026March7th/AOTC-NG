/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Check two independent exit paths in translated ARM64 code. */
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
static void* once_worker(void* arg) {
    for (int i = 0; i < 64; ++i)
        if (pthread_once(&outer, init_outer) || initialized != 42) return NULL;
    return arg;
}
static int check_once(void) {
    pthread_t threads[4];
    size_t made = 0;
    while (made < 4 && !pthread_create(&threads[made], NULL, once_worker, &initialized)) ++made;
    int ok = made == 4;
    for (size_t i = 0; i < made; ++i) {
        void* result = NULL;
        if (pthread_join(threads[i], &result) || result != &initialized) ok = 0;
    }
    return ok && atomic_load(&calls) == 2;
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
