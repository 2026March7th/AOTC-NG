# ARM64 静态翻译与补编实测

[最新双系统数据与复测限制](review/round-1.md) · 下文保留原版本的测试条件和结果。

中文 · [English](STATIC-AOT.en.md) · [构建与预编译](BUILD.md) · [实现](HOW-TO-EDIT.md) · [审查与指令定位](review/README.md)

**实验版本，建议在可重置的模拟器中测试。** 测试对象是 x86-64 模拟器上的 ARM64 原生库。主要问题是加载时编译耗时、缺失的分派入口、原生崩溃和 ANR。没有验证所有 Android 版本、真机、长期后台运行或全量功能。

## 当前预构建

[构建 5b78c7b](https://github.com/2026March7th/AOTC-NG/actions/runs/50637685131) 的 `libaotc.so` SHA-256 为 `277bba41be4d217fb2579db95fdb9f4cd233d6053bfbed00f4f7245e2379e875`。Android 11、16 QPR2、17 均通过五阶段探针。普通调用复用 4 个静态对象，故意跳到未发布的函数中间入口时仅混合模式补编一次。检查还包括 JavaVM 枚举、宿主辅助库、文件位置恢复、套接字错误码与 MP3 解码。

[本轮明细](measurements/static-50638656236.tsv)来自[同一版本的 13 个测试分组](https://github.com/2026March7th/AOTC-NG/actions/runs/50638656236)。每款应用只分配给一个系统，Android 16 QPR2 为 63 款，Android 17 为 57 款。各分组只在临时模拟器挂载当前桥，未安装可选来宾目录。允许使用公共网络。测试使用无账号流程，区分隐私点击和功能点击。后台恢复要求切回原进程且未记录到崩溃或 ANR。画面变化不代表业务完成。

120 款均核实含 ARM64 代码，102 款记录到 ARM64 库加载，84 款进入前台，65 款执行了点击。39 款切回原进程且未记录到崩溃或 ANR，其中 37 款有 ARM64 库加载证据，24 款有点击，5 款在功能点击后出现画面变化。50 款有崩溃记录，16 款有 ANR，1 款两者都有。34 款记录到成功补编，6 款仍出现 `NO_CODE`。哔哩哔哩接受协议后停留在启动画面，主界面焦点事件超时。番茄畅听显示首页弹窗，完整日志检测到 ANR，截取的日志未保留具体原因。没有确认任何应用成功播放媒体。

[KOReader 复验](https://github.com/2026March7th/AOTC-NG/actions/runs/50638706569)单列在 120 款之外。在 Android 11 上，实际截图依次显示文档第 1 页、第 2 页、返回第 1 页和目录菜单。日志未见崩溃或 ANR。

本版[图像平滑测试](measurements/static-cpu.tsv)的线程 CPU 耗时如下，单位为毫秒。每行只比较同一 Intel 宿主的结果。另存[实际经过时间](measurements/static-timings.tsv)。

| 系统 | 原生 x86-64 | AOTC | NDK Translation | Houdini |
| --- | ---: | ---: | ---: | ---: |
| [16 QPR2](https://github.com/2026March7th/AOTC-NG/actions/runs/50639300456) | 2.6249 | 2.8552 | 6.8060 | 2.7080 |
| [17](https://github.com/2026March7th/AOTC-NG/actions/runs/50638706569) | 1.6096 | 2.8871 | 4.7399 | 2.6553 |

## 120 款应用宝复测与 CPU 时间

[构建 bfdfffc](https://github.com/2026March7th/AOTC-NG/actions/runs/50634809741) 的 `libaotc.so` SHA-256 为 `6755e91c3bd3ba6e1be2386f474dfe8674550d11c8d86a8496a6b8eb305e4314`。[13 组联网测试](https://github.com/2026March7th/AOTC-NG/actions/runs/50635650857)使用与 85a1185 相同的包、版本和系统分配。Edge 单独使用一个模拟器。每个包仅测试一个系统版本。通过 APK 的 SHA-256 和设备安装后的 ABI 两道检查。下表各列为独立计数。

| [应用明细](measurements/static-daily.tsv) | ARM64 | 库加载 | 前台 | 点击 | 同进程恢复 | 点击后恢复 | 功能画面变化后恢复 | 崩溃 | ANR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Android 16 QPR2 | 63 | 55 | 44 | 35 | 18 | 11 | 1 | 26 | 7 |
| Android 17 | 57 | 48 | 39 | 26 | 17 | 7 | 2 | 22 | 6 |
| 合计 | 120 | 103 | 83 | 61 | 35 | 18 | 3 | 48 | 13 |

35 款恢复原进程的应用中，有 33 款明确记录到 ARM64 应用库加载。1 款同时记录到崩溃和 ANR。34 款记录到成功补编。16 款加载了 x86-64 辅助库，单独记录为 `host_helper`。9 款报缺失入口，包括跳到来宾代码段外的地址。哔哩哔哩点击接受后跳到 ART 内部地址并崩溃。番茄畅听点击同意后失去前台。未确认媒体播放。

[阅读器与首次计时](https://github.com/2026March7th/AOTC-NG/actions/runs/50635701850)中，Android 11 上的 KOReader 打开文档，页码依次为 1/15、2/15 和 1/15，随后显示目录菜单。日志未见崩溃或 ANR。

[复测](https://github.com/2026March7th/AOTC-NG/actions/runs/50636740726)同时记录[调用线程 CPU 时间](measurements/static-cpu.tsv)和[实际经过时间](measurements/static-timings.tsv)。同一台 Intel 宿主上的四组结果逐次核对校验值，先去掉两次预热，再取十次的中位数。下表为线程 CPU 毫秒，不含其他线程的工作量。不同分组的模拟器性能有波动。

| 系统与分组 | 原生 x86-64 | AOTC | NDK Translation | Houdini |
| --- | ---: | ---: | ---: | ---: |
| 16 QPR2 · 2 | 3.2756 | 3.8020 | 7.3847 | 3.4296 |
| 17 · 1 | 2.5942 | 2.9536 | 4.8397 | 2.6611 |
| 17 · 3 | 1.6092 | 2.8989 | 4.6925 | 2.6817 |

此标量图像平滑测试中，AOTC 的线程 CPU 耗时为原生的 1.14 至 1.80 倍。三组均快于 NDK Translation、慢于 Houdini。这项测试不含应用冷启动和图形渲染。

## 媒体接口与应用对照

[媒体版 a967ebc](https://github.com/2026March7th/AOTC-NG/actions/runs/50632016290) 接入 Android 的同步 Media NDK 接口，库 SHA-256 为 `ed1845d868b400b5597ef156d57eebf31ad568fb5ae13b68a6c726df91aae6b5`。在 Android 11、16 QPR2 和 17 上，ARM64 探针从测试音频提取 MP3 音轨，解码得到每次 2,492 字节 PCM。每个版本的 `load-only`、默认和 `static` 各一次，重复的日志行只计一次。

[20 款应用宝对照](measurements/static-media-pair.tsv)中，每个容器先跑系统 NDK Translation，再切换到 AOTC。分组 4 在 NDK 运行 Edge 后丢失了模拟器连接，[单独重试](https://github.com/2026March7th/AOTC-NG/actions/runs/50633917459)再次中断。下表只统计[两边都有记录](https://github.com/2026March7th/AOTC-NG/actions/runs/50632873552)且核实了 ARM64 的 15 款。

| 桥 | 到达前台 | 有点击 | 同进程恢复 | 点击后恢复 | 功能画面变化后恢复 | 崩溃记录 | ANR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| NDK Translation | 12 | 11 | 4 | 3 | 1 | 1 | 1 |
| AOTC a967ebc | 9 | 9 | 4 | 4 | 1 | 4 | 2 |

哔哩哔哩在两边都有 ANR，番茄畅听在两边都点击了同意，随后失去焦点。未确认播放成功。央视新闻、网易有道词典和 CAD 看图王请求了 x86-64 辅助库。此轮 AOTC 将它们当成 ARM64 文件并拒绝加载。后续版本对这类文件单独计数。

## 从静态分派到按需补编

[第一版混合模式](https://github.com/2026March7th/AOTC-NG/actions/runs/50628290973)在 Android 11、16 QPR2 和 17 的探针中，通过了常规调用零补编和缺失入口只补一次的检查。库 SHA-256 为 `4aa191adaad882257b07ab6756a564d5bd24aa4ef8291974a05ea5700bc8cf2d`。该构建也增加了系统 [libstdc++ 的分配与初始化接口](https://android.googlesource.com/platform/bionic/%2B/refs/tags/android-9.0.0_r45/libc/libstdc%2B%2B.x86_64.map)。

[38 款定向复测](measurements/static-hybrid.tsv)使用上一轮的相同安装包和 Android 版本，包含有 `NO_CODE` 的全部 26 款。表内是各项独立计数。更换了虚拟机，无法把所有差异归因于一项改动。

| 构建 | 缺失入口报错 | 到达前台 | 有点击 | 同进程恢复 | 点击后恢复 | 功能画面变化后恢复 | 崩溃记录 | ANR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 静态版 85a1185 | 26 | 25 | 24 | 2 | 2 | 2 | 34 | 3 |
| [混合版 4006a84](https://github.com/2026March7th/AOTC-NG/actions/runs/50629204555) | 0 | 32 | 26 | 11 | 6 | 3 | 19 | 2 |

26 款有成功补编日志。番茄畅听越过原缺失入口后遇到 Scudo 内存释放错误。哔哩哔哩仍出现崩溃和 ANR。没有确认媒体播放成功。

## 链接器和静态分派回归

[构建 85a1185](https://github.com/2026March7th/AOTC-NG/actions/runs/50624918881) 的 `libaotc.so` SHA-256 是 `7220d05b0d1acb4e08271d13cbd89f359e4996ca86ab24c5130a383f206446a9`。Android 11、16 QPR2 和 17 的探针都通过。只加载缓存和默认模式均为 4 个命中、0 次后端调用、0 次分派缺失。静态扫描增加了 `LDRSW` 有符号偏移表，缓存格式标记更新为 v6。

链接器先映射依赖，再重定位并准备静态模块，最后按依赖顺序运行构造器。按 [Android 链接器的查找规则](https://android.googlesource.com/platform/bionic/%2Bshow/android-n-mr2-preview-1/android-changes-for-ndk-developers.md)，普通局部库不参与其他加载组的重定位。修复前先加载 `libmmkv.so` 会让三个应用中的 `libmsaoaidsec.so` 都少 9 个静态根入口。修复后掌阅和 WPS 的入口数稳定为 509，哔哩哔哩为 436。

- [九组构造器对照](measurements/static-constructors.tsv)在断网 Android 16 QPR2 模拟器中，按相同顺序调用三款应用宝安装包中原始 ARM64 库的加载入口。正常退出从 5/9 提高到 9/9。[单独调用 JNI_OnLoad](https://github.com/2026March7th/AOTC-NG/actions/runs/50626970145) 时三份库仍出现 `0xc` 读故障。该探针使用独立 ART 进程，没有完整应用的 Java 类环境。
- [120 款应用宝复测](measurements/static-linker.tsv)使用 [10 个联网容器](https://github.com/2026March7th/AOTC-NG/actions/runs/50625842465)。117 款核实 ARM64，3 款未取得匹配安装包。95 款记录了加载成功，67 款到达前台，51 款有点击，19 款同进程恢复，其中 7 款有点击，2 款观察到功能页面变化。82 款有崩溃记录，9 款有 ANR，重叠 2 款。26 款记录 `NO_CODE`。番茄畅听在 `libEncryptor.so+0x1acc` 缺少入口，哔哩哔哩出现 ANR。未确认播放。
- [KOReader 独立复测](https://github.com/2026March7th/AOTC-NG/actions/runs/50625679422)中 Android 11 上的 AOTC 打开 240 行文本、翻页、返回并打开菜单。截图依次为 1/15、2/15、1/15 和菜单。原系统对照只取得启动截图。

[图像平滑计时](measurements/static-timings.tsv)单位为毫秒。每组核对 12 个校验值，去掉前两次后取中位数。Android 17 原生组随后重复输出前 7 项，仅使用第一轮完整序列。

| Intel 主机 | 原生 x86-64 | AOTC | NDK Translation | Houdini |
| --- | ---: | ---: | ---: | ---: |
| [16 QPR2](https://github.com/2026March7th/AOTC-NG/actions/runs/50627044823) | 5.272 | 20.283 | 17.225 | 7.967 |
| [17](https://github.com/2026March7th/AOTC-NG/actions/runs/50626498923) | 4.972 | 8.377 | 10.067 | 5.391 |

AMD 主机上的 Houdini 初始化失败，另一次 Android 16 测试在模拟器重启时丢失 ADB 连接。原始表保留已验证的其他组。主机间差异明显，这些数据只能比较同机同轮的计算耗时。

## 既往缓存优化

[构建 87edec8](https://github.com/2026March7th/AOTC-NG/actions/runs/50621491098)的 `libaotc.so` SHA-256 为 `88282fc29cb4a5a7cfbc48b642b36c92d556e6f5f43bb7a08bff7b899681d559`。Android 11、16 QPR2 和 17 的探针通过了事件等待、临时信号掩码恢复、属性读取和缓存检查。截断四个对象中的一个后，预编译只重新生成一个，其余三个命中，下一轮四个都命中。预编译未执行来宾代码。

新版逐个写入对象并在完成后替换缓存文件，加载时只读映射。旧版会在堆中额外复制整个对象包。[同机实验](https://github.com/2026March7th/AOTC-NG/actions/runs/50621674129)对比 `c1332de` 和新版。每行使用相同的应用库、模拟器和预编译工具。冷缓存各测一次，两个分组分别由旧版和新版先运行。热缓存交替顺序，各测五次取中位数。时间包含工具进程启动，不包含应用启动和播放。

| 库来源 | Android | 首次峰值内存 MiB，旧 → 新 | 首次耗时秒，旧 → 新 | 复用耗时秒，旧 → 新 |
| --- | --- | ---: | ---: | ---: |
| 哔哩哔哩 | 16 QPR2 | 622.8 → 489.6 | 31.171 → 20.519 | 2.933 → 1.757 |
| 番茄畅听 | 17 | 453.5 → 373.4 | 8.847 → 17.136 | 1.177 → 1.372 |

[28 次原始测量](measurements/cache-pair.tsv)包含双向缓存复用，9 个和 7 个对象全部命中。两个分组的首次峰值内存均降低，热缓存峰值基本不变。耗时结果方向相反，运行顺序与主机负载都可能影响单次测量。不能外推为稳定提速。

[9 款应用宝复测](measurements/static-cache.tsv)均核对了 ARM64 和库加载。7 款点到了隐私确认，书法字典大全和小白 PDF 阅读器能点击功能并恢复。WPS、掌阅和小熊油耗有崩溃记录。哔哩哔哩和猫耳 FM 出现 ANR，番茄畅听未保持前台，QQ 音乐失去焦点。未确认播放。小熊油耗和猫耳 FM 不再记录 `epoll_pwait` 和 `__assert` 缺失，仍缺少 `pthread_atfork`。本轮没有复测 KOReader。

[图像平滑计时](measurements/static-timings.tsv)按下文 CPU 对照方法执行。Android 16 QPR2 的原生、AOTC、NDK Translation 中位数分别为 7.423、10.173、9.102 毫秒。Android 17 分别为 4.550、9.893、16.572 毫秒。本轮没有重测 Houdini，下文四方对照使用较早构建。

## 静态翻译的边界

- ScarletNX 按 ELF 可执行段翻译。入口来自符号、重定位、展开表、控制流和额外的跳转表分析。默认在库首次加载时生成静态对象，构造器随后运行。新库通过 `dlopen` 加载时仍可能产生编译开销。
- `aotc-prepare` 能在独立进程中生成对象。`AOTC_MODE=load-only` 在缓存未命中时拒绝加载。没有自动接入包安装流程。两进程的加载地址、库顺序、输入、CPU 特性和私有缓存需要匹配。
- 严格静态模式拒绝缺失入口。默认混合模式只对已静态翻译的只读 ELF 代码段补编。生成的 JNI 调用桩用于参数传递。表中旧构建不支持匿名代码。当前范围见[混合运行时](HYBRID.md)。`ready` 仅统计已知入口，无法证明所有可能的间接分支都能到达。
- 本轮覆盖了复制索引寄存器的跳转表、位置相关分支、ELF 字符串表、定时器、网络、正则表达式及带长度检查的格式化接口。Clang 检查了 45 个 C 编译单元，另有 ShellCheck 和设备脚本测试。未完成全仓逐行人工复核。

## 应用宝测试

表内批量测试早于 LuaJIT 改动。各行的构建编号可打开对应的测试记录。

[清单](../tests/store/yingyongbao.tsv)固定应用宝原包的版本、SHA-256 和证书指纹。前 139 个为原样本，后 151 个新增。每个包仅有 `arm64-v8a` 原生目录。测试在隔离容器的 Google APIs 模拟器中进行，允许公网 DNS、HTTP 和 HTTPS。每个包每轮分配到 Android 16 QPR2 或 17 的一个系统。复测不叠加为新应用。

| 测试批次 | 包数 | 已核对 ABI | 到前台 | 加载库 | 点击 | 同进程恢复 | 点击后恢复 | 功能画面变化 | 崩溃记录 | ANR |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| [首批](measurements/static-baseline.tsv) [7deef01](https://github.com/2026March7th/AOTC-NG/actions/runs/50612064453) | 139 | 131 | 38 | 100 | 26 | 11 | 2 | 0 | 108 | 4 |
| [全量](measurements/static-store.tsv) [7c83093](https://github.com/2026March7th/AOTC-NG/actions/runs/50616019420) | 290 | 286 | 120 | 191 | 76 | 51 | 15 | 2 | 202 | 12 |
| [复测](measurements/static-final.tsv) [b85dcea](https://github.com/2026March7th/AOTC-NG/actions/runs/50618251143) | 174 | 163 | 70 | 99 | 45 | 27 | 6 | 2 | 125 | 6 |
| 其中 16 QPR2 | 84 | 80 | 33 | 49 | 23 | 12 | 5 | 1 | 60 | 4 |
| 其中 17 | 90 | 83 | 37 | 50 | 22 | 15 | 1 | 1 | 65 | 2 |
| 复测中的新增包 | 151 | 141 | 57 | 78 | 35 | 24 | 5 | 2 | 109 | 4 |

点击包含普通隐私确认、访客和功能控件。恢复要求按 Home 后原进程重新回到前台且没有崩溃或 ANR。功能变化还要求功能点击后至少 2% 像素发生变化。权限页或错误提示也会改变画面。崩溃记录包含目标进程致命错误，可能与 ANR 重叠。缺失包和未找到可操作界面的包均保留。详见[统计方法](../tests/store/README.md)。

[首批](measurements/static-baseline.tsv)与[全量](measurements/static-store.tsv)中有 130 个同包、同版本、同系统且确认 ABI 的样本。目标进程记录 `NO_CODE` 的包从 64 个降至 20 个，崩溃记录从 108 个降至 85 个，同进程恢复从 11 个增至 23 个，ANR 从 3 个增至 9 个。各批次的主机负载和网络响应不同。

复测包含全部 151 个新增包和 23 个旧包。16 个分组都记录到网络已验证，11 个包本轮未取得。125 个包有崩溃记录，6 个有 ANR，合计涉及 129 个不同包。27 个恢复原进程的包中有 21 个记录到库加载成功。三轮取并集后，290 个不同包均至少有一次确认 ABI，不能将多轮最佳表现合并为一次通过。

- 复测中有 159 个包能与全量批次按版本、系统和 ABI 匹配。记录 `__sprintf_chk` 缺失的包从 29 个降至 0 个，记录 `NO_CODE` 的包从 29 个降至 25 个。同进程恢复从 25 个增至 27 个。补全一个导入后仍有其他故障。
- 复测的 45 个点击记录都包括隐私确认，只有两个进行了功能操作。书法字典大全进入“发现 → 精选”，恢复后可见字帖列表。小白 PDF 阅读器切换“本地文件 → 书架”，恢复到空书架和登录提示，未验证文档阅读。QQ 音乐只完成隐私确认和恢复。

## 媒体与阅读

[保留数据重启记录](measurements/static-restarts.tsv)来自 [b85dcea 的双系统测试](https://github.com/2026March7th/AOTC-NG/actions/runs/50617311107)。每款应用在每个系统上首次启动一次，保留数据和缓存强停重启两次。另见[早期 NDK 对照](measurements/static-media.tsv)。

- 哔哩哔哩 9.24.0 首次启动在两套系统都点击了 Accept。六次尝试有五次 ANR。修正跳转表后本组未再记录此前 `libsqliteJni.so+0x83da0` 的缺失入口，仍未验证播放。
- 番茄畅听 6.8.6.32 在六次尝试中未保持前台或失去焦点。即使命中缓存也没有进入可验证的播放状态。
- **KOReader v2026.07.1** 的官方 ARM64 包单列，不计入应用宝。旧静态版在 `libluajit.so+0x808b8` 退出。对从其他 ELF 库通过 PLT 调用的 `luaL_openlibs`，链接器现在仅在同一提供方导出 `luaJIT_setmode` 时，通过 [LuaJIT 公开接口](https://luajit.org/ext_c_api.html)选择解释模式。Lua 字节码由其自带解释器执行，解释器的 ARM64 机器码仍由 ScarletNX 静态翻译。没有放开动态可执行页。静态内联、手动查找函数或稍后重新启用 JIT 的场景不在此修复范围内。
- [阅读器修复版 397cb18](https://github.com/2026March7th/AOTC-NG/actions/runs/50618657338)在离线 Android 11 模拟器上使用 240 行合成文本，授予测试文件访问权限。[操作脚本](https://github.com/2026March7th/AOTC-NG/blob/397cb18abc1898f1f966545069534051313f78cb/.github/reader-test.py)执行后核对截图，页码依次为 1/15、2/15、1/15，随后打开目录菜单。同一进程保持前台，未记录 ANR。本次系统桥对照只留下启动截图，前一次对照完成了翻页。没有用这次结果推断 PDF、EPUB 或其他设备的表现。

## 预编译与执行

阅读器修复版中 `libaotc.so` 的 SHA-256 为 `6912e2d57a7a8a7bf24d2263c822bea7ea2bbd743c0e7dc9c6fa3d8075e02c99`，与 KOReader 模拟器挂载的文件一致。该版本重测了 Android 11、16 QPR2、17 的探针及 Android 11 的阅读操作。**以下批量应用、真实库预编译及性能数据来自添加 LuaJIT 适配前的构建**，各表单独标明版本。

[b85dcea 构建](https://github.com/2026March7th/AOTC-NG/actions/runs/50617236983)的桥 SHA-256 为 `de04f038d25f0e627232b1c1beea4d3314f60f2795d1454de6c15c26b81dc675`。[独立进程探针](https://github.com/2026March7th/AOTC-NG/actions/runs/50618275896)在 API 26、36、37 均通过。空缓存只读模式拒绝启动，预编译生成 4 个对象且 `guest=0`。只加载和默认模式各命中 4 次，编译和分派缺失均为 0，ARM64 返回 42。

从应用宝包中选取番茄畅听的 `libsscronet`、`libbytehook`、`libmetasec_ml` 和哔哩哔哩的 `libblkv`、`libbili_core`、`libignet`、`libijkffmpeg`。两次运行 `aotc-prepare` 均为 `guest=0`。下表包含依赖及桥启动对象。计时为工具运行总耗时，未启动应用。

| 来源 | 系统 | 首次生成 | 首次耗时 | 再次命中 | 再次耗时 |
| --- | --- | ---: | ---: | ---: | ---: |
| 番茄畅听 | 16 QPR2 | 7 | 22.146 秒 | 7 | 2.642 秒 |
| 哔哩哔哩 | 17 | 9 | 17.931 秒 | 9 | 1.502 秒 |

## CPU 对照

[同一段 C 代码](../tests/store/benchmark.sh)分别编译为 x86-64 和 ARM64，在同一分组连续做 12 次 256 × 256 图像平滑运算，每次 40 轮。12 次结果都要与原生一致，耗时取后 10 次调用中位数，单位为毫秒，越小越好。只在同一行内比较。计时从加载库之后开始，不含首次编译、应用启动、界面、音视频或持续帧率。

| [b85dcea](https://github.com/2026March7th/AOTC-NG/actions/runs/50618275896) | x86-64 | AOTC | NDK Translation | Houdini | AOTC / x86-64 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Android 16 QPR2 | 10.6056 | 5.1172 | 10.1876 | 7.1312 | 0.483 |
| Android 17 | 6.5438 | 8.7981 | 8.8153 | 7.6948 | 1.344 |

Android 16 QPR2 原生组后十次实测范围为 1.70 至 47.72 毫秒，波动大于各组中位数差距。Android 17 的 AOTC 与 NDK Translation 中位数相近，慢于原生和 Houdini。 同一构建在应用复测分组中另测得 Android 16、17 的 AOTC 与原生耗时比分别为 0.555 和 2.238。该组没有测试 Houdini，Android 16 的 NDK 样本不完整。

[各次计时及结果校验值](measurements/static-timings.tsv)含多轮构建。Houdini 使用[固定版本](https://github.com/YHYxxc/vendor_intel_proprietary_houdini/commit/95e26fc3b261e480761c5e3994467131cef0e2f4)，仅用于对照。初始化失败的试次没有计时，不计为胜出。虚拟机负载会显著影响结果，单个内核运算不能代表应用性能。
