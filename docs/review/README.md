# 逐行审查与故障复现

[English](README.en.md) · [全仓清单](inventory.tsv) · [审查记录](ledger.tsv) · [0xc 样本](../measurements/fault-0xc.tsv)

[第九轮分派直调、系统库与组件启动测试](round-9.md) · [组件启动测试说明](activity-test.md) · [第八轮双系统应用、代码页与混合缓存](round-8.md) · [第七轮 ANR 线程归属、PDF 预览与缓存对照](round-7.md) · [第六轮 ART 诊断、启动等待与 PDF 原文预览](round-6.md) · [第五轮点击核实、功能断言与预编译](round-5.md) · [第四轮应用、四方计时与候选版回退](round-4.md) · [第三轮文件调用与应用回归](round-3.md) · [第二轮回归与缓存对照](round-2.md) · [首轮审查、应用回归与四组性能对照](round-1.md)

## 如何核对

清单按 Git 暂存区生成，列出除清单自身以外的每一个文件。覆盖率的分母是 `source` 类文件的总行数，包含引擎、脚本、测试和工作流。文档、数据、打包内容和二进制分别统计。删除的源码不计入已审行数。依赖构建时下载的 ScarletNX 源码还需单独审查。

记录按路径、完整 Git blob、提交、闭合行区间、发现、修复和验证组织。相交区间只计一次。文件内容变更后，历史记录保留，覆盖率自动扣回，复审后再登记。工具能核对内容与行号，无法代替人工判断。

历史校验要求提交能从当前 HEAD 到达，且对应路径的文件内容与记录一致。仅在其他分支或本地残留的对象不能作为依据。PR 的包检查会核对历史，清单未刷新仍单独告警。

本轮将 76 条历史记录关联到文件内容相同的主线提交。[未能核实的历史记录](unverified-history.tsv)保留原始信息，不参与统计。其中旧版驱动的 690 行快照无法在主线找到，695 行版本有独立记录。

在完整克隆中先暂存代码与记录，再执行以下命令。使用 `--verify-history` 会逐项核对引用的提交，浅克隆可省略此参数。

```sh
python3 scripts/test_review.py
python3 scripts/review.py --write --verify-history
git add docs/review/inventory.tsv
python3 scripts/review.py --check --verify-history
```

## 证据与限制

[基线 50638656236](https://github.com/2026March7th/AOTC-NG/actions/runs/50638656236) 使用[固定的应用宝样本](../../tests/store/daily120.tsv)，每款只测原分配的一个系统。84/120 进入前台，39/120 在同一进程完成切后台与恢复且未见崩溃或 ANR。恢复组仅 5 款在功能点击后有可见变化，未确认实际播放。50 款崩溃，16 款 ANR，二者有重叠。

| 运行 | 可复核的结果 |
| --- | --- |
| [原始记录](../measurements/fault-0xc.tsv) | 23 款应用、24 份读取 0xc 的崩溃记录。按 PID 和 TID 匹配，最后成功加载的库均为 `libmsaoaidsec.so`。映射名 `snx-jit-code` 不能区分 AOT 与补编。 |
| [指令映射](https://github.com/2026March7th/AOTC-NG/actions/runs/50650558041) | 三例均在静态对象中。`com.jdd.motorfans` 和 `com.skyplatanus.crucio` 的保存 PC 为 +0xed8c，实际故障指令为 +0xedb0。`com.baidu.tieba` 分别为 +0xe1c0、+0xe1e4。偏移相对于各自的库基址。 |
| [导入跟踪](https://github.com/2026March7th/AOTC-NG/actions/runs/50651589196) | 初始化时 `mmap` 返回失败。代表样本随后以空指针为基址在 +0xedb0 读取偏移 12。其余样本尚不能一律归为同一条指令。 |
| [隔离实验](https://github.com/2026March7th/AOTC-NG/actions/runs/50653247363) | 临时分配只读写的宿主页后，六例转为在未经封存的地址上触发 `NO_CODE`。仍为失败。不可据此启用匿名代码执行、放宽补编范围或跳过原始调用。 |
| [哔哩哔哩 ANR](https://github.com/2026March7th/AOTC-NG/actions/runs/50649093540) | 主线程等待，工作线程处于加载与编译路径。进程累计编译约 17.47 秒，编译锁等待仅约 2.45 微秒。此样本优先优化加载时编译。 |
| [预编译复测](https://github.com/2026March7th/AOTC-NG/actions/runs/50652496856) | 哔哩哔哩与两款爱奇艺仍在 ART 的 `Thread::DumpJavaStack` 处失败。番茄畅听未证实实际播放。缓存命中、进入界面、完成业务功能分别统计。 |

## 下一步

优先核实手动加载映像的段权限与生命周期，再处理跨 ABI 的 ART 输出流及线程同步。只允许经过验证的只读 ELF 进入静态翻译。继续审查 ELF 重定位、JNI、线程、图形和媒体接口。第三方二进制仍须逐项核对来源、许可与版本。每次修复都要在相同 APK 和镜像上复测。
