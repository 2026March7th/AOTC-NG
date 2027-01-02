# AOTC-NG

[中文](README.md) · English · [Source review and crash evidence](docs/review/README.en.md)

AOTC-NG (Ahead-Of-Time Compilation, Next Generation) is an experimental open-source hybrid translation runtime for Android x86-64 using NativeBridge. ART handles Java and Kotlin. ScarletNX translates executable ARM64 ELF segments into x86-64 objects. The bridge loads the objects, publishes entry points and adapts calls between architectures.

By default compilation happens on first library load, before constructors run. The separate `aotc-prepare` tool can build objects before app startup. The cache key covers code, addresses, entry points and compiler configuration. The loader relocates and checks each object before making its entries callable.

[Translation modes and limits](docs/HOW-TO-EDIT.en.md) · The default `hybrid` mode loads or builds a static object first. The JIT handles missed entries in translated immutable ELF text and guest-owned private anonymous code pages. Writable executable pages use instruction-level checks. Patching loaded ELF text remains limited. Set `AOTC_MODE=static` to disable both dynamic paths. See [runtime scope and tests](docs/HYBRID.en.md).

## Test results

**[Round 9 activity launch test](docs/review/activity-test.en.md)** launched each of 4113 components across 119 installable pinned YingYongBao ARM64 apps on an Android 11 (API 30) x86-64 emulator and compared them with the previous `28fccf09` bridge (launch success 3106 against 3078). This is a new test separate from the [tests/store](tests/store/README.md) application regression and cannot be compared directly with rounds 1–8. Branch changes and validation are in the [Round 9 record](docs/review/round-9.en.md).

**[Round 8 on two Android releases](docs/review/round-8.en.md)** tested the `d07253b` prebuilt with 120 pinned YingYongBao apps per release. The [240 assignments](docs/measurements/daily-d07253b.tsv) include 13 incomplete results. [Action records](docs/measurements/actions-d07253b.tsv) distinguish consent, feature taps and verified navigation.

| Out of 120 | Android 16 QPR2 | Android 17 | Both |
|---|---:|---:|---:|
| Reached the foreground | 95 | 96 | 95 |
| Ran ARM64 and resumed in the same process without a crash or ANR | 66 | 64 | 58 |
| Feature tap changed the screen and met the recovery criteria above | 10 | 9 | 7 |
| Completed the defined navigation route and met the recovery criteria | 3 | 4 | 2 |

Among complete records shared with round 4, ARM64 recoveries increased by 9 on 16 QPR2 and fell by 3 on 17. ANRs on 17 rose from 7 to 11. Fanqie Listening passed the playback test on 16 QPR2 only. Bilibili video playback remains unverified. Repeated translations decreased on a large working set, with a slower first pass. See the report for conditions and raw samples.

**[Round 7 targeted tests](docs/review/round-7.en.md)** evaluated a loader candidate on Android 16 QPR2 and 17. That round retained the `85039f3` prebuilt and updated ANR thread attribution and PDF preview checks. This round did not repeat the 120-app suite.

- [Bilibili](docs/measurements/round-7-bili.tsv) reached the foreground and ran ARM64 code in all 12 candidate trials. Nine hit ANRs. Three resumed cleanly, including one verified tab round trip. Video playback remains unverified.
- [Xiaobai PDF](docs/measurements/round-7-pdf.tsv) passed preview, page turns, resume and shelf return on Android 17 in the final run of each build with the same driver. On 16 QPR2, main showed a partially gray page and the candidate crashed in OpenCV.
- [KOReader](docs/measurements/round-7-reader.tsv) matched all nine frames on each image with the candidate. Neither run recorded JIT dispatches or fills.

**[Round 6 targeted tests](docs/review/round-6.en.md)** used the `85039f3` prebuilt on Android 16 QPR2 and 17 x86-64 emulators. This round tested three ARM64 apps. Counts below refer to repeated runs or frames. The full 120-app suite was last run on an earlier build.

