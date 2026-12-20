#!/bin/bash
# Run only inside the disposable container. Use the stock system bridge.
set -euo pipefail
mkdir -p evidence
export PATH="$JAVA_HOME/bin:$PATH"
# shellcheck source=/dev/null
source ./start-avd.sh
adb shell df -h /data
if [[ $(adb shell getprop ro.build.version.sdk) -ge 36 ]]; then
  adb shell stop
  adb shell start
  for _ in {1..60}; do
    timeout 6 adb shell input keyevent 82 || true
    if timeout 6 adb shell 'dumpsys activity users | grep RUNNING_UNLOCKED' >/dev/null &&
       timeout 6 adb shell cmd package path com.android.settings | grep -q '^package:'; then break; fi
    sleep 2
  done
  sleep 4
  adb shell dumpsys activity users | grep RUNNING_UNLOCKED
  adb shell input keyevent 82
  adb shell wm size 720x1280
  adb shell wm density 320
fi
# Exercise aotc-prepare as the non-root shell UID in the probe.
adb unroot
sleep 3
timeout 40 adb wait-for-device
test "$(adb shell id -u)" = 2000
timeout 10 adb logcat -c
trap 'timeout 8 adb logcat -d -s AndroidRuntime:E DEBUG:E AotcProbe:I aotc-diag:I aotc-fatal:I | tail -90' ERR
timeout 240 bash engine/src/android/tests/apk/run.sh out/libaotc.so
