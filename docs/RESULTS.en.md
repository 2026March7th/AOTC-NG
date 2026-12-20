# ARM64 app results

[中文](RESULTS.md) · English · [Per-package data](measurements/store.tsv) · [Reproduce](../tests/store/README.md)

Tested 2026-12-20 on Android 11 Google APIs x86-64 AVDs with KVM, two virtual CPUs and SwiftShader inside offline Docker containers. Each shard used a separate emulator. The native and stock runs preceded a temporary bind mount of the same bridge binary and a framework restart. The ROM and optional guest directory were left untouched.

The [NDK r26d build](https://github.com/2026March7th/AOTC-NG/actions/runs/50577946733) passed 17 output checks and the JNI and NativeActivity probe on an emulator. The SHA-256 of `libaotc.so` is `7ba9a6a1980ff0853ee622d58becefcccdd500e5255f502357f97024a1a993bd`. Clang analyzed 44 C files. Neither Clang analysis nor ShellCheck reported findings in this revision. ARM32 execution was outside this run.

## Store sample

The [matrix](https://github.com/2026March7th/AOTC-NG/actions/runs/50578628700) selected 136 F-Droid packages and two Tencent App Store packages. The sample includes multiple Flutter games from one series and cannot estimate market-wide compatibility. We kept the original APK signatures and checked file digests and the sole native ABI. Probes, KOReader and mpv are excluded from these counts.

| Mode | ABI checked | Input sent | Stable after input | Stable with first frame | Visible change | Crash log |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| AOTC-NG | 137 | 123 | 119 | 103 | 67 | 11 |
| Stock NDK Translation | 137 | 46 | 43 | 43 | 21 | 87 |
| Same-version native x86-64 | 25 | 25 | 24 | 24 | 16 | 0 |

These are the original 12 shards. The Bilibili download timed out and its retry is listed separately. Stability requires screenshots, the same foreground process and no detected package crash or ANR. It includes `observed` and `unchanged`. Two protected windows received accessible control input only and are marked `no-screenshot`. Of 119 stable AOTC cases, 100 logged a guest library load, 84 also had first-frame records, and 54 of those changed visibly. Sixteen stable cases lacked first-frame timing. A stalled splash screen can remain in front.

The [first run](https://github.com/2026March7th/AOTC-NG/actions/runs/50576800348) used the build with digest prefix `86223871`. It verified 138 ABIs, sent input to 120 apps, observed 117 stable cases, 55 visible changes and 12 crash logs. See [initial rows](measurements/initial.tsv) and [initial comparison](measurements/initial-comparison.tsv). The repeat allowed longer for rendering and matched more controls, so changes cannot be attributed solely to the engine.

The [Tencent package retry](https://github.com/2026March7th/AOTC-NG/actions/runs/50579880518) has [separate rows](measurements/retry.tsv). Bilibili 9.24.0 displayed its guest prompt in 3.444 s and 3.726 s. The privacy link opened a blank in-app web page on both bridges. We did not accept the agreement or verify playback. The [deduplicated results](measurements/combined.tsv) use retry group 0 solely to fill the missing Bilibili rows. This gives 138 ARM64 packages, 124 with input, 120 stable after input, 68 with visible changes and 11 with crash logs. Of the 120 stable cases, 101 logged an ARM64 library load.

The first frame of 番茄畅听 6.8.6.32 took 2.928 s in the matrix. Its `CronetInit` thread then hit `GUEST_BRK`. No listening or sign-in was completed.

Other failures included an invalid jump after Yadaw loaded `libyadaw.so`, a missing `libreactnative.so` in Readme and Java APIs absent on Android 11. Local Material Notes had a `SIGBUS` in the initial run. The signal did not recur in the repeat, but the splash screen persisted. Crash counts describe logs, without assigning fault to a particular bridge.

`observed` means the same process remained in front and the screen changed more than the idle threshold after input. Animation, offline errors and dialogs can all trigger it. `loaded` specifically records an AOTC library load. An app can display Java or Kotlin UI without loading guest code. Missing `cold_ms` values preserve launch timeouts. `display_ms` separately records Android's first-frame message when available.

## Feature checks

- [Reading and audio](https://github.com/2026March7th/AOTC-NG/actions/runs/50578671990) covered a 15-page text in KOReader v2026.07.1. The same process advanced to page 2, returned to page 1 and opened the menu. Both page 1 screenshots matched byte for byte. The earlier missing `grantpt` warning disappeared after the fix. Terminal plugin operations were untested. mpv 2026-09-17 loaded ARM64 `libmpv.so`, played a local WAV and paused at 12 seconds.
- The [media run](https://github.com/2026March7th/AOTC-NG/actions/runs/50578692332) used local test patterns and a sine wave. MP4 playback advanced, paused and resumed in Just Player and NekoVideo. Only Just Player logged loading ARM64 `libffmpegJNI.so`. This does not establish which decoder handled each frame. WAV playback in phiola stayed at zero on both bridges. See [playback states](measurements/playback.tsv).
- In the [same-emulator comparison](https://github.com/2026March7th/AOTC-NG/actions/runs/50578650319), Binary Puzzle 1.0.2 loaded `libflutter.so` and opened the level 1 board after a Play tap. AOTC took 19.352 s to first display and timed out on restart after force-stop. Houdini took 1.982 s to first display and native x86-64 took 1.451 s. Stock NDK Translation raised SIGILL. See the [comparison data](measurements/comparison.tsv).

## CPU timing

The same source for both ABIs ran 40 scalar five-point smoothing passes over a 256 × 256 grid. We used `-O2` with auto-vectorization disabled, checked all 12 checksums, dropped the first two calls and report the median of the remaining ten. The table uses one four-way run on the same emulator. See [individual samples](measurements/timings.tsv).

| Mode | Median time (ms) | Time vs native |
| --- | ---: | ---: |
| x86-64 | 3.6426 | 1.000× |
| Houdini | 3.7710 | 1.035× |
| AOTC-NG | 7.5463 | 2.072× |
| NDK Translation | 12.1140 | 3.326× |

Houdini 11.0.1b_z.38765.m came from a [pinned Android 11 package](https://github.com/natsumerinchan/libhoudini-package/tree/4ff59840c8734603e3ebe525a6d2947bde6fef4e). Initial attempts without the matching linker or dependency path crashed after initialization and yielded no timing data. The completed run used the matching ARM64 linker and libraries with `/system/lib64/arm64/nb` configured only inside the disposable emulator. Houdini is excluded from this repository.

Two additional runners measured AOTC at 2.32× and 1.91× their respective native times. Host load varies. For first display, we paired stable same-version apps with display timings on both sides and an AOTC library load. The median per-app ratio was 2.20× stock NDK Translation across 18 pairs and 9.71× native across 11 pairs. These small surviving samples differ by control.

Application launch also involves translation, module loading and rendering. These tests do not measure sustained frame rate, energy use, sign-in or online streaming. They do not establish universal compatibility or near-native performance.
