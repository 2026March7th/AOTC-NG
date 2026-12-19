#!/bin/bash
set -euo pipefail
tc="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin"
bt="$ANDROID_HOME/build-tools/34.0.0"
jar="$ANDROID_HOME/platforms/android-34/android.jar"
mkdir -p small
cd small
keytool -genkeypair -alias probe -keyalg RSA -keystore probe.jks -storepass android -keypass android -dname CN=AOTC -validity 3
for name in calc text zlib; do
  mkdir -p "$name/lib/arm64-v8a"
  cd "$name"
  arm=lib/arm64-v8a
  extract=false
  cc=("$tc/aarch64-linux-android26-clang" -fPIC -O2 -shared -Wl,-z,max-page-size=16384)
  libs=()
  case "$name" in
    calc)
      cat > lib.c <<'EOF'
static int bias;
__attribute__((constructor)) static void set_bias(void) { bias=6; }
int calculate(int x) { return bias + x*2; }
EOF
      "${cc[@]}" -Wl,-soname,libhelper.so lib.c -o "$arm/libhelper.so"
      libs=(-L"$arm" -lhelper)
      func='extern int calculate(int); return calculate(x);'
      result=int
      label='Double and add six'
      ;;
    text)
      extract=true
      result=String
      func='char s[]="Sample 0"; s[7]+=x; return (*env)->NewStringUTF(env,s);'
      label='Format text'
      ;;
    zlib)
      result=int
      libs=(-lz)
      func='unsigned char raw[512]={0}, zipped[600], out[512]; uLong n=sizeof zipped, m=sizeof out; raw[413]=x; if(compress(zipped,&n,raw,sizeof raw) || uncompress(out,&m,zipped,n)) return -1; return m+out[413];'
      label='Compress and restore'
      ;;
  esac
  ret=jint
  if [ "$result" = String ]; then ret=jstring; fi
  cat > app.c <<EOF
#include <jni.h>
#include <zlib.h>
JNIEXPORT $ret JNICALL Java_org_aotc_${name}_Main_apply(JNIEnv *env,jclass cls,jint x) {
    $func
}
EOF
  "${cc[@]}" -Wl,-soname,libwork.so app.c "${libs[@]}" -o "$arm/libwork.so"
  cat > Main.java <<EOF
package org.aotc.$name;
import android.app.Activity;
import android.os.Bundle;
import android.widget.Button;
public class Main extends Activity {
    static native $result apply(int value);
    private int x=2;
    public void onCreate(Bundle state) {
        super.onCreate(state);
        System.loadLibrary("work");
        Button b=new Button(this);
        b.setAllCaps(false);
        b.setText("$label");
        b.setOnClickListener(view -> b.setText("Result "+apply(++x)));
        setContentView(b);
    }
}
EOF
  cat > AndroidManifest.xml <<EOF
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="org.aotc.$name">
  <uses-sdk android:minSdkVersion="26" android:targetSdkVersion="30"/>
  <application android:extractNativeLibs="$extract">
    <activity android:name=".Main" android:exported="true">
      <intent-filter>
        <action android:name="android.intent.action.MAIN"/>
        <category android:name="android.intent.category.LAUNCHER"/>
      </intent-filter>
    </activity>
  </application>
</manifest>
EOF
  javac -source 8 -target 8 -classpath "$jar" -d . Main.java
  "$bt/d8" --lib "$jar" --min-api 26 "org/aotc/$name/Main.class"
  "$bt/aapt" package -M AndroidManifest.xml -I "$jar" -F raw.apk
  zip -q -0 raw.apk classes.dex "$arm"/*.so
  "$bt/zipalign" -p 4 raw.apk aligned.apk
  "$bt/apksigner" sign --ks ../probe.jks --ks-pass pass:android --out "../../smoke/$name.apk" aligned.apk
  cd ..
done
