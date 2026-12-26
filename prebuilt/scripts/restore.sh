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
[ -s "$BAK" ] || die "没有原始 build.prop 备份，保留现有文件"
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

# Keep the original backup until the entire rollback succeeds. Restoring
# owner and mode explicitly avoids timestamp writes on overlays and FUSE.
owner=$(stat -c '%u:%g' "$BAK")
mode=$(stat -c '%a' "$BAK")
cat "$BAK" > "$stage/build.prop"
current=$(stat -c '%u:%g' "$stage/build.prop")
if [ "$current" != "$owner" ]; then chown "$owner" "$stage/build.prop"; fi
chmod "$mode" "$stage/build.prop"
mv -f "$stage/build.prop" "$BP"
if command -v restorecon >/dev/null; then restorecon "$BP"; fi
# Never erase an entire library directory, app cache, or changed installation.
if [ -s "$MANIFEST" ]; then
    while read -r digest file; do
        file=${file#\*}
        case "$file" in
            "$LIB/libaotc.so") ;;
            "$GUEST"/*.so) [ "${file%/*}" = "$GUEST" ] || continue ;;
            *) continue ;;
        esac
        [ -f "$file" ] || continue
        actual=$(sha256sum "$file")
        if [ "${actual%% *}" = "$digest" ]; then
            rm -f "$file"
        else
            echo "保留已修改的文件 $file"
        fi
    done < "$MANIFEST"
    rm -f "$MANIFEST"
    rmdir "$GUEST" "$LIB/aotc" 2>/dev/null || true
else
    echo "旧安装缺少清单，保留库文件"
fi
rm -f "$BAK"
echo "已恢复安装前的 build.prop，重启后生效"
