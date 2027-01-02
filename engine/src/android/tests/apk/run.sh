#!/usr/bin/env bash
# Run on a disposable x86_64 emulator. Requires SDK, NDK, JDK and one adb target.
# Usage: bash engine/src/android/tests/apk/run.sh out/libaotc.so [--smoke|--benchmark|--long-benchmark]
set -euo pipefail
usage() {
    printf '用法：%s libaotc.so [--smoke|--benchmark|--long-benchmark]\n' "$0"
}
if [[ ${1:-} == --help ]]; then usage; exit 0; fi
if (( $# < 1 || $# > 2 )); then usage >&2; exit 2; fi
mode=${2:-}
repeats=50000
timed=1
case "$mode" in
    ''|--benchmark) ;;
    --smoke) timed=0 ;;
    --long-benchmark) repeats=2000000 ;;
    *) usage >&2; exit 2 ;;
esac
here="$(cd "$(dirname "$0")" && pwd)"
sdk="${ANDROID_HOME:?set ANDROID_HOME}"
ndk="${NDK:-${ANDROID_NDK_HOME:?set NDK or ANDROID_NDK_HOME}}"
tc="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
bt="$sdk/build-tools/${BUILD_TOOLS:-34.0.0}"
android="$sdk/platforms/android-${PLATFORM:-34}/android.jar"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
host=lib/x86_64
arm=lib/arm64-v8a
mkdir -p "$tmp/$arm" "$tmp/$host" "$tmp/assets"
cp "${1:?path to libaotc.so}" "$tmp/$host/libaotc.so"
if [[ -f "$(dirname "$1")/aotc-prepare" ]]; then cp "$(dirname "$1")/aotc-prepare" "$tmp/"; fi
cd "$tmp"
"$tc/x86_64-linux-android26-clang" -shared -fPIC -I"$here/../../nativebridge" \
    -DAOTC_CALL_COUNT="$repeats" "$here/probe.c" -ldl -llog -o "$host/libprobe.so"
"$tc/x86_64-linux-android26-clang" -shared -fPIC -x c - -o assets/helper.bin <<'C'
#include <jni.h>
JNIEXPORT jint JNICALL Java_org_aotc_probe_Probe_local(JNIEnv* env, jclass cls, jint n) {
    return n + 1;
}
C
cc=("$tc/aarch64-linux-android26-clang" -fPIC -shared -O2 "-Wl,-z,max-page-size=16384")
"${cc[@]}" -fno-builtin -DAOTC_CALL_COUNT="$repeats" -DAOTC_PROBE_TIMED="$timed" \
    "$here/activity.c" "$here/thread_exit.c" -landroid -lmediandk -ldl -llog -o "$arm/libactivity.so"
# Deliberately absent from all DT_NEEDED lists. A query must not load it.
"${cc[@]}" -Wl,-soname,liboptional.so -x c - -o "$arm/liboptional.so" <<'C'
static int initialized;
__attribute__((constructor)) static void init(void) { ++initialized; }
int init_count(void) { return initialized; }
C
# Hidden function pointers in RELR data must work without export names,
# unwind tables, or a first-call compiler. Exceed the old 128-root limit.
{
    for i in {0..255}; do printf 'static int f%d(void) { return %d; }\n' "$i" "$i"; done
    printf 'static int (*volatile functions[])(void) = {'
    printf 'f%d,' {0..255}
    printf '};\n'
} > callbacks.inc
"${cc[@]}" -fno-unwind-tables -fno-asynchronous-unwind-tables -Wl,--no-eh-frame-hdr \
    -Wl,--pack-dyn-relocs=relr,--use-android-relr-tags,-soname,libsibling.so -x c - -o "$arm/libsibling.so" <<'C'
