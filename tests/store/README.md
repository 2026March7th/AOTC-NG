# 商店应用测试 · Store app tests

## 第八轮复算 · Round 8 replay

`AOTC_DOCUMENT=1` 在安装 AOTC 后运行小白 PDF 检查。`AOTC_DOCUMENT=ndk` 使用相同的框架重启和文档，保留系统原有的 NDK Translation。两种模式均只用于一次性 x86-64 AVD。选择清单中的 `com.jujie.xbreader`，先按 `document/build.sh` 构建固定测试文档。运行前核对安装包摘要，测试后保留整个 evidence 目录。原厂组依赖启动时的进程映射和系统库摘要，不读取 AOTC 性能计数器。

For a disposable x86-64 AVD, select only the pinned `com.jujie.xbreader` and build the document sender using `document/build.sh`. Use `AOTC_DOCUMENT=1` for AOTC or `AOTC_DOCUMENT=ndk` for a stock NDK control with the same framework restart. Preserve the complete evidence folder. The stock verifier checks process mappings and the original system library, with no AOTC dispatch counters.

```sh
python3 tests/store/pdf_probe.py --verify evidence "$BRIDGE_SHA256"
# Run separately on the stock artifact.
python3 tests/store/pdf_probe.py --verify-ndk evidence
```

新版调用探针增加 1,536 条指令的复用测试。使用 `--reuse` 检查完整性，旧版日志继续采用原参数。首轮耗时与去掉两轮预热后的中位数分开计算。性能范围及失败样本见[第八轮](../../docs/review/round-8.md)。

The new call probe checks a 1,536-instruction working set. Add `--reuse` for new logs. Replay older logs with their original options. Compare the first pass separately from the steady median after two warmups. See [round 8](../../docs/review/round-8.en.md) for the sample scope and failures.

```sh
python3 tests/store/call_bench.py times.tsv --long --reuse --logs 16/pair.log 17/pair.log \
    --sha256 "$REFERENCE_SHA256" "$CURRENT_SHA256" --objects objects.tsv
python3 tests/store/call_bench.py times.tsv --long --reuse --objects objects.tsv
```

`--objects` 在提取时写出对象表，在复算时读取。只在两版预期复用同一组对象时使用。每次运行必须有四个不同的对象，名称和摘要跨运行一致，系统、构建、顺序和桥摘要与计时表逐项对应。

`--objects` writes a table during extraction and verifies it during replay. Use it when both builds should produce identical objects. Each run must have four distinct names with stable digests. The image, build, order and bridge digest must match the timing table.

## 指南与三组应用对照 · Guide and matched applications

KOReader 默认直接打开指定文档。如果首屏精确匹配 v2026.07.1 的英文快速指南，测试保留指南截图，向同一进程重新发送一次打开文档请求。设置 `AOTC_READER_GUIDE=1` 可单独验证从指南打开文档的流程。两种模式要求相同的文档、翻页、菜单和后台恢复结果。

Run the offline reader in its fresh AVD with `AOTC_READER_GUIDE=1` to require the pinned guide before opening the test chapter. The direct and guide flows use the same page hashes and process checks.

对于同时包含四组计算探针和三组商店应用记录的产物，执行以下命令。省略 `--packages` 时核对全部 120 款。

```sh
python3 tests/store/paired_apps.py evidence "$BRIDGE_SHA256" paired.tsv --packages "$AOTC_PACKAGES"
```

每个分组必须包含同一宿主的原生与三种翻译器探针、干净启动前后的镜像与桥文件标识、应用清单、下载摘要和三份独立的应用记录。每个模式使用清空数据分区的模拟器。检查 `matched` 后再比较结果。初始化失败、缺日志和安装失败保留并使汇总命令返回非零。真实崩溃或 ANR 仍计入对照。其他翻译器没有 AOTC 分派计数器，不能把装载映射当成实际执行证据。

For paired artifacts, use the command above with the exact space-separated package list. Each shard needs all four timing probes, the image and bridge identities, verified APK selection and separate AOTC, NDK and Houdini app results. Reset the emulator data between modes. Only compare rows with `matched=True`. Missing evidence makes the command exit nonzero. Crashes and ANRs remain outcomes. An observed action or mapped library alone cannot establish guest execution.

