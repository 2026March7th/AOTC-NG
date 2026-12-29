# 构建和验证

中文 · [English](BUILD.en.md) · [源码导览](HOW-TO-EDIT.md)

在 Linux x86-64 上准备 Android NDK r26d、CMake 3.28 或更高版本、Ninja、Clang、GCC、Git、Python 3、Make、curl、tar、patch、zip 和 unzip。请在本仓库根目录执行命令，使用独立的临时构建树。

```bash
export AOTC_WORK="$(mktemp -d)"
export NDK=/path/to/android-ndk-r26d
git init "$AOTC_WORK/ScarletNX"
git -C "$AOTC_WORK/ScarletNX" fetch --depth=1 https://github.com/scarletnx/ScarletNX.git 0f247545850ba123ba0e30045d08fa2c74bbc99e
git -C "$AOTC_WORK/ScarletNX" checkout --detach FETCH_HEAD
bash scripts/prepare_gfx.sh
bash scripts/build.sh
bash scripts/package.sh
sha256sum out/libaotc.so out/prebuilt.zip
```

`prepare_gfx.sh` 校验并准备 volk 和 Vulkan-Headers，编译 8 个着色器并生成最小 SDL 适配层。`build.sh` 同步桥接源码，校验内容，并调用 `rebuild_official_engine.sh`。后者从 NDK 生成 EGL/GLES 接口清单，用 NDK clang 编译核心和桥接层，静态链接 libdeflate，并检查输出的 ELF 文件。详细日志见 `scripts/build.log`。

手动运行[预构建工作流](../.github/workflows/prebuilt.yml)可完成构建、模拟器探针和静态检查。下载 `full-prebuilt` 产物，解压其中的 `prebuilt.zip`。包内的桥接库由本次构建生成，guest 二进制和设备脚本沿用仓库版本。打包会重算清单，保留工作区原文件。在解压目录执行 `sha256sum -c SHA256SUMS` 检查完整性。

## 提前生成对象

构建产物包括 Android x86-64 工具 `out/aotc-prepare`，发布包中的路径是 `bin/aotc-prepare`。在应用自己的非 root UID 下，使用该 UID 独占的 0700 缓存目录。以下示例在 Android 端执行，三个环境变量均需指向绝对路径。

```sh
"$TOOLS/aotc-prepare" "$TOOLS/libaotc.so" "$CACHE" \
  "$APK!/lib/arm64-v8a/libexample.so"
```

工具也接受已解压的 ELF 文件及多个库参数。按运行时顺序传入顶层库，依赖由链接器加载。`guest=0` 表示没有执行来宾代码。第二次调用应复用对象。运行进程需在初始化 NativeBridge 之前设置 `AOTC_MODE=load-only` 和相同的 `AOTC_CACHE`。系统桥默认采用库加载时静态编译。第三方 APK 需要宿主集成才能使用单独的预编译步骤。不要用 root 将编译结果写入别的应用目录。

如需在加载顺序改变时重用静态对象，在全新的私有暂存目录中给上述准备命令加上 `AOTC_LAYOUT=record`。成功后再发布目录。运行时会尝试使用 `android-aot/placement-v1`，也可用 `AOTC_LAYOUT=0` 禁用。文件只保存库文件名、大小和对齐要求，最多 128 条。引擎重算地址，最多预留剩余窗口的四分之一。布局无效时回退到普通分配，静态对象仍须通过完整缓存键和入口校验。

构建时 [jni_calls.py](../scripts/jni_calls.py) 读取 NDK Clang 的 C 语法树，为固定签名生成类型匹配的调用。浮点参数走对应寄存器。变参和 `va_list` 调用仍先转换到 A 形式。[表校验](../tests/jni_table.py)核对 JNI 1.6 的 233 个槽位。生成文件只存在于构建树。

## PR 自动检查

面向 `main` 的 PR 在创建、重新打开或推送新提交时触发 [PR Checks](../.github/workflows/pr-check.yml)，也可手动运行。五个任务并行检查源码与工作流、预构建包和系统配置、启用 ASan/UBSan 的宿主 C 测试、Python 离线回归测试，以及临时目录中的安装与恢复。新提交会取消同一 PR 的旧运行。结果见 Actions 摘要。ShellCheck 警告和[审查清单](review/README.md)不一致只作提醒；脚本语法错误、ShellCheck 错误或工具运行失败会使源码检查失败。工作流不会自动改写清单或合并 PR。

