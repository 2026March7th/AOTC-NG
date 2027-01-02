# 第七轮 · 主线程归属、原文预览和对象装载

[English](round-7.en.md) · [审查记录](ledger.tsv) · [测试方法](../../tests/store/README.md)

基线是 `5896514` 中的 `85039f3` 预构建。[候选实现](https://github.com/2026March7th/AOTC-NG/commit/98efb89d8e66f4f78b8b36a31f7957213c56dfa9)按区段依次填充对象映像，减少重复写入，保留陷阱填充、零初始化和桩空间。[构建及回归](https://github.com/2026March7th/AOTC-NG/actions/runs/52568008793)中，主机映像等价测试（ASan、UBSan）、完整打包、Android 11、16 QPR2、17 探针及两组 KOReader 均成功。两项 PDF 作业失败，整次运行失败。**主线保留原预构建**。本轮提交的是测试和诊断修复。

两套应用测试环境均为隔离的 x86-64 模拟器，使用固定版本的应用宝 ARM64 包。API 36、37 分别指 16 QPR2 和 17。应用测试允许访问公网，AOTC 启用预编译和性能计数。表中的分母是尝试次数，不能据此更新 120 款应用的通过率。未测真机、视频播放或 Houdini。

## 哔哩哔哩 9.24.0

[逐次记录](../measurements/round-7-bili.tsv)中，恢复要求原进程回到前台且没有崩溃或 ANR。标签往返还要求确认 Trending 和 For You 的选中状态。AOTC 同时要求确认 ARM64 执行。

| 实验 | 进入前台 | ANR | 恢复 | 标签往返并恢复 |
|---|---:|---:|---:|---:|
| [候选版，2 核](https://github.com/2026March7th/AOTC-NG/actions/runs/52568008793) | 4/4 | 4 | 0 | 0 |
| 同一实验，候选版，4 核 | 4/4 | 1 | 3 | 1 |
| [配对实验，2 核，系统 NDK Translation](https://github.com/2026March7th/AOTC-NG/actions/runs/52570945592) | 4/4 | 3 | 0 | 0 |
| 配对实验，2 核，候选版 | 4/4 | 4 | 0 | 0 |

每行在每套系统各测两次。第一组双核中两次完成标签切换后仍发生 ANR。四核唯一一次完整往返在 Android 17。配对实验每台先运行系统桥，再挂载候选版，顺序固定。NDK 另一轮离开应用，未取得可与 AOTC 对照的分派计数。样本量和执行顺序都限制了比较。

候选版 12 次合计记录 320,888,000 次 AOT 和 295 次 JIT 分派。9 次 ANR 均记录到输入超时，其中 8 次主线程栈包含 `DefaultGripper.trigger`，另一次在传感器调用中。NDK 也有两份栈出现同一触发器，其中一份属于 `:download` 进程。栈是采样时的状态，不能断定阻塞根因。

`a110d66` 修复按线程名识别主线程造成的遗漏。在包名、进程号匹配后，优先检查线程头或 ART 元数据中的 `sysTid` 是否等于进程号。缺少该字段时才使用名称。合并每次的 `anr-main.txt` 和 `anr-workers.txt` 后重新分组，12 组的栈内容和份数均保持一致，找回两份主线程栈。表中 `stack_reclassified` 标记这两行。`anr_process` 来自日志，`stack_process` 来自最后一次系统转储，两者可能不同。下一步应在输入超时前采集等待线程和唤醒方的时间线。

## 小白 PDF 阅读器 5.13.0

[20 次原始结果](../measurements/round-7-pdf.tsv)保留各版脚本的原始结论。仅 `verified=True` 表示通过。检查三页本地文档的 1 → 2 → 3 → 2 → Home → 2 → 3、原进程恢复、返回书架和分派增量。常规阅读和云端重排不在本项范围内。

- [主线重复实验](https://github.com/2026March7th/AOTC-NG/actions/runs/52566781353)在两套系统各尝试六次。最初三次分别通过 1/3、3/3。后续各三次出现设备导入上限。新版识别提示后停止，不点击、不重试。六次原记录都保留为未通过。
- [初版候选](https://github.com/2026March7th/AOTC-NG/actions/runs/52568008793)在 16 QPR2 触发 OpenCV 异常，在 17 出现半灰页。[中间版脚本](https://github.com/2026March7th/AOTC-NG/actions/runs/52570058907)在 16 QPR2 遇到半灰页，在 17 校验了六帧但误要求只读书名可以点击，仍计失败。
- 最终脚本各跑一次。[主线](https://github.com/2026March7th/AOTC-NG/actions/runs/52571451313)和[候选版](https://github.com/2026March7th/AOTC-NG/actions/runs/52571292922)在 17 都通过，分派增量分别为 44,307,808 和 467,975。16 QPR2 上主线出现半灰页，候选版因 `cvtColor` 的 `!_src.empty()` 断言终止。该断言表明输入图像为空，产生空图的位置仍待定位。

`4cc4962` 与 `de5cd5e` 区分只读书名与按钮，保存并复查返回层级。首屏 404 × 618 的 RGB 裁剪区有两种自动辅助线位置，差异只在第 34–38、71–74、328–332、365–368 列（从零计）。两版都要求完整 SHA-256 匹配，其他页仍各有唯一摘要。旧记录中的 `guide-variant` 只完成第一页，未补记为通过。

三次半灰页各有三张相同的首屏。对列 20、44、179、280、384 检查颜色 (117,117,117)，三次首次出现的行号 `gray_y` 分别为 289、222、121。三次 OpenCV 崩溃前首屏的摘要相同，前缀为 `b930724b`。以上六次均记录到 AOT 执行且 JIT 分派为零。应分别追踪渲染缓冲区交付和转换前的输入尺寸，不能用增加等待时间或忽略灰色区域判定通过。

## KOReader 和缓存对照

[KOReader](../measurements/round-7-reader.tsv)在两套系统各完成一次打开、连续翻页、回翻、菜单、后台恢复和再次翻页，分别核对 9 帧。候选版记录 12,744,006 和 12,724,544 次 AOT 分派，JIT 分派及补编均为零。

候选版仅在启用计数时记录总耗时至少 10 ms 的 `AOT_TIME`。第一组哔哩哔哩 8 次中，703 条慢缓存命中累计对象准备 231,799.437 ms，入口安装 11,003.196 ms。准备阶段占这两项之和的 95.47%。时间跨进程累加，未计入快事件，也未分离映射、重定位等子步骤，不能换算成启动耗时占比。

[实验 A](https://github.com/2026March7th/AOTC-NG/actions/runs/52569062019)和[实验 B](https://github.com/2026March7th/AOTC-NG/actions/runs/52570563539)在各自同一模拟器内交错运行两版，按固定种子决定顺序。离线处理猫耳 FM、番茄畅听、哔哩哔哩的静态对象，每包每版一次冷构建、两次预热、十次热测。共 312 条，缓存字节数各组一致。下表是候选版耗时除以主线耗时，每包热测先取中位数，再对三个包取几何平均。小于 1 表示耗时降低。计时包含工具启动和 APK、ELF 处理，不执行应用代码。

| 数据 | 16 QPR2 冷 | 16 QPR2 热 | 17 冷 | 17 热 |
|---|---:|---:|---:|---:|
| [A](../measurements/round-7-cache-a.tsv) | 1.0294 | 0.9991 | 0.9672 | 0.9775 |
| [B](../measurements/round-7-cache-b.tsv) | 1.1258 | 1.0069 | 0.9576 | 0.8601 |

16 QPR2 两次冷构建都较慢，热测变化方向不一致。17 两次热测收益差异较大。未证实应用加速，未将候选实现并入主线。

## 复核

四个文件共审查 1,027 行，详见[记录](ledger.tsv)。94 项应用测试、5 项脚本测试及逻辑检查通过。候选压缩包包含 103 个文件，102 项摘要全部匹配。与主线相比只有 `libaotc.so` 和 `SHA256SUMS` 不同。以下命令在仓库根目录执行，缓存表包含工具和桥接库摘要。

~~~sh
python3 -m unittest discover -s tests/store -p 'test_*.py'
python3 -m unittest discover -s scripts -p 'test_*.py'
python3 scripts/verify_logic.py
python3 tests/store/cache_replay.py docs/measurements/round-7-cache-a.tsv
python3 tests/store/cache_replay.py docs/measurements/round-7-cache-b.tsv
python3 scripts/review.py --check --verify-history
~~~

| 文件 | SHA-256 |
|---|---|
| 主线 `libaotc.so` | `ea93c841115fe5fe3fa5b210ca230adfc991c6ac271876687b2425984779e3c3` |
| 候选版 `libaotc.so` | `097bc588c5dda89b15467fcee28354df341e362db483d3f8495631afa4cfa653` |
| 候选版 `prebuilt.zip` | `2b84ede299e0a260dae630dfc829884088311f5f63468235928de9e57500454d` |