## 固定样本与诊断

选择 `daily120` 会在 Android 16 QPR2 和 17 上各测试同一组 120 个安装包。`daily120.tsv` 固定包名、版本、ABI、签名和摘要。`baseline_api` 仅用于复核早期每款单系统的结果。默认断网。只有 `daily120` 可手动启用 `online`，允许临时容器访问公网 DNS、HTTP 和 HTTPS。`offline_dialogs` 是独立的普通隐私提示开关，联网时也需明确选择。测试设备不使用个人账号。

解压每组产物并保留 `store-*/` 目录。使用实际装载的 `libaotc.so` 的 SHA-256 生成汇总。版本、下载摘要和挂载摘要必须匹配。缺失行留在表内并使命令报错，不能用其他样本替代。

```sh
python3 tests/store/daily_matrix.py evidence "$BRIDGE_SHA256" matrix.tsv
python3 tests/store/fault_cluster.py evidence faults.tsv
python3 tests/store/daily_matrix.py baseline 277bba41be4d217fb2579db95fdb9f4cd233d6053bfbed00f4f7245e2379e875 baseline.tsv --baseline
```

- `profile` 默认关闭。驱动通过 `AOTC_PROFILE=1` 在测试应用私有目录放置开关，只读取 PID、格式版本与长度相符的记录。进程未留下记录时，执行证据为未知。完整匹配日志、ANR 线程栈和故障地址仅用于本地排查，公开表保留包名和相对偏移。
- 如需定位原始指令，在干净的测试容器内设置 `AOTC_PROFILE=1 AOTC_TRACE_LIBRARY=libexample.so`。驱动创建 `code_cache/.aotc-profile/trace-libexample.so` 目录。仅在重新编译选定库时生成有上限的指令映射。缓存命中或映射缺失时，不用最近入口推测故障指令。
- `fault_blocks` 记录最近的已登记入口。`fault_instructions` 仅记录宿主指令区间对应的 ARM64 来源。`jit_percent` 的分母仅含分派表计数，不含直连调用。`jit_fills` 为成功补编次数。编译、加载和锁等待时间按进程累计，不等同于冷启动延迟。
- `prepare` 在新建的测试环境中按 [34 款应用的启动清单](startup.tsv)预编译指定的库。只发布准备成功且未执行来宾代码的私有目录，单列准备耗时和启动时缓存命中。其他应用保留 `no-recipe`。测试与性能对照要分别报告预编译、缓存和诊断开关。
- 对照启动时，在临时模拟器容器内设 `AOTC_ONLY=1 AOTC_PREPARE=1 AOTC_PREPARE_PAIR=1`，保持重复启动关闭。每个分片随机排列两次全新安装。未准备的记录在 `unprepared/aotc`，准备组在 `aotc`。用 `python tests/store/prepare_pair.py RESULTS SHA256 OUT.tsv --packages "包名列表"` 核对两端的 APK、桥文件、执行顺序与分片。准备失败仍归入准备组。
- `tapped` 包含协议、引导、关闭与重试。用 [interactions.py](interactions.py) 按操作角色复算，详见[第五轮记录](../../docs/review/round-5.md)。`daily_matrix.py` 和 `interactions.py` 都接受 `--packages 包名1 包名2`，省略时检查全部 120 款。显式指定子集可以保留没有下载成功的样本。
- [navigation.py](navigation.py) 为固定包名和版本定义目标页。脚本在点击前复核同一控件和窗口，随后核对选中状态或目标页特征。书法字典大全的楷书筛选还要求原列表包含至少两种书体，筛选后至少两条可见作品且全部为楷书。
- 哔哩哔哩 9.24.0 仅在英文首页的 `For You` 已选中时测试 `Trending → For You`。要求两个标题、父控件的无障碍说明和互斥的选中状态都吻合。等待临时翻译提示消失，遇到生日页即停止。这里验证标签切换，播放需单独取证。
- `recovered` 要求进入前台、进入后台、原进程恢复且未观测到崩溃和 ANR。`feature_changed` 仅代表点击后的页面变化。协议、弹窗和页面切换不能代替播放、保存或重开文档等核心功能断言。
- 番茄畅听的 `listening_pass` 要求同一轮内出现播放、有效音频、暂停、续播、后台播放、正的进度增量、ARM64 执行及原进程恢复。Google 翻译的 `translation_pass` 要求在英语到西班牙语的界面输入测试词 `sunflower`，看到 `girasol`，且无翻译错误并通过执行和恢复检查。网络错误仍算功能未通过。
- `fetch.log` 保留传输退出码和 HTTP 状态，另列 `hash-mismatch`、`bad-zip` 和 `abi-mismatch`。只安装来源、摘要和架构均匹配的样本。

