# 上一版 Android 11 实测

最新构建请看 [Android 16 QPR2 和 17 实测](ANDROID16-17.md)。

中文 · [English](RESULTS.en.md) · [逐包记录](measurements/arena.tsv) · [复测方法](../tests/store/README.md)

2026-12-20，Android 11 Google APIs x86-64，KVM、2 个虚拟 CPU、SwiftShader。每组使用独立的断网 Docker 容器和模拟器。16 组分别运行同版本 x86-64 包、系统 NDK Translation 和 AOTC。商店测试每次只安装一个应用，结束后卸载。测试按原签名和固定 SHA-256 选包，检查原生库的唯一 ABI 和安装后的 `primaryCpuAbi`。未安装可选 guest 目录，未修改 ROM。

[完整构建](https://github.com/2026March7th/AOTC-NG/actions/runs/50587376457)使用 NDK r26d，17 项产物检查、冷缓存和热缓存 APK 测试均通过。Clang 分析仓库内 44 个 C 文件，ShellCheck 检查脚本，两者均未报告警告。预构建包包含本轮编译的桥接库、沿用的 guest 库和设备脚本，共 101 个校验项。[21 个容器](measurements/mounted-bridges.tsv)挂载的桥接库摘要均为 `f262415980e71b0abfe05e698bf2292cd482980e007adb69cca4e9f2580d32be`。

## 商店样本

[主测试](https://github.com/2026March7th/AOTC-NG/actions/runs/50588244184)列出 175 个 F-Droid 包和 2 个应用宝包。含多款同系列 Flutter 游戏。表内只统计主测试，每个包按运行方式计一次。下方补测、KOReader、mpv 和自建探针均不增加样本数。

| 运行方式 | 核验 ABI | 输入 | 点击 | 输入后稳定 | 点击后稳定 | 稳定且有首帧 | 画面变化且稳定 | 崩溃日志 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| AOTC-NG | 176 | 152 | 123 | 147 | 118 | 128 | 99 | 16 |
| NDK Translation | 176 | 60 | 40 | 56 | 37 | 56 | 39 | 110 |
| 原生 x86-64 | 25 | 25 | 20 | 24 | 19 | 24 | 15 | 0 |

- 123 个点击包含 119 个命名控件和 4 个已知画布位置。另有 29 个手势。稳定要求操作前后有截图、同一进程保持前台且没有检测到该包崩溃或 ANR。启动页、动画和错误提示也可能满足这些条件。
- 118 个点击后稳定的应用中，100 个记录到 ARM64 库成功加载，87 个同时有首帧计时，其中 78 个画面明显变化。其余应用可能只运行了 Java 或 Kotlin。95 次发送返回键，52 个稳定样本回到与原画面近似的页面。
- 23 个主测试样本取得了指定功能的断言结果，均通过。Qalculate! 输入 `7+8=` 后新增结果 `15`。22 款游戏出现第一关标签、开始按钮消失且画面改变。Binary Puzzle 还确认了左上角空格变为 0，步数变为 1。其他操作不能据此认定为完整功能通过。

## 重点复测和未解决问题

- 哔哩哔哩 9.24.0 在主测试中下载超时。[七包复测](measurements/focus.tsv)确认其在 Android 11 上 2.649 秒显示访客提示。点击隐私政策后网页空白，按返回键恢复原画面。未接受协议或播放视频。[Android 14 抽查](measurements/api34.tsv)也能点击并返回，首帧 3.032 秒。
- [按包去重](measurements/coverage.tsv)只用[七包复测](https://github.com/2026March7th/AOTC-NG/actions/runs/50589050647)补入缺失的哔哩哔哩，其余条目保留主测试结果。合计 177 个 ARM64 包，153 个收到输入，148 个输入后稳定。124 个收到点击，119 个点击后稳定，其中 101 个有库加载证据，88 个还有首帧时间，79 个同时满足上述条件且画面明显改变。[应用宝单独重试](measurements/qq-retry.tsv)未参与合并。[本次重试](https://github.com/2026March7th/AOTC-NG/actions/runs/50589422509)中，哔哩哔哩再次返回访客提示，首帧 2.981 秒。番茄畅听在系统桥上完成滑动，在 AOTC 上仍崩溃。
- [三次逐包结果](measurements/rechecks.tsv)依次来自[首轮](https://github.com/2026March7th/AOTC-NG/actions/runs/50584822180)、[中间版本](https://github.com/2026March7th/AOTC-NG/actions/runs/50587087388)和主测试。146 个应用三轮均稳定，15 个三轮均出现崩溃日志。构建和操作脚本有变化，不能把三轮视为同一二进制的重复测试。

- 番茄畅听 6.8.6.32 在 Android 11 主测试中 2.400 秒显示首帧，随后在 `libsscronet.so+0x31f8ac` 触发 `GUEST_BRK`。Android 14 也出现跳转到 `0x4000` 的 `NO_CODE`。未完成收听。
- Yadaw 和 Renamite 报告获取 Application 实例时发生 Java 异常。Sokobang 仍有 `gethostbyaddr_r` 缺失。Local Material Notes 的 `getmntent_r` 和 `pthread_atfork` 调用仍未实现。部分应用还遇到无效跳转、系统接口不足或原生依赖缺失。
- `de.uwrplan.app` 的隐私链接进入 Chrome，`io.gitlab.derjosef.jigsaw` 进入系统权限界面，均未计入稳定。两款应用因受保护窗口单列，LibreCrate 截图失败。崩溃日志统计不能直接用作翻译器缺陷计数。

## 阅读和播放

- KOReader v2026.07.1 此前在[回归测试](https://github.com/2026March7th/AOTC-NG/actions/runs/50584822180)中耗尽共享代码区。修复后，打开 15 页文本、从第 1 页翻到第 2 页、返回并打开菜单均在同一进程完成。两张第 1 页截图的 SHA-256 相同，未见该包 ANR。这次验证覆盖短文档操作，长期反复改写代码仍可能增加内存。
- mpv 加载 ARM64 `libmpv.so`，本地 WAV 在 12 秒处暂停，恢复后进度达到 26 秒。Just Player 和 NekoVideo 播放本地 MP4，暂停再恢复后均继续前进。只有 Just Player 记录到 ARM64 `libffmpegJNI.so` 加载。phiola 在 AOTC 下保持停止，进度为零。[播放状态](measurements/arena-playback.tsv)

## 性能

[同机对照](measurements/fourway.tsv)和[计算原始数据](measurements/arena-timings.tsv)使用同一台临时模拟器。两个 ABI 从相同 C 源码编译，`-O2`，关闭自动向量化。对 256 × 256 图像执行 40 次整数五点平滑，核对 12 次校验和，去掉头两次后取中位数。Houdini 使用[固定版本和配套链接器](https://github.com/natsumerinchan/libhoudini-package/tree/4ff59840c8734603e3ebe525a6d2947bde6fef4e)，仓库不分发该软件。

| 执行方式 | 计算中位数 | 相对原生耗时 | Binary Puzzle 首帧 | 强停后重启 |
| --- | ---: | ---: | ---: | ---: |
| 原生 x86-64 | 1.6478 ms | 1.000× | 0.986 s | 0.679 s |
| Houdini | 2.6777 ms | 1.625× | 1.310 s | 1.188 s |
| AOTC-NG | 5.8034 ms | 3.522× | 9.691 s | 2.111 s |
| NDK Translation | 7.3263 ms | 4.446× | SIGILL | — |

另两组独立运行器的计算耗时比分别为原生的 1.82 和 1.29 倍，负载差异明显。主测试中只配对双方稳定、有首帧且 AOTC 有加载记录的同版本应用。逐包用 AOTC 首帧时间除以对照值，取中位数。对 NDK Translation 是 1.73 倍（27 个），对原生是 6.54 倍（13 个）。两个子集不同。

### 配对口径的敏感性

上面的 1.73 和 6.54 是在筛选后的子集上取的中位数，筛选条件会决定结果。下表用同一份[逐包记录](measurements/arena.tsv)重算，只改动一个条件：是否要求 AOTC 有库加载记录。

| 口径 | 对 NDK Translation | 对原生 x86-64 |
| --- | ---: | ---: |
| 双方稳定、有首帧、AOTC 有加载记录 | 1.764（27 个） | 6.538（13 个） |
| 双方稳定、有首帧，不要求加载记录 | 1.015（51 个） | 4.623（18 个） |

取消加载记录这一条件后，对 NDK Translation 的比值回到 1.015，即 AOTC 与系统桥的首帧时间在配对样本上没有差别。1.73 这一数字来自“AOTC 确实加载了 ARM64 库”这一条件本身，不是全部配对样本的结论。

配对子集对少数离群包敏感。27 个比值从 0.673 到 4.700，分布分成两段：12 个在 1.2 以下，1 个在 1.69，其余 14 个在 1.73 到 4.70 之间。去掉最慢的 3 个，中位数从 1.764 降到 1.431。去掉最慢的 5 个，降到 1.171。两个子集只有 2 个包重合（Qalculate! 和 Lotus），无法互相印证。

这与 [Android 16 和 17 的实测](ANDROID16-17.md)中的 0.973 和 0.989 一致：那里已经注明“这只反映幸存样本的首帧时间”。Android 11 的这批数据适用同样的限制。

与[上一版](https://github.com/YHYxxc/AOTC-NG/blob/0f319d6c6b05451c4fdf0232ed1d5f3691c23ddb/docs/RESULTS.md)匹配的 82 个有加载和首帧记录的稳定包中，本版与上版的首帧耗时比中位数为 0.644。两轮运行器和交互脚本有变化，无法把差异全部归因于引擎。当前实现按需编译并缓存对象，首启仍有编译和渲染开销。未测试持续帧率、耗电、登录、联网播放或 ARM32 兼容性。
