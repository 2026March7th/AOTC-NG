#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
test_bin=$(mktemp)
trap 'rm -f -- "$test_bin"' EXIT
clang -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Werror -O2 -pthread -fsanitize=address,undefined \
    -Iengine/src tests/dynamic_memory.c engine/src/android/bridge/dynamic_memory.c -o "$test_bin"
"$test_bin"