- 单选 `koreader` 运行固定版本的官方 ARM64 安装包。该用例不占应用宝的 120 个名额。在两个离线镜像上打开 240 行文本，核对第 1、2、3、2、1 页正文像素与菜单，切回前台后再翻一页，检查内容、进程、AOT 记录和错误日志。更换镜像、语言、分辨率或字体后需人工复核模板。
- `daily120` runs every pinned APK on both images. Networking is off by default. Only this corpus accepts `online` for public DNS and HTTP(S). `offline_dialogs` independently allows ordinary privacy prompts. `prepare` selects the 33 startup lists. Publish the precompile cost separately. `koreader` uses an independent, offline ARM64 fixture with known page and menu images, process identity and AOT checks.
- For paired first starts, set `AOTC_ONLY=1 AOTC_PREPARE=1 AOTC_PREPARE_PAIR=1` in each disposable AVD container and leave restarts off. Each shard randomizes two fresh installations. Run `python tests/store/prepare_pair.py RESULTS SHA256 OUT.tsv --packages "PACKAGE_LIST"` to verify the APKs, bridge, order and shard. Preparation failures stay in the assigned group.

[审查记录与故障证据](../../docs/review/README.md)

在 GitHub Actions 手动运行 [Isolated store APK comparison](../../.github/workflows/compatibility.yml)。默认测试 Android 11，分 16 组。选择 `yingyongbao` 可在 Android 16 QPR2 和 17 上分组测试。宿主下载并核对安装包，默认在断网 Docker 容器内运行应用。需要 Linux、KVM 和兼容的 Android SDK。该工作流不会在提交时自动运行。

Run the workflow manually on GitHub Actions. Each shard starts its own Google APIs x86-64 AVD inside a Docker container with networking disabled by default. Package downloads run on the host. Use only disposable runners with KVM. Do not point the driver at a personal device.

## 应用宝 · YingYongBao

- `yingyongbao.tsv` 固定 290 个应用宝原包。前 139 个是原样本（含番茄畅听和哔哩哔哩），后 151 个是新增样本。每个包都记录了版本、文件摘要和签名证书指纹。使用应用宝详情页的 `apkUrl64`，下载时核对整个文件的 SHA-256 和唯一原生目录 `arm64-v8a`，安装后核对 Android 选择的 ABI。`cert` 是采集时用 `apksigner verify --print-certs` 读出的证书 SHA-256。
- 偶数组用 SDK 镜像 36.1，奇数组用 37.0。每个包只分配到一个系统。通常使用同一份 APK 先测系统自带 NDK Translation，再切换为预构建的 AOTC。Edge 在两轮 NDK 对照时都出现模拟器失联，因此单独分配到第 17 组，只运行 AOTC。用 `mount.txt` 和 `props.txt` 确认桥文件和系统版本。缺少分组、记录或安装包均不算通过。
- `offline_dialogs` 默认关闭。只在无外网的临时模拟器启用。驱动要求前台包名、焦点和控件标签匹配，避开年龄、监护人、登录和支付操作。权限对话框只尝试系统的拒绝按钮。`controls` 按顺序列出实际点击。`privacy`、`guest` 和 `feature` 分开记录。`feature-observed` 要求功能点击前后至少 2% 的像素发生变化，按 Home 后同一进程恢复到前台，并且未发现崩溃或 ANR。动画、离线页和错误弹窗都能造成画面变化，业务成功还要单独确认。
- `translation_ms` 是进程内各次静态对象查找、生成、加载和发布的累计观测耗时，包含桥自身的启动模块。`backend_calls` 和 `object_hits` 按进程取最后一次计数再相加。`aot_ready` 只统计已发布的已知入口。ARM64 应用库加载另看 `loaded`。`host_helper` 单独记录 ART 请求的 x86-64 辅助库，不计入 ARM64 加载或 JIT 次数。`reported_jit_fills` 对每个进程取日志中的最大补编次数再求和。日志按次数抽样，零次记录不足以证明全程只用了静态翻译。多进程日志可能不完整，入口数不能用作静态翻译覆盖率。`anr` 和 `crash` 独立记录，二者可以同时发生。

