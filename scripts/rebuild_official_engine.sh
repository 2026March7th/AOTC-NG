#!/usr/bin/env bash
# ============================================================================
# rebuild_official_engine.sh  (AOTC v3.0)
# AOTC：以官方 ScarletNX 源码为底，重建 Android x86-64 native-bridge 引擎 libaotc.so
#
# v3.0：集成产物按 AOSP 惯例放进官方源码树的 prebuilt/（so + mk），去重精简。
# 从源码构建。由 build.sh 同步系统层，prepare_gfx.sh 可生成图形构建输入。
# 不含 APP（KSU 宿主 / APK 打包均不在本脚本范围内）。
#
# 用法:
#   bash rebuild_official_engine.sh [BASE_DIR]
#   BASE_DIR 默认 = 本脚本所在目录。所有东西都放在 BASE_DIR 下。
#
# 需要的前置工具（电脑端安装）:
#   git, cmake, ninja, clang(NDK 用自带), python3, make/mksquashfs(可选)
#   Android NDK r26 (默认 /opt/android-ndk，可用 NDK= 环境变量覆盖)
# ============================================================================
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

BASE="${1:-$(cd "$(dirname "$0")" && pwd)}"
mkdir -p "$BASE"
BASE="$(cd "$BASE" && pwd)"
NDK="${NDK:-/opt/android-ndk}"

# 官方 cmake 的 native_code_hash.cmake 在非 ASCII 路径下会截断路径导致构建失败。
# 若 BASE 含非 ASCII/空格，自动在 /tmp 建纯 ASCII 工作目录重构，结束后同步回原处。
if printf '%s' "$BASE" | LC_ALL=C grep -q '[^ -~]'; then
  if [ -z "${AOTC_ORIG_BASE:-}" ]; then
    echo "检测到工作路径含非 ASCII 字符（$BASE），官方 cmake 在该路径下会失败。"
    echo "自动切换到 ASCII 工作目录重构，完成后把成品同步回原路径。"
    WORK="$(mktemp -d /tmp/aotc-build-XXXXXX)"
    mkdir -p "$WORK/ScarletNX"
    # 只拷构建输入：源码树 + 两个离线依赖包 + 本脚本
    cp -a "$BASE/ScarletNX/." "$WORK/ScarletNX/"
    [ -f "$BASE/cpm-deps.tar.gz" ] && cp "$BASE/cpm-deps.tar.gz" "$WORK/"
    [ -f "$BASE/gfx-deps.tar.gz" ] && cp "$BASE/gfx-deps.tar.gz" "$WORK/"
    [ -d "$BASE/gfx-deps" ] && cp -a "$BASE/gfx-deps" "$WORK/"
    cp "$(cd "$(dirname "$0")" && pwd)/$(basename "$0")" "$WORK/rebuild_official_engine.sh"
    chmod +x "$WORK/rebuild_official_engine.sh"
    cp "$SCRIPT_DIR/graphics_api.py" "$SCRIPT_DIR/recompiler.patch" "$SCRIPT_DIR/codegen.patch" \
       "$SCRIPT_DIR/code_loader.patch" "$SCRIPT_DIR/trace_codegen.py" "$SCRIPT_DIR/jni_calls.py" "$WORK/"
    AOTC_ORIG_BASE="$BASE" exec bash "$WORK/rebuild_official_engine.sh" "$WORK"
  fi
fi

REPO_URL="https://github.com/scarletnx/ScarletNX.git"
COMMIT="0f247545850ba123ba0e30045d08fa2c74bbc99e"
SRC="$BASE/ScarletNX"
OFF="$BASE/official"
NB="$OFF/nb"
PREBUILT="$OFF/prebuilt"
BUILD="$SRC/build/tools"

TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
CC24="$TC/bin/x86_64-linux-android24-clang"
CC26="$TC/bin/x86_64-linux-android26-clang"
SYS="$TC/sysroot/usr/include"

log(){ echo -e "\n\033[1;32m== $*\033[0m"; }
die(){ echo -e "\033[1;31mERROR: $*\033[0m" >&2; exit 1; }

# ---------------------------------------------------------------------------
log "0. 前置工具检查"
for t in git cmake ninja python3 patch; do
  command -v "$t" >/dev/null 2>&1 || die "缺少 $t，请先安装"
done
[ -x "$CC24" ] || die "找不到 NDK clang: $CC24（用 NDK=/path/to/ndk 指定）"

# ---------------------------------------------------------------------------
log "1. 克隆官方源码到固定 commit（官方 src/ 一行不改）"
# SRC_READY: 可选，指向一份已经 clone/checkout 好的源码目录（离线/测试用）。
# 正常电脑端无需设置，脚本会自动 git clone。
if [ -n "${SRC_READY:-}" ]; then
  [ -d "$SRC_READY/src" ] || die "SRC_READY 不是有效源码目录: $SRC_READY"
  rm -rf "$SRC"; cp -a "$SRC_READY" "$SRC"
  # 测试副本可能残留含绝对路径的 cmake 缓存，跨目录复制后会失效；清掉让它重生
  # （保留 build/tools/generated —— 它是源码自带的解码表生成目录）
  find "$SRC/build" -name CMakeCache.txt -delete 2>/dev/null || true
  find "$SRC/build" -type d -name CMakeFiles -prune -exec rm -rf {} + 2>/dev/null || true
  find "$SRC/build" -type d -name _deps -prune -exec rm -rf {} + 2>/dev/null || true
  echo "使用已备好的源码副本: $SRC_READY"
