#!/system/bin/sh
# ============================================================================
# AOTC-NG 恢复脚本 —— 卸载静态翻译层，恢复原系统
# 用法：su -c 'sh /sdcard/aotc-ng/restore.sh'
# ============================================================================
set -e
TAG="AOTC-NG"
SYS="/system"
LIB="$SYS/lib64"
GUEST="$LIB/aotc"
BP="$SYS/build.prop"
BAK="$SYS/build.prop.aotc-ng-bak"
MARK="# >>> AOTC-NG native bridge >>>"

log(){ echo "[$TAG] $*"; }
die(){ echo "[$TAG][ERROR] $*"; exit 1; }

log "检测 root"
id | grep -q 'uid=0' || die "必须以 root 运行"

log "remount /system 读写"
mount -o remount,rw /system 2>/dev/null || mount -o rw,remount /system

log "恢复 build.prop"
if [ -f "$BAK" ]; then
  cp -a "$BAK" "$BP"
  rm -f "$BAK"
else
  # 与 install.sh 一致：仅删除成对闭合的 AOTC-NG 块，避免误删其它属性
  ENDMARK="# <<< AOTC-NG native bridge <<<"
  if grep -qF "$MARK" "$BP"; then
    awk -v s="$MARK" -v e="$ENDMARK" '
      BEGIN { inblk=0; buf="" }
      {
        if (!inblk && $0==s) { inblk=1; buf=$0; next }
        if (inblk) {
          buf = buf "\n" $0
          if ($0==e) { inblk=0; buf="" }
          next
        }
        print
      }
      END { if (inblk) print buf }
    ' "$BP" > "$BP.aotc-ng-strip" && mv -f "$BP.aotc-ng-strip" "$BP"
  fi
fi

log "删除 libaotc.so 与 guest 库"
rm -f "$LIB/libaotc.so"
rm -rf "$GUEST"

log "清理缓存"
rm -rf /data/local/tmp/aotc-cache /data/misc/scarletnx 2>/dev/null || true

log "remount /system 只读"
mount -o remount,ro /system 2>/dev/null || mount -o ro,remount /system

log "恢复完成，重启生效"
