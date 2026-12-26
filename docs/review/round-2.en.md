# Second two-image regression

[中文](round-2.md) · [Methods and replay](../../tests/store/README.md) · [Reviewed lines](ledger.tsv)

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
