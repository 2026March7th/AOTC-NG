# 组件启动测试说明

[English](activity-test.en.md) · [第九轮记录](round-9.md) · [逐项结果](../measurements/activity-fa1e8cc4.tsv)

这是一份独立的组件级启动测试（activity launch test），与仓库原有的 `tests/store/` 应用回归（[第 1–8 轮](README.md)）分开记录。原测试在应用流程内核对同意弹窗、功能点击、导航和播放；本测试只逐个启动清单中的组件，按日志把结果分类，不代表应用功能可用。它不是原 120 款应用回归的结果，也不能与第 1–8 轮的数字直接合并或比较。

## 环境与方法

- 设备：Android 11（API 30）x86-64 模拟器，720x1280，280 dpi，关闭动画和悬浮通知，屏幕常亮。
- 样本：[daily120.tsv](../../tests/store/daily120.tsv) 固定的应用宝 ARM64 安装包。`com.microsoft.office.word` 在 API 30 上安装报 `INSTALL_FAILED_OLDER_SDK`，其余 119 款共 4113 个组件可测。
- 桥：基线 `28fccf0992aa` 与本分支 `fa1e8cc42b2a`（提交 `49cbc34`、`8c808d1`）逐组件对比；修复 `__cmsg_nxthdr` 后的 `4cbd9972`（提交 `e302d8b`）另做 8 款包的定向复测。
- 组件：用 `aapt2 dump xmltree --file AndroidManifest.xml` 读取每个 APK 的 `activity` 和 `activity-alias`，只取 exported 或带 launcher 的组件；alias 解析到目标组件并按目标去重。
- 流程：对每个组件执行 `am start --user 0 -n <包名>/<组件>`。应用未运行时先 `am force-stop`（冷启动，等待上限 55 秒），否则热启动（上限 15 秒）。以设备时间戳为起点抓取 `logcat -b main -b system -b crash`，结合 `dumpsys activity activities` 的 `mResumedActivity` / `topResumedActivity` 判定。
- 状态优先级：`launch-error`（`am start` 报组件不存在或权限错误）> `crash`（日志出现 `aotc-fatal`、`Fatal signal`、`FATAL EXCEPTION` 或进程崩溃行）> `anr`（`ANR in <包名>` 且组件为当前组件）> `crash-loop`（同一日志 `Process <包名> has died` 至少 2 次）> `died`（恰好 1 次）> `permission`（前台为权限控制器或安装器）> `finished`（组件启动后自行结束，包内无前台活动）> `timeout`（超时且未显示、未进入前台）> `dead`（进程不在且未显示）> `ok`（其余，包括已显示或已在前台）。
- 测试脚本 `test_app.py` 与原始 JSONL、过滤日志保存在测试运行目录，未纳入仓库；仓库提交[逐项对比数据](../measurements/activity-fa1e8cc4.tsv)（4113 行，含两版状态和 `fa1e8cc4` 的耗时、AOT 编译次数与毫秒、`died` 次数）和本说明。

## 结果（`fa1e8cc4` 对 `28fccf09`）

| 状态 | `28fccf09` | `fa1e8cc4` |
|---|---:|---:|
| `ok` | 2738 | 2754 |
| `finished` | 340 | 352 |
| `crash` | 703 | 676 |
| `launch-error` | 98 | 98 |
| `died` | 71 | 71 |
| `crash-loop` | 148 | 148 |
| `anr` | 11 | 9 |
| `timeout` | 4 | 5 |

- 启动成功（`ok` + `finished`）：3106 对 3078，增加 28 项。
- 全部组件启动成功的应用：29 对 29。新增 `com.qiyi.video.lite`（原 35 `ok` + 1 `anr`）；`com.zhihu.android` 退出（`StageTwoSafeBootActivity` 从 `ok` 变为 `died`）。
- 逐项变化：改善 81 项，变差 53 项，`ok` 与 `finished` 互换 37 项，另 1 项由 ANR 变为崩溃（剪映的 `DeeplinkActivity`）；无新增或缺失组件。
- 改善集中在 `com.baidu.baidutranslate`（33 项：原 36 个全部 `crash`，现 31 `ok` + 2 `finished` + 3 `crash`）、`com.youku.phone` 8 项、`com.tudou.android` 7 项、`com.baidu.searchbox` 6 项。
- 变差 53 项分类：Java 异常 33 项（其中 `ClassNotFoundException` 22 项、`NullPointerException` 7 项，其余为 `Theme.AppCompat`、`IllegalStateException`、`ExceptionInInitializerError` 等）、`libsgmainso` 的 `DaemonThread-6` 崩溃 10 项、无 Java 异常的 `died` 6 项、ANR 3 项、`timeout` 1 项。

## 失败分类

### `libsgmainso` 的 `DaemonThread-6`

优酷（`com.youku.phone`）、土豆（`com.tudou.android`）、乐动力（`cn.ledongli.ldl`）、阿里云盘（`com.alicloud.databox`）等应用的 `DaemonThread-6` 线程崩溃，新桥日志共 56 次，tombstone 为 `signal 11 (SIGSEGV), code 128 (SI_KERNEL), fault addr 0x0`（另有 `code -6 (SI_TKILL)` 样本）。崩溃时 `rip=0x7dd255eaef5f`，回溯 `#00 pc 0x7d7f5f /memfd:snx-jit-code`；`rax=rdx=0x40002f5688`，`rdi=rbp=0x776a000000002101` 为非规范地址。

