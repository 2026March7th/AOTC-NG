# ARM64 results on Android 16 QPR2 and 17

> Archived measurements of the earlier on-demand bridge. See [static translation results](STATIC-AOT.en.md) for this version.

[中文](ANDROID16-17.md) · English · [Packages](measurements/yingyongbao.tsv) · [Media and JNI](measurements/media-jni.tsv) · [Timings](measurements/timings-16-17.tsv)

**Summary**　Among 136 matched installations, 39 AOTC apps and 74 NDK Translation apps resumed in the same process after Home with no observed crash or ANR. The bridge remains experimental.

## Coverage

The [manifest](../tests/store/yingyongbao.tsv) contains 137 new Tencent store packages, distinct from the Android 11 sample. Each original APK contains only the arm64-v8a native library directory. The driver verifies SHA-256 and the installed ABI. Each package is assigned to one OS version. Edge ran separately with AOTC after two emulator disconnects during NDK controls. All 137 packages installed with AOTC. The paired comparison covers 136 of them.

The [main run](https://github.com/2026March7th/AOTC-NG/actions/runs/50596223502) and [download retries](https://github.com/2026March7th/AOTC-NG/actions/runs/50597657026) on 2026-12-20 used offline Docker containers, KVM, two virtual CPUs and SwiftShader. The host fetched the APKs. Each paired run used the stock translator followed by a verified bind mount of the candidate. Optional guest libraries were absent. The driver used no personal accounts, payments or permission grants. Retries retain the assigned image and version and replace only missing downloads. [Instructions](../tests/store/README.md)

| Bridge | Android | Planned | ABI | Foreground | Click | Privacy | Feature click | Resumed | Click and resume | Crash log | ANR |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| AOTC | 16 QPR2 | 69 | 69 | 38 | 29 | 28 | 2 | 17 | 10 | 43 | 1 |
| AOTC | 17 | 68 | 68 | 35 | 21 | 19 | 3 | 22 | 10 | 32 | 0 |
| AOTC | 16 + 17 | 137 | 137 | 73 | 50 | 47 | 5 | 39 | 20 | 75 | 1 |
| NDK Translation | 16 QPR2 | 68 | 68 | 60 | 40 | 38 | 5 | 41 | 23 | 6 | 3 |
| NDK Translation | 17 | 68 | 68 | 53 | 35 | 30 | 5 | 33 | 17 | 7 | 1 |
| NDK Translation | 16 + 17 | 136 | 136 | 113 | 75 | 68 | 10 | 74 | 40 | 13 | 4 |

- Columns count distinct packages and may overlap. Resume requires the same process after Home and relaunch, without a detected app crash or ANR. Subprocess crashes count. Background monitoring was brief.
- 107 AOTC packages logged a native load and 111 logged at least one compiled root before constructors. These are independent signals. Pinduoduo changed tabs after a category click but displayed a network error. Feature completion requires separate evidence.
- [Media and JNI tests](https://github.com/2026March7th/AOTC-NG/actions/runs/50596203826) and [retries](https://github.com/2026March7th/AOTC-NG/actions/runs/50597691883) are separate. Fanqie audio stopped in `libsscronet.so`. Bilibili reached Accept and then an ANR. No successful playback was confirmed. Streaming, sustained frame rate and power consumption remain untested.

## Engine

The [NDK r26d build](https://github.com/2026March7th/AOTC-NG/actions/runs/50595521581) passed 17 output checks, Clang analysis of 44 C files and ShellCheck. The distribution includes 101 file digests. The bridge SHA-256 is `2cd6eeebd41a9d769757ddd33e58ec3f94d3f5b2d2a71df08dbe612712710fbe`.

The [version matrix](https://github.com/2026March7th/AOTC-NG/actions/runs/50596182679), [Android 11 build probe](https://github.com/2026March7th/AOTC-NG/actions/runs/50595521581) and [container rechecks](https://github.com/2026March7th/AOTC-NG/actions/runs/50597381472) cover API 26 through 37. The APK invokes the bridge directly for constructors, relocation, JNI, CriticalNative arguments, bitmaps and NativeActivity. The final rechecks used per-launch markers after timestamp parsing and emulator display failures. Store tests covered 16 QPR2 and 17 only. Android 6 and 7 remain untested.

[ART registration](https://android.googlesource.com/platform/art/+/refs/heads/android16-qpr2-release/runtime/jni/jni_internal.cc#2788) may request a trampoline by pointer. NativeBridge v8 identifies guest code and preserves wrapped host methods. Among 122 apps with confirmed ABI in the [v3 run](https://github.com/2026March7th/AOTC-NG/actions/runs/50592019293) and the final run, crash logs fell from 105 to 66. Of 81 matched apps previously hitting `native_method != nullptr`, 0 repeated that assertion, 43 still logged a crash or ANR and 26 resumed stably. Input strategies changed between rounds, limiting causal comparisons.

The bridge translates a bounded set of statically discovered constructor and JNI roots before running constructors. It caches relocatable objects. Remaining functions and generated code still use runtime translation.

## Performance

For 33 pairs with two stable resumes, recorded first frames and an AOTC native load, the median per-package AOTC to NDK first-frame time ratio was 0.973. Requiring clicks on both leaves 17 pairs at 0.989. This comparison excludes failures.

Each integer smoothing test checks 12 outputs and takes the median of the last ten durations in milliseconds. Missing or duplicate series are omitted. Runner variability prevents a general estimate of native speed.

| Build and OS | x86-64 | NDK Translation | AOTC | Houdini |
|---|---:|---:|---:|---:|
| v8 main 16 | 1.982 | 13.429 | 5.847 | — |
| v8 main 17 | 22.715 | 6.979 | 8.239 | — |
| v8 media 16 | 9.461 | 8.731 | 16.617 | — |
| v8 media 17 | — | 18.460 | 15.339 | — |
| [v3 control 17](https://github.com/2026March7th/AOTC-NG/actions/runs/50592885446) | 1.649 | 10.062 | 5.618 | 4.374 |

The [Houdini control](https://github.com/YHYxxc/vendor_intel_proprietary_houdini/commit/95e26fc3b261e480761c5e3994467131cef0e2f4) failed to initialize on Android 16. The valid Android 17 comparison used the earlier v3 build. Further use stopped after a commercial license notice appeared in the logs. The distribution excludes Houdini.
