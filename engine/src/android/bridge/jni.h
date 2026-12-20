/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
#ifndef SNX_ANDROID_BRIDGE_JNI_H
#define SNX_ANDROID_BRIDGE_JNI_H
#include <jni.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* AOTC native-bridge bootstrap (no JNIEnv in NativeBridgeItf callbacks):
 * store the host JavaVM and build the official JNI/JavaVM dispatch tables via make_tables().
 * Returns false if vm is NULL.  Idempotent: the tables are built only once. */
bool bridge_jni_bootstrap(JavaVM* vm);
/* The guest JavaVM* (backed by the official j.guest_vm/vm_table), passed as the first
 * argument of a guest library's JNI_OnLoad. */
uint64_t bridge_jni_guest_vm(void);
uint64_t bridge_jni_created_vms(void);
/* Look up a RegisterNatives-registered guest method by ART's JNI name
 * ("Java_pkg_Class_method" short form or "Java_pkg_Class_method__argsig" long
 * form).  Used by getTrampoline when the method has no exported ELF symbol.
 * Returns the guest function address, or 0 if not found. */
uint64_t bridge_jni_native_by_jni_name(const char* jni_name);
/* Find a statically exported JNI symbol across ALL loaded guest libraries,
 * by ART's JNI name (short or long).  Mirrors the official native_function()'s
 * linker_symbol(NULL, name); the native-bridge getTrampoline path otherwise
 * only sees the one library whose handle ART passed in.  Returns 0 if absent. */
uint64_t bridge_jni_symbol_by_jni_name(const char* jni_name);
/* Enter/leave an app-native call on this thread.  JNI_OnLoad invoked through
 * the native bridge must be guarded exactly like the desktop native_load()
 * path (its t_app_calls++): only then does FindClass inside JNI_OnLoad resolve
 * the app's own classes instead of the system loader.  Without this guard a
 * library whose JNI_OnLoad registers natives silently registers none. */
void bridge_jni_app_call_enter(void);
void bridge_jni_app_call_leave(void);
/* snx.android.nativebridge.NativeBridge's natives: a library loaded with its JNI_OnLoad, and native methods called */
bool android_bridge_register(JNIEnv* env);
/* snx.android.opengl.Egl10's natives: Java's EGL10 over the bridge's EGL (hle_egl.c) */
bool android_egl_register(JNIEnv* env);
/* the host's JNIEnv of a guest JNIEnv* */
JNIEnv* bridge_jni_host(uint64_t guest_env);
/* the guest's JNIEnv* of the calling thread's host JNIEnv, as its native methods get it (the bridge started) */
uint64_t bridge_jni_env(JNIEnv* host);
/* Strings in ART's modified UTF-8, where HotSpot's is CESU-8: a supplementary character (a surrogate pair) is UTF-8's 4
   bytes, not 6, and NUL C0 80 and a lone surrogate its 3 bytes in both. n UTF-16 units into out (NULL: counted): its
   length, without a NUL */
size_t bridge_art_utf8(const jchar* units, size_t n, unsigned char* out);
/* n bytes of modified UTF-8 as UTF-16 units into units (room for n): their count. A 4-byte sequence is a surrogate
   pair, as ART reads it */
size_t bridge_art_units(const unsigned char* bytes, size_t n, jchar* units);
#endif
