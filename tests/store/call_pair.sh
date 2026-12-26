#!/usr/bin/env bash
# Run in one disposable x86-64 AVD container with a non-root adb shell.
# The two checkouts each provide their own APK fixture and verified out/.
set -euo pipefail
test -f /.dockerenv
test "$(adb shell id -u | tr -d '\r')" = 2000
test "$(adb shell getprop ro.product.cpu.abi | tr -d '\r')" = x86_64
for where in reference .; do
    test -f "$where/engine/src/android/tests/apk/run.sh"
    (cd "$where/out" && sha256sum -c SHA256SUMS)
done
LC_ALL=C lscpu | grep '^Model name:'
mapfile -t modes < <(shuf -e reference current)
test "${#modes[@]}" = 2
for build in "${modes[@]}"; do
    echo "CALL_BEGIN $build"
    where=.
    if [[ $build == reference ]]; then where=reference; fi
    sha256sum "$where/out/libaotc.so"
    timeout 260 bash "$where/engine/src/android/tests/apk/run.sh" "$where/out/libaotc.so" </dev/null
    echo "CALL_END $build"
done
