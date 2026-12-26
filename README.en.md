# AOTC-NG

[中文](README.md) · English · [Source review and crash evidence](docs/review/README.en.md)

AOTC-NG is an experimental Android NativeBridge for x86-64. ScarletNX compiles ARM64 ELF executable segments to x86-64 objects before each library’s constructors run. By default compilation happens on first library load. A separate `aotc-prepare` process can build those objects ahead of time for a load-only runtime. ART handles Java and Kotlin.

[Translation modes and limits](docs/HOW-TO-EDIT.en.md) · The default `hybrid` mode loads or builds a static object first. JIT recovery handles missing indirect entries only within translated, immutable ELF text. Set `AOTC_MODE=static` to disable recovery. Anonymous executable pages and self-modifying code remain unsupported.

**[120 apps on two images and nine performance comparisons](docs/review/round-1.en.md)** · [Earlier results](docs/STATIC-AOT.en.md). Initial launches may include compilation. Some apps fail during initialization, rendering or background work. ABI selection, a visible window and successful feature use are separate checks.

## Try the bridge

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
