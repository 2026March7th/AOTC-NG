# 源码导览

中文 · [English](HOW-TO-EDIT.en.md) · [构建](BUILD.md) · [测试结果](RESULTS.md)

本仓库维护 `engine/src/android/`。在独立的 ScarletNX 构建树中编译。`scripts/build.sh` 会覆盖该树中同名的桥接源码，随后逐文件比对。改动请保留在本仓库。

## 从现象定位代码

| 现象 | 先看哪里 | 检查要点 |
| --- | --- | --- |
| 系统未加载桥 | `nativebridge/aotc.c` | `NativeBridgeItf` 实现 v8。检查启动属性、应用 ABI 和缓存目录的所有权 |
| 找不到 `.so` | `bridge/linker.c` | 区分显式路径、APK 中未压缩的条目和裸库名。先找应用目录，再找 `/system/lib64/aotc/guest` |
| JNI 参数或返回值错误 | `bridge/jni.c`、`nativebridge/trampoline.c` 和 `aotc_stub.S` | 检查 ART 注册签名、整数及浮点寄存器、溢出到栈上的参数、线程的 `JNIEnv` |
| 窗口或输入异常 | `bridge/activity.c`、`graphics.h`、`hle.c` | 窗口来自 libandroid。EGL/GLES 按 NDK 原型转发。回调需要桥接桩 |
| 文件或计时器行为不符 | `bridge/hle_posix.c`、`hle_libc.c` | 检查 open 标志、文件长度、线程错误码和 Android API 级别 |
| 首次执行慢或跳到未编译地址 | `bridge/bridge.c`、`fault.c` | 检查可执行区间、首次编译、分发表命中和信号日志 |

`hle.c` 中的 `system_libraries` 决定哪些裸库名由桥处理。更改时同步 `prebuilt/guest/system_libraries.txt`。ARM64 的 `svc` 按 x8 和 x0–x5 调用客体内核，未支持的调用返回原始 `-ENOSYS`。部分缺失接口会返回零，应用可能继续运行但结果错误。

`scripts/recompiler.patch` 仅应用于固定版本的 ScarletNX 构建副本。Android x86-64 进程中的翻译模块共享一块代码区。桥只发布描述表中实际存在的入口，用 `.x64.objs` 缓存可重定位对象。加载库时从重定位后的构造函数表、JNI 导出和 NativeActivity 入口选取最多 128 个根地址，按只读可执行段去重。每个段在执行构造函数前先编译约 16,384 条可达指令，实际数量取决于函数边界。未覆盖的代码首次执行时再翻译。共享区无法装入对象时，尝试单独链接并加载模块，两种缓存格式分开处理。

虚拟机生成的代码按 4 KiB 页编译。整个区间取消执行权限时，桥先撤销入口。恢复执行权限后，桥比较该单元的原始字节，仅重新发布未变更的单元。部分重映射会撤销相交的单元。旧机器码保留给正在执行的线程，因此反复重写代码仍可能增加内存占用。

`scripts/graphics_api.py` 利用 NDK 头文件生成 `gfx_abi.inc`。新增图形接口时核对参数和返回值类型，尤其是函数指针、回调、可变参数和跨栈参数。不得把宿主函数地址当作 ARM64 入口返回。

## 最小复现

1. 记录 ROM、包名、版本、包摘要、桥摘要及操作步骤。使用干净镜像和同一版本的对照包。
2. 运行 `adb shell dumpsys package 包名` 查看 `primaryCpuAbi`，通过 `adb logcat -s aotc-diag aotc-jni aotc-fatal AndroidRuntime DEBUG` 找到首个异常。`[LOAD] OK` 只说明一次库加载成功。
3. 将能独立复现的问题缩小到 `engine/src/android/tests/apk/`。补充失败断言后重建，在应用中复测原操作。不要将用户数据、商店 APK 或签名密钥提交到仓库。
4. 核对 `out/libaotc.so` 和实测二进制的 SHA-256，更新 `prebuilt/`、摘要与结果。无法验证的路径要单独列出。
