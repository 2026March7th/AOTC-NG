#!/system/bin/sh
# ============================================================================
# AOTC-NG 设备侧验证脚本 —— 确认真机 bridge 是否真的活了
# 用法：su -c 'sh /sdcard/aotc-ng/verify.sh'
# 把输出（/sdcard/aotc-ng-verify.txt）回传即可判断。
# ============================================================================
TAG="AOTC-NG"
OUT="/sdcard/aotc-ng-verify.txt"
: > "$OUT"
say(){ echo "$*" | tee -a "$OUT"; }

say "===== $TAG 验证 $(date) ====="
say "--- 1. 指纹/版本 ---"
say "  release=$(getprop ro.build.version.release 2>/dev/null)"
say "  fp=$(getprop ro.build.fingerprint 2>/dev/null)"

say "--- 2. native bridge 属性 ---"
for p in ro.dalvik.vm.native.bridge ro.dalvik.vm.isa.arm64 ro.dalvik.vm.isa.arm ro.enable.native.bridge.exec; do
  say "  $p = $(getprop $p)"
done
# 红线核对：build.prop 中 bridge 属性必须恰好一个且为 libaotc.so（原地替换生效）
bc=$(grep -c '^ro.dalvik.vm.native.bridge=' /system/build.prop 2>/dev/null)
say "  build.prop bridge 定义数 = $bc (应为 1)"
[ "$bc" = 1 ] && grep -q '^ro.dalvik.vm.native.bridge=libaotc.so$' /system/build.prop 2>/dev/null \
  && say "  属性归一: OK (libaotc.so 唯一)" || say "  属性归一: FAIL"

say "--- 3. 文件是否就位 ---"
for f in /system/lib64/libaotc.so; do
  if [ -f "$f" ]; then say "  OK $f ($(stat -c%s "$f") bytes)"; else say "  MISSING $f"; fi
done
say "  guest 库数量: $(ls /system/lib64/aotc/guest/*.so 2>/dev/null | wc -l) (应为 61：已剔除系统库与 Berberis vdso，含 libgui.so 图形栈依赖闭包)"
for n in libsqlite.so libicuuc.so libcrypto.so; do
  [ -f "/system/lib64/aotc/guest/$n" ] && say "  OK guest/$n" || say "  MISSING guest/$n"
done
# 系统库不得混入 guest 目录（它们的 svc 引擎不回答，必须走 HLE）
mixed=0
for n in libc.so libm.so libEGL.so libc++.so liblog.so; do
  [ -f "/system/lib64/aotc/guest/$n" ] && { say "  WARN 系统库混入 guest: $n"; mixed=1; }
done
[ "$mixed" = 0 ] && say "  系统库未混入 guest: OK"

say "--- 4. bridge 是否真的被 ART 加载（全局关键证据）---"
# 全局根因首选排查：bridge 属性写了 ≠ ART 真的启用。以下两项若为
# "无映射" / "无参数"，说明 ART 根本没启用 libaotc.so，此时任何 JNI
# 方法层的修复都不可能生效——因为 bridge 从未被加载进任何进程。
mapped=0
for p in /proc/[0-9]*/maps; do
  grep -q 'libaotc.so' "$p" 2>/dev/null && mapped=$((mapped+1))
done
say "  映射 libaotc.so 的进程数 = $mapped (应为 >0；=0 表示 bridge 没被加载)"
if [ "$mapped" -eq 0 ]; then
  say "  *** 全局故障：bridge 未被加载。检查 zygote 的 -XX:NativeBridge 参数与属性一致性 ***"
fi
for z in $(ls /proc/[0-9]*/cmdline 2>/dev/null); do
  tr '\0' ' ' < "$z" 2>/dev/null | grep -q 'app_process' || continue
  cmd=$(tr '\0' ' ' < "$z" 2>/dev/null)
  case "$cmd" in
    *NativeBridge*) say "  zygote NativeBridge 参数: $(echo "$cmd" | grep -oE '\-XX:NativeBridge[^ ]*' | head -1)" ;;
  esac
done
say "  （若上面没有任何 NativeBridge 参数行：ART 未启用 bridge）"
say "  （启动一个 arm64 app 后再跑本脚本，以下是 logcat 里的 engine 日志）"
logcat -d -v brief 2>/dev/null | grep -iE 'aotc-diag|aotc-fatal|aotc-init|ENGINE.*START|BOOTSTRAP|extra_dir|TRAMP|native.?bridge.*aotc|Bad JNI version|JNI_OnLoad' | tail -40 | sed 's/^/  /' >> "$OUT"

say "--- 5. 诊断输出说明 ---"
say "  本版诊断只走 logcat（tag: aotc-diag / aotc-fatal / aotc-jni），见上面第 4 节。"
say "  旧版写 /data/local/tmp/aotc-init.txt 的 sink 已移除（app SELinux 下写不进）。"

say "===== 完成，回传 $OUT ====="
