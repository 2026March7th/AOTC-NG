#!/usr/bin/env bash
# Recreate the graphics build inputs for the Android NativeBridge without the
# private gfx-deps.tar.gz. Run in a fresh build workspace with the pinned core.
set -euo pipefail
work="$(cd "${AOTC_WORK:-/workspace}" && pwd)"
src="$work/ScarletNX"
bridge="$(cd "$(dirname "$0")/../engine/src/android/bridge" && pwd)"
glslc="${NDK:-/opt/android-ndk}/shader-tools/linux-x86_64/glslc"
test -x "$glslc"
test -f "$src/cpmfile.json"
if [[ -e "$work/gfx-deps" || -e "$work/gfx-deps.tar.gz" ]]; then
    echo "Graphics inputs already exist in $work" >&2
    exit 1
fi
tmp="$(mktemp -d "$work/.gfx.XXXXXXXX")"
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
python3 - "$src/cpmfile.json" <<'PY'
import hashlib, json, pathlib, subprocess, sys
pins = json.loads(pathlib.Path(sys.argv[1]).read_text())
for name, dest in (("vulkan-headers", "vulkan"), ("volk", "volk")):
    pin = pins[name]
    url = f"https://github.com/{pin['repo']}/archive/{pin['version']}.tar.gz"
    archive = pathlib.Path(dest + ".tar.gz")
    subprocess.run(["curl", "-fsSL", "--retry", "3", "-o", archive, url], check=True)
    if hashlib.sha512(archive.read_bytes()).hexdigest() != pin["hash"]:
        sys.exit(f"SHA512 mismatch for {name}")
    pathlib.Path(dest).mkdir()
    subprocess.run(["tar", "-xzf", archive, "-C", dest, "--strip-components=1"], check=True)
    archive.unlink()
PY

mkdir -p spirv/android/bridge spirvsrc sdl3/SDL3
for shader in "$bridge"/*.{vert,frag,comp}; do
    base="$(basename "$shader")"
    name="android_${base/./_}_spv"
    header="android/bridge/${base/./_}_spv.h"
    "$glslc" -O --target-env=vulkan1.1 "$shader" -o shader.spv
    cat > "spirv/$header" <<EOF
#pragma once
#include "common/cpu/aarch64/cpu.h"
extern const u32 ${name}[];
extern const u64 ${name}_size;
EOF
    cmake -DWORDS="$tmp/shader.spv" -DOUT="$tmp/spirvsrc/$name.c" -DNAME="$name" \
          -DHEADER="$header" -DSOURCE="$base" -P "$src/cmake/spirv_source.cmake"
done
rm shader.spv

# Preserve the shipped bridge's SDL surface adapter. Android has no desktop
# SDL window. hle_vulkan.c handles the no-window case itself.
cat > sdl3/SDL3/SDL_vulkan.h <<'EOF'
#pragma once
#include <stdbool.h>
#include <volk.h>
typedef uint32_t Uint32;
const char* const* SDL_Vulkan_GetInstanceExtensions(Uint32*);
bool SDL_Vulkan_CreateSurface(void*, VkInstance, const VkAllocationCallbacks*, VkSurfaceKHR*);
EOF
cat > sdl3/sdl_stub.c <<'EOF'
#include <SDL3/SDL_vulkan.h>
const char* const* SDL_Vulkan_GetInstanceExtensions(Uint32* count) {
    static const char* const names[] = {"VK_KHR_surface", "VK_KHR_android_surface"};
    if (count) *count = 2;
    return names;
}
bool SDL_Vulkan_CreateSurface(void* window, VkInstance instance, const VkAllocationCallbacks* allocator,
                              VkSurfaceKHR* surface) {
    return false;
}
EOF
cd "$work"
mv -T "$tmp" "$work/gfx-deps"
