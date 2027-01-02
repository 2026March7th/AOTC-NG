"""Render a known PDF in the pinned reader on a disposable 720 x 1280 AVD."""
import hashlib
import json
from pathlib import Path
import re
import sys
import time
import xml.etree.ElementTree as ET

PACKAGE = "com.jujie.xbreader"
VERSION = "5.13.0"
SENDER = "am start -W -n 'org.aotc.document/.Source$Open'"
CLOUD = "云端重排会将您的文件上传至服务器处理，重排完成后自动删除"


def fixture():
    """Three full-page, independently identifiable test pages. No external resources."""
    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Count 3 /Kids [4 0 R 6 0 R 8 0 R] >>",
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
    ]
    for i, color in enumerate(("0.8 0.1 0.2", "0.1 0.65 0.3", "0.1 0.3 0.85"), 1):
        stream = (f"{color} rg 0 0 360 550 re f\n"
                  f"1 1 1 rg BT /F1 23 Tf 34 430 Td (AOTC-NG / PAGE {i}) Tj ET\n"
                  f"BT /F1 80 Tf 155 230 Td ({i}) Tj ET\n"
                  f"1 1 1 rg 35 65 {70 * i} 18 re f\n").encode("ascii")
        objects.append((f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 360 550] "
                        f"/Resources << /Font << /F1 3 0 R >> >> /Contents {3 + 2*i} 0 R >>").encode("ascii"))
        objects.append(f"<< /Length {len(stream)} >>\nstream\n".encode("ascii") + stream + b"endstream")
    pdf = bytearray(b"%PDF-1.4\n")
    offsets = []
    for n, data in enumerate(objects, 1):
        offsets.append(len(pdf))
        pdf.extend(f"{n} 0 obj\n".encode("ascii") + data + b"\nendobj\n")
    start = len(pdf)
    pdf.extend(f"xref\n0 {len(objects)+1}\n0000000000 65535 f \n".encode("ascii"))
    for offset in offsets:
        pdf.extend(f"{offset:010} 00000 n \n".encode("ascii"))
    pdf.extend((f"trailer\n<< /Size {len(objects)+1} /Root 1 0 R >>\n"
                f"startxref\n{start}\n%%EOF\n").encode("ascii"))
    return bytes(pdf)


def import_limited(xml):
    """A device quota dialog and the cloud prompt both have a Cancel button."""
    try:
        nodes = ET.fromstring(xml).iter("node")
    except ET.ParseError:
        return False
    return any(node.get("package") == PACKAGE and node.get("resource-id") == "android:id/message"
               and node.get("visible-to-user") != "false"
               and re.match(r"该设备历史上共导入[0-9]+本PDF书籍。非会员用户最多只能导入[0-9]+本PDF书籍",
                            node.get("text", "")) for node in nodes)


def control(xml, label, resource):
    """Match exactly one enabled action owned by this APK, never a suggested coordinate."""
    try:
        nodes = list(ET.fromstring(xml).iter("node"))
    except ET.ParseError:
        return None
    if label == "取消" and not any(n.get("package") == PACKAGE and n.get("text") == CLOUD
                                and n.get("resource-id") == PACKAGE + ":id/iwq5"
                                and n.get("visible-to-user") != "false" for n in nodes):
        return None
    matches = [n for n in nodes if n.get("package") == PACKAGE and n.get("text") == label
               and n.get("resource-id") == resource and n.get("enabled") == "true"
               and n.get("visible-to-user") != "false" and n.get("password") != "true"
               and n.get("checkable") != "true"]
    if resource == PACKAGE + ":id/izeni7":
        titles = [n.get("text") for n in nodes if n.get("package") == PACKAGE
                  and n.get("resource-id") == PACKAGE + ":id/imd7"]
        if titles != ["aotc-pages"]:
            return None
    # The shelf title is a read-only marker. The crop menu item delegates
    # clicks to its parent. Only actual buttons must be directly clickable.
    if len(matches) != 1 or (label in ("", "取消") and matches[0].get("clickable") != "true"):
        return None
    bounds = re.fullmatch(r"\[(\d+),(\d+)\]\[(\d+),(\d+)\]", matches[0].get("bounds", ""))
    if bounds:
        x, y, right, bottom = map(int, bounds.groups())
        if 0 <= x < right <= 720 and 0 <= y < bottom <= 1280:
            return (x + right) // 2, (y + bottom) // 2
    return None


