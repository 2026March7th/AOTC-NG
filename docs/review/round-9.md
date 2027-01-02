# 第九轮 · 分派直调、系统库与组件启动测试

[English](round-9.en.md) · [逐行审查记录](ledger.tsv) · [组件启动测试说明](activity-test.md)

本分支以 `2c4a307`（第八轮发布）为基线，包含 `49cbc34`、`8c808d1` 和 `e302d8b` 三次提交。

## 改动

| 提交 | 核对内容和结论 |
|---|---|
| `49cbc34` | 打开 `snx_recompiler_set_hook_direct_calls`，AOT 函数之间的调用和尾部分支也查分派表；`scripts/recompiler.patch` 在稀疏对象视图记录模块自己的 `stale` 映射，使缓存构建仍保留失效检查。`UNDEF_INST` 诊断带 LR。libc 的私有文件可执行 `mmap`（V8 代码页）被登记为动态范围；增加 `stpcpy`、`wcstol`、`readdir_r`、`__cmsg_nxthdr`；`host_file` 解析 `/system/lib64`、`/system/lib` 下 root 所有的系统库；刷新预构建。 |
| `8c808d1` | `tests/dynamic_memory.c` 覆盖私有文件可执行映射的登记、指令快照和原始 SVC 拒绝。 |
| `e302d8b` | `g_cmsg_nxthdr` 增加长度溢出（`len > UINT64_MAX - 7`）和 `cmsg < msg_control` 的边界拒绝；刷新预构建。 |

- 直接调用分派：`bridge.c` 在创建重编译器后设置 `snx_recompiler_set_hook_direct_calls(recompiler, 1)`，已编译代码中的直接调用与尾跳转改为经分派表，被 `mprotect` 撤回的入口不再从已编译代码到达。`recompiler.patch` 在稀疏对象视图中补上 `m->stale = (_Atomic uint8_t*)d->stale`，避免启用直接调用钩子后缓存模块构建因失效映射检查失败。
- 私有文件映射：`dynamic_memory.c` 只对经 libc 的 `MAP_PRIVATE` 文件映射放开 `PROT_EXEC`，并在 `replace` 中登记范围；原始 SVC 的文件型可执行或 `MAP_FIXED` 映射仍返回 `EACCES`。
- HLE 符号：`hle_libc.c` 增加 `stpcpy`（Linux）与 `wcstol`；`hle_posix.c` 增加 `readdir_r`（写入调用者 280 字节 bionic `dirent`，返回错误号本身）与 `__cmsg_nxthdr`（LP64 `msghdr` 偏移 32/40，8 字节对齐，长度不足 16 返回空；`e302d8b` 补上长度溢出和指针下界检查）。
- 系统库解析：`aotc.c` 的 `host_file` 接受 `/system/lib64/`、`/system/lib/` 下 root 所有且非组/全局可写的普通文件，拒绝含 `/..` 的路径并保留 `O_NOFOLLOW`；`/data/` 路径检查不变。
- 预构建：`prebuilt/libaotc.so` 为 `4cbd9972e4bc4399ca79d8e1b07005399067f7d639943452388530924f61f58a`，`prebuilt/SHA256SUMS` 同步。

## 验证

- `scripts/build.sh` PASS=19；`scripts/verify_logic.py`：24 条系统路由、60 个 ARM64 客库，清单一致。
- 主机测试（ASan/UBSan）：`static_entries`、`source_map`、`placement`、`packed_reloc`、`object_arenas`、`gles2_copy`、`format_args` 与 `tests/dynamic_memory.sh` 全部通过。
- 离线 Python 测试：`scripts/test_review.py` 6 项、`tests/store` 99 项、`tests/store/test_driver.py` 63 项通过；`tests/device-fixture.sh` 通过。

## 组件启动测试（独立测试，不是 `tests/store` 回归）

本轮另做了一份组件级启动测试，方法与状态定义见[组件启动测试说明](activity-test.md)，逐项结果见 [activity-fa1e8cc4.tsv](../measurements/activity-fa1e8cc4.tsv)。它不属于仓库原有的 `tests/store` 应用回归，不能与第 1–8 轮的 120 款应用结果直接比较。

摘要：API 30 x86-64 模拟器，桥 `fa1e8cc4` 对 119 款可安装应用（`com.microsoft.office.word` 在 API 30 安装报 `INSTALL_FAILED_OLDER_SDK`）共 4113 个组件与上一版 `28fccf09` 对比：启动成功（`ok` + `finished`）3106 对 3078，全通过应用 29 对 29；改善 81 项、变差 53 项、`ok`/`finished` 互换 37 项，另 1 项由 ANR 变为崩溃（剪映的 `DeeplinkActivity`）。失败分类（`libsgmainso` 的 `DaemonThread-6`、`com.le123.ysdq` 缺 `libjgdtc.so`、`cn.wps.moffice_eng` 缺 `libwlog.so` 等）与定向复测见该说明。