else
  # v3.0：交付包内已自带一份官方源码树（无 .git）。若它已就位则直接复用，
  # 避免对非空目录 git clone 失败；否则正常联网 clone 到固定 commit。
  if [ -d "$SRC/src" ] && [ -f "$SRC/CMakeLists.txt" ] && [ ! -d "$SRC/.git" ]; then
    echo "检测到已就位的官方源码树 $SRC，直接复用（跳过 clone 与 commit 校验）"
    find "$SRC/build" -name CMakeCache.txt -delete 2>/dev/null || true
    find "$SRC/build" -type d -name CMakeFiles -prune -exec rm -rf {} + 2>/dev/null || true
    find "$SRC/build" -type d -name _deps -prune -exec rm -rf {} + 2>/dev/null || true
    SKIP_COMMIT_CHECK=1
  else
    if [ ! -d "$SRC/.git" ]; then
      rm -rf "$SRC"
      git clone "$REPO_URL" "$SRC"
    fi
    cd "$SRC"
    CUR="$(git rev-parse HEAD 2>/dev/null || true)"
    if [ "$CUR" != "$COMMIT" ]; then
      git fetch --depth 1 origin "$COMMIT" 2>/dev/null || git fetch origin 2>/dev/null || true
      git checkout -f "$COMMIT"
    fi
  fi
fi
cd "$SRC"
if [ "${SKIP_COMMIT_CHECK:-0}" != "1" ]; then
  [ "$(git rev-parse HEAD 2>/dev/null)" = "$COMMIT" ] || die "源码未对齐 commit $COMMIT（当前 $(git rev-parse --short HEAD 2>/dev/null || echo none)）"
  echo "官方源码 commit 已对齐: $(git rev-parse --short HEAD)"
else
  echo "（测试模式：跳过 commit 校验）"
fi

# ---------------------------------------------------------------------------
log "2. 从源码树布置适配层（真实文件；官方 src/ 之外新增 nativebridge/）"
# 适配层是「我的仓库」的一部分，作为真实源码文件放在 src/android/nativebridge/。
# 本脚本从这里 cp 到构建目录，不再用 heredoc 现场生成——保证仓库里的文件即唯一来源。
python3 "$SCRIPT_DIR/jni_calls.py" "$CC26" "$TC/sysroot/usr/include/jni.h" "$SRC/src/android/bridge/jni_calls.inc"
ADAPTER="$SRC/src/android/nativebridge"
[ -d "$ADAPTER" ] || die "源码树缺少适配层 $ADAPTER —— 请使用本仓库（含 src/android/nativebridge/），而非纯官方 clone"
mkdir -p "$NB" "$PREBUILT" "$NB/full_objs" "$NB/out"
# One self-contained ARM64 function, translated with the other bridge stubs.
# Reject external calls or data references instead of copying unlinked code.
"$TC/bin/aarch64-linux-android26-clang++" -std=c++17 -O2 -Wall -Wextra -Werror \
  -fno-exceptions -fno-rtti -fno-unwind-tables -fno-asynchronous-unwind-tables \
  -c "$SRC/src/android/bridge/guest_stream.cpp" -o "$NB/guest_stream.o"
"$TC/bin/llvm-objcopy" --dump-section ".text=$NB/guest_stream.bin" "$NB/guest_stream.o"
python3 - "$TC/bin" "$NB" <<'PY_STREAM'
from pathlib import Path
import struct, subprocess, sys
tools, nb = map(Path, sys.argv[1:])
obj = nb / "guest_stream.o"
text = (nb / "guest_stream.bin").read_bytes()
symbols = subprocess.check_output([tools / "llvm-nm", "-S", obj], text=True)
relocs = subprocess.check_output([tools / "llvm-readelf", "-r", obj], text=True)
entry = [s.split() for s in symbols.splitlines() if s.endswith(" aotc_stream_write")]
if (len(entry) != 1 or entry[0][2] != "T" or int(entry[0][0], 16) or int(entry[0][1], 16) != len(text)
        or not 0 < len(text) <= 1024 or len(text) % 4 or ".rela.text" in relocs or ".rel.text" in relocs):
    sys.exit(f"expected one stream entry with no text relocations\n{symbols}\n{relocs}")
(nb / "guest_stream.inc").write_text("".join(f"0x{word:08x},\n" for word, in struct.iter_unpack("<I", text)))
PY_STREAM
for f in native_bridge.h trampoline.h trampoline.c aotc.c aotc_stub.S; do
  [ -f "$ADAPTER/$f" ] || die "缺少适配层文件: $ADAPTER/$f"
  cp -f "$ADAPTER/$f" "$NB/"
done
[ -f "$ADAPTER/glibc_compat.c" ] || die "缺少 $ADAPTER/glibc_compat.c"
cp -f "$ADAPTER/glibc_compat.c" "$OFF/glibc_compat.c"
for f in android_prelude.h android_prelude_renamed.h; do
  [ -f "$ADAPTER/$f" ] || die "缺少 $ADAPTER/$f"
  cp -f "$ADAPTER/$f" "$PREBUILT/"
done
echo "适配层已从源码树布置完成 ($ADAPTER)"

