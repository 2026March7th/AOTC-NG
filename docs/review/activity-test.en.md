# Activity launch test notes

[中文](activity-test.md) · [Round 9 record](round-9.en.md) · [Per-activity results](../measurements/activity-fa1e8cc4.tsv)

This is a separate component-level activity launch test, recorded apart from the repository's `tests/store/` application regression ([rounds 1–8](README.en.md)). The original tests check consent dialogs, feature taps, navigation and playback inside app flows; this test only launches each component from the manifest and classifies the outcome from logs. It does not show that app features work. It is not a result of the original 120-app regression and must not be merged or compared directly with the round 1–8 numbers.

## Environment and method

- Device: Android 11 (API 30) x86-64 emulator, 720x1280, 280 dpi, animations and heads-up notifications off, screen kept on.
- Samples: the pinned Yingyongbao ARM64 packages in [daily120.tsv](../../tests/store/daily120.tsv). `com.microsoft.office.word` fails to install on API 30 with `INSTALL_FAILED_OLDER_SDK`; the remaining 119 apps provide 4113 testable components.
- Bridges: base `28fccf0992aa` compared per component with this branch's `fa1e8cc42b2a` (commits `49cbc34`, `8c808d1`); `4cbd9972` (commit `e302d8b`, with the `__cmsg_nxthdr` fix) was retested on 8 packages.
- Components: `aapt2 dump xmltree --file AndroidManifest.xml` reads each APK's `activity` and `activity-alias` entries; only exported or launcher components are taken, aliases resolve to the target activity and duplicates by target are removed.
- Procedure: run `am start --user 0 -n <package>/<component>` for each component. If the app is not running, `am force-stop` first (cold, 55 s limit), otherwise warm (15 s limit). Logcat buffers `main`, `system` and `crash` are captured from the device timestamp, combined with `mResumedActivity` / `topResumedActivity` from `dumpsys activity activities`.
- Status priority: `launch-error` (`am start` reports a missing component or permission error) > `crash` (`aotc-fatal`, `Fatal signal`, `FATAL EXCEPTION` or a process crash line in the log) > `anr` (`ANR in <package>` for the current component) > `crash-loop` (`Process <package> has died` at least twice in the same log) > `died` (exactly once) > `permission` (foreground is the permission controller or installer) > `finished` (the component finishes itself and no package activity remains) > `timeout` (no display or foreground before the deadline) > `dead` (process gone and not displayed) > `ok` (everything else, including displayed or foreground).
- The `test_app.py` script, raw JSONL and filtered logs stay in the test run directory and are not committed; the repository holds the [per-activity comparison](../measurements/activity-fa1e8cc4.tsv) (4113 rows with both statuses plus `fa1e8cc4` time, AOT build count and milliseconds, and `died` count) and this note.

## Results (`fa1e8cc4` against `28fccf09`)

| Status | `28fccf09` | `fa1e8cc4` |
|---|---:|---:|
| `ok` | 2738 | 2754 |
| `finished` | 340 | 352 |
| `crash` | 703 | 676 |
| `launch-error` | 98 | 98 |
| `died` | 71 | 71 |
| `crash-loop` | 148 | 148 |
| `anr` | 11 | 9 |
| `timeout` | 4 | 5 |

- Launch success (`ok` + `finished`): 3106 against 3078, up 28.
- Apps whose components all launched: 29 against 29. `com.qiyi.video.lite` joined (was 35 `ok` + 1 `anr`); `com.zhihu.android` left (`StageTwoSafeBootActivity` changed from `ok` to `died`).
- Per-activity changes: 81 improved, 53 worsened, 37 `ok`/`finished` swaps and one ANR that became a crash (`com.lemon.lv`, `DeeplinkActivity`); no added or missing components.
- Improvements concentrate in `com.baidu.baidutranslate` (33: all 36 were `crash`, now 31 `ok` + 2 `finished` + 3 `crash`), `com.youku.phone` 8, `com.tudou.android` 7, `com.baidu.searchbox` 6.
- The 53 regressions break down into 33 Java exceptions (22 `ClassNotFoundException`, 7 `NullPointerException`, the rest `Theme.AppCompat`, `IllegalStateException`, `ExceptionInInitializerError` and others), 10 `libsgmainso` `DaemonThread-6` crashes, 6 `died` without a Java exception, 3 ANR and 1 `timeout`.

## Failure classification

### `libsgmainso` `DaemonThread-6`

Youku (`com.youku.phone`), Tudou (`com.tudou.android`), Ledongli (`cn.ledongli.ldl`), Aliyun Drive (`com.alicloud.databox`) and others crash on `DaemonThread-6`; the new-bridge logs contain 56 such crashes. Tombstones show `signal 11 (SIGSEGV), code 128 (SI_KERNEL), fault addr 0x0` (another sample has `code -6 (SI_TKILL)`). At the crash `rip=0x7dd255eaef5f`, backtrace `#00 pc 0x7d7f5f /memfd:snx-jit-code`; `rax=rdx=0x40002f5688`, and `rdi=rbp=0x776a000000002101` is non-canonical.

