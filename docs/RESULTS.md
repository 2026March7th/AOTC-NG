# ARM64 应用实测

中文 · [English](RESULTS.en.md) · [逐包记录](measurements/store.tsv) · [复测说明](../tests/store/README.md)

2026-12-20，Android 11 Google APIs x86-64 模拟器，KVM、2 个虚拟 CPU、SwiftShader、断网 Docker。每组使用独立模拟器，先运行原生和系统桥对照，再将同一份 `libaotc.so` 挂载到系统桥位置并重启框架。未改写 ROM，未安装可选 guest 目录。

[完整构建](https://github.com/2026March7th/AOTC-NG/actions/runs/50577946733)使用 NDK r26d，通过 17 项产物检查和模拟器上的 JNI 与 NativeActivity 探针。桥文件 SHA-256 为 `7ba9a6a1980ff0853ee622d58becefcccdd500e5255f502357f97024a1a993bd`。Clang 静态分析覆盖 44 个 C 文件，本轮与 ShellCheck 均未报告警告。ARM32 运行情况未验证。

## 商店样本

[测试运行](https://github.com/2026March7th/AOTC-NG/actions/runs/50578628700)覆盖 136 个 F-Droid 包和 2 个应用宝包。样本包含多个同系列的 Flutter 游戏，不能代表整个应用市场。每个 APK 保留原签名，校验摘要和唯一原生 ABI。自建探针、KOReader 和 mpv 单独统计。

| 运行方式 | 核验 ABI | 输入操作 | 操作后稳定 | 稳定且有首帧记录 | 明显画面变化 | 崩溃日志 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| AOTC-NG | 137 | 123 | 119 | 103 | 67 | 11 |
| 系统 NDK Translation | 137 | 46 | 43 | 43 | 21 | 87 |
| 同版本原生 x86-64 | 25 | 25 | 24 | 24 | 16 | 0 |

上表是 12 组原始结果。哔哩哔哩下载超时，补测单列。稳定要求同一进程仍在前台、未发现目标包崩溃或 ANR 且有前后截图，包含 `observed` 和 `unchanged`。两款受保护界面仅操作可访问控件，单列为 `no-screenshot`。119 个稳定样本中，100 个有 ARM64 库加载记录，84 个同时有首帧记录，其中 54 个有明显画面变化。另有 16 个稳定样本未取得首帧计时，启动画面停滞也可能满足前台条件。

[首轮运行](https://github.com/2026March7th/AOTC-NG/actions/runs/50576800348)使用摘要前缀为 `86223871` 的构建，138 个包均验证 ABI，120 个完成输入，117 个稳定，55 个有明显变化，12 个有崩溃日志。[首轮逐包记录](measurements/initial.tsv)和[首轮四方对照](measurements/initial-comparison.tsv)保留了原始差异。复测增加首帧等待时间和按钮匹配，差异不能全部归因于引擎修改。

[应用宝补测](https://github.com/2026March7th/AOTC-NG/actions/runs/50579880518)单独保留[记录](measurements/retry.tsv)。哔哩哔哩 9.24.0 两次在 3.444 秒和 3.726 秒显示访客提示。点击隐私政策后打开应用内网页，两套桥均显示白页，未同意协议，未验证视频播放。[去重合并表](measurements/combined.tsv)仅用补测组 0 填补缺失的哔哩哔哩记录，合计 138 个 ARM64 包、124 个收到输入、120 个操作后稳定、68 个出现画面变化、11 个有崩溃日志。120 个稳定样本中有 101 个记录到 ARM64 库加载。

番茄畅听 6.8.6.32 的首帧用时 2.928 秒，随后 `CronetInit` 线程触发 `GUEST_BRK`。没有完成收听或登录。

其余失败包括 Yadaw 在加载 `libyadaw.so` 后跳入无效地址、Readme 找不到 `libreactnative.so`，以及部分应用依赖 Android 11 缺失的 Java 接口。Local Material Notes 首轮出现 `SIGBUS`，复测没有复现该信号，但仍停在启动页。崩溃计数是日志现象，不等于归因到某个翻译器的缺陷数。

`observed` 只代表同一进程保持前台且操作后画面变化超过空闲阈值。动画、网络错误和提示框均有可能触发。`loaded` 专指 AOTC 的成功加载日志。没有加载记录的界面可能只执行了 Java 或 Kotlin。`cold_ms` 缺失时保留启动超时，`display_ms` 单独记录稍后出现的 Android 首帧日志。

## 功能抽查

- [阅读与音频](https://github.com/2026March7th/AOTC-NG/actions/runs/50578671990)使用 KOReader v2026.07.1 打开 15 页文本，翻到第 2 页、退回第 1 页并打开菜单。同一进程中的两张第 1 页截图完全一致。首轮日志报告终端插件缺少 `grantpt`，补齐后本轮未再出现。未操作终端插件。mpv 2026-09-17 加载 ARM64 `libmpv.so`，播放本地 WAV 后在 12 秒位置暂停。
- [媒体操作](https://github.com/2026March7th/AOTC-NG/actions/runs/50578692332)使用本地测试图和正弦波。Just Player 和 NekoVideo 的 MP4 播放进度增加，暂停后恢复。仅前者记录到 ARM64 `libffmpegJNI.so` 加载，不能据此推断全部解码由翻译器完成。phiola 的 WAV 在两套桥上均停在 0 毫秒。[播放记录](measurements/playback.tsv)
- [同机对照](https://github.com/2026March7th/AOTC-NG/actions/runs/50578650319)中，Binary Puzzle 1.0.2 加载 `libflutter.so`，点击 Play 后进入第一关。AOTC 首帧 19.352 秒，强停后重启超时。Houdini 首帧 1.982 秒，原生 1.451 秒，系统 NDK Translation 触发 SIGILL。[对照记录](measurements/comparison.tsv)

## 计算耗时

同一台模拟器依次运行两个 ABI 的同源标量程序，完成 40 次 256 × 256 五点平滑。使用 `-O2` 并关闭自动向量化。核对全部 12 次校验和，舍弃前 2 次，取余下 10 次的中位数。下表只使用同一轮四方对照。[逐次数据](measurements/timings.tsv)

| 执行方式 | 中位耗时（毫秒） | 相对原生耗时 |
| --- | ---: | ---: |
| x86-64 | 3.6426 | 1.000× |
| Houdini | 3.7710 | 1.035× |
| AOTC-NG | 7.5463 | 2.072× |
| NDK Translation | 12.1140 | 3.326× |

Houdini 11.0.1b_z.38765.m 来自[固定版本的 Android 11 测试包](https://github.com/natsumerinchan/libhoudini-package/tree/4ff59840c8734603e3ebe525a6d2947bde6fef4e)。早期测试缺少配套链接器或依赖路径，初始化后崩溃，未计入性能数据。此处用配套 ARM64 链接器和依赖，仅在临时模拟器内配置 `/system/lib64/arm64/nb`。仓库不分发 Houdini。

两组独立复测中，AOTC 计算耗时分别为对应原生的 2.32 倍和 1.91 倍。不同运行器负载有波动。仅选双方均稳定、有首帧计时且 AOTC 记录到加载的同版本包，逐包计算首帧耗时比后取中位数。对照 NDK Translation 的 18 个包为 2.20 倍，对照原生的 11 个包为 9.71 倍。幸存样本较小，两个对照组的应用不同。

计算内核与应用启动测量的工作不同。首启还包括翻译、模块加载和渲染。未测持续帧率、功耗、登录或在线流媒体，结果不支持全应用兼容或接近原生的结论。
