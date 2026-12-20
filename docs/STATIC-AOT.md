# ARM64 静态翻译实测

中文 · [English](STATIC-AOT.en.md) · [构建与预编译](BUILD.md) · [实现](HOW-TO-EDIT.md)

**实验分支，不建议替换日用系统桥。** 测试对象是 x86-64 模拟器上的 ARM64 原生库。主要问题是加载时编译耗时、缺失的分派入口、原生崩溃和 ANR。没有验证所有 Android 版本、真机、长期后台运行或全量功能。

## 静态翻译的边界

- ScarletNX 按 ELF 可执行段翻译。入口来自符号、重定位、展开表、控制流和额外的跳转表分析。默认在库首次加载时生成静态对象，构造器随后运行。新库通过 `dlopen` 加载时仍可能产生编译开销。
- `aotc-prepare` 能在独立进程中生成对象。`AOTC_MODE=load-only` 在缓存未命中时拒绝加载。没有自动接入包安装流程。两进程的加载地址、库顺序、输入、CPU 特性和私有缓存需要匹配。
- 执行时遇到缺失入口不会调用按地址补编。生成的 JNI 调用桩用于参数传递。匿名 ARM64 可执行页及自修改代码没有翻译路径。`ready` 仅统计已知入口，无法证明所有可能的间接分支都能到达。
- 本轮覆盖了复制索引寄存器的跳转表、位置相关分支、ELF 字符串表、定时器、网络、正则表达式及带长度检查的格式化接口。Clang 检查了 45 个 C 编译单元，另有 ShellCheck 和设备脚本测试。未完成全仓逐行人工复核。

## 应用宝测试

批量测试早于最后的 LuaJIT 改动。各行的构建编号可打开对应的测试记录。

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
- [最终构建 397cb18](https://github.com/2026March7th/AOTC-NG/actions/runs/50618657338)在离线 Android 11 模拟器上使用 240 行合成文本，授予测试文件访问权限。[操作脚本](https://github.com/2026March7th/AOTC-NG/blob/397cb18abc1898f1f966545069534051313f78cb/.github/reader-test.py)执行后核对截图，页码依次为 1/15、2/15、1/15，随后打开目录菜单。同一进程保持前台，未记录 ANR。本次系统桥对照只留下启动截图，前一次对照完成了翻页。没有用这次结果推断 PDF、EPUB 或其他设备的表现。

## 预编译与执行

最终包中 `libaotc.so` 的 SHA-256 为 `6912e2d57a7a8a7bf24d2263c822bea7ea2bbd743c0e7dc9c6fa3d8075e02c99`，与 KOReader 模拟器挂载的文件一致。最终构建重测了 Android 11、16 QPR2、17 的探针及 Android 11 的阅读操作。**以下批量应用、真实库预编译及性能数据来自添加 LuaJIT 适配前的构建**，各表单独标明版本。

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
