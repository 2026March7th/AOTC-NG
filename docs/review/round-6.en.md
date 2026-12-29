# Round 6 · ART diagnostics, startup stalls and PDF preview

[中文](round-6.md) · [Review index](README.en.md)

Work started on `c02118d` and incorporated PR #3 at `989face` before integration. This round targeted the affected paths. The 120-package manifest and prior measurements remain unchanged.

## Bilibili 9.24.0

[Individual attempts](../measurements/round-6-bili.tsv) use the pinned Tencent Store ARM64 APK, signed out. Each run ID points to [the validation fork](https://github.com/2026March7th/AOTC-NG/actions). Attempts 1 and 2 are successive clean installs in one AVD. The stock NDK run precedes the bridge mount. Both Google APIs x86-64 images (36.1 and 37.0) used public network access and ordinary privacy prompts. AOTC preparation and profiling were enabled unless noted.

1. The [first trace](https://github.com/2026March7th/AOTC-NG/actions/runs/52404688122) identified a request from `libbili_core.so` for the current thread, both options false. A [second trace](https://github.com/2026March7th/AOTC-NG/actions/runs/52407042455) matched the exact platform `std::cerr` data symbol. Reports used to lose host offsets on this form of `NO_CODE`. The new `platform_misses` field contains only library names and offsets. The historical `bridge_errors` column stays compatible.
2. [ART's API](https://android.googlesource.com/platform/art/+/refs/heads/main/runtime/thread.h#386) requires shared mutator access. Its [implementation](https://android.googlesource.com/platform/art/+/refs/heads/main/runtime/thread.cc#2387) preserves pending exceptions and returns a thread ordering value. The adapter verifies the VM image, exact symbol, current receiver and standard stream. It obtains managed frames through JNI and writes them to stderr. It never hands ART a guest C++ object. Other streams, cross-thread inspection, lock dumps and suspension checks remain unsupported. Formatting can differ from ART. The process leader approximates ART's high-priority thread. Custom C++ stream buffers are outside this path.
3. A [real JVM test](https://github.com/2026March7th/AOTC-NG/actions/runs/52410473641) checks two 65-level calls and pending exception identity. A [diagnostic build](https://github.com/2026March7th/AOTC-NG/actions/runs/52409859730) collected 43 frames on 16 QPR2. The first candidate `4db95c1` completed five stack requests across [four launches on two cores](https://github.com/2026March7th/AOTC-NG/actions/runs/52410742295). No fatal miss at this entry recurred. All four launches had ANRs.
4. The main thread waited in `DefaultGripper.trigger`. Three worker dumps show library loads waiting for a Java Runtime lock held by `thread_ad` in `Runtime.nativeLoad`. The same thread began loading `libmsaoaidsec.so`. [One trace](https://github.com/2026March7th/AOTC-NG/actions/runs/52413116679) counted at least 268,435,456 bridge calls within about 17 seconds of the stack dump. Several windows showed repeated `sigismember64` calls. The total covers all exported calls.
5. On [four virtual CPUs](https://github.com/2026March7th/AOTC-NG/actions/runs/52413461092), AOTC recovered in the same process without a crash or ANR on 3/4 launches. Stock NDK Translation recovered on 1/2, compared with 0/2 on two cores. The small sample, fixed order, live content and varying host load preclude causal or speed claims. Android 17 frames showed a transient translation prompt disappearing before a tap labelled `Settings`, exposing a video card. A later frame showed buffering. Neither settings nor playback was verified.

## Thread signal masks and startup stalls

[Signal counters](https://github.com/2026March7th/AOTC-NG/actions/runs/52415111121) recorded 134,217,728 membership queries on one Android 17 worker, with no invalid parameters. The last interval covered signals 1–63 with no positive result. This prompted a mask inheritance check. The cause of the ANR remains open. The 16 QPR2 download timed out (curl 28). Another [AVD run](https://github.com/2026March7th/AOTC-NG/actions/runs/52412074261) failed before either shard produced an app record. The Bilibili table includes actual launches only.

Previously the first guest entry on an Android host thread treated an unspecified mask as an explicitly empty mask. Now it queries the host in the first case and preserves guest pthread inheritance in the second. A fresh native worker blocks SIGWINCH. A critical JNI trampoline checks the guest mask, clears it and starts a guest child. The worker checks its own mask after return. [Before the fix](https://github.com/2026March7th/AOTC-NG/actions/runs/52415471686), the API 36.1 load-only probe failed. [85039f3](https://github.com/2026March7th/AOTC-NG/actions/runs/52415530556) passed the Android 11, 16 QPR2 and 17 probes and packaging. The NativeBridge interface, translation modes and JIT policy are unchanged.

| Bilibili on 85039f3 | 16 QPR2 recovered | 17 recovered | ANRs |
|---|---:|---:|---:|
| 2 cores, profiling, original taps | 0/2 | 1/2 | 3/4 |
| [2 cores, no profiling, tab checks](https://github.com/2026March7th/AOTC-NG/actions/runs/52417451110) | 0/2 | 0/2 | 4/4 |
| [4 cores, profiling, tab checks](https://github.com/2026March7th/AOTC-NG/actions/runs/52417226336) | 1/2 | 2/2 | 1/4 |

All three ANRs in the first row showed `DefaultGripper.trigger`. Two had no observed ART dump. During one `libignet.so` load a static cache hit still took 3,556.8 ms for 804,352 entries. The `libjnirtk.so` lookup failure also occurred on a successful recovery. Separate object loading, relocation and publication timings are still needed. The unprofiled runs lack dispatch counts. Tap scripts differ across rows.

A [UI inspection](https://github.com/2026March7th/AOTC-NG/actions/runs/52415853303) with no feature taps identified stable controls. The new route checks both English titles, accessibility containers, selection states and focus on the pinned home screen. Both four-core Android 17 installs confirmed Trending. One also confirmed For You and same-process recovery. The other return remained unverified. One 16 QPR2 run stopped at a birthday prompt. The final explicit birthday guard was replayed on 19 hierarchy snapshots with just one eligible home screen. No birthdays, account or payment controls were entered. A separate preparation experiment follows.

### Paired preparation experiment

[Two clean installs per image](https://github.com/2026March7th/AOTC-NG/actions/runs/52418139030) used four cores and profiling, reversing order between images. The experimental recipe appended `imagepipeline nirvana apkpatch ijksdl ijkffext ijkplayer chronos`. App logic and loading were unchanged. Times below are in milliseconds. Cold launch excludes preparation. Build time sums work across processes and can differ from foreground latency.

| Image and order | Recipe | Preparation | Cold launch | Live static builds | Build time | Outcome |
|---|---|---:|---:|---:|---:|---|
| 16 QPR2 first | Extended | 27,810 | 4,672 | 0 | 0 | Both tab transitions and recovery |
| 16 QPR2 second | Original | 14,996 | 2,678 | 5 | 5,648.541 | Recovered, birthday prompt |
| 17 first | Original | 25,791 | 3,128 | 5 | 6,854.744 | Recovered, birthday prompt |
| 17 second | Extended | 20,332 | 3,117 | 0 | 0 | ANR |

The extended recipe built 36 objects up front instead of 30. Cold launch and recovery showed no consistent benefit. The default recipe stays unchanged. Each combination ran once with different content, durations and process counts.

Filtering the TSV by the final `bridge_sha256` below yields 16 attempts across these configurations. All eight attempts per image reached foreground. Three on 16 QPR2 and four on 17 have both `arm64=True` and `recovered=True`. The remaining nine had ANRs. No crashes were recorded. Of 12 installations with the new flow, one per system had both `tab_roundtrip=True` and same-process recovery. Playback remains unverified. These are repeated attempts at one app. The 120-app results are unchanged. A dash denotes unavailable, inapplicable or no matching record. Log counts reflect only captured events.

## Xiaobai PDF Reader 5.13.0

[Individual records](../measurements/round-6-pdf.tsv) include exploratory steps, controls, unavailable downloads and failures. An external storage URI initially failed a permission check. The new offline sender grants this package temporary read access to a single three-page PDF. The driver declines cloud reflow and opens the original page preview under crop settings. At 720×1280 and density 280 it hashes RGB bytes in the rectangle (158,130)–(562,748) with SHA-256. Passing requires pages 1, 2, 3, 2, background, resume on 2, then 3 and return to the shelf, process continuity, increased ARM64 dispatches and no recorded faults. This leaves full reader mode, search, editing and saving untested.

| Run | 16 QPR2 | 17 |
|---|---|---|
| [First strict check](https://github.com/2026March7th/AOTC-NG/actions/runs/52412430153) | Pass, +474,572 | Download timeout |
| [Workflow](https://github.com/2026March7th/AOTC-NG/actions/runs/52413374174) | OpenCV crash | Pass, +465,016 |
| [Two-core control](https://github.com/2026March7th/AOTC-NG/actions/runs/52414694144) | OpenCV crash | Pass, +466,801 |
| [Four-core control](https://github.com/2026March7th/AOTC-NG/actions/runs/52415808260) | Pass, +483,134 | Pass, +469,003 |
| 85039f3, two cores | Pass, +474,732 | Pass, +466,461 |
| 85039f3, four cores | Gray first page, hash mismatch | Pass, +469,089 |
| [85039f3, four cores, longer observation](https://github.com/2026March7th/AOTC-NG/actions/runs/52418537563) | Pass, +467,914 | Pass, +480,408 |
| [Upstream repeat, 85039f3, two cores](https://github.com/YHYxxc/AOTC-NG/actions/runs/52419844308) | OpenCV crash | Pass, +465,405 |

The longer observation experiment sampled the shelf five times at two-second intervals before crop settings, allowing more time for previews while keeping identical pixel assertions. Thumbnails were stable across both images and every preview matched on the first sample. This does not explain the gray page. The default waits remain unchanged. The final build passed 4/6 standard runs (1/3 on 16 QPR2 and 3/3 on 17) plus 2/2 with extended observation. The upstream 16 QPR2 run lost focus on the first page. A worker threw the exception below, followed by `GUEST_ABORT at libc++_shared.so+0xa24dc` and SIGABRT. The offset identifies the abort site. The origin of the empty image remains unknown.

Counts are dispatch increments in the AOTC process during preview, including background work. The first four rows used `4db95c1`. On the two-core 16 QPR2 control, both a stock NDK Translation restart and AOTC hit OpenCV 4.12.0 `color.cpp:199 !_src.empty() in function 'cvtColor'`. The Android 17 stock restart matched six images. Both four-core stock restarts missed the first page. The initial stock run left the app. Restart conditions differ and stock has no AOTC counters, so a translator contribution remains possible. Only `verified_aotc=True` identifies a full AOTC preview pass. The earlier `feature-observed` status describes generic UI changes. An `X` marks an unmatched page.

To reproduce, select `document` in the [compatibility workflow](../../.github/workflows/compatibility.yml) on the default isolated image pair. The upstream repeat set `online=true` and `offline_dialogs=true` to allow ordinary privacy prompts. Failed captures are retained in the artifacts. Downloaded apps and online content stay out of the repository. For KOReader select `koreader`. Both revisions on both images matched nine frames of an offline 240-line file, including forward and backward paging, the menu, resume and paging after resume. Both JIT dispatch and fill counts were zero. See [4db95c1](../measurements/reader-4db95c1.tsv) and [85039f3](../measurements/reader-85039f3.tsv).

## Integration and review

The complete prebuilt contains 103 files. All 102 manifest digests were recomputed. The final `libaotc.so` SHA-256 is `ea93c841115fe5fe3fa5b210ca230adfc991c6ac271876687b2425984779e3c3`. Only this binary and its digest changed in the prebuilt. All 86 store and five review script tests passed. All six [upstream checks](https://github.com/YHYxxc/AOTC-NG/actions/runs/52419758555) passed on `e9831d8`. The 21 ledger entries cover 20 source files and 3,087 current lines. Review coverage by exact Git blob moved from 12,728/37,481 to 13,069/38,175 (34.23%). Neither the full 120-app corpus nor Houdini and native performance comparisons were rerun.
