# Build and verify

[中文](BUILD.md) · English · [Source guide](HOW-TO-EDIT.en.md)

Use Linux x86-64 with Android NDK r26d, CMake 3.28 or newer, Ninja, Clang, GCC, Git, Python 3, Make, curl, tar, patch, zip and unzip. Run these commands from this repository in a dedicated scratch build tree.

```bash
export AOTC_WORK="$(mktemp -d)"
export NDK=/path/to/android-ndk-r26d
git init "$AOTC_WORK/ScarletNX"
git -C "$AOTC_WORK/ScarletNX" fetch --depth=1 https://github.com/scarletnx/ScarletNX.git 0f247545850ba123ba0e30045d08fa2c74bbc99e
git -C "$AOTC_WORK/ScarletNX" checkout --detach FETCH_HEAD
bash scripts/prepare_gfx.sh
bash scripts/build.sh
bash scripts/package.sh
sha256sum out/libaotc.so out/prebuilt.zip
```

`prepare_gfx.sh` verifies and stages volk and Vulkan-Headers, compiles eight shaders and generates a minimal SDL adapter. `build.sh` copies and verifies bridge sources before calling `rebuild_official_engine.sh`. That script generates an EGL/GLES interface list from the NDK, compiles the core and bridge with NDK Clang, links libdeflate statically and checks the ELF output. See `scripts/build.log` for details.

The manual [prebuilt workflow](../.github/workflows/prebuilt.yml) runs the build, emulator probe and static checks. Its `full-prebuilt` artifact contains `prebuilt.zip`. The archive includes the new bridge, the checked-in guest files, device scripts and a fresh manifest. Guest binaries are copied, not rebuilt. Local packaging leaves the checkout untouched. Verify the unpacked directory with `sha256sum -c SHA256SUMS`.

## Verification

The first two commands check library routing and exercise install and rollback in a temporary directory. The APK probe requires JDK 17, Android SDK platform 34, Build Tools 34.0.0, `zip` and one running x86-64 test emulator. Set `ANDROID_HOME` and put `adb` on PATH. Use `prebuilt/libaotc.so` in the last command to test the bundled binary.

```bash
python3 scripts/verify_logic.py
bash tests/device-fixture.sh
bash engine/src/android/tests/apk/run.sh out/libaotc.so
```

The script installs `org.aotc.probe`, calls NativeBridge directly, then uninstalls the APK. Expect `PASS arm64 result=42` on both cold and warm cache runs.

- Loading and calls cover APK validation, sibling constructors, Android RELR relocations, overloaded JNI methods, v8 trampoline reuse, nine CriticalNative integer arguments, 25 mixed arguments, bitmap pixel access and NativeActivity callbacks.
- Runtime checks exercise property callbacks, the device API level, raw ARM64 system calls, thread cleanup, wide strings, formatting, file errors, timerfd, eventfd, ppoll and the looper.
- The dynamic code test alternates write and execute permissions, appends functions, and changes the first function's result from 42 to 43. The adjacent function must still return 42.

Run the [store application tests](../tests/store/README.md) to exercise the system bridge. See the [README](../README.en.md) for device scripts and ROM properties.
