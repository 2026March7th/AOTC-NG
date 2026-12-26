#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
dir=$(mktemp -d)
trap 'rm -rf -- "$dir"' EXIT
java_home=${JAVA_HOME:-$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")}
flags=(-O2 -Wall -Wextra -Werror -Iengine/src)
clang++ "${flags[@]}" -std=c++17 -fsanitize=undefined,address tests/guest_stream.cpp \
    engine/src/android/bridge/guest_stream.cpp -o "$dir/stream"
"$dir/stream"
clang "${flags[@]}" -std=gnu11 -fPIC -shared -pthread -I"$java_home/include" -I"$java_home/include/linux" \
    engine/src/android/bridge/art_stack.c tests/art_stack.c -o "$dir/check.so"
"$java_home/bin/javac" -d "$dir" tests/StackCheck.java
"$java_home/bin/java" -Xcheck:jni -cp "$dir" StackCheck "$dir/check.so" 2>&1 | tee "$dir/log"
if grep -Eq 'WARNING in native method|JNI local refs:' "$dir/log"; then exit 1; fi