| App and check | Android 16 QPR2 | Android 17 |
|---|---:|---:|
| [Bilibili](docs/measurements/round-6-bili.tsv) · ARM64 execution and same-process resume without a crash or ANR | 3/8 | 4/8 |
| [Xiaobai PDF](docs/measurements/round-6-pdf.tsv) · Standard three-page preview, page turns and resume | 1/3 | 3/3 |
| [KOReader](docs/measurements/reader-85039f3.tsv) · Open a document, turn pages, use the menu and resume | All 9 frames matched | All 9 frames matched |

Bilibili reached the foreground on all 16 attempts and hit an ANR on nine. Of the 12 attempts using the new script, one per image verified a round trip between tabs and a successful resume. Video playback remains unverified. Xiaobai PDF showed a gray page and an OpenCV crash on 16 QPR2. Two separate trials with a longer wait on the bookshelf passed.

**[Round 5 interaction checks](docs/review/round-5.en.md)** revisited the [Round 4 baseline of 120 apps](docs/review/round-4.en.md) on `27df6ec`, including retries. Across both images, 59 apps resumed successfully and 57 of those also had confirmed ARM64 execution. Five met the additional requirement of at least a 2% screen change after tapping a feature control. A screen change alone cannot establish that a core feature works.

[All reports and source reviews](docs/review/README.en.md) · [Test samples and reproduction steps](tests/store/README.md) · [Earlier tests](docs/STATIC-AOT.en.md)

## Include the bridge in a system image

Place this checkout at `vendor/aotc-ng` in the Android source tree. Use an x86-64 test product that already advertises `arm64-v8a`. Remove the previous bridge configuration and add this line to the product makefile.

```make
$(call inherit-product, vendor/aotc-ng/aotc-ng.mk)
```

The [product configuration](aotc-ng.mk) selects the bridge and preparation tool. The [module definitions](Android.mk) install `/system/lib64/libaotc.so`, `/system/bin/aotc-prepare` and ARM64 data files in `/system/lib64/aotc/guest/`. The inventory excludes libraries handled by HLE and the original bridge's vDSO. Preparation is opt-in.

Run `(cd prebuilt && sha256sum -c SHA256SUMS)` and `python3 tests/system_image.py` first. The latter uses GNU Make to verify modules, properties and destinations. Build the target ROM, check for property conflicts and verify SELinux labels and startup on the resulting image. To roll back, revert the product configuration and rebuild or restore the previous image. The device scripts only manage backups created by the installer.

## Try the bridge on a test device

Start with the [probe APK](docs/BUILD.en.md) or [store app tests](tests/store/README.md) on a disposable x86-64 emulator. The probe calls the bridge directly without writing to the system partition.

`prebuilt/` contains the bridge, guest libraries and device scripts. Run `sha256sum -c SHA256SUMS` inside it to verify the files. The scripts require an ARM64-enabled test image with root and a remountable `/system`. Save a recoverable image snapshot first. Changing the system bridge can prevent apps or Android from starting.

1. Copy the **contents** of `prebuilt/` to `/sdcard/aotc-ng/` on the device.
2. In the device shell, run `su -c 'sh /sdcard/aotc-ng/scripts/install.sh'` and reboot on success.
3. Open an app with ARM64 libraries and run `su -c 'sh /sdcard/aotc-ng/scripts/verify.sh'`. See `/sdcard/aotc-ng-verify.txt` for the report.
4. To roll back, run `su -c 'sh /sdcard/aotc-ng/scripts/restore.sh'` and reboot. The script restores the first backup of `build.prop` and removes only installed libraries that still match the manifest. It stops if the backup is missing.

If `getprop ro.dalvik.vm.native.bridge` still reports the previous bridge after reboot, check the ROM's boot properties. The scripts leave the ramdisk intact.

## Development

- [Build and test](docs/BUILD.en.md) lists the pinned ScarletNX revision, NDK and commands.
- [Source guide](docs/HOW-TO-EDIT.en.md) explains APK loading, JNI, graphics, compilation and diagnostics.
- The [test manifest](tests/store/yingyongbao.tsv) pins each package, version, source and SHA-256 digest.

See [LICENSE](LICENSE) and [CREDITS.md](CREDITS.md). Third-party binaries in `prebuilt/guest/` retain their respective licenses.
