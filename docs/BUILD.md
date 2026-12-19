# 构建指南

> 中文 | [English](BUILD.en.md)

源码修改请参阅 [`HOW-TO-EDIT.md`](HOW-TO-EDIT.md)。`prebuilt/` 已提供编译好的产物，仅在需要修改系统层源码时执行构建。

## 前置依赖

- Android NDK r26（clang）；默认 `/opt/android-ndk`，可用 `NDK=/path/to/ndk` 覆盖
- `git`、`cmake`、`ninja`、`python3`、`make`
- 官方 ScarletNX recompiler core 源码（工程从官方仓库获取，本仓库仅含 `src/android` 系统层源码）

## 构建流程

`scripts/build.sh` 依赖如下工作区布局：

```
WORK/
├── ScarletNX/                      # 官方源码树（构建目标）
├── official/nb/out/                # 构建产物目录
├── gfx-deps.tar.gz                 # 图形 HLE 依赖（可改用已展开的 gfx-deps/）
└── AOTC-NG/                        # 本仓库
    ├── engine/src/android/         # 唯一真相源
    └── scripts/                    # build.sh 和 rebuild_official_engine.sh
```

在 Linux x86-64 上使用独立的 ScarletNX 构建树。默认工作目录为 `/workspace`。以下命令从本仓库出发，在新目录中构建。需要 CMake 3.28 或更高版本、主机的 Clang、GCC、`curl` 和 `tar`。

```bash
export AOTC_WORK="$(mktemp -d)"
export NDK=/path/to/android-ndk-r26d
git init "$AOTC_WORK/ScarletNX"
git -C "$AOTC_WORK/ScarletNX" fetch --depth=1 https://github.com/scarletnx/ScarletNX.git 0f247545850ba123ba0e30045d08fa2c74bbc99e
git -C "$AOTC_WORK/ScarletNX" checkout --detach FETCH_HEAD
bash scripts/prepare_gfx.sh
bash scripts/build.sh
```

`prepare_gfx.sh` 按 ScarletNX 的 `cpmfile.json` 下载并校验 volk 和 Vulkan-Headers，用 NDK 的 glslc 编译 8 个着色器，并生成原版使用的最小 SDL 窗口适配层。它不提供桌面 SDL 窗口。已有 `gfx-deps.tar.gz` 或完整的 `gfx-deps/` 时跳过这一步。

脚本先将 `engine/src/android` 全量同步到构建树并逐字节校验，再调用 `rebuild_official_engine.sh`：

1. 用 NDK clang 重编 recompiler core（33 个 `.o`，TLS 模型改为 global-dynamic）
2. 编译 bridge 源码与适配层
3. 用 NDK 编译官方 libdeflate v1.26 并静态链入
4. 链接为 `libaotc.so`，回收至 `out/libaotc.so`

## 校验

### APK 内 ARM64 库

在 Linux x86-64 上准备 JDK 17、Android SDK（平台 34 和 Build Tools 34.0.0）、NDK、`zip` 和一台已启动的 x86-64 测试模拟器。设置 `ANDROID_HOME` 和 `NDK`，将 `adb` 加入 PATH。脚本安装并移除测试应用 `org.aotc.probe`，无需修改系统桥。

```bash
# 快速测试。参数为项目固定版本的 ScarletNX 目录和含 libdeflate.h 的 v1.26 目录
bash engine/src/android/tests/apk/run-patch.sh /path/to/ScarletNX /path/to/libdeflate
# 完整构建的回归测试
bash engine/src/android/tests/apk/run.sh out/libaotc.so
```

测试应用的 x86-64 驱动直接调用 NativeBridge 回调，从 APK 加载两个未压缩的 ARM64 库，检查依赖库构造函数和 JNI 计算结果。预期日志为 `PASS arm64 result=42`。快速模式仅重编加载器、入口和 ZIP 代码，复用预编译引擎，两个动态库各有链接器状态。它不覆盖系统自动选择 ABI、跨库全局查找或完整 ROM 集成。

### 路由检查

```bash
python3 scripts/verify_logic.py    # 系统库路由逻辑等价性，预期 13/13
```

设备侧验证使用 `prebuilt/scripts/verify.sh`，抓取 `aotc-diag` / `aotc-fatal` / `aotc-jni` 日志。

> 集成到 Android-x86 时，`build.prop` 与 ramdisk 的 `default.prop` 均须写入 `ro.dalvik.vm.native.bridge=libaotc.so`，否则加载旧 bridge。
