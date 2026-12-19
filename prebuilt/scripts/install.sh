#!/system/bin/sh
# ============================================================================
# AOTC-NG 安装脚本 —— 静态翻译系统层（官方 ScarletNX 引擎 + Google 官方 guest 库）
# 目标设备：Android x86-64，有 root/SU，无 ADB
# 用法：su -c 'sh /sdcard/aotc-ng/install.sh'
#
# 做四件事：
#   1. remount /system 读写
#   2. 备份将被覆盖的 build.prop
#   3. 安装 libaotc.so + guest 库到 /system/lib64
#   4. 在 build.prop 写入 native bridge 属性（libaotc.so，满足红线）
# 幂等：可重复执行；每次覆盖前保留 .aotc-ng-bak 备份。
# ============================================================================

set -e
TAG="AOTC-NG"
SRC="/sdcard/aotc-ng"          # 设备上的交付根目录（含 libaotc.so 与 guest/）
SYS="/system"
LIB="$SYS/lib64"
GUEST="$LIB/aotc/guest"
BP="$SYS/build.prop"
BAK="$SYS/build.prop.aotc-ng-bak"
MARK="# >>> AOTC-NG native bridge >>>"

log(){ echo "[$TAG] $*"; }
die(){ echo "[$TAG][ERROR] $*"; exit 1; }

log "检测 root"
id | grep -q 'uid=0' || die "必须以 root 运行：su -c 'sh $0'"

log "定位源目录（脚本所在目录）"
SELF_DIR=$(cd "$(dirname "$0")" 2>/dev/null && pwd)
[ -f "$SELF_DIR/libaotc.so" ] && SRC="$SELF_DIR"
[ -f "$SRC/libaotc.so" ] || die "找不到 libaotc.so（应在 $SRC）"
[ -d "$SRC/guest/lib64/arm64" ] || die "找不到 guest 库目录 $SRC/guest/lib64/arm64"

log "remount /system 读写"
mount -o remount,rw /system 2>/dev/null || mount -o rw,remount /system

log "备份 build.prop（仅首次）"
[ -f "$BAK" ] || cp -a "$BP" "$BAK"

log "安装 libaotc.so"
mkdir -p "$LIB"
cp -f "$SRC/libaotc.so" "$LIB/libaotc.so"
chmod 0644 "$LIB/libaotc.so"
chcon u:object_r:system_lib_file:s0 "$LIB/libaotc.so" 2>/dev/null || true

log "安装 guest 库（Google 官方 ARM64，供引擎翻译）"
mkdir -p "$GUEST"
# 逐库复制并计数：不再用 `cp *.so || true` 吞掉失败，否则 guest 目录为空时
# 仍报"安装完成"，app 的 sqlite/icu import 会退回 HLE 空桩（SQLITE_CANTOPEN 复发）。
SRC_GUEST="$SRC/guest/lib64/arm64"
BLACKLIST="$SRC/guest/system_libraries.txt"
# 系统库（libc/libm/EGL/...）的 guest .so 含引擎不回答的 svc，必须走 HLE，
# 绝不安装到 guest 目录——否则带路径 dlopen 命中它会被翻译后崩溃。
# 黑名单源自 hle.c 的 system_libraries[]，与引擎判断保持单一真相。
copied=0; skipped=0
for so in "$SRC_GUEST"/*.so; do
  [ -f "$so" ] || continue
  name=$(basename "$so")
  if [ -f "$BLACKLIST" ] && grep -qxF "$name" "$BLACKLIST"; then
    skipped=$((skipped + 1)); continue
  fi
  cp -f "$so" "$GUEST/" || die "复制 guest 库失败: $so"
  chmod 0644 "$GUEST/$name" 2>/dev/null || true
  copied=$((copied + 1))
done
[ "$copied" -gt 0 ] || die "源目录无可用 guest 库: $SRC_GUEST"
log "  已安装 $copied 个 guest 库，跳过 $skipped 个系统库"
# 关键库必须就位——它们是把 app import 从 HLE 空桩切到真实翻译代码的核心
for must in libsqlite.so libicuuc.so libcrypto.so; do
  [ -f "$SRC_GUEST/$must" ] || die "交付包缺少关键库 $must"
  [ -f "$GUEST/$must" ] || die "关键库未安装成功: $must"
done

log "写入 build.prop 属性（libaotc.so）"
# 关键：设备原文件已有 ro.dalvik.vm.native.bridge=libndk_translation.so（实测第120行）。
# 若简单追加会造成同名属性双定义——不同 property 实现对重复键取值顺序不一致，是隐患。
# 这里用 awk 一次规范化：4 个目标属性原地替换为正确值、重复定义去重、缺失的补齐，
# 同时清理旧版 AOTC-NG 标记块。幂等；其它属性与注释逐行保留。
ENDMARK="# <<< AOTC-NG native bridge <<<"
awk -v s="$MARK" -v e="$ENDMARK" '
BEGIN {
  nkey = 4
  key[1]="ro.dalvik.vm.native.bridge";   val[1]="libaotc.so"
  key[2]="ro.dalvik.vm.isa.arm";         val[2]="x86"
  key[3]="ro.dalvik.vm.isa.arm64";       val[3]="x86_64"
  key[4]="ro.enable.native.bridge.exec"; val[4]="1"
}
{
  if (!inblk && $0==s) { inblk=1; next }
  if (inblk) { if ($0==e) inblk=0; next }
  hit=0
  eq=index($0,"=")
  if (eq>0) {
    k=substr($0,1,eq-1)
    for (j=1;j<=nkey;j++) {
      if (k==key[j]) {
        if (seen[j]==0) { print key[j] "=" val[j]; seen[j]=1 }
        hit=1; break
      }
    }
  }
  if (!hit) print
}
END { for (j=1;j<=nkey;j++) if (seen[j]==0) print key[j] "=" val[j] }
' "$BP" > "$BP.aotc-ng-strip" && mv -f "$BP.aotc-ng-strip" "$BP"
# 落地校验：bridge 属性必须恰好一个且值为 libaotc.so
[ "$(grep -c '^ro.dalvik.vm.native.bridge=' "$BP")" = 1 ] || die "build.prop bridge 属性未归一"
grep -q '^ro.dalvik.vm.native.bridge=libaotc.so$' "$BP" || die "bridge 属性未设为 libaotc.so"

log "清理 JIT 缓存 / ART 缓存（确保重新翻译与重新加载桥）"
rm -rf /data/local/tmp/aotc-cache 2>/dev/null || true
rm -rf /data/misc/scarletnx 2>/dev/null || true

log "remount /system 只读"
mount -o remount,ro /system 2>/dev/null || mount -o ro,remount /system

log "安装完成，必须重启生效"
log "重启后执行验证： su -c 'sh $SRC/verify.sh'"
