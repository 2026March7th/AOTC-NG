#!/usr/bin/env python3
"""Check routing inputs and deployment manifests. Runtime behavior needs the APK probe."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
BRIDGE = ROOT / "engine/src/android/bridge"
GUEST = ROOT / "prebuilt/guest"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def system_libraries():
    source = (BRIDGE / "hle.c").read_text(encoding="utf-8")
    match = re.search(r"system_libraries\[\]\s*=\s*\{(.*?)\};", source, re.S)
    require(match, "system_libraries[] not found")
    names = re.findall(r'"([^"]+)"', match[1])
    require(len(names) == len(set(names)), "duplicate system library")
    return set(names)


def main():
    system = system_libraries()
    excluded = [s.strip() for s in (GUEST / "system_libraries.txt").read_text(encoding="utf-8").splitlines()
                if s.strip() and not s.lstrip().startswith("#")]
    require(len(set(excluded)) == len(excluded), "duplicate installation exclusion")
    require(set(excluded) == system, f"system library list differs: {set(excluded) ^ system}")
    require({"libc.so", "libEGL.so", "libm.so", "liblog.so", "libc++.so"} <= system, "missing system route")
    libs = {p.name: p for p in (GUEST / "lib64/arm64").glob("*.so")
            if p.name not in system and p.name != "libnative_bridge_vdso.so"}
    require({"libsqlite.so", "libcrypto.so", "libicuuc.so"} <= libs.keys(), "missing guest library")
    for path in libs.values():
        with path.open("rb") as file:
            header = file.read(20)
        require(header[:6] == b"\x7fELF\x02\x01" and header[16:] == b"\x03\x00\xb7\x00",
                f"expected an ARM64 shared library: {path}")
    linker = (BRIDGE / "linker.c").read_text(encoding="utf-8")
    route = linker.split("static GuestLibrary* load_needed(", 1)[1].split("\n}", 1)[0]
    require(route.index("strchr(name, '/')") < route.index("hle_is_system_library(name)")
            < route.index("g.library_dir, g.extra_dir"), "review library lookup order")
    print(f"PASS: {len(system)} system routes, {len(libs)} ARM64 guest libraries, manifest in sync")


if __name__ == "__main__":
    main()
