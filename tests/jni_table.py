"""Compare every JNI 1.6 function slot and return register against jni.h."""
from pathlib import Path
import re
import sys

SOURCE = Path(__file__).resolve().parents[1] / "engine/src/android/bridge/jni.c"


def header_slots(header):
    # Android's NDK and the desktop JDK use slightly different struct names.
    body = re.sub(r"//[^\n]*|/\*.*?\*/", "", header, flags=re.S)
    body = re.search(r"struct\s+_?JNINativeInterface_?\s*\{([^}]*)\}", body, re.S)
    if not body:
        raise ValueError("missing JNI native table")
    for index, declaration in enumerate(body[1].split(";")):
        if index < 4:
            if not re.search(rf"\breserved{index}\b", declaration):
                raise ValueError(f"expected reserved slot {index}")
            yield ("reserved", "V", "0")
            continue
        fn = re.fullmatch(r"\s*(.*?)\s*\(\s*(?:JNICALL\s*)?\*\s*(\w+)\s*\)\s*\((.*)\)\s*",
                          declaration, re.S)
        if not fn:
            raise ValueError(f"unexpected JNI slot {index}: {declaration}")
        kind = {"void": "V", "jfloat": "F", "jdouble": "D"}.get(fn[1], "I")
        yield fn[2], kind, str(int(bool(re.search(r"\.\.\.|\bva_list\b", fn[3]))))
        if fn[2] == "GetObjectRefType":
            return  # Newer versions may append additional methods.


def check(header, source):
    body = source.split("functions[JNI_FUNCTIONS] = {", 1)[1].split("};", 1)[0]
    rows = re.findall(r'\{"(\w+)", \w+\}, /\* ([IVFD]) ([01]) \*/', body)
    expected = list(header_slots(header))
    if len(rows) != 233 or len(expected) != 233 or not re.search(r"JNI_FUNCTIONS\s*=\s*233\b", SOURCE.read_text(encoding="utf-8")):
        raise ValueError(f"expected 233 JNI slots, got bridge {len(rows)}, header {len(expected)}")
    for index, (actual, declared) in enumerate(zip(rows, expected)):
        if actual != declared:
            raise ValueError(f"JNI slot {index}: {actual} != {declared}")


if __name__ == "__main__":
    check(Path(sys.argv[1]).read_text(encoding="utf-8"), Path(sys.argv[2]).read_text(encoding="utf-8"))
    print("PASS: all 233 JNI 1.6 slots, return classes and variadic flags")
