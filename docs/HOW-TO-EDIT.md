# 源码修改指南

> 中文 | [English](HOW-TO-EDIT.en.md)

本项目采用 GPLv3 授权，源码与全部改动公开。本文档按场景说明各模块的修改位置、操作步骤与验证方法。

## 基本约定

**所有修改仅在 `engine/src/android/` 目录内进行。** 该目录为唯一真相源；`scripts/build.sh` 会将其同步至构建树并逐字节校验，其他位置的改动不生效。

修改后执行：

```bash
bash scripts/build.sh            # 同步并重建，约 7 分钟
python3 scripts/verify_logic.py  # 逻辑校验，预期 13/13
```

产物位于 `out/libaotc.so`。

---

## 场景 1：应用抛出 UnsatisfiedLinkError / native 方法未找到

该问题通常由 JNI 方法名映射错误引起。

1. 打开 `engine/src/android/bridge/jni.c`。
2. 定位 `mangle()`（约 755 行）：该函数将 JNI 短名（如 `Java_com_xxx_foo`）转换为 guest 侧查找键。ART 传入的短名附带长度，但在 native-bridge 路径下该长度常为 0（参见 `nativebridge/aotc.c` 约 297 行 `nb_get_trampoline` 的注释）。处理时应按 `Java_` 命名规则自行解析，不依赖该长度。
3. 定位 `native_function()`（约 768 行）与 `bridge_jni_native_by_jni_name()`：二者构成"按名称查找原生方法"的兜底逻辑。新增方法映射在此处添加。
4. 通过 `aotc-jni` 日志标签定位：`jni_register_natives()`（约 486 行）每次注册输出 `REGN +%d/%d`。若 `+%d` 为 0，表示签名未匹配，检查 `jni_diag("REGN", ...)`（约 506、521 行）输出的类名与签名。
5. 修改后执行 `bash scripts/build.sh`，并在设备上运行 `logcat -s aotc-jni`，确认 `REGN` 行变为 `+N/N`。

**禁止**：不得为特定应用添加"方法名匹配即返回固定值"的桩。此类兜底已在当前版本中移除；缺失实现的方法应由 ART 抛出 `UnsatisfiedLinkError`。

---

## 场景 2：系统库函数行为异常 / 函数缺失

以 `open`、`getprop`、`pthread_*` 为例。

1. 打开 `engine/src/android/bridge/hle.c`。文件顶部 `system_libraries[]`（约 14 行）为走 HLE 的库黑名单，`hle_is_system_library()`（约 21 行）负责判定。新增 HLE 库时加入该数组。
2. 具体实现分布于 `hle_*.c`：
   - 属性（`__system_property_get`）→ `hle_libc.c`，值表约 1042 行（sdk=37、release=17、abi=arm64-v8a 等）。修改机型或指纹在此处。
   - `__progname`（约 262 行）、fortify 系列（约 515 行起）位于同文件。
   - pthread / mmap → `hle_posix.c`、`hle_thread.c`。
   - 进程信息 → `hle_proc.c`。
3. 新增函数方法：参照 `hle_libc.c` 约 1640 行的注册项 `{"__system_property_get", system_property_get, NULL}`，编写 `static void my_func(CPU* c, void* data)` 并加入对应导出表。
4. 修改后执行 `bash scripts/build.sh`，确认 `out/libaotc.so` 的 md5 发生变化。

---

## 场景 3：库的翻译 / HLE 路由调整

核心逻辑位于 `engine/src/android/bridge/linker.c` 的 `load_needed()`（约 443 行）：

```c
if (hle_is_system_library(name)) {
    // 系统库 → 强制 HLE，即使 guest 目录存在同名文件也不加载
} else {
    // 非系统库 → app 私有目录优先，其次 guest 根 /system/lib64/aotc/guest
}
```

guest 库根由 `linker_set_extra_dir()`（约 106 行）设置。使某非系统库走真实翻译时，不要将其加入 `hle.c` 的 `system_libraries[]`；某库翻译持续失败时，可临时加入黑名单改走 HLE。

修改此处须谨慎——该判断是项目核心，错误将导致大范围崩溃。修改后务必在设备上运行 `verify.sh`。

---

## 场景 4：应用启动崩溃 / JIT 写入 /tmp 失败

检查 `engine/src/android/nativebridge/aotc.c` 的 `nb_initialize()`（约 167 行）。官方重编译器（API 24，无 SNX_MEMFD）将 JIT 模块文件写入 TMPDIR，而 Android 无 `/tmp`。代码将 TMPDIR 指向应用私有 `code_cache`（`private_dir`）：

```c
const char* tmp = g_libdir ? g_libdir : g_cache_dir;
mkdir_p(tmp);
setenv("TMPDIR", tmp, 1);
```

**该设置必须对每个应用进程执行**（原因见代码注释：fork 出的应用不得继承 zygote 的 TMPDIR）。修改时不得将其移至仅执行一次的位置。诊断信息见 `aotc-diag` 标签的 `INIT TMPDIR=...` 行。

---

## 场景 5：新增 Google 官方 guest 库

1. 将 `.so` 文件放入 `prebuilt/guest/lib64/arm64/`。
2. 确认该文件**不在** `prebuilt/guest/system_libraries.txt` 黑名单中——系统库必须走 HLE，不得翻译。
3. `prebuilt/scripts/install.sh` 按黑名单过滤后安装至设备。新增库无需重编引擎，但重装时需重新执行 install。

---

## 场景 6：修改 build.prop 后不生效

Android-x86 启动时，ramdisk 的 `default.prop` 会**覆盖** `system/build.prop` 中的 `ro.dalvik.vm.native.bridge`。若仅将 `build.prop` 改为 `libaotc.so`，而 ramdisk 中仍为 `libnb.so`，系统将加载旧 bridge。

`scripts/install.sh`（约 77 行起）已处理 build.prop 一侧；**ROM 集成时须同时修改 ramdisk 一侧**，两处均写入 `libaotc.so`。验证：

```bash
getprop ro.dalvik.vm.native.bridge   # 必须返回 libaotc.so
```

---

## 修改后验证

```bash
# 1. 静态逻辑校验
python3 scripts/verify_logic.py        # 预期 13/13

# 2. 重建（约 7 分钟）
bash scripts/build.sh
md5sum out/libaotc.so                  # 确认产物已更新

# 3. 设备验证（需 root，无需 ADB）
#    将目录拷贝至 /sdcard/aotc-ng/ → su -c 'sh scripts/install.sh' → 重启
su -c 'sh /sdcard/aotc-ng/scripts/verify.sh'   # 回传日志
logcat -s aotc-diag aotc-jni aotc-fatal
```

出现 `aotc-diag [LOAD] OK` 且 `aotc-fatal` 为空即为通过。

---

## 小结

仅修改 `engine/src/android/`，修改后运行 `build.sh`。不得添加假值桩，真机环境不予通过。
