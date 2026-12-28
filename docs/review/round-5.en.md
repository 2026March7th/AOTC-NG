# Round 5 · Taps, destinations and task outcomes

[中文](round-5.md) · [Review ledger](ledger.tsv)

## Pinned 120-app corpus

The [two-image run](https://github.com/2026March7th/AOTC-NG/actions/runs/52009492505) and [seven retries](https://github.com/2026March7th/AOTC-NG/actions/runs/52012264857) used runtime `27df6ec`. Export checked the YingYongBao package versions, downloaded APK hashes, mounted bridge hashes and every field in the [original table](../measurements/daily-27df6ec.tsv) and [retry table](../measurements/retry-27df6ec.tsv). Only incomplete assignments were retried. The denominator includes four incomplete assignments for com.newskyer.draw and com.kugou.android on both images.

| Conditions met within the same run | 16 QPR2 | 17 | Either | Both |
|---|---:|---:|---:|---:|
| Any successful in-app tap command | 73 | 74 | 75 | 72 |
| Privacy dialog tap | 70 | 71 | 72 | 69 |
| Any tap followed by ≥2% changed pixels | 62 | 60 | 66 | 56 |
| Control labelled as a feature by the driver | 9 | 12 | 12 | 9 |
| Feature tap with ≥2% changed pixels | 6 | 8 | 9 | 5 |
| Feature change plus ARM64 execution and same-process recovery without a crash or ANR | 5 | 8 | 8 | 5 |
| ARM64 execution and recovery alone | 60 | 69 | 72 | 57 |

The [action log](../measurements/actions-27df6ec.tsv) contains 181 tap commands, including 141 privacy, 6 guest or skip, 2 dismissals, 2 retries and 30 feature taps. A missing post-tap frame is `null` in 14 cases. The image test uses a grayscale difference of at least 12 across 2% of sampled pixels about three seconds after a tap. Animations, overlays and network delays can affect this measure. A missing control leaves touch response unknown.

Google Translate, CloudBrush, Miaomiaozhe, Xiaobai PDF Reader and Tencent News met the feature change, execution and recovery criteria on both systems. Toutiao, Fanqie Reader and Baidu Video also did on 17. Bilibili changed after tapping Settings on 16 QPR2 but had an ANR. Google Translate opened its input field but the query failed. Neither the translation nor the listening assertion passed in this fixed run. Most apps have no core task assertion yet.

## Independent eight-app tests

The subset contains four apps with only privacy taps in the original run and four with observed feature changes. Each round assigned all eight to both systems with the pinned APKs, the same bridge and isolated online x86-64 AVDs without personal accounts. Every attempt starts with a fresh installation. These runs do not replace entries in the 120-app table. Hosts can differ between rounds, so the differences in recovery counts cannot be attributed to the runtime.

- [Control](https://github.com/2026March7th/AOTC-NG/actions/runs/52306472264) used the old selector with temporary hierarchy captures. Destination checks were not run. On 17, Fanqie Reader returned HTTP 302, Xiaobai PDF Reader had an ANR, and Tencent News and ECalendar lost focus.
- [Pilot](https://github.com/2026March7th/AOTC-NG/actions/runs/52308695224) found that switching to Discover in MissEvan changed only 0.399% of pixels on 16 QPR2. The next tap changed 11.402% but opened sign-in. Both systems failed the second step. On 17 ECalendar opened the tool list but did not match the original markers. The failed assertion stands. Five downloads were unavailable.
- The updated selector uses the package, version, source screen and view IDs. It accepts up to two levels of containers without competing controls, ambiguous targets or checkboxes. It rechecks the coordinates before tapping and verifies process identity, focus and the new selection or destination markers afterward. Each dump starts with an empty scratch file so a null root cannot reuse an earlier screen.
- The [main subset run](https://github.com/2026March7th/AOTC-NG/actions/runs/52310589503) used the same bridge. The [retry](https://github.com/2026March7th/AOTC-NG/actions/runs/52312771840) covered exactly five package and image pairs whose downloads had failed. The subsequent PDF experiment is separate.

| Eight apps, 16 QPR2 / 17 | Unavailable | Feature tap | Pixel change with ARM64 and recovery | At least one verified transition with ARM64 and recovery |
|---|---:|---:|---:|---:|
| [Control](../measurements/tabs-control-27df6ec.tsv) · [actions](../measurements/tabs-control-27df6ec-actions.tsv) | 0 / 1 | 4 / 1 | 4 / 1 | Untested |
| [Pilot](../measurements/tabs-pilot-27df6ec.tsv) · [actions](../measurements/tabs-pilot-27df6ec-actions.tsv) | 4 / 1 | 2 / 4 | 2 / 4 | 2 / 3 |
| [First attempts](../measurements/tabs-27df6ec.tsv) · [actions](../measurements/tabs-27df6ec-actions.tsv) | 1 / 4 | 5 / 3 | 4 / 3 | 5 / 3 |
| With [gap-only retries](../measurements/tabs-retry-27df6ec.tsv) · [merged actions](../measurements/tabs-merged-27df6ec-actions.tsv) | 1 / 1 | 5 / 5 | 4 / 5 | 5 / 4 |

After retries each image had six foreground launches, five recoveries with ARM64 execution and two ANRs. Three apps completed their full routes on each image.

- **CloudBrush**. Discover → Featured → Regular Script. Both images showed five works in three styles initially and five works in regular script afterward. The check reads the style fields of visible works independently of the filter label.
- **Tencent News and Simple Search**. News switched to the video channel and back to headlines. Search switched to web search and back to AI search. These checks cover navigation only. Playback and search results remain unverified.
- **Shuqi, ECalendar and MissEvan**. On 16 QPR2 Shuqi reached Categories but did not confirm Bookshelf. MissEvan reached Discover but did not confirm Audio Drama. ECalendar had an ANR. On 17 Shuqi did not confirm Categories. ECalendar reached Tools but did not confirm the festival page. MissEvan had an ANR.
- **Xiaobai PDF Reader and Fanqie Reader**. PDF Reader had startup ANRs on both systems. The Fanqie Reader retries still returned HTTP 302 on both systems. The missing assignments remain in the denominator. No redirects were followed or APKs substituted.

## Preparation comparisons

The [random order](https://github.com/2026March7th/AOTC-NG/actions/runs/52307398364) and [reversed order](https://github.com/2026March7th/AOTC-NG/actions/runs/52309477089) trials share a host, image and bridge within each pair. Each arm gets a fresh install. There are two pairs per app per image and [16 records](../measurements/recipes-27df6ec.tsv). Both `base` and `expanded` precompile at install time. The [candidate libraries](https://github.com/2026March7th/AOTC-NG/blob/a2bd7a59461dd2e6c8458ae820f13c22a37e15c1/.github/workflows/probe.yml) came from observed successful APK loads.

| App | Recoveries, base → expanded | Total runtime static builds | Outcome |
|---|---:|---:|---|
| Bilibili | 1/4 → 1/4 | 8 → 2 | Two stops at `libart.so+0x923290` on 16 QPR2 and one at `+0x94afd0` on 17 point to `Thread::DumpJavaStack`. Other attempts had ANRs |
| Jianying | 0/4 → 0/4 | 174 → 34 | Runtime builds fell from 64 and 54 to one each on 17. Both arms still had ANRs in the reverse order. All four 16 QPR2 starts lack valid cold timing |

Build counts depend on process lifetime and code reached. Both expanded recipes required longer preparation in every pair. None of the six pairs with cold timings on both arms improved startup time. Neither expansion was adopted. The engine and prebuilts remain unchanged. These runs do not compare performance against native, Houdini or NDK Translation.

### Xiaobai PDF Reader

The [preparation test](https://github.com/2026March7th/AOTC-NG/actions/runs/52311916128) is independent of the eight-app runs. Each image had two temporary hosts, each testing two fresh installs, in opposite orders. Each pair used the same APK, bridge and AVD, with the package verified absent between arms. See [all eight records](../measurements/xbreader-27df6ec.tsv).

| Image | Without preparation | Prepared | Preparation (s) | Cold start after preparation (s) |
|---|---|---|---|---|
| 16 QPR2 | 0/2, both failed to reach foreground | 2/2 | 26.817, 39.693 | 5.156, 7.574 |
| 17 | 1/2, one ANR | 2/2 | 29.191, 27.832 | 3.770, 6.305 |

A pass requires ARM64 execution, the Local Files and Bookshelf checks, backgrounding and same-process recovery without crashes or ANRs. Opening PDFs, paging and saving were outside this test. Without preparation the four starts spent 11.15–20.76 seconds in cumulative runtime static builds, with only one valid cold start measurement. Adding `libxbreader.so` and `libumeng-spy.so` to the optional recipe yielded zero runtime builds, zero JIT dispatches and six static object hits in each of four runs. Preparation time is separate. There is insufficient evidence for an end-to-end speedup. The test harness uses this recipe with `AOTC_PREPARE=1`. Ordinary APK installation does not invoke it automatically.

## Replay

Run from the repository root. To re-export from the original artifacts, append `--export <first directory> --retry-evidence <retry directory>` to the first command. For a subset pass the same `--packages` list to `daily_matrix.py` and `interactions.py`. The former retains incomplete assignments and exits nonzero. The latter checks every column before writing when given `--export <artifact directory>`. The published TSVs suffice for replay.

Each action contains the role, control and changed pixel fraction. Checked steps append the destination verdict. A style filter adds four numbers for visible works and distinct styles before, then visible works and matching works after. `transition_arm64_resume` requires at least one verified step. `route_arm64_resume` requires the entire ordered route for that version. Both require same-run ARM64 execution and clean recovery. The control lacked destination checks and the pilot lacked the style filter. Untested steps receive no credit.

```sh
python tests/store/interactions.py docs/measurements/daily-27df6ec.tsv docs/measurements/actions-27df6ec.tsv --retry docs/measurements/retry-27df6ec.tsv
python tests/store/interactions.py docs/measurements/tabs-27df6ec.tsv docs/measurements/tabs-merged-27df6ec-actions.tsv --retry docs/measurements/tabs-retry-27df6ec.tsv --packages com.shuqi.controller cn.etouch.ecalendar cn.missevan com.baidu.searchcraft com.jujie.xbreader com.zivn.cloudbrush3 com.tencent.news com.dragon.read
```

## Review and follow-up

The review covers 1,640 lines in six new or rechecked source files. The ledger gained 870 lines of current-blob coverage, moving from 11,858 / 36,769 to 12,728 / 37,328 (34.10%). See the [review ledger](ledger.tsv) for exact ranges. Local checks passed for 59 driver, 15 workload, six call timing and five review tests, plus the system route and guest library manifest checks.

Next, reproduce the ART stack output call in Bilibili while preserving thread, lock and stream semantics. Test opening, paging and reopening a fixture in Xiaobai PDF Reader. Refresh the 120-app totals only after rerunning the same APK corpus on both images.
