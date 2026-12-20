# Android 16 QPR2 和 17 的 ARM64 实测

> 历史记录，使用仍有按需编译的旧桥。当前版本见[静态翻译实测](STATIC-AOT.md)。

中文 · [English](ANDROID16-17.en.md) · [逐包记录](measurements/yingyongbao.tsv) · [补充测试](measurements/media-jni.tsv) · [原始计时](measurements/timings-16-17.tsv)

**结论**　136 个同包、同系统、同版本对照中，按 Home 后回到同一进程且没有检测到崩溃或 ANR 的，AOTC 有 39 个，NDK Translation 有 74 个。当前版本仍适合开发测试，尚未达到日常使用目标。

## 测试范围

2026-12-20，[应用宝清单](../tests/store/yingyongbao.tsv)包含 137 个新包，和 Android 11 的清单没有重复。APK 只有 `lib/arm64-v8a` 一种原生库目录，未重签。下载后校验 SHA-256，安装后再检查 `primaryCpuAbi`。每个包只分配到一个系统。两次 NDK 对照在运行 Edge 时模拟器失联，此后 Edge 单独用 AOTC 测试。补测后 137 个包均已确认安装，136 个有同版本 NDK 对照。

[主测试](https://github.com/2026March7th/AOTC-NG/actions/runs/50596223502)和[缺包补测](https://github.com/2026March7th/AOTC-NG/actions/runs/50597657026)均使用临时 Docker 容器、KVM、两个虚拟 CPU 与 SwiftShader。宿主下载 APK，容器断网。没有登录、付费、授权设备权限或访问个人账号。先运行系统桥，再挂载受测桥并核对摘要。没有安装可选 guest 库。补测仅替换下载失败的行，保留原系统和版本。[复测方法](../tests/store/README.md)

| 桥 | Android | 计划 | 确认 ABI | 进入前台 | 有点击 | 隐私同意 | 功能点击 | 恢复稳定 | 点击后稳定 | 崩溃日志 | ANR |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| AOTC | 16 QPR2 | 69 | 69 | 38 | 29 | 28 | 2 | 17 | 10 | 43 | 1 |
| AOTC | 17 | 68 | 68 | 35 | 21 | 19 | 3 | 22 | 10 | 32 | 0 |
| AOTC | 16 + 17 | 137 | 137 | 73 | 50 | 47 | 5 | 39 | 20 | 75 | 1 |
| NDK Translation | 16 QPR2 | 68 | 68 | 60 | 40 | 38 | 5 | 41 | 23 | 6 | 3 |
| NDK Translation | 17 | 68 | 68 | 53 | 35 | 30 | 5 | 33 | 17 | 7 | 1 |
| NDK Translation | 16 + 17 | 136 | 136 | 113 | 75 | 68 | 10 | 74 | 40 | 13 | 4 |

- 各列按不同包计数，可以重叠。可见启动页、按钮点击和业务成功分别判定。稳定要求 Home 后进程仍在，再次启动时同一进程恢复前台。失败日志也可能来自子进程，未做长时间后台保活测试。
- 107 个 AOTC 样本有原生库加载成功日志，111 个在执行构造函数之前编译了至少一个静态入口。这两项可能分开出现。拼多多的“分类”点击后画面变化，但截图显示离线错误，不能计作分类内容加载成功。
- [媒体和 JNI 专项](https://github.com/2026March7th/AOTC-NG/actions/runs/50596203826)及[补测](https://github.com/2026March7th/AOTC-NG/actions/runs/50597691883)单独统计。番茄畅听在 `libsscronet.so` 中止，哔哩哔哩点击接受后发生 ANR。没有确认媒体播放成功。没有在线流媒体、持续帧率或功耗结论。

## 引擎变化

[构建](https://github.com/2026March7th/AOTC-NG/actions/runs/50595521581)使用 NDK r26d。17 项产物校验、44 个 C 文件的 Clang 静态分析及 ShellCheck 均通过，完整包有 101 项文件摘要。桥 SHA-256 为 `2cd6eeebd41a9d769757ddd33e58ec3f94d3f5b2d2a71df08dbe612712710fbe`。

[分版本探针](https://github.com/2026March7th/AOTC-NG/actions/runs/50596182679)、[Android 11 构建探针](https://github.com/2026March7th/AOTC-NG/actions/runs/50595521581)和[8.0、16 QPR2、17 容器复测](https://github.com/2026March7th/AOTC-NG/actions/runs/50597381472)覆盖 API 26–37。探针直接调用桥，检查重定位、构造器、JNI、CriticalNative 参数、位图和 NativeActivity。低版本系统没有跑这批 137 个应用。Android 6、7 未验证。8.0、16 和 17 的独立探针早期出现时间戳解析或模拟器图形服务故障，最终按独立启动标记复核。

[ART 的注册路径](https://android.googlesource.com/platform/art/+/refs/heads/android16-qpr2-release/runtime/jni/jni_internal.cc#2788)会请求转换函数指针。v8 接口保留已有的宿主跳板并识别来宾代码，避免再次转换产生空地址。在[首轮 v3](https://github.com/2026March7th/AOTC-NG/actions/runs/50592019293)和最终版都确认 ABI 的 122 个包中，带崩溃日志的从 105 个变为 66 个。先前触发 `native_method != nullptr` 的 81 个可配对包中，0 个再次触发该断言，43 个仍有崩溃或 ANR，26 个恢复稳定。两轮点击策略有变化，不能把全部差异归于单次改动。

加载库时，编译器从重定位后的构造器和 JNI 等入口做有界静态翻译，缓存可重定位对象。未覆盖的函数和动态代码仍会在运行时翻译。

## 性能

在两边恢复稳定、记录首帧且 AOTC 确认加载原生库的 33 个包中，逐包计算 AOTC 与 NDK Translation 的首帧耗时比，中位数为 0.973。再要求两边都有点击时剩 17 个，中位数为 0.989。这只反映幸存样本的首帧时间。

独立整数平滑负载每组执行 12 次，校验计算结果，舍弃前两次后取中位数，单位为毫秒。计时缺失或轮次重复的格子留空。运行器差异明显，不能从单组推算原生性能占比。

| 构建与系统 | x86-64 | NDK Translation | AOTC | Houdini |
|---|---:|---:|---:|---:|
| v8 主测 16 | 1.982 | 13.429 | 5.847 | — |
| v8 主测 17 | 22.715 | 6.979 | 8.239 | — |
| v8 专项 16 | 9.461 | 8.731 | 16.617 | — |
| v8 专项 17 | — | 18.460 | 15.339 | — |
| [v3 对照 17](https://github.com/2026March7th/AOTC-NG/actions/runs/50592885446) | 1.649 | 10.062 | 5.618 | 4.374 |

Houdini 对照使用[指定版本](https://github.com/YHYxxc/vendor_intel_proprietary_houdini/commit/95e26fc3b261e480761c5e3994467131cef0e2f4)。Android 16 初始化失败。17 的有效计时对应旧接口构建，运行日志提示商业许可限制，后续未再运行。发布包不含 Houdini。
