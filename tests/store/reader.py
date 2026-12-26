"""KOReader navigation regression on a fresh, offline, disposable AVD only."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import time

from PIL import Image
from drive import foreground, profiles, sh, shot

PKG = "org.koreader.launcher"
APK = "89cecbe06eacd2ff7d91e37152d6beeb52809f2ca38060b6515ed8b00d152412"
OUT = Path("evidence/reader")
OPEN_DOCUMENT = ("am start -a android.intent.action.VIEW -d file:///sdcard/Download/chapter.txt "
                 f"-t text/plain -n {PKG}/.MainActivity")
QUICKSTART = "21bc624b618b8596bacad3af2f59d564d1b066f9df9ad112dd9cf1c84e3d05a7"
# Body digests from the original 15-page fixture on both pinned images.
PAGES = {
    "first": "174348023227e6a8c5119a7b486b22837bd01fe098b55f6270236a87fc77e25e",
    "second": "395fb2fdcf5c97aa113690ddb6c42a84e8d90e4ba1a30d6664e37507eba0042a",
    "third": "329467c5911715d54270652ab506d369d1b70088026f6da25e12da6a86a16740",
    "menu": "bc95f9c6e82d0ef26e56ac981986fd19cba88ed0e46a2d397a1fd2915250bd08",
}


def fingerprint(frame, menu=False):
    if frame.size != (1080, 1740) or frame.mode != "L":
        raise ValueError("unexpected reader viewport")
    # The menu has a second, internal clock and battery indicator. Check the
    # toolbar, options, exposed page and bottom panel around that rectangle.
    boxes = ((0, 0, 1080, 936), (0, 936, 760, 1005), (0, 1005, 1080, 1740)) if menu else (
        (45, 140, 1035, 1570),)
    return hashlib.sha256(b"".join(frame.crop(box).tobytes() for box in boxes)).hexdigest()


def checked(command):
    result = sh(command, seconds=30)
    if result.startswith(("ADB failed", "TIMEOUT", "Error:", "Exception")):
        raise RuntimeError(result[:200])
    return result


def install():
    if (not Path("/.dockerenv").exists() or checked("getprop ro.kernel.qemu") != "1"
            or "package:" + PKG in checked("pm list packages " + PKG).splitlines()):
        raise RuntimeError("requires a fresh container AVD")
    if hashlib.sha256(Path("reader.apk").read_bytes()).hexdigest() != APK:
        raise ValueError("unexpected reader build")
    OUT.mkdir(parents=True)
    doc = OUT / "chapter.txt"
    doc.write_text("".join(f"{i:03d}  From the hill we could see a silver river, a small bridge "
                           "and a row of pines.\n" for i in range(1, 241)))
    checked("wm size 1080x1920")
    checked("wm density 420")
    subprocess.run(["adb", "push", str(doc), "/sdcard/Download/chapter.txt"], check=True, timeout=30)
    subprocess.run(["adb", "install", "--no-incremental", "--abi", "arm64-v8a", "reader.apk"],
                   check=True, timeout=60)
    if "primaryCpuAbi=arm64-v8a" not in checked("dumpsys package " + PKG):
        raise ValueError("reader ABI")
    checked(f"appops set --uid {PKG} MANAGE_EXTERNAL_STORAGE allow")
    checked(f"mkdir -p /data/user/0/{PKG}/code_cache/.aotc-profile")
    checked("logcat -c")


def document_after_guide(first, current):
    if first != QUICKSTART:
        return first
    # v2026.07.1 may consume the original VIEW intent on first launch.
    # Preserve the guide, resend exactly once, and require the same PID.
    current()
    (OUT / "first.png").rename(OUT / "quickstart.png")
    checked(OPEN_DOCUMENT)
    for _ in range(8):
        time.sleep(2)
        current()
        first = fingerprint(shot(OUT / "first.png"))
        if first == PAGES["first"]:
            return first
    raise RuntimeError("reader did not open chapter.txt after the quickstart guide")


def navigate(require_guide=False):
    launcher = (f"am start -a android.intent.action.MAIN -c android.intent.category.LAUNCHER "
                f"-f 0x10200000 -n {PKG}/.MainActivity")
    checked(launcher if require_guide else OPEN_DOCUMENT)
    time.sleep(3)
    pid = checked("pidof " + PKG)
    if not pid.isdigit():
        raise RuntimeError("reader did not start")

    def current():
        if checked("pidof " + PKG) != pid or not foreground(PKG):
            raise RuntimeError("reader changed process or left foreground")
        focus = checked("dumpsys window | grep -m1 'mCurrentFocus='")
        if " " + PKG + "/" not in focus or "CrashReport" in focus:
            raise RuntimeError("unexpected foreground window")

    def step(label, x, y):
        current()
        checked(f"input tap {x} {y}")
        time.sleep(3)
        current()
        img = shot(OUT / f"{label}.png")
        return fingerprint(img, menu=label == "menu")

    time.sleep(57)
    shot(OUT / "startup.png")
    # A system-owned, first-run immersive-mode tutorial covers the document.
    # Match the full "Viewing full screen" panel, including its Got it button.
    with Image.open(OUT / "startup.png") as startup:
        panel = hashlib.sha256(startup.crop((15, 50, 1050, 582)).tobytes()).hexdigest()
    if (panel == "faa6ca30fd5cafe3832976ff0cc4fb66f82fd2a01ec0fd564ddea2d6b1b665a2"
            and foreground(PKG) and checked("pidof " + PKG) == pid):
        checked("input tap 925 501")
        time.sleep(2)
    try:
        pages = {}
        for label, x, y in (("first", 535, 900), ("second", 946, 905), ("third", 946, 905),
                            ("back2", 110, 900), ("back1", 110, 900), ("menu", 540, 135)):
            pages[label] = step(label, x, y)
            if label == "first":
                if require_guide and pages[label] != QUICKSTART:
                    raise RuntimeError("expected the pinned first-run guide")
                pages[label] = document_after_guide(pages[label], current)
            print(label, pages[label][:16], flush=True)
        (OUT / "pages.json").write_text(json.dumps(pages, indent=2))
        if pages != dict(PAGES, back1=PAGES["first"], back2=PAGES["second"]):
            raise RuntimeError("expected pages 1-2-3-2-1 and the verified menu")
        checked("input keyevent KEYCODE_HOME")
        time.sleep(3)
        if foreground(PKG):
            raise RuntimeError("reader did not background")
        checked(launcher)
        time.sleep(4)
        current()
        resumed = shot(OUT / "resume.png")
        if fingerprint(resumed, menu=True) == PAGES["menu"]:
            if step("close-menu", 540, 1280) != PAGES["first"]:
                raise RuntimeError("could not dismiss the menu after resume")
        elif fingerprint(resumed) != PAGES["first"]:
            raise RuntimeError("reader resumed on an unexpected screen")
        if step("resumed-next", 946, 905) != PAGES["second"]:
            raise RuntimeError("page turn failed after resume")
        log = checked("logcat -d")
        if re.search(r"ANR in " + re.escape(PKG) + r"|aotc-fatal:|Fatal signal \d+|FATAL EXCEPTION:", log):
            raise RuntimeError("review crash or ANR evidence")
    finally:
        traces = profiles(PKG, {pid})
        (OUT / "trace.json").write_text(json.dumps(traces, indent=2))
    if not sum(t["aot"] for t in traces.values()):
        raise RuntimeError("missing AOT dispatch evidence")


if __name__ == "__main__":
    install()
    try:
        navigate(require_guide=os.environ.get("AOTC_READER_GUIDE") == "1")
    finally:
        (OUT / "logcat.txt").write_text(sh("logcat -d", seconds=30))
        (OUT / "exit.txt").write_text(sh("dumpsys activity exit-info " + PKG))
