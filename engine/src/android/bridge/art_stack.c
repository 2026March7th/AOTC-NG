/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "android/bridge/art_stack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Use managed APIs so ART owns its thread state transitions. Never enter
   Thread::DumpJavaStack with an unlocked mutator or a foreign ostream. */
static bool current_frames(JNIEnv* env, FILE* out) {
    jclass thread = (*env)->FindClass(env, "java/lang/Thread");
    if (!thread) return false;
    jmethodID current = (*env)->GetStaticMethodID(env, thread, "currentThread", "()Ljava/lang/Thread;");
    if (!current) return false;
    jmethodID trace = (*env)->GetMethodID(env, thread, "getStackTrace", "()[Ljava/lang/StackTraceElement;");
    if (!trace) return false;
    jclass element = (*env)->FindClass(env, "java/lang/StackTraceElement");
    if (!element) return false;
    jmethodID render = (*env)->GetMethodID(env, element, "toString", "()Ljava/lang/String;");
    if (!render) return false;
    jobject self = (*env)->CallStaticObjectMethod(env, thread, current);
    if ((*env)->ExceptionCheck(env) || !self) return false;
    jobjectArray frames = (*env)->CallNonvirtualObjectMethod(env, self, thread, trace);
    if ((*env)->ExceptionCheck(env) || !frames) return false;

    bool first = true;
    jsize count = (*env)->GetArrayLength(env, frames);
    for (jsize i = 0; i < count; ++i) {
        jobject frame = (*env)->GetObjectArrayElement(env, frames, i);
        if (!frame) return false;
        jstring line = (*env)->CallObjectMethod(env, frame, render);
        if ((*env)->ExceptionCheck(env) || !line) return false;
        const char* s = (*env)->GetStringUTFChars(env, line, NULL);
        if (!s) return false;
        /* Drop only leading frames introduced by this inspection. */
        const char* method = !strncmp(s, "java.base/", 10) ? s + 10 : s;
        bool internal = first && (strstr(method, "dalvik.system.VMStack.getThreadStackTrace(") == method ||
                                  strstr(method, "java.lang.Thread.getStackTrace(") == method);
        int rc = internal ? 0 : fprintf(out, "  at %s\n", s);
        if (!internal) first = false;
        (*env)->ReleaseStringUTFChars(env, line, s);
        (*env)->DeleteLocalRef(env, line);
        (*env)->DeleteLocalRef(env, frame);
        if (rc < 0) return false;
    }
    return !first || fputs("  (no managed stack frames)\n", out) >= 0;
}

bool art_stack_text(JNIEnv* env, char** text, size_t* size) {
    *text = NULL;
    *size = 0;
    FILE* out = open_memstream(text, size);
    if (!out) return false;
    jthrowable saved = (*env)->ExceptionOccurred(env);
    if (saved) (*env)->ExceptionClear(env);
    bool ok = (*env)->PushLocalFrame(env, 16) == JNI_OK;
    if (ok) {
        ok = current_frames(env, out);
        (*env)->PopLocalFrame(env, NULL);
    }
    if (saved) {
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        if ((*env)->Throw(env, saved) != JNI_OK) ok = false;
        (*env)->DeleteLocalRef(env, saved);
    }
    if (fclose(out) || !ok || !*size) {
        free(*text);
        *text = NULL;
        *size = 0;
        return false;
    }
    return true;
}