Select `yingyongbao` for 290 Tencent packages, including 151 new single-ABI APKs. The workflow uses isolated offline containers. In a separately provisioned test container, `AOTC_QQ=1` selects the same UI driver without assuming offline connectivity. Even shards run SDK image 36.1 and odd shards run 37.0. Each package is assigned to one image. Edge gets a separate AOTC-only AVD after two emulator disconnects during the stock run. The other shards test both bridges. The downloader checks the whole APK digest and the sole native ABI. The installer checks the selected ABI. Keep `offline_dialogs` off unless testing ordinary privacy prompts in a disposable offline AVD. The driver separates privacy, guest and feature clicks. `feature-observed` requires a screen change of at least 2% and the same process returning after Home with no detected crash or ANR. Inspect the evidence for actual feature completion. `aot_ready` counts statically prepared entry points.

驱动可跟进分类页的播放控件，点击播放后最多检查三次 `dumpsys media_session`。番茄畅听会间隔 5 秒采样，最多三次。发送暂停、续播键前核对前台进程和媒体按键会话，另查应用 UID 的音频活动及后台播放。进度只计播放器实际报告的增量。`playback` 只表示在同一个会话里看到目标包及播放中状态，不能证明音画输出正常。`bridge_errors` 保留桥接错误类别及可用的库偏移。汇总按运行模式、包名和系统 API 去重。

The driver can follow a category with a second feature click. It checks up to three media session snapshots after a play action. `playback` requires the target package and playing state within one session. It cannot verify rendered frames or audible output. For com.xs.fm, sample up to three times at five-second intervals. Check the foreground process and media button session before pause and resume. Count only position changes reported by the player. Results are unique per mode, package and Android API. `bridge_errors` lists bridge diagnostics with ELF offsets where available.

保留数据复测可为应用宝驱动设置 `AOTC_QQ_RESTARTS=1` 或 `2`。每次强停后直接重启，保留应用数据和对象缓存。首次启动记录不变。复测单独保存在 `evidence/restart-1/` 和 `evidence/restart-2/`，最后一次结束后卸载。此时 `restart_ms` 是保留数据重启的等待时间，不能代替首次启动结果。

Set `AOTC_QQ_RESTARTS` to 1 or 2 to restart each installed app after a force-stop. The driver keeps data and compiled objects, stores separate records under `evidence/restart-1/` and `evidence/restart-2/`, and uninstalls after the last attempt. Only the initial run has a `cold_ms` measurement.

## 小白 PDF 原文预览 · Original-page preview

在应用对照工作流选择 `document`，明确允许普通隐私提示后启用 `offline_dialogs`。复现实测还要勾选 `online`。该任务只取应用宝清单中的小白 PDF 阅读器 5.13.0，分别在 16 QPR2 和 17 上开启预编译及分派计数。仅向目标包临时授予一份程序生成的三页 PDF 的只读权限。测试取消云端重排，经书架菜单打开“切边设置”，在原文预览中验证 1 → 2 → 3 → 2 → Home → 2 → 3，再返回书架。此项不覆盖常规阅读、云服务或会员功能。

