# AOTC-NG

中文 · [English](README.en.md)

AOTC-NG 是 Android x86-64 的实验性 NativeBridge。ScarletNX 按 ARM64 ELF 可执行段生成 x86-64 对象。默认在每个库首次加载时完成静态翻译，再运行构造器。也可以用 `aotc-prepare` 提前生成对象，让运行进程只加载已有对象。ART 继续负责 Java 和 Kotlin。

[翻译模式和限制](docs/HOW-TO-EDIT.md)　默认使用 `hybrid`。先加载或生成静态对象，遇到遗漏的间接跳转目标时，才在已翻译的只读 ELF 代码段内用 JIT 补编。可用 `AOTC_MODE=static` 关闭补编。匿名可执行页和自修改代码仍不受支持。

**[双系统 120 款应用和九项性能对照](docs/review/round-1.md)** · [历史测试](docs/STATIC-AOT.md)。首次启动可能需要编译代码。部分应用在初始化、图形渲染或后台线程中失败。选择了 ARM64、进入启动页、完成功能操作是三个独立的检查项。

[逐行审查清单与故障定位](docs/review/README.md) · [固定样本与复测方法](tests/store/README.md)

## 试用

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
