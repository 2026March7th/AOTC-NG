# 商店应用测试 · Store app tests

在 GitHub Actions 手动运行 [Isolated store APK comparison](../../.github/workflows/compatibility.yml)。工作流分 12 组，每组使用独立的 Android 11 Google APIs x86-64 模拟器。下载在宿主完成，应用运行在断网的 Docker 容器内。需要 Linux、KVM 和兼容的 Android SDK。该工作流不会在提交时自动运行。

Run the workflow manually on GitHub Actions. Each shard starts its own Android 11 Google APIs x86-64 AVD inside a Docker container with networking disabled. Package downloads run on the host. Use only disposable runners with KVM. Do not point the driver at a personal device.

## 样本和操作 · Inputs and actions

- `apps.tsv` 固定包名、商店版本、文件和 SHA-256。单文件名来自 [F-Droid](https://f-droid.org/repo/)，腾讯链接来自应用宝的[番茄畅听](https://a.app.qq.com/o/simple.jsp?pkgname=com.xs.fm)和[哔哩哔哩](https://a.app.qq.com/o/simple.jsp?pkgname=tv.danmaku.bili)页面。下载失败或摘要不符记为缺失。仓库不提供 APK。
- `fetch.py` rejects duplicate packages, checks SHA-256 and requires the exact ABI set in `lib/*/*.so`. The optional x86-64 APK has the same version name. Original APKs are neither repacked nor signed again.
- `run.sh` checks the emulator and bridge, runs the x86-64 and stock ARM64 controls, then bind-mounts the candidate over the stock bridge in the disposable AVD. It verifies the bytes seen by PID 1 and restarts the framework. The test exercises the bridge without installing the optional guest directory or editing system properties.
- `drive.py` installs one APK at a time, verifies `primaryCpuAbi` and launches its main activity. It prefers a named control and otherwise tries a canvas input. It records screenshots, foreground state, process survival, native loads and crash logs. Each app is removed before the next install. No accounts or online playback are tested.
- `benchmark.sh` compiles one scalar image smoothing kernel for both ABIs. It runs separately from the store sample. Compare checksums for all 12 calls and take the median of calls 3–12. Compare only on the same runner. Failed or incomplete trials have no timing ratio.

## 汇总 · Report

下载并解压各组产物，保留 `evidence/store-0/aotc/results.jsonl` 等目录结构。使用 Python 3.11 或更高版本。

```bash
python3 tests/store/report.py evidence --tsv results.tsv
```

`observed` 表示操作后同一进程仍在前台，变化像素比例超过 0.2% 且超过空闲变化的 1.5 倍。`unchanged` 表示未观察到足够变化。汇总启动数另要求 `am start -W` 返回有效的 `TotalTime`。`display_ms` 来自 ActivityTaskManager 的 Displayed 日志，即使 `am start` 超时也可能存在。`no-screenshot` 表示屏幕受保护，只尝试已确认的入口控件。动画、提示框和网络错误页也会改变画面。要认定功能通过，还需检查截图和应用特有的断言。

A changed frame is a screening signal. It can include animations, prompts and offline pages. Report package coverage, confirmed library loads and feature checks separately. `cold_ms` measures first launch after installation. `restart_ms` measures a force-stop followed by a new launch with app data intact. Neither measures frame rate or media throughput.
