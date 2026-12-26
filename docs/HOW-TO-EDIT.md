# 源码导览

中文 · [English](HOW-TO-EDIT.en.md) · [构建](BUILD.md) · [测试结果](STATIC-AOT.md)

本仓库维护 `engine/src/android/`。在独立的 ScarletNX 构建树中编译。`scripts/build.sh` 会覆盖该树中同名的桥接源码，随后逐文件比对。改动请保留在本仓库。

## 从现象定位代码

| 现象 | 先看哪里 | 检查要点 |
| --- | --- | --- |
| 系统未加载桥 | `nativebridge/aotc.c` | `NativeBridgeItf` 实现 v8。检查启动属性、应用 ABI 和缓存目录的所有权 |
| 找不到 `.so` | `bridge/linker.c` | 区分显式路径、APK 中未压缩的条目和裸库名。先找应用目录，再找 `/system/lib64/aotc/guest` |
| 单个库初始化成功，组合加载崩溃 | `bridge/linker.c`、`bridge/hle_dl.c` | 交换加载顺序。检查全局组、`DT_NEEDED` 依赖树和重定位目标。`RTLD_LOCAL` 库的同名导出不能覆盖无关库的符号 |
| JNI 参数或返回值错误 | `bridge/jni.c`、`nativebridge/trampoline.c` 和 `aotc_stub.S` | 检查 ART 注册签名、整数及浮点寄存器、溢出到栈上的参数、线程的 `JNIEnv` |
| 窗口或输入异常 | `bridge/activity.c`、`graphics.h`、`hle.c` | 窗口来自 libandroid。EGL/GLES 按 NDK 原型转发。回调需要桥接桩 |
| 解码器不可用或音轨为空 | `bridge/hle_media.c` | 按设备实际导出解析同步 API。格式键是指针变量，浮点参数来自向量寄存器。携带回调或 JNI 环境的方法需单独适配 |
| 线程身份不一致 | `bridge/bridge.c`、`bridge/hle_thread.c` | 对照 [bionic 的 ARM64 TLS 槽位](https://android.googlesource.com/platform/bionic/%2B/refs/heads/main/libc/platform/bionic/tls_defines.h)。槽 1 存放 `pthread_t`，系统线程号由 `pthread_gettid_np` 返回 |
| 文件或计时器行为不符 | `bridge/hle_posix.c`、`hle_libc.c` | 检查 open 标志、文件长度、线程错误码和 Android API 级别 |
| 首次执行慢或跳到未编译地址 | `bridge/bridge.c`、`fault.c` | 检查可执行区间、首次编译、分发表命中和信号日志 |

`hle.c` 中的 `system_libraries` 决定哪些裸库名由桥处理。更改时同步 `prebuilt/guest/system_libraries.txt`。ARM64 的 `svc` 按 x8 和 x0–x5 调用客体内核，未支持的调用返回原始 `-ENOSYS`。部分缺失接口会返回零，应用可能继续运行但结果错误。

## 混合架构 JNI

ART 有时会要求 ARM64 应用加载额外的 x86-64 JNI 库。`nativebridge/aotc.c` 根据实际 ELF 头检查文件。仅处理普通应用进程显式请求的 `/data/` 常规文件，核对所有者、写权限和 ELF 类型，使用同一已打开的文件描述符调用 [android_dlopen_ext](https://developer.android.com/ndk/reference/group/libdl)。系统仍负责检查加载权限。宿主句柄只查找自己的符号，引用计数归零后释放。`prepare` 不执行宿主辅助库。来宾 `DT_NEEDED` 和 `dlopen` 仍走来宾链接器。32 位 x86 ELF 不在支持范围内。

`JNI_GetCreatedJavaVMs` 返回来宾调用表。来宾通过进程数据拿到宿主函数指针时，`platform_entry` 只接受能够验证的已适配入口。未知宿主地址走来宾取指错误处理，禁止把任意 x86-64 地址当作 ARM64 指令补编。

## 静态翻译和对象复用

`linker.c` 在重定位时收集函数指针、构造器、动态符号和常见 `.eh_frame_hdr` 表中的入口。桥按可执行段去重，交给 `snx_recompile_ranges` 做函数发现和代码生成。IRELATIVE 解析器推迟到静态对象就绪后调用。`scripts/recompiler.patch` 和 `scripts/codegen.patch` 只修改构建副本，`bridge/static_module.inc` 在函数分析前查找可重定位对象。

`bridge/static_blocks.inc` 使用 ScarletNX 的指令位图补全递归分析遗漏的非零区间，为分支和跨区间落点增加入口。链接器将代码段之前的只读段作为数据传给编译器，便于读取跳转表。对象缓存键也包含这部分数据。根据返回地址计算出的候选目标只作为入口提示，实际分支仍由客体寄存器决定。每段最多 256 条指令，避免把大段数据作为单个函数处理。可执行段中的常量也可能被编译，不能用发布的入口数推算有效指令覆盖率。

| `AOTC_MODE` | 缓存未命中 | 是否执行来宾代码 |
| --- | --- | --- |
| `hybrid`（默认） | 加载该库时静态编译 | 是，允许补编和私有匿名页翻译 |
| `static` | 加载该库时静态编译 | 是，禁止补编 |
| `prepare` | 编译并保存，写入失败会报错 | 否 |
| `load-only` | 拒绝加载 | 是，仅使用已准备的对象 |

`bridge.c` 的 `recover_entry` 会在取得编译锁后再次查表。仅当目标对齐、属于只读 ELF 代码段且静态对象已就绪，才调用 `aotc_recover`。每次在最多 64 KiB 的窗口内分析一个函数。原子发布仅填空位，静态入口优先。补编结果可在本进程复用，不写入静态缓存。映射失效时一起撤销。静态编译失败仍会导致加载失败。

匿名代码单独通过 `aotc_dynamic_stats` 计量，详见[混合模式](HYBRID.md)。`aotc_fallback_count()` 记录本进程成功补编的次数。`[JIT] fills` 在前 8 次和此后每个 2 的幂次输出，商店表的 `reported_jit_fills` 按进程取最大值再求和，只代表观测下限。计数无法换算为执行时间占比。

在初始化桥之前设置模式和 `AOTC_CACHE`。同一进程不能切换模式。缓存位于私有目录的 `android-aot/` 下。键包含目标平台、代码生成器版本、指令集、可执行段地址和内容、入口集合等。加载顺序或地址变化可能导致未命中。不要跨应用共享对象或信任外部可写目录。普通 Android 安装流程没有自动调用预编译工具。

`[AOT]` 的 `ready/roots` 仅指发现的入口。`entries` 是分发表项。`builds` 和 `hits` 是进程内累加的后端调用与缓存命中次数。`NO_CODE` 表示缺少可执行入口。仅 `hybrid` 能为来宾通过桥申请的私有匿名页添加来宾执行权限。宿主数据页保持不可执行。详见[动态页生命周期](HYBRID.md)。Android 进程按应用 UID 的网络权限运行，`AOTC_OFFLINE=1` 只限制桥内的部分套接字和解析接口，整机隔离仍需容器网络策略。

`scripts/graphics_api.py` 利用 NDK 头文件生成 `gfx_abi.inc`。新增图形接口时核对参数和返回值类型，尤其是函数指针、回调、可变参数和跨栈参数。不得把宿主函数地址当作 ARM64 入口返回。

## 最小复现

1. 记录 ROM、包名、版本、包摘要、桥摘要及操作步骤。使用干净镜像和同一版本的对照包。
2. 运行 `adb shell dumpsys package 包名` 查看 `primaryCpuAbi`，通过 `adb logcat -s aotc-diag aotc-jni aotc-fatal AndroidRuntime DEBUG` 找到首个异常。`[LOAD] OK` 只说明一次库加载成功。
3. 将能独立复现的问题缩小到 `engine/src/android/tests/apk/`。补充失败断言后重建，在应用中复测原操作。不要将用户数据、商店 APK 或签名密钥提交到仓库。
4. 核对 `out/libaotc.so` 和实测二进制的 SHA-256，更新 `prebuilt/`、摘要与结果。无法验证的路径要单独列出。
