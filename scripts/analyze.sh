#!/usr/bin/env bash
# Run after scripts/build.sh in a dedicated CI workspace.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${NDK:?set NDK}"
mkdir -p audit/units
repo=$PWD
export TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
export NB="$PWD/official/nb" GFX_DEPS="$PWD/gfx-deps" SYS="$TC/sysroot/usr/include"
export PRELUDE="$repo/engine/src/android/nativebridge/android_prelude.h"
export SRC="$repo/ScarletNX" AUDIT="$repo/audit" REPO="$repo"
sed -n '/^INC=(/,/^OK=0; FAIL=0/p' scripts/rebuild_official_engine.sh | sed 's/ -w / /g' > audit/flags
cat > audit/scan <<'EOS'
set -eu
cd "$SRC"
source "$AUDIT/flags"
name=${1#engine/src/android/}
out="$AUDIT/units/${name//\//_}.txt"
arch=x86_64
if [[ "$name" == tests/apk/activity.c ]]; then
    arch=aarch64
    COMMON=(-std=gnu2x -O2 -fPIC -fno-builtin)
fi
set +e
timeout 125 "$TC/bin/${arch}-linux-android26-clang" "${COMMON[@]}" -I"$REPO/engine/src" -I"$REPO/engine/src/android/nativebridge" --analyze -Xanalyzer -analyzer-output=text -Wno-error "$REPO/$1" > "$out" 2>&1
echo "STATUS=$?" >> "$out"
EOS
git ls-files 'engine/*.c' | xargs -n1 -P4 bash audit/scan
failed=0
shellcheck -S warning -s bash scripts/*.sh engine/src/android/tests/apk/run.sh tests/store/*.sh tests/device-fixture.sh >audit/shell.txt || failed=1
shellcheck -S warning -s sh prebuilt/scripts/*.sh >>audit/shell.txt || failed=1
if grep -hE 'warning:|error:|STATUS=[^0]' audit/units/*.txt; then failed=1; fi
cat audit/shell.txt
test "$(grep -l '^STATUS=0$' audit/units/*.txt | wc -l)" -eq "$(git ls-files 'engine/*.c' | wc -l)"
exit "$failed"
