#!/usr/bin/env bash
# Short feedback loop for changes to linker.c/aotc.c. Test only. The two DSOs
# have separate linker state, so use run.sh with a full build for release testing.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../../../.." && pwd)"
snx="${1:?path to ScarletNX checkout}"
deflate="${2:?directory containing libdeflate.h}"
ndk="${NDK:-${ANDROID_NDK_HOME:?set NDK or ANDROID_NDK_HOME}}"
tc="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cp "$root/prebuilt/libaotc.so" "$tmp/libaotc_engine.so"
src="$root/engine/src"
"$tc/x86_64-linux-android26-clang" -std=gnu2x -O2 -fPIC -shared -D_GNU_SOURCE -Dfar=aotc_far_unused \
    -I"$deflate" -I"$src" -I"$snx/src" -include "$src/android/nativebridge/android_prelude.h" \
    "$src/android/bridge/linker.c" "$src/android/nativebridge/aotc.c" "$snx/src/common/utilities/zip.c" \
    -Wl,-Bsymbolic,-z,defs -L"$tmp" -laotc_engine -ldl -lm -lz -o "$tmp/libaotc.so"
bash "$here/run.sh" "$tmp/libaotc.so" "$tmp/libaotc_engine.so"
