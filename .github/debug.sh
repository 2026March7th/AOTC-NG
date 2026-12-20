#!/bin/bash
set -eu
tc="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin"
cc="$tc/x86_64-linux-android26-clang"
nb=official/nb
obj=$nb/full_objs
out=$nb/out
src=engine/src/android
python3 scripts/graphics_api.py "$tc/../sysroot/usr/include" > "$nb/gfx_abi.inc"
wc -l "$nb/gfx_abi.inc"
flags=(-I"$nb" -std=gnu2x -O2 -fPIC -Wno-constant-logical-operand -D_GNU_SOURCE -Dfar=aotc_far_unused -DJNI_VERSION_21=JNI_VERSION_1_6 -DVK_NO_PROTOTYPES -ftls-model=global-dynamic -Igfx-deps/volk -Igfx-deps/vulkan/include -Igfx-deps/sdl3 -Iengine/src -IScarletNX/src -include "$src/nativebridge/android_prelude.h")
link() {
  "$cc" -shared -o "$1" "$out"/{aotc,trampoline,aotc_stub,glibc_compat}.o "$obj"/*.o "$nb"/libdeflate_objs/*.o "$nb/libsnx_recompiler_core_android.a" ScarletNX/build/tools/recompiler/libsnx_recompiler_jit.a -lm -ldl -lz -llog
}
sed -i '/fprintf(stderr, "scarletnx-android: %s (no HLE yet)/i\        __android_log_print(5,"aotc-debug","unhandled %s LR=%llx",name,(unsigned long long)c->x[30]);' "$src/bridge/hle.c"
sed -i '1i#include <android/log.h>' "$src/bridge/hle.c"
sed -i '1i#include <android/log.h>' "$src/bridge/activity.c"
sed -i '/uint64_t args\[\] = {(uintptr_t)\&a->guest, (uintptr_t)saved_state/i\    __android_log_print(4,"aotc-debug","dispatch activity");' "$src/bridge/activity.c"
"$cc" "${flags[@]}" -c "$src/bridge/hle.c" -o "$obj/hle_full.o"
"$cc" "${flags[@]}" -c "$src/nativebridge/trampoline.c" -o "$out/trampoline.o"
sed -i '/static void log_line(uint64_t prio, const char\* tag, const char\* text) {/a\    __android_log_print(4, "aotc-guest", "%s / %s", tag ? tag : "", text ? text : "");' "$src/bridge/hle_libc.c"
sed -i '1i#include <android/log.h>' "$src/bridge/hle_libc.c"
sed -i '/const Entry\* entry = data;/a\    static _Atomic unsigned calls; if (atomic_fetch_add(\&calls,1) < 60) __android_log_print(4,"aotc-debug","ndk %s",entry->name);' "$src/bridge/activity.c"
"$cc" "${flags[@]}" -c "$src/bridge/activity.c" -o "$obj/bridge_activity.o"
sed -i '/void hle_pass(CPU\* c, void\* fn) {/a\    static _Thread_local uintptr_t first; static _Thread_local long mark; uintptr_t sp=(uintptr_t)\&c; if (!first) first=sp; if ((long)(first-sp)>mark+262144){mark=first-sp; __android_log_print(4,"aotc-debug","stack %ld lr %lx gsp %lx",mark,X(30),X(31));}' "$src/bridge/hle_libc.c"
"$cc" "${flags[@]}" -c "$src/bridge/hle_libc.c" -o "$obj/bridge_hle_libc.o"
sed -i '1i#include <android/log.h>' "$src/bridge/hle_posix.c"
sed -i '/void\* r = host_mmap(hint/a\    if (jit_hint || (prot \& L_PROT_EXEC)) __android_log_print(4,"aotc-debug","JIT map %lx size %lx -> %p",X(0),X(1),r);' "$src/bridge/hle_posix.c"
sed -i '/if (prot \& L_PROT_EXEC) bridge_add_code(X(0)/i\    if (prot \& L_PROT_EXEC) {static _Atomic int n; if (atomic_fetch_add(\&n,1)<10)__android_log_print(4,"aotc-debug","JIT RX %lx size %lx",X(0),X(1));}' "$src/bridge/hle_posix.c"
"$cc" "${flags[@]}" -c "$src/bridge/hle_posix.c" -o "$obj/bridge_hle_posix.o"
"$cc" "${flags[@]}" -c "$src/bridge/hle_thread.c" -o "$obj/bridge_hle_thread.o"
sed -i '1i#include <android/log.h>' "$src/bridge/hle_dl.c"
sed -i '/if (!a) {/a\        __android_log_print(4,"aotc-debug","Missing dlsym %s",name);' "$src/bridge/hle_dl.c"
"$cc" "${flags[@]}" -c "$src/bridge/hle_dl.c" -o "$obj/bridge_hle_dl.o"
srcdecode=ScarletNX/src/common/cpu/aarch64/decode
gcc -std=c2x -O2 ScarletNX/tools/decodetree/{decodetree,a64}.c -o decodetree
./decodetree --a64-profile "$srcdecode/a64.profile" --a64-header a64_decode.h --a64-decoder a64_decode.inc "$srcdecode/a64.decode"
"$cc" "${flags[@]}" -I. -c "$src/bridge/bridge.c" -o "$obj/bridge_bridge.o"
"$cc" "${flags[@]}" -c "$src/nativebridge/aotc.c" -o "$out/aotc.o"
"$cc" -c "$src/nativebridge/aotc_stub.S" -o "$out/aotc_stub.o"
"$cc" "${flags[@]}" -c "$src/bridge/jni.c" -o "$obj/bridge_jni.o"
link smoke/libaotc.so
sha256sum smoke/*.so





