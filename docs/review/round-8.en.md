# Round 8 · Upstream review, code pages and two Android releases

[中文](round-8.md) · [Review ledger](ledger.tsv) · [Test protocol](../../tests/store/README.md)

## Upstream review

The range from `428f6b5` through `fc6c05c` contains 23 commits including three merges. This review covers their changes and related paths. The ledger tracks separately which lines have been reviewed for the current version of each file.

| Commits | Findings |
|---|---|
| `f09d476` `8813e1f` | Reviewed the 64-bit `strtoimax` and `strtoumax` mappings, end pointers and ledger entries. |
| `d733a61` `b7aaef6` `01fa815` | Reviewed store consent, secure windows and inventory. Fixed a fixture inheriting store settings and broken historical references. |
| `d2ada20` `930568f` | Reviewed GLES copies, view cache, FORTIFY and account queries. Followed up on coordinate overflow and shared image layouts. |
| `395f733` `85c382f` | #6 was merged. Checked propagation of required job failures. |
| `24b7b7b` `0a07df5` `ab9b4d9` `1f1d8ec` `c0ad71c` | #7 was merged. Checked the CPU stub, object digests across runs and the package count. |
| `b209f45` `37bdb42` | #8 was closed. Both patches matched changes included in #9, covering VM callbacks without a JNI shorty. |
| `a5d199d` `a8f329f` | Reviewed guest library handles and rewritten ELF pages. Reproduced a lost entry on repeated RX and undefined behavior on empty untracking. |
| `e15367c` `aa4b37a` `f38743f` `d7701ab` `fc6c05c` | #9 was merged. Checked dependency registration order and the descriptor, offset and loader path for stored x86-64 APK helpers. |

