/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
#ifndef SNX_ANDROID_BRIDGE_JNI_H
#define SNX_ANDROID_BRIDGE_JNI_H
#include <jni.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Installed by NativeBridge.initialize before bootstrap publishes the tables. */
typedef const char* (*BridgeMethodShorty)(JNIEnv*, jmethodID);
void bridge_jni_set_shorty(BridgeMethodShorty shorty);
bool bridge_jni_bootstrap(JavaVM* vm);
uint64_t bridge_jni_guest_vm(void);
uint64_t bridge_jni_created_vms(void);
uint64_t bridge_jni_current_thread(const void* image, void* address);
const char* bridge_jni_dump_stack(const void* image, uint64_t thread, uint64_t stream,
                                  uint8_t check_suspended, uint8_t dump_locks, unsigned* order);
uint64_t bridge_jni_symbol_by_jni_name(const char* jni_name);
JNIEnv* bridge_jni_host(uint64_t guest_env);
uint64_t bridge_jni_env(JNIEnv* host);
bool android_egl_register(JNIEnv* env);
#endif
