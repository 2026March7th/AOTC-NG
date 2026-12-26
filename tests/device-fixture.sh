#!/usr/bin/env bash
# Exercise install/restore against a tiny throwaway tree. No real mount or root.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp"/{system/lib64/aotc/guest,dist/scripts,dist/guest/lib64/arm64}
for f in install restore; do
    {
        echo 'id() { echo 0; }'
        echo 'mount() { echo "$*" >> mounts; }'
        echo 'restorecon() { :; }'
        # Emulate a filesystem that rejects timestamp preservation and
        # inject short reads on demand without touching the real system.
        cat <<'SH'
cp() {
    case "$1" in -*p*|--preserve*) echo "timestamp update denied" >&2; return 1;; esac
    command cp "$@"
}
cat() {
    if [ "${FAIL_READ:-}" = "$1" ]; then printf partial; return 1; fi
    command cat "$@"
}
SH
        sed 's|^SYS=/system$|SYS=./system|' "prebuilt/scripts/$f.sh"
    } > "$tmp/dist/scripts/$f.sh"
    grep -qxF 'SYS=./system' "$tmp/dist/scripts/$f.sh"
done
cp prebuilt/guest/system_libraries.txt "$tmp/dist/guest/"
cd "$tmp"
for f in libsqlite libicuuc libcrypto libc libnative_bridge_vdso; do
    echo "$f" > "dist/guest/lib64/arm64/$f.so"
done
echo bridge > dist/libaotc.so
printf 'abc=1\nro.dalvik.vm.native.bridge=stock.so\nro.dalvik.vm.native.bridge=duplicate\n' > original
cp original system/build.prop
echo preserve > system/lib64/aotc/guest/unrelated.so
install_bridge() { sh dist/scripts/install.sh; }
restore_bridge() { sh dist/scripts/restore.sh; }
# A product-integrated copy must survive an accidental script install.
echo integrated > system/lib64/libaotc.so
if install_bridge; then exit 1; fi
grep -qx integrated system/lib64/libaotc.so
cmp system/build.prop original
test ! -e system/build.prop.aotc-ng-bak
test ! -e mounts
rm system/lib64/libaotc.so
# An invalid marker must never silently truncate build.prop.
echo '# >>> AOTC-NG native bridge >>>' >> system/build.prop
if install_bridge; then exit 1; fi
grep -q '^remount,ro\|^-o remount,ro' mounts
test ! -f system/lib64/libaotc.so
cp original system/build.prop
chmod 0640 system/build.prop
metadata=$(stat -c '%u:%g %a' system/build.prop)
if FAIL_READ=./system/build.prop install_bridge; then exit 1; fi
test ! -e system/build.prop.aotc-ng-bak
cmp system/build.prop original
test ! -e system/lib64/libaotc.so
install_bridge
cp system/build.prop once
install_bridge
cmp system/build.prop once
cmp system/build.prop.aotc-ng-bak original
test "$(stat -c '%u:%g %a' system/build.prop)" = "$metadata"
test "$(stat -c '%u:%g %a' system/build.prop.aotc-ng-bak)" = "$metadata"
test "$(grep -cx 'ro.dalvik.vm.native.bridge=libaotc.so' once)" = 1
test ! -f system/lib64/aotc/guest/libc.so
test ! -f system/lib64/aotc/guest/libnative_bridge_vdso.so
sha256sum -c system/lib64/aotc/installed.sha256
if FAIL_READ=./system/build.prop.aotc-ng-bak restore_bridge; then exit 1; fi
cmp system/build.prop once
cmp system/build.prop.aotc-ng-bak original
sha256sum -c system/lib64/aotc/installed.sha256
echo modified > system/lib64/aotc/guest/libicuuc.so
restore_bridge
cmp system/build.prop original
test "$(stat -c '%u:%g %a' system/build.prop)" = "$metadata"
test -f system/lib64/aotc/guest/unrelated.so
test -f system/lib64/aotc/guest/libicuuc.so
test ! -f system/lib64/aotc/guest/libsqlite.so
test ! -f system/lib64/libaotc.so
if restore_bridge; then exit 1; fi
test "$(grep -c 'remount,ro' mounts)" = 6
test -z "$(find system -name '.aotc.*' -print -quit)"
echo 'Device fixture passed'