A fixture blocked the [first online run](https://github.com/2026March7th/AOTC-NG/actions/runs/53240608443) before any app test. The isolated assertion runs under both configurations. [Upstream checks passed](https://github.com/YHYxxc/AOTC-NG/actions/runs/53243757126). Of 77 unreachable review references, 76 matched identical paths and blobs in ancestors. The [remaining entry](unverified-history.tsv) is excluded from coverage. An edit invalidates the old line ranges for that file.

## Code pages

[Before the fix](https://github.com/2026March7th/AOTC-NG/actions/runs/53241453008), reasserting RX on a prepared `libanswer.so` triggered `NO_CODE` under `load-only` on Android 17. UBSan also caught pointer arithmetic on a null table. [After the fix](https://github.com/2026March7th/AOTC-NG/actions/runs/53241752423), hybrid preserves AOT entries only for unreplaced immutable ELF text covering the entire range without tracked rewrites. Page splits reserve space first. The lifecycle test covers 257 pages, splitting, removal and repeated operations. Static mode keeps runtime tracking off.

## 120 apps on two releases

The [full run](https://github.com/2026March7th/AOTC-NG/actions/runs/53244172988) used C in hybrid mode with preparation and profiling. Each of 34 isolated x86-64 AVD shards used four virtual CPUs and public web access. Each pinned YingYongBao app had one assignment per release. All shards used one driver revision. Later PDF process checks did not change these results.

[240 results](../measurements/daily-d07253b.tsv) · [Actions](../measurements/actions-d07253b.tsv) · [Pinned manifest](../../tests/store/daily120.tsv)

| Observation | 16 QPR2 | 17 | Both |
|---|---:|---:|---:|
| Foreground | 95 | 96 | 95 |
| ARM64 dispatch | 102 | 106 | 102 |
| Same-process recovery without crash or ANR | 68 | 66 | 60 |
| Recovery and ARM64 execution | 66 | 64 | 58 |
| Any tap including dialogs | 65 | 71 | 64 |
| Feature tap | 14 | 13 | 12 |
| At least 2% pixel change after feature tap and ARM64 recovery | 10 | 9 | 7 |
| Full defined navigation route and ARM64 recovery | 3 | 4 | 2 |
| Crash recorded | 15 | 14 | 14 |
| ANR recorded | 12 | 11 | 9 |

Each denominator is 120. Rows overlap. Native code can run before the UI appears. Pixel changes alone do not verify playback or editing. The calligraphy filter passed on both images. Fanqie Listening passed play, pause, resume and background audio on 16 QPR2 with 18,893 ms of media progress. Recovery failed on 17. Bilibili recovered on both images but only completed the tab route on 16 QPR2. Video playback was not verified. WPS registered taps on both images. Saving was not tested. Keep and Top Widgets had ANRs on both. Edge was unavailable on 16 QPR2 and had an ANR on 17.

All 13 incomplete assignments remain in the denominator. Fanqie Reader, ECOVACS HOME, Zhaoliangji and the note-taking app `com.newskyer.draw` could not be fetched on either image. Kugou lacked process evidence on both. On 16 QPR2 Edge was unavailable, QQ Music lacked logs and Youdao Translator failed installation. No alternate versions or targeted trials were substituted.

### Round 4 comparison

Round 4 (`27df6ec`) included its own retries. Round 8 had no retries. Matching complete records by system and version leaves 112 apps on 16 QPR2 and 115 on 17. On 16 QPR2 ARM64 recoveries increased from 57 to 66, crashes fell from 21 to 15 and ANRs fell from 14 to 12. On 17 ARM64 recoveries dropped from 67 to 64, crashes fell from 19 to 14 and ANRs increased from 7 to 11. Hosts and drivers also changed, limiting causal attribution.

```sh
m=docs/measurements
python3 tests/store/interactions.py "$m/daily-d07253b.tsv" "$m/actions-d07253b.tsv"
```

The 12-app screens on each release, [upstream](../measurements/round-8-screen-upstream.tsv) and [A](../measurements/round-8-screen-a.tsv), preserve their [upstream actions](../measurements/round-8-screen-upstream-actions.tsv) and [A actions](../measurements/round-8-screen-a-actions.tsv). ARM64 recoveries were 4 and 2 on 16 QPR2 and 5 each on 17. These screens include additional PDF steps and stay separate from the 240 assignments.

## Reading regressions

[KOReader](../measurements/round-8-reader.tsv) passed document opening, page turns, back navigation, menu operations and background recovery on C. Nine frames matched on each release. The runs recorded 12,711,720 and 12,741,721 AOT dispatches respectively, with zero JIT dispatches or fills.

[All 32 Xiaobai PDF attempts](../measurements/round-8-pdf.tsv) include the earlier driver and an unavailable download. Version 5.13.0 displays a fixed document. The expected sequence is 1, 2, 3, 2, 2 after resuming, 3, then the bookshelf. AOTC requires additional ARM64 dispatches in the same process. Stock controls require the system bridge, its mapping in the app and the APK digest. There are no AOTC counters for NDK.

- [Three builds](https://github.com/2026March7th/AOTC-NG/actions/runs/53243439871) ran twice each on two-core 16 QPR2. Upstream, A and B together had three OpenCV empty-image crashes and three frame mismatches.
- The [first controls](https://github.com/2026March7th/AOTC-NG/actions/runs/53244435104) and [matched framework restart](https://github.com/2026March7th/AOTC-NG/actions/runs/53245018846) preserve early exits. A child can retain the reader's process name. For a changed PID list the original PID must still own all matching activities, each additional PID must be its direct child, and the repeated PID query must agree. Missing focus, replaced processes and incomplete evidence still stop the test.
- [Final eight controls](https://github.com/2026March7th/AOTC-NG/actions/runs/53245810553) used the same driver with one trial per configuration. AOTC completed 3/4, NDK 1/4. Both had a `cvtColor` failure on `!_src.empty()`. On two-core 16 QPR2, the NDK first page differed from the expected frame by only 263 pixels, maximum channel difference one. It still failed. Results vary across runs, so these observations cannot establish a cause or a ranking.

| Android | Cores | AOTC C | Stock NDK Translation |
|---|---:|---|---|
| 16 QPR2 | 2 | Page 1 crash | Page 1 mismatch |
| 16 QPR2 | 4 | Pass | Page 2 mismatch |
| 17 | 2 | Pass | Pass |
| 17 | 4 | Pass | Page 1 crash |

## Hybrid cache and graphics

| Label | Source and prebuilt | Bridge SHA-256 prefix | Evidence |
|---|---|---|---|
| Upstream | `fc6c05c` | `28fccf0992aa` | [12 apps](https://github.com/2026March7th/AOTC-NG/actions/runs/53241171417) |
| A | `d819652` | `66161f86cfba` | [Same apps](https://github.com/2026March7th/AOTC-NG/actions/runs/53242351515) |
| B | `b0caf0c` | `31fad3520ad4` | [Cache build](https://github.com/2026March7th/AOTC-NG/actions/runs/53242830441) |
| C | `d07253b` | `9590d1c88223` | [Candidate build](https://github.com/2026March7th/AOTC-NG/actions/runs/53243568061) |

A, B and C passed the Android 11, 16 QPR2 and 17 APK probes and the KOReader regression on both recent releases. All 103 package entries were checked. Only the bridge and checksum list changed. C validates GLES destination ranges, clips source endpoints in 64 bits and uses a shared read/write layout for transfers within one image. See the Vulkan [copy](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdCopyImage.html) and [blit](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdBlitImage.html) requirements. Tests cover integer limits and 208 clipping comparisons against individual pixels. Actual GPU output still needs verification.

B and C start with 1,024 dynamic entries and grow on full arena replacement up to 4,096. Active callers and thread links retain older arenas. The direct link table grows from 128 to 1,024 slots, about 28 KiB extra per x86-64 thread using dynamic links. Writable-page hits still validate each instruction. Dynamic calls still count as JIT.

### Paired APK microbenchmarks

Each comparison uses a single temporary x86-64 host per Android version, randomizes the initial order and reverses it for the second pair. Each run keeps all 14 rounds. The steady-state median uses 24 samples after two warmups per run. The cold median uses just the two first rounds. A 1,536-instruction ARM64 fixture on writable executable pages has 24 entries of 64 instructions each and checks each result. For 21,504 dispatches per run, A generated 21,504 entries and B and C each generated 2,560.

| Android | Pair | First pass ms, A → candidate | Reuse ms, A → candidate | Steady 96-word µs, A → candidate |
|---|---|---:|---:|---:|
| 16 QPR2 | A/B | 129.26 → 179.66 | 41.576 → 0.134 | 4.833 → 3.159 |
| 17 | A/B | 77.07 → 278.86 | 45.546 → 0.168 | 3.548 → 4.596 |
| 16 QPR2 | A/C | 89.65 → 128.99 | 54.093 → 0.132 | 2.681 → 4.239 |
| 17 | A/C | 84.28 → 334.11 | 43.434 → 0.128 | 2.420 → 2.565 |

The larger working set benefits from reuse. First passes slowed down and some small working sets regressed. The first pass measures initial dynamic execution, excluding app installation and startup. From A to C, static calling-thread CPU time went from 3.924 to 3.914 ns on 16 QPR2 and 2.262 to 2.268 ns on 17. Wall time changed from 7.615 to 5.641 ns and from 2.360 to 3.988 ns respectively. Each static or cross-boundary sample uses two million calls. The no-regression criterion remains unmet. These numbers cannot predict application speed.

The [initial run](https://github.com/2026March7th/AOTC-NG/actions/runs/53243428000) and [recheck](https://github.com/2026March7th/AOTC-NG/actions/runs/53244479972) each preserve 784 measurements and 32 object records. Each of the four objects had consistent digests within its comparison.

```sh
python3 tests/store/call_bench.py docs/measurements/round-8-ab.tsv --long --reuse
python3 tests/store/call_bench.py docs/measurements/round-8-ac.tsv --long --reuse
```

[A/B objects](../measurements/round-8-ab-objects.tsv) · [A/C objects](../measurements/round-8-ac-objects.tsv)

## Separate CPU detection experiment, excluded from main

One Keep ANR stack sampled host feature detection in `snx_x64_available`. Initial compiler output stopped after four warning lines. Failed core compiles now retain the full diagnostics. [D](https://github.com/2026March7th/AOTC-NG/commit/f2372cada60884d08317841c51073225b51814a0) caches capabilities per compiler thread and CPU while reading the live ABI and disable masks on every call. [Build and device tests](https://github.com/2026March7th/AOTC-NG/actions/runs/53246127467) used bridge prefix `bf81a226a108`.

[Paired C/D measurements](https://github.com/2026March7th/AOTC-NG/actions/runs/53246833904) used the same 14-round protocol. [Raw times](../measurements/round-8-cd.tsv) and [object digests](../measurements/round-8-cd-objects.tsv) show first-pass times for 1,536 instructions falling from 211.37 and 216.69 ms to 49.24 and 50.43 ms on 16 QPR2 and 17 respectively. Reuse took longer, from 0.137 and 0.200 ms to 0.145 and 0.229 ms.

[Two targeted apps](https://github.com/2026March7th/AOTC-NG/actions/runs/53246845195) ran once per configuration on separate hosts. The [eight records](../measurements/round-8-hot.tsv) show Top Widgets going from ANRs on both images to recovery on both, with no verified feature control. Keep still had ANRs on both images. D lacks full coverage. These results stay outside the main matrix and cannot isolate a single cause.

## Acceptance limits

The [four-way run](https://github.com/2026March7th/AOTC-NG/actions/runs/53246041051) is separate. Initialization, outputs, clocks and missing samples for native, AOTC, NDK Translation and Houdini all need verification before ranking. These tests do not establish near-native performance, complete compatibility or overall leadership.
