# 第五轮 · 点击、目标页面与实际功能

[English](round-5.en.md) · [审查记录](ledger.tsv)

## 固定 120 款应用

[原始双系统回归](https://github.com/2026March7th/AOTC-NG/actions/runs/52009492505)和[七项补测](https://github.com/2026March7th/AOTC-NG/actions/runs/52012264857)使用 `27df6ec` 运行时。逐项核对了应用宝安装包版本、下载摘要、桥接库挂载摘要和[原表](../measurements/daily-27df6ec.tsv)及[补测表](../measurements/retry-27df6ec.tsv)各列。补测只替换缺项。两套系统的享做笔记 和酷狗音乐仍有 4 条不完整记录，分母保持 120 款。

| 每款应用在同一次运行内满足的条件 | 16 QPR2 | 17 | 至少一套 | 两套均满足 |
|---|---:|---:|---:|---:|
| 任意应用内点击指令成功 | 73 | 74 | 75 | 72 |
| 隐私协议点击 | 70 | 71 | 72 | 69 |
| 任意点击后画面变化 ≥2% | 62 | 60 | 66 | 56 |
| 脚本标为功能的控件点击 | 9 | 12 | 12 | 9 |
| 功能控件点击后画面变化 ≥2% | 6 | 8 | 9 | 5 |
| 功能点击画面变化 ≥2%，同时确认 ARM64 执行和原进程无崩溃、无 ANR 恢复 | 5 | 8 | 8 | 5 |
| 仅要求 ARM64 执行和上述恢复 | 60 | 69 | 72 | 57 |

[点击明细](../measurements/actions-27df6ec.tsv)记录 181 次指令，含协议 141 次、访客或跳过 6 次、关闭 2 次、重试 2 次、功能控件 30 次。14 次缺少点击后截图，记为 `null`。每次以灰度差至少 12 的像素占比判断画面变化，阈值 2%，约在点击后 3 秒采样。动画、弹窗、网络延迟都可能影响结果。未发现控件的应用无法据此判断是否响应触摸。

两边都有功能点击画面变化且满足执行与恢复条件的是 Google 翻译、书法字典大全、喵喵折、小白 PDF 阅读器、腾讯新闻。仅 17 另有今日头条、番茄免费小说、百搜视频。哔哩哔哩在 16 QPR2 点击 Settings 后有变化但出现 ANR。Google 翻译打开输入框后查询失败。这批固定记录没有通过翻译或听书断言的样本，大多数应用尚无核心功能断言。

## 八款应用的独立复测

选择四款此前只点过协议的应用和四款有过功能画面变化的应用。每轮在两套系统各安装这八款，使用固定版本、同一预构建、隔离的联网 x86-64 AVD 和空账号环境。每次记录都是一次新安装，没有用复测覆盖 120 款原表。不同轮次不保证使用同一宿主，不能将恢复数的差异归因于运行时。

- [对照](https://github.com/2026March7th/AOTC-NG/actions/runs/52306472264)沿用旧选择逻辑并临时记录页面结构。未执行新页面断言。17 上番茄免费小说下载返回 302，小白 PDF 阅读器 ANR，腾讯新闻和中华万年历失去焦点。
- [试跑](https://github.com/2026March7th/AOTC-NG/actions/runs/52308695224)发现猫耳 FM 在 16 QPR2 切换到“发现”时只有 0.399% 像素变化。再点“广播剧”变化 11.402%，实际跳到登录页，两套系统均未通过第二步。中华万年历 17 进入工具列表，早期目标标签与实际页面不符，保留原判失败。5 次下载缺失。
- 修正后按包名、版本、页面特征和控件 ID 选取目标。最多向上检查两层容器，存在其他可点控件、歧义或复选项时放弃。点击前重新核对坐标，点击后检查进程、焦点和选中状态或目标页特有标签。每次清空 UI 临时文件，避免系统返回空根节点时读到上次内容。校验失败时不会沿用旧坐标。
- [正式复测](https://github.com/2026March7th/AOTC-NG/actions/runs/52310589503)沿用上述版本的桥接库。[补测](https://github.com/2026March7th/AOTC-NG/actions/runs/52312771840)的五个包名和系统组合严格对应首次下载失败的五组。四批数据分别保存，后续的小白 PDF 阅读器专项不填入这些表。

| 每组各 8 款，左为 16 QPR2，右为 17 | 下载缺失 | 功能控件点击 | 画面变化且执行和恢复正常 | 至少一次目标页验证且执行和恢复正常 |
|---|---:|---:|---:|---:|
| [对照](../measurements/tabs-control-27df6ec.tsv) · [动作](../measurements/tabs-control-27df6ec-actions.tsv) | 0 / 1 | 4 / 1 | 4 / 1 | 未检查 |
| [试跑](../measurements/tabs-pilot-27df6ec.tsv) · [动作](../measurements/tabs-pilot-27df6ec-actions.tsv) | 4 / 1 | 2 / 4 | 2 / 4 | 2 / 3 |
| [正式首次](../measurements/tabs-27df6ec.tsv) · [动作](../measurements/tabs-27df6ec-actions.tsv) | 1 / 4 | 5 / 3 | 4 / 3 | 5 / 3 |
| [仅补缺项](../measurements/tabs-retry-27df6ec.tsv)后的结果 · [合并动作](../measurements/tabs-merged-27df6ec-actions.tsv) | 1 / 1 | 5 / 5 | 4 / 5 | 5 / 4 |

补测后两边各 6 款进前台，5 款通过 ARM64 执行与恢复，2 款 ANR。两套系统各 3 款完成了全部预定步骤。

- **书法字典大全**。发现 → 精选 → 楷。两边筛选前可见 5 件作品、3 种书体，筛选后 5 件作品的类型均为楷书。按作品的类型字段检查，不用筛选按钮文字充当结果。
- **腾讯新闻和简单搜索**。前者切到视频频道后回到要闻，后者切到全网搜索后回到 Ai搜索。两者仅通过导航验证，未确认视频播放或检索结果。
- **书旗小说、中华万年历、猫耳 FM**。16 QPR2 上书旗进入分类后未确认书架，猫耳进入发现后未确认广播剧，中华万年历 ANR。17 上书旗点击分类后没有通过目标页检查，中华万年历进入工具列表后未确认节日页，猫耳 ANR。
- **小白 PDF 阅读器和番茄免费小说**。前者在两套系统启动时均 ANR。后者两边补测仍返回 HTTP 302，没有安装，保留缺项。没有跟随重定向或换包。

## 预编译对照

[首轮随机顺序](https://github.com/2026March7th/AOTC-NG/actions/runs/52307398364)与[反向顺序](https://github.com/2026March7th/AOTC-NG/actions/runs/52309477089)在每组内共用宿主、镜像和桥接库，每次重新安装。每款应用在每套系统有两对，保留[全部 16 条原始指标](../measurements/recipes-27df6ec.tsv)。`base` 和 `expanded` 均启用安装期预编译。[候选库名单](https://github.com/2026March7th/AOTC-NG/blob/a2bd7a59461dd2e6c8458ae820f13c22a37e15c1/.github/workflows/probe.yml)来自成功加载的 APK 路径。

| 应用 | 原清单 → 扩展清单的恢复次数 | 运行期静态构建合计 | 结果 |
|---|---:|---:|---|
| 哔哩哔哩 | 1/4 → 1/4 | 8 → 2 | 16 QPR2 两次启动在 `libart.so+0x923290` 中止，17 一次在 `+0x94afd0` 中止，均指向 `Thread::DumpJavaStack`。另有 ANR |
| 剪映 | 0/4 → 0/4 | 174 → 34 | 17 的运行期构建从 64、54 次分别减到 1、1 次，反向测试两边仍 ANR。16 QPR2 四次都缺少有效冷启动值 |

构建次数受进程存活时间和触达路径影响。扩展清单增加了每一组的准备时间，六组有双边冷启动值的样本中也都没有缩短启动时间。两份扩展清单均未合入。没有改动引擎或更换预构建，也没有新原生、Houdini 或 NDK Translation 性能结论。

### 小白 PDF 阅读器

[预编译专项](https://github.com/2026March7th/AOTC-NG/actions/runs/52311916128)独立于上述八款复测。每套系统两台临时宿主，每台宿主上全新安装两次，一台先测默认启动，另一台先测预编译。每对使用同一 APK、桥接库和 AVD，核实两次之间应用已卸载。保留[八条记录](../measurements/xbreader-27df6ec.tsv)。

| 系统 | 未预编译 | 预编译后 | 准备耗时（秒） | 准备后冷启动（秒） |
|---|---|---|---|---|
| 16 QPR2 | 0/2，两次未进入前台 | 2/2 | 26.817、39.693 | 5.156、7.574 |
| 17 | 1/2，一次 ANR | 2/2 | 29.191、27.832 | 3.770、6.305 |

通过要求 ARM64 执行、本地文件页与书架分别验证成功、进入后台且原进程恢复，无崩溃或 ANR。未测试打开 PDF、翻页或保存。未预编译的四次启动记录到累计 11.15–20.76 秒运行期静态构建，只有一次取得冷启动计时。在可选准备清单加入 `libxbreader.so` 和 `libumeng-spy.so` 后，四次运行期构建和 JIT 分派均为 0，每次命中 6 个静态对象。准备成本单列，证据不足以估算端到端加速比。此清单由测试流程的 `AOTC_PREPARE=1` 使用，普通系统安装 APK 时不会自动执行。

## 复算

在仓库根目录执行以下命令。还原原始证据时，在第一条命令末尾追加 `--export <首次产物目录> --retry-evidence <补测产物目录>`。独立小样本用 `daily_matrix.py` 和 `interactions.py` 各自的 `--packages` 指定相同清单。前者会保留所有缺项并返回非零状态。后者在指定 `--export <产物目录>` 时先逐列核对再导出。常规复算只需仓库内的 TSV。

每个动作依次记录角色、控件、像素变化比例，受检步骤追加目标页验证结果。书体筛选再追加四个数，分别为筛选前可见作品数、不同书体数、筛选后可见作品数和其中的楷书数。`transition_arm64_resume` 要求至少一次验证成功，`route_arm64_resume` 要求按顺序完成该版本的全部步骤。两者均要求同轮 ARM64 执行和安全恢复。对照未做目的页验证，试跑未做书体筛选，未验证的项目不会计为成功。

```sh
python tests/store/interactions.py docs/measurements/daily-27df6ec.tsv docs/measurements/actions-27df6ec.tsv --retry docs/measurements/retry-27df6ec.tsv
python tests/store/interactions.py docs/measurements/tabs-27df6ec.tsv docs/measurements/tabs-merged-27df6ec-actions.tsv --retry docs/measurements/tabs-retry-27df6ec.tsv --packages com.shuqi.controller cn.etouch.ecalendar cn.missevan com.baidu.searchcraft com.jujie.xbreader com.zivn.cloudbrush3 com.tencent.news com.dragon.read
```

## 审查与下一步

本轮复审或新增 6 个源码文件的 1,640 行，按当前 Git 版本净增加 870 行有效记录。累计从 11,858 / 36,769 到 12,728 / 37,328（34.10%）。覆盖范围见[逐文件台账](ledger.tsv)。本地通过 59 项驱动、15 项负载、6 项调用计时和 5 项台账测试，并核对了系统路由和客体库清单。

优先复现哔哩哔哩的 ART 栈输出调用，保留线程、锁和输出流的实际语义。小白 PDF 阅读器下一步需要打开固定测试文档并核实翻页和重开。后续对同一 APK 集合做双系统复测，再更新 120 款兼容性统计。