# ---------------------------------------------------------------------------
log "3. cmake configure（SNX_TOOLS_ONLY 最小配置，离线可重构）"
cd "$SRC"
# 最小 configure 仅需 4 个 bundled 依赖（cgltf/jemalloc/libdeflate/yyjson）。
# 优先用随交付包提供的 cpm-deps.tar.gz 释放到 .cache/cpm（完全离线）。
# 若没有该包，则让 cmake 自行联网下载（需网络）。
DEPS_TAR="${DEPS_TAR:-$BASE/cpm-deps.tar.gz}"
if [ -f "$DEPS_TAR" ] && [ ! -d "$SRC/.cache/cpm/yyjson/0.13.0" ]; then
  mkdir -p "$SRC/.cache/cpm"
  tar xzf "$DEPS_TAR" -C "$SRC/.cache/cpm"
  echo "已从 $DEPS_TAR 释放 bundled 依赖到 .cache/cpm"
elif [ ! -f "$DEPS_TAR" ]; then
  echo "（未找到 $DEPS_TAR，configure 将尝试联网下载依赖）"
fi
# 图形 HLE 依赖（volk / Vulkan-Headers 最小集 / SDL3 surface stub / 8 个 SPIR-V 头），
# 独立释放到 $BASE/gfx-deps，编译阶段加入 include 路径，让官方 9 个图形 HLE 全部编过。
GFX_DEPS="$BASE/gfx-deps"
GFX_TAR="${GFX_TAR:-$BASE/gfx-deps.tar.gz}"
if [ -f "$GFX_TAR" ]; then
  rm -rf "$GFX_DEPS"; mkdir -p "$GFX_DEPS"
  tar xzf "$GFX_TAR" -C "$GFX_DEPS"
  echo "已从 $GFX_TAR 释放图形依赖到 $GFX_DEPS ($(find "$GFX_DEPS" -type f | wc -l) 文件)"
elif [ -f "$GFX_DEPS/volk/volk.c" ] && [ -f "$GFX_DEPS/sdl3/sdl_stub.c" ]; then
  echo "使用已准备的图形依赖 $GFX_DEPS"
else
  die "缺少图形依赖。请先在本仓库执行 bash scripts/prepare_gfx.sh"
fi
# 官方 CMakeLists 强制要求 Clang。clang++ 在部分发行版找不到 libstdc++，
# 需把 gcc 的 libstdc++ 目录加进 linker 路径（动态探测，兼容不同 gcc 版本）。
GCC_LIBDIR=$(dirname "$(gcc -print-file-name=libstdc++.so)" 2>/dev/null)
[ -d "$GCC_LIBDIR" ] || GCC_LIBDIR=$(dirname "$(find /usr/lib/gcc -name 'libstdc++.so' 2>/dev/null | head -1)")
echo "libstdc++ dir: $GCC_LIBDIR"
# SNX_TOOLS_ONLY=ON + 关闭全部 runtime → 跳过 SDL/FFmpeg/Vulkan 等重依赖，
# 只配置 recompiler 工具链。build.ninja 仍含 snx_recompiler_core target。
cmake -S "$SRC" -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_EXE_LINKER_FLAGS="-L$GCC_LIBDIR" \
  -DSNX_LTO=OFF -DSNX_TOOLS_ONLY=ON \
  -DSNX_BUILD_NX=OFF -DSNX_BUILD_GNUABI=OFF -DSNX_BUILD_3DS=OFF \
  -DSNX_BUILD_VITA=OFF -DSNX_BUILD_AGB=OFF -DSNX_BUILD_NDS=OFF \
  -DSNX_BUILD_ANDROID=OFF -DSNX_BUILD_TESTING=OFF \
  > "$BASE/cmake-configure.log" 2>&1 \
  || { tail -30 "$BASE/cmake-configure.log"; die "cmake configure 失败"; }

echo "configure 完成，检查 build.ninja:"
ls -la "$BUILD/build.ninja"

log "4. Generate the static recompiler core and decoder tables"
cmake --build "$BUILD" --target snx_recompiler_core -j"${AOTC_JOBS:-4}" > "$BASE/build-core.log" 2>&1 \
  || { tail -40 "$BASE/build-core.log"; die "recompiler core build failed"; }

