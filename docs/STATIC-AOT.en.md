# ARM64 static translation and recovery results

[Latest two-image measurements and limitations](review/round-1.en.md). The following results retain their original versions and conditions.

[中文](STATIC-AOT.md) · English · [Build and prepare](BUILD.en.md) · [Design](HOW-TO-EDIT.en.md) · [Review and attribution](review/README.en.md)

**Experimental build. Use a disposable emulator.** These results cover ARM64 libraries in x86-64 emulators. Load-time compilation, missing dispatch targets, native crashes and ANRs still limit use. The tests do not cover every Android release, physical devices, prolonged background use or every app feature.

## Current prebuilt

The `libaotc.so` SHA-256 for [build 5b78c7b](https://github.com/2026March7th/AOTC-NG/actions/runs/50637685131) is `277bba41be4d217fb2579db95fdb9f4cd233d6053bfbed00f4f7245e2379e875`. All five probe stages passed on Android 11, 16 QPR2 and 17. Ordinary calls reused four static objects. The deliberate mid-function jump in hybrid mode needed one recovery. Checks also covered VM enumeration, native helpers, stream positions, socket errors and MP3 decoding.

[Per-app results](measurements/static-50638656236.tsv) come from [13 shards running this binary](https://github.com/2026March7th/AOTC-NG/actions/runs/50638656236). Each app ran on one OS, 63 on Android 16 QPR2 and 57 on Android 17. Each temporary emulator mounted the bridge without the optional guest directory. Public network access was enabled. The account-free test distinguishes privacy taps from feature taps. Resumption requires the same process after Home and no recorded crash or ANR. A screen change alone cannot prove successful feature use.

All 120 packages contained ARM64 code. The logs showed ARM64 library loads for 102 apps. Of the 84 apps that reached the foreground, 65 received taps. We saw 39 apps resume in the original process without a recorded crash or ANR. Among those, 37 showed ARM64 loads, 24 received taps and 5 showed a screen change after a feature tap. Crashes affected 50 apps and ANRs affected 16, with one app in both groups. Successful JIT recovery appeared in 34 apps. Six still reported `NO_CODE`. Bilibili stayed on its splash screen after consent and timed out handling a focus event. Fanqie Changting showed a pop-up on its home screen. The driver detected an ANR in the full log but the saved excerpt did not retain the reason. No app had confirmed media playback.

[KOReader](https://github.com/2026March7th/AOTC-NG/actions/runs/50638706569) is outside the 120-app sample. Screenshots on Android 11 showed page 1, page 2, page 1 again and the navigation menu in order. No crash or ANR appeared in the log.

[Thread CPU times](measurements/static-cpu.tsv) in milliseconds for the smoothing kernel on this build follow. Each row compares modes on one Intel host. [Elapsed times](measurements/static-timings.tsv) are recorded separately.

| System | Native x86-64 | AOTC | NDK Translation | Houdini |
| --- | ---: | ---: | ---: | ---: |
| [16 QPR2](https://github.com/2026March7th/AOTC-NG/actions/runs/50639300456) | 2.6249 | 2.8552 | 6.8060 | 2.7080 |
| [17](https://github.com/2026March7th/AOTC-NG/actions/runs/50638706569) | 1.6096 | 2.8871 | 4.7399 | 2.6553 |

## 120-app retest and CPU time

The `libaotc.so` SHA-256 for [build bfdfffc](https://github.com/2026March7th/AOTC-NG/actions/runs/50634809741) was `6755e91c3bd3ba6e1be2386f474dfe8674550d11c8d86a8496a6b8eb305e4314`. The [13 online shards](https://github.com/2026March7th/AOTC-NG/actions/runs/50635650857) retained the packages, versions and OS assignments of 85a1185. Edge ran in a separate emulator. Each package ran on one OS version. Checks covered APK hashes and the assigned ABI after installation. Columns are independent counts.

| [App records](measurements/static-daily.tsv) | ARM64 | Loaded | Foreground | Tapped | Resumed same process | Resumed after tap | Resumed after feature change | Crash | ANR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Android 16 QPR2 | 63 | 55 | 44 | 35 | 18 | 11 | 1 | 26 | 7 |
| Android 17 | 57 | 48 | 39 | 26 | 17 | 7 | 2 | 22 | 6 |
| Total | 120 | 103 | 83 | 61 | 35 | 18 | 3 | 48 | 13 |

Of the 35 packages that resumed, 33 recorded an ARM64 app library load. One package recorded both a crash and an ANR. 34 packages logged successful JIT recovery. 16 loaded an x86-64 helper, recorded separately as `host_helper`. Nine reported missing dispatch entries, including targets outside guest text. Bilibili crashed on an internal ART address after Accept. Fanqie Changting lost focus after its privacy tap. Playback was unverified.

In the [reader and initial timing run](https://github.com/2026March7th/AOTC-NG/actions/runs/50635701850), KOReader on Android 11 opened a document, displayed pages 1/15, 2/15 and 1/15 in order and showed the navigation menu. No crash or ANR was observed.

The [repeat run](https://github.com/2026March7th/AOTC-NG/actions/runs/50636740726) recorded [calling-thread CPU time](measurements/static-cpu.tsv) and [elapsed time](measurements/static-timings.tsv). Each row compares four modes on one Intel host. All twelve checksums matched before removing two warm-ups and taking the median of ten samples. The table shows CPU milliseconds on the calling thread. It excludes work on other threads. Emulator performance varies by shard.

| System and shard | Native x86-64 | AOTC | NDK Translation | Houdini |
| --- | ---: | ---: | ---: | ---: |
| 16 QPR2 · 2 | 3.2756 | 3.8020 | 7.3847 | 3.4296 |
| 17 · 1 | 2.5942 | 2.9536 | 4.8397 | 2.6611 |
| 17 · 3 | 1.6092 | 2.8989 | 4.6925 | 2.6817 |

AOTC used 1.14 to 1.80 times the native thread CPU time on this scalar smoothing kernel. It was faster than NDK Translation and slower than Houdini on all three hosts. The kernel excludes cold starts and graphics rendering.

## Media APIs and matched app tests

[Media build a967ebc](https://github.com/2026March7th/AOTC-NG/actions/runs/50632016290) uses Android's synchronous Media NDK APIs. Its SHA-256 was `ed1845d868b400b5597ef156d57eebf31ad568fb5ae13b68a6c726df91aae6b5`. The ARM64 probe extracted MP3 audio and obtained 2,492 bytes of PCM on Android 11, 16 QPR2 and 17 in each of `load-only`, default and `static` modes. Duplicate log lines count once.

The [20-package comparison](measurements/static-media-pair.tsv) ran stock NDK Translation first and then AOTC per container. Shard 4 lost the emulator connection after Edge ran on NDK Translation. The [isolated retry](https://github.com/2026March7th/AOTC-NG/actions/runs/50633917459) also stopped. The table counts only the 15 packages with [paired results](https://github.com/2026March7th/AOTC-NG/actions/runs/50632873552) and confirmed ARM64 on both sides.

| Bridge | Foreground | Tapped | Resumed same process | Resumed after tap | Resumed after feature change | Crash log | ANR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| NDK Translation | 12 | 11 | 4 | 3 | 1 | 1 | 1 |
| AOTC a967ebc | 9 | 9 | 4 | 4 | 1 | 4 | 2 |

Both bridges logged an ANR in Bilibili and lost focus after the privacy tap in Fanqie Changting. Neither confirmed playback. CCTV News, Youdao Dictionary and CAD Reader requested x86-64 helpers. This version of AOTC rejected them as invalid ARM64 libraries. Later builds track them separately.

## Recovering missing dispatch entries

The [first hybrid build](https://github.com/2026March7th/AOTC-NG/actions/runs/50628290973) passed the Android 11, 16 QPR2 and 17 probes with zero recoveries on ordinary calls and exactly one for a repeated mid-function jump. Its SHA-256 was `4aa191adaad882257b07ab6756a564d5bd24aa4ef8291974a05ea5700bc8cf2d`. This build also added allocation and initialization adapters for the [system libstdc++ ABI](https://android.googlesource.com/platform/bionic/%2B/refs/tags/android-9.0.0_r45/libc/libstdc%2B%2B.x86_64.map).

The [38-package retest](measurements/static-hybrid.tsv) used the same downloads and Android versions, including all 26 packages with prior `NO_CODE` errors. Counts are independent. Different virtual machines and multiple changes limit causal attribution.

| Build | Missing dispatch | Foreground | Tapped | Resumed same process | Resumed after tap | Resumed after feature change | Crash log | ANR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Static 85a1185 | 26 | 25 | 24 | 2 | 2 | 2 | 34 | 3 |
| [Hybrid 4006a84](https://github.com/2026March7th/AOTC-NG/actions/runs/50629204555) | 0 | 32 | 26 | 11 | 6 | 3 | 19 | 2 |

26 apps logged successful recovery. Fanqie Changting progressed to a Scudo deallocation failure. Bilibili still logged a crash and an ANR. Playback was unverified.

## Linker and static dispatch regression tests

The `libaotc.so` SHA-256 for [build 85a1185](https://github.com/2026March7th/AOTC-NG/actions/runs/50624918881) is `7220d05b0d1acb4e08271d13cbd89f359e4996ca86ab24c5130a383f206446a9`. Probes passed on Android 11, 16 QPR2 and 17. Both load-only and default runs recorded four hits, no backend calls and no dispatch misses. Static discovery now covers signed `LDRSW` table offsets and uses cache key version 6.

The linker maps the dependency graph, relocates and prepares static modules, then runs constructors in dependency order. Following [Android symbol lookup rules](https://android.googlesource.com/platform/bionic/%2Bshow/android-n-mr2-preview-1/android-changes-for-ndk-developers.md), unrelated local libraries no longer supply relocation targets. Loading `libmmkv.so` first previously removed nine static roots from `libmsaoaidsec.so` in all three apps. Root counts now stay at 509 for iReader and WPS and 436 for Bilibili.

- The [nine constructor tests](measurements/static-constructors.tsv) load original ARM64 libraries from the same three YingYongBao packages in matched orders on an offline Android 16 QPR2 emulator. Clean exits rose from 5/9 to 9/9. [Calling JNI_OnLoad separately](https://github.com/2026March7th/AOTC-NG/actions/runs/50626970145) still caused a read fault at `0xc` in all three libraries. This ART process lacks the full app's Java classes.
- [120 store retests](measurements/static-linker.tsv) ran in [ten online containers](https://github.com/2026March7th/AOTC-NG/actions/runs/50625842465). ARM64 was confirmed for 117 apps. Three matching APKs were unavailable. 95 logged a successful load, 67 reached the foreground and 51 received taps. Of the 19 same-process resumes, seven included taps and two showed feature changes. 82 apps recorded crashes and nine had ANRs, with two in both groups. 26 logged `NO_CODE`, including Fanqie Changting at `libEncryptor.so+0x1acc`. Bilibili had an ANR. Playback was unverified.
- In a [separate KOReader test](https://github.com/2026March7th/AOTC-NG/actions/runs/50625679422), AOTC on Android 11 opened a 240-line text file, advanced, returned and opened the menu. Screenshots showed 1/15, 2/15, 1/15 and the menu. The stock control produced only a startup screenshot.

[Image smoothing timings](measurements/static-timings.tsv) are medians in milliseconds after matching all 12 checksums and dropping the first two samples. The Android 17 native run appended seven repeated samples. Only the first complete series was used.

| Intel host | Native x86-64 | AOTC | NDK Translation | Houdini |
| --- | ---: | ---: | ---: | ---: |
| [16 QPR2](https://github.com/2026March7th/AOTC-NG/actions/runs/50627044823) | 5.272 | 20.283 | 17.225 | 7.967 |
| [17](https://github.com/2026March7th/AOTC-NG/actions/runs/50626498923) | 4.972 | 8.377 | 10.067 | 5.391 |

Houdini failed to initialize on the AMD hosts. Another Android 16 run lost ADB during emulator restart. The raw table retains the other validated samples. Host variability limits comparison to the same workload and run.

## Earlier cache optimization

The `libaotc.so` SHA-256 for [build 87edec8](https://github.com/2026March7th/AOTC-NG/actions/runs/50621491098) is `88282fc29cb4a5a7cfbc48b642b36c92d556e6f5f43bb7a08bff7b899681d559`. Probes on Android 11, 16 QPR2 and 17 passed event waits, temporary signal mask restoration, property reads and cache checks. After truncating one of four objects, preparation rebuilt only that object, hit the other three and hit all four on the next invocation. Preparation executed no guest code.

The new bridge streams units to a temporary file before replacement and maps the cache read-only. The previous version made an additional heap copy of the entire object pack. The [paired experiment](https://github.com/2026March7th/AOTC-NG/actions/runs/50621674129) compares `c1332de` with this build. Each row uses the same libraries, emulator and preparation tool for both versions. Cold trials ran once each, old first on Android 16 and new first on Android 17. Warm times are medians of five calls each with alternating order. Times include tool startup and exclude app launch and playback.

| Library source | Android | Cold peak MiB, old → new | Cold seconds, old → new | Warm seconds, old → new |
| --- | --- | ---: | ---: | ---: |
| Bilibili | 16 QPR2 | 622.8 → 489.6 | 31.171 → 20.519 | 2.933 → 1.757 |
| Fanqie Changting | 17 | 453.5 → 373.4 | 8.847 → 17.136 | 1.177 → 1.372 |

The [28 measurements](measurements/cache-pair.tsv) include cross-loading each version's cache. Both directions hit all nine or seven objects. Cold peak RSS decreased in both groups. Warm peak RSS barely changed. Timing moved in opposite directions and can depend on order and host load. The results do not establish a consistent speedup.

The [nine store retests](measurements/static-cache.tsv) all confirmed ARM64 and library loading. Seven reached privacy taps. The dictionary and PDF reader reached feature taps and resumed. WPS, iReader and the fuel log app showed crashes. Bilibili and Maoer FM had ANRs, Fanqie Changting failed the foreground check and QQ Music lost focus. Playback was unverified. The fuel log and Maoer FM stopped reporting missing `epoll_pwait` and `__assert` imports. Both still reported `pthread_atfork`. KOReader was not rerun.

[Image smoothing](measurements/static-timings.tsv) follows the CPU protocol below. Native, AOTC and NDK Translation medians were 7.423, 10.173 and 9.102 ms on Android 16 QPR2 and 4.550, 9.893 and 16.572 ms on Android 17. Houdini was not rerun. The four-way comparison below uses an earlier build.

## What runs statically

- ScarletNX translates ELF executable segments using symbols, relocations, unwind metadata, control flow and additional jump table discovery. By default each library is compiled at load time before its constructors run. A later `dlopen` can still incur compilation.
- `aotc-prepare` builds objects in a separate process. `AOTC_MODE=load-only` rejects cache misses. Package installation does not invoke the tool automatically. Both processes need matching addresses, load order, inputs, CPU features and a private cache.
- Strict static mode rejects missing targets. The hybrid default can recover entries in already translated immutable ELF text. JNI stubs adapt calling conventions. These historical builds did not handle anonymous code. See [current runtime limits](HYBRID.en.md). The `ready` count covers known roots only. It cannot establish full indirect branch coverage.
- Changes include copied switch indices, link-relative targets, ELF string tables, timers, networking, regular expressions and checked formatting. Checks included Clang on 45 C translation units, ShellCheck and the device script fixture. A manual line-by-line review of the entire repository remains incomplete.

## Tencent YingYongBao

The batch runs in this table predate the LuaJIT change. Each linked revision opens the corresponding test run.

The [manifest](../tests/store/yingyongbao.tsv) pins package versions, SHA-256 hashes and certificate fingerprints. The first 139 packages form the original set. The remaining 151 are new. Each APK has a single native ABI, `arm64-v8a`. These runs used isolated Google APIs emulators with public DNS, HTTP and HTTPS access. Each package was assigned to one OS per batch, Android 16 QPR2 or 17. Repeat runs do not increase the unique count.

| Batch | Packages | ABI verified | Foreground | Library load | Tap | Resumed | Resumed after tap | Feature change | Crash logged | ANR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| [Initial](measurements/static-baseline.tsv) [7deef01](https://github.com/2026March7th/AOTC-NG/actions/runs/50612064453) | 139 | 131 | 38 | 100 | 26 | 11 | 2 | 0 | 108 | 4 |
| [Full](measurements/static-store.tsv) [7c83093](https://github.com/2026March7th/AOTC-NG/actions/runs/50616019420) | 290 | 286 | 120 | 191 | 76 | 51 | 15 | 2 | 202 | 12 |
| [Retest](measurements/static-final.tsv) [b85dcea](https://github.com/2026March7th/AOTC-NG/actions/runs/50618251143) | 174 | 163 | 70 | 99 | 45 | 27 | 6 | 2 | 125 | 6 |
| Of which 16 QPR2 | 84 | 80 | 33 | 49 | 23 | 12 | 5 | 1 | 60 | 4 |
| Of which 17 | 90 | 83 | 37 | 50 | 22 | 15 | 1 | 1 | 65 | 2 |
| New packages in retest | 151 | 141 | 57 | 78 | 35 | 24 | 5 | 2 | 109 | 4 |

Taps include ordinary privacy prompts, guest mode and feature controls. Resume requires the same process back in the foreground after Home without a detected crash or ANR. Feature change also requires at least 2% changed pixels after a feature tap. Permission dialogs or errors can meet that threshold. Crash logs include fatal errors in the target process and can overlap ANRs. Missing packages and runs without actionable UI remain in the totals. See the [method](../tests/store/README.md).

The [initial](measurements/static-baseline.tsv) and [full](measurements/static-store.tsv) runs shared 130 ABI-confirmed packages matched by version and OS. Packages with a recorded `NO_CODE` in the target process fell from 64 to 20. Crash logs fell from 108 to 85, same-process resumes increased from 11 to 23, and ANRs rose from 3 to 9. Host load and network responses varied between runs.

The retest included all 151 additions and 23 older packages. All 16 shards logged validated network connectivity. Eleven packages were unavailable. Crash records affected 125 packages, ANRs affected six and their union was 129. Of 27 same-process resumes, 21 showed a successful library load. Across three separate runs every one of the 290 packages had its ABI verified at least once. Best outcomes from different runs cannot be combined into a pass.

- Among 159 packages matched to the full run by version, OS and ABI, packages reporting a missing `__sprintf_chk` fell from 29 to zero. Packages with `NO_CODE` fell from 29 to 25. Same-process resumes increased from 25 to 27. Other failures remained after resolving that import.
- All 45 tapped packages in the retest included a privacy confirmation. Only two reached feature taps. The calligraphy dictionary displayed a list of works after Discover → Featured and resume. The PDF reader switched from Local files to Bookshelf and resumed to an empty shelf with a sign-in prompt. Reading a document was unverified. QQ Music only reached consent and resume.

## Media and reading

[Retained-data results](measurements/static-restarts.tsv) from [the dual-OS run on b85dcea](https://github.com/2026March7th/AOTC-NG/actions/runs/50617311107) cover a fresh launch and two force-stop restarts per app per OS. See also the [earlier NDK comparison](measurements/static-media.tsv).

- Bilibili 9.24.0 reached Accept on both first launches. Five of six attempts produced ANRs. The earlier missing target at `libsqliteJni.so+0x83da0` did not recur in these records after the switch fix. Playback remains unverified.
- Fanqie Changting 6.8.6.32 failed the foreground or focus checks on all six attempts. Even cache hits did not yield verified playback.
- **KOReader v2026.07.1** came from the official ARM64 release and is separate from the store counts. The previous static build exited at `libluajit.so+0x808b8`. For PLT calls to an imported `luaL_openlibs`, the linker now selects interpreter mode using the [LuaJIT C API](https://luajit.org/ext_c_api.html) only when the same provider exports `luaJIT_setmode`. LuaJIT interprets the Lua bytecode. ScarletNX statically translates the interpreter's ARM64 machine code. The bridge still rejects dynamic executable pages. Inlined, manually resolved or subsequently re-enabled JIT paths are outside this fix.
- [Reader build 397cb18](https://github.com/2026March7th/AOTC-NG/actions/runs/50618657338) used a synthetic 240-line text file on an offline Android 11 emulator with storage access granted. Screenshots from the [test script](https://github.com/2026March7th/AOTC-NG/blob/397cb18abc1898f1f966545069534051313f78cb/.github/reader-test.py) showed pages 1/15, 2/15, 1/15 and the reader menu. The same process stayed in the foreground with no recorded ANR. The stock control produced only a startup screenshot this time. The preceding stock control completed page turns. PDF, EPUB and other devices remain unverified.

## Preparation and execution

The reader build of `libaotc.so` has SHA-256 `6912e2d57a7a8a7bf24d2263c822bea7ea2bbd743c0e7dc9c6fa3d8075e02c99`, matching the file mounted in the reader emulator. That build covered probes on Android 11, 16 QPR2 and 17 plus reading on Android 11. **Batch app tests, real-library preparation and timings predate the LuaJIT change.** Each table identifies its own build.

The [b85dcea bridge](https://github.com/2026March7th/AOTC-NG/actions/runs/50617236983) has SHA-256 `de04f038d25f0e627232b1c1beea4d3314f60f2795d1454de6c15c26b81dc675`. [Separate-process probes](https://github.com/2026March7th/AOTC-NG/actions/runs/50618275896) passed on API 26, 36 and 37. Load-only rejected an empty cache. Preparation built four objects with `guest=0`. Load-only and default runs each hit four objects with no builds or missed dispatches and returned 42 from ARM64.

Selected libraries from the store APKs were `libsscronet`, `libbytehook` and `libmetasec_ml` for Fanqie Changting, and `libblkv`, `libbili_core`, `libignet` and `libijkffmpeg` for Bilibili. Both `aotc-prepare` invocations recorded `guest=0`. Counts include dependencies and the bridge bootstrap. Times measure tool execution without launching the applications.

| Source | Android | Cold builds | Cold time | Warm hits | Warm time |
| --- | --- | ---: | ---: | ---: | ---: |
| Fanqie Changting | 16 QPR2 | 7 | 22.146 s | 7 | 2.642 s |
| Bilibili | 17 | 9 | 17.931 s | 9 | 1.502 s |

## CPU comparison

The [benchmark](../tests/store/benchmark.sh) compiles the same C kernel for x86-64 and ARM64. Each of 12 calls runs 40 smoothing passes on a 256 × 256 image. All 12 checksums must match native. Times are medians of the last ten calls in milliseconds, lower is better. Compare within a row only. Timing starts after library loading and excludes cold compilation, app startup, UI, playback and sustained frame rates.

| [b85dcea](https://github.com/2026March7th/AOTC-NG/actions/runs/50618275896) | x86-64 | AOTC | NDK Translation | Houdini | AOTC / x86-64 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Android 16 QPR2 | 10.6056 | 5.1172 | 10.1876 | 7.1312 | 0.483 |
| Android 17 | 6.5438 | 8.7981 | 8.8153 | 7.6948 | 1.344 |

The last ten native calls on Android 16 QPR2 ranged from 1.70 to 47.72 ms, a spread larger than the differences between medians. On Android 17 the AOTC median was close to NDK Translation and slower than native and Houdini. On the store retest runners the same build took 0.555 and 2.238 times the native medians on Android 16 and 17 respectively. Those runners did not benchmark Houdini and the Android 16 NDK sample was incomplete.

[Samples and checksums](measurements/static-timings.tsv) cover multiple builds. The [pinned Houdini binaries](https://github.com/YHYxxc/vendor_intel_proprietary_houdini/commit/95e26fc3b261e480761c5e3994467131cef0e2f4) were used for comparison only. Failed initialization leaves an empty measurement and does not count as a win. VM load varies considerably. This single kernel cannot establish overall application speed.
