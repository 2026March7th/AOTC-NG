# Source guide

[中文](HOW-TO-EDIT.md) · English · [Build](BUILD.en.md) · [Results](RESULTS.en.md)

Edit `engine/src/android/` in this repository. Use a separate ScarletNX build tree. `scripts/build.sh` overwrites matching bridge sources there and checks each copy byte for byte.

## Trace a failure

| Symptom | Start here | Check |
| --- | --- | --- |
| Bridge missing | `nativebridge/aotc.c` | `NativeBridgeItf` v8, boot properties, selected ABI and cache ownership |
| Missing library | `bridge/linker.c` | Explicit paths, stored APK entries and bare names. App libraries precede `/system/lib64/aotc/guest` |
| Wrong JNI argument or return | `bridge/jni.c`, `nativebridge/trampoline.c` and `aotc_stub.S` | ART signatures, integer and floating registers, stack arguments and per-thread `JNIEnv` |
| Window or input failure | `bridge/activity.c`, `graphics.h` and `hle.c` | libandroid windows, EGL/GLES prototypes and callback adapters |
| Incorrect file or timer behavior | `bridge/hle_posix.c` and `hle_libc.c` | Open flags, file length, per-thread errno and Android API level |
| Slow first run or missing code | `bridge/bridge.c` and `fault.c` | Executable ranges, first compilation, dispatch hits and signal logs |

`system_libraries` in `hle.c` selects bare library names handled by the bridge. Keep `prebuilt/guest/system_libraries.txt` in sync. Direct `svc` uses x8 and x0–x5 with the guest kernel. Unsupported calls return raw `-ENOSYS`. Some missing imports return zero, which can allow execution to continue with incorrect results.

The pinned `scripts/recompiler.patch` changes a build copy of ScarletNX. The Android x86-64 loader shares one code arena across modules. The bridge publishes only descriptor entries and caches relocatable objects as `.x64.objs`. At load time the linker gathers up to 128 roots from relocated constructors, JNI exports and NativeActivity. Each read-only executable segment receives deduplicated hints before constructors run. The budget is about 16,384 reachable instructions per segment, subject to function boundaries. Uncovered code is translated on first use. If an object cannot be loaded into the arena, the bridge tries linking and loading a separate module. It keeps the two cache formats separate.

The compiler bounds VM-generated traces to 4 KiB pages. When a whole region loses execute permission, the bridge withdraws its entries. On reactivation it checks the source bytes of each unit and republishes only unchanged units. A partial remap retires overlapping units. Old machine code stays mapped for threads still executing it, so repeated rewrites can increase memory use.

`scripts/graphics_api.py` generates `gfx_abi.inc` from NDK headers. Check parameters and return types when adding graphics calls, especially callbacks, varargs and spilled arguments. Never return a host function pointer as an ARM64 entry point.

## Reproduce and verify

1. Record the system image, package name and version, APK digest, bridge digest and actions. Compare the same app version on clean images.
2. Use `adb shell dumpsys package PACKAGE` to check `primaryCpuAbi` and `adb logcat -s aotc-diag aotc-jni aotc-fatal AndroidRuntime DEBUG` to find the first failure. `[LOAD] OK` records one successful library load.
3. Reduce the failure to a regression in `engine/src/android/tests/apk/` where possible. Add a failing assertion, rebuild and repeat the original steps in the app. Keep user data, store APKs and signing keys out of Git.
4. Match the SHA-256 of `out/libaotc.so` to the binary under test. Update `prebuilt/`, digests and results. List unverified paths separately.
