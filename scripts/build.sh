#!/usr/bin/env bash
# ============================================================================
# AOTC-NG 构建说明 / 一键重建
# 真正的构建复用工作区已验证的 rebuild_official_engine.sh 链：
#   官方 ScarletNX recompiler core 用 NDK 重编（-fPIC + global-dynamic TLS）
#   + 官方 bridge 源码 + AOTC-NG 适配层 → 链接成 libaotc.so
# 本脚本只负责：同步 AOTC-NG 源码改动 → 触发构建 → 回收产物到 out/。
# ============================================================================
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$(cd "${AOTC_WORK:-/workspace}" && pwd)"
S="$WORK/ScarletNX/src/android"
[ -d "$S/bridge" ] || { echo "Missing ScarletNX tree: $S/bridge" >&2; exit 1; }
mkdir -p "$S/nativebridge"

echo "[AOTC-NG] 全量同步 engine 维护范围到构建树（engine = 唯一真相源）"
# 关键：engine/src/android 的 bridge/ 与 nativebridge/ 是 AOTC-NG 维护的全部
# 源文件（官方 HLE + 适配层）。旧版只同步 5 个文件，导致 jni.c/h、4 个 hle_*.c
# 在 engine 里留下过时快照——一旦从 engine 重建就会丢失 B站/MMKV 的 JNI 修复、
# pthread_key 越界修复、mmap SIGBUS 修复。这里改为全量同步，杜绝漏同步。
E="$ROOT/engine/src/android"
for sub in bridge nativebridge; do
  for f in $(cd "$E/$sub" && find . -type f \( -name '*.c' -o -name '*.h' -o -name '*.S' -o -name '*.inc' \) | sort); do
    cp -f "$E/$sub/$f" "$S/$sub/$f"
  done
done
# 同步后校验：engine 与构建树的维护范围必须逐字节一致，否则终止，
# 避免"源码改了但没进构建树"的静默失败再次发生。
SYNC_BAD=0
for sub in bridge nativebridge; do
  for f in $(cd "$E/$sub" && find . -type f \( -name '*.c' -o -name '*.h' -o -name '*.S' -o -name '*.inc' \) | sort); do
    cmp -s "$E/$sub/$f" "$S/$sub/$f" || { echo "[AOTC-NG] 同步校验失败: $sub/$f" >&2; SYNC_BAD=$((SYNC_BAD+1)); }
  done
done
[ "$SYNC_BAD" -eq 0 ] || { echo "[AOTC-NG] $SYNC_BAD 个文件同步后仍不一致" >&2; exit 1; }
echo "[AOTC-NG] 源码同步校验通过（bridge + nativebridge 全量）"

echo "[AOTC-NG] 触发官方引擎重建（约 7 分钟）"
cd "$WORK"
# Keep the object list (including ScarletNX's zip.c) in sync with this checkout.
AOTC_ENGINE="$E" bash "$ROOT/scripts/rebuild_official_engine.sh" "$WORK" > "$ROOT/scripts/build.log" 2>&1

echo "[AOTC-NG] 回收产物"
mkdir -p "$ROOT/out"
# Both direct builds and builds staged under /tmp for non-ASCII workspaces
# publish the verified library here. Never pick up an older object directory.
BUILT="$WORK/ScarletNX/prebuilt/libaotc.so"
[ -f "$BUILT" ] || { echo "[AOTC-NG] 找不到构建产物 $BUILT" >&2; exit 1; }
cp -f "$BUILT" "$ROOT/out/libaotc.so"
cp -f "$BUILT" "$WORK/libaotc.so"
md5sum "$ROOT/out/libaotc.so"
echo "[AOTC-NG] 完成"