Select `document` in **Isolated store APK comparison** and explicitly allow ordinary privacy prompts with `offline_dialogs`. Use `online` to reproduce the network conditions. This job prepares and profiles only the pinned Tencent Store reader on both images. A test provider grants the package read-only access to one generated PDF. The driver declines cloud reflow and opens the local crop preview. It checks the exact pixels of six page views including a backwards turn, Home, resume in the original process and a further turn. It then checks the bookshelf. This is a preview test, with ordinary reading and cloud features outside its scope.

第一页有两种自动切边辅助线位置。对两种图像分别核对完整裁剪区的 SHA-256，保留辅助线像素，其他页仍各有唯一摘要。返回时保留 `return.xml`，检查唯一可见的书名。若设备出现非会员导入上限提示，记录 `import-limit`，不点击、不重试，也不计为通过。

Page one has two observed positions for the automatic crop guides. Each has an exact hash of the whole crop, including the guides. The other pages each have one hash. The driver saves `return.xml` and checks for a unique visible shelf title. A device import limit ends the attempt as `import-limit`, without tapping the dialog, retrying or granting a pass.

下载单个任务产物并解压到 `store-0-36.1` 后，可在仓库根目录用以下命令复核。请使用实测版本的桥接库。

To recheck an extracted job from the repository root, use its tested bridge and a Python environment with Pillow.

```sh
python3 tests/store/test_document.py
python3 tests/store/pdf_probe.py --verify store-0-36.1 "$(sha256sum prebuilt/libaotc.so | cut -d ' ' -f1)"
```

验收会核对 APK、已挂载的桥接库、完整页图摘要及原进程在测试期间的 ARM64 分派增量。下载失败、缺页、崩溃、ANR、进程更换或计数缺失均不能通过。

The verifier checks APK and mounted bridge digests, page fingerprints and new ARM64 dispatches in the original PID. An unavailable APK, missing evidence, crash, ANR or process change fails the job.

## Android 11 · Inputs and actions

