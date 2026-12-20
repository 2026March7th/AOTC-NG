"""Generate typed C calls from the target NDK's JNI 1.6 function table."""
import json
from pathlib import Path
import re
import subprocess
import sys

CUSTOM = {"GetJavaVM": "jni_get_java_vm", "RegisterNatives": "jni_register_natives"}


def declarations(clang, header):
    ast = json.loads(subprocess.check_output([
        clang, "-x", "c", "-fsyntax-only", "-Xclang", "-ast-dump=json", str(header)
    ]))
    for node in ast["inner"]:
        if (node["kind"] == "RecordDecl" and node.get("completeDefinition")
                and node.get("name", "").strip("_") == "JNINativeInterface"):
            fields = [field for field in node["inner"] if field["kind"] == "FieldDecl"]
            if len(fields) >= 233 and fields[232]["name"] == "GetObjectRefType":
                return fields[:233]
    raise ValueError("expected the Android JNI 1.6 native table")


def wrapper(name, prototype):
    match = re.fullmatch(r"(.+?)\s*\(\*\)\((.*)\)", prototype)
    if not match:
        raise ValueError(f"unexpected prototype for {name}: {prototype}")
    result, raw = match.groups()
    args = [part.strip() for part in raw.split(",")]
    if args[0].replace(" ", "") != "JNIEnv*":
        raise ValueError(f"expected JNIEnv in {name}: {prototype}")
    kind = {"jfloat": "F", "jdouble": "D", "void": "V"}.get(result, "I")
    if args[-1] == "..." or name.endswith("MethodV") or name == "NewObjectV":
        return "jni_variadic", kind, []
    if name in CUSTOM:
        return CUSTOM[name], kind, []
    function = "jni_fixed_" + name
    lines = [f"static void {function}(CPU* c, void* data) {{", "    (void)data;",
             "    JNIEnv* env = host_env(X(0));"]
    values = ["env"]
    reg, fp = 1, 0
    for arg in args[1:]:
        if arg in {"jfloat", "jdouble"}:
            lines.append(f"    {arg} v{fp};")
            lines.append(f"    memcpy(&v{fp}, &c->v[{fp}], sizeof v{fp});")
            values.append(f"v{fp}")
            fp += 1
        else:
            if not re.fullmatch(r"(?:const )?\w+(?:\s*\**)", arg):
                raise ValueError(f"unsupported JNI parameter {arg}")
            values.append(f"({arg})(uintptr_t)X({reg})")
            reg += 1
    if reg > 8 or fp > 8:
        raise ValueError(f"stack arguments required in {name}")
    call = f"(*env)->{name}({', '.join(values)})"
    if kind == "V":
        lines.append(f"    {call};")
    elif kind in ("F", "D"):
        lines.extend([f"    {result} value = {call};",
                      "    memset(&c->v[0], 0, sizeof c->v[0]);",
                      "    memcpy(&c->v[0], &value, sizeof value);"])
    else:
        lines.append(f"    X(0) = (uint64_t)(uintptr_t){call};")
    return function, kind, lines + ["}"]


def generate(fields):
    output = ["/* Generated from the installed NDK jni.h. */"]
    table = []
    for index, field in enumerate(fields):
        name = field["name"]
        if index < 4:
            if name != f"reserved{index}":
                raise ValueError("unexpected reserved JNI slot")
            table.append('    {"reserved", NULL}, /* V 0 */')
            continue
        handler, kind, lines = wrapper(name, field["type"]["qualType"])
        output.extend(lines)
        variable = int(handler == "jni_variadic")
        if variable:
            partner = name.removesuffix("V") + "A"
            if fields[index + (1 if name.endswith("V") else 2)]["name"] != partner:
                raise ValueError(f"missing jvalue-array partner for {name}")
        table.append(f'    {{"{name}", {handler}}}, /* {kind} {variable} */')
    output += ["static const JniFunction functions[JNI_FUNCTIONS] = {", *table, "};"]
    return "\n".join(output) + "\n"


if __name__ == "__main__":
    compiler, header, destination = sys.argv[1:]
    Path(destination).write_text(generate(declarations(compiler, header)), encoding="utf-8")
