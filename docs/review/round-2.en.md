# Second two-image regression

[中文](round-2.md) · [Methods and replay](../../tests/store/README.md) · [Reviewed lines](ledger.tsv)

## Hybrid runtime at 98cd331

The [build and probes](https://github.com/2026March7th/AOTC-NG/actions/runs/51981296564) passed on both images. The full package has 103 files. The SHA-256 of `libaotc.so` is `9e12f8d1d547b4cab11b1ad2bbe3f1715dcbc4e975f0c09e03b2d3ae4fe050a7`. The [matched call benchmark](../HYBRID.en.md) is separate.

| [Assignments](../measurements/daily-98cd331.tsv) | Foreground | Same process resumed | Resumed with ARM64 dispatch | Crash | ANR | Missing APK | Install failed | Missing log or PID |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 16 QPR2 | 83 | 51 | 49 | 20 | 18 | 13 | 5 | 2 |
| 17 | 95 | 66 | 64 | 24 | 11 | 3 | 0 | 1 |

The [first 240 assignments](https://github.com/2026March7th/AOTC-NG/actions/runs/51982713415) include 24 incomplete cases. Forty-eight apps resumed on both images. Fanqie Changting passed playback checks only on 16 QPR2. Bilibili had an ANR on 16 QPR2 and a missing APK on 17. The separate [KOReader regression](https://github.com/2026March7th/AOTC-NG/actions/runs/51984693580) passed [page, menu and resume checks](../measurements/reader-98cd331.tsv) on both.

The comparison with `986dc07` excludes pairs missing a package, install, log or PID in either build. Crashes and ANRs remain included. In 99 comparable cases on 16 QPR2, resumes rose from 33 to 50, crashes fell from 47 to 20 and ANRs rose from 12 to 18. In 115 cases on 17, resumes rose from 39 to 65, crashes fell from 51 to 24 and ANRs rose from 9 to 11. The earlier 48 reads of `0xc` involved 47 app/OS pairs. Of these, 44 had data, all used anonymous dispatch and 30 resumed. The [new fault table](../measurements/faults-98cd331.tsv) contains only its header. Missing cases and other crashes remain unresolved.

Anonymous dispatch was observed in 38 and 46 cases respectively. Static shares were 99.639% and 97.819% among readable profiles. The v4 denominator includes anonymous code, unlike v3. On 17, `com.tencent.tmgp.supercell.hayday` alone accounted for 25,375,242 dynamic dispatches.

### 98cd331 retries and matched controls

[Retries](https://github.com/2026March7th/AOTC-NG/actions/runs/51985746999) covered only [24 assignments](../measurements/retry-98cd331.tsv) without a verified download, installation, log or process ID. The original table is unchanged. Filling these gaps gives 96 foreground launches on each image. QPR2 recorded 61 recoveries, 23 crashes and 18 ANRs. Android 17 recorded 66 recoveries, 24 crashes and 12 ANRs, including Bilibili. Two packages and one process ID are still missing per image. All 47 previous fault cases recorded anonymous dispatch, 32 recovered and none produced another matching `0xc` tombstone.

[Intel comparisons](https://github.com/2026March7th/AOTC-NG/actions/runs/51984253720) randomized the four modes on each host with separate boots. The [nine workloads](../measurements/workloads-98cd331-matched.tsv) retain all 864 samples. Each ratio uses the median wall time of samples 3–12 per workload and the geometric mean across workloads. Below 1 means less time for AOTC.

| Image | AOTC / native | AOTC / NDK Translation | AOTC / Houdini |
| --- | ---: | ---: | ---: |
| 16 QPR2 | 1.2565 | 0.4884 | 0.5979 |
| 17 | 1.5812 | 0.7416 | 1.2613 |

Only 17/24 [three-way app comparisons](../measurements/paired-98cd331-matched.tsv) matched. All three recovered 2/6 on QPR2. On 17, AOTC recovered 5/11 and each control recovered 6/11. The other seven cases lack downloads, successful installs or logs. Preparation differs across translators. These observations do not establish a lead in app responsiveness or functionality.

## Follow-up on 986dc07

### Matched rerun

The jobs checked for an Intel host before downloading apps. Use [16 QPR2 shard 0](https://github.com/2026March7th/AOTC-NG/actions/runs/51975729730) and [17 shard 1](https://github.com/2026March7th/AOTC-NG/actions/runs/51975111806). Shard 0 of the latter run stopped at preflight. Each OS used a single host and image, shuffled modes and reset emulator data between modes.

| OS | Time / native | Time / NDK Translation | Time / Houdini | Matched apps | AOTC resumed | NDK resumed | Houdini resumed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 16 QPR2 | 0.8557 | 0.4481 | 0.9838 | 6/12 | 1 | 3 | 3 |
| 17 | 1.3208 | 0.7193 | 0.8682 | 10/12 | 4 | 5 | 5 |

The [nine microbenchmarks](../measurements/workloads-986dc07-matched.tsv) used 12 runs per case. Ratios are geometric means of individual median wall-time ratios after two warmups. Lower is faster. Several cases took over 10% longer than the faster comparison translator. The [app table](../measurements/paired-986dc07-matched.tsv) retains all 72 assignments. Eight groups lack a package, successful install or log. Resume requires the original process in the foreground without a crash or ANR. Core features require separate evidence.

### Full corpus and initial comparisons

The [build and package](https://github.com/2026March7th/AOTC-NG/actions/runs/51969180871) passed ARM64 probes on both systems. The bridge now handles path limits and stat-free walks without comparators or changes to the working directory. The x86-64 loader formats relocation keys only for GOT and potential stub references while keeping symbol resolution and validation.

| [Full run](../measurements/daily-986dc07.tsv) | Foreground | Resumed | Resumed with ARM64 dispatch | Crash | ANR | Unavailable |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 16 QPR2 | 87 | 40 | 38 | 55 | 12 | 1 |
| 17 | 84 | 40 | 38 | 52 | 9 | 2 |

Of [120 assignments per image](https://github.com/2026March7th/AOTC-NG/actions/runs/51970655419), 36 packages resumed on both. All 19 preparation lists built on both systems. Static dispatch shares were 99.592% and 99.693%. [Reads at 0xc](../measurements/faults-986dc07.tsv) still affected 26 apps across 48 reports. The [focused trial](../measurements/followup-986dc07.tsv) passed com.xs.fm with advances of 17876 and 12460 ms. Both full runs recorded zero progress. CapCut China and Bilibili still failed resume.

- The [matched cache comparison](../measurements/cache-986dc07.tsv) isolated key generation. Object sizes stayed the same. Using the method below, warm time ratios were 0.9145 and 0.8523. Single cold trials measured 1.1263 and 0.9687, showing no consistent gain.
- [KOReader on 17](https://github.com/2026March7th/AOTC-NG/actions/runs/51970702476) opened the guide and failed the document assertion. [Direct retries](../measurements/reader-986dc07.tsv) passed on both. The driver recognizes the pinned guide and retains all PID and page checks. A [separate guide test](../measurements/reader-guide-94765b0.tsv) used an [experimental build](https://github.com/2026March7th/AOTC-NG/actions/runs/51972777077) and [explicitly opened the chapter from the guide](https://github.com/2026March7th/AOTC-NG/actions/runs/51973939881) on both images.
- The [four-way probes](https://github.com/2026March7th/AOTC-NG/actions/runs/51970747757) measured elapsed time ratios of 1.7800, 0.3721 and 1.0061 against native, NDK Translation and Houdini on 16 QPR2. Houdini failed to initialize on 17 with `0x00010002`. A strict replay of the [partial timings](../measurements/workloads-986dc07.tsv) should fail.
- In the [12-app pilot](https://github.com/2026March7th/AOTC-NG/actions/runs/51972188167), only seven app and image combinations out of [72 translator assignments](../measurements/paired-986dc07.tsv) had matched hosts, packages, complete probes and usable logs for all three translators. AOTC resumed two, NDK Translation three and Houdini four. The other 17 combinations had initialization, installation, device or evidence failures. This sample cannot establish an overall ranking.

## Earlier builds

Each run assigned the same [120 pinned Tencent MyApp APKs](../../tests/store/daily120.tsv) to both x86-64 emulators. The report checks APK and bridge hashes and keeps missing downloads in the denominator.

| Engine | Android | Foreground | Resumed | Resumed with ARM64 dispatch | Crash | ANR | Unavailable |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| [117188e](round-1.en.md) | 16 QPR2 | 87 | 41 | 39 | 52 | 16 | 0 |
| 117188e | 17 | 88 | 41 | 39 | 53 | 11 | 0 |
| [6ab92a4](../measurements/daily-6ab92a4.tsv) | 16 QPR2 | 86 | 37 | 35 | 53 | 16 | 3 |
| 6ab92a4 | 17 | 85 | 40 | 38 | 54 | 9 | 5 |
| [be06192](../measurements/daily-be06192.tsv) | 16 QPR2 | 87 | 38 | 36 | 53 | 11 | 2 |
| be06192 | 17 | 87 | 44 | 40 | 52 | 9 | 2 |

Resume requires the same process to return from the background without a crash or ANR. The two failures can overlap. The number of apps resuming on both images went from 37 to 35 then 36. Network conditions, interactions and timing varied between the [first](https://github.com/2026March7th/AOTC-NG/actions/runs/51926415893) and [second](https://github.com/2026March7th/AOTC-NG/actions/runs/51933391370) runs. Overall compatibility gains remain unproven. Weighted static dispatch shares on be06192 were 99.636% and 99.606%, excluding direct calls.

## Function checks and failures

- [KOReader](https://github.com/2026March7th/AOTC-NG/actions/runs/51933081851) runs separately. Both systems opened the document, moved forward and back, opened the menu, resumed and turned another page. All [18 screen hashes](../measurements/reader-be06192.tsv) matched with zero fallback dispatches. This covers the pinned APK and document.
- In the full be06192 run, com.xs.fm reported position gains of 0 and 7212 ms. A [follow-up](../measurements/followup-be06192.tsv) checked media button ownership and recorded 7796 and 0 ms. Playback, active audio, positive progress, pause, restart, background play and resume must all pass in one launch. Google Translate failed the fixed query.
- Across [nine apps on both images](../measurements/fork-hooks.tsv), guest aborts fell from six to zero and resumes rose from three to nine. Thread exit, nested callbacks and fork error handling changed together. Creating a child process remains unsupported.
- [First](../measurements/faults-6ab92a4.tsv) and [second](../measurements/faults-be06192.tsv) runs yielded 51 and 53 reports of a read at `0xc`. The latter involved 27 apps. The last successful load on the same PID and TID was `libmsaoaidsec.so`. The association alone cannot identify each faulting instruction. Anonymous code execution remains disabled.
- Bilibili and Edge had ANRs on both images. Bilibili main thread samples show coroutine waits, including a push service on Android 17. WPS crashed on both. Tencent Video and QQ Music failed resume. Three additional preparation lists came from a later seven-app trial.

## Builds and timings

[Build and device probes](https://github.com/2026March7th/AOTC-NG/actions/runs/51932243576) cover ELF loading, floating point, wide characters, threads and JNI. The prebuilt has 102 hashed files plus a manifest. [HLE counts](../measurements/hle-be06192.tsv) measure linked names only. The product configuration has a GNU Make fixture. A full ROM build and boot are pending.

The [cache comparison](../measurements/cache-be06192.tsv) alternated 65a32c7 and be06192 on the same host for selected libraries of cn.missevan, com.xs.fm and tv.danmaku.bili. Each had one cold build, two warm-ups and ten timed reads. The geometric mean size ratio was 0.865. Median warm time ratios averaged geometrically were 0.7276 and 0.6816. These tests never launched the apps. A separate [ELF string table experiment](../measurements/cache-elf-trial.tsv) measured 1.0021 and 0.9886 and was dropped.

The [four-way comparison](https://github.com/2026March7th/AOTC-NG/actions/runs/51933004457) shuffled modes on the same host and image with identical inputs. Each task used the median of ten measurements after two warm-ups. These are geometric means of [nine elapsed time ratios](../measurements/workloads-be06192.tsv). Lower is faster for AOTC.

| Android | AOTC / native | AOTC / NDK Translation | AOTC / Houdini |
| --- | ---: | ---: | ---: |
| 16 QPR2 | 1.6655 | 0.5988 | 0.9591 |
| 17 | 1.0667 | 0.5047 | 0.8641 |

Integer and floating-point tasks remain slower on 16 QPR2. The results miss the targets of a 10% lead on both systems and 95% of native throughput. Graphics, user action latency and a full application comparison across all three translators remain outstanding.