- `apps.tsv` 固定包名、商店版本、文件和 SHA-256。单文件名来自 [F-Droid](https://f-droid.org/repo/)，腾讯链接来自应用宝的[番茄畅听](https://a.app.qq.com/o/simple.jsp?pkgname=com.xs.fm)和[哔哩哔哩](https://a.app.qq.com/o/simple.jsp?pkgname=tv.danmaku.bili)页面。下载失败或摘要不符记为缺失。仓库不提供 APK。
- `fetch.py` rejects duplicate packages, checks SHA-256 and requires the exact ABI set in `lib/*/*.so`. The optional x86-64 APK has the same version name. Original APKs are neither repacked nor signed again.
- `run.sh` checks the emulator and bridge, runs the x86-64 and stock ARM64 controls, then bind-mounts the candidate over the stock bridge in the disposable AVD. It verifies the bytes seen by PID 1 and restarts the framework. The test exercises the bridge without installing the optional guest directory or editing system properties.
- `drive.py` installs one APK at a time, verifies `primaryCpuAbi` and launches its main activity. It prefers a package-specific control, then a named action or a known canvas location. Other screens receive a scroll. It records screenshots, foreground state, process survival, native loads and crash logs. Each app is removed before the next install. No accounts or online playback are tested.
- `benchmark.sh` compiles one scalar image smoothing kernel for both ABIs. It runs separately from the store sample. Compare checksums for all 12 calls and take the median of calls 3–12. `timing-*.txt` records elapsed time. `cpu-*.txt` measures CPU time on the calling thread only. Compare results on the same runner. Failed or incomplete trials have no timing ratio. Use `python tests/store/report.py evidence --timings-only` for an archive without app sessions.

## 缓存复测 · Paired cache measurements

在同一个离线测试 AVD 中为两个版本分配独立的空缓存。对猫耳 FM、番茄畅听和哔哩哔哩分别测一次冷编译，再测 12 次缓存复用。舍弃前两次热身后，两种执行顺序各出现五次。先比较每款应用的中位数，再计算三款应用耗时比的几何平均。冷编译只有单次读数。

Run `cache_pair.py` in a fresh Docker AVD with verified APKs, `selection.tsv` and a pair of binaries in each of `baseline/` and `candidate/`. It measures preparation and object reuse. No app or guest constructor is executed. Ratios below one favor the candidate. A replay checks the recorded data only.

```sh
python3 tests/store/cache_replay.py evidence --save cache.tsv
python3 tests/store/cache_replay.py docs/measurements/cache-6ab92a4.tsv
```

## 四组性能对照 · Four-way measurements

必须保留 `all-houdini.log` 中的成功初始化记录。若初始化失败、输出不一致或缺少任一组，汇总会以非零状态退出。保留部分数据供诊断，不据此排名。

Keep the successful initialization message in `all-houdini.log`. Initialization failure, missing modes and output mismatches invalidate a four-way comparison, even if another workload completed.

[运行配置](https://github.com/2026March7th/AOTC-NG/blob/51b8befac726177844de4cabc7e5a81c77d95cff/.github/workflows/probe.yml)使用同一台临时宿主上的四个干净模拟器，随机轮换模式。每项 12 个样本，前两个预热。各模式先取各项后十次的中位数，再对耗时比值求几何平均。调用线程 CPU 时间不包含新建线程的 CPU 时间。Houdini 只用于许可覆盖的临时对照，发布包不包含该翻译器。

The [benchmark runner](https://github.com/2026March7th/AOTC-NG/blob/51b8befac726177844de4cabc7e5a81c77d95cff/.github/workflows/probe.yml) randomizes four clean AVD runs on a common host per image. Drop two warm-ups and take the median of the next ten samples, then the geometric mean of per-workload time ratios. Calling-thread CPU excludes child threads. Houdini is for separately licensed comparisons only.

```sh
# Check original mounts, crashes, results and timing streams.
python3 tests/store/suite.py evidence "$BRIDGE_SHA256" workloads.tsv
# Reproduce the arithmetic from the public table, without raw device logs.
python3 tests/store/suite.py --replay docs/measurements/workloads-117188e.tsv
```

## 汇总 · Report

下载并解压各组产物，保留 `evidence/store-0/aotc/results.jsonl` 等目录结构。使用 Python 3.11 或更高版本。

```bash
python3 tests/store/report.py evidence --tsv results.tsv
# 仅汇总第一次保留数据重启。Only when AOTC_QQ_RESTARTS was enabled.
python3 tests/store/report.py evidence --restart 1 --tsv restart-1.tsv
```

`observed` 表示操作后同一进程仍在前台，变化像素比例超过 0.2% 且超过空闲变化的 1.5 倍。`unchanged` 表示未观察到足够变化。操作后稳定要求有前后截图、同一进程仍在前台，且未检测到目标包的崩溃或 ANR。`display_ms` 来自 ActivityTaskManager 的 Displayed 日志，即使 `am start` 超时也可能存在。`no-screenshot` 表示屏幕受保护，只尝试已确认的入口控件。动画、提示框和网络错误页也会改变画面。要认定功能通过，还需检查截图和应用特有的断言。

`action` 区分命名点击、已知画布坐标、手势和未输入。仅当两次控件读取成功时才统计新增或消失的标签。对部分产生变化的页面执行返回，只有画面差异低于空闲阈值且不足操作后差异的一半时才标记 `restored`。计算器的 `assertion` 核对 7 + 8 后是否新增了 15。对已知关卡的游戏，它要求画面改变、开始控件消失且出现第一关标签。Binary Puzzle 的 `move` 另查左上角空格是否变为 0、步数是否变为 1。空值表示无法判断。

`action` separates clicks, known canvas positions, gestures and missing input. `restored` requires the same foreground process and a frame close to the original after Back. The calculator assertion checks for a new result of 15 after 7 + 8. For selected games it checks a changed screen with the level 1 label and no start button. Binary Puzzle also checks that the first empty cell becomes 0 and the move count becomes 1. A missing value means the check could not be made.

A changed frame is a screening signal. It can include animations, prompts and offline pages. Report package coverage, confirmed library loads and feature checks separately. `cold_ms` measures first launch after installation. `restart_ms` measures a force-stop followed by a new launch with app data intact. Neither measures frame rate or media throughput.
