#!/bin/bash
# Build only the read-only document sender for the disposable test AVD.
set -euo pipefail
cd "$(dirname "$0")"
bt="$ANDROID_HOME/build-tools/34.0.0"
jar="$ANDROID_HOME/platforms/android-34/android.jar"
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/assets"
python3 ../pdf_probe.py "$tmp/assets/aotc-pages.pdf"
javac -source 8 -target 8 -classpath "$jar" -d "$tmp" Source.java
"$bt/d8" --lib "$jar" --min-api 26 --output "$tmp" "$tmp"/org/aotc/document/*.class
"$bt/aapt" package -M AndroidManifest.xml -A "$tmp/assets" -I "$jar" -F "$tmp/input.apk"
zip -qj "$tmp/input.apk" "$tmp/classes.dex"
"$bt/zipalign" -p 4 "$tmp/input.apk" "$tmp/aligned.apk"
keytool -genkeypair -keystore "$tmp/key.jks" -storepass android -keypass android -alias fixture \
    -keyalg RSA -dname "CN=AOTC fixture" -validity 2
"$bt/apksigner" sign --ks "$tmp/key.jks" --ks-pass pass:android --out ../document.apk "$tmp/aligned.apk"
