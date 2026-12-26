# 第二轮双系统回归

[English](round-2.en.md) · [方法与复核命令](../../tests/store/README.md) · [逐行记录](ledger.tsv)

## 98cd331 混合运行时

[构建和探针](https://github.com/2026March7th/AOTC-NG/actions/runs/51981296564)通过两个系统。完整包 103 件，`libaotc.so` 的 SHA-256 为 `9e12f8d1d547b4cab11b1ad2bbe3f1715dcbc4e975f0c09e03b2d3ae4fe050a7`。[同机调用测试](../HYBRID.md)独立于应用回归。

| [固定分配](../measurements/daily-98cd331.tsv) | 前台 | 原进程恢复 | 恢复且有 ARM64 分派 | 崩溃 | ANR | 缺包 | 安装失败 | 缺日志或 PID |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 16 QPR2 | 83 | 51 | 49 | 20 | 18 | 13 | 5 | 2 |
| 17 | 95 | 66 | 64 | 24 | 11 | 3 | 0 | 1 |

[首轮 240 份分配](https://github.com/2026March7th/AOTC-NG/actions/runs/51982713415)包含 24 份缺测。48 款在两边均能原进程恢复。番茄畅听只在 16 QPR2 通过播放断言。哔哩哔哩在 16 QPR2 发生 ANR，17 缺包。KOReader 另计，[两边的文档、回翻、菜单及恢复](../measurements/reader-98cd331.tsv)均通过[逐页比对](https://github.com/2026March7th/AOTC-NG/actions/runs/51984693580)。

与 `986dc07` 比较时，两版任一缺包、安装失败、缺日志或进程号的应用与系统组合均排除，保留崩溃和 ANR。16 QPR2 可比 99 组，恢复 33 → 50，崩溃 47 → 20，ANR 12 → 18。17 可比 115 组，恢复 39 → 65，崩溃 51 → 24，ANR 9 → 11。旧版 48 条读取 `0xc` 的记录对应 47 组，其中 44 组本次可测，均有匿名页分派，30 组恢复。[本轮同类故障表](../measurements/faults-98cd331.tsv)只有表头，尚不能确认缺测样本或所有崩溃都已修复。

分别有 38 和 46 组记录到动态页执行。v4 的静态分派占比为 99.639% 和 97.819%，包含匿名代码的分母与 v3 不同。17 的 `com.tencent.tmgp.supercell.hayday` 单独产生 25,375,242 次动态分派。以上只统计可读取的进程计数器。

### 98cd331 缺测补跑和同机对照

[补跑](https://github.com/2026March7th/AOTC-NG/actions/runs/51985746999)仅覆盖首轮缺包、安装失败、缺日志或进程号的 [24 组](../measurements/retry-98cd331.tsv)。不替换首测文件。只用补跑填补这些位置后，两边各 96 款到达前台。16 QPR2 有 61 款恢复、23 款崩溃、18 款 ANR，17 有 66 款恢复、24 款崩溃、12 款 ANR。两边均缺两个安装包和一个进程号。哔哩哔哩在 17 也发生 ANR。旧版的 47 组同类故障均观察到动态分派，32 组恢复，未再检出匹配的 `0xc` 崩溃记录。

[Intel 宿主对照](https://github.com/2026March7th/AOTC-NG/actions/runs/51984253720)为每个系统随机排列四种运行环境并分别重启。对[九项计算任务](../measurements/workloads-98cd331-matched.tsv)逐项取 12 个样本中后 10 个的墙钟耗时中位数，再对比值取几何平均。保留 864 个样本。小于 1 表示 AOTC 耗时更短。

| 系统 | AOTC / 原生 | AOTC / NDK Translation | AOTC / Houdini |
| --- | ---: | ---: | ---: |
| 16 QPR2 | 1.2565 | 0.4884 | 0.5979 |
| 17 | 1.5812 | 0.7416 | 1.2613 |

[12 款应用的三方对照](../measurements/paired-98cd331-matched.tsv)仅 17/24 组可比。16 QPR2 三方各恢复 2/6，17 上 AOTC 恢复 5/11，两个对照各 6/11。其余 7 组因缺包、安装失败或日志不全保留为缺测。应用启动包含准备状态差异，不能由这些数据推断完整功能通过率或日用速度领先。

## 986dc07 追加验证

### 同机复测

仅在 Intel 宿主上运行，下载前检查 CPU 型号。分别使用 [16 QPR2 分片 0](https://github.com/2026March7th/AOTC-NG/actions/runs/51975729730) 和 [17 分片 1](https://github.com/2026March7th/AOTC-NG/actions/runs/51975111806)。后一个工作流的分片 0 在下载前退出。每个系统内四组共用宿主和系统镜像，随机轮换顺序，每组重置模拟器数据。

| 系统 | 相对原生耗时 | 相对 NDK Translation 耗时 | 相对 Houdini 耗时 | 可比应用组 | AOTC 恢复 | NDK 恢复 | Houdini 恢复 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 16 QPR2 | 0.8557 | 0.4481 | 0.9838 | 6/12 | 1 | 3 | 3 |
| 17 | 1.3208 | 0.7193 | 0.8682 | 10/12 | 4 | 5 | 5 |

[九项微基准](../measurements/workloads-986dc07-matched.tsv)各 12 次，去掉前两次预热后按单项中位数求墙钟耗时比的几何平均。比值越小越快。多项单测比更快的翻译器慢超过 10%。[应用记录](../measurements/paired-986dc07-matched.tsv)保留全部 72 份分配，8 组因缺包、安装失败或缺日志无法比较。恢复只要求原进程回到前台且无崩溃或 ANR，不能据此确认核心功能。

### 全量和首轮对照

[构建与打包](https://github.com/2026March7th/AOTC-NG/actions/runs/51969180871)通过两个系统的 ARM64 探针。补上路径限制查询和不带回调、不切换工作目录、不读取 stat 的文件遍历。x86-64 对象装载时，只在需要 GOT 或跳板时生成重定位键。仍解析并校验每个引用。

| [全量记录](../measurements/daily-986dc07.tsv) | 前台 | 原进程恢复 | 恢复且有 ARM64 分派 | 崩溃 | ANR | 未取得 APK |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 16 QPR2 | 87 | 40 | 38 | 55 | 12 | 1 |
| 17 | 84 | 40 | 38 | 52 | 9 | 2 |

[两版各 120 份分配](https://github.com/2026March7th/AOTC-NG/actions/runs/51970655419)中，36 款在两边都能恢复。19 份清单在两边均预编译成功。静态分派占比为 99.592% 和 99.693%。[读取 0xc](../measurements/faults-986dc07.tsv)仍有 26 款、48 份记录。番茄畅听在[专项](../measurements/followup-986dc07.tsv)中分别前进 17876 和 12460 毫秒，两次均通过，在全量中两次均为零。剪映和哔哩哔哩仍未通过。

- [同机缓存对照](../measurements/cache-986dc07.tsv)仅改变重定位键生成时机。三款应用对象体积不变。按下文相同方法计算，热加载耗时比分别为 0.9145、0.8523。单次冷编译为 1.1263、0.9687。冷编译未显示稳定改善。
- [KOReader 首轮](https://github.com/2026March7th/AOTC-NG/actions/runs/51970702476)的 17 实际打开了快速指南，文档断言失败。[直接打开复测](../measurements/reader-986dc07.tsv)在两个系统通过。新增指南识别并保留原进程和页面断言。[另测指南路径](../measurements/reader-guide-94765b0.tsv)使用[实验构建](https://github.com/2026March7th/AOTC-NG/actions/runs/51972777077)，[强制从指南打开同一文档](https://github.com/2026March7th/AOTC-NG/actions/runs/51973939881)，两系统均通过。
- [四组探针](https://github.com/2026March7th/AOTC-NG/actions/runs/51970747757)的 16 QPR2 版对原生、NDK Translation、Houdini 的耗时比分别为 1.7800、0.3721、1.0061。17 的 Houdini 初始化失败，代码为 `0x00010002`。[原始计时](../measurements/workloads-986dc07.tsv)不完整，四组复核应失败。
- [首批 12 款三桥对照](https://github.com/2026March7th/AOTC-NG/actions/runs/51972188167)的 [72 份分配](../measurements/paired-986dc07.tsv)中，仅 7 组应用与系统组合满足同机、同包、四组探针完整和三方都有可判定日志。原进程恢复分别为 AOTC 2、NDK Translation 3、Houdini 4。其余 17 组存在初始化、安装、设备断连或缺测问题。样本不足以推断综合排名。

## 此前两个版本

两次全量运行都使用[固定的 120 款应用宝 APK](../../tests/store/daily120.tsv)。每款分别分配给 Android 16 QPR2 和 17。核对 APK 和桥文件摘要，缺包仍计入分母。以下均为 x86-64 模拟器结果。

| 引擎 | 系统 | 前台 | 原进程恢复 | 恢复且有 ARM64 分派 | 崩溃 | ANR | 未取得 APK |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| [117188e](round-1.md) | 16 QPR2 | 87 | 41 | 39 | 52 | 16 | 0 |
| 117188e | 17 | 88 | 41 | 39 | 53 | 11 | 0 |
| [6ab92a4](../measurements/daily-6ab92a4.tsv) | 16 QPR2 | 86 | 37 | 35 | 53 | 16 | 3 |
| 6ab92a4 | 17 | 85 | 40 | 38 | 54 | 9 | 5 |
| [be06192](../measurements/daily-be06192.tsv) | 16 QPR2 | 87 | 38 | 36 | 53 | 11 | 2 |
| be06192 | 17 | 87 | 44 | 40 | 52 | 9 | 2 |

恢复要求进入后台再回到前台、进程未变且没有崩溃或 ANR。两种故障可重叠。双系统同时恢复的包从 37 款变为 35、36 款。[第一次运行](https://github.com/2026March7th/AOTC-NG/actions/runs/51926415893)和[第二次运行](https://github.com/2026March7th/AOTC-NG/actions/runs/51933391370)的时序、网络和交互有差异。不能据此认定整体兼容性提升。be06192 中按分派次数加权的静态占比分别为 99.636% 和 99.606%，不含直接调用。

## 具体功能与故障

- [KOReader](https://github.com/2026March7th/AOTC-NG/actions/runs/51933081851) 独立于 120 款。两系统均通过打开文档、连续翻页、退回、菜单、后台恢复和再次翻页。[18 个画面摘要](../measurements/reader-be06192.tsv)符合预期，补编分派均为零。结论限于该 APK 和文档。
- 番茄畅听在 be06192 全量运行中进度分别增加 0 和 7212 毫秒。[单独复测](../measurements/followup-be06192.tsv)核对媒体按键会话，进度分别增加 7796 和 0 毫秒。只有单次运行内完成播放、实际音频活动、正进度、暂停、续播、后台播放和恢复才通过。两轮结果不能拼接。Google 翻译未通过固定词条检查。
- [九款应用专项](../measurements/fork-hooks.tsv)中，两个系统的 18 组记录里，来宾主动终止从 6 组降为 0 组，恢复从 3 组变为 9 组。两版之间同时改动了线程退出、嵌套回调和 fork 失败处理。创建子进程仍不受支持。
- [第一次](../measurements/faults-6ab92a4.tsv)与[第二次](../measurements/faults-be06192.tsv)分别有 51、53 份读取 `0xc` 的崩溃记录。后者涉及 27 款。同一 PID/TID 最后加载的库为 `libmsaoaidsec.so`。这条关联不能定位每条故障指令。未放宽匿名代码执行限制。
- 哔哩哔哩、Edge 在两系统均出现 ANR。哔哩哔哩主线程采样停于协程等待，17 的一份样本来自推送进程。WPS 均崩溃，腾讯视频和 QQ 音乐未通过恢复。新增的三份预编译清单来自七款应用的专项测试，未用于上表。

## 构建和耗时

[构建及双系统探针](https://github.com/2026March7th/AOTC-NG/actions/runs/51932243576)覆盖 ELF 加载、浮点及宽字符调用、线程与 JNI。预构建包含 102 个有摘要的文件和清单。[HLE 名称比对](../measurements/hle-be06192.tsv)只能核对链接表里的符号名。产品配置用 GNU Make 验证，完整 ROM 构建与开机仍待实测。

[缓存对照](../measurements/cache-be06192.tsv)在相同宿主上交替运行 65a32c7 和 be06192。对猫耳 FM、番茄畅听和哔哩哔哩的指定库各冷编一次，预热两次后取十次热加载中位数。三款的对象体积比为 0.865，热加载耗时比分别为 0.7276 和 0.6816。这里未启动应用。[另一次 ELF 字符串表实验](../measurements/cache-elf-trial.tsv)的热加载耗时比为 1.0021 和 0.9886，未采用该改动。

[四组计时](https://github.com/2026March7th/AOTC-NG/actions/runs/51933004457)使用同一系统、宿主和输入，随机轮换运行次序。每项 12 次，去掉前两次预热，对其余十次取中位数。表内为[九项耗时比](../measurements/workloads-be06192.tsv)的几何平均，小于 1 表示 AOTC 耗时较短。

| 系统 | AOTC / 原生 | AOTC / NDK Translation | AOTC / Houdini |
| --- | ---: | ---: | ---: |
| 16 QPR2 | 1.6655 | 0.5988 | 0.9591 |
| 17 | 1.0667 | 0.5047 | 0.8641 |

16 QPR2 的整数、浮点等单项仍明显较慢。未达到双系统领先 10% 和原生性能 95% 的目标。图形、实际操作延迟及三方日用功能对照仍缺完整数据。
