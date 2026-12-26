# AOTC-NG

中文 · [English](README.en.md)

AOTC-NG（Ahead-Of-Time Compilation，Next Generation）是面向 Android x86-64 的开源混合翻译运行时，采用 NativeBridge 接口，仍在实验阶段。ART 继续负责 Java 和 Kotlin。ScarletNX 把 ARM64 原生库的可执行段静态翻译成 x86-64 对象，桥接层负责装载、分派和跨架构调用。

默认在库首次加载时完成静态翻译，再运行构造器。也可以用 `aotc-prepare` 在应用启动前生成对象。再次加载时，桥接层根据代码内容、地址、入口和编译配置匹配缓存，重定位并校验对象，再发布可调用入口。

[翻译模式和限制](docs/HOW-TO-EDIT.md)　默认使用 `hybrid`，以 ScarletNX 静态 AOT 为主。JIT 补编已翻译只读 ELF 中的遗漏入口，并按需翻译来宾申请的私有匿名代码页。可写可执行页逐条核验，修改已装载 ELF 仍有限制。用 `AOTC_MODE=static` 关闭动态路径。详见[混合运行时与验收](docs/HYBRID.md)。

**[第四轮实测与限制](docs/review/round-4.md)** · [第三轮](docs/review/round-3.md) · [第二轮](docs/review/round-2.md) · [首轮](docs/review/round-1.md) · [历史测试](docs/STATIC-AOT.md)。首次启动可能需要编译代码。在 `27df6ec` 的固定 120 款应用中，含补测有 59 款在两套系统上都能回到前台。核心功能仍须单独验证。候选版 `3dc6ce9` 在 Android 17 的静态调用复测中变慢，已回退。

[逐行审查清单与故障定位](docs/review/README.md) · [固定样本与复测方法](tests/store/README.md)

## 编入系统镜像

将仓库放在 Android 源码树的 `vendor/aotc-ng`。在已声明 `arm64-v8a` 的 x86-64 测试产品中移除原桥接配置，在产品 makefile 中加入以下一行。

```make
$(call inherit-product, vendor/aotc-ng/aotc-ng.mk)
```

[产品配置](aotc-ng.mk)选择桥和预编译工具。[模块定义](Android.mk)安装 `/system/lib64/libaotc.so`、`/system/bin/aotc-prepare` 和 `/system/lib64/aotc/guest/` 下的 ARM64 依赖。仅打包清单中的客体数据，排除 HLE 接管的库和原桥的 vDSO。工具按需调用，不会自动扫描或编译所有应用。

先执行 `(cd prebuilt && sha256sum -c SHA256SUMS)` 和 `python3 tests/system_image.py`。后者用 GNU Make 验证模块名、属性和目标路径。仍需在目标 ROM 上构建镜像、检查属性冲突和 SELinux 标签并实测启动。回退时恢复产品配置并重建或刷回原镜像。设备脚本只管理脚本安装的备份。

## 在测试设备上试用

建议先在可丢弃的 x86-64 模拟器上运行[测试 APK](docs/BUILD.md)或[商店应用测试](tests/store/README.md)。测试 APK 可直接调用桥，无需写入系统分区。

`prebuilt/` 包含桥接库、ARM64 依赖和设备脚本。可在该目录执行 `sha256sum -c SHA256SUMS` 核对文件。设备脚本仅适用于已启用 ARM64 ABI、具备 root 权限且允许重新挂载 `/system` 的测试镜像。请先保存可恢复的整机快照。更换系统桥可能导致应用或系统无法启动。

1. 将 `prebuilt/` 的**内容**复制到设备的 `/sdcard/aotc-ng/`。
2. 在设备终端执行 `su -c 'sh /sdcard/aotc-ng/scripts/install.sh'`，成功后重启。
3. 打开含 ARM64 库的应用，执行 `su -c 'sh /sdcard/aotc-ng/scripts/verify.sh'`。结果保存在 `/sdcard/aotc-ng-verify.txt`。
4. 回退时执行 `su -c 'sh /sdcard/aotc-ng/scripts/restore.sh'` 并重启。脚本恢复首次安装前的 `build.prop`，仅清理清单中摘要仍一致的库。没有备份时会停止。

若重启后 `getprop ro.dalvik.vm.native.bridge` 仍显示旧桥，请检查 ROM 启动时的属性来源。脚本不改写 ramdisk。

## 开发

- [构建和验证](docs/BUILD.md)包含固定版本的 ScarletNX、NDK 和测试命令。
- [源码导览](docs/HOW-TO-EDIT.md)介绍 APK 加载、JNI、窗口、编译缓存和故障定位。
- [应用宝样本](tests/store/yingyongbao.tsv)按包名、版本、来源和 SHA-256 固定。

代码许可见 [LICENSE](LICENSE) 和 [CREDITS.md](CREDITS.md)。`prebuilt/guest/` 中的第三方二进制沿用各自的许可。
