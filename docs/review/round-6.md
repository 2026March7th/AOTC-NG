# 第六轮 · ART 诊断、启动等待与 PDF 原文预览

[English](round-6.en.md) · [审查清单](README.md)

本轮从 `c02118d` 开始，纳入协作者的 PR #3 后，以 `989face` 为提交基线。只复测与改动有关的路径。应用宝 120 款清单及历史成绩均未改动。

## 哔哩哔哩 9.24.0

[逐次数据](../measurements/round-6-bili.tsv)覆盖未登录状态下的应用宝 ARM64 包。每个 `run` 对应 [验证仓库的工作流](https://github.com/2026March7th/AOTC-NG/actions)，数字 1、2 表示同一 AVD 中先后卸载重装的顺序，`ndk` 表示替换系统桥接库前的原机镜像对照。两套 Google APIs x86-64 镜像分别为 36.1 和 37.0。开启联网和普通隐私弹窗处理。除另有标明外，AOTC 开启预编译及诊断计数。工具只记录测试机上的公开操作，未登录。

1. [首次诊断](https://github.com/2026March7th/AOTC-NG/actions/runs/52404688122)确定调用者是 `libbili_core.so`，调用方和被检查线程相同，两个布尔参数都为假。[第二次诊断](https://github.com/2026March7th/AOTC-NG/actions/runs/52407042455)确认输出参数精确匹配系统 `libc++.so` 的 `std::cerr`。此前的报告把这一类错误缩成了 `NO_CODE`。现在 `report.py` 单列 `platform_misses`，只公开库名和偏移，保留旧矩阵的 `bridge_errors` 格式。
2. [ART 接口](https://android.googlesource.com/platform/art/+/refs/heads/main/runtime/thread.h#386)要求调用方持有共享 mutator 锁。[平台实现](https://android.googlesource.com/platform/art/+/refs/heads/main/runtime/thread.cc#2387)还会保留待处理异常并返回线程输出顺序。适配层核对当前 VM 所属映像、精确函数入口、当前线程及标准流符号，使用 JNI 获取真实 Java 栈并写入标准错误。未把客体 C++ 对象传给 ART。其他流、跨线程检查、锁和暂停请求仍走未支持路径。格式与 ART 可能不同，进程主线程仅近似表示 ART 的高优先级线程，不支持重定向后的自定义 C++ 缓冲。
3. [真实 JVM 回归](https://github.com/2026March7th/AOTC-NG/actions/runs/52410473641)校验两次 65 层调用和同一异常对象。[带计数的试验版](https://github.com/2026March7th/AOTC-NG/actions/runs/52409859730)在 16 QPR2 读到 43 帧。首版 `4db95c1` 在[两核验证](https://github.com/2026March7th/AOTC-NG/actions/runs/52410742295)中 4 次启动共观察到 5 次完成，未再命中该入口的致命错误。4 次均发生 ANR，不能算日用通过。
4. 主线程栈显示 `DefaultGripper.trigger` 等待协程。在这四次中的三次，其他加载请求等候的 Java Runtime 锁由 `thread_ad` 持有，其栈位于 `Runtime.nativeLoad`。同一线程的日志可见 `libmsaoaidsec.so` 开始加载。一次[采样](https://github.com/2026March7th/AOTC-NG/actions/runs/52413116679)中，输出 Java 栈后约 17 秒内该线程累计调用至少 268,435,456 次桥接接口，多个采样窗口集中在 `sigismember64`。这是接口调用总数，不能当作单个函数的准确计数。
5. [四核复测](https://github.com/2026March7th/AOTC-NG/actions/runs/52413461092)有 3/4 次无崩溃、无 ANR 且同进程恢复，NDK Translation 为 1/2。两核 NDK 对照为 0/2。样本小、顺序固定，联网内容和宿主负载会变化，不能归因于核数或据此比较性能。复看 Android 17 截图发现临时翻译提示里的 `Settings` 已消失，触点落在视频卡片上。恢复时可见缓冲提示。记录为点击尝试，未证明进入设置或播放成功。

## 线程信号与启动等待

[信号计数试验](https://github.com/2026March7th/AOTC-NG/actions/runs/52415111121)在 Android 17 的一个工作线程中观察到 134,217,728 次成员查询，未记录非法参数。最后一个采样区间查过信号 1–63，无一次命中。这个现象促使检查信号掩码继承，尚不能证明与 ANR 有因果关系。该次 16 QPR2 下载超时（curl 28），无有效启动。另有一次[模拟器任务失败](https://github.com/2026March7th/AOTC-NG/actions/runs/52412074261)，两个分片均没有应用运行记录。表中仅包含实际运行的哔哩哔哩样本。

Android 宿主线程首次进入客体时，未指定继承掩码与明确继承空掩码共用了零值。修复后前者读取当前线程掩码，后者仍按客体父线程的选择。测试从独立宿主线程阻塞 SIGWINCH，经过 critical JNI 跳板确认继承，再清空虚拟掩码并创建客体子线程，返回后复核宿主掩码。[修复前](https://github.com/2026March7th/AOTC-NG/actions/runs/52415471686)在 API 36.1 的 load-only 探针失败。[修复版 85039f3](https://github.com/2026March7th/AOTC-NG/actions/runs/52415530556)通过 Android 11、16 QPR2 和 17 探针及打包。NativeBridge 接口、翻译模式和 JIT 策略未改。

| 85039f3 哔哩哔哩 | 16 QPR2 恢复 | 17 恢复 | 观测到的 ANR |
|---|---:|---:|---:|
| 2 核，开启统计，原点击脚本 | 0/2 | 1/2 | 3/4 |
| [2 核，关闭统计，核实标签](https://github.com/2026March7th/AOTC-NG/actions/runs/52417451110) | 0/2 | 0/2 | 4/4 |
| [4 核，开启统计，核实标签](https://github.com/2026March7th/AOTC-NG/actions/runs/52417226336) | 1/2 | 2/2 | 1/4 |

第一行的三次 ANR 都经过 `DefaultGripper.trigger`，其中两次没有观察到 ART 输出。一次在 `libignet.so` 的加载期间，静态缓存命中仍用时 3,556.8 ms（804,352 个入口）。同轮还观察到 `libjnirtk.so` 查找失败，正常恢复的样本也有此记录。下一步需拆分缓存对象读取、重定位和入口发布的耗时。关闭统计后无法核实 ARM64 分派次数，上表也没有隔离脚本差异。

[界面观测](https://github.com/2026March7th/AOTC-NG/actions/runs/52415853303)用于选择控件，未进行功能点击。新脚本仅在固定版本的英文首页核对两个标签、父容器、选中状态和焦点。四核组 Android 17 的两次均确认切到 Trending，其中一次又确认回到 For You 且同进程恢复。另一次的返回未核实。16 QPR2 有一次停在生日页。最终又加入显式生日页保护，用 19 份层级快照离线复测，只有一个首页匹配。未操作生日、账号或付费控件。下表另列预编译试验。

### 预编译清单交叉试验

[同一镜像分别重装两次](https://github.com/2026March7th/AOTC-NG/actions/runs/52418139030)，四核、开启统计，系统间反转顺序。测试清单末尾追加 `imagepipeline nirvana apkpatch ijksdl ijkffext ijkplayer chronos`，没有改变程序的加载和执行路径。下表时间为毫秒。冷启动计时不含安装后的预编译。应用内编译时间跨进程累加，不能直接等同于前台等待。

| 系统和顺序 | 清单 | 预编译 | 冷启动 | 现场静态编译次数 | 累计编译时间 | 结果 |
|---|---|---:|---:|---:|---:|---|
| 16 QPR2 第一次 | 扩展 | 27,810 | 4,672 | 0 | 0 | 两次标签切换和恢复均通过 |
| 16 QPR2 第二次 | 原版 | 14,996 | 2,678 | 5 | 5,648.541 | 恢复，停在生日页 |
| 17 第一次 | 原版 | 25,791 | 3,128 | 5 | 6,854.744 | 恢复，停在生日页 |
| 17 第二次 | 扩展 | 20,332 | 3,117 | 0 | 0 | ANR |

扩展清单的预编译对象从 30 个增加到 36 个。没有稳定的冷启动或恢复收益，保留原清单。每种组合仅一次，且页面内容、运行时长、进程数不同。

汇总时在 TSV 筛选 `bridge_sha256` 等于下文最终摘要的 16 条记录，包含上述不同配置。两系统各 8 次均观察到前台，16 QPR2 有 3 次、17 有 4 次同时满足 `arm64=True` 与 `recovered=True`。其余 9 次均记录 ANR，未记录崩溃。12 次采用新标签脚本的安装中，两系统各一次满足 `tab_roundtrip=True` 和同进程恢复。未确认播放。这里统计的是同一款应用的尝试次数，不能外推到 120 款清单。表中 `-` 表示未采集、不适用或未发现对应记录。日志统计只反映捕获到的事件。

## 小白 PDF 阅读器 5.13.0

[逐次记录](../measurements/round-6-pdf.tsv)包括调试步骤、对照、缺测和失败。最初外部存储 URI 触发权限错误。新增的离线测试 APK 只向目标应用授予一份三页 PDF 的临时只读权限。取消云端重排，打开书架的「切边设置」查看原版。固定 720×1280、密度 280，截取 `(158,130)–(562,748)`，对 RGB 字节计算 SHA-256。只有页序 1、2、3、2、切后台恢复到 2、再到 3 并返回书架，原进程仍在、ARM64 分派有增量且无故障记录才通过。这条路径未验证普通阅读界面、搜索、编辑或保存。

| 运行 | 16 QPR2 | 17 |
|---|---|---|
| [首次严格校验](https://github.com/2026March7th/AOTC-NG/actions/runs/52412430153) | 通过，+474,572 | 下载超时 |
| [正式工作流](https://github.com/2026March7th/AOTC-NG/actions/runs/52413374174) | OpenCV 崩溃 | 通过，+465,016 |
| [两核对照](https://github.com/2026March7th/AOTC-NG/actions/runs/52414694144) | OpenCV 崩溃 | 通过，+466,801 |
| [四核对照](https://github.com/2026March7th/AOTC-NG/actions/runs/52415808260) | 通过，+483,134 | 通过，+469,003 |
| 85039f3 两核 | 通过，+474,732 | 通过，+466,461 |
| 85039f3 四核 | 第一页灰屏，页图不匹配 | 通过，+469,089 |
| [85039f3 四核，延长观察](https://github.com/2026March7th/AOTC-NG/actions/runs/52418537563) | 通过，+467,914 | 通过，+480,408 |
| [上游正式复跑，85039f3 两核](https://github.com/YHYxxc/AOTC-NG/actions/runs/52419844308) | OpenCV 崩溃 | 通过，+465,405 |

延长观察组在进入切边设置前每两秒采样一次书架，共五次，放宽预览等待上限，保留全部原有页图断言。两套系统的五张缩略图均一致，六个预览页面都在首次取样时匹配。样本不足以确认灰页起因，默认脚本未延长等待。最终版标准流程 4/6 通过（16 QPR2 为 1/3，17 为 3/3），延长观察另计 2/2。上游 16 QPR2 在第一页失去焦点，工作线程抛出下述异常，随后记录 `GUEST_ABORT at libc++_shared.so+0xa24dc` 和 SIGABRT。该偏移是中止位置，空图的来源尚未定位。

表中数字是 AOTC 进程在本次预览期间新增的分派次数，包含后台工作。前四行用 `4db95c1`。在两核对照中，16 QPR2 的 NDK Translation 重启测试和 AOTC 都遇到 OpenCV 4.12.0 的 `color.cpp:199 !_src.empty() in function 'cvtColor'`。17 的 NDK 重启测试匹配六张页图。四核 NDK 重启时两套系统均未匹配第一页。NDK 首启离开前台，对照需要重启且没有 AOTC 分派计数，不能据此排除翻译层问题。只有 `verified_aotc=True` 代表完整 AOTC 预览通过。早期 `feature-observed` 只记录通用界面变化，`X` 表示页图未匹配。

复现时在 [Compatibility 工作流](../../.github/workflows/compatibility.yml) 选择 `document`，使用默认双镜像和隔离测试环境。上游复跑使用 `online=true` 和 `offline_dialogs=true`，后者允许点击普通隐私提示。脚本在失败时保留截图，下载的 APK 和线上内容不进仓库。仅复测 KOReader 可选 `koreader`。两版的双系统离线 240 行文件回归均匹配每组 9 个画面，包括连续前后翻页、菜单、后台恢复和恢复后翻页，JIT 分派和补编均为零。详见 [4db95c1](../measurements/reader-4db95c1.tsv) 和 [85039f3](../measurements/reader-85039f3.tsv)。

## 集成与审查

完整预构建共 103 个文件，102 项摘要已复算。最终 `libaotc.so` 的 SHA-256 为 `ea93c841115fe5fe3fa5b210ca230adfc991c6ac271876687b2425984779e3c3`。仅此库及其摘要相对上轮发生变化。86 个商店测试和 5 个审查脚本测试通过。[上游 CI](https://github.com/YHYxxc/AOTC-NG/actions/runs/52419758555) 在 `e9831d8` 上通过全部 6 项检查。审查账本新增 21 条记录，涉及 20 个源码文件，当前版本对应 3,087 行。按 Git blob 去重后，累计从 12,728/37,481 到 13,069/38,175（34.23%）。未全量重跑 120 款应用，未重新比较 Houdini 和原生速度。
