/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_JAVA_STACK_H
#define AOTC_JAVA_STACK_H

#include <jni.h>
#include <stdbool.h>
#include <stdio.h>

/* ART's private stack walker needs the mutator lock and a platform ostream.
   Use a fresh Throwable for the current managed stack instead. No guest
   pointers or C++ objects cross into JNI. The caller owns a local frame. */
static bool print_java_stack(JNIEnv* env) {
    jclass throwable = (*env)->FindClass(env, "java/lang/Throwable");
    if (!throwable) return false;
    jmethodID init = (*env)->GetMethodID(env, throwable, "<init>", "()V");
    if (!init) return false;
    jmethodID trace = (*env)->GetMethodID(env, throwable, "getStackTrace", "()[Ljava/lang/StackTraceElement;");
    if (!trace) return false;
    jclass frame = (*env)->FindClass(env, "java/lang/StackTraceElement");
    if (!frame) return false;
    jmethodID format = (*env)->GetMethodID(env, frame, "toString", "()Ljava/lang/String;");
    if (!format) return false;
    jobject snapshot = (*env)->NewObject(env, throwable, init);
    if ((*env)->ExceptionCheck(env) || !snapshot) return false;
    jobjectArray stack = (*env)->CallObjectMethod(env, snapshot, trace);
    if ((*env)->ExceptionCheck(env) || !stack) return false;
    jsize count = (*env)->GetArrayLength(env, stack);
    if (!count) return fputs(" (no managed stack frames)\n", stderr) >= 0;
    for (jsize i = 0; i < count; ++i) {
        jobject item = (*env)->GetObjectArrayElement(env, stack, i);
        if (!item) return false;
        jstring text = (*env)->CallObjectMethod(env, item, format);
        if ((*env)->ExceptionCheck(env) || !text) return false;
        const char* utf = (*env)->GetStringUTFChars(env, text, NULL);
        if (!utf) return false;
        int result = fprintf(stderr, "  at %s\n", utf);
        (*env)->ReleaseStringUTFChars(env, text, utf);
        (*env)->DeleteLocalRef(env, text);
        (*env)->DeleteLocalRef(env, item);
        if (result < 0) return false;
    }
    return true;
}

/* ART preserves a pending exception around the stack walk. JNI calls
   that allocate objects must run with a clean exception state. */
static bool dump_current_java_stack(JNIEnv* env) {
    jthrowable pending = (*env)->ExceptionOccurred(env);
    if (pending) (*env)->ExceptionClear(env);
    bool ok = false;
    if ((*env)->PushLocalFrame(env, 8) == JNI_OK) {
        ok = print_java_stack(env);
        (*env)->PopLocalFrame(env, NULL);
    }
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        ok = false;
    }
    if (pending) {
        if ((*env)->Throw(env, pending) != JNI_OK) ok = false;
        (*env)->DeleteLocalRef(env, pending);
    }
    return ok;
}
#endif
