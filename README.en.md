# AOTC-NG

**An ARM64 → x86-64 static translation system layer (NativeBridge) for Android x86-64.**

> English | [中文](README.md)

## Overview

AOTC-NG is loaded transparently by ART/zygote as `libaotc.so` through the standard `NativeBridgeItf`, recompiling an ARM64 app's `.so` files into x86-64 once (with an on-disk JIT cache). No interpreter, no instruction dispatch at runtime.

The system layer is based on the official ScarletNX recompiler and licensed under GPLv3. Bilibili Car/TV edition (哔哩哔哩车机版) has been verified to launch and run normally.

## Quick start

The `prebuilt/` directory contains ready-to-use artifacts:

```
prebuilt/
├── libaotc.so          # NativeBridge core library (md5 51e7c158a79d7107555449e8418cef26)
├── guest/              # Google official ARM64 libraries (translation source)
└── scripts/            # Device install / restore / verify scripts
```

Device requires root (no ADB needed):

```bash
# copy prebuilt/ to device /sdcard/aotc-ng/
su -c 'sh /sdcard/aotc-ng/scripts/install.sh'   # install
reboot                                           # reboot
su -c 'sh /sdcard/aotc-ng/scripts/verify.sh'    # verify and return logs
```

Uninstall: `su -c 'sh /sdcard/aotc-ng/scripts/restore.sh'` then reboot.

> When integrating into a ROM, write `ro.dalvik.vm.native.bridge=libaotc.so` in both `build.prop` and the ramdisk `default.prop`; otherwise the latter overrides the former and an old bridge is loaded.

## Architecture

| Library type | Handling | Code location |
|---|---|---|
| System libs (libc/libm/libEGL/libz/...) | via HLE, through `open_host()` / `hle_kernel_syscall()` to the real kernel | `engine/src/android/bridge/hle_*.c` |
| Non-system libs (app-private NDK libs, libsqlite/libc++/libicu...) | genuinely recompiled to x86-64 by the recompiler | `engine/src/android/bridge/linker.c` (`load_needed`) |

The NativeBridge interface implementation is in `engine/src/android/nativebridge/` (`aotc.c`, `trampoline.c`, etc.).

## Layout

```
.
├── engine/src/android/   # System-layer source (bridge + nativebridge)
├── prebuilt/             # Ready-to-use artifacts and device scripts
├── scripts/              # Dev-side build and verification scripts
├── docs/                 # Source modification guide, build guide
├── LICENSE / CREDITS.md  # License and third-party credits
└── README.md
```

## Modifying the source

See [`docs/HOW-TO-EDIT.md`](docs/HOW-TO-EDIT.md) (English [`.en.md`](docs/HOW-TO-EDIT.en.md)). All modifications stay within `engine/src/android/`; rebuild with `bash scripts/build.sh` afterward.

## Build

See [`docs/BUILD.md`](docs/BUILD.md) (English [`.en.md`](docs/BUILD.en.md)).

## License

The underlying engine is GPL-3.0-or-later; source and license notices are in `LICENSE` and `CREDITS.md`. Google official libraries in `prebuilt/guest/` are used under their original licenses.
