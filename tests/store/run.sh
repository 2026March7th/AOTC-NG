#!/bin/bash
set -euo pipefail
# shellcheck source=/dev/null
source ./start-avd.sh
name="$(adb shell getprop ro.dalvik.vm.native.bridge | tr -d '\r')"
echo "Stock bridge = $name"
case "$name" in lib*.so) ;; *) exit 1;; esac
so="/system/lib64/$name"
adb shell ls -lZ "$so"
adb shell sha256sum "$so"
adb shell wm size
adb shell input keyevent 82
adb shell settings put global window_animation_scale 0
adb shell settings put global transition_animation_scale 0
adb shell settings put global animator_duration_scale 0
test "$name" = libndk_translation.so
adb shell settings put global heads_up_notifications_enabled 0
adb shell settings put system screen_off_timeout 1800000
adb shell wm size 720x1280
adb shell wm density 280
adb shell 'ls /system/lib64/*houdini* /vendor/lib64/*houdini* /system/bin/*houdini*' || true
benchmark() {
  test -f "bench-$2.apk" || return 0
  timeout 40 adb install --no-incremental --abi "$2" "bench-$2.apk" | tee "evidence/install-$1.txt" | grep -Fx Success
  # logcat time windows can include a previous install when the emulator clock
  # resynchronizes. Clear only the private AVD's buffers before each workload.
  adb logcat -c
  local since
  since="$(adb shell "date '+%m-%d %H:%M:%S.%3N'" | tr -d '\r')"
  adb shell pm path org.aotc.timing
  adb shell am start -W --user 0 -n org.aotc.timing/.Main || {
    adb shell dumpsys package org.aotc.timing > "evidence/package-$1.txt"
    adb logcat -t "$since" > "evidence/launch-$1.log"
    return 1
  }
  for _ in {1..25}; do
    sleep 1
    adb logcat -t "$since" -v raw -s AotcTiming:I > "evidence/timing-$1.txt"
    if grep -q '^11 ' "evidence/timing-$1.txt"; then break; fi
  done
  adb logcat -t "$since" -v raw -s AotcCpu:I > "evidence/cpu-$1.txt"
  adb logcat -t "$since" -b crash > "evidence/crash-$1.txt"
  adb logcat -t "$since" -s aotc-diag aotc-fatal AndroidRuntime AotcLifecycle > "evidence/bench-$1.log"
  if [[ ${AOTC_EXTENDED:-0} == 1 ]]; then
    adb shell am force-stop org.aotc.timing
    adb logcat -c
    adb shell am start -W --user 0 -n org.aotc.timing/.Main --ez suite true
    for _ in {1..35}; do
      sleep 1
      adb logcat -d -v raw -s AotcSuite:I > "evidence/suite-$1.txt"
      if grep -qx complete "evidence/suite-$1.txt"; then break; fi
    done
    adb logcat -d -b crash > "evidence/suite-crash-$1.log"
    adb logcat -d -s aotc-diag aotc-fatal AndroidRuntime AotcLifecycle > "evidence/suite-$1.log"
  fi
  timeout 20 adb uninstall org.aotc.timing
}
# Use the same framework restart for the stock PDF control. It keeps
# the system bridge and exits before any AOTC-specific setup.
if [[ ${AOTC_DOCUMENT:-0} == ndk ]]; then
  adb shell stop
else
  benchmark native x86_64
  benchmark ndk arm64-v8a
  if [[ ${AOTC_READER:-0} != 1 ]]; then
    python3 -u drive.py native
    if [[ ${AOTC_ONLY:-0} != 1 ]]; then python3 -u drive.py ndk; fi
  fi
  # Only the private, throwaway AVD is changed. A bind mount disappears on shutdown.
  adb push libaotc.so /data/local/tmp/libaotc.so
  adb shell chmod 755 /data/local/tmp/libaotc.so
  label="$(adb shell ls -ZL "$so" | awk '{print $1}')"
  adb shell chcon "$label" /data/local/tmp/libaotc.so
  adb shell stop
  adb shell "mount -o bind /data/local/tmp/libaotc.so $so"
  actual="$(adb shell sha256sum "/proc/1/root$so" | awk '{print $1}')"
  echo "Bridge mounted in emulator: $actual" | tee evidence/mount.txt
  test "$actual" = "$(sha256sum libaotc.so | awk '{print $1}')"
