# AOTC-NG

**Android x86-64 平台上的 ARM64 → x86-64 静态翻译系统层（NativeBridge）。**

> 中文 | [English](README.en.md)

## 简介

AOTC-NG 通过标准 `NativeBridgeItf` 由 ART/zygote 透明加载 `libaotc.so`，将 ARM64 应用的 `.so` 一次性重编译为 x86-64（带磁盘 JIT 缓存）。运行时无解释器、无指令分发。

系统层基于官方 ScarletNX 重编译器，遵循 GPLv3 授权。哔哩哔哩车机版已验证可正常启动运行。

## 快速开始

`prebuilt/` 目录包含开箱即用的编译产物：

```
prebuilt/
├── libaotc.so          # NativeBridge 核心库（md5 51e7c158a79d7107555449e8418cef26）
├── guest/              # Google 官方 ARM64 库（翻译素材）
└── scripts/            # 设备安装 / 恢复 / 验证脚本
```

设备需 root（无需 ADB）：

```bash
# 将 prebuilt/ 拷贝至设备 /sdcard/aotc-ng/
su -c 'sh /sdcard/aotc-ng/scripts/install.sh'   # 安装
reboot                                           # 重启
su -c 'sh /sdcard/aotc-ng/scripts/verify.sh'    # 验证并回传日志
```

卸载：`su -c 'sh /sdcard/aotc-ng/scripts/restore.sh'` 后重启。

> 集成到 ROM 时，`build.prop` 与 ramdisk 的 `default.prop` 均须写入 `ro.dalvik.vm.native.bridge=libaotc.so`，否则后者覆盖前者导致加载旧 bridge。

## 架构

| 库类型 | 处理方式 | 代码位置 |
|---|---|---|
| 系统库（libc/libm/libEGL/libz/...） | 走 HLE，经 `open_host()` / `hle_kernel_syscall()` 调用真内核 | `engine/src/android/bridge/hle_*.c` |
| 非系统库（app 私有 NDK 库、libsqlite/libc++/libicu...） | 由重编译器真实翻译为 x86-64 | `engine/src/android/bridge/linker.c` 的 `load_needed` |

NativeBridge 接口实现位于 `engine/src/android/nativebridge/`（`aotc.c`、`trampoline.c` 等）。

## 目录

```
.
├── engine/src/android/   # 系统层源码（bridge + nativebridge）
├── prebuilt/             # 编译产物与设备侧脚本（开箱即用）
├── scripts/              # 开发侧构建与校验脚本
├── docs/                 # 源码修改指南、构建说明
├── LICENSE / CREDITS.md  # 授权与第三方许可
└── README.md
```

## 修改源码

参阅 [`docs/HOW-TO-EDIT.md`](docs/HOW-TO-EDIT.md)（英文 [`.en.md`](docs/HOW-TO-EDIT.en.md)）。所有修改仅在 `engine/src/android/` 内进行，修改后执行 `bash scripts/build.sh` 重建。

## 构建

参阅 [`docs/BUILD.md`](docs/BUILD.md)（英文 [`.en.md`](docs/BUILD.en.md)）。

## 授权

底层引擎为 GPL-3.0-or-later，源码与授权声明见 `LICENSE`、`CREDITS.md`。`prebuilt/guest/` 中的 Google 官方库按其原始许可使用。
