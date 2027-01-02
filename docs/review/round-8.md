# 第八轮 · 上游审查、代码页和双系统回归

[English](round-8.en.md) · [逐行审查记录](ledger.tsv) · [测试方法](../../tests/store/README.md)

## 同步与审查

从 `428f6b5` 到 `fc6c05c` 共 23 个提交，含 3 个合并提交。检查范围是这段历史的改动及其关联路径。逐行复核范围以当前文件内容对应的审查表为准。

| 提交 | 核对内容和结论 |
|---|---|
| `f09d476` `8813e1f` | `strtoimax` 和 `strtoumax` 的映射及审查记录。保留 64 位转换和尾指针语义。 |
| `d733a61` `b7aaef6` `01fa815` | 应用宝同意控件、受保护窗口、清单。修复测试继承在线环境变量和旧审查记录失联。 |
| `d2ada20` `930568f` | GLES 复制、视图缓存、FORTIFY 和账户查询。继续修复复制时的坐标溢出和同图像布局。 |
| `395f733` `85c382f` | #6 已合并。检查汇总作业是否传递必要检查的失败。 |
| `24b7b7b` `0a07df5` `ab9b4d9` `1f1d8ec` `c0ad71c` | #7 已合并。核对参数测试的 CPU 替身、跨轮次对象摘要和应用数说明。 |
| `b209f45` `37bdb42` | #8 已关闭，两个补丁与 #9 收录的改动逐一对应。保留不依赖 JNI shorty 的 VM 回调测试。 |
| `a5d199d` `a8f329f` | 客体库句柄、可改写 ELF 页面。复现重复 RX 操作丢失静态入口和空表解除跟踪时的未定义行为。 |
| `e15367c` `aa4b37a` `f38743f` `d7701ab` `fc6c05c` | #9 已合并。核对依赖注册顺序和 APK 内未压缩 x86-64 辅助库的描述符、偏移和装载分支。 |

