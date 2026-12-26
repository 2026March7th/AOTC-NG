# Source guide

[中文](HOW-TO-EDIT.md) · English · [Build](BUILD.en.md) · [Results](STATIC-AOT.en.md)

Edit `engine/src/android/` in this repository. Use a separate ScarletNX build tree. `scripts/build.sh` overwrites matching bridge sources there and checks each copy byte for byte.

## Trace a failure

| Symptom | Start here | Check |
| --- | --- | --- |
| Bridge missing | `nativebridge/aotc.c` | `NativeBridgeItf` v8, boot properties, selected ABI and cache ownership |
| Missing library | `bridge/linker.c` | Explicit paths, stored APK entries and bare names. App libraries precede `/system/lib64/aotc/guest` |
| A constructor fails only after another library loads | `bridge/linker.c` and `bridge/hle_dl.c` | Reverse the load order. Check the global group, `DT_NEEDED` tree and relocation targets. An unrelated `RTLD_LOCAL` export must stay out of scope. |
| Wrong JNI argument or return | `bridge/jni.c`, `nativebridge/trampoline.c` and `aotc_stub.S` | ART signatures, integer and floating registers, stack arguments and per-thread `JNIEnv` |
| Window or input failure | `bridge/activity.c`, `graphics.h` and `hle.c` | libandroid windows, EGL/GLES prototypes and callback adapters |
| Missing decoder or empty track | `bridge/hle_media.c` | Resolve synchronous methods at runtime. Format keys are pointer variables. Floating arguments live in vector registers. Callbacks and JNI methods need explicit adapters |
| Incorrect thread identity | `bridge/bridge.c` and `bridge/hle_thread.c` | Check [bionic ARM64 TLS slots](https://android.googlesource.com/platform/bionic/%2B/refs/heads/main/libc/platform/bionic/tls_defines.h). Slot 1 holds `pthread_t`. Use `pthread_gettid_np` for the kernel ID |
| Incorrect file or timer behavior | `bridge/hle_posix.c` and `hle_libc.c` | Open flags, file length, per-thread errno and Android API level |
| Slow first run or missing code | `bridge/bridge.c` and `fault.c` | Executable ranges, first compilation, dispatch hits and signal logs |

`system_libraries` in `hle.c` selects bare library names handled by the bridge. Keep `prebuilt/guest/system_libraries.txt` in sync. Direct `svc` uses x8 and x0–x5 with the guest kernel. Unsupported calls return raw `-ENOSYS`. Some missing imports return zero, which can allow execution to continue with incorrect results.

## Mixed-ABI JNI

ART may request a separate x86-64 JNI helper for an ARM64 app. `nativebridge/aotc.c` checks ownership, write permissions and the ELF header of explicitly requested regular files under `/data/` in app processes. It passes the validated file descriptor to [android_dlopen_ext](https://developer.android.com/ndk/reference/group/libdl) with platform access checks in place. Native handles use their own symbol lookup and reference counts. Preparation does not run native helpers. Guest `DT_NEEDED` and `dlopen` still use the guest linker. 32-bit x86 ELF files remain unsupported.

`JNI_GetCreatedJavaVMs` returns a guest invocation table. When guest code obtains a host pointer through process data, `platform_entry` accepts only verified entries with existing adapters. Other host addresses take the guest instruction-fetch fault path and cannot trigger ARM64 compilation.

## Static compilation and object reuse

The linker gathers relocated pointers, constructors, dynamic symbols and common `.eh_frame_hdr` entries. The bridge deduplicates them per executable segment and calls `snx_recompile_ranges`. IRELATIVE resolvers run after publication. `scripts/recompiler.patch` and `scripts/codegen.patch` apply only to build copies. `bridge/static_module.inc` checks the object store before function discovery.

`bridge/static_blocks.inc` uses the discovery bitmap to complete uncovered nonzero runs in groups of up to 256 instructions. It adds entry points at branch and range boundaries. Earlier read-only segments supply switch data and participate in the object cache key. Link-relative branch candidates are hints. The guest register still determines the actual destination. Executable segments can also contain constants, so entry counts do not measure instruction coverage.

| `AOTC_MODE` | Missing object | Guest execution |
| --- | --- | --- |
| `hybrid` (default) | Compile the segment at library load | Yes, including recovery and private anonymous code |
| `static` | Compile the segment at library load | Yes, without recovery |
| `prepare` | Compile and save, fail on write errors | No |
| `load-only` | Reject the load | Prepared objects only |

On a dispatch miss, `recover_entry` in `bridge.c` rechecks the slot under the compiler lock. Only aligned targets inside immutable ELF text with a ready static module qualify. `aotc_recover` analyzes one function in a window of at most 64 KiB. Atomic publication only fills empty slots. Recovered entries live in process memory, stay out of the static object store and retire with the mapping. A failed static build still fails the load.

The separate `aotc_dynamic_stats` interface counts anonymous code. `aotc_fallback_count()` counts successful ELF recoveries in the process. `[JIT] fills` logs the first eight and subsequent powers of two. Store results sum per-process maxima in `reported_jit_fills`. This is a lower bound. It cannot measure the share of time spent in generated code.

Set the mode and `AOTC_CACHE` before bridge initialization. Use a fresh process for each mode. The private `android-aot/` directory stores objects keyed by backend version, architecture features, code addresses, bytes and entry sets. Load order and address changes can cause misses. Never share the object directory across UIDs. Normal Android installation does not invoke the helper automatically.

`[AOT] ready/roots` counts discovered entry points only. `entries` counts dispatch entries. `builds` and `hits` are cumulative backend calls and object hits for one process. `NO_CODE` identifies a missing target. Only `hybrid` grants guest execution on private anonymous memory allocated through the bridge. Host data pages stay non-executable. See [mapping lifetime](HYBRID.en.md). Guest network requests use the Android application UID. `AOTC_OFFLINE=1` restricts only selected socket and resolver calls. Use container network isolation when required.

`scripts/graphics_api.py` generates `gfx_abi.inc` from NDK headers. Check parameters and return types when adding graphics calls, especially callbacks, varargs and spilled arguments. Never return a host function pointer as an ARM64 entry point.

## Reproduce and verify

1. Record the system image, package name and version, APK digest, bridge digest and actions. Compare the same app version on clean images.
2. Use `adb shell dumpsys package PACKAGE` to check `primaryCpuAbi` and `adb logcat -s aotc-diag aotc-jni aotc-fatal AndroidRuntime DEBUG` to find the first failure. `[LOAD] OK` records one successful library load.
3. Reduce the failure to a regression in `engine/src/android/tests/apk/` where possible. Add a failing assertion, rebuild and repeat the original steps in the app. Keep user data, store APKs and signing keys out of Git.
4. Match the SHA-256 of `out/libaotc.so` to the binary under test. Update `prebuilt/`, digests and results. List unverified paths separately.
