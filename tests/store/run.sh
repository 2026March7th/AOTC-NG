#!/bin/bash
set -euo pipefail
# Run only inside a disposable CI container with its own SDK, AVD and ADB daemon.
test -f /.dockerenv && test "${ANDROID_AVD_HOME}" = "$PWD/avd" || exit 1
export PATH="$ANDROID_HOME/emulator:$ANDROID_HOME/platform-tools:$PATH"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
mkdir -p "$HOME/.android"
adb start-server
emulator -list-avds
emulator -avd aotc -no-window -no-audio -no-boot-anim -no-snapshot -gpu swiftshader -cores 2 -memory 3584 >emulator.log 2>&1 </dev/null &
pid=$!
trap 'tail -40 emulator.log; timeout 8 adb logcat -d -t 100 | tail -35' ERR
for _ in {1..100}; do
  kill -0 "$pid" || { tail -40 emulator.log; exit 1; }
  if timeout 5 adb shell getprop sys.boot_completed 2>/dev/null | grep -q 1; then break; fi
  sleep 2
done
sleep 5
for _ in {1..5}; do
  timeout 10 adb root || true
  sleep 3
  timeout 20 adb wait-for-device || continue
  if [[ "$(adb shell id -u)" == 0 ]]; then break; fi
done
test "$(adb shell id -u)" = 0
test "$(adb shell getprop ro.kernel.qemu | tr -d '\r')" = 1
adb shell id
adb shell 'getprop ro.build.fingerprint; getprop ro.build.version.sdk; getprop ro.build.version.release; getprop ro.product.cpu.abilist' | tee evidence/props.txt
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
  adb logcat -t "$since" -s aotc-diag aotc-fatal AndroidRuntime > "evidence/bench-$1.log"
  timeout 20 adb uninstall org.aotc.timing
}
benchmark native x86_64
benchmark ndk arm64-v8a
python3 -u drive.py native
if [[ ${AOTC_ONLY:-0} != 1 ]]; then python3 -u drive.py ndk; fi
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
benchmark aotc arm64-v8a
if [[ ${AOTC_PROFILE:-0} == 1 ]]; then
  test "$(adb shell getprop ro.debuggable | tr -d '\r')" = 1
  # Profiling is only enabled for the selected package by drive.py.
fi
if [[ ${AOTC_PREPARE:-0} == 1 ]]; then
  adb push aotc-prepare /data/local/tmp/aotc-prepare
  adb shell chmod 755 /data/local/tmp/aotc-prepare
fi
python3 -u drive.py aotc
