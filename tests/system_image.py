"""Exercise the product and module lists with GNU Make, without an AOSP tree."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def modules(arch):
    with tempfile.TemporaryDirectory() as work:
        tmp = Path(work)
        (tmp / "clear.mk").write_text(
            "LOCAL_REQUIRED_MODULES :=\nLOCAL_MODULE_PATH :=\nLOCAL_MODULE_STEM :=\n")
        (tmp / "record.mk").write_text(
            "$(info $(LOCAL_MODULE)|$(LOCAL_MODULE_CLASS)|$(LOCAL_SRC_FILES)|"
            "$(LOCAL_MODULE_PATH)/$(LOCAL_MODULE_STEM)|$(LOCAL_REQUIRED_MODULES))\n")
        rules = f"""my-dir := .
CLEAR_VARS := {tmp}/clear.mk
BUILD_PREBUILT := {tmp}/record.mk
TARGET_OUT_SHARED_LIBRARIES := /system/lib64
include Android.mk
include aotc-ng.mk
$(info packages|$(PRODUCT_PACKAGES))
$(info properties|$(PRODUCT_SYSTEM_PROPERTIES))
all: ; @:
"""
        output = subprocess.check_output(
            ["make", "--no-print-directory", "-rR", "-f", "-", "TARGET_ARCH=" + arch],
            cwd=ROOT, text=True, input=rules)
    rows = {}
    for line in output.splitlines():
        name, *values = line.split("|")
        assert name and name not in rows, line
        rows[name] = values
    return rows


def main():
    assert set(modules("arm64")) == {"properties", "packages"}
    rows = modules("x86_64")
    assert rows.pop("packages")[0].split() == ["libaotc", "aotc-prepare"]
    assert rows.pop("properties")[0].split() == [
        "ro.dalvik.vm.native.bridge=libaotc.so", "ro.dalvik.vm.isa.arm64=x86_64"]
    assert rows.pop("aotc-prepare")[:2] == ["EXECUTABLES", "prebuilt/bin/aotc-prepare"]
    bridge = rows.pop("libaotc")
    assert bridge[:2] == ["SHARED_LIBRARIES", "prebuilt/libaotc.so"]
    assert sorted(bridge[3].split()) == sorted(rows)
    guest = ROOT / "prebuilt/guest"
    excluded = set((guest / "system_libraries.txt").read_text(encoding="utf-8").splitlines())
    excluded.add("libnative_bridge_vdso.so")
    expected = {p.name for p in (guest / "lib64/arm64").glob("*.so")} - excluded
    assert expected and len(expected) == len(rows)
    for name in expected:
        assert rows["aotc_ng_guest_" + name] == [
            "ETC", "prebuilt/guest/lib64/arm64/" + name, "/system/lib64/aotc/guest/" + name, ""]
    print(f"Verified product selection, host modules and {len(expected)} guest destinations")


if __name__ == "__main__":
    main()