- guest 地址 `0x40002f5688` 减基址 `0x40000000` 得 `libsgmainso-6.8.260602.so` 偏移 `0x175688`。该处 guest 序列包含 `ldrh w12,[x21,#0x10]!`、`ldr x11,[x23,x12,lsl#3]`、`br x11`；对应的 x86-64 翻译末尾停在 `mov %rdi,0x8(%r15,%rsi,1)` 后的间接分发，表项给出非规范目标。
- `llvm-readelf` 报该库节头损坏：`SHT_DYNSYM` 索引 3 的偏移为 `0xffffffffffffffff`，`SHT_DYNAMIC` 索引 19 不在 `PT_DYNAMIC` 段起始，`SHT_RELA` 索引 9 的 `sh_size` 为 16（不是 24 的倍数）。按节头读到的重定位表为 0 项，只能从 `PT_DYNAMIC` / `DT_RELA` 读取。
- 结论：该库（阿里 SecurityGuard）节头被破坏且间接分支表项异常，归类为库自身强混淆；本分支不改 `x64_codegen.c` / `a64_x64.inc`。继续定位需要原厂未加壳库或上游对这类间接分支改写路径的确认。

### 影视大全 `com.le123.ysdq`

27 个组件全部 `crash`。进程先加载 `/data/data/com.le123.ysdq/.jiagu/libjiagu_64.so`，随后 `[LOAD] enter libjgdtc.so` 报 `[LOAD] FAIL library "libjgdtc.so" not found`，`com.stub.StubApp.interface5` 抛出 `UnsatisfiedLinkError`。APK（6286 个条目、44 个 arm64 库）中没有 `libjgdtc.so`，`prebuilt/guest/lib64/arm64/` 也没有；共用加固壳的 `com.gstarmc.android` 也请求该库但活动仍为 `ok`。按包内缺少加固库归类，未在桥内伪造。

### WPS Office `cn.wps.moffice_eng`

108 个组件中 86 个 `ok`、2 个 `launch-error`（`a` 和 `doc2longpic_activity` 为不存在的组件名）、20 个 `Presentation*` 为 `died`。日志显示这些活动在 `cn.wps.moffice_eng:presentation*` 子进程启动，子进程加载时报 `[LOAD] FAIL library "libwlog.so" not found`，无 Java 异常，前台回到主进程首页。APK（22011 个条目、53 个 arm64 库）和 `prebuilt/guest` 中都没有 `libwlog.so`；基线 `28fccf09` 上的计数相同。按子进程缺少可选原生库归类。

### 其他未变化的应用侧崩溃

`com.eco.global.app` 16 个组件在两版桥上都为 `crash`：加载 `/data/user/0/com.eco.global.app/files/.ss/l3b53f500.so` 并执行 `JNI_OnLoad` 后报 `aotc-fatal: NO_CODE pc=0xdead14f4 LR=0x0`，跳转到哨兵地址，归类为应用加固壳自身行为。`com.handsgo.jiakao.android` 19 个组件请求 APK 中不存在的 `libxloader_x86.so`（包内只有 `libxloader.so`），`com.sohu.sohuvideo` 等请求的 `libPresetPartner.so`、`libai-entry.so`、`libttopenssl.so` 等同样不在 APK 或 `prebuilt/guest` 中，属于应用私有库缺失，非系统库问题。

## 定向复测（`4cbd9972`）

对 `com.baidu.baidutranslate`、`com.zhihu.android`、`com.jdd.motorfans`、`com.qiyi.video.lite`、`com.growing.topwidgets`、`com.baidu.searchbox`、`com.alicloud.databox`、`com.youku.phone` 共 8 款包、508 个组件在 `4cbd9972` 上复测。日志中无 `aotc-fatal`，也无 `[missing]` HLE 符号。

- 状态计数与 `fa1e8cc4` 相同：`com.zhihu.android`、`com.qiyi.video.lite`、`com.growing.topwidgets`；`com.baidu.baidutranslate` 计数相同（31 `ok` / 2 `finished` / 3 `crash`），其中 6 个组件在 `ok` 与 `crash` 之间互换。
- `com.jdd.motorfans`：20 `ok` / 2 `crash` / 1 `anr`（原 19 / 2 / 1，另有 1 `finished`）。
- `com.baidu.searchbox`：57 `ok` / 5 `finished` / 4 `crash` / 1 `died`（原 64 / 1 / 0 / 1，另有 1 `anr`）；4 个 `FileManager*` 组件因应用空指针异常从 `ok` 变为 `crash`。
- `com.alicloud.databox`：42 `ok` / 3 `finished` / 19 `crash` / 26 `launch-error`（原 42 / 3 / 18 / 26，另有 1 `died`）。
- `com.youku.phone`：26 `ok` / 81 `finished` / 68 `crash`（原 27 / 82 / 66）。

38 项组件状态变化都在 `ok`、`finished`、`crash`、`died`、`anr` 之间，由应用自身 Java 异常或 `DaemonThread-6`、`WeexJSBridgeThr` 等原生线程崩溃等应用侧抖动造成，未见桥引入的新错误。
