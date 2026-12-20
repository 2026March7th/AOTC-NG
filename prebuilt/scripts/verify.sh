#!/system/bin/sh
set -u
out=/sdcard/aotc-ng-verify.txt
status=0
: > "$out" || exit 1
say() { echo "$*" | tee -a "$out"; }
fail() { status=1; say "FAIL $*"; }

say "AOTC-NG  $(date)  Android $(getprop ro.build.version.release)"
for prop in ro.dalvik.vm.native.bridge ro.dalvik.vm.isa.arm64 ro.product.cpu.abilist; do
    say "$prop=$(getprop "$prop")"
done
[ "$(getprop ro.dalvik.vm.native.bridge)" = libaotc.so ] || fail "当前系统未选择 libaotc.so"
[ "$(getprop ro.dalvik.vm.isa.arm64)" = x86_64 ] || fail "arm64 映射不正确"
[ "$(grep -c '^ro\.dalvik\.vm\.native\.bridge=' /system/build.prop)" = 1 ] || fail "build.prop 属性缺失或重复"

dir=/system/lib64/aotc
for file in /system/lib64/libaotc.so "$dir/guest/libsqlite.so" "$dir/guest/libicuuc.so" "$dir/guest/libcrypto.so"; do
    [ -s "$file" ] || fail "缺少 $file"
done
if [ -s "$dir/installed.sha256" ]; then
    sha256sum -c "$dir/installed.sha256" >> "$out" 2>&1 || fail "安装文件校验失败"
else
    say "未找到脚本安装清单，跳过文件摘要校验"
fi
for name in libc.so libm.so libEGL.so libc++.so liblog.so libnative_bridge_vdso.so; do
    [ ! -e "$dir/guest/$name" ] || fail "guest 目录混入 $name"
done
mapped=0
for maps in /proc/[0-9]*/maps; do
    if grep -q '/libaotc\.so' "$maps" 2>/dev/null; then mapped=$((mapped + 1)); fi
done
say "映射 libaotc.so 的进程数为 $mapped"
[ "$mapped" -gt 0 ] || fail "请先启动包含 ARM64 原生库的应用，再检查系统桥"
say "报告保存在 $out。此检查不代表应用功能验证通过。"
exit "$status"
