# Android 11 results for the previous bridge

See [Android 16 QPR2 and 17](ANDROID16-17.en.md) for the current build.

[中文](RESULTS.md) · English · [Per-package records](measurements/arena.tsv) · [Reproduction](../tests/store/README.md)

On 2026-12-20, 16 shards used independent offline Docker containers and Android 11 Google APIs x86-64 emulators with KVM, two virtual CPUs and SwiftShader. Each shard tested matching native x86-64 builds where available, stock NDK Translation, then AOTC. The driver installed and removed one app at a time. It checked pinned APK hashes, the sole native ABI and the installed `primaryCpuAbi`. APKs retained their original signatures. The optional guest directory was absent and the ROM was unchanged.

The [NDK r26d build](https://github.com/2026March7th/AOTC-NG/actions/runs/50587376457) passed 17 output checks and the cold and warm APK probes. Clang analyzed all 44 C files in this repository. Neither Clang's analyzer nor ShellCheck reported warnings. The archive includes the rebuilt bridge, existing guest binaries and device scripts, with 101 manifest entries. [All 21 containers](measurements/mounted-bridges.tsv) mounted bridge SHA-256 `f262415980e71b0abfe05e698bf2292cd482980e007adb69cca4e9f2580d32be`.

## Store packages

The [main run](https://github.com/2026March7th/AOTC-NG/actions/runs/50588244184) listed 175 F-Droid and two Tencent store packages. Several games share the same Flutter engine and publisher. Each package counts once per mode. Follow-ups, KOReader, mpv and custom probes are separate.

| Mode | Verified ABI | Input | Click | Stable after input | Stable after click | Stable with frame time | Stable with visual change | Crash log |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| AOTC-NG | 176 | 152 | 123 | 147 | 118 | 128 | 99 | 16 |
| NDK Translation | 176 | 60 | 40 | 56 | 37 | 56 | 39 | 110 |
| Native x86-64 | 25 | 25 | 20 | 24 | 19 | 24 | 15 | 0 |

- Clicks include 119 named controls and four known canvas locations. A further 29 inputs were gestures. Stable means the same process remained in the foreground with screenshots before and after input and no detected app crash or ANR. A splash screen, animation or error dialog can meet these conditions.
- Among the 118 stable clicks, 100 had a successful ARM64 library load, 87 also had a first-frame time and 78 met all those criteria with a visible change. Screens without load evidence may run only Java or Kotlin. The driver sent Back 95 times. In 52 stable cases the screen matched the initial view within the idle threshold.
- All 23 available feature assertions passed. Qalculate! displayed a new result of 15 after `7+8=`. In 22 games, the screen changed, the start control disappeared and the level 1 label was visible. Binary Puzzle also showed 0 in the previously blank top-left cell and a move count of 1. These checks cover specific actions only.

## Follow-ups and known failures

- Bilibili 9.24.0 timed out during download in the main run. In the [seven-package retest](measurements/focus.tsv) on Android 11 it reached the guest prompt in 2.649 seconds. The policy link opened a blank web page. Back restored the prompt. No consent was given and video playback was unverified. The [Android 14 check](measurements/api34.tsv) also reached the prompt and returned after the click, with a first frame in 3.032 seconds.
- The [deduplicated list](measurements/coverage.tsv) fills only the missing Bilibili row from the [seven-package run](https://github.com/2026March7th/AOTC-NG/actions/runs/50589050647). Across 177 ARM64 apps, 153 received input and 148 stayed stable. Of 124 clicked apps, 119 stayed stable, 101 of those had ARM64 load evidence and 88 also had frame times. Of these, 79 showed a clear visual change. The separate [Tencent store retry](measurements/qq-retry.tsv) is excluded from those counts. In the [retry run](https://github.com/2026March7th/AOTC-NG/actions/runs/50589422509), Bilibili reached the prompt again in 2.981 seconds and returned after the click. Fanqie Changting stayed up after a scroll on the stock bridge and crashed on AOTC.
- [Three runs by package](measurements/rechecks.tsv) cover the [first candidate](https://github.com/2026March7th/AOTC-NG/actions/runs/50584822180), [intermediate candidate](https://github.com/2026March7th/AOTC-NG/actions/runs/50587087388) and main test. Across all three, 146 apps stayed stable and 15 had crash logs each time. The builds and input scripts changed between runs.

- Fanqie Changting 6.8.6.32 displayed a frame in 2.400 seconds on Android 11, then hit `GUEST_BRK` at `libsscronet.so+0x31f8ac`. Android 14 logged `NO_CODE` at address `0x4000`. Listening was unverified.
- Yadaw and Renamite reported a Java exception retrieving the Application instance. Sokobang still accessed a missing `gethostbyaddr_r`. Local Material Notes called missing `getmntent_r` and `pthread_atfork`. Other failures include invalid branch targets, missing framework APIs and native dependencies.
- A privacy link in `de.uwrplan.app` opened Chrome. A permission dialog took foreground in `io.gitlab.derjosef.jigsaw`. Both fell outside the stable count. Two protected windows were reported separately. Screen capture failed for LibreCrate. Crash logs alone cannot identify which component caused a failure.

## Reading and media

- KOReader v2026.07.1 exhausted the code arena during an [earlier run](https://github.com/2026March7th/AOTC-NG/actions/runs/50584822180). After the fix, the same process opened a 15-page document, went from page 1 to page 2, returned and opened the menu. Both page 1 screenshots had the same SHA-256. No ANR was detected. Repeated code rewrites may still increase memory use over longer sessions.
- mpv loaded ARM64 `libmpv.so`, paused a local WAV at 12 seconds and reached 26 seconds after resuming. Just Player and NekoVideo advanced through a local MP4, paused and resumed. Only Just Player logged an ARM64 `libffmpegJNI.so` load. phiola stayed stopped at position zero on AOTC. [Playback states](measurements/arena-playback.tsv)

## Performance

The [four-way run](measurements/fourway.tsv) and [raw timing data](measurements/arena-timings.tsv) use a scalar integer kernel compiled for both ABIs from the same C source at `-O2` with auto-vectorization disabled. The kernel applies 40 five-point smoothing passes to a 256 × 256 image. All 12 checksums matched. The medians exclude the first two calls. The [pinned Houdini package and matching linker](https://github.com/natsumerinchan/libhoudini-package/tree/4ff59840c8734603e3ebe525a6d2947bde6fef4e) were used only in a disposable emulator and are not distributed here.

| Mode | Median CPU time | Time / native | Binary Puzzle first frame | Restart after force-stop |
| --- | ---: | ---: | ---: | ---: |
| Native x86-64 | 1.6478 ms | 1.000× | 0.986 s | 0.679 s |
| Houdini | 2.6777 ms | 1.625× | 1.310 s | 1.188 s |
| AOTC-NG | 5.8034 ms | 3.522× | 9.691 s | 2.111 s |
| NDK Translation | 7.3263 ms | 4.446× | SIGILL | — |

Two independent runners gave CPU time ratios of 1.82 and 1.29 relative to native, with substantial runner variability. Across the store sample, first-frame comparisons require matching versions, two stable runs, both frame times and a recorded AOTC load. The median per-package AOTC time ratio was 1.73 against NDK Translation (27 packages) and 6.54 against native (13 packages). The two subsets differ.

### Sensitivity of the pairing rule

The 1.73 and 6.54 above are medians over a filtered subset, and the filter decides the result. The table recomputes them from the same [per-package records](measurements/arena.tsv) and changes one condition only: whether an AOTC load record is required.

| Rule | Against NDK Translation | Against native x86-64 |
| --- | ---: | ---: |
| Both stable, both frame times, AOTC load recorded | 1.764 (27 packages) | 6.538 (13 packages) |
| Both stable, both frame times, no load record required | 1.015 (51 packages) | 4.623 (18 packages) |

Without the load-record condition the ratio against NDK Translation returns to 1.015, so on the paired samples AOTC and the system bridge show no difference in first-frame time. The 1.73 figure follows from requiring that AOTC actually loaded an ARM64 library. It is not a conclusion about all paired samples.

The paired subsets are sensitive to a few outliers. The 27 ratios run from 0.673 to 4.700 and split into two groups: 12 below 1.2, one at 1.69, and the remaining 14 between 1.73 and 4.70. Dropping the three slowest lowers the median from 1.764 to 1.431. Dropping the five slowest lowers it to 1.171. The two subsets share only two packages (Qalculate! and Lotus) and cannot corroborate each other.

This matches the 0.973 and 0.989 in the [Android 16 and 17 runs](ANDROID16-17.en.md), where the same limitation is already noted: these are first-frame times of surviving samples only. The Android 11 data carries the same restriction.

The median first-frame ratio against the [previous release](https://github.com/YHYxxc/AOTC-NG/blob/0f319d6c6b05451c4fdf0232ed1d5f3691c23ddb/docs/RESULTS.en.md) was 0.644 across 82 stable matched packages with load and frame evidence. Runner conditions and interaction scripts changed, so the difference cannot be attributed entirely to the engine. On-demand compilation and rendering contribute to cold starts. Sustained frame rates, power use, login, online streaming and ARM32 compatibility were not tested.