#include "callbacks.inc"
#include <ctype.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <time.h>
#include <regex.h>
#include <string.h>
#include <sys/uio.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
static int bias;
__attribute__((constructor)) static void init(void) {
    for (int i = 0; i < 256; ++i)
        if (functions[i]() != i) return;
    regex_t pattern;
    regmatch_t match[2];
    if (regcomp(&pattern, "^arm([0-9]+)$", REG_EXTENDED)) return;
    int ok = !regexec(&pattern, "arm64", 2, match, 0) && match[1].rm_so == 3 && match[1].rm_eo == 5 &&
             regexec(&pattern, "x86", 2, match, 0) == REG_NOMATCH;
    regfree(&pattern);
    if (!ok || getgroups(0, NULL) < 0 || !iswspace(btowc(' ')) || wctob(L'Z') != 'Z' ||
        !iswctype(L'A', wctype("alpha"))) return;
    struct tm epoch = {.tm_year = 70, .tm_mday = 1};
    if (timegm(&epoch) || epoch.tm_wday != 4) return;
    if (!IN6_IS_ADDR_UNSPECIFIED(&in6addr_any) || !IN6_IS_ADDR_LOOPBACK(&in6addr_loopback)) return;
    struct addrinfo hint = {.ai_flags = AI_NUMERICHOST}, *out = NULL;
    if (getaddrinfo("192.0.2.1", NULL, &hint, &out) || !out) return;
    freeaddrinfo(out);
    int fd[2];
    char buf[4] = {0};
    struct iovec v[] = {{"a", 1}, {"ot", 2}};
    if (pipe(fd)) return;
    ok = writev(fd[1], v, 2) == 3 && read(fd[0], buf, 3) == 3 && !strcmp(buf, "aot");
    close(fd[0]);
    close(fd[1]);
    if (ok) bias = 6;
}
int twice(int n) { return 2 * n + bias; }
int scope_value(void) { return 19; }
extern int root_value(void);
int from_parent(void) { return root_value(); }
/* Stand-in for the two exported C functions of an embedded LuaJIT VM. */
void luaL_openlibs(int* state) { *state = 1; }
int luaJIT_setmode(int* state, int index, int mode) {
    if (*state != 1 || index || mode) return 0;
    *state = 2;
    return 1;
}
C
# Exercise an ELF whose DT_STRSZ includes a non-string trailer. Keep all
# symbol, dependency and SONAME bytes (including their terminators) intact.
python3 "$here/pad_dynstr.py" "$arm/libsibling.so"
"${cc[@]}" -Wl,-soname,libanswer.so -x c - -L"$arm" -lsibling -ljnigraphics -ldl -o "$arm/libanswer.so" <<'C'
#include <jni.h>
#include <dlfcn.h>
#include <stdint.h>
#include <android/bitmap.h>
#include <sys/mman.h>
#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>

static int scan_next(FILE* stream, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int result = vfscanf(stream, format, args);
    va_end(args);
    return result;
}

static int scan_stream(void) {
    int fds[2];
    if (pipe(fds)) return 0;
    const char text[] = "19 23\n7\n8!";
    int written = write(fds[1], text, sizeof text - 1);
    close(fds[1]);
    FILE* f = fdopen(fds[0], "r");
    if (!f) { close(fds[0]); return 0; }
    int a, b, c, d;
    char suffix;
    int ok = written == sizeof text - 1 && fscanf(f, "%d", &a) == 1 &&
             scan_next(f, "%d %d %d", &b, &c, &d) == 3 &&
             fscanf(f, "%c", &suffix) == 1 && suffix == '!' &&
             fscanf(f, "%d", &d) == EOF && feof(f) &&
             a == 19 && b == 23 && c == 7 && d == 8;
    fclose(f);
    return ok;
}
static jint inspect(JNIEnv* env, jclass cls, jobject image) {
    AndroidBitmapInfo info;
    void* pixels = NULL;
    if (AndroidBitmap_getInfo(env, image, &info) || info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 ||
        !info.width || !info.height || AndroidBitmap_lockPixels(env, image, &pixels)) return -1;
    *(uint32_t*)pixels = 0xffff0000;
    return AndroidBitmap_unlockPixels(env, image) ? -1 : (jint)(info.width * info.height);
}
extern int twice(int);
extern int scope_value(void);
extern int from_parent(void);
int root_value(void) { return 23; }
/* Indices 0 through 5 are in the static BR window. Index 6 enters the
 * same linear block just beyond it, with no independent reference. */