检查需要联网获取 actionlint 和 Pillow，但不下载商店 APK，也不连接设备。依赖 ScarletNX 的格式化参数测试、完整 NDK 构建和模拟器探针仍由[手动预构建工作流](../.github/workflows/prebuilt.yml)执行。

## 分层检查

前两项检查库路由和安装回退逻辑，使用临时目录模拟设备文件系统。最后一项需要 JDK 17、Android SDK 平台 34、Build Tools 34.0.0、`zip` 和一台已启动的 x86-64 测试模拟器。设置 `ANDROID_HOME`，确保能从 PATH 调用 `adb`。可将最后一行的参数替换为 `prebuilt/libaotc.so`。

```bash
python3 scripts/verify_logic.py
bash tests/device-fixture.sh
bash engine/src/android/tests/apk/run.sh out/libaotc.so --smoke
```

`--smoke` 启动七个独立进程。先验证空缓存下 `load-only` 拒绝启动，再验证 `prepare` 生成对象且来宾执行次数为 0。之后的 `load-only`、默认 `hybrid` 和 `static` 都必须复用缓存对象，常规调用无补编。默认 `hybrid` 额外跳到函数中间的未发布入口，首次补编返回 42，再次调用复用结果，日志必须出现 `hybrid fills=1 reused=1`。后两次启动检查四种 AOT/JIT 调用方向和可写代码页，仍校验计算结果和分派计数，但不读取基准时钟、不输出性能样本。测试结束后卸载 APK。

需要计时时传 `--benchmark`（每轮 5 万次调用）或 `--long-benchmark`（每轮 200 万次调用）。两者用于版本对照，跳过默认 `hybrid` 的版本专属计数检查；不传选项则保留原有流程（全部阶段，短计时）。基准时钟读数为零或未递增时，探针输出原始读数（`CALL_CLOCK_INVALID` 或 `MUTABLE_CLOCK_INVALID`）并返回失败；失败运行不纳入性能统计。

当输入的桥接库与 `aotc-prepare` 位于同一目录时，脚本还会在独立的临时缓存中连续运行四次预编译。第三次前会截断其中一个文件。应依次看到 4、0、1、0 次编译，命中数为 0、4、3、4，全部满足 `misses=0 guest=0`。

- 加载与调用覆盖 APK 条目校验、依赖库构造、Android RELR 重定位、JNI 重载、v8 跳板复用、CriticalNative 的 9 个整数参数、25 个混合参数、位图像素读写和 NativeActivity 生命周期。
- `libanswer.so` 调用依赖库，再由依赖库回调 `libanswer.so`。另一个独立加载的库导出同名函数。测试检查局部重定位、按句柄查询、`RTLD_DEFAULT` 和显式提升至 `RTLD_GLOBAL` 后的结果。静态分派同时验证半字索引和带符号的 32 位跳转偏移。
- 运行时检查覆盖系统属性回调、设备 API 级别、ARM64 直接系统调用、线程清理、宽字符、格式化输出、文件错误码、timerfd、eventfd、ppoll 和 Looper。
- ARM64 测试库生成 12 帧静音 MP3，调用 Android 的 [Media NDK](https://developer.android.com/ndk/reference/group/media) 提取音轨并用同步解码器读回 PCM。日志 `media track=1 started=1` 后的 `pcm` 必须大于 0。无需联网、麦克风或音频输出。此项不验证第三方播放器、异步回调或受保护内容。
- 静态路径测试覆盖 256 个无导出名称、无展开表提示的间接回调。在 `static` 和 `load-only` 下，匿名映射申请执行权限必须得到 `EACCES`。默认模式验证写后切换权限、跨页、同次调用改写下一条指令和翻译计数。
- 事件循环检查覆盖 `epoll_create1`、`epoll_ctl`、`epoll_pwait`、64 位事件数据、临时信号掩码恢复和无效掩码长度。属性读取对比旧接口与回调接口。
- `syscall` 测试覆盖 timerfd 创建、设置、读取和失败时的错误码。直接 `svc` 必须返回原始负错误码并保留 libc 的 `errno`。

通过系统桥启动完整应用的步骤见[商店应用测试](../tests/store/README.md)。设备脚本和 ROM 属性见[首页](../README.md)。