[线上环境首次运行](https://github.com/2026March7th/AOTC-NG/actions/runs/53240608443)在设备测试前被测试夹具中断。隔离环境后，在线和离线配置都执行该断言。[上游检查](https://github.com/YHYxxc/AOTC-NG/actions/runs/53243757126)通过。历史核验中有 77 条提交引用不可达，76 条找到了相同路径、相同 Git 对象的祖先，另 1 条[单独保留](unverified-history.tsv)，不计入覆盖。修改文件会使上一个版本的行号记录失效。

## 代码页回归

[修复前](https://github.com/2026March7th/AOTC-NG/actions/runs/53241453008)，Android 17 在准备对象后对 `libanswer.so` 重新设置 RX，`load-only` 报 `NO_CODE`。UBSan 还发现空表解除跟踪时从空指针计算偏移。[修复后](https://github.com/2026March7th/AOTC-NG/actions/runs/53241752423)，仅当原映射未替换、整个范围属于只读 ELF 代码且没有改写跟踪时，重复 RX 才保留静态入口。页拆分先预留空间，测试跨 257 页跟踪、拆分、移除和重复操作。静态模式不启用动态跟踪。

## 120 款应用，两个系统

[原始工作流](https://github.com/2026March7th/AOTC-NG/actions/runs/53244172988)使用 C、混合模式、预编译和性能计数。在 34 个隔离的 x86-64 AVD 分片中使用 4 个虚拟 CPU，允许访问公网。分片分别使用 Android 16 QPR2 或 Android 17。每款固定版本应用宝应用在每个系统各分配一次，整个矩阵使用同一版测试驱动。后续 PDF 进程识别改动未用于回填。

[240 条结果](../measurements/daily-d07253b.tsv) · [逐项操作记录](../measurements/actions-d07253b.tsv) · [固定清单](../../tests/store/daily120.tsv)

| 项目 | 16 QPR2 | 17 | 两套系统都满足 |
|---|---:|---:|---:|
| 进入前台 | 95 | 96 | 95 |
| 检测到 ARM64 分派 | 102 | 106 | 102 |
| 原进程后台恢复且无崩溃和 ANR | 68 | 66 | 60 |
| 恢复且确认 ARM64 执行 | 66 | 64 | 58 |
| 任何点击，含弹窗 | 65 | 71 | 64 |
| 点击功能控件 | 14 | 13 | 12 |
| 功能点击后像素变化至少 2% 且满足 ARM64 恢复条件 | 10 | 9 | 7 |
| 完成已定义导航路线且满足 ARM64 恢复条件 | 3 | 4 | 2 |
| 崩溃记录 | 15 | 14 | 14 |
| ANR 记录 | 12 | 11 | 9 |

每列分母均为 120。各行可能重叠。进程可以在界面出现前执行 ARM64 代码。页面变化不能证明播放、编辑或其他任务完成。两套系统都通过了书法字典大全的楷书筛选检查。番茄畅听在 16 QPR2 通过播放、暂停、恢复和后台音频检查，媒体进度增加 18,893 毫秒，17 恢复失败。哔哩哔哩两边都恢复，但只有 16 QPR2 完成指定的标签导航，未验证视频播放。WPS 两边都有点击记录，未验证保存。Keep、万能小组件均在两边 ANR。Edge 在 16 QPR2 缺包，17 出现 ANR。

13 组缺测保留在分母中。两边都未获取番茄小说、ECOVACS HOME、找靓机、享做笔记，酷狗音乐缺进程证据。16 QPR2 另缺 Edge，QQ 音乐缺日志，有道翻译官安装失败。没有用其他版本或专项结果替换。

### 与第四轮对照

第四轮 `27df6ec` 含当轮补测，本轮未补测。只取两轮都有完整证据的相同版本，16 QPR2 有 112 款，17 有 115 款。16 QPR2 的 ARM64 恢复从 57 增至 66，崩溃从 21 降至 15，ANR 从 14 降至 12。17 的 ARM64 恢复从 67 降至 64，崩溃从 19 降至 14，ANR 从 7 增至 11。两轮宿主及驱动有变化，不能归因于单个补丁。

```sh
m=docs/measurements
python3 tests/store/interactions.py "$m/daily-d07253b.tsv" "$m/actions-d07253b.tsv"
```

[上游小样本](../measurements/round-8-screen-upstream.tsv)与 [A 小样本](../measurements/round-8-screen-a.tsv)各含 12 款、两个系统，[上游操作](../measurements/round-8-screen-upstream-actions.tsv)和 [A 操作](../measurements/round-8-screen-a-actions.tsv)单独保存。两次测试在 16 QPR2 的 ARM64 恢复分别是 4 和 2，在 17 都是 5。该小样本包含额外 PDF 操作，不能并入 240 组。

## 阅读回归

[KOReader](../measurements/round-8-reader.tsv) 在 C 上通过两套系统的打开文档、连续翻页、返回、菜单和后台恢复。每个系统复核 9 个画面，分别记录 12,711,720、12,741,721 次 AOT 分派，JIT 和补编均为 0。

[小白 PDF 全部 32 次尝试](../measurements/round-8-pdf.tsv)包括早期脚本和未下载成功的记录。应用版本 5.13.0。验证三页固定文档，依次检查 1、2、3、2、恢复后的 2、3，再返回书架。AOTC 还要求同一进程新增 ARM64 分派。NDK 组单独核对原厂桥、应用映射和安装包摘要，没有 AOTC 计数。

- [三版复测](https://github.com/2026March7th/AOTC-NG/actions/runs/53243439871)在 16 QPR2 双核上各跑两次。上游、A、B 共 3 次 OpenCV 空图像崩溃和 3 次画面不匹配。
- [首次对照](https://github.com/2026March7th/AOTC-NG/actions/runs/53244435104)与[统一框架重启后的对照](https://github.com/2026March7th/AOTC-NG/actions/runs/53245018846)保留早期退出。读取器同名子进程可能让原先的 PID 列表发生变化。新增检查要求原进程仍是唯一活动所属进程，每个额外 PID 都是其直接子进程，且重复查询的集合一致。失去焦点、PID 替换或证据不完整都不能放行。
- [最后八次](https://github.com/2026March7th/AOTC-NG/actions/runs/53245810553)使用同一版驱动，各系统、桥和 CPU 配置只有一次。AOTC 完成 3/4，NDK 完成 1/4。两组都出现了 `cvtColor` 的 `!_src.empty()` 异常。16 QPR2 双核上的 NDK 首页只有 263 个像素和固定帧不同，逐通道最大差 1，仍计为未通过。同一配置的小白 PDF 行为跨轮次不稳定，不能据此归因或排名。

| 系统 | 核数 | AOTC C | 系统 NDK Translation |
|---|---:|---|---|
| 16 QPR2 | 2 | 第一页崩溃 | 第一页画面不符 |
| 16 QPR2 | 4 | 通过 | 第二页画面不符 |
| 17 | 2 | 通过 | 通过 |
| 17 | 4 | 通过 | 第一页崩溃 |

## 混合缓存与图形

| 标识 | 源码和预构建 | 桥 SHA-256 前缀 | 验证 |
|---|---|---|---|
| 上游 | `fc6c05c` | `28fccf0992aa` | [12 款应用](https://github.com/2026March7th/AOTC-NG/actions/runs/53241171417) |
| A | `d819652` | `66161f86cfba` | [同一批应用](https://github.com/2026March7th/AOTC-NG/actions/runs/53242351515) |
| B | `b0caf0c` | `31fad3520ad4` | [缓存构建](https://github.com/2026March7th/AOTC-NG/actions/runs/53242830441) |
| C | `d07253b` | `9590d1c88223` | [发布候选构建](https://github.com/2026March7th/AOTC-NG/actions/runs/53243568061) |

A、B、C 都通过 Android 11、16 QPR2、17 APK 测试和两套新系统的 KOReader 回归。完整包各有 103 项，逐项核验后只有桥和摘要清单变化。C 在 GLES 复制中先验证范围、用 64 位端点裁剪源区域，并在共用图像时统一读写布局。参考 [Vulkan 复制](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdCopyImage.html)和[缩放传输](https://docs.vulkan.org/refpages/latest/refpages/source/vkCmdBlitImage.html)要求。坐标测试包含整数极值和 208 种逐像素裁剪对照。尚无真实 GPU 输出的逐像素对照。

B 和 C 的动态翻译区从 1,024 个入口开始，在整区周转时按需增长至 4,096。旧区等待调用者和线程链接释放引用。直接链接表从 128 项增至 1,024 项，每个用到动态链接的 x86-64 线程约多用 28 KiB。可写页每次命中仍核对指令。此改动没有把动态调用计为 AOT。

### 同一宿主上的 APK 微基准

每个系统、每轮各用一台临时 x86-64 宿主，以随机首发、第二对逆序的方式测两版。每次均保留 14 轮，稳态取两次运行各去掉前两轮后的 24 个值的中位数。首轮只含两个样本。1,536 条 ARM64 指令放在可写可执行页中，24 个入口各执行 64 条指令，每次返回都验证结果。每次运行共 21,504 次分派，A 生成 21,504 个入口，B、C 生成 2,560 个。

| 系统 | 对照 | 首轮毫秒，A → 候选 | 复用毫秒，A → 候选 | 96 条指令稳定执行微秒，A → 候选 |
|---|---|---:|---:|---:|
| 16 QPR2 | A/B | 129.26 → 179.66 | 41.576 → 0.134 | 4.833 → 3.159 |
| 17 | A/B | 77.07 → 278.86 | 45.546 → 0.168 | 3.548 → 4.596 |
| 16 QPR2 | A/C | 89.65 → 128.99 | 54.093 → 0.132 | 2.681 → 4.239 |
| 17 | A/C | 84.28 → 334.11 | 43.434 → 0.128 | 2.420 → 2.565 |

大工作集重复执行受益，首轮变慢，小工作集也有退化。这里的首轮测的是动态代码第一次执行，不含 APK 安装和应用冷启动。A/C 静态调用的线程 CPU 时间在两套系统分别从 3.924 降到 3.914、从 2.262 增至 2.268 纳秒，墙钟分别从 7.615 降到 5.641、从 2.360 增至 3.988 纳秒。每个静态或跨边界样本执行 200 万次调用。未达到全面无退化的标准，不外推日用性能。

[第一次](https://github.com/2026March7th/AOTC-NG/actions/runs/53243428000)和[复测](https://github.com/2026March7th/AOTC-NG/actions/runs/53244479972)分别保存完整计时及对象摘要。每组 784 条计时、32 条对象记录，同组内四个对象的哈希一致。复算时保留预热行。

```sh
python3 tests/store/call_bench.py docs/measurements/round-8-ab.tsv --long --reuse
python3 tests/store/call_bench.py docs/measurements/round-8-ac.tsv --long --reuse
```

[A/B 对象摘要](../measurements/round-8-ab-objects.tsv) · [A/C 对象摘要](../measurements/round-8-ac-objects.tsv)

## 独立 CPU 探测实验，未合入主线

Keep 的一份 ANR 栈停在 `snx_x64_available` 查询宿主特性处。首次构建只留下前四行警告。现在编译失败会保留完整错误输出。实验 [D 的源码](https://github.com/2026March7th/AOTC-NG/commit/f2372cada60884d08317841c51073225b51814a0)按编译线程和当前 CPU 缓存硬件能力，每次重新读取可变的 ABI 和禁用掩码。[构建和设备验证](https://github.com/2026March7th/AOTC-NG/actions/runs/53246127467)使用的桥摘要前缀为 `bf81a226a108`。

[同机 C/D 交替测试](https://github.com/2026March7th/AOTC-NG/actions/runs/53246833904)沿用上面的 14 轮协议。[完整计时](../measurements/round-8-cd.tsv)与[对象摘要](../measurements/round-8-cd-objects.tsv)显示，1,536 条指令的首轮在 16 QPR2、17 分别从 211.37、216.69 毫秒降到 49.24、50.43 毫秒。复用阶段分别从 0.137、0.200 毫秒升至 0.145、0.229 毫秒。

[两个应用的独立复测](https://github.com/2026March7th/AOTC-NG/actions/runs/53246845195)每个配置只有一次，分片宿主不同。见[八条记录](../measurements/round-8-hot.tsv)。万能小组件从两边 ANR 变成两边能恢复，但没有可验证的功能控件。Keep 两边仍然 ANR。D 未跑完整矩阵，不能把这两项恢复算入主线，也不能认定 CPU 探测是唯一原因。

## 验收边界

[四方对照任务](https://github.com/2026March7th/AOTC-NG/actions/runs/53246041051)单独运行。必须同时核对原生、AOTC、NDK Translation、Houdini 的初始化、输出、时钟和缺失样本，才能给出综合结论。本文不宣称接近原生、全面兼容或领先其他翻译器。
