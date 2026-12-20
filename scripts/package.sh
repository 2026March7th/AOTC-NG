#!/usr/bin/env bash
# Build a self-contained distribution without changing the checked-in prebuilt.
set -euo pipefail
cd "$(dirname "$0")/.."
test -s out/libaotc.so
test -s out/aotc-prepare
mkdir -p out
stage=$(mktemp -d "$PWD/out/package.XXXXXXXX")
trap 'rm -rf "$stage" "$stage.zip"' EXIT
cp -R prebuilt/. "$stage/"
cp out/libaotc.so "$stage/libaotc.so"
install -Dm755 out/aotc-prepare "$stage/bin/aotc-prepare"
(
    cd "$stage"
    find . -type f ! -name SHA256SUMS -printf '%P\0' |
        LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS
    sha256sum --quiet -c SHA256SUMS
    zip -X -q -r - . > "$stage.zip"
)
mv -f "$stage.zip" out/prebuilt.zip
unzip -tq out/prebuilt.zip
sha256sum out/prebuilt.zip