log "5. 用 NDK 重编 recompiler core（33 个 .o，改 TLS 模型）→ ar 打包"
# rebuild_core_android.py：从 build.ninja 提取 core target 的编译命令，换 NDK clang
# 这里用参数化的内联 Python，输出到 $NB/android_objs
CORE_PREFIX="recompiler/CMakeFiles/snx_recompiler_core.dir/"
CORE_OUT="$NB/android_objs"
mkdir -p "$CORE_OUT"
python3 "$SCRIPT_DIR/trace_codegen.py" "$BUILD" "$CORE_OUT"
patch --batch --fuzz=0 -o "$CORE_OUT/code_loader.c" src/common/cpu/recompiler/loader/code_loader.c < "$SCRIPT_DIR/code_loader.patch"
# Ignore objects left by an older Ninja graph.
rm -f "$CORE_OUT"/*.o
python3 - "$BUILD/build.ninja" "$CC24" "$CORE_OUT" "$CORE_PREFIX" <<'PY_CORE'
import os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
ninja, cc, out, CORE_PREFIX = sys.argv[1:5]
os.makedirs(out, exist_ok=True)
lines = open(ninja, encoding="utf-8", errors="ignore").read().splitlines()
builds = {}; i = 0
while i < len(lines):
    m = re.match(r"build\s+(\S+):\s+(\S+)\s+(\S+)", lines[i])
    if m and CORE_PREFIX in m.group(1) and m.group(1).endswith(".o"):
        o, src = m.group(1), m.group(3); attrs = {}; j = i + 1
        while j < len(lines) and lines[j].startswith("  "):
            kv = re.match(r"\s+(\w+)\s*=\s*(.*)", lines[j])
            if kv: attrs[kv.group(1)] = kv.group(2)
            j += 1
        builds[o] = {"src": src, "attrs": attrs}; i = j; continue
    i += 1
print("found", len(builds), "core objects", flush=True)
EXTRA = "-fPIC -ffunction-sections -fdata-sections -ftls-model=global-dynamic -Wno-error -Wno-unused-parameter"
def compile_core(item):
    o, info = item
    a = info["attrs"]
    flags = re.sub(r"-Werror=\S+", "", a.get("FLAGS", ""))
    flags = flags.replace("-std=gnu23", "-std=gnu2x").replace("-std=c23", "-std=gnu2x")
    flags = re.sub(r'(^-g\b|-g(?=\s))', '', flags)
    rel = o[len(CORE_PREFIX):]; name = rel.replace("/", "_"); dst = os.path.join(out, name)
    cmd = [cc, *a.get("DEFINES","").split(), *flags.split(), *a.get("INCLUDES","").split(),
           *EXTRA.split(), "-c", info["src"], "-o", dst]
    for suffix in generated:
        if info["src"].endswith(suffix):
            cmd[-3] = os.path.join(out, os.path.basename(suffix))
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return (name, r.stdout.strip().splitlines()[:4]) if r.returncode else None
generated = ("/x64/x64_codegen.c", "/loader/code_loader.c")
for suffix in generated:
    if sum(b["src"].endswith(suffix) for b in builds.values()) != 1:
        sys.exit(f"expected exactly one {suffix} in the recompiler core")
with ThreadPoolExecutor(max_workers=min(os.cpu_count() or 1, 4)) as pool:
    fail = [err for err in pool.map(compile_core, builds.items()) if err]
ok = len(builds) - len(fail)
print("compiled", ok, "/", len(builds))
for n, e in fail:
    print("FAIL", n); [print("   ", x) for x in e]
sys.exit(1 if fail else 0)
PY_CORE

CORE_A="$NB/libsnx_recompiler_core_android.a"
rm -f "$CORE_A"
ar rcs "$CORE_A" "$CORE_OUT"/*.o
echo "core.a: $(stat -c%s "$CORE_A") bytes, $(ar t "$CORE_A" | wc -l) members"

# ---------------------------------------------------------------------------
log "6. NDK 全量编译 bridge 源码 + 适配层 → 链接 libaotc.so"
cd "$SRC"
FULL="$NB/full_objs"; OUT="$NB/out"
rm -rf "$FULL"; mkdir -p "$FULL" "$OUT"
PRELUDE="$PREBUILT/android_prelude.h"
INC=(
  -Isrc -Ibuild/tools/recompiler/include -Ibuild/tools/recompiler/include/scarletnx
  -Ibuild/tools/src/common -Ibuild/tools/src/common/decodetree/a64
  -Ibuild/tools/recompiler/arm-backend/decodetree/snx_arm_decode -Ibuild/tools/generated
  -I.cache/cpm/yyjson/src -I.cache/cpm/yyjson/0.13.0/src -I.cache/cpm/zstd/v1.5.7/lib
  -I.cache/cpm/libdeflate/v1.26 -I"$NB"
  -I"$GFX_DEPS/vulkan/include" -I"$GFX_DEPS/volk" -I"$GFX_DEPS/sdl3" -I"$GFX_DEPS/spirv"
  -I"$GFX_DEPS/glslc" -isystem "$SYS"
)
# VK_NO_PROTOTYPES: 官方 Android bridge 用 volk 动态加载宿主 Vulkan，
# 不静态链接 libvulkan.so（设备 GPU 驱动在运行时提供）。
COMMON=(-std=gnu2x -O2 -fPIC -ffunction-sections -fdata-sections -D_GNU_SOURCE= -Dfar=aotc_far_unused -DJNI_VERSION_21=JNI_VERSION_1_6
        -DVK_NO_PROTOTYPES -ftls-model=global-dynamic "${INC[@]}" -include "$PRELUDE")
OK=0; FAIL=0
comp(){ local src=$1 tag=$2
  [ -f "$src" ] || { echo "MISS $src"; FAIL=$((FAIL+1)); return; }
  if "$CC26" "${COMMON[@]}" -c "$src" -o "$FULL/$tag.o" 2>"$FULL/$tag.o.err"; then OK=$((OK+1));
  else echo "FAIL $(basename $src): $(head -1 "$FULL/$tag.o.err")"; FAIL=$((FAIL+1)); fi
}
# A. recompiler base
patch --batch --fuzz=0 -o "$NB/codegen.c" src/common/cpu/recompiler/codegen.c < "$SCRIPT_DIR/codegen.patch"
for f in src/common/utilities/base.c src/common/cpu/aarch64/a64_decoder.c \
         "$NB/codegen.c" src/common/runtime/cas128.c; do comp "$f" "base_$(basename $f .c)"; done
# B. common
for f in src/common/utilities/common.c src/common/utilities/zip.c src/common/utilities/process.c \
         src/common/utilities/ini_lines.c src/common/utilities/config_file.c \
         src/common/platform/time.c; do comp "$f" "common2_$(basename $f .c)"; done
# C. platform
for f in src/common/platform/thread.c src/common/platform/thread_spawn.c \
         src/common/platform/sleep.c src/common/platform/file.c src/common/platform/file_map.c \
         src/common/platform/dl.c src/common/platform/vm.c src/common/platform/file_replace.c; do comp "$f" "plat_$(basename $f .c)"; done
# D. net
for f in src/common/network/net.c src/common/network/net_dns.c src/common/network/net_event.c \
         src/common/network/net_iface.c src/common/network/net_icmp.c; do comp "$f" "net_$(basename $f .c)"; done
# E. gnuabi kernel
for f in src/gnuabi/kernel/*.c; do comp "$f" "k2_$(basename $f .c)"; done
# G. 编译同步后的 HLE 索引、图形表和 Android NDK 入口。
python3 "$SCRIPT_DIR/graphics_api.py" "$SYS" > "$NB/gfx_abi.inc"
comp src/android/bridge/hle.c hle_full
# G2. 官方 Android bridge 的 9 个图形 HLE 中的 8 个（hle.c 已在上面 G 编译）。
#     这 8 个此前因缺 volk/VulkanHeaders/SDL3/SPIR-V 头而 FAIL=9，现在全部编入。
for f in hle_vulkan hle_egl hle_gles gles_vk gles2 gles2_object gles2_program gles2_draw; do
  comp "src/android/bridge/$f.c" "gfx_$f"
done
# G3. volk（Vulkan 函数加载器）、SDL3 surface stub、8 个 SPIR-V shader 数据表。
comp "$GFX_DEPS/volk/volk.c" gfx_volk
comp "$GFX_DEPS/sdl3/sdl_stub.c" gfx_sdl_stub
for f in "$GFX_DEPS"/spirvsrc/*.c; do comp "$f" "gfx_spirv_$(basename "$f" .c)"; done
# G4. snx_gl 静态库（官方 CMake 的 snx_gl target）：GLES 状态/格式/纹理/程序等 175 个
#     snx_gl_* 符号由 gl_state/gl_program/gl_object/... 提供，图形 HLE 依赖它。
for f in gl_state gl_object gl_format gl_texture gl_framebuffer gl_sync; do
  comp "src/common/gpu/gl/$f.c" "snxgl_$f"
done
# gl_program.c 的 static link() 与 bionic unistd.h 的 link() 冲突，用专用前导头重命名（零改源码）。
# COMMON 已含 -include 通用前导头，这里去掉它避免与专用头（含通用头全文）重复定义。
COMMON_GP=(); skip=0
for a in "${COMMON[@]}"; do
  if [ "$skip" = 1 ]; then skip=0; continue; fi
  [ "$a" = "-include" ] && { skip=1; continue; }
  COMMON_GP+=("$a")
done
if "$CC26" "${COMMON_GP[@]}" -include "$PREBUILT/android_prelude_renamed.h" \
     -c src/common/gpu/gl/gl_program.c -o "$FULL/snxgl_gl_program.o" 2>"$FULL/snxgl_gl_program.o.err"; then
  OK=$((OK+1))
else echo "FAIL gl_program: $(head -1 "$FULL/snxgl_gl_program.o.err")"; FAIL=$((FAIL+1)); fi
# G5. snx_glslc（GLSL→SPIR-V 编译器，guest shader 链接时用）：3 个 snx_glslc_* 符号。
#     keywords.c 需要 glslc_keywords.inc —— 用宿主 gcc 编官方 kwgen 现场生成（零改源码）。
mkdir -p "$GFX_DEPS/glslc"
if command -v gcc >/dev/null 2>&1; then
  gcc -std=c2x -O2 -Isrc -o "$GFX_DEPS/glslc/glslc_kwgen" \
      tools/glslc_kwgen/glslc_kwgen.c src/glslc/builtins.c 2>"$FULL/kwgen.err" \
    && "$GFX_DEPS/glslc/glslc_kwgen" "$GFX_DEPS/glslc/glslc_keywords.inc" \
    && echo "kwgen: glslc_keywords.inc 已生成" \
    || { echo "（kwgen 失败，尝试 c2x 不支持则用 gnu2x）"; \
         gcc -std=gnu2x -O2 -Isrc -o "$GFX_DEPS/glslc/glslc_kwgen" \
             tools/glslc_kwgen/glslc_kwgen.c src/glslc/builtins.c 2>>"$FULL/kwgen.err" \
             && "$GFX_DEPS/glslc/glslc_kwgen" "$GFX_DEPS/glslc/glslc_keywords.inc"; }
fi
for f in glslc lexer builtins keywords parser; do
  comp "src/glslc/$f.c" "glslc_$f"
done
# emit.c 的 static access() 撞 unistd 声明，用重命名专用前导头（COMMON_GP 已去掉通用头）。
if "$CC26" "${COMMON_GP[@]}" -include "$PREBUILT/android_prelude_renamed.h" \
     -c src/glslc/emit.c -o "$FULL/glslc_emit.o" 2>"$FULL/glslc_emit.o.err"; then
  OK=$((OK+1))
else echo "FAIL emit: $(head -1 "$FULL/glslc_emit.o.err")"; FAIL=$((FAIL+1)); fi
# The shared backend also refers to ARM/Thumb decoders. Only include
# decoder tables and profile rules, never the ARM dynamic executor.
for name in a32 thumb vector_decode profile; do
  "$CC26" -std=gnu2x -O2 -fPIC -ffunction-sections -D_GNU_SOURCE= -Dfar=aotc_far_unused -D I=I \
    -ftls-model=global-dynamic "${INC[@]}" -c "src/common/cpu/arm/$name.c" \
    -o "$FULL/decoder_$name.o" || die "ARM decoder $name"
done
# H. AArch64 runtime helpers
comp src/common/cpu/aarch64/cpu_helpers.c armhlp_cpu_helpers
comp src/common/utilities/c_locale.c armhlp_c_locale
comp src/common/runtime/linux_signal.c lsig_linux_signal
# H3. recompiler API + runtime
# Build the Android loader in a scratch file. Keep the pinned checkout intact.
patch --batch --fuzz=0 -o "$NB/library.c" src/common/cpu/recompiler/library.c < "$SCRIPT_DIR/recompiler.patch"
comp "$NB/library.c" lib_snx
comp src/android/runtime/jvm.c rt_jvm
# H4. 真实 HLE 表（用 API 26 编译器：hle_libm 的 clog 等函数 API 24 不可用）
for f in hle_libm hle_sync hle_android hle_libc; do
  if "$CC26" "${COMMON[@]}" -c "src/android/bridge/$f.c" -o "$FULL/hleextra_$f.o" 2>"$FULL/hleextra_$f.o.err"; then
    OK=$((OK+1))
  else echo "FAIL $f: $(head -1 "$FULL/hleextra_$f.o.err")"; FAIL=$((FAIL+1)); fi
done
# H6. bridge 核心（从官方源码现编，无 prebuilt 二进制外挂）
for name in activity args art_stack bionic_sync bridge fault hle_code hle_dl hle_icu hle_media hle_posix \
            hle_proc hle_signal hle_sles hle_thread hle_zlib host jni linker native; do comp "src/android/bridge/$name.c" "bridge_$name"; done
# H5. 适配层 .o（含汇编器生成的 trampoline 桩，杜绝手写机器码偏移错误）
for f in aotc trampoline; do
  "$CC26" "${COMMON[@]}" -c "$NB/$f.c" -o "$OUT/$f.o" 2>"$OUT/$f.o.err" && echo "OK $f" || { echo "FAIL $f"; cat "$OUT/$f.o.err"; FAIL=$((FAIL+1)); }
done
"$CC26" -c "$NB/aotc_stub.S" -o "$OUT/aotc_stub.o" 2>"$OUT/aotc_stub.o.err" \
  && echo "OK aotc_stub.S" || { echo "FAIL aotc_stub.S"; cat "$OUT/aotc_stub.o.err"; FAIL=$((FAIL+1)); }
"$CC26" "${COMMON[@]}" -c "$OFF/glibc_compat.c" -o "$OUT/glibc_compat.o" 2>"$OUT/glibc_compat.o.err" \
  && echo "OK glibc_compat" || { echo "FAIL glibc_compat"; cat "$OUT/glibc_compat.o.err"; FAIL=$((FAIL+1)); }
echo "编译统计: OK=$OK FAIL=$FAIL（含 9 个图形 HLE，全部编入 libaotc.so）"
# Keep successful compilation warnings visible as well as fatal errors.
grep -h 'warning:' "$FULL"/*.o.err "$OUT"/*.o.err || true
[ "$FAIL" -eq 0 ] || die "有 $FAIL 个源文件编译失败，终止链接"

# 官方 common.c/zip.c/gpu_driver.c/vita inflate.c 调用 libdeflate 的 3 个函数
# （libdeflate_alloc_decompressor / libdeflate_deflate_decompress /
# libdeflate_free_decompressor）。官方 CMake 会链接 libdeflate 静态库，但本
# NDK 直编链路只加了头文件 -I，漏了实现，导致这 3 个符号成为 UND；Android
# 系统没有 libdeflate.so，于是 zygote/任何进程 dlopen libaotc.so 都因
# "cannot locate symbol libdeflate_alloc_decompressor" 失败。这里用 NDK 把官方
# bundled 的 libdeflate v1.26 源码静态编入，符号在 so 内部闭合。
log "6b. NDK 编译官方 libdeflate v1.26 → 静态链入（修复 dlopen 符号缺失）"
LDEF_SRC="$SRC/.cache/cpm/libdeflate/v1.26/lib"
[ -f "$LDEF_SRC/deflate_decompress.c" ] || die "找不到 libdeflate 源码: $LDEF_SRC"
LDEF_OBJS="$NB/libdeflate_objs"
rm -rf "$LDEF_OBJS"; mkdir -p "$LDEF_OBJS"
for f in deflate_decompress crc32 adler32 utils; do
  "$CC24" -O2 -fPIC -c -I"$LDEF_SRC" -I"$LDEF_SRC/x86" \
    -o "$LDEF_OBJS/$f.o" "$LDEF_SRC/$f.c" || die "编译 libdeflate/$f.c 失败"
done
"$CC24" -O2 -fPIC -c -I"$LDEF_SRC" -I"$LDEF_SRC/x86" \
  -o "$LDEF_OBJS/cpu_features.o" "$LDEF_SRC/x86/cpu_features.c" || die "编译 libdeflate/cpu_features.c 失败"
echo "libdeflate objs: $(ls "$LDEF_OBJS"/*.o | wc -l) 个"
# 确认 3 个目标符号确实被提供（set -o pipefail 下用 case 匹配，避免 SIGPIPE 误报）
LDEF_NM=$(nm -g "$LDEF_OBJS"/*.o 2>/dev/null)
for s in libdeflate_alloc_decompressor libdeflate_deflate_decompress libdeflate_free_decompressor; do
  case "$LDEF_NM" in
    *" T $s"*) ;;
    *) die "libdeflate 未提供符号 $s" ;;
  esac
done
echo "libdeflate 3 个目标符号: OK"

log "链接 libaotc.so"
# Android 8 的系统 libz 不导出 uncompress2、gzfread 和 gzfwrite。
# 将 NDK 的静态库作为桥的私有依赖，避免在加载阶段解析这些符号。

# Check all imports against the lowest supported platform while linking.
cat > "$NB/bridge.map" <<'MAP'
{
  global: NativeBridgeItf; aotc_translation_stats; aotc_fallback_count;
  local: *;
};
MAP
"$CC26" -shared -Wl,-soname,libaotc.so,-z,defs,--strip-debug,-Bsymbolic-functions,--gc-sections,--version-script="$NB/bridge.map" -o "$OUT/libaotc.so" \
  "$OUT/aotc.o" "$OUT/trampoline.o" "$OUT/aotc_stub.o" "$OUT/glibc_compat.o" "$FULL"/*.o \
  "$LDEF_OBJS"/*.o \
  "$CORE_A" -lm -ldl -llog -Wl,--exclude-libs,libz.a,-Bstatic -lz -Wl,-Bdynamic || die "链接失败"
if nm -D -u "$OUT/libaotc.so" | grep -E ' (uncompress2|gzfread|gzfwrite)(@|$)'; then
  die "libaotc.so 仍依赖 Android 8 缺失的 zlib 符号"
fi
ls -lh "$OUT/libaotc.so"

# ---------------------------------------------------------------------------
log "7. 桥后验证（ELF/符号/Itf/表结构/源码纯净）"
SO="$OUT/libaotc.so"
PASS=0; FAILV=0
ok(){ echo "  [OK] $1"; PASS=$((PASS+1)); }
bad(){ echo "  [FAIL] $1"; FAILV=$((FAILV+1)); }
readelf -h "$SO" | grep -q 'Advanced Micro Devices X86-64' && ok "x86-64 架构" || bad "架构不是 x86-64"
readelf -d "$SO" | grep -F '(SONAME)' | grep -Fq '[libaotc.so]' && ok "SONAME" || bad "缺少 libaotc.so SONAME"
NEEDED=$(readelf -d "$SO" | grep NEEDED | grep -oE '\[[^]]+\]' | tr -d '[]' | tr '\n' ' ')
if grep -Fq 'libz.so' <<<"$NEEDED"; then
  bad "意外依赖系统 libz.so"
else
  ok "zlib 私有静态链接"
fi
for lib in libc.so libm.so libdl.so liblog.so; do echo "$NEEDED" | grep -q "$lib" && ok "依赖 $lib" || bad "缺依赖 $lib"; done
COREU=$(nm -D --undefined-only "$SO" 2>/dev/null | grep -cE ' (snx_|hle_|arm32_|plat_|gles|snxa|libdeflate_)' || true)
[ "${COREU:-0}" -eq 0 ] && ok "引擎内部符号 0 undefined（含 libdeflate）" || bad "$COREU 个引擎符号未解析"
# Section GC may omit unreferenced ZIP routines. The input objects were
# checked above and -z defs rejects references without a definition.
SO_DEFM=$(nm --defined-only "$SO")
if grep -Eq ' (snx_jit_(service_|wait)|snx_arm_exec_)' <<<"$SO_DEFM"; then
  bad "unexpected lazy service or interpreter linked into the ARM64 bridge"
else
  ok "no independent lazy compiler service or interpreter"
fi
grep -Eq ' [Tt] snx_recompile_ranges$' <<<"$SO_DEFM" && ok "static range compiler" || bad "missing static compiler"
grep -Eq ' [Tt] snx_recompile_from$' <<<"$SO_DEFM" && ok "bounded dispatch recovery" || bad "missing fallback"
LDEFUND=$(nm -D --undefined-only "$SO" 2>/dev/null | grep -c 'libdeflate_' || true)
[ "${LDEFUND:-0}" -eq 0 ] && ok "libdeflate 无残留 UND" || bad "$LDEFUND 个 libdeflate 符号仍 undefined"
# 9 个图形 HLE 已编入：抽查 gles2 的入口符号必须在 so 内定义。
GLEF=$(nm "$SO" 2>/dev/null | grep -E ' [Tt] (gles2_|hle_vulkan_|hle_egl_)' | wc -l || true)
[ "${GLEF:-0}" -gt 0 ] && ok "图形 HLE 已编入 so（$GLEF 个 gles2/vulkan/egl 符号）" || bad "图形 HLE 未编入 so"
ITF=$(nm -D --defined-only "$SO" 2>/dev/null | grep -c NativeBridgeItf || true)
[ "${ITF:-0}" -ge 1 ] && ok "导出 NativeBridgeItf" || bad "未导出 NativeBridgeItf"

# 代码逻辑优化核验（适配层自有源码，不碰官方引擎）
grep -q 'linker_is_supported(path)' "$SRC/src/android/nativebridge/aotc.c" \
  && grep -q 'e_machine == EM_AARCH64' "$SRC/src/android/bridge/linker.c" \
  && grep -q 'PROT_READ | PROT_EXEC' "$SRC/src/android/nativebridge/trampoline.c" \
  && ok "适配层优化生效（isSupported 校验 EM_AARCH64 + trampoline W^X）" \
  || bad "适配层优化未生效"

# trampoline 桩核验（汇编器生成，全 imm64 绝对寻址，无相对偏移）：
# 32 字节桩 = 49 BA[8] 49 BB[8] 48 B8[8] FF E0；补丁偏移 2/12/22。
# 桩体由 aotc_stub.S 汇编器生成，dispatch 严格照官方 invoke() 分派。
python3 - "$SRC/src/android/nativebridge/trampoline.c" "$OUT/aotc_stub.o" <<'PY_TRAMP' \
  && ok "trampoline: imm64 桩(2/12/22)+汇编桩体+官方 invoke 分派" \
  || bad "trampoline 桩校验失败"
import re,sys,subprocess
s=open(sys.argv[1],encoding='utf-8').read()
tpl=re.search(r'unsigned char tpl\[32\]\s*=\s*\{(.*?)\};',s,re.S)
nums=[int(x,0) for x in re.findall(r'0x[0-9A-Fa-f]+|\b\d+\b',tpl.group(1))]
ok = (len(nums)==32 and nums[0:2]==[0x49,0xBA] and nums[10:12]==[0x49,0xBB]
      and nums[20:22]==[0x48,0xB8] and nums[30:32]==[0xFF,0xE0]
      and 'memcpy(tpl + 2' in s and 'memcpy(tpl + 12' in s and 'memcpy(tpl + 22' in s
      and 'bridge_call(f->guest_fn, NULL, 0)' in s
      and 'aotc_save_shorty' in open(sys.argv[1].replace('trampoline.c','aotc.c'),encoding='utf-8').read())
# stub .o 必须导出 aotc_stub 符号
try:
    syms=subprocess.check_output(['nm',sys.argv[2]],text=True)
    ok = ok and ' aotc_stub' in syms
except Exception:
    ok=False
sys.exit(0 if ok else 1)
PY_TRAMP

# NativeBridgeItf 单次解析：符号表 + 重定位 + .text 区间，一次 readelf 完成两项校验
python3 - "$SO" <<'PY_ITF' && ok "NativeBridge v8 的 20 个回调均指向 .text" || bad "NativeBridgeItf 表结构 FAIL"
import struct,subprocess,sys
so=sys.argv[1]
sym=subprocess.check_output(["readelf","-sW",so],text=True)
addr=size=None
for ln in sym.splitlines():
    if "NativeBridgeItf" in ln and "OBJECT" in ln:
        f=ln.split(); addr=int(f[1],16); size=int(f[2],10); break
if addr is None: sys.exit(1)
sec=subprocess.check_output(["readelf","-SW",so],text=True); lo=hi=0
for ln in sec.splitlines():
    f=ln.split()
    if len(f)>5 and f[1]==".text": lo=int(f[3],16); hi=lo+int(f[5],16); break
ph=subprocess.check_output(["readelf","-lW",so],text=True); off=None
for ln in ph.splitlines():
    if ln.strip().startswith("LOAD"):
        f=ln.split(); v=int(f[2],16); fo=int(f[1],16); fs=int(f[4],16)
        if v<=addr<v+fs: off=fo+(addr-v); break
if off is None: sys.exit(1)
layout=struct.Struct("<21Q")  # v8 and 20 function pointers on x86-64
if size != layout.size: sys.exit("wrong NativeBridgeItf size")
with open(so,"rb") as f:
    f.seek(off)
    data=f.read(size)
ptrs=list(layout.unpack(data))
rel=subprocess.check_output(["readelf","-rW",so],text=True); add={}
for ln in rel.splitlines():
    f=ln.split()
    if len(f)>=4 and f[2]=="R_X86_64_RELATIVE":
        try: add[int(f[0],16)]=int(f[3],16)
        except: pass
for i in range(1,len(ptrs)):
    sv=addr+i*8
    if sv in add: ptrs[i]=add[sv]
sys.exit(0 if ptrs[0]==8 and all(lo<=entry<hi for entry in ptrs[1:]) else 1)
PY_ITF

# 核验构建树只包含来自 AOTC-NG 的预期改动。
cd "$SRC"
if [ -d .git ]; then
  # A synchronized system layer intentionally differs from vanilla ScarletNX.
  # Only accept those tracked changes if they still match the checkout byte for byte.
  CHANGED=$(git diff --name-only HEAD -- | while IFS= read -r path; do
    case "$path" in
      src/android/bridge/*|src/android/nativebridge/*)
        if [ -n "${AOTC_ENGINE:-}" ] && cmp -s "$path" "$AOTC_ENGINE/${path#src/android/}"; then continue; fi ;;
    esac
    echo "$path"
  done)
  NCHG=$(printf '%s\n' "$CHANGED" | grep -c . || true)
  [ "$NCHG" -eq 0 ] && ok "官方源码无非预期改动" || bad "官方源码被改动 $NCHG 处（非预期）: $CHANGED"
else
  # 测试副本可能没有 .git：直接确认 hle.c 未被打补丁标记污染
  grep -q 'SNX_DIRECT_PATCHED' src/android/bridge/hle.c     && bad "hle.c 仍带旧补丁标记"     || ok "官方源码干净的测试副本（无 git，按补丁标记核验）"
fi
if [ "${SKIP_COMMIT_CHECK:-0}" = "1" ]; then
  echo "  [SKIP] commit 校验（测试模式）"
elif [ "$(git rev-parse HEAD)" = "$COMMIT" ]; then
  ok "commit 对齐 $COMMIT"
else
  bad "commit 不对"
fi

echo ""
echo "========== 结果: PASS=$PASS FAIL=$FAILV =========="
[ "$FAILV" -eq 0 ] || die "验证有 $FAILV 项失败"

# ---------------------------------------------------------------------------
log "8. 输出已验证的系统桥"
PREBUILT_OUT="$SRC/prebuilt"
mkdir -p "$PREBUILT_OUT"
cp -f "$SO" "$PREBUILT_OUT/libaotc.so"
if [ -n "${AOTC_ORIG_BASE:-}" ]; then
  ORIG_PB="$AOTC_ORIG_BASE/ScarletNX/prebuilt"
  mkdir -p "$ORIG_PB"
  cp -f "$PREBUILT_OUT/libaotc.so" "$ORIG_PB/"
fi
echo "prebuilt: $PREBUILT_OUT"
sha256sum "$PREBUILT_OUT/libaotc.so"
