# Round 7 · ANR thread attribution, PDF preview and object loading

[中文](round-7.md) · [Review ledger](ledger.tsv) · [Test procedures](../../tests/store/README.md)

The baseline was the `85039f3` prebuilt in `5896514`. The [candidate loader](https://github.com/2026March7th/AOTC-NG/commit/98efb89d8e66f4f78b8b36a31f7957213c56dfa9) fills sections in order to reduce duplicate writes while retaining trap padding, zero initialization and stub space. The [build and regression run](https://github.com/2026March7th/AOTC-NG/actions/runs/52568008793) passed host image equivalence under ASan and UBSan, full packaging, Android 11, 16 QPR2 and 17 probes and both KOReader jobs. Both PDF jobs failed and the overall run failed. **Main keeps the previous prebuilt.** The changes on main improve tests and diagnostics.

The store tests used pinned ARM64 packages from Tencent MyApp on isolated x86-64 emulators. API 36 and 37 refer to Android 16 QPR2 and 17. Online app tests allowed public web access and enabled preparation and counters for AOTC. Counts refer to attempts. This round did not repeat the 120-app suite or test physical devices, video playback or Houdini.

## Bilibili 9.24.0

In the [per-attempt results](../measurements/round-7-bili.tsv), recovery requires the same process to return to the foreground without a crash or ANR. A round trip also requires verified selection of Trending and For You. AOTC additionally requires evidence of ARM64 execution.

| Experiment | Foreground | ANR | Recovery | Round trip and recovery |
|---|---:|---:|---:|---:|
| [Candidate, 2 cores](https://github.com/2026March7th/AOTC-NG/actions/runs/52568008793) | 4/4 | 4 | 0 | 0 |
| Same experiment, candidate, 4 cores | 4/4 | 1 | 3 | 1 |
| [Paired, 2 cores, stock NDK Translation](https://github.com/2026March7th/AOTC-NG/actions/runs/52570945592) | 4/4 | 3 | 0 | 0 |
| Paired, 2 cores, candidate | 4/4 | 4 | 0 | 0 |

Each row covers two trials per image. Two initial dual-core trials confirmed both tabs but still hit ANRs. The only successful round trip ran on Android 17 with four cores. Each paired guest ran its stock bridge first and then mounted the candidate. The remaining NDK trial left the app. Comparable dispatch counts were unavailable for NDK. Fixed order and small samples limit comparisons.

The candidate recorded 320,888,000 AOT and 295 JIT dispatches in 12 trials. All nine trials with ANRs logged input timeouts. Eight main stacks contained `DefaultGripper.trigger` and one showed a sensor call. Two stock NDK stacks also showed the trigger, one in the `:download` process. Stack snapshots alone cannot establish why the app stalled.

`a110d66` recovers main threads that were missed by name. After matching package and process, the parser checks the kernel `sysTid` in the thread header or ART metadata against the PID. It falls back to the name only when the field is absent. Repartitioning the combined `anr-main.txt` and `anr-workers.txt` preserved every stack and its multiplicity in 12 captures. Two main stacks were recovered and marked `stack_reclassified`. The logged `anr_process` may differ from `stack_process` in the last system dump. The next step is to trace waiters and wakeups before the input timeout.

## Xiaobai PDF Reader 5.13.0

The [20 attempts](../measurements/round-7-pdf.tsv) retain each driver's original outcome. Only `verified=True` counts. The test follows pages 1 → 2 → 3 → 2 → Home → 2 → 3 in a local preview, checks same-process resume, returns to the shelf and requires a positive dispatch delta. Regular reading and cloud reflow remain untested.

- [Repeated baseline trials](https://github.com/2026March7th/AOTC-NG/actions/runs/52566781353) attempted six imports per image. The first three yielded 1/3 and 3/3 passes respectively. The remaining three per image hit a device import limit. The updated driver stops without tapping or retrying. All six remain non-passes.
- The [initial candidate](https://github.com/2026March7th/AOTC-NG/actions/runs/52568008793) hit an OpenCV exception on 16 QPR2 and a partially gray page on 17. An [intermediate driver](https://github.com/2026March7th/AOTC-NG/actions/runs/52570058907) observed a partial page on 16 QPR2. On 17 it verified six frames but incorrectly required a clickable shelf title. That attempt remains a failure.
- The final driver ran once per image and build. The [baseline](https://github.com/2026March7th/AOTC-NG/actions/runs/52571451313) and [candidate](https://github.com/2026March7th/AOTC-NG/actions/runs/52571292922) both passed on 17 with dispatch deltas of 44,307,808 and 467,975 respectively. On 16 QPR2 the baseline showed a partial page and the candidate aborted on the `!_src.empty()` assertion in `cvtColor`. The input image was empty. Where it became empty is unresolved.

`4cc4962` and `de5cd5e` distinguish read-only titles from buttons and save and recheck the return hierarchy. Two positions of the automatic guides differ only in zero-based columns 34–38, 71–74, 328–332 and 365–368 of a 404 × 618 RGB crop. Both references require an exact full-crop SHA-256. Other pages have a single reference each. The earlier `guide-variant` trial stopped after page one and received no retroactive pass.

Each partial render produced three identical captures. At columns 20, 44, 179, 280 and 384 the first row with RGB (117,117,117) was 289, 222 and 121 respectively across the three trials (`gray_y`). The three OpenCV crashes shared the same first-frame hash beginning with `b930724b`. All six trials recorded AOT dispatches and zero JIT dispatches. Investigate render buffer handoff and pre-conversion dimensions separately. Longer delays and masking gray pixels would not establish correctness.

## KOReader and object cache

[KOReader](../measurements/round-7-reader.tsv) opened a document, turned pages in both directions, opened the menu, resumed and turned another page once per image. Nine frames matched on each. The candidate recorded 12,744,006 and 12,724,544 AOT dispatches, with zero JIT dispatches or fills.

The candidate emits `AOT_TIME` only with profiling enabled and elapsed time of at least 10 ms. In the first eight Bilibili attempts, 703 slow hits accumulated 231,799.437 ms in object preparation and 11,003.196 ms in entry installation. Preparation accounted for 95.47% of their sum. The totals span processes, omit fast events and do not separate mapping from relocation. They cannot measure the fraction of startup time.

[Experiment A](https://github.com/2026March7th/AOTC-NG/actions/runs/52569062019) and [experiment B](https://github.com/2026March7th/AOTC-NG/actions/runs/52570563539) interleaved builds on the same guest within each pair using seeded order. Offline object preparation covered Maoer FM, Fanqie Changting and Bilibili. Each package and build had one cold run, two warmups and ten measured warm runs. All pairs had equal cache sizes across 312 records. Ratios divide candidate time by baseline time. Warm timings use each package's median before taking the geometric mean across packages. Lower is faster. Timings include tool startup and APK and ELF processing. No app code ran during these measurements.

| Data | 16 QPR2 cold | 16 QPR2 warm | 17 cold | 17 warm |
|---|---:|---:|---:|---:|
| [A](../measurements/round-7-cache-a.tsv) | 1.0294 | 0.9991 | 0.9672 | 0.9775 |
| [B](../measurements/round-7-cache-b.tsv) | 1.1258 | 1.0069 | 0.9576 | 0.8601 |

Both cold runs regressed on 16 QPR2 and the warm results changed direction. The magnitude of the improvement on 17 varied substantially. App speedups remain unproven. The loader candidate stays off main.

## Verification

The [ledger](ledger.tsv) covers 1,027 lines in four files this round. All 94 store tests, five script tests and logic checks passed. The candidate ZIP contains 103 files and all 102 listed digests matched. Only `libaotc.so` and `SHA256SUMS` differ from main. Run these commands from the repository root. Both cache tables include tool and bridge hashes.

~~~sh
python3 -m unittest discover -s tests/store -p 'test_*.py'
python3 -m unittest discover -s scripts -p 'test_*.py'
python3 scripts/verify_logic.py
python3 tests/store/cache_replay.py docs/measurements/round-7-cache-a.tsv
python3 tests/store/cache_replay.py docs/measurements/round-7-cache-b.tsv
python3 scripts/review.py --check --verify-history
~~~

| File | SHA-256 |
|---|---|
| Main `libaotc.so` | `ea93c841115fe5fe3fa5b210ca230adfc991c6ac271876687b2425984779e3c3` |
| Candidate `libaotc.so` | `097bc588c5dda89b15467fcee28354df341e362db483d3f8495631afa4cfa653` |
| Candidate `prebuilt.zip` | `2b84ede299e0a260dae630dfc829884088311f5f63468235928de9e57500454d` |
