# First two-image regression

[中文](round-1.md) · [Review ledger](README.en.md) · [Method](../../tests/store/README.md)

**Experimental.** [Engine 117188e](https://github.com/YHYxxc/AOTC-NG/tree/117188e695970c42d0775da81007c11b132a6331/engine/src/android) resumed 41 apps on each image. Only 37 resumed on both. Core features in all 120 apps remain unverified. The evidence does not establish near-native performance or an overall lead over Houdini or NDK Translation.

## Same 120 store packages

The [pinned corpus](../../tests/store/daily120.tsv) identifies exact Tencent APKs by version, source and digest. The [original run](https://github.com/2026March7th/AOTC-NG/actions/runs/50638656236) assigned one image per app. Both later runs used disposable Google APIs x86-64 emulators with public DNS and web access, ordinary privacy prompts, per-process diagnostics and precompilation of selected startup libraries. Each included 240 assignments. APK digests, ABI and loaded bridge digests matched. First, compare only the original image for each app.

| Version | Foreground | Resumed | Resumed with visual change | Crash | ANR |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original | 84 | 39 | 5 | 50 | 16 |
| [10ad332](../measurements/daily-10ad332.tsv) | 88 | 41 | 6 | 51 | 14 |
| [117188e](../measurements/daily-117188e.tsv) | 88 | 41 | 5 | 53 | 15 |

Every row has 120 assignments. Resumption requires the same process after Home and no observed crash or ANR. Both failure flags can apply. A tap can be a privacy choice. Changes can reflect animation, advertising or a failed request. Neither full run confirmed playback. Separate tests follow below. Environment, service responses, load order, driver and preparation lists varied, limiting causal conclusions.

| Build and image | Foreground | Resumed | Resumed with ARM64 dispatch | Crash | ANR | Visual change and resume |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| [10ad332](https://github.com/2026March7th/AOTC-NG/actions/runs/50655535071) · 16 QPR2 | 88 | 40 | 38 | 52 | 16 | 7 |
| 10ad332 · 17 | 88 | 44 | 41 | 52 | 13 | 6 |
| [117188e](https://github.com/2026March7th/AOTC-NG/actions/runs/50658835931) · 16 QPR2 | 87 | 41 | 39 | 52 | 16 | 5 |
| 117188e · 17 | 88 | 41 | 39 | 53 | 11 | 5 |

Each image recorded guest dispatch in 109 apps and taps in 66. Static shares of counted dispatches were 99.103% and 99.077%. Direct calls are excluded. One package, `cn.ledongli.ldl`, accounted for 87.38% of JIT dispatches across both systems. This metric cannot measure performance or functional coverage.

## Changes and limitations

- The [build and probes](https://github.com/2026March7th/AOTC-NG/actions/runs/50657998215) passed on Android 11, 16 QPR2 and 17. Checks include APK loading, JNI, NativeActivity, reuse and bounded recovery. Changes address entry publication, reflected signatures, floating-point ABI, stream position, truncated APS2, TLS failure and object placement across load orders.
- Preparation improved from 24/30 to 30/30. Comparing the 24 common successes, runtime static builds fell from 382 to 246, hits rose from 452 to 784 and preparation time rose from 601.8 to 624.7 seconds. Accumulated runtime compilation fell from 377.3 to 246.4 seconds, while object loading rose from 65.1 to 214.3 seconds. These process totals can overlap and cannot establish a launch speedup.
- The [first matrix](../measurements/faults-10ad332.tsv) recorded 48 reads at 0xc in 25 apps, the [second](../measurements/faults-117188e.tsv) 47 in 24. The last successful load on the matching PID and TID was `libmsaoaidsec.so`. [Instruction attribution](README.en.md) confirmed three static cases. [Two more traces](https://github.com/2026March7th/AOTC-NG/actions/runs/50654794077) lacked a recognizable ELF header and explicit sealing event. Changing allocation alone led to `NO_CODE`. That experiment was excluded. JIT remains restricted to already translated read-only ELF text.
- In 13 of 27 ANRs, main-thread samples contained `Runtime.nativeLoad` or `loadLibrary0`. A sample shows where a thread was observed. Bilibili timed out on input on 16 QPR2 and reached `Thread::DumpJavaStack` at `libart.so+0x94afd0` on 17. Implementing the stream and ART locking contract is still open. WPS crashed and Edge hung on both. Tencent Video lost focus and QQ Music crashed on 17.
- With the original assignments, `com.dragon.read` and `com.tencent.tmgp.hcr2` gained resumption over 10ad332, while `com.autonavi.minimap` and `com.tencent.news` lost it. The intersection across both systems fell from 39 to 37. Recheck these changes first.

## Targeted tests

[KOReader v2026.07.1](https://github.com/2026March7th/AOTC-NG/actions/runs/50659398008) used the official ARM64 build outside the 120. With a 240-line document, both images matched [all 18 frame checks](../measurements/reader-117188e.tsv) through pages 1 → 2 → 3 → 2 → 1, menu, Home, resume, close menu and another page turn. No crash or ANR was observed. Static dispatches were 12,656,464 and 12,693,142 with zero fills. [An earlier false alarm](https://github.com/2026March7th/AOTC-NG/actions/runs/50658784980) was isolated to the minute digits. The menu comparison now excludes just the clock and battery region. This result covers only the pinned document and configuration.

[Targeted metrics](../measurements/targeted-117188e.tsv) are kept separate. Original failures remain in the matrix.

- The launch screen of `cn.ledongli.ldl` was loading libraries. [Preparing 14 libraries](https://github.com/2026March7th/AOTC-NG/actions/runs/50659890540) gave two clean resumptions. A [same-host reinstall comparison](https://github.com/2026March7th/AOTC-NG/actions/runs/50660969642) reversed the order on 17. On 16 QPR2, runtime builds fell from 24 to 0 and display time from 4,316 to 2,635 ms. Both runs still had ANRs. The prepared main thread waited at `SharedPreferencesImpl.awaitLoadedLocked`. On 17 both resumed, runtime builds fell from 29 to 4 and display time rose from 1,224 to 1,579 ms. Preparation cost 8,720 and 5,485 ms respectively. This list stays experimental.
- In the [four-app follow-up](https://github.com/2026March7th/AOTC-NG/actions/runs/50660426789), Baidu Input went from 12 runtime builds to 12 hits and zero builds per image. Both resumed. Preparation cost 4,650 and 2,845 ms. It is now the 16th optional startup list. The full run used 15. Tencent Maps still had ANRs, Aliyun Drive still crashed and Bodian Music hung or lost focus.
- [The first media follow-up](https://github.com/2026March7th/AOTC-NG/actions/runs/50659239460) did not reach the player. After matching a second play icon and the optional interest sheet, [Android 17](https://github.com/2026March7th/AOTC-NG/actions/runs/50660714129) showed playback, pause, resume, a playing background session and active audio under the same UID for `com.xs.fm`. The main thread waited for a `TTVideoEngine` lock while a worker was loading player libraries. An ANR still disqualified this run.

The [expanded player test](https://github.com/2026March7th/AOTC-NG/actions/runs/50661579863) raised the number of top-level libraries for `com.xs.fm` from 15 to 32. Preparation took 42.1 and 33.4 seconds. Both images made 29 runtime static builds and resumed without an observed crash or ANR. On 16 QPR2 all three media snapshots remained paused at position zero. On 17 the driver did not reach a play control. Playback and stability from separate runs cannot form a pass. `f3e23f7` adds only this revised list and Baidu Input to optional preparation. The full matrix predates these two changes.

## Four-way compute comparisons

The [workloads](../../tests/store/workloads.c) cover smoothing, integer, double precision, 128-bit vectors, memory, zlib, μ-law decoding, threads and JNI. Per system, one host ran the four modes in random order with clean emulator data. The first two of 12 runs warmed up each item. Take each median over the next ten, then the geometric mean of the nine elapsed time ratios. All deterministic results must agree. A ratio below one favors AOTC.

| Record | Image | AOTC / native | AOTC / NDK Translation | AOTC / Houdini |
| --- | --- | ---: | ---: | ---: |
| [10ad332](../measurements/workloads-10ad332.tsv) | 16 QPR2 | 1.0424 | 0.6348 | 0.6901 |
| [Runner](https://github.com/2026March7th/AOTC-NG/actions/runs/50654995597) | 17 | 1.0164 | 0.5249 | 0.7833 |
| [117188e](../measurements/workloads-117188e.tsv) | 16 QPR2 | 1.2851 | 0.9524 | 1.2703 |
| [Runner](https://github.com/2026March7th/AOTC-NG/actions/runs/50658811259) | 17 | 1.3564 | 0.8646 | 1.1609 |

Relative to native, this run reached about 77.8% and 73.7%. Calling-thread CPU ratios were 1.2433 and 1.2914, excluding child threads. Native smoothing on 16 QPR2 ranged from 23.24 to 191.74 ms. AOTC double precision on 17 ranged from 8.06 to 345.52 ms. Scheduler and host variability limit cross-run inference. Prioritize double precision, audio and thread costs.

[An intermediate build](https://github.com/2026March7th/AOTC-NG/actions/runs/50657543890) exposed a test Activity recreation that launched two workers sharing compression buffers. The run was excluded. The driver now starts a single worker per process. A [rerun](https://github.com/2026March7th/AOTC-NG/actions/runs/50659782602) yielded 0.9729, 0.6162 and 0.7455 on 17. On 16 QPR2 Houdini initialization failed, followed by a loader error reporting `EM_AARCH64` instead of `EM_X86_64`. Retain [the partial samples](../measurements/workloads-117188e-repeat.tsv) and do not rank both systems from this run.

An [independent 16 QPR2 retry](https://github.com/2026March7th/AOTC-NG/actions/runs/50661383487) reproduced Houdini initialization error `0x00010002`. The [324 samples for the other three modes](../measurements/workloads-117188e-retry16.tsv) stay separate. The underlying reason is unknown. Failed initialization confers no speed advantage to AOTC. The `suite.py --replay` checker should reject both incomplete tables.

## Reproduction and follow-up

The [inventory](inventory.tsv) counts 63 fully reviewed source files and two partially reviewed out of 127. That is 9,372 of 32,454 lines (28.88%). The [ledger](ledger.tsv) tracks content hashes. Deleted code, downloaded ScarletNX sources and opaque binaries receive no source credit. Editing a file invalidates its earlier credit.

1. Resolve the ART stack output contract and test callbacks and thread lifetime. Identify image and permission transitions behind the 0xc failures before changing policies. Unverified anonymous code remains excluded.
2. Measure linking, compilation, object loading and waits separately. Correlate main and worker stacks by process. Check page-protection failures, reservations after failed loads, placeholder namespaces and `sigsetjmp` masks.
3. Review `long double` varargs, positional formats, synchronization, graphics and media. Add app-specific assertions. Four-way comparison of app cold and warm starts, rendering and interaction latency, three full dual-image functional passes, earlier systems and hardware validation remain open.

The [prebuilt tree](https://github.com/YHYxxc/AOTC-NG/tree/cabe0c02a8729fc27174a296fa1709d5f1c9050d/prebuilt) matches all 103 files in the [CI package](https://github.com/2026March7th/AOTC-NG/actions/runs/50657998215). SHA-256 for `libaotc.so` is `f66aad460cb2f916b20fb5bb5c05071655c8e9117840de8cbaece01eb038f5c7`. The original `prebuilt.zip` hashes to `b96a35fa92d4c0da6a89970f1d1cd119eb2574b1f9b176aa55b3a19beb3639c8`. Houdini ran only in the licensed temporary environment. Public tables omit user data, raw stacks and third-party translators. Temporary CI artifacts and logs may expire.
