#!/system/bin/sh
set -eu
SYS=/system
LIB="$SYS/lib64"
GUEST="$LIB/aotc/guest"
BP="$SYS/build.prop"
BAK="$BP.aotc-ng-bak"
MANIFEST="$LIB/aotc/installed.sha256"
die() { echo "AOTC-NG: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "需要 root 权限"
here=$(CDPATH='' cd "$(dirname "$0")" && pwd)
src=$(dirname "$here")
[ ! -f "$here/libaotc.so" ] || src="$here"
libs="$src/guest/lib64/arm64"
exclude="$src/guest/system_libraries.txt"
for item in "$BP" "$src/libaotc.so" "$exclude" "$libs/libsqlite.so" "$libs/libicuuc.so" "$libs/libcrypto.so"; do
    [ -s "$item" ] || die "缺少文件 $item"
done
command -v sha256sum >/dev/null || die "缺少 sha256sum"
# A system-image installation has no script backup. Replacing its bridge
# would let restore remove a library still selected by the original props.
if [ ! -s "$BAK" ] && [ -e "$LIB/libaotc.so" ]; then
    die "检测到已有 libaotc.so 且没有脚本备份，保留原安装"
fi
stage=
mount -o remount,rw "$SYS" || die "无法以读写方式挂载 /system"
cleanup() {
    status=$?
    trap - EXIT
    if [ -n "${stage:-}" ] && [ -d "$stage" ]; then
        rm -f "$stage"/* || status=1
        rmdir "$stage" || status=1
    fi
    mount -o remount,ro "$SYS" || status=1
    exit "$status"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
stage=$(mktemp -d "$SYS/.aotc.XXXXXX")

# Preserve permissions without setting timestamps on overlays or FUSE.
owner=$(stat -c '%u:%g' "$BP")
mode=$(stat -c '%a' "$BP")
set_prop_metadata() {
    current=$(stat -c '%u:%g' "$1")
    if [ "$current" != "$owner" ]; then chown "$owner" "$1"; fi
    chmod "$mode" "$1"
}

# Generate and validate the property file before replacing any library.
MARK="# >>> AOTC-NG native bridge >>>"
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
    k=substr($0,1,eq-1); gsub(/^[ \t]+|[ \t]+$/, "", k)
    for (j=1;j<=nkey;j++) {
      if (k==key[j]) {
        if (seen[j]==0) { print key[j] "=" val[j]; seen[j]=1 }
        hit=1; break
      }
    }
  }
  if (!hit) print
}
END { if (inblk) exit 2; for (j=1;j<=nkey;j++) if (seen[j]==0) print key[j] "=" val[j] }
' "$BP" > "$stage/build.prop" || die "build.prop 标记块未闭合"
[ "$(grep -cxF ro.dalvik.vm.native.bridge=libaotc.so "$stage/build.prop")" = 1 ] || die "桥接属性无效"
set_prop_metadata "$stage/build.prop"
if [ ! -s "$BAK" ]; then
    # A failed copy must not leave a partial backup for the next install.
    cat "$BP" > "$stage/original"
    set_prop_metadata "$stage/original"
    mv -f "$stage/original" "$BAK"
fi
mkdir -p "$GUEST"
: > "$stage/installed.sha256"
for file in "$libs"/*.so; do
    name=${file##*/}
    [ "$name" != libnative_bridge_vdso.so ] || continue
    if grep -qxF "$name" "$exclude"; then continue; fi
    cp "$file" "$stage/$name"
done
for name in libsqlite.so libicuuc.so libcrypto.so; do
    [ -s "$stage/$name" ] || die "系统库清单误排除了 $name"
done
cp "$src/libaotc.so" "$stage/libaotc.so"
chmod 0644 "$stage"/*.so
for file in "$stage"/*.so; do
    name=${file##*/}
    target="$GUEST/$name"
    [ "$name" != libaotc.so ] || target="$LIB/$name"
    mv -f "$file" "$target"
    if command -v restorecon >/dev/null; then restorecon "$target"; fi
    sha256sum "$target" >> "$stage/installed.sha256"
done
mv -f "$stage/installed.sha256" "$MANIFEST"
mv -f "$stage/build.prop" "$BP"
if command -v restorecon >/dev/null; then restorecon "$BP"; fi
echo "安装完成。重启后运行 sh $here/verify.sh"
