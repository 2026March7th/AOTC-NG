# 第四轮验证 · 大型静态对象与文件描述符

[English](round-4.en.md) · [上一轮](round-3.md) · [混合运行时的能力与限制](../HYBRID.md)

运行时 `27df6ec`，对应预构建 `5e544be`。[Android 16 QPR2、17 双系统构建与探针](https://github.com/2026March7th/AOTC-NG/actions/runs/52008031077)通过，包内 103 个文件已逐个核对。完整构建归档 SHA-256 为 `b86cc56a86a72da20b6bd0644b70e458b97c19911ad00680336f9663228821f1`，桥接库为 `1dea710dd456d740d665a931e380eaf8feb6a5ffa8930f3339ecec923bdd0f42`。

## 静态对象的容量限制

[此前的预编译实验](../measurements/prepare-7d54892.tsv)在两端装载高德 `libamaphorus.so` 时耗尽 1,310,720 KiB 的宿主指令区。`a2b98b2` 在 ScarletNX 的装载器写入前识别代码、只读数据或数据区不足。只有 Android x86-64 私有对象装载遇到容量不足时才重试一次。新代码区独立装载运行库，使用相同对象和 2 GiB 虚拟地址预留，保持 x86-64 相对寻址范围。旧入口一直有效，子进程逐区解除共享，最后一个模块释放时回收全部区域。单个对象仍必须能放入一个区域。内存和地址空间消耗随驻留模块增加。

- [构建与单元测试](https://github.com/2026March7th/AOTC-NG/actions/runs/52005963857)包含 ASan 和 UBSan 下的容量、错误返回、未发布对象清理和多区生命周期用例。
- [真实高德复测](https://github.com/2026March7th/AOTC-NG/actions/runs/52006731572)使用 `a2b98b2`。按系统随机安排预编译开启与关闭，各做一次干净安装。[四条记录](../measurements/prepare-a2b98b2.tsv)中两次预编译均完成，分别用时 107,968 和 35,996 毫秒。应用运行时累计静态编译从 55,206.368 降到 2.922 毫秒，从 54,411.232 降到 1,659.788 毫秒。两次预编译启动都发生 ANR。上述数字只衡量编译阶段，无法证明端到端启动加速。首个系统的主线程在 `linker_symbol` 等待互斥锁。
- 测试清单按实际装载顺序覆盖 33 款应用。其他应用照常启动。清单只供预编译工具使用，运行时没有按包名选择执行路径。

## 直接文件调用

[诊断样本](https://github.com/2026March7th/AOTC-NG/actions/runs/52005899671)为 QQ 音乐 21.0.7.8。两个系统均在 `libmer.so` 关闭空文件流前观察到 ARM64 调用 56 返回 `ENOSYS`。新桥让直接调用和 bionic `syscall()` 支持 `openat`、`close`，复用已有 ARM64 打开标志转换。访问控制由系统执行。没有跳过空流关闭或伪造描述符。

初版测试假设可打开 `/dev` 目录，[独立对照](https://github.com/2026March7th/AOTC-NG/actions/runs/52007917474)确认两个系统的 libc 和直接调用都返回 `EACCES`。最终探针改用应用私有临时文件，核对相对打开、设备及 inode、描述符标志、负错误码与 errno。[预备应用实验](https://github.com/2026March7th/AOTC-NG/actions/runs/52007455838)在 16 QPR2 日志不完整，任务超时。17 未预编译时 ANR，预编译后丢失焦点。不能由单次进入前台推断功能可用。


## 固定 120 款应用宝样本

`27df6ec` 的[首测 240 组](../measurements/daily-27df6ec.tsv)来自 [52009492505](https://github.com/2026March7th/AOTC-NG/actions/runs/52009492505)。仅[补测 7 组](../measurements/retry-27df6ec.tsv)不完整记录，见 [52012264857](https://github.com/2026March7th/AOTC-NG/actions/runs/52012264857)。补测不替换已经观察到的崩溃或 ANR。每端分母始终为 120。酷狗音乐未确认进程，`com.newskyer.draw` 未取得固定包，两端都保留缺测。

恢复要求同一进程经后台返回前台，且观察期内未记录崩溃或 ANR。ARM 恢复另要求执行过 ARM64 代码。界面变化还要求功能操作后观察到变化。点击和界面变化均不能单独证明功能完成。崩溃与 ANR 可能重叠。

| 系统和轮次 | 前台 | 恢复 | ARM 恢复 | 点击 | 界面变化 | 崩溃 | ANR | 缺测 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 16 QPR2 首测 | 95 | 61 | 59 | 71 | 5 | 22 | 14 | 5 |
| 17 首测 | 98 | 71 | 69 | 74 | 8 | 20 | 7 | 2 |
| 16 QPR2 含补测 | 97 | 62 | 60 | 73 | 5 | 22 | 15 | 2 |
| 17 含补测 | 98 | 71 | 69 | 74 | 8 | 20 | 7 | 2 |

相对 `7d54892`，含补测时两端都能恢复的应用从 54 增至 59 款。两版共同可测 117 / 118 组，恢复从 59 → 61 和 66 → 71，崩溃从 22 → 22 和 22 → 20，ANR 从 17 → 15 和 10 → 7。16 QPR2 新观察到百度崩溃，猫耳 FM、剪映、Word、番茄畅听发生上轮未记录的 ANR，17 新观察到夸克 ANR。系统负载与在线内容也会变化，单次差异不能确定因果。

- 首测和对应补测合并后，按有计数的记录求和，静态分派占比为 99.054% / 98.652%，匿名页快速入口命中率为 99.450% / 99.730%。前者分母为 AOT 加 JIT 分派，已含匿名页。后者分母为匿名页调用。均不代表指令或耗时占比。原先 47 组 `0xc` 故障均观察到动态执行，未重现[同型栈顶](../measurements/faults-27df6ec.tsv)，31 组恢复。
- WPS、书旗和菜鸟在两端都能点击后恢复。阿里云盘在 16 QPR2 发生 ANR，17 恢复。高德两端均未恢复。QQ 音乐两端丢失焦点，未再观察到此前的空流关闭崩溃。
- 哔哩哔哩在 17 点击后恢复，未确认播放。16 QPR2 主线程在 `DefaultGripper.trigger` 下等待协程。累计运行时静态对象装载 37,548.425 毫秒，编译锁等待 0.026 毫秒，尚不能定位到单一阻塞源。番茄畅听在 16 QPR2 补测时发生 ANR，主线程等待同步器，17 丢失焦点。本轮两端都未达到听书验证要求。
- [KOReader 固定文档](../measurements/reader-27df6ec.tsv)另测，不计入 120 款。[双系统运行](https://github.com/2026March7th/AOTC-NG/actions/runs/52009530025)打开 240 行文本，连续翻页、回翻、打开菜单、退到后台、返回、关闭菜单后再翻页。18 个画面检查通过，静态分派 12,748,311 / 12,712,241 次，两端 JIT 分派与补编均为零。

## 混合调用和可写代码

[首次尝试](https://github.com/2026March7th/AOTC-NG/actions/runs/52009607843)中，旧桥 `98cd331` 在两端都未通过新 APK 的 `load-only` 功能检查，无法配对计时。相对[上轮长测工具](https://github.com/2026March7th/AOTC-NG/tree/2ad49041b58e54cdf585473164ef3a71cbb463ab/engine/src/android/tests/apk)，新版 APK 增加了文件系统调用断言。未从这条失败记录推断哪条断言触发。新桥单独通过了完整检查。

[同机复测](https://github.com/2026March7th/AOTC-NG/actions/runs/52011477021)对两版桥统一使用上述旧版长测工具。每个系统各用一台 Xeon 6975P-C 临时宿主。随机安排两版顺序后反向重复，实际均为新、旧、旧、新。每次每项 14 轮，前 2 轮预热。普通调用每轮 200 万次。下表列出 `98cd331` → `27df6ec` 每次循环的中位数，单位为纳秒。[672 个样本](../measurements/calls-cpu-27df6ec.tsv)包含预热。[静态缓存内四个对象](../measurements/objects-27df6ec.tsv)各自的八次摘要一致。

| 路径 | 16 QPR2 墙钟 | 16 QPR2 线程 CPU | 17 墙钟 | 17 线程 CPU |
|---|---:|---:|---:|---:|
| static | 6.367 → 9.867 | 2.948 → 3.726 | 5.048 → 4.191 | 3.653 → 3.157 |
| AOT → AOT | 5.041 → 3.978 | 2.941 → 2.996 | 3.148 → 3.241 | 3.116 → 3.041 |
| AOT → JIT | 16.239 → 11.694 | 7.994 → 8.477 | 8.020 → 9.215 | 7.942 → 8.517 |
| JIT → AOT | 3.681 → 2.769 | 2.272 → 2.280 | 2.336 → 2.640 | 2.296 → 2.340 |
| JIT → JIT | 16.037 → 13.234 | 7.981 → 8.468 | 8.084 → 9.251 | 7.946 → 8.496 |

新桥 AOT → JIT 与 JIT → JIT 线程时间相差约 0.1% 和 0.25%。后者仅覆盖 hybrid 内匿名代码之间的调用。未评估独立纯 JIT 引擎。这两个路径均比旧版消耗更多线程时间。16 QPR2 的 static 线程用时也上升，不能宣称零回退。

可写页每轮执行 96 个指令字。冷执行取两次首轮中位数，单字补丁取预热后改写的第一次执行，稳态取每轮 500 次重复执行的单次用时。以下均为墙钟毫秒。

| 系统 | 冷执行 | 单字补丁 | 稳态 |
|---|---:|---:|---:|
| 16 QPR2 | 91.503 → 14.177 | 0.646 → 0.653 | 0.011618 → 0.002258 |
| 17 | 73.277 → 22.170 | 0.649 → 1.367 | 0.008441 → 0.006053 |

冷执行和稳态中位数下降。17 上首次执行补丁的时间翻倍。样本量与共享宿主调度限制了归因。上述数字不能推算应用启动或播放性能。

## 导出接口与编译锁实验（已回退）

`b4c8a88` 恢复了 `27df6ec` 的运行时和相应预构建，保留并发探针。以下结果属于候选版 `3dc6ce9`，与 `27df6ec` 之间只有桥接层和并发探针改动。候选预构建 `7beca2f` 的 103 个文件已逐一核对，归档 SHA-256 为 `27af318a0720d9b1e4d03ef26b30c7937bd256789baa5cd9292b164064767d2d`，桥接库为 `8a3a40f1954d975fdd810546e4bc7b13fd76a6c6c367353f678c5aa213514b1f`。

高德的一次 ANR 同时记录到主线程在 `linker_symbol` 等待库组锁、工作线程在 `bridge_export` 等待编译锁。两条堆栈不足以证明死锁。导出表已在启动时分配固定容量，对应的分派槽位和 ELF 地址不重叠。候选版的系统接口注册只持有独立的互斥锁，先发布入口，再发布计数。模块及其依赖关系的装载锁保持不变。static 模式没有增加动态监控。

- [构建和双系统测试](https://github.com/2026March7th/AOTC-NG/actions/runs/52011199755)在持有编译锁时，用独立宿主测试提取实际注册函数，配合缩小的表和替代回调，8 个线程在两个哈希桶内完成 65,536 次查找，覆盖哈希碰撞和满表拒绝。ASan 与 UBSan 通过。ARM64 APK 内四个线程各循环 64 次，经 `libandroid.so` 获取、比对、执行配置对象的创建和销毁函数。每次检查总计 512 次查找和 256 对调用。
- [KOReader](../measurements/reader-3dc6ce9.tsv) 在[两套系统](https://github.com/2026March7th/AOTC-NG/actions/runs/52012667784)再次通过全部 18 项画面检查，静态分派 12,636,216 / 12,728,107 次，JIT 分派与补编均为零。

### 选版依据

A 为 `27df6ec`，B 为 `3dc6ce9`。两版共用含文件和并发检查的新版 APK。每端[第一次对照](https://github.com/2026March7th/AOTC-NG/actions/runs/52013107239)和[追加对照](https://github.com/2026March7th/AOTC-NG/actions/runs/52013950565)各申请一台宿主，追加的两组在同一台机器上以互补顺序完成。每次运行同上，单项每版取 24 个预热后样本的中位数。每个单元格为 A → B，单位为纳秒。不同主机间不合并计时。

| 系统与组别 | 宿主 | 顺序 | static 墙钟 | static 线程 | AOT → JIT 线程 | JIT → JIT 线程 |
|---|---|---|---:|---:|---:|---:|
| 16 QPR2 · 1 | 9V45 | BAAB | 3.928 → 3.863 | 1.851 → 2.223 | 8.500 → 8.363 | 8.470 → 8.369 |
| 16 QPR2 · 2 | 9V45 | ABBA | 3.257 → 3.750 | 2.859 → 1.695 | 7.586 → 7.752 | 7.566 → 7.736 |
| 16 QPR2 · 3 | 9V45 | BAAB | 4.122 → 3.263 | 2.864 → 2.557 | 7.879 → 7.923 | 7.884 → 7.882 |
| 17 · 1 | 9V74 | ABBA | 6.007 → 6.629 | 3.899 → 5.383 | 6.164 → 6.300 | 6.252 → 6.350 |
| 17 · 2 | 8573C | ABBA | 2.884 → 4.668 | 2.714 → 2.988 | 11.252 → 11.080 | 11.303 → 11.127 |
| 17 · 3 | 8573C | BAAB | 2.855 → 4.389 | 2.745 → 3.542 | 11.250 → 11.168 | 11.242 → 11.290 |

Android 17 上三组 static 线程时间均上升，约 38%、10%、29%。16 QPR2 方向不一致。四个缓存对象的 96 条摘要按对象逐一相同，计时区内没有注册导出符号，尚无证据把差异直接归因于互斥锁。当前保留原实现。下一步要在固定核心和频率的机器上增加同版对照并检查宿主代码布局。

原始数据包含每组 672 个样本、可写页和全部方向。[第 1 组](../measurements/calls-cpu-3dc6ce9.tsv)及[对象](../measurements/objects-3dc6ce9.tsv)，[第 2 组](../measurements/calls-first-3dc6ce9.tsv)及[对象](../measurements/objects-first-3dc6ce9.tsv)，[第 3 组](../measurements/calls-second-3dc6ce9.tsv)及[对象](../measurements/objects-second-3dc6ce9.tsv)。

## 复算

```sh
python tests/store/replay_daily.py docs/measurements/daily-7d54892.tsv docs/measurements/daily-27df6ec.tsv --retry docs/measurements/retry-7d54892.tsv docs/measurements/retry-27df6ec.tsv
python tests/store/call_bench.py --long docs/measurements/calls-cpu-27df6ec.tsv
python tests/store/call_bench.py --long docs/measurements/calls-cpu-3dc6ce9.tsv
python tests/store/call_bench.py --long docs/measurements/calls-first-3dc6ce9.tsv
python tests/store/call_bench.py --long docs/measurements/calls-second-3dc6ce9.tsv
```