PAGES = {
    1: "22587324eb4c3b579ee3d99d4e737451db36ed63bb1f3650f2b0b42058551af1",
    2: "09cd5126f1553ed95d900809221f9d05b8ffcf1f2556b02d7a60fe2466559855",
    3: "a49d96b420931404cd0aeaade6888c1b83ffe741c9c1972eee5c3ddf2375d48a",
}


# Same first page with automatic crop guides at 174 instead of 88. Keep
# exact hashes for both complete crops, including the guides. Never mask
# out the corresponding columns or accept this capture on another page.
FIRST_WIDE_GUIDES = "0e0affee5110f0217dbc9ae44a6bc2033579ac7ec6e0058ed69d43f8d0e46ee9"


def matches_page(digest, number):
    return digest == PAGES[number] or (number == 1 and digest == FIRST_WIDE_GUIDES)


# Pinned original-page previews. Exclude system UI and the controls below the PDF.
def page_hash(path):
    from PIL import Image

    with Image.open(path) as frame:
        if frame.size != (720, 1280):
            return None
        page = frame.convert("RGB").crop((158, 130, 562, 748))
        return hashlib.sha256(page.tobytes()).hexdigest()


STEPS = (("first", 1), ("second", 2), ("third", 3), ("previous", 2), ("resume", 2), ("next", 3))


def exercise(row, folder):
    from drive import app_pids, foreground, profiles, sh, shot
    from yingyongbao import dump_ui

    if row["package"] != PACKAGE or row["version"] != VERSION or row["mode"] not in ("aotc", "ndk"):
        return
    record = row["document"] = {"pages": [], "fixture": hashlib.sha256(fixture()).hexdigest()}
    pids = row.get("pids", [])

    def window():
        return sh("dumpsys window | grep -m1 mCurrentFocus=")

    def focused(popup=False):
        owner = " u0 PopupWindow:" if popup else " " + PACKAGE + "/"
        return len(pids) == 1 and foreground(PACKAGE) and owner in window() and app_pids(PACKAGE) == pids

    def hierarchy(name):
        xml = dump_ui(sh)
        (folder / (name + ".xml")).write_text(xml, encoding="utf-8")
        return xml

    def tap(name, label, resource):
        target = control(hierarchy(name), label, resource)
        return target and focused(label == "切边设置") and not sh("input tap %d %d" % target)

    if not row.get("resumed") or not row.get("same_process") or not focused():
        return "startup"
    pid = record["pid"] = pids[0]
    if row["mode"] == "aotc":
        before = profiles(PACKAGE, pids).get(pid)
        if not before:
            return "profile"
        record["before"] = before["aot"] + before["jit"]
    else:
        # Record the actual loaded bridge, without assuming access to AOTC counters.
        maps = sh("awk '$6 ~ /libndk_translation[.]so$/ {print $6}' /proc/" + pid + "/maps | sort -u")
        (folder / "stock-maps.txt").write_text(maps, encoding="utf-8")
    if "Status: ok" not in sh(SENDER, seconds=24):
        return "sender"
    time.sleep(4)
    dialog = hierarchy("import")
    if import_limited(dialog):
        return "import-limit"
    cancel = control(dialog, "取消", "android:id/button2")
    if not cancel or not focused() or sh("input tap %d %d" % cancel):
        return "cloud-prompt"
    time.sleep(2)
    if not tap("shelf", "", PACKAGE + ":id/izeni7"):
        return "shelf"
    time.sleep(1)
    if not tap("menu", "切边设置", "android:id/title"):
        return "menu"
    time.sleep(4)
    for step, expected in STEPS:
        if step == "resume":
            if not focused() or sh("input keyevent KEYCODE_HOME"):
                return "home"
            time.sleep(2)
            focus = window()
            if (not re.search(r"mCurrentFocus=Window\{[^}]+ [\w.]+/", focus)
                    or " " + PACKAGE + "/" in focus or foreground(PACKAGE) or app_pids(PACKAGE) != pids):
                return "background"
            record["background"] = True
            result = sh("am start -W -a android.intent.action.MAIN -c android.intent.category.LAUNCHER "
                        "-f 0x10200000 -n com.jujie.xbreader/c0.e8.z3", seconds=24)
            if "Status: ok" not in result:
                return "launch"
            time.sleep(2)
        elif step != "first":
            button = "igpc5" if step == "previous" else "itofp6"
            if not tap("before-" + step, "", PACKAGE + ":id/" + button):
                return step + "-control"
            time.sleep(2)
        path = folder / (step + "-page.png")
        for sample in range(3):
            shot(path)
            if not focused():
                return step + "-focus"
            if matches_page(page_hash(path), expected):
                break
            if sample < 2:
                path.rename(folder / f"{step}-pending-{sample}.png")
                time.sleep(2)
        else:
            return step + "-page"
        record["pages"].append(expected)
    if not focused() or sh("input keyevent KEYCODE_BACK"):
        return "exit"
    time.sleep(1)
    if not control(hierarchy("return"), "aotc-pages", PACKAGE + ":id/imd7") or not focused():
        return "return"
    return "complete"


