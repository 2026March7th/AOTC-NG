#!/usr/bin/env bash
# Build in a dedicated ScarletNX checkout. Never use an older output as a fallback.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$(cd "${AOTC_WORK:-/workspace}" && pwd)"
src="$root/engine/src/android"
dst="$work/ScarletNX/src/android"
test -d "$dst/bridge" || { echo "Missing ScarletNX tree at $dst" >&2; exit 1; }

for sub in bridge nativebridge; do
    mkdir -p "$dst/$sub"
    for file in "$src/$sub"/*.{c,cpp,h,S,inc}; do
        test -f "$file" || continue
        target="$dst/$sub/${file##*/}"
        cp -f "$file" "$target"
        cmp "$file" "$target"
    done
done

echo "Building libaotc.so. See $root/scripts/build.log for details."
cd "$work"
AOTC_ENGINE="$src" bash "$root/scripts/rebuild_official_engine.sh" "$work" > "$root/scripts/build.log" 2>&1
built="$work/ScarletNX/prebuilt/libaotc.so"
test -s "$built"
mkdir -p "$root/out"
cp -f "$built" "$root/out/libaotc.so"
cp -f "$built" "$work/libaotc.so"
tc="${NDK:-${ANDROID_NDK_HOME:?set NDK or ANDROID_NDK_HOME}}/toolchains/llvm/prebuilt/linux-x86_64/bin"
"$tc/x86_64-linux-android26-clang" -O2 -Wall -Wextra -Werror -fPIE -pie \
    -I"$src/nativebridge" "$src/tools/precompile.c" -ldl -o "$root/out/aotc-prepare"
sha256sum "$root/out/libaotc.so" "$root/out/aotc-prepare"