fi
adb logcat -c
adb shell start
for _ in {1..45}; do
  if timeout 4 adb shell cmd package list packages 2>/dev/null | grep -q 'com.android.settings'; then break; fi
  sleep 2
done
# Android 16+ can serve package queries while user 0 is still locked.
# Wait for credential-encrypted apps to be available after a framework restart.
for _ in {1..30}; do
  adb shell input keyevent 82 || true
  if timeout 5 adb shell 'dumpsys activity users | grep RUNNING_UNLOCKED' >evidence/users.txt; then break; fi
  sleep 2
done
adb shell dumpsys activity users >evidence/users.txt
grep 'RUNNING_UNLOCKED' evidence/users.txt
sleep 4
adb shell input keyevent 82
adb shell wm size 720x1280
adb shell wm density 280
adb shell wm size
adb logcat -d >evidence/restart.log
grep -iE 'nativebridge|native.bridge|aotc|ndk_translation|CANNOT LINK' evidence/restart.log | tail -20 || true
document_fixture() {
  python3 test_document.py
  timeout 40 adb install --no-incremental document.apk | grep -Fx Success
}
if [[ ${AOTC_DOCUMENT:-0} == ndk ]]; then
  adb shell sha256sum "$so" | tr -d '\r' > evidence/stock.txt
  document_fixture
  python3 -u drive.py ndk
  python3 pdf_probe.py --verify-ndk evidence
  exit 0
fi
benchmark aotc arm64-v8a
if [[ ${AOTC_READER:-0} == 1 ]]; then exec python3 -u reader.py; fi
if [[ ${AOTC_QQ:-0} == 1 ]]; then
  adb shell dumpsys connectivity | grep -i VALIDATED | head -c 900 >evidence/network.txt || true
fi
if [[ ${AOTC_PROFILE:-0} == 1 ]]; then
  test "$(adb shell getprop ro.debuggable | tr -d '\r')" = 1
  # Profiling is only enabled for the selected package by drive.py.
fi
if [[ ${AOTC_PREPARE:-0} == 1 ]]; then
  adb push aotc-prepare /data/local/tmp/aotc-prepare
  adb shell chmod 755 /data/local/tmp/aotc-prepare
fi
if [[ ${AOTC_DOCUMENT:-0} == 1 ]]; then
  document_fixture
  python3 -u drive.py aotc
  python3 pdf_probe.py --verify evidence "$(sha256sum libaotc.so | cut -d ' ' -f1)"
  exit 0
fi
if [[ ${AOTC_PREPARE_PAIR:-0} == 1 ]]; then
  # Two independent installations, one AVD and one mounted bridge. Do
  # not compare a reinstall that retained the other arm's code cache.
  test "${AOTC_PREPARE:-0}" = 1
  test "${AOTC_QQ_RESTARTS:-0}" = 0
  test ! -e evidence/aotc
  mkdir evidence/unprepared evidence/prepared
  shuf -e 0 1 >evidence/prepare-order.txt
  mapfile -t order <evidence/prepare-order.txt
  for enabled in "${order[@]}"; do
    packages="$(timeout 15 adb shell pm list packages | tr -d '\r')"
    grep -Fxq 'package:com.android.settings' <<<"$packages"
    while read -r package _; do
      if grep -Fxq "package:$package" <<<"$packages"; then
        echo "Package still installed before comparison: $package" >&2
        exit 1
      fi
    done <selection.tsv
    AOTC_PREPARE="$enabled" python3 -u drive.py aotc
    if [[ $enabled == 0 ]]; then
      mv evidence/aotc evidence/unprepared/
    else
      mv evidence/aotc evidence/prepared/
    fi
  done
  mv evidence/prepared/aotc evidence/
  rmdir evidence/prepared
  exit 0
fi
python3 -u drive.py aotc
