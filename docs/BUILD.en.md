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
├── rebuild_official_engine.sh      # core build chain
└── AOTC-NG/                        # this repo
    ├── engine/src/android/         # single source of truth
    └── scripts/build.sh
```

Then run:

```bash
bash scripts/build.sh
```

The script first syncs `engine/src/android` to the build tree with byte-verification, then calls `rebuild_official_engine.sh`:

1. Recompile the recompiler core with NDK clang (33 `.o`, TLS model changed to global-dynamic)
2. Compile bridge source and the adaptation layer
3. Compile official libdeflate v1.26 with NDK and link statically
4. Link into `libaotc.so`, collected to `out/libaotc.so`

## Verification

```bash
python3 scripts/verify_logic.py    # system-lib routing equivalence, expect 13/13
```

On-device verification uses `prebuilt/scripts/verify.sh`, capturing `aotc-diag` / `aotc-fatal` / `aotc-jni` logs.

> When integrating into Android-x86, write `ro.dalvik.vm.native.bridge=libaotc.so` in both `build.prop` and the ramdisk `default.prop`, otherwise an old bridge is loaded.