__asm__(".text\n.p2align 2\n"
        ".global Java_org_aotc_probe_Probe_intermediate\n"
        ".type Java_org_aotc_probe_Probe_intermediate, %function\n"
        "Java_org_aotc_probe_Probe_intermediate:\n"
        "adr x9, 1f\n"
        "add x9, x9, w0, uxtw #2\n"
        "br x9\n"
        "1: mov w0, #0\n"
        ".rept 5\n"
        "nop\n"
        ".endr\n"
        "add w0, w0, #41\n"
        "ret\n");
extern void luaL_openlibs(int*);
static jint reflect(JNIEnv* env, jclass cls, jobject method, jstring text, jintArray values) {
    jmethodID id = (*env)->FromReflectedMethod(env, method);
    if (!id) return -1;
    const char* utf = (*env)->GetStringUTFChars(env, text, NULL);
    if (!utf) return -2;
    jsize len = (*env)->GetStringUTFLength(env, text);
    jstring copy = (*env)->NewStringUTF(env, utf);
    (*env)->ReleaseStringUTFChars(env, text, utf);
    if (!copy || len < 10 || (*env)->GetStringLength(env, copy) != 5) return -3;
    if ((*env)->GetArrayLength(env, values) != 2) return -4;
    jfieldID ratio = (*env)->GetStaticFieldID(env, cls, "ratio", "F");
    if (!ratio) return -5;
    jfieldID scale = (*env)->GetStaticFieldID(env, cls, "scale", "D");
    if (!scale) return -5;
    jfieldID byte = (*env)->GetStaticFieldID(env, cls, "signedByte", "B");
    if (!byte) return -5;
    (*env)->SetStaticFloatField(env, cls, ratio, -2.5f);
    (*env)->SetStaticDoubleField(env, cls, scale, 3.125);
    (*env)->SetStaticByteField(env, cls, byte, -57);
    if ((*env)->GetStaticFloatField(env, cls, ratio) != -2.5f ||
        (*env)->GetStaticDoubleField(env, cls, scale) != 3.125 ||
        (*env)->GetStaticByteField(env, cls, byte) != -57) return -6;
    jmethodID mix = (*env)->GetStaticMethodID(env, cls, "mixFloat", "(FD)F");
    if (!mix || (*env)->CallStaticFloatMethod(env, cls, mix, -2.5, 3.125) != 0.625f) return -7;
    return (*env)->CallStaticIntMethod(env, cls, id, (jlong)0x123456789LL, 0.25, copy, values);
}
static jint plus_one(JNIEnv* env, jclass cls, jint n) { return n + 1; }
static jlong plus_two(JNIEnv* env, jclass cls, jlong n) { return n + 2; }
static jdouble mixed(JNIEnv* env, jclass cls, double a, double b, double c, double d, double e,
    double f, double g, double h, int i, int j, int k, int l, int m, double n,
    int o, int p, int q, int r, int s, int t, int u, int v, int w, int x, double y) {
    const double args[] = {a,b,c,d,e,f,g,h,i,j,k,l,m,n,o,p,q,r,s,t,u,v,w,x,y};
    double sum = 0;
    for (unsigned z = 0; z < 25; ++z) sum += (z + 1) * args[z];
    return sum;
}
static JavaVM* loaded_vm;
JNIEXPORT void JNICALL JNI_OnUnload(JavaVM* vm, void* reserved) {
    JNIEnv* env = NULL;
    if (vm == loaded_vm && reserved && !(*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6) && env)
        *(int*)reserved = 42;
    loaded_vm = NULL;
}
JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    jint (*created)(JavaVM**, jsize, jsize*) = dlsym(RTLD_DEFAULT, "JNI_GetCreatedJavaVMs");
    JavaVM* found = NULL;
    jsize count = -1;
    if (!created || created(NULL, 0, &count) || count != 0 ||
        created(&found, 1, &count) || count != 1 || found != vm) return JNI_ERR;
    if (!scan_stream() || scope_value() != 19 || from_parent() != 23) return JNI_ERR;
    int state = 0;
    luaL_openlibs(&state);
    if (state != 2) return JNI_ERR;
    JNIEnv* env = NULL;
    if ((*vm)->GetEnv(vm, (void**)&env, JNI_VERSION_1_6) != JNI_OK || !env) return JNI_ERR;
    JNINativeMethod methods[] = {
        {"reflect", "(Ljava/lang/reflect/Method;Ljava/lang/String;[I)I", (void*)reflect},
        {"inspect", "(Landroid/graphics/Bitmap;)I", (void*)inspect},
        {"overloaded", "(I)I", (void*)plus_one},
        {"overloaded", "(J)J", (void*)plus_two},
        {"mixed", "(DDDDDDDDIIIIIDIIIIIIIIIID)D", (void*)mixed}
    };
    jclass cls = (*env)->FindClass(env, "org/aotc/probe/Probe");
    if (!cls || (*env)->RegisterNatives(env, cls, methods, sizeof methods / sizeof methods[0]) != JNI_OK) return JNI_ERR;
    loaded_vm = vm;
    return (*env)->GetVersion(env);
}
JNIEXPORT jint JNICALL Java_org_aotc_probe_Probe_critical(int a, int b, int c, int d, int e, int f,
                                                            int g, int h, int i) {
    return a + b + c + d + e + f + g + h + i;
}
JNIEXPORT jint JNICALL Java_org_aotc_probe_Probe_answer(JNIEnv* env, jclass cls, jint n) {
    /* Reasserting RX on existing immutable ELF text must leave the AOT
       entry callable, including when no JIT compiler is present. */
    if (n == 3) {
        size_t page = (size_t)getpagesize();
        uintptr_t base = (uintptr_t)&Java_org_aotc_probe_Probe_answer & ~(uintptr_t)(page - 1);
        if (mprotect((void*)base, page, PROT_READ | PROT_EXEC)) return -1;
    }
    return twice(n);
}
/* Direct and tail calls must both observe a replacement on a different
   ELF page. Use local branch labels to rule out a PLT or indirect call. */
