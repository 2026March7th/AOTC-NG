#!/usr/bin/env python3
"""AOTC-NG 逻辑验证：从源码提取真相，验证库路由决策的正确性与重构等价性。

设计原则：系统库列表不再硬编码，直接从 hle.c 的 system_libraries[] 解析，
避免验证脚本与被测逻辑两处维护导致漂移（曾出现测试多写 libamidi.so 的问题）。
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # AOTC-NG
ENGINE = os.path.join(ROOT, "engine", "src", "android", "bridge")
HLE_C = os.path.join(ENGINE, "hle.c")
LINKER_C = os.path.join(ENGINE, "linker.c")
GUEST_DIR = os.path.join(ROOT, "prebuilt", "guest", "lib64", "arm64")


def parse_system_libraries(path):
    """从 hle.c 解析 system_libraries[] —— 被测逻辑的真相源。"""
    text = open(path, encoding="utf-8").read()
    m = re.search(r"system_libraries\[\]\s*=\s*\{(.*?)\};", text, re.S)
    if not m:
        raise RuntimeError("无法在 %s 定位 system_libraries[]" % path)
    return set(re.findall(r'"([^"]+)"', m.group(1)))


def base_name(p):
    return p.rsplit("/", 1)[-1]


def file_in(dirpath, name):
    """模拟 guest/library 目录是否命中某库。"""
    if not dirpath:  # 绝对路径分支：视为存在
        return True
    known = {
        "/app/lib": {"libapp.so", "libsqlite.so"},
        GUEST_DIR: set(os.path.basename(f) for f in os.listdir(GUEST_DIR)) if os.path.isdir(GUEST_DIR) else set(),
    }
    return name in known.get(dirpath, set())


# ---- 被测逻辑的两种实现（OLD=重构前，NEW=重构后）----
def route_old(name, syslibs, ld, ed):
    bare = "/" not in name
    if bare and base_name(name) in syslibs:
        return "HLE"
    if bare:
        if file_in(ld, name):
            return "LIBDIR"
        if file_in(ed, name):
            return "GUEST"
    elif file_in("", name):
        return "PATH"
    return "MISSING"


def route_new(name, syslibs, ld, ed):
    if "/" in name:
        if file_in("", name):
            return "PATH"
    else:
        if name in syslibs:  # bare: name == base_name(name)
            return "HLE"
        for root in (ld, ed):
            if root and file_in(root, name):
                return "LIBDIR" if root == ld else "GUEST"
    return "MISSING"


def main():
    syslibs = parse_system_libraries(HLE_C)
    print("从 hle.c 解析系统库 %d 个: %s" % (len(syslibs), ", ".join(sorted(syslibs))))
    assert "libsqlite.so" not in syslibs, "libsqlite.so 不应是系统库"
    assert "libc.so" in syslibs

    # 1) 重构等价性：OLD vs NEW 逐案例对比
    cases = ["libc.so", "libm.so", "libEGL.so", "libc++.so", "libvulkan.so",
             "libsqlite.so", "libcrypto.so", "libicuuc.so", "libapp.so",
             "libmissing.so", "/app/lib/libsqlite.so", "/guest/libc.so", "some/path.so"]
    diff = 0
    print("\n%-24s %-10s %-10s %s" % ("name", "OLD", "NEW", "match"))
    for name in cases:
        o, n = route_old(name, syslibs, "/app/lib", GUEST_DIR), route_new(name, syslibs, "/app/lib", GUEST_DIR)
        ok = o == n
        diff += not ok
        print("%-24s %-10s %-10s %s" % (name, o, n, "OK" if ok else "DIFF"))

    # 2) 分类正确性：系统库强制 HLE，即使 guest 目录有同名文件
    libc_in_guest = os.path.isfile(os.path.join(GUEST_DIR, "libc.so"))
    assert route_new("libc.so", syslibs, "/app/lib", GUEST_DIR) == "HLE", "libc.so 必须强制 HLE"
    assert route_new("libsqlite.so", syslibs, "/app/lib", GUEST_DIR) in ("LIBDIR", "GUEST"), "libsqlite 必须走真实翻译"

    # 3) 结构确认：linker.c 必须仍含系统库强制分支
    lk = open(LINKER_C, encoding="utf-8").read()
    assert "hle_is_system_library(name)" in lk, "linker.c 丢失系统库强制 HLE 判断"
    assert "try_load_path" in lk, "linker.c 丢失 try_load_path helper"

    print("\n等价性: %d/%d, 分类正确性: OK, 结构确认: OK" % (len(cases) - diff, len(cases)))
    print("guest 目录含 libc.so: %s（仍强制 HLE）" % ("是" if libc_in_guest else "否"))
    if diff:
        print("FAIL: 重构前后存在行为差异!")
        return 1
    print("PASS: 验证脚本与源码真相一致，无需手工同步列表")
    return 0


if __name__ == "__main__":
    sys.exit(main())
