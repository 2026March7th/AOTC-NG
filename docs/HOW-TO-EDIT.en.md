# Source Modification Guide

> English | [中文](HOW-TO-EDIT.md)

This project is licensed under GPLv3; all source and changes are public. This document describes, by scenario, the modification locations, procedures, and verification methods for each module.

## General conventions

**All modifications must be made under `engine/src/android/`.** This directory is the single source of truth; `scripts/build.sh` syncs it to the build tree and byte-verifies it. Changes elsewhere have no effect.

After modifying, run:

```bash
bash scripts/build.sh            # sync and rebuild, ~7 min
python3 scripts/verify_logic.py  # logic check, expect 13/13
```

The artifact is at `out/libaotc.so`.

---

## Case 1: App throws UnsatisfiedLinkError / native method not found

Usually caused by an incorrect JNI method-name mapping.

1. Open `engine/src/android/bridge/jni.c`.
2. Locate `mangle()` (~line 755): it maps the JNI short name (e.g. `Java_com_xxx_foo`) to the guest-side lookup key. ART passes a shorty with an attached length, but on the native-bridge path this length is often 0 (see the `nb_get_trampoline` comment in `nativebridge/aotc.c` ~line 297). Parse by the `Java_` naming convention rather than relying on that length.
3. Locate `native_function()` (~line 768) and `bridge_jni_native_by_jni_name()`: these form the "look up native by name" fallback. Add new method mappings here.
4. Diagnose via the `aotc-jni` tag: `jni_register_natives()` (~line 486) prints `REGN +%d/%d` on each register. If `+%d` is 0, the signature did not match — check the class name and signature printed by `jni_diag("REGN", ...)` (~lines 506, 521).
5. After modifying, run `bash scripts/build.sh`, then on device `logcat -s aotc-jni` and confirm the `REGN` line becomes `+N/N`.

**Prohibited**: do not add "method name matches → return a fixed value" stubs for specific apps. Such fallbacks are removed in this build; methods with missing implementations must raise `UnsatisfiedLinkError` from ART.

---

## Case 2: System-lib function behaves abnormally / function missing

For example `open`, `getprop`, `pthread_*`.

1. Open `engine/src/android/bridge/hle.c`. At the top, `system_libraries[]` (~line 14) is the blacklist of libs routed to HLE, and `hle_is_system_library()` (~line 21) decides. To add a new HLE lib, add it to that array.
2. Implementations are in `hle_*.c`:
   - Properties (`__system_property_get`) → `hle_libc.c`, value table ~line 1042 (sdk=37, release=17, abi=arm64-v8a, etc.). Modify device model or fingerprint here.
   - `__progname` (~line 262), fortify family (~line 515+) in the same file.
   - pthread / mmap → `hle_posix.c`, `hle_thread.c`.
   - Process info → `hle_proc.c`.
3. To add a function: follow the registration entry at ~line 1640 of `hle_libc.c`, `{"__system_property_get", system_property_get, NULL}`. Write a `static void my_func(CPU* c, void* data)` and add it to the corresponding export table.
4. After modifying, run `bash scripts/build.sh` and confirm the md5 of `out/libaotc.so` changed.

---

## Case 3: Adjusting lib translation / HLE routing

The core is `load_needed()` in `engine/src/android/bridge/linker.c` (~line 443):

```c
if (hle_is_system_library(name)) {
    // system lib → forced HLE, never loaded from guest dir even if a same-named file exists
} else {
    // non-system lib → app private dir first, then guest root /system/lib64/aotc/guest
}
```

The guest root is set by `linker_set_extra_dir()` (~line 106). To make a non-system lib genuinely recompiled, do not add it to `hle.c`'s `system_libraries[]`; if a lib keeps failing recompilation, temporarily add it to the blacklist to route it to HLE.

Exercise caution here — this decision is core to the project and errors cause widespread failure. Always run `verify.sh` on device after changes.

---

## Case 4: App crashes at launch / JIT writes to /tmp fail

Check `nb_initialize()` in `engine/src/android/nativebridge/aotc.c` (~line 167). The official recompiler (API 24, no SNX_MEMFD) writes JIT module files to TMPDIR, and Android has no `/tmp`. The code points TMPDIR at the app's private `code_cache` (`private_dir`):

```c
const char* tmp = g_libdir ? g_libdir : g_cache_dir;
mkdir_p(tmp);
setenv("TMPDIR", tmp, 1);
```

**This must be set for every app process** (see code comment: a forked app must not inherit zygote's TMPDIR). Do not move it to a run-once location. Diagnostics are in the `aotc-diag` tag, line `INIT TMPDIR=...`.

---

## Case 5: Add a Google-official guest library

1. Place the `.so` into `prebuilt/guest/lib64/arm64/`.
2. Confirm it is **not** in the `prebuilt/guest/system_libraries.txt` blacklist — system libs must go through HLE, not be recompiled.
3. `prebuilt/scripts/install.sh` filters by the blacklist before installing. Adding a guest lib does not require recompiling the engine, but re-run install when reinstalling.

---

## Case 6: Modifying build.prop has no effect

On Android-x86 boot, the ramdisk `default.prop` **overrides** `system/build.prop`'s `ro.dalvik.vm.native.bridge`. If only `build.prop` is set to `libaotc.so` while the ramdisk still has `libnb.so`, the system loads the old bridge.

`scripts/install.sh` (from ~line 77) handles the build.prop side; **the ramdisk side must be modified separately during ROM integration**, writing `libaotc.so` in both places. Verify:

```bash
getprop ro.dalvik.vm.native.bridge   # must return libaotc.so
```

---

## Verification after modification

```bash
# 1. Static logic check
python3 scripts/verify_logic.py        # expect 13/13

# 2. Rebuild (~7 min)
bash scripts/build.sh
md5sum out/libaotc.so                  # confirm artifact updated

# 3. On-device verification (root, no ADB needed)
#    copy dir to /sdcard/aotc-ng/ → su -c 'sh scripts/install.sh' → reboot
su -c 'sh /sdcard/aotc-ng/scripts/verify.sh'   # return logs
logcat -s aotc-diag aotc-jni aotc-fatal
```

`aotc-diag [LOAD] OK` with empty `aotc-fatal` indicates success.

---

## Summary

Modify only `engine/src/android/` and run `build.sh` after changes. Do not add fake-value stubs; they fail on real hardware.
