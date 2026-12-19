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
├── rebuild_official_engine.sh      # 核心构建链
└── AOTC-NG/                        # 本仓库
    ├── engine/src/android/         # 唯一真相源
    └── scripts/build.sh
```

在该布局下执行：

```bash
bash scripts/build.sh
```

脚本先将 `engine/src/android` 全量同步到构建树并逐字节校验，再调用 `rebuild_official_engine.sh`：

1. 用 NDK clang 重编 recompiler core（33 个 `.o`，TLS 模型改为 global-dynamic）
2. 编译 bridge 源码与适配层
3. 用 NDK 编译官方 libdeflate v1.26 并静态链入
4. 链接为 `libaotc.so`，回收至 `out/libaotc.so`

## 校验

```bash
python3 scripts/verify_logic.py    # 系统库路由逻辑等价性，预期 13/13
```

设备侧验证使用 `prebuilt/scripts/verify.sh`，抓取 `aotc-diag` / `aotc-fatal` / `aotc-jni` 日志。

> 集成到 Android-x86 时，`build.prop` 与 ramdisk 的 `default.prop` 均须写入 `ro.dalvik.vm.native.bridge=libaotc.so`，否则加载旧 bridge。
