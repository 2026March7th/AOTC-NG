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
test "$(adb shell getprop sys.boot_completed | tr -d '\r')" = 1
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
