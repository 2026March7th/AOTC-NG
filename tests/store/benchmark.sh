#!/usr/bin/env bash
# Deterministic CPU workloads built from identical sources for both ABIs.
# This companion probe is excluded from the store application count.
set -euo pipefail
tc="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin"
bt="$ANDROID_HOME/build-tools/34.0.0"
jar="$ANDROID_HOME/platforms/android-34/android.jar"
out=$PWD
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
cat > Main.java <<'EOF'
package org.aotc.timing;
import android.app.Activity;
import android.os.Bundle;
import android.os.Debug;
import android.util.Log;
public final class Main extends Activity implements Runnable {
    // onCreate runs on the main thread. A display change can recreate this
    // Activity while the first worker still owns the native scratch buffers.
    // Each measured launch starts in a fresh process (see run.sh).
    private static boolean started;
    static native long work(int kind, int seed, byte[] payload);
    static native int render(int seed);
    public void onCreate(Bundle state) {
        super.onCreate(state);
        if (started) {
            Log.i("AotcLifecycle", "Activity recreated during timing run");
            return;
        }
        started = true;
        System.loadLibrary("render");
        if (getIntent().getBooleanExtra("suite", false)) {
            new Thread(this, "bench").start();
            return;
        }
        for (int i=0; i<12; ++i) {
            long cpuStart = Debug.threadCpuTimeNanos();
            long start = System.nanoTime();
            int result = render(i);
            long duration = System.nanoTime() - start;
            long cpuDuration = Debug.threadCpuTimeNanos() - cpuStart;
            Log.i("AotcCpu", i + " " + result + " " + cpuDuration);
            Log.i("AotcTiming", i + " " + result + " " + duration);
        }
        finish();
    }

    public void run() {
        String[] cases = {"integer", "fp64", "vector128", "memory", "zlib", "mulaw", "threads", "jni"};
        for (int i = 0; i < 12; ++i) {
            byte[] payload = new byte[32+i];
            for (int k = 0; k < cases.length; ++k) {
                int which = (k+i) % cases.length;
                long cpuStart = Debug.threadCpuTimeNanos();
                long start = System.nanoTime();
                long result = work(which, i, payload);
                long ns = System.nanoTime() - start;
                long cpu = Debug.threadCpuTimeNanos() - cpuStart;
                if (result < 0) throw new AssertionError(cases[which]);
                Log.i("AotcSuite", cases[which]+" "+i+" "+result+" "+ns+" "+cpu);
            }
        }
        Log.i("AotcSuite", "complete");
        finish();
    }
}
EOF
cat > render.c <<'EOF'
#include <jni.h>
#include <stdint.h>
/* 40 frames of a 256 x 256 integer five-point smoothing pass. */
static uint32_t a[256*256], b[256*256];
JNIEXPORT jint JNICALL Java_org_aotc_timing_Main_render(JNIEnv* env, jclass cls, jint seed) {
    for (unsigned i=0; i<256*256; ++i) a[i] = ((i/256 + seed) * (i%256 + 3)) & 65535;
    uint32_t* in = a;
    uint32_t* out = b;
    for (unsigned frame=0; frame<40; ++frame) {
        for (unsigned y=1; y<255; ++y)
            for (unsigned x=1; x<255; ++x) {
                unsigned p = 256*y+x;
                out[p] = (4*in[p]+in[p-1]+in[p+1]+in[p-256]+in[p+256])/8;
            }
        uint32_t* tmp = in; in = out; out = tmp;
    }
    uint32_t total = 0;
    for (unsigned i=0; i<256*256; ++i) total += in[i];
    return (jint)total;
}
EOF
cat > AndroidManifest.xml <<'EOF'
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="org.aotc.timing">
  <uses-sdk android:minSdkVersion="26" android:targetSdkVersion="30"/>
  <application android:extractNativeLibs="true">
    <activity android:name=".Main" android:exported="true"/>
  </application>
</manifest>
EOF
keytool -genkeypair -alias probe -keyalg RSA -keystore probe.jks -storepass android -keypass android -dname CN=AOTC -validity 3
javac -source 8 -target 8 -classpath "$jar" -d . Main.java
"$bt/d8" --lib "$jar" --min-api 26 org/aotc/timing/Main.class
for abi in arm64-v8a x86_64; do
    arch=x86_64
    if [[ $abi = arm64-v8a ]]; then arch=aarch64; fi
    mkdir -p "lib/$abi"
    sources=(render.c)
    if [[ ${AOTC_EXTENDED:-0} == 1 ]]; then sources+=("$out/workloads.c" -lz); fi
    "$tc/$arch-linux-android26-clang" -O2 -ffp-contract=off -fno-builtin-memcpy \
      -fno-vectorize -fno-slp-vectorize -fPIC -shared "${sources[@]}" -o "lib/$abi/librender.so"
    "$bt/aapt" package -M AndroidManifest.xml -I "$jar" -F "$abi.apk"
    zip -q -0 "$abi.apk" classes.dex "lib/$abi/librender.so"
    "$bt/zipalign" -p 4 "$abi.apk" "$abi.aligned.apk"
    "$bt/apksigner" sign --ks probe.jks --ks-pass pass:android --out "$out/bench-$abi.apk" "$abi.aligned.apk"
done
