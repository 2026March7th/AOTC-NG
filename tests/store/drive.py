"""Drive original APKs inside a clean, offline test AVD. Report failures as data."""
import json
from pathlib import Path
import re
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from PIL import Image, ImageChops

MODE = sys.argv[1]
ABI = "x86_64" if MODE == "native" else "arm64-v8a"
OUT = Path("evidence") / MODE
OUT.mkdir(parents=True, exist_ok=True)
SAFE = re.compile(r"settings?|options|preference|about|how to|tutorial|skip|close|dismiss|"
                  r"not now|next|got it|start|start game|begin|get started|new game|easy|play|practice|search|"
                  r"menu|more options|library|playlist|help|privacy policy|隐私政策|设置|跳过|稍后|"
                  r"navigation drawer|open navigation drawer|open menu|more|info|statistics|"
                  r"history|favorites|albums|artists|songs|tracks|folders|new puzzle|"
                  r"continue without an account|learn more|instructions|how to play|select level|levels|"
                  r"notes tech splash screen\. tap the screen to continue", re.I)


def adb(*args, seconds=12, binary=False):
    try:
        p = subprocess.run(["adb", *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=seconds)
    except subprocess.TimeoutExpired:
        return b"" if binary else "TIMEOUT"
    return p.stdout if binary else p.stdout.decode(errors="replace").strip()


def sh(command, **kw):
    return adb("shell", command, **kw)


def shot(path):
    data = adb("exec-out", "screencap", "-p", binary=True)
    if not data.startswith(b"\x89PNG"):
        raise RuntimeError("screencap")
    path.write_bytes(data)
    with Image.open(path) as image:
        # Exclude the clock and system navigation bar.
        return image.convert("L").crop((0, 80, image.width, image.height - 100))


def changed_pixels(first, second):
    if first.size != second.size:
        return 1.0
    counts = ImageChops.difference(first, second).histogram()
    return round(sum(counts[12:]) / sum(counts), 5)


def target(pkg, folder):
    xml = sh("uiautomator dump /sdcard/ui.xml >/dev/null && cat /sdcard/ui.xml", seconds=6)
    try:
        tree = ET.fromstring(xml)
    except ET.ParseError:
        return None
    nodes = []
    for node in tree.iter("node"):
        if node.get("package") != pkg or node.get("enabled") != "true":
            continue
        label = (node.get("text") or node.get("content-desc") or "").strip()
        bounds = re.findall(r"\d+", node.get("bounds", ""))
        if not label or len(label) > 65 or len(bounds) != 4:
            continue
        x, y, xx, yy = map(int, bounds)
        if 0 <= x < xx <= 1920 and 0 <= y < yy <= 1920:
            nodes.append((label, (x+xx)//2, (y+yy)//2))
    (folder / "labels.json").write_text(json.dumps(nodes, ensure_ascii=False))
    choices = [n for n in nodes if SAFE.fullmatch(n[0])]
    return min(choices, key=lambda n: n[0].lower() not in {"play", "new game", "start", "start game"}, default=None)


def foreground(pkg):
    top = sh("dumpsys activity activities | grep mResumedActivity | head -1")
    return (" " + pkg + "/") in top


def launch(component, folder, tag):
    output = sh("am start -W -n " + component, seconds=24)
    (folder / (tag + ".txt")).write_text(output)
    match = re.search(r"TotalTime:\s+(\d+)", output)
    return int(match[1]) if match and "Status: ok" in output else None


def exercise(row, folder):
    pkg = row["package"]
    apk = Path(ABI) / (pkg + ".apk")
    if not apk.exists():
        return "unavailable"
    install = adb("install", "--abi", ABI, str(apk), seconds=65)
    if "Success" not in install:
        row["error"] = install[-180:]
        return "install"
    abi = sh("dumpsys package " + pkg + " | grep primaryCpuAbi=")
    if "primaryCpuAbi=" + ABI not in abi.split():
        row["error"] = abi[:120]
        return "wrong-abi"
    row["abi"] = ABI
    component = sh("cmd package resolve-activity --brief -a android.intent.action.MAIN "
                   "-c android.intent.category.LAUNCHER " + pkg + " | tail -1")
    if not re.fullmatch(re.escape(pkg) + r"/[a-zA-Z0-9_.$]+", component):
        return "no-launcher"
    component = "'" + component + "'"
    adb("logcat", "-b", "main", "-b", "system", "-b", "crash", "-c")
    row["since"] = sh("date '+%m-%d %H:%M:%S.%3N'")
    row["cold_ms"] = launch(component, folder, "cold")
    time.sleep(4 if pkg in ("com.xs.fm", "tv.danmaku.bili") else 2)
    if not foreground(pkg):
        return "launch"
    row["opened"] = True
    pid = sh("pidof " + pkg).split()
    row["pids"] = [p for p in pid if p.isdigit()]
    if not row["cold_ms"]:
        # Android 11's am start -W may stop waiting at ten seconds. Preserve
        # that timeout, then give the app another chance to draw before input.
        deadline = time.monotonic() + 24
        while time.monotonic() < deadline:
            frames = adb("logcat", "-b", "system", "-t", row["since"], "-s", "ActivityTaskManager:I")
            if "Displayed " + pkg + "/" in frames:
                time.sleep(1)
                break
            if not foreground(pkg):
                return "lost-focus"
            time.sleep(2)
        if not foreground(pkg):
            return "lost-focus"
    if pid and pid[0].isdigit():
        maps = sh("grep -E '(/lib/(arm64|x86_64)/|/lib[a-zA-Z0-9_.-]+.so|/recompiled.so)' /proc/" +
                  pid[0] + "/maps | awk '{print $6}' | sort -u | head -240")
        (folder / "libraries.txt").write_text(maps)
        row["mapped"] = bool(re.search(r"/lib/(arm64|x86_64)/|/recompiled\.so", maps))
    choice = target(pkg, folder)
    if not choice and not row["cold_ms"] and not (folder / "labels.json").exists() and foreground(pkg):
        choice = target(pkg, folder)
    if not foreground(pkg):
        return "lost-focus"
    if pkg in ("com.filestech.notes_tech", "dev.encgallery"):
        # The secure window disallows screenshots. Test its accessible
        # splash control only and report this separately from visual checks.
        if choice and (choice[0].lower().startswith("notes tech splash") or choice[0] == "Next"):
            row["tap"] = choice
            row["tapped"] = not sh("input tap %d %d" % tuple(choice[1:]), seconds=9)
            time.sleep(2)
            row["same_process"] = bool(pid) and pid == sh("pidof " + pkg).split()
        return "no-screenshot"
    idle = shot(folder / "idle.png")
    time.sleep(0.6)
    before = shot(folder / "before.png")
    if pkg == "tv.danmaku.bili" and choice is None:
        # Guest-mode prompt in the pinned English build. Its policy hyperlink
        # has no separate accessibility node. Verify the colors and never tap
        # the pink confirmation button. Screenshot uses physical coordinates.
        with Image.open(folder / "before.png") as screen:
            if screen.size == (720, 1280) and (folder / "labels.json").exists():
                labels = json.loads((folder / "labels.json").read_text())
                # Link text on the line above "Policy", well above consent.
                link = [x for x in range(350, 545)
                        if any(screen.getpixel((x, y))[2] > screen.getpixel((x, y))[0] + 40
                               for y in range(574, 589))]
                if link and any(n[0] == "Welcome to bilibili" for n in labels):
                    choice = ("Guest Mode Privacy Policy", link[len(link) // 2], 581)
            elif screen.size == (1080, 1920):
                red, green, blue = screen.getpixel((410, 1020))[:3]
                link = screen.getpixel((531, 900))
                if red > 225 and green < 150 and blue < 190 and link[2] > link[0] + 35:
                    size = sh("wm size")
                    (folder / "size.txt").write_text(size)
                    choice = (("Guest Mode Privacy Policy", 426, 601) if "720x1280" in size
                              else ("Guest Mode Privacy Policy", 639, 902))
        if choice is None:
            return "prompt-unrecognized"
    if choice is None:
        # A canvas may not expose any accessible children. Avoid the bottom
        # strip used for consent and destructive confirmation buttons.
        if pkg == "com.sidhant.arrowescape":
            choice = ("Play (canvas)", 360, 630)
        else:
            choice = ("canvas", 360, 430) if before.width < before.height else ("canvas", 640, 240)
    if pkg == "io.github.pastthepixels.freepaint" and choice[0] == "canvas":
        # A tap creates an empty path in this version. Draw an actual stroke.
        row["tap"] = ("draw", 220, 440, 490, 710)
        response = sh("input swipe 220 440 490 710 360", seconds=9)
    else:
        row["tap"] = choice
        response = sh("input tap %d %d" % tuple(choice[1:]), seconds=9)
    if response:
        row["error"] = response[:150]
        return "input"
    row["tapped"] = True
    time.sleep(8 if pkg == "tv.danmaku.bili" else 2)
    after = shot(folder / "after.png")
    row["idle_delta"] = changed_pixels(idle, before)
    row["tap_delta"] = changed_pixels(before, after)
    row["changed"] = row["tap_delta"] > max(0.002, row["idle_delta"] * 1.5)
    row["same_process"] = bool(pid) and pid == sh("pidof " + pkg).split()
    if not row["same_process"] or not foreground(pkg):
        return "left-app"
    if row["paired"]:
        sh("am force-stop " + pkg)
        row["restart_ms"] = launch(component, folder, "restart")
        time.sleep(1)
        if not foreground(pkg):
            return "restart"
    return "observed" if row["changed"] else "unchanged"


def run(pkg, version, paired):
    folder = OUT / pkg
    folder.mkdir(exist_ok=True)
    row = dict(package=pkg, version=version, mode=MODE, paired=paired)
    try:
        row["status"] = exercise(row, folder)
    except Exception as exc:
        row.update(status="driver-error", error=str(exc)[:180])
    if "since" in row:
        log = adb("logcat", "-b", "main", "-b", "system", "-b", "crash", "-t", row.pop("since"),
                  "-v", "threadtime", seconds=18)
        name = re.escape(pkg) + r"(?=[:/,\s]|$)"
        pids = set(row.pop("pids", []))
        pids.update(re.findall(r"Start proc (\d+):" + name, log))
        pids.update(re.findall(r"pid: (\d+), tid: .*?>>> " + name, log))
        owned = "\n".join(line for line in log.splitlines()
                          if (m := re.match(r"\S+\s+\S+\s+(\d+)\s+", line)) and m[1] in pids)
        displayed = re.search(r"Displayed (?:\w+ )?" + re.escape(pkg) +
                              r"/[^ ]+.*?\+(?:(\d+)s)?(\d+)ms", log)
        if displayed:
            row["display_ms"] = int(displayed[1] or 0) * 1000 + int(displayed[2])
        matches = [line[:600] for line in log.splitlines() if re.search(
            r"Displayed |aotc-(diag|jni|fatal|debug|guest)|Fatal signal|F DEBUG|ANR in |AndroidRuntime|UnsatisfiedLinkError|"
            r"linker :|cannot locate symbol|dlopen failed|NativeBridge", line)]
        (folder / "events.txt").write_text("\n".join(matches[:300]+matches[300:][-100:]))
        row["loaded"] = "[LOAD] OK " in owned or any(
            "[LOAD] OK " in line and pkg in line for line in log.splitlines())
        if not log or log == "TIMEOUT":
            row["status"] = "missing-log"
        elif ("ANR in " + pkg) in log:
            row["status"] = "anr"
        elif (re.search(r"aotc-fatal|FATAL EXCEPTION|Fatal signal \d+", owned)
              or re.search(r"(?:>>> |AndroidRuntime: Process: )" + name, log)):
            row["status"] = "crash-log"
    if row["status"] != "unavailable":
        sh("am force-stop " + pkg)
        adb("uninstall", pkg, seconds=22)
    with (OUT / "results.jsonl").open("a") as out:
        print(json.dumps(row, ensure_ascii=False), file=out)
    print(MODE, pkg, row["status"], row.get("cold_ms"), flush=True)


for line in Path("selection.tsv").read_text().splitlines():
    package, version, native = line.split("\t")
    if MODE != "native" or native == "True":
        run(package, version, native == "True")
