# AOTC-NG

[中文](README.md) · English · [Source review and crash evidence](docs/review/README.en.md)

AOTC-NG (Ahead-Of-Time Compilation, Next Generation) is an experimental open-source hybrid translation runtime for Android x86-64 using NativeBridge. ART handles Java and Kotlin. ScarletNX translates executable ARM64 ELF segments into x86-64 objects. The bridge loads the objects, publishes entry points and adapts calls between architectures.

By default compilation happens on first library load, before constructors run. The separate `aotc-prepare` tool can build objects before app startup. The cache key covers code, addresses, entry points and compiler configuration. The loader relocates and checks each object before making its entries callable.

[Translation modes and limits](docs/HOW-TO-EDIT.en.md) · The default `hybrid` mode loads or builds a static object first. The JIT handles missed entries in translated immutable ELF text and guest-owned private anonymous code pages. Writable executable pages use instruction-level checks. Patching loaded ELF text remains limited. Set `AOTC_MODE=static` to disable both dynamic paths. See [runtime scope and tests](docs/HYBRID.en.md).

**[Round 4 results and limitations](docs/review/round-4.en.md)** · [Round 3](docs/review/round-3.en.md) · [Round 2](docs/review/round-2.en.md) · [Round 1](docs/review/round-1.en.md) · [Earlier tests](docs/STATIC-AOT.en.md). Initial launches may include compilation. With retries, 59 of the fixed 120 apps resumed on both images on `27df6ec`. Core features require separate verification. Candidate `3dc6ce9` was reverted after slower Android 17 static call measurements.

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
