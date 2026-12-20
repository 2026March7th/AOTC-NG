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

## 分层检查

前两项检查库路由和安装回退逻辑，使用临时目录模拟设备文件系统。最后一项需要 JDK 17、Android SDK 平台 34、Build Tools 34.0.0、`zip` 和一台已启动的 x86-64 测试模拟器。设置 `ANDROID_HOME`，确保能从 PATH 调用 `adb`。可将最后一行的参数替换为 `prebuilt/libaotc.so`。

```bash
python3 scripts/verify_logic.py
bash tests/device-fixture.sh
bash engine/src/android/tests/apk/run.sh out/libaotc.so
```

测试 APK 会安装并移除 `org.aotc.probe`，直接调用 NativeBridge 接口，预期日志为 `PASS arm64 result=42`。覆盖 APK 条目校验、依赖库构造、JNI 重载注册、25 个混合参数、NativeActivity 生命周期、设备 API 级别、文件错误码、timerfd、Looper 以及动态生成的 ARM64 代码。

完整应用还要通过系统桥启动。请参阅[商店应用测试](../tests/store/README.md)。设备脚本和 ROM 属性的检查方法见[首页](../README.md)。

探针在冷缓存和保留缓存的情况下各运行一次，均应输出 `PASS arm64 result=42`。额外检查 Android RELR 标签、ARM64 直接系统调用、格式化输出及同一地址的函数从返回 42 改写为返回 43。
