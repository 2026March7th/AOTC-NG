#!/usr/bin/env bash
# Run in one disposable x86-64 AVD container with a non-root adb shell.
# Use one identical APK fixture for both verified out/ trees.
set -euo pipefail
test -f /.dockerenv
test "$(adb shell id -u | tr -d '\r')" = 2000
test "$(adb shell getprop ro.product.cpu.abi | tr -d '\r')" = x86_64
test -f engine/src/android/tests/apk/run.sh
for where in reference .; do
    (cd "$where/out" && sha256sum -c SHA256SUMS)
done
LC_ALL=C lscpu | grep '^Model name:'
mapfile -t modes < <(shuf -e reference current)
test "${#modes[@]}" = 2
option=--benchmark
pairs=1
if [[ ${1:-} == --long ]]; then
    option=--long-benchmark
    pairs=2
fi
for ((pair=1; pair<=pairs; ++pair)); do
    echo "CALL_PAIR $pair"
    for build in "${modes[@]}"; do
        echo "CALL_BEGIN $build"
        where=.
        if [[ $build == reference ]]; then where=reference; fi
        sha256sum "$where/out/libaotc.so"
        timeout 260 bash engine/src/android/tests/apk/run.sh "$where/out/libaotc.so" "$option" </dev/null
        echo "CALL_END $build"
    done
    modes=("${modes[1]}" "${modes[0]}")
done
