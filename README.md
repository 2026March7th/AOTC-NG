# AOTC-NG

中文 · [English](README.en.md)

AOTC-NG（Ahead-Of-Time Compilation，Next Generation）是面向 Android x86-64 的开源混合翻译运行时，采用 NativeBridge 接口，仍在实验阶段。ART 继续负责 Java 和 Kotlin。ScarletNX 把 ARM64 原生库的可执行段静态翻译成 x86-64 对象，桥接层负责装载、分派和跨架构调用。

默认在库首次加载时完成静态翻译，再运行构造器。也可以用 `aotc-prepare` 在应用启动前生成对象。再次加载时，桥接层根据代码内容、地址、入口和编译配置匹配缓存，重定位并校验对象，再发布可调用入口。

[翻译模式和限制](docs/HOW-TO-EDIT.md)　默认使用 `hybrid`，以 ScarletNX 静态 AOT 为主。JIT 补编已翻译只读 ELF 中的遗漏入口，并按需翻译来宾申请的私有匿名代码页。可写可执行页逐条核验，修改已装载 ELF 仍有限制。用 `AOTC_MODE=static` 关闭动态路径。详见[混合运行时与验收](docs/HYBRID.md)。

## 测试进展

**[第九轮组件启动测试](docs/review/activity-test.md)** 在 Android 11（API 30）x86-64 模拟器上对 119 款可安装应用宝 ARM64 应用的 4113 个组件逐个启动，并与上一版 `28fccf09` 逐项对比（启动成功 3106 对 3078）。这是独立于 [tests/store](tests/store/README.md) 应用回归的新测试，结果不能与第 1–8 轮直接比较。本分支代码改动与验证见[第九轮记录](docs/review/round-9.md)。

**[第八轮双系统回归](docs/review/round-8.md)** 使用 `d07253b` 的预构建，对固定的 120 款应用宝应用各安排两组测试。[全部 240 条记录](docs/measurements/daily-d07253b.tsv)包含 13 组缺测。[点击记录](docs/measurements/actions-d07253b.tsv)区分了同意弹窗、点击功能控件和导航结果。

| 每列 120 款 | Android 16 QPR2 | Android 17 | 两边均满足 |
|---|---:|---:|---:|
| 进入前台 | 95 | 96 | 95 |
| 确认执行 ARM64 且原进程无崩溃、无 ANR 恢复 | 66 | 64 | 58 |
| 功能点击后画面变化且满足上述恢复条件 | 10 | 9 | 7 |
| 完成预定的导航路线且满足上述恢复条件 | 3 | 4 | 2 |

与第四轮共同有完整记录的样本中，16 QPR2 的 ARM64 恢复增加 9 款，17 减少 3 款。17 的 ANR 从 7 增至 11。番茄畅听仅在 16 QPR2 完成播放操作验证，尚未验证哔哩哔哩视频播放。大工作集的重复翻译减少，首次执行仍有退化。详见报告中的条件和原始样本。

**[第七轮专项复测](docs/review/round-7.md)** 在 Android 16 QPR2 和 17 上验证了对象加载器候选版。当时主线保留 `85039f3` 预构建，更新了 ANR 主线程识别和 PDF 预览检查。本轮未重跑 120 款应用。

- [哔哩哔哩](docs/measurements/round-7-bili.tsv)候选版 12 次均进入前台并执行 ARM64，9 次 ANR。3 次正常恢复，其中 1 次还验证了两个标签往返。未验证视频播放。
- [小白 PDF](docs/measurements/round-7-pdf.tsv)最后用同一脚本各测一次。Android 17 上两版都完成预览、翻页、恢复和返回书架。16 QPR2 上主线出现半灰页，候选版触发 OpenCV 崩溃。
- [KOReader](docs/measurements/round-7-reader.tsv)候选版在两套系统上各匹配 9 帧，均未记录到 JIT 分派或补编。

**[第六轮专项复测](docs/review/round-6.md)** 使用 `85039f3` 的预构建，在 Android 16 QPR2 和 17 的 x86-64 模拟器上复测了三款 ARM64 应用。下表按测试次数统计，未重跑全部 120 款。

| 应用与测试项目 | Android 16 QPR2 | Android 17 |
|---|---:|---:|
| [哔哩哔哩](docs/measurements/round-6-bili.tsv) · 确认 ARM64 执行，原进程无崩溃、无 ANR 恢复 | 3/8 | 4/8 |
| [小白 PDF](docs/measurements/round-6-pdf.tsv) · 标准三页原文预览、翻页及后台恢复 | 1/3 | 3/3 |
| [KOReader](docs/measurements/reader-85039f3.tsv) · 打开文档、翻页、菜单和恢复 | 9 帧全部匹配 | 9 帧全部匹配 |

哔哩哔哩 16 次均进入前台，9 次发生 ANR。采用新脚本的 12 次测试中，两套系统各有一次完成标签往返并恢复，尚未验证视频播放。小白 PDF 在 16 QPR2 出现过灰页和 OpenCV 崩溃。延长书架等待时间的两次试验均通过，单独计数。

**[第五轮点击核实](docs/review/round-5.md)** 复核了[第四轮 120 款应用基线](docs/review/round-4.md)（`27df6ec`，含补测）。两套系统都能恢复的有 59 款，其中 57 款同时确认 ARM64 执行。再要求功能控件点击后画面变化至少 2%，则有 5 款满足。画面变化本身无法证明核心功能可用。

[全部报告与审查记录](docs/review/README.md) · [固定样本与复测方法](tests/store/README.md) · [历史测试](docs/STATIC-AOT.md)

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
