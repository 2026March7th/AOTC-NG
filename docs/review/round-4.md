# 第四轮验证 · 大型静态对象与文件描述符

[English](round-4.en.md) · [上一轮](round-3.md) · [混合运行时的能力与限制](../HYBRID.md)

运行时 `27df6ec`，对应预构建 `5e544be`。[Android 16 QPR2、17 双系统构建与探针](https://github.com/2026March7th/AOTC-NG/actions/runs/52008031077)通过，包内 103 个文件已逐个核对。完整构建归档 SHA-256 为 `b86cc56a86a72da20b6bd0644b70e458b97c19911ad00680336f9663228821f1`，桥接库为 `1dea710dd456d740d665a931e380eaf8feb6a5ffa8930f3339ecec923bdd0f42`。

## 静态对象的容量限制

[此前的预编译实验](../measurements/prepare-7d54892.tsv)在两端装载高德 `libamaphorus.so` 时耗尽 1,310,720 KiB 的宿主指令区。`a2b98b2` 在 ScarletNX 的装载器写入前识别代码、只读数据或数据区不足。只有 Android x86-64 私有对象装载遇到容量不足时才重试一次。新代码区独立装载运行库，使用相同对象和 2 GiB 虚拟地址预留，保持 x86-64 相对寻址范围。旧入口一直有效，子进程逐区解除共享，最后一个模块释放时回收全部区域。单个对象仍必须能放入一个区域。内存和地址空间消耗随驻留模块增加。

- [构建与单元测试](https://github.com/2026March7th/AOTC-NG/actions/runs/52005963857)包含 ASan 和 UBSan 下的容量、错误返回、未发布对象清理和多区生命周期用例。
- [真实高德复测](https://github.com/2026March7th/AOTC-NG/actions/runs/52006731572)使用 `a2b98b2`。按系统随机安排预编译开启与关闭，各做一次干净安装。[四条记录](../measurements/prepare-a2b98b2.tsv)中两次预编译均完成，分别用时 107,968 和 35,996 毫秒。应用运行时累计静态编译从 55,206.368 降到 2.922 毫秒，从 54,411.232 降到 1,659.788 毫秒。两次预编译启动都发生 ANR。上述数字只衡量编译阶段，无法证明端到端启动加速。首个系统的主线程在 `linker_symbol` 等待互斥锁。
- 测试清单按实际装载顺序覆盖 33 款应用。其他应用照常启动。清单只供预编译工具使用，运行时没有按包名选择执行路径。

## 直接文件调用

[诊断样本](https://github.com/2026March7th/AOTC-NG/actions/runs/52005899671)为 QQ 音乐 21.0.7.8。两个系统均在 `libmer.so` 关闭空文件流前观察到 ARM64 调用 56 返回 `ENOSYS`。新桥让直接调用和 bionic `syscall()` 支持 `openat`、`close`，复用已有 ARM64 打开标志转换。访问控制由系统执行。没有跳过空流关闭或伪造描述符。

初版测试假设可打开 `/dev` 目录，[独立对照](https://github.com/2026March7th/AOTC-NG/actions/runs/52007917474)确认两个系统的 libc 和直接调用都返回 `EACCES`。最终探针改用应用私有临时文件，核对相对打开、设备及 inode、描述符标志、负错误码与 errno。[预备应用实验](https://github.com/2026March7th/AOTC-NG/actions/runs/52007455838)在 16 QPR2 日志不完整，任务超时。17 未预编译时 ANR，预编译后丢失焦点。不能由单次进入前台推断功能可用。
