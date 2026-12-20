#ifndef AOTC_TRAMPOLINE_H
#define AOTC_TRAMPOLINE_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <jni.h>
bool aotc_ensure_jni(JavaVM* vm, JNIEnv* env);
uint64_t aotc_stub_target(const void* entry);
void* aotc_make_looper_trampoline(uint64_t guest_fn);
void* aotc_make_trampoline(const char* name, uint64_t guest_fn, const char* shorty);
/* JNI_OnLoad(JavaVM*, void*) trampoline: ART passes the host JavaVM* as the
 * first argument (not a JNIEnv*), so it needs a dedicated dispatcher that
 * maps to the guest JavaVM* and runs inside ART's app class-loader override. */
void* aotc_make_onload_trampoline(uint64_t guest_fn, const char* shorty);
/* stash a copy of ART's shorty (not NUL-terminated / not persistent) in the
 * adapter so the trampoline can read it later; returns a stable pointer. */
const char* aotc_save_shorty(const char* shorty, uint32_t len);
#endif