def verify(folder, digest):
    """Recompute success after the driver collected crash logs and the final profile."""
    from daily_matrix import manifest, matrix
    from report import profile_metrics

    api = (folder / "props.txt").read_text().splitlines()[1]
    row = json.loads((folder / "aotc/results.jsonl").read_text(encoding="utf-8"))
    if (row["package"], row["version"], row["mode"]) != (PACKAGE, VERSION, "aotc"):
        raise ValueError("unexpected document APK")
    row.update(api=api, shard=folder.name)
    profile_metrics(row)
    records = {("aotc", PACKAGE, api): row}
    result, = (r for r in matrix(folder.parent, records, manifest(True, PACKAGE), digest) if r["api"] == api)
    doc = row.get("document", {})
    if not (result["recovered"] and result.get("arm64_executed")):
        raise ValueError(f"document preview failed on {api}: {row['status']} / {row.get('document_status')}")
    verify_pages(folder / "aotc" / PACKAGE, row)
    current = row["profiles"][doc["pid"]]
    dispatched = current["aot"] + current["jit"] - doc["before"]
    if current.get("fault") or doc["before"] < 0 or dispatched <= 0:
        raise ValueError("no new ARM64 dispatch in the reader process")
    return dispatched


def verify_ndk(folder):
    """Verify a stock NDK Translation control independently of AOTC dispatches."""
    from fetch_qq import manifest

    row = json.loads((folder / "ndk/results.jsonl").read_text(encoding="utf-8"))
    app, = manifest(True, PACKAGE)
    digest = (folder / "stock.txt").read_text().strip()
    base = folder / "ndk" / PACKAGE
    if (not re.fullmatch(r"[a-f0-9]{64}\s+/system/lib64/libndk_translation\.so", digest)
            or (folder / "mount.txt").exists()
            or "/system/lib64/libndk_translation.so" not in (base / "stock-maps.txt").read_text().splitlines()):
        raise ValueError("missing stock bridge evidence")
    if ((row["package"], row["version"], row["mode"], row["abi"]) != (PACKAGE, VERSION, "ndk", "arm64-v8a")
            or f"{PACKAGE} {app['abis']} {app['sha256']}" not in (folder / "fetch.log").read_text().splitlines()):
        raise ValueError("unexpected stock APK")
    if (not all(row.get(k) is True for k in ("opened", "background", "resumed", "same_process"))
            or not all(row.get(k) is False for k in ("crash", "anr"))
            or row["status"] not in ("tap-only", "feature-observed", "no-control")):
        raise ValueError("stock reader failed to recover cleanly")
    verify_pages(base, row)
    return digest.split()[0]


def verify_pages(base, row):
    doc = row.get("document", {})
    if not (row.get("document_status") == "complete" and doc.get("background") is True
            and doc.get("fixture") == hashlib.sha256(fixture()).hexdigest()
            and doc.get("pages") == [number for _, number in STEPS]):
        raise ValueError(f"document preview failed: {row['status']} / {row.get('document_status')}")
    for step, expected in STEPS:
        if not matches_page(page_hash(base / (step + "-page.png")), expected):
            raise ValueError("page mismatch: " + step)
    # Older captures only recorded the live title check. When the hierarchy
    # is present, replay must also confirm the return to the same shelf.
    shelf = base / "return.xml"
    if row["mode"] == "ndk" and not shelf.is_file():
        raise ValueError("missing stock bookshelf")
    if shelf.exists() and not control(shelf.read_text(encoding="utf-8"), "aotc-pages", PACKAGE + ":id/imd7"):
        raise ValueError("bookshelf title mismatch")


if __name__ == "__main__":
    if sys.argv[1] == "--verify-ndk":
        print("Verified stock PDF preview:", verify_ndk(Path(sys.argv[2])))
    elif sys.argv[1] == "--verify":
        print("ARM64 dispatches during preview test:", verify(Path(sys.argv[2]), sys.argv[3]))
    else:
        Path(sys.argv[1]).write_bytes(fixture())
