# Build and verify

[中文](BUILD.md) · English · [Source guide](HOW-TO-EDIT.en.md)

Use Linux x86-64 with Android NDK r26d, CMake 3.28 or newer, Ninja, Clang, GCC, Git, Python 3, Make, curl, tar, patch, zip and unzip. Run these commands from this repository in a dedicated scratch build tree.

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

`prepare_gfx.sh` verifies and stages volk and Vulkan-Headers, compiles eight shaders and generates a minimal SDL adapter. `build.sh` copies and verifies bridge sources before calling `rebuild_official_engine.sh`. That script generates an EGL/GLES interface list from the NDK, compiles the core and bridge with NDK Clang, links libdeflate statically and checks the ELF output. See `scripts/build.log` for details.

The manual [prebuilt workflow](../.github/workflows/prebuilt.yml) runs the build, emulator probe and static checks. Its `full-prebuilt` artifact contains `prebuilt.zip`. The archive includes the new bridge, the checked-in guest files, device scripts and a fresh manifest. Guest binaries are copied, not rebuilt. Local packaging leaves the checkout untouched. Verify the unpacked directory with `sha256sum -c SHA256SUMS`.

## Preparing objects before launch

Use `out/aotc-prepare` (packaged as `bin/aotc-prepare`) on Android x86-64, under the same non-root UID as the consumer. Use an existing private directory with mode 0700 and absolute paths.

```sh
"$TOOLS/aotc-prepare" "$TOOLS/libaotc.so" "$CACHE" \
  "$APK!/lib/arm64-v8a/libexample.so"
```

The helper also accepts extracted files. Supply top-level libraries in runtime load order. Dependencies are resolved automatically. Expect `guest=0` on preparation and cache hits on the second run. Set `AOTC_MODE=load-only` and the same `AOTC_CACHE` before initializing NativeBridge in another process. Third-party APKs require integration with their host for this step. The system bridge defaults to static compilation at library load.

To reuse objects across different load orders, prefix the preparation command with `AOTC_LAYOUT=record` in a fresh private staging directory. Publish the directory only on success. The runtime reads `android-aot/placement-v1` unless `AOTC_LAYOUT=0` is set. Up to 128 hints describe file names, sizes and alignments. The engine recomputes addresses and may reserve up to a quarter of the remaining window. Invalid plans fall back to normal allocation. Object keys and entry validation still apply.

During the build, [jni_calls.py](../scripts/jni_calls.py) reads the NDK Clang C syntax tree and generates typed calls for fixed JNI signatures, including floating-point arguments. Variadic and `va_list` calls still use their A forms. The [table test](../tests/jni_table.py) checks all 233 JNI 1.6 slots. Generated code stays in the build tree.

## Pull request checks

[PR Checks](../.github/workflows/pr-check.yml) runs when a pull request targeting `main` is opened, reopened or updated with new commits. You can also start it manually. Five jobs check source and workflow syntax, the checked-in package and image configuration, host C tests with ASan/UBSan, offline Python tests, and installation and rollback in a temporary directory. A new commit cancels the previous run for that PR. See the Actions summary for results. ShellCheck warnings and a stale [review inventory](review/README.en.md) are advisory. Shell syntax errors, ShellCheck errors and tool failures fail the source check. The workflow neither rewrites the inventory nor merges PRs.

The checks download actionlint and Pillow, but no store APKs, and do not connect to a device. The [manual prebuilt workflow](../.github/workflows/prebuilt.yml) still runs the ScarletNX-dependent formatting test, the full NDK build and emulator probes.

## Verification

The first two commands check library routing and exercise install and rollback in a temporary directory. The APK probe requires JDK 17, Android SDK platform 34, Build Tools 34.0.0, `zip` and one running x86-64 test emulator. Set `ANDROID_HOME` and put `adb` on PATH. Use `prebuilt/libaotc.so` in the last command to test the bundled binary.

```bash
python3 scripts/verify_logic.py
bash tests/device-fixture.sh
bash engine/src/android/tests/apk/run.sh out/libaotc.so --smoke
```

`--smoke` starts seven processes. An empty cache must fail in `load-only` mode, and `prepare` must save objects with zero guest executions. The following `load-only`, default `hybrid` and `static` runs must reuse cached objects with no recovery on ordinary calls. The default hybrid test also jumps to an unpublished mid-function entry. It must return 42 twice and log `hybrid fills=1 reused=1`. The last two launches check all four AOT/JIT call directions and writable code pages. They still check results and dispatch counts, but do not read benchmark clocks or emit timing samples. The APK is uninstalled afterward.

Use `--benchmark` (50,000 calls per round) or `--long-benchmark` (2 million) for timings. Both skip the version-specific default hybrid counter checks for cross-version comparison. With no option, the script still runs every phase with short timings. A zero or non-advancing benchmark clock produces a `CALL_CLOCK_INVALID` or `MUTABLE_CLOCK_INVALID` log containing the raw readings and fails the run. Failed runs are not used for performance statistics.

With `aotc-prepare` beside the input bridge, the script also runs the CLI four times in a separate temporary cache. It truncates one object before the third run. Expect 4, 0, 1 and 0 builds, with 0, 4, 3 and 4 hits respectively. Every run must report `misses=0 guest=0`.

- Loading and calls cover APK validation, sibling constructors, Android RELR relocations, overloaded JNI methods, v8 trampoline reuse, nine CriticalNative integer arguments, 25 mixed arguments, bitmap pixel access and NativeActivity callbacks.
- `libanswer.so` calls a dependency that calls back into its parent. An independently loaded library exports the same function name. Checks cover local relocations, explicit handles, `RTLD_DEFAULT` and promotion to `RTLD_GLOBAL`. Switch probes exercise halfword indices and signed 32-bit displacements.
- Runtime checks exercise property callbacks, the device API level, raw ARM64 system calls, thread cleanup, wide strings, formatting, file errors, timerfd, eventfd, ppoll and the looper.
- The ARM64 test library generates twelve silent MP3 frames and calls the Android [Media NDK](https://developer.android.com/ndk/reference/group/media) to extract a track and decode it synchronously. Expect `media track=1 started=1` with a positive PCM byte count. This offline test needs no microphone or audio output. Third-party playback, asynchronous callbacks and protected media are outside its scope.
- The static test calls 256 hidden functions through relocated pointers without unwind table hints. The `static` and `load-only` tests require `EACCES` for anonymous executable mappings. Hybrid checks permission transitions, page boundaries, modifying the next instruction in the same invocation and translation counts.
- Event loop checks cover `epoll_create1`, `epoll_ctl`, `epoll_pwait`, 64-bit payloads, temporary signal mask restoration and an invalid mask size. Property tests compare the legacy and callback APIs.
- The timerfd tests verify creation, setting, reading and errors through `syscall`. Raw `svc` must return negative error numbers and preserve libc `errno`.

Run the [store application tests](../tests/store/README.md) to exercise the system bridge. See the [README](../README.en.md) for device scripts and ROM properties.
