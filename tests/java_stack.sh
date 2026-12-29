#!/usr/bin/env bash
# Exercise the JNI stack walker against a real VM, including pending exceptions.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
jdk=${JAVA_HOME:-$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")}

cat > "$tmp/StackProbe.java" <<'JAVA'
public final class StackProbe {
    private static native void capture(RuntimeException pending);

    private static void nested(int depth, RuntimeException pending) {
        if (depth == 0) capture(pending);
        else nested(depth - 1, pending);
    }

    public static void main(String[] args) {
        System.load(args[0]);
        nested(64, null);
        RuntimeException expected = new IllegalStateException("pending");
        try {
            nested(64, expected);
            throw new AssertionError("lost pending exception");
        } catch (RuntimeException e) {
            if (e != expected) throw new AssertionError("changed pending exception", e);
        }
    }
}
JAVA

cat > "$tmp/stack.c" <<'C'
#include <assert.h>
#include "android/bridge/java_stack.h"

JNIEXPORT void JNICALL Java_StackProbe_capture(JNIEnv* env, jclass ignored, jthrowable pending) {
    (void)ignored;
    if (pending) assert((*env)->Throw(env, pending) == JNI_OK);
    assert(dump_current_java_stack(env));
    assert((*env)->ExceptionCheck(env) == (pending != NULL));
}
C

"$jdk/bin/javac" -d "$tmp" "$tmp/StackProbe.java"
clang -std=c11 -shared -fPIC -Wall -Wextra -Werror -Iengine/src \
    -I"$jdk/include" -I"$jdk/include/linux" "$tmp/stack.c" -o "$tmp/stack.so"
"$jdk/bin/java" -Xcheck:jni -cp "$tmp" StackProbe "$tmp/stack.so" >"$tmp/out" 2>"$tmp/trace" || {
    cat "$tmp/out" "$tmp/trace" >&2
    exit 1
}
test ! -s "$tmp/out"
test "$(grep -Fc '  at StackProbe.capture(Native Method)' "$tmp/trace")" = 2
test "$(grep -Fc '  at StackProbe.nested(' "$tmp/trace")" = 130
test "$(grep -Fc '  at StackProbe.main(' "$tmp/trace")" = 2
if grep -Ei 'warning.*JNI|JNI.*warning' "$tmp/trace"; then exit 1; fi
