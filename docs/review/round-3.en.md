# Round 3 · Writable code, anonymous JNI methods and app recovery

[中文](round-3.md) · [Runtime limits](../HYBRID.en.md) · [Previous round](round-2.en.md) · [Raw tables](../measurements/)

Runtime `5c85c50` ships in `78575e3`. ScarletNX static AOT remains the default first step. Anonymous code and JNI probes passed on two x86-64 AVDs. App recovery after retries fell on both images. Run numbers below refer to the [test fork](https://github.com/2026March7th/AOTC-NG/actions). The bridge SHA-256 is `494fa0ea07c5693c54fe007b9dd39b040b9e6021349b44d4603bbfb7e43bfa60`.

## Runtime and regression tests

- `cc6c69d` checks the current writable instruction under the mapping lock. `b2bdce0` batches up to 16 adjacent words on first use, with a separate entry and validation per word. Lookahead ends at a store, branch or other non-integer operation. Patching one instruction recompiles only that entry.
- `b2e0687` keeps 1,024 instruction entries and 128 links per thread. Unrelated data mappings preserve links. A fixed remap over executable memory revokes old links first. `5c85c50` routes anonymous method pointers through a checked JNI trampoline while the guest page is executable.
- [Build and device probes](https://github.com/2026March7th/AOTC-NG/actions/runs/51991109212) tested a standalone ARM64 library, APK loading, JNI_GetCreatedJavaVMs, JNI_OnLoad, explicit JNI_OnUnload, anonymous execution, a page crossing and an in-flight edit to the next instruction. Both images returned 41, 42 and 43 through one JNI callback. The short probe recorded 17 dynamic dispatches, nine translations, three changes and eight hits per device. Both `static` and `load-only` recorded zero dynamic execution. Each stress run recorded 674,592 dynamic dispatches, 1,357 translations and 13 changes. Host mapping tests include runs 51986843171 and 51989545838.
- Writable checks observe modifications on the next fetch. They do not intercept each store. A link is a thread-local entry cache on the dispatch path and retains checks. Arbitrary edits to executing static ELF blocks, shared aliases and unsynchronized concurrent changes remain outside coverage.

## Fixed set of 120 Tencent App Store APKs

[Initial run](../measurements/daily-5c85c50.tsv) 51992318529 assigned 120 APKs per image. [Retry](../measurements/retry-5c85c50.tsv) 51995402409 covered only the 14 missing downloads, installs or incomplete driver records. The first run remains available. Crashes and ANRs may overlap. Recovery requires a foreground launch, background transition and return to the same process without a crash or ANR. ARM recovery also requires the ARM64 ABI and a positive dispatch count. UI changes below require ARM recovery.

| Image and sample | Foreground | Recovered | ARM recovery | Tapped | UI changed | Crash | ANR | Missing |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 16 QPR2 initial | 92 | 56 | 54 | 66 | 4 | 24 | 14 | 9 |
| 17 initial | 95 | 62 | 60 | 71 | 8 | 24 | 9 | 5 |
| 16 QPR2 with retries | 97 | 60 | 58 | 70 | 5 | 25 | 14 | 2 |
| 17 with retries | 96 | 62 | 60 | 72 | 8 | 25 | 9 | 3 |

- Compared with `98cd331`, initial runs shared 99 / 114 usable assignments. Recovery changed from 50 to 49 and 65 to 62. Including retries on both builds yielded 117 common assignments per image. Recovery changed from 61 to 59 and 66 to 62, crashes from 23 to 25 and 24 to 25, ANRs from 18 to 14 and 12 to 9. Across the full set 54 apps recovered on both images, down from 58. Preparation lists, machines and network conditions can all vary.
- The AOT share of counted dispatches after retries was 98.307% / 98.818%. Anonymous link hits accounted for 99.544% / 99.406% of dynamic page dispatches. Both metrics exclude direct in-function transfers. All 47 previous `0xc` assignments recorded dynamic execution without a [matching tombstone](../measurements/faults-5c85c50.tsv). Only 31 recovered.
- Bilibili hit ANRs on both images. Fanqie listening lost focus on 16 QPR2 and reported zero position gain on 17. WPS passed taps and recovery only. Shuqi crashed freeing an invalid pointer on both. A UI change alone cannot establish successful playback or editing.
- [KOReader](../measurements/reader-5c85c50.tsv) 51992355018 separately opened a fixed 240-line document, paged forward and back, opened the menu, resumed, dismissed the menu and turned another page. Nine screen hashes per image matched. Static dispatches totaled 12,729,577 / 12,713,157 with zero fallback. [Earlier run](../measurements/reader-b2e0687.tsv) 51991053213 also passed. KOReader is outside the 120.
- Twelve-app checks on [cc6c69d](../measurements/followup-cc6c69d.tsv), [b2bdce0](../measurements/followup-b2bdce0.tsv) and [b2e0687](../measurements/followup-b2e0687.tsv) recovered 7 / 7, 7 / 7 and 5 / 8 respectively. The last check passed listening assertions with 8,242 / 16,874 ms of progress. The current full run did not reproduce that result.
- [Precompilation pairs](../measurements/prepare-b2bdce0.tsv) 51989117110 used 12 apps with earlier ANRs, two fresh installs per image and random preparation order. 22 of 24 preparations completed. Keeping both failures in the assigned group, ANRs dropped from 14 to 6, crashes increased from 3 to 4 and recoveries rose from 7 to 11. A calendar library requires a runtime download, so only its preparation entry was removed. [Repeat](../measurements/prepare-5c85c50.tsv) 51991810732 prepared both images. Only 16 QPR2 recovered.

## Call overhead

Each comparison with `98cd331` used the same host, emulator and ARM64 fixture per image. Each group had 14 rounds including two warmups. JIT denotes an anonymous function in hybrid mode. No standalone JIT engine was timed. Each iteration includes one indirect call and return. Code checks stayed enabled.

[Long run](../measurements/calls-long-5c85c50.tsv) 51992843722 reversed the initially randomized order for the second pair. Ordinary samples used two million iterations. Numbers are median wall nanoseconds per iteration.

| Path | 16 QPR2 reference → current | 17 reference → current |
|---|---:|---:|
| static | 4.098 → 5.591 | 2.653 → 4.342 |
| AOT → AOT | 4.019 → 3.235 | 1.888 → 1.708 |
| AOT → JIT | 10.896 → 9.041 | 8.204 → 7.952 |
| JIT → AOT | 2.815 → 3.067 | 1.967 → 1.903 |
| JIT → JIT | 11.596 → 9.349 | 8.845 → 8.004 |
| Writable 96-word sequence, steady | 14,144.564 → 2,705.343 | 10,277.682 → 2,652.635 |

Each writable round patched one middle addition, timed first use separately, then ran 500 calls. Median cold time fell from 146.436 / 197.362 ms to 16.024 / 11.558 ms. First use after a patch following warmup fell from 656.5 / 549.6 µs to 633.7 / 545.6 µs.

[A separate long run](../measurements/calls-cpu-5c85c50.tsv) 51995552124 also timed calling-thread CPU. Each of [four CLI static objects](../measurements/objects-5c85c50.tsv) produced identical hashes across eight observations. Static wall times changed from 7.121 to 7.731 and 5.508 to 3.430 ns, CPU times from 3.192 to 3.303 and 3.470 to 3.379 ns. Current AOT → JIT versus JIT → JIT CPU times were 9.296 vs 9.263 and 6.109 vs 6.122 ns. First use after a writable patch on 17 rose from 575.1 to 706.7 µs. Different hosts prevent pooling these runs. Static performance parity remains unproven.

The 50,000-iteration runs are [cc6c69d](../measurements/calls-cc6c69d.tsv), [b2bdce0](../measurements/calls-b2bdce0.tsv), [b2e0687](../measurements/calls-b2e0687.tsv) and [5c85c50](../measurements/calls-5c85c50.tsv). The first Android 17 log replayed 58 lines from the preceding phase. Only the identical segment with matching timestamps, PIDs and contents was deduplicated. Phase filtering starts with `d862cde`. The last short run measured static wall times of 3.632 → 3.119 and 3.196 → 16.580 ns.

## Same-host Intel comparisons

Each image and build used one Intel Xeon host. Four modes ran in shuffled order with fresh data partitions on that image. Tasks covered smoothing, integer, FP64, 128-bit vectors, memory, zlib, μ-law, threads and JNI. All 12 outputs per task were checked. Each task used the median of the ten samples after two warmups. Below are geometric means of nine AOTC / control time ratios. Smaller is better. CPU covers the calling thread only. Compare modes within a row.

| Build | Image and host | Wall / native | / NDK | / Houdini | CPU / native | / NDK | / Houdini |
|---|---|---:|---:|---:|---:|---:|---:|
| `b2e0687` | 16 QPR2 · 8573C | 0.8953 | 0.5164 | 0.7450 | 1.0491 | 0.6196 | 0.7497 |
| `b2e0687` | 17 · 6975P-C | 1.2945 | 0.7493 | 1.1683 | 1.2595 | 0.6500 | 0.9753 |
| `5c85c50` | 16 QPR2 · 6975P-C | 2.2529 | 0.7827 | 1.1474 | 1.4355 | 0.7241 | 1.0668 |
| `5c85c50` | 17 · 6973P-C | 1.1921 | 0.8945 | 1.4003 | 1.1967 | 0.6809 | 1.0519 |

- [Earlier data](../measurements/workloads-b2e0687-matched.tsv) 51991011090. [Current data](../measurements/workloads-5c85c50-matched.tsv) came from [16 QPR2](https://github.com/2026March7th/AOTC-NG/actions/runs/51992430337) and [17](https://github.com/2026March7th/AOTC-NG/actions/runs/51994035554). The original 17 shard stopped before downloads on a non-Intel host. Its replacement ran on Intel. Each build has 864 observations. The two image build IDs were 14574095 and 16571990. Both current images missed the native and Houdini targets. FP64 on 17 took 551.81% longer than the faster translator. The suite excludes full app startup, graphics frame rates and hardware energy.
- A separate 12-app subset produced 72 assignments across three translators. A match requires the same image, verified APK, complete probes and usable ARM64 installation and logs for all three. Crashes and ANRs remain outcomes. For [current data](../measurements/paired-5c85c50-matched.tsv), 16 QPR2 matched seven groups. AOTC, NDK Translation and Houdini recovered 3, 2 and 2 respectively. On 17 all 12 matched, with 4, 6 and 8 recoveries. Five groups lacked installs or logs. [Earlier data](../measurements/paired-b2e0687-matched.tsv) matched 10 / 11 with 4, 5, 5 and 4, 6, 6 recoveries. These samples cannot establish an overall lead.
- Bilibili hit `NO_CODE` on the private ART `Thread::DumpJavaStack` entry on both images in this comparison. The full run instead observed a main-thread coroutine wait. Fanqie listening passed in isolation with 7,538 ms of progress on 16 QPR2. Both other translators failed to install it there. Progress on 17 was zero. That isolated success is outside the matched cohort and the full daily sample.

## Replay

```sh
python tests/store/replay_daily.py docs/measurements/daily-98cd331.tsv docs/measurements/daily-5c85c50.tsv --retry docs/measurements/retry-98cd331.tsv docs/measurements/retry-5c85c50.tsv
python tests/store/call_bench.py --long docs/measurements/calls-long-5c85c50.tsv
python tests/store/call_bench.py --long docs/measurements/calls-cpu-5c85c50.tsv
python tests/store/suite.py --replay docs/measurements/workloads-5c85c50-matched.tsv
```

Omit `--retry` and its two paths for initial runs. For long pairs, run `bash tests/store/call_pair.sh --long` in each disposable AVD. Follow the [log collection steps](../HYBRID.en.md) with `--long` and add `--objects objects.tsv` to extract digests. A [repeat device build](https://github.com/2026March7th/AOTC-NG/actions/runs/51996626941) passed both probes and packaging.

## Follow-up · ARM64 file calls

An [isolated diagnostic](../measurements/fd-diagnostic-51999058192.tsv) recorded the imports and syscall numbers preceding invalid frees in Aliyun Drive, Cainiao and Shuqi. On both images, all six cases obtained a bionic descriptor, then the last five raw `newfstatat` calls and one `read` returned `ENOSYS`. The diagnostic collected names, call numbers and errors only. It is excluded from the shipped bridge.

`7d54892` handles `read`, `newfstatat` and `fstat` with the app's existing descriptors and permissions, converting stat results to the 128-byte ARM64 layout. Raw SVC preserves negative errors. Bionic `syscall()` returns −1 with errno. [Both device probes](https://github.com/2026March7th/AOTC-NG/actions/runs/52000107201) checked real reads, fields, buffer guards and errors. The matching prebuilt is `22fc6f4`, bridge SHA-256 `6dfaaee64460431394147db2dabf3a00b9188c729f17fbc3e3d2d22063d6db85`.

The [eight-app follow-up](../measurements/followup-7d54892.tsv) 52000820457 observed ARM64 execution without invalid frees in those six cases. Shuqi recovered on both images. Cainiao and Aliyun Drive recovered on 17. On 16 QPR2 Cainiao left the app and Aliyun Drive hit an ANR with the main thread writing an AOT object. WPS passed taps and recovery only. Fanqie failed playback assertions, Amap hit ANRs, QQ Music lost input or focus, and Bilibili hit an ANR on 16 QPR2 and a missing ART entry on 17. The earlier measurements above retain their original build labels.

## Full regression after the file fix

Runtime `7d54892`, prebuilt `22fc6f4`. [All 240 assignments](../measurements/daily-7d54892.tsv) came from [52002007009](https://github.com/2026March7th/AOTC-NG/actions/runs/52002007009). [Seven retries](../measurements/retry-7d54892.tsv) came from [52004981660](https://github.com/2026March7th/AOTC-NG/actions/runs/52004981660). The same criteria and denominators apply. Three failed downloads and two missing process records remain in the denominators.

| Image and sample | Foreground | Recovered | ARM recovery | Tapped | UI changed | Crash | ANR | Missing |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 16 QPR2 initial | 95 | 58 | 56 | 71 | 6 | 22 | 17 | 4 |
| 17 initial | 97 | 66 | 64 | 73 | 7 | 22 | 10 | 3 |
| 16 QPR2 with retries | 96 | 59 | 57 | 72 | 7 | 22 | 17 | 3 |
| 17 with retries | 98 | 66 | 64 | 73 | 7 | 22 | 10 | 2 |

- With retries on both builds, `5c85c50` and `7d54892` shared 117 usable assignments per image. Recovery changed from 59 to 59 and 62 to 65. Crashes fell from 25 to 22 on both. ANRs rose from 14 to 17 and 9 to 10. The same count of 54 apps recovered on both images. Recorded AOT shares were 98.181% / 98.968%, anonymous link hits 99.783% / 99.590%. The earlier 47 assignments showed dynamic execution and no [matching tombstone](../measurements/faults-7d54892.tsv). Only 27 recovered.
- Shuqi and Cainiao recovered on both images. Aliyun Drive hit ANRs on both. Fanqie passed playback checks with 6,237 ms of progress on 16 QPR2 but lost focus on 17. Bilibili hit ANRs on both images and also crashed on 16 QPR2. QQ Music lost focus on 16 QPR2 and closed a null stream on 17.
- [KOReader](../measurements/reader-7d54892.tsv) 52002371898 passed all 18 screen checks again with 14,903,570 / 12,721,382 static dispatches and no JIT dispatches. Four-way timings above refer to earlier builds.
- [Expanded preparation trial](../measurements/prepare-7d54892.tsv) 52002331519 ran separately on Aliyun Drive, Cainiao, Amap, QQ Music and Bilibili. Eight of ten randomized same-host pairs prepared successfully. Recovery rose from one to two, ANRs fell from six to five. The only common recovery took 1,967 vs 2,682 ms at launch with a separate 6,806 ms preparation cost. On both images Amap exhausted the 1,310,720 KiB code region loading `libamaphorus.so`. The trial used [this manifest](https://github.com/2026March7th/AOTC-NG/blob/c795ccc2228daba7af7a394e37d1a0fc760b3756/tests/store/startup.tsv).

```sh
python tests/store/replay_daily.py docs/measurements/daily-5c85c50.tsv docs/measurements/daily-7d54892.tsv --retry docs/measurements/retry-5c85c50.tsv docs/measurements/retry-7d54892.tsv
```