__asm__(".pushsection .text.probe_target,\"ax\",%progbits\n"
        ".balign 16384,0\n"
        ".global probe_value\n.protected probe_value\n.type probe_value,%function\n"
        "probe_value:\n.Lvalue:\nmov w0,#41\nret\n.size probe_value,.-probe_value\n"
        ".balign 16384,0\n"
        ".global probe_direct\n.hidden probe_direct\n.type probe_direct,%function\n"
        "probe_direct:\nstr x30,[sp,#-16]!\nbl .Lvalue\nldr x30,[sp],#16\nret\n"
        ".size probe_direct,.-probe_direct\n"
        ".global probe_tail\n.hidden probe_tail\n.type probe_tail,%function\n"
        "probe_tail:\nb .Lvalue\n.size probe_tail,.-probe_tail\n.popsection\n");
extern int probe_direct(void), probe_tail(void), probe_value(void);

JNIEXPORT jint JNICALL Java_org_aotc_probe_Probe_rewrite(jint change) {
    if (change) {
        size_t page = (size_t)getpagesize();
        void* target = (void*)(uintptr_t)probe_value;
        if ((uintptr_t)target % page || mprotect(target, page, PROT_READ | PROT_WRITE)) return -1;
        *(volatile uint32_t*)target = 0x52800540; /* mov w0,#42 */
        __builtin___clear_cache(target, (char*)target + 4);
        if (mprotect(target, page, PROT_READ | PROT_EXEC)) return -2;
    }
    int direct = probe_direct();
    return direct * 100 + probe_tail();
}
/* An anonymous critical JNI callback with an address that survives changes
   of permissions and contents. Only the guest creates or modifies it. */
