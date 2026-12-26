# Round 4 · Large static objects and file descriptors

[中文](round-4.md) · [Previous round](round-3.en.md) · [Hybrid runtime limits](../HYBRID.en.md)

Runtime `27df6ec` ships in `5e544be`. The [Android 16 QPR2 and 17 build and probes](https://github.com/2026March7th/AOTC-NG/actions/runs/52008031077) passed. All 103 packaged files were checked individually. Archive SHA-256 is `b86cc56a86a72da20b6bd0644b70e458b97c19911ad00680336f9663228821f1`, bridge SHA-256 is `1dea710dd456d740d665a931e380eaf8feb6a5ffa8930f3339ecec923bdd0f42`.

## Static object capacity

The [earlier preparation trial](../measurements/prepare-7d54892.tsv) filled the 1,310,720 KiB code region while loading Amap's `libamaphorus.so` on both images. In `a2b98b2`, the ScarletNX loader detects code, read-only data or data exhaustion before writing. Only a capacity error on a private Android x86-64 object triggers a single retry. A new arena loads its own runtime and the same objects with a separate 2 GiB virtual reservation for x86-64 relative addressing. Prior entries remain live. Fork handling unshares each arena and the last module releases them all. A single object must still fit one arena. Resident modules can increase address space and memory use.

- [Build and unit tests](https://github.com/2026March7th/AOTC-NG/actions/runs/52005963857) include capacity handling, failure propagation, candidate cleanup and multi-arena ownership under ASan and UBSan.
- [Amap on devices](https://github.com/2026March7th/AOTC-NG/actions/runs/52006731572) used `a2b98b2`. Each image ran one fresh install per preparation setting in random order. In [four observations](../measurements/prepare-a2b98b2.tsv), both preparations completed in 107,968 and 35,996 ms respectively. Cumulative in-app static compilation fell from 55,206.368 to 2.922 ms and 54,411.232 to 1,659.788 ms. Both prepared launches still hit ANRs. These counters cannot establish an end-to-end startup improvement. On the first image the main thread waited for a mutex in `linker_symbol`.
- The test-only manifest covers 33 observed startup sequences. Other apps launch normally. The runtime does not select execution paths by package name.

## Direct file calls

[QQ Music 21.0.7.8 diagnostics](https://github.com/2026March7th/AOTC-NG/actions/runs/52005899671) recorded ARM64 call 56 returning `ENOSYS` before `libmer.so` closed a null stream on both systems. Raw SVC and bionic `syscall()` now support `openat` and `close`, using the existing ARM64 flag conversion. The OS enforces permissions. The bridge neither suppresses a null stream close nor manufactures a descriptor.

The first test assumed the app could open the `/dev` directory. An [independent comparison](https://github.com/2026March7th/AOTC-NG/actions/runs/52007917474) confirmed libc and direct calls returned `EACCES` on both images. The final probe uses an app-private temporary file and checks relative opens, device and inode, descriptor flags, negative errors and errno. The [preliminary app pair](https://github.com/2026March7th/AOTC-NG/actions/runs/52007455838) timed out on 16 QPR2 with an incomplete log. On 17 the unprepared run hit an ANR and the prepared run lost focus. A foreground window alone cannot establish functional success.


## Fixed 120-app YingYongBao cohort

The [240 initial assignments](../measurements/daily-27df6ec.tsv) for `27df6ec` came from [52009492505](https://github.com/2026March7th/AOTC-NG/actions/runs/52009492505). [Seven incomplete observations](../measurements/retry-27df6ec.tsv) were retried in [52012264857](https://github.com/2026March7th/AOTC-NG/actions/runs/52012264857). Retries cannot override observed crashes or ANRs. Each denominator remains 120, including an unconfirmed KuGou process and an unavailable pinned `com.newskyer.draw` APK on each image.

Recovery requires the same process to return to the foreground without an observed crash or ANR. ARM recovery also requires evidence of ARM64 execution. The change column additionally requires a visible response to a feature action. Neither a tap nor a change alone proves functional success. Crashes and ANRs may overlap.

| System and round | Open | Resume | ARM resume | Tap | Change | Crash | ANR | Missing |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 16 QPR2 initial | 95 | 61 | 59 | 71 | 5 | 22 | 14 | 5 |
| 17 initial | 98 | 71 | 69 | 74 | 8 | 20 | 7 | 2 |
| 16 QPR2 with retries | 97 | 62 | 60 | 73 | 5 | 22 | 15 | 2 |
| 17 with retries | 98 | 71 | 69 | 74 | 8 | 20 | 7 | 2 |

After retries, 59 apps recovered on both images, up from 54 on `7d54892`. Across the 117 / 118 comparable assignments, recoveries went from 59 → 61 and 66 → 71, crashes from 22 → 22 and 22 → 20, ANRs from 17 → 15 and 10 → 7. New observations on 16 QPR2 include a Baidu crash and ANRs in MissEvan, Jianying, Word and Fanqie. Quark had a new ANR on 17. Host load and online content can vary, so one run cannot establish causality.

- Summing available counters after retries gives static shares of 99.054% / 98.652% of AOT plus JIT dispatches including anonymous code. Fast links served 99.450% / 99.730% of anonymous calls. Neither measures instruction share or time. All 47 former `0xc` cases executed dynamic code. None repeated the [matching top frame](../measurements/faults-27df6ec.tsv) and 31 recovered.
- WPS, Shuqi and Cainiao resumed after a tap on both images. Alibaba Drive hit an ANR on 16 QPR2 and recovered on 17. Amap did not recover on either system. QQ Music lost focus twice without repeating the null-stream close crash.
- Bilibili resumed after a tap on 17 without confirmed playback. Its 16 QPR2 main thread waited in a coroutine under `DefaultGripper.trigger`. Cumulative runtime object loading took 37,548.425 ms and compiler lock wait took 0.026 ms. A single blocking cause remains unproven. Fanqie had an ANR with its main thread waiting on a synchronizer during the 16 QPR2 retry and lost focus on 17. Neither met the listening criteria this round.
- [KOReader](../measurements/reader-27df6ec.tsv) ran separately from the 120. The [two systems](https://github.com/2026March7th/AOTC-NG/actions/runs/52009530025) opened a 240-line text, paged forward and back, opened the menu, backgrounded, resumed, closed the menu and turned another page. All 18 screen checks passed with 12,748,311 / 12,712,241 static dispatches and zero JIT dispatches or fills.

## Mixed calls and writable code

In the [first attempt](https://github.com/2026March7th/AOTC-NG/actions/runs/52009607843) the reference bridge `98cd331` failed the new APK's `load-only` functional check on both images before paired timing. The new APK adds file syscall assertions to the [previous long benchmark](https://github.com/2026March7th/AOTC-NG/tree/2ad49041b58e54cdf585473164ef3a71cbb463ab/engine/src/android/tests/apk). The log does not isolate a specific assertion. The full check passed separately for the new bridge.

The [paired run](https://github.com/2026March7th/AOTC-NG/actions/runs/52011477021) used that same previous benchmark for both binaries, with one ephemeral Xeon 6975P-C host per image. Random order followed by its reverse gave new, old, old, new on each image. Each test ran 14 rounds per pass including two warmups. Ordinary calls ran two million iterations per round. The table gives median ns per iteration for `98cd331` → `27df6ec`. The [672 samples](../measurements/calls-cpu-27df6ec.tsv) include warmups. All eight digests agreed for each of [four cached objects](../measurements/objects-27df6ec.tsv).

| Path | 16 QPR2 wall | 16 QPR2 thread CPU | 17 wall | 17 thread CPU |
|---|---:|---:|---:|---:|
| static | 6.367 → 9.867 | 2.948 → 3.726 | 5.048 → 4.191 | 3.653 → 3.157 |
| AOT → AOT | 5.041 → 3.978 | 2.941 → 2.996 | 3.148 → 3.241 | 3.116 → 3.041 |
| AOT → JIT | 16.239 → 11.694 | 7.994 → 8.477 | 8.020 → 9.215 | 7.942 → 8.517 |
| JIT → AOT | 3.681 → 2.769 | 2.272 → 2.280 | 2.336 → 2.640 | 2.296 → 2.340 |
| JIT → JIT | 16.037 → 13.234 | 7.981 → 8.468 | 8.084 → 9.251 | 7.946 → 8.496 |

Current AOT → JIT thread time was within about 0.1% and 0.25% of JIT → JIT. The latter measures two anonymous functions in hybrid mode. There is no standalone JIT backend comparison. Both consumed more thread time than the reference. Static thread time also rose on 16 QPR2, so a regression cannot be ruled out.

Each writable test runs 96 instruction words. Cold is the median of two first runs. Patch measures the first execution after changing one word after warmup. Steady measures time per traversal over 500 repeats. All times below are wall milliseconds.

| Image | Cold | Patch | Steady |
|---|---:|---:|---:|
| 16 QPR2 | 91.503 → 14.177 | 0.646 → 0.653 | 0.011618 → 0.002258 |
| 17 | 73.277 → 22.170 | 0.649 → 1.367 | 0.008441 → 0.006053 |

Cold and steady medians fell. Patch time more than doubled on 17. Sample size and shared host scheduling limit attribution. These figures cannot predict startup or playback performance.

## Export registration and the compiler lock

Only the bridge and the concurrency probe changed between the preceding runtime and `3dc6ce9`. All 103 files of prebuilt `7beca2f` were checked. Archive SHA-256 is `27af318a0720d9b1e4d03ef26b30c7937bd256789baa5cd9292b164064767d2d`, bridge SHA-256 is `8a3a40f1954d975fdd810546e4bc7b13fd76a6c6c367353f678c5aa213514b1f`. The 120-app results above belong to `27df6ec`. This section covers the newer binary separately.

One Amap ANR showed the main thread waiting for the group lock in `linker_symbol` while a worker waited for the compiler lock in `bridge_export`. This does not prove deadlock. The export array has fixed capacity at startup and its dispatch slots are disjoint from the ELF window. Registration now takes a separate mutex, publishing a slot before its count. Module and dependency loading still use the group lock. Static mode gained no dynamic monitoring.

- The [build and device checks](https://github.com/2026March7th/AOTC-NG/actions/runs/52011199755) included a host harness extracting the real registration functions with a reduced table and stub callbacks. While the compiler mutex remained locked, eight threads performed 65,536 lookups in two buckets, including collision and capacity checks under ASan and UBSan. In the ARM64 APK four threads each did 64 iterations resolving, comparing and calling configuration creation and destruction through `libandroid.so`. Each check included 512 lookups and 256 create/delete pairs.
- [KOReader](../measurements/reader-3dc6ce9.tsv) passed all 18 screen checks again on [both systems](https://github.com/2026March7th/AOTC-NG/actions/runs/52012667784) with 12,636,216 / 12,728,107 static dispatches and no JIT dispatches or fills.

## Replay

```sh
python tests/store/replay_daily.py docs/measurements/daily-7d54892.tsv docs/measurements/daily-27df6ec.tsv --retry docs/measurements/retry-7d54892.tsv docs/measurements/retry-27df6ec.tsv
python tests/store/call_bench.py --long docs/measurements/calls-cpu-27df6ec.tsv
```
