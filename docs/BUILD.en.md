# Build Guide

> English | [中文](BUILD.md)

For source modification, see [`HOW-TO-EDIT.md`](HOW-TO-EDIT.en.md). The `prebuilt/` directory already contains compiled artifacts; a build is only needed when modifying system-layer source.

## Prerequisites

- Android NDK r26 (clang); default `/opt/android-ndk`, override with `NDK=/path/to/ndk`
- `git`, `cmake`, `ninja`, `python3`, `make`
- Official ScarletNX recompiler core source (fetched from upstream; this repo contains only the `src/android` system-layer source)

## Build flow

`scripts/build.sh` expects the following workspace layout:

```
WORK/
├── ScarletNX/                      # official source tree (build target)
├── official/nb/out/                # artifact directory
├── gfx-deps.tar.gz                 # graphics HLE dependencies (or unpacked gfx-deps/)
└── AOTC-NG/                        # this repo
    ├── engine/src/android/         # single source of truth
    └── scripts/                    # build.sh and rebuild_official_engine.sh
```

Set `AOTC_WORK` to override `/workspace`. Use a dedicated ScarletNX tree checked out at the revision pinned by the script. Supply the graphics dependencies separately. From this repository run

```bash
bash scripts/build.sh
```

The script first syncs `engine/src/android` to the build tree with byte-verification, then calls `rebuild_official_engine.sh`:

1. Recompile the recompiler core with NDK clang (33 `.o`, TLS model changed to global-dynamic)
2. Compile bridge source and the adaptation layer
3. Compile official libdeflate v1.26 with NDK and link statically
4. Link into `libaotc.so`, collected to `out/libaotc.so`

## Verification

### ARM64 libraries inside an APK

Use Linux x86-64, JDK 17, Android SDK platform 34 and Build Tools 34.0.0, the NDK, `zip`, and one running x86-64 test emulator. Set `ANDROID_HOME` and `NDK` with `adb` on PATH. The script installs and removes `org.aotc.probe` without changing the system bridge.

```bash
# Quick check with the pinned ScarletNX checkout and the v1.26 directory containing libdeflate.h
bash engine/src/android/tests/apk/run-patch.sh /path/to/ScarletNX /path/to/libdeflate
# Regression test for a full build
bash engine/src/android/tests/apk/run.sh out/libaotc.so
```

The app's x86-64 driver invokes NativeBridge callbacks directly, loads two stored ARM64 libraries from its APK and checks a sibling constructor and JNI arithmetic. Expect `PASS arm64 result=42`. The quick check rebuilds the loader, entry point and ZIP code against the prebuilt engine. The two DSOs have separate linker state. This check does not cover system ABI selection, global lookups across DSOs or ROM integration.

### Routing checks

```bash
python3 scripts/verify_logic.py    # system-lib routing equivalence, expect 13/13
```

On-device verification uses `prebuilt/scripts/verify.sh`, capturing `aotc-diag` / `aotc-fatal` / `aotc-jni` logs.

> When integrating into Android-x86, write `ro.dalvik.vm.native.bridge=libaotc.so` in both `build.prop` and the ramdisk `default.prop`, otherwise an old bridge is loaded.
