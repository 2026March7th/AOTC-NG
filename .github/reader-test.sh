#!/bin/bash
set -euo pipefail
export PATH="$ANDROID_HOME/emulator:$ANDROID_HOME/platform-tools:$PATH"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
mkdir -p "$HOME/.android"
adb start-server
emulator -list-avds
emulator -avd aotc -no-window -no-audio -no-boot-anim -no-snapshot -gpu swiftshader -cores 2 -memory 3584 >emulator.log 2>&1 </dev/null &
pid=$!
trap 'tail -40 emulator.log; timeout 8 adb logcat -d -t 100 | tail -35' ERR
for i in {1..100}; do
  kill -0 "$pid" || { tail -40 emulator.log; exit 1; }
  if timeout 5 adb shell getprop sys.boot_completed 2>/dev/null | grep -q 1; then break; fi
  sleep 2
done
sleep 5
for attempt in {1..5}; do
  timeout 10 adb root || true
  sleep 3
  timeout 20 adb wait-for-device || continue
  if [[ "$(adb shell id -u)" == 0 ]]; then break; fi
done
test "$(adb shell id -u)" = 0
adb shell id
adb shell getprop ro.product.cpu.abilist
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
python3 - <<'PY'
with open('chapter.txt','w') as f:
    for line in range(1,241):
        print(f'{line:03d}  From the hill we could see a silver river, a small bridge and a row of pines.',file=f)
PY
adb push chapter.txt /sdcard/Download/
for apk in *.apk; do timeout 45 adb install -g "$apk"; done
adb shell pm list packages -3
if [ -e compare ]; then python3 -u reader-test.py stock; fi
# Only the private, throwaway AVD is changed. A bind mount disappears on shutdown.
adb push libaotc.so /data/local/tmp/libaotc.so
adb shell chmod 755 /data/local/tmp/libaotc.so
label="$(adb shell ls -ZL "$so" | awk '{print $1}')"
adb shell chcon "$label" /data/local/tmp/libaotc.so
adb shell stop
adb shell "mount -o bind /data/local/tmp/libaotc.so $so"
actual="$(adb shell sha256sum "/proc/1/root$so" | awk '{print $1}')"
echo "Bridge mounted in emulator: $actual"
test "$actual" = "$(sha256sum libaotc.so | awk '{print $1}')"
adb logcat -c
adb shell start
for i in {1..45}; do
  if timeout 4 adb shell cmd package list packages -3 2>/dev/null | grep -q 'koreader'; then break; fi
  sleep 2
done
sleep 6
adb shell input keyevent 82
adb logcat -d >evidence/restart.log
grep -iE 'nativebridge|native.bridge|aotc|ndk_translation|CANNOT LINK' evidence/restart.log | tail -20 || true
if [ -f base.so ]; then
  python3 -u reader-test.py base || true
  adb push base.so /data/local/tmp/fixed.so
  adb shell chmod 755 /data/local/tmp/fixed.so
  adb shell chcon "$label" /data/local/tmp/fixed.so
  adb shell stop
  adb shell "mount -o bind /data/local/tmp/fixed.so $so"
  adb shell sha256sum "/proc/1/root$so"
  adb shell start
  for i in {1..45}; do if timeout 4 adb shell cmd package list packages -3 2>/dev/null | grep -q koreader;then break;fi; sleep 2;done
  sleep 6
  adb shell input keyevent 82
fi
python3 -u reader-test.py aotc