JNIEXPORT jlong JNICALL Java_org_aotc_probe_Probe_callback(jint step) {
    static uint32_t* words;
    size_t page = (size_t)getpagesize();
    int rw = PROT_READ | PROT_WRITE;
    if (step == 0) {
        words = mmap(NULL, page, rw, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (words == MAP_FAILED) return 0;
        words[0] = 0x11000400; /* add w0,w0,#1 */
        words[1] = 0xd65f03c0; /* ret */
        return (jlong)(uintptr_t)words;
    }
    if (step == 1) return mprotect(words, page, PROT_READ | PROT_EXEC);
    if (step == 2) {
        if (mprotect(words, page, rw | PROT_EXEC)) return -1;
        words[0] = 0x11000800; /* add w0,w0,#2 */
        return 0;
    }
    if (step == 3) {
        words[0] = 0x11000c00; /* add w0,w0,#3 */
        return 0;
    }
    if (step == 4) return mprotect(words, page, PROT_NONE);
    return munmap(words, page);
}
JNIEXPORT jint JNICALL Java_org_aotc_probe_Probe_platform(jlong entry) {
    int (*parse)(const char*) = (int (*)(const char*))(uintptr_t)entry;
    return parse("42");
}
C
head -c 64 "$arm/libanswer.so" > assets/truncated.bin
cp "$arm/libanswer.so" assets/compressed.bin
cat > AndroidManifest.xml <<'XML'
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="org.aotc.probe">
  <uses-sdk android:minSdkVersion="26" android:targetSdkVersion="30"/>
  <application android:extractNativeLibs="false">
    <activity android:name=".Probe" android:exported="true"/>
  </application>
</manifest>
XML
javac -source 8 -target 8 -classpath "$android" -d . "$here/Probe.java"
"$bt/d8" --lib "$android" --min-api 26 org/aotc/probe/Probe.class
"$bt/aapt" package -M AndroidManifest.xml -I "$android" -F raw.apk
zip -q -0 raw.apk classes.dex lib/*/*.so assets/truncated.bin assets/helper.bin
zip -q -9 raw.apk assets/compressed.bin
"$bt/zipalign" -p 4 raw.apk aligned.apk
keytool -genkeypair -alias test -keyalg RSA -keystore test.jks -storepass android \
    -keypass android -dname CN=Probe -validity 2
"$bt/apksigner" sign --ks test.jks --ks-pass pass:android --out probe.apk aligned.apk
# Package services can appear before launcher activities are available.
if [[ $(adb shell getprop ro.build.version.sdk) -ge 36 ]]; then
    for _ in {1..45}; do
        if timeout 5 adb shell 'dumpsys activity users | grep "User #0: state=RUNNING_UNLOCKED"' >/dev/null; then break; fi
        sleep 2
    done
fi
# The CLI uses its own shell-owned cache, separate from the app probe.
if [[ -f aotc-prepare ]]; then
    remote="/data/local/tmp/aotc-probe-$$-$RANDOM"
    adb shell "mkdir -m 700 $remote && mkdir -m 700 $remote/cache"
    adb push aotc-prepare "$host/libaotc.so" probe.apk "$remote/"
    adb shell "chmod 700 $remote/aotc-prepare"
    layout="AOTC_LAYOUT=record"
    for expected in "builds=4 hits=0" "builds=0 hits=4" "builds=1 hits=3" "builds=0 hits=4"; do
        if [[ $expected == "builds=1 hits=3" ]]; then
            # Damage one file in this probe's private cache between processes.
            adb shell "set -- $remote/cache/android-aot/*.objs; test \$# = 4 && printf bad > \"\$1\""
        fi
        adb shell "$layout $remote/aotc-prepare $remote/libaotc.so $remote/cache $remote/probe.apk!/lib/arm64-v8a/libanswer.so $remote/probe.apk!/lib/arm64-v8a/libactivity.so" | tee cli.log
        grep -F "$expected misses=0 guest=0" cli.log
        if [[ $expected == "builds=4 hits=0" && $mode == --long-benchmark ]]; then
            adb shell "cd $remote/cache/android-aot && sha256sum *.objs" | tr -d '\r' |
                LC_ALL=C sort | sed 's/^/AOT_OBJECT /'
        fi
        layout=""
    done
    # Static cache keys include addresses. Reverse the library load order
    # and require the same four cached objects without executing guest code.
    adb shell "test -s $remote/cache/android-aot/placement-v1"
    adb shell "$remote/aotc-prepare $remote/libaotc.so $remote/cache $remote/probe.apk!/lib/arm64-v8a/libactivity.so $remote/probe.apk!/lib/arm64-v8a/libanswer.so" | tee cli.log
    grep -F "builds=0 hits=4 misses=0 guest=0" cli.log
    adb shell "rm -rf $remote"
fi
timeout 60 adb install --no-incremental probe.apk
timeout 10 adb shell pm path org.aotc.probe | grep -F base.apk
trap 'timeout 15 adb uninstall org.aotc.probe >/dev/null || true; rm -rf "$tmp"' EXIT
if [[ $mode == --smoke ]]; then printf '冒烟测试：检查功能，不采集基准计时。\n'; fi
phase=0
for pass in missing prepare load-only default static hybrid-bench mutable-bench reuse-bench; do
    # When comparing different releases, diagnostic counters in the default
    # probe are version-specific. Run that check in each release's own CI.
    if [[ $pass == default && ( $mode == --benchmark || $mode == --long-benchmark ) ]]; then
        phase=$((phase + 1))
        continue
    fi
    echo "Testing $pass code cache"
    adb shell am force-stop org.aotc.probe
    # Android 8 toybox prints a literal N for fractional seconds. Identify
    # each launch explicitly so the warm check cannot reuse a cold result.
    marker="$$-$RANDOM-$pass"
    since="$(adb shell "date '+%m-%d %H:%M:%S.000'" | tr -d '\r')"
    # The probe finishes in onCreate, before there is a first frame for am -W to observe.
    timeout 15 adb shell am start --user 0 -n org.aotc.probe/.Probe --es probe_run "$marker" --ei phase "$phase"
    for _ in {1..30}; do
        timeout 8 adb logcat -t "$since" -s AotcProbe:I aotc-diag:I aotc-fatal:I aotc-guest:I > run.log
        if grep -Eq "AotcProbe.*(PASS|FAIL).*run=$marker" run.log; then break; fi
        sleep 1
    done
    # Logcat's window includes the preceding launch if both began in the
    # same second. Emit its timings once, during the phase that owns them.
    # Keep all failures and let the reader reject repeats within a phase.
    awk -v phase="$phase" '
        /AotcProbe: CALL phase=/ && !index($0, "CALL phase=" phase " ") { next }
        /AotcProbe: MUTABLE / && phase != 6 { next }
        /AotcProbe: REUSE / && phase != 7 { next }
        { print }
    ' run.log
    expected="arm64 result=42"
    if ((phase < 2)); then expected="phase=$phase"; fi
    grep -q "AotcProbe.*PASS $expected run=$marker" run.log
    if [[ $mode == --smoke && $phase == 7 ]]; then
        # The first 1024 entries retire. The next arena holds the full set.
        grep -F 'AotcProbe: phase=7 dynamic=2560 calls=21504 changes=0' run.log
    fi
    phase=$((phase + 1))
    if grep -Fq '[missing]' run.log; then exit 1; fi
done
