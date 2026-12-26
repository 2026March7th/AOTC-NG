/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "android/bridge/art_stack.h"
#include <assert.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

JNIEXPORT void JNICALL Java_StackCheck_check(JNIEnv* env, jclass cls, jthrowable pending) {
    (void)cls;
    assert(art_stack_supported(1, 1, 2, 0, 0));
    assert(!art_stack_supported(1, 2, 2, 0, 0));
    assert(!art_stack_supported(0, 0, 2, 0, 0));
    assert(!art_stack_supported(1, 1, 0, 0, 0));
    assert(!art_stack_supported(1, 1, 2, 1, 0));
    assert(!art_stack_supported(1, 1, 2, 0, 1));
    if (pending) assert((*env)->Throw(env, pending) == JNI_OK);
    char* text;
    size_t size;
    assert(art_stack_text(env, &text, &size));
    assert(strlen(text) == size && text[size - 1] == '\n');
    assert(strstr(text, "  at StackCheck.check(Native Method)\n") == text);
    assert(!strstr(text, "Thread.getStackTrace("));
    const char* frame = text;
    for (int i = 0; i < 97; ++i) {
        frame = strstr(frame, "  at StackCheck.recurse(");
        assert(frame);
        ++frame;
    }
    assert(strstr(frame, "  at StackCheck.main("));
    free(text);
}

static void* empty(void* arg) {
    JavaVM* vm = arg;
    JNIEnv* env = NULL;
    assert((*vm)->AttachCurrentThread(vm, (void**)&env, NULL) == JNI_OK);
    char* text;
    size_t size;
    assert(art_stack_text(env, &text, &size));
    assert(!strcmp(text, "  (no managed stack frames)\n"));
    free(text);
    assert((*vm)->DetachCurrentThread(vm) == JNI_OK);
    return NULL;
}

JNIEXPORT void JNICALL Java_StackCheck_checkEmpty(JNIEnv* env, jclass cls) {
    (void)cls;
    JavaVM* vm;
    pthread_t worker;
    assert((*env)->GetJavaVM(env, &vm) == JNI_OK);
    assert(!pthread_create(&worker, NULL, empty, vm));
    assert(!pthread_join(worker, NULL));
}