- Guest address `0x40002f5688` minus base `0x40000000` gives offset `0x175688` in `libsgmainso-6.8.260602.so`. The guest sequence there contains `ldrh w12,[x21,#0x10]!`, `ldr x11,[x23,x12,lsl#3]`, `br x11`; the matching x86-64 translation ends its indirect dispatch after `mov %rdi,0x8(%r15,%rsi,1)`, where the table entry yields the non-canonical target.
- `llvm-readelf` reports corrupt section headers in this library: `SHT_DYNSYM` index 3 has offset `0xffffffffffffffff`, `SHT_DYNAMIC` index 19 is not at the start of the `PT_DYNAMIC` segment, and `SHT_RELA` index 9 has `sh_size` 16, not a multiple of 24. Section headers give 0 relocation entries; only `PT_DYNAMIC` / `DT_RELA` can supply them.
- Conclusion: the library (Alibaba SecurityGuard) has broken section headers and an abnormal indirect branch table entry; this is classified as heavy library-side obfuscation and this branch does not change `x64_codegen.c` / `a64_x64.inc`. Continuing would need an unpacked vendor library or upstream confirmation of this indirect-branch rewrite path.

### `com.le123.ysdq`

All 27 components `crash`. The process loads `/data/data/com.le123.ysdq/.jiagu/libjiagu_64.so`, then `[LOAD] enter libjgdtc.so` reports `[LOAD] FAIL library "libjgdtc.so" not found` and `com.stub.StubApp.interface5` throws `UnsatisfiedLinkError`. The APK (6286 entries, 44 arm64 libraries) does not contain `libjgdtc.so`, and neither does `prebuilt/guest/lib64/arm64/`; `com.gstarmc.android` shares the same packer and requests it but its activity stays `ok`. Classified as a missing packer library inside the package; not forged in the bridge.

### `cn.wps.moffice_eng`

Of 108 components, 86 are `ok`, 2 are `launch-error` (`a` and `doc2longpic_activity` are nonexistent component names) and 20 `Presentation*` are `died`. Logs show these activities start in `cn.wps.moffice_eng:presentation*` child processes, where loading reports `[LOAD] FAIL library "libwlog.so" not found` with no Java exception and the foreground returns to the main process home. The APK (22011 entries, 53 arm64 libraries) and `prebuilt/guest` have no `libwlog.so`; the base `28fccf09` has identical counts. Classified as missing optional native libraries in the child process.

### Other unchanged app-side crashes

All 16 components of `com.eco.global.app` `crash` on both bridges: after loading `/data/user/0/com.eco.global.app/files/.ss/l3b53f500.so` and running `JNI_OnLoad`, the log shows `aotc-fatal: NO_CODE pc=0xdead14f4 LR=0x0`, a jump to a sentinel address, classified as the app's packer behavior. 19 components of `com.handsgo.jiakao.android` request `libxloader_x86.so`, which is absent from the APK (only `libxloader.so` is present); `libPresetPartner.so`, `libai-entry.so`, `libttopenssl.so` and others requested by `com.sohu.sohuvideo` and other apps are likewise absent from both the APK and `prebuilt/guest`, which is missing app-private libraries, not a system library issue.

## Targeted retest (`4cbd9972`)

Retested 508 components in 8 packages on `4cbd9972`: `com.baidu.baidutranslate`, `com.zhihu.android`, `com.jdd.motorfans`, `com.qiyi.video.lite`, `com.growing.topwidgets`, `com.baidu.searchbox`, `com.alicloud.databox` and `com.youku.phone`. The logs contain no `aotc-fatal` and no `[missing]` HLE symbols.

- Same status counts as `fa1e8cc4`: `com.zhihu.android`, `com.qiyi.video.lite`, `com.growing.topwidgets`; `com.baidu.baidutranslate` has the same counts (31 `ok` / 2 `finished` / 3 `crash`) with 6 components swapping between `ok` and `crash`.
- `com.jdd.motorfans`: 20 `ok` / 2 `crash` / 1 `anr` (was 19 / 2 / 1 plus 1 `finished`).
- `com.baidu.searchbox`: 57 `ok` / 5 `finished` / 4 `crash` / 1 `died` (was 64 / 1 / 0 / 1 plus 1 `anr`); 4 `FileManager*` components changed from `ok` to `crash` on an app null-pointer exception.
- `com.alicloud.databox`: 42 `ok` / 3 `finished` / 19 `crash` / 26 `launch-error` (was 42 / 3 / 18 / 26 plus 1 `died`).
- `com.youku.phone`: 26 `ok` / 81 `finished` / 68 `crash` (was 27 / 82 / 66).

All 38 status changes lie among `ok`, `finished`, `crash`, `died` and `anr` and come from app-side variation such as app Java exceptions or native-thread crashes (`DaemonThread-6`, `WeexJSBridgeThr`); no new bridge-induced error was observed.
