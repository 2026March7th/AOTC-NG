"""Drive original APKs inside a clean test AVD. Report failures as data."""
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from PIL import Image, ImageChops

SAFE = re.compile(r"settings?|options|preference|about|how to|tutorial|skip|close|dismiss|"
                  r"not now|next|got it|start|start game|begin|get started|new game|easy|play|practice|search|"
                  r"menu|more options|library|playlist|help|privacy policy|隐私政策|设置|跳过|稍后|"
                  r"navigation drawer|open navigation drawer|open navigation menu|open menu|more|info|statistics|"
                  r"history|favorites|albums|artists|songs|tracks|folders|new puzzle|browse|recent|offline|timer|clock|"
                  r"all|explore|discover|local|list|calendar|categories|bookmarks|sort|filters?|view|show more|"
                  r"themes?|appearance|display|choose language|languages?|examples?|demo|details|next page|"
                  r"navigation menu|open drawer|skip intro|skip tutorial|skip for now|use offline|offline mode|"
                  r"gallery view|playlists|my books|new note|new project|new list|collections|new document|"
                  r"help & feedback|what['’]s new|FAQ|stopwatch|pomodoro|map view|weekly|monthly|week|year|"
                  r"continue without an account|learn more|instructions|how to play|select level|levels|"
                  r"notes tech splash screen\. tap the screen to continue", re.I)


def adb(*args, seconds=12, binary=False):
    try:
        p = subprocess.run(["adb", *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=seconds)
    except subprocess.TimeoutExpired:
        return b"" if binary else "TIMEOUT"
    if p.returncode:
        return b"" if binary else "ADB failed (%d) %s" % (p.returncode, p.stdout.decode(errors="replace").strip())
    return p.stdout if binary else p.stdout.decode(errors="replace").strip()


def sh(command, **kw):
    return adb("shell", command, **kw)


def shot(path):
    for attempt in range(2):
        data = adb("exec-out", "screencap", "-p", binary=True)
        if data.startswith(b"\x89PNG"):
            break
        if not attempt:
            time.sleep(0.5)
    else:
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


# Prefer a feature of the pinned package. Only non-destructive guest actions.
ACTIONS = {
    "com.avizitrx.sunrise.signal": "Tuesday, December 1, 2026",
    "com.bluesound.bluesoundplayer": "Settings Tab 4 of 4",
    "com.guozhigq.pilipala": "热门",
    "com.skj.money.swield.expense.tracker.foss": "Continue",
    "io.github.RealEarthling.epoch": "Technical Tab 2 of 4",
    "io.gitlab.carsten_scholtes.parti": "1",
    "net.retiolus.exhale": "Health Tab 2 of 3",
    "com.brouken.player": "Rotate",
    "com.byarchitect.linkstow": "Advanced",
    "com.om1cael.hidroly": "lb, oz",
    "de.hbch.traewelling": "Information",
    "io.github.alunoadsnoite.focusfeed": "Histórico Guia 2 de 3",
    "io.github.micw.openphotoframe": "No photos found Tap center of screen to open settings",
    "io.github.originalrecipe1.unfurlit": "Open history",
    "org.pinpoint": "Open the navigation drawer",
    "pro.kwiatek.tune_tangler": "Show menu",
    "com.aradia.audiobook": "Fantasy & Sci-Fi",
    "com.chrbayer.mathe_trainer": "All results",
    "com.fitforge.fitforge": "Exercises Tab 2 of 7",
    "com.github.handewo.neon": "Font color",
    "com.gpa.calculator.gpa_calculator": "MBA",
    "com.jherkenhoff.qalculate": "7",
    "com.legbehindneck.wudict": "LATER",
    "com.sidhant.goose": "SKINS",
    "com.sidhant.runny": "TAP TO PLAY",
    "com.tracker.momentum": "Planned Tab 2 of 3",
    "com.vicolo.chrono": "View Settings",
    "com.wuxialearn.wuxialearn": "No",
    "com.zaifears.locreminder": "miles",
    "de.monocles.translator": "English",
    "de.radiozeit.freiesradio.fdroid": "Let’s start",
    "de.tnmgl.ntodotxt": "Next page",
    "futuristicgoo.emotic": "sad",
    "io.github.Prestgg.oxu": "French",
    "io.gitlab.libre_librivox_listener": "Library Tab 3 of 3",
    "org.eu.mumulhl.ciyue": "Word Book Tab 3 of 4",
    "org.moire.opensudoku": "OK",
    "tech.brianrayburn.csv_editor": "Create New CSV",
    "com.zhihu.daily.android": "仅浏览",
    "org.daai.netcheck": "点击同意",
    "cn.etouch.ecalendar": "同意",
    "cn.kuwo.player": "同意！开始听歌",
    "cn.ledongli.ldl": "同意",
    "cn.missevan": "同意",
    "cn.wps.moffice_eng": "Agree",
    "cn.wps.yun": "同意",
    "cn.xiaochuankeji.tieba": "同意",
    "com.alicloud.databox": "同意",
    "com.anjuke.android.app": "同意并继续",
    "com.autonavi.minimap": "Agree and continue",
    "com.baidu.haokan": "同意并继续",
    "com.baidu.homework": "同意并使用",
    "com.baidu.input": "同意并继续",
    "com.baidu.searchbox": "同意",
    "com.baidu.searchbox.lite": "同意",
    "com.baidu.netdisk": "同意",
    "com.baidu.newapp": "同意",
    "com.baidu.searchcraft": "同意并继续",
    "com.baidu.xin.aiqicha": "同意并继续",
    "com.baidu.tieba": "同意并继续",
    "com.baidu.video": "同意并继续",
    "com.baidu.wenku": "同意并继续",
    "com.baidu.BaiduMap": "同意",
    "com.newskyer.draw": "Agree",
    "com.youdao.dict": "同意并进入",
    "com.youdao.translator": "同意",
    "com.yozo.office": "同意",
    "com.zivn.cloudbrush3": "同意",
    "com.zy.flt_yishang": "同意并继续",
    "tv.danmaku.bilibilihd": "同意并继续",
    "com.vgjump.jump": "同意",
    "com.wondertek.paper": "同意",
    "com.wuba.zhuanzhuan": "同意",
    "com.ximalaya.ting.android": "同意",
    "com.xt.retouch": "同意",
    "com.xs.fm": "同意",
    "com.tencent.zebra": "agree",
    "com.tencent.karaoke": "同意",
    "com.tencent.mtt": "同意并继续",
    "com.tencent.qqlive": "同意并继续",
    "com.tencent.qqmusic": "同意",
    "com.tencent.qqmusicpad": "同意",
    "com.smzdm.client.android": "同意并继续",
    "com.sohu.sohuvideo": "同意隐私协议",
    "com.shuqi.controller": "同意并继续",
    "com.skyplatanus.crucio": "同意",
    "com.qq.qcloud": "Agree",
    "com.quark.browser": "同意并继续",
    "com.sankuai.movie": "同意",
    "com.nowcasting.activity": "同意",
    "com.qq.ac.android": "同意",
    "com.netease.yanxuan": "同意",
    "com.netease.edu.ucmooc": "同意",
    "com.mt.mtxx.mtxx": "Agree",
    "com.microsoft.office.onenote": "I Agree",
    "com.meitu.wink": "Agree",
    "com.lemon.faceu": "同意",
    "com.luna.music": "同意",
    "com.lemon.lv": "同意",
    "com.kuaikan.comic": "同意",
    "com.jujie.xbreader": "同意",
    "com.kkeji.news.client": "同意",
    "com.jim.qrcode": "同意",
    "com.jdd.motorfans": "同意",
    "com.jd.iots": "同意并继续",
    "com.jd.app.reader": "同意并进入",
    "com.henzanapp.miaomiaozhe": "同意并使用",
    "com.huodao.hdphone": "同意",
    "com.eusoft.frhelper": "同意并进入",
    "com.fenbi.android.gaozhong": "同意并开始使用",
    "com.fenbi.android.servant": "同意并继续",
    "com.firebear.androil": "同意并继续",
    "com.funinput.digit": "同意",
    "com.dragon.read": "同意并继续",
    "com.didapinche.booking": "同意",
    "com.douban.book.reader": "同意",
    "com.baidu.youavideo": "同意",
    "com.bilibili.comic": "同意",
    "com.cainiao.wireless": "同意",
    "com.campmobile.snowcamera": "Agree and start",
    "com.chaozh.iReaderFree": "同意并继续",
}

# Fixed 720 x 1280 test display. These controls are drawn without UI nodes.
CANVAS = {
    "com.sidhant.arrowescape": ("Play", 360, 630),
    "com.sidhant.einsteinriddle": ("Play", 360, 690),
    "com.sidhant.huespill": ("Start Game", 360, 586),
    "com.sidhant.colorbook": ("Choose drawing", 185, 670),
    "com.mv.qtlab": ("Pause simulation", 350, 947),
    "com.arcom.life_rpg": ("Daily tasks", 180, 902),
}


def labels(pkg, folder, name):
    xml = sh("uiautomator dump /sdcard/ui.xml >/dev/null && cat /sdcard/ui.xml", seconds=6)
    try:
        tree = ET.fromstring(xml)
    except ET.ParseError:
        return []
    nodes = []
    for node in tree.iter("node"):
        if node.get("package") != pkg or node.get("enabled") != "true":
            continue
        label = (node.get("text") or node.get("content-desc") or "").strip()
        bounds = re.findall(r"-?\d+", node.get("bounds", ""))
        if not label or len(label) > 65 or len(bounds) != 4:
            continue
        x, y, xx, yy = map(int, bounds)
        if 0 <= x < xx <= 1920 and 0 <= y < yy <= 1920:
            nodes.append((label, (x+xx)//2, (y+yy)//2))
    (folder / name).write_text(json.dumps(nodes, ensure_ascii=False))
    return nodes


def target(pkg, folder):
    # Accessibility labels for a single tab may contain an embedded newline.
    nodes = [(" ".join(label.split()), x, y) for label, x, y in labels(pkg, folder, "labels.json")]
    specific = ACTIONS.get(pkg)
    for node in nodes:
        if node[0] == specific:
            return node
    choices = [n for n in nodes if SAFE.fullmatch(n[0])]
    return min(choices, key=lambda n: n[0].lower() not in {"play", "new game", "start", "start game"}, default=None)


def policy_link(screen, prompt):
    # Android 11 and 14 wrap the policy text differently. Identify the blue
    # penultimate line, staying above Accept and below the user agreement.
    positions = {label: y for label, _, y in prompt}
    accept = positions.get("Accept", 0)
    if "Welcome to bilibili" not in positions or not 690 <= accept <= 780:
        return None
    for y in (581, 602):
        if y > accept - 90:
            continue
        blue = []
        for x in range(355, 545):
            red, _, value = screen.getpixel((x, y))[:3]
            if value > red + 40:
                blue.append(x)
        if len(blue) >= 12:
            return ("Guest Mode Privacy Policy", blue[len(blue) // 2], y)
    return None


def foreground(pkg):
    top = sh("dumpsys activity activities | grep -E 'mResumedActivity|topResumedActivity' | head -1")
    return (" " + pkg + "/") in top


def app_pids(pkg):
    # ADB returns text on error. Matching two identical timeouts must never
    # authorize a tap or count as the same live process after Home.
    pids = sh("pidof " + pkg).split()
    if not all(re.fullmatch(r"[1-9][0-9]{0,8}", p) for p in pids):
        return []
    return pids


def is_qq_run():
    return os.getenv("AOTC_QQ") == "1" or os.getenv("AOTC_QQ_OFFLINE") == "1"


def launch(component, folder, tag):
    intent = ("-a android.intent.action.MAIN -c android.intent.category.LAUNCHER -f 0x10200000 "
              if is_qq_run() else "")
    output = sh("am start -W " + intent + "-n " + component, seconds=24)
    (folder / (tag + ".txt")).write_text(output)
    match = re.search(r"TotalTime:\s+(\d+)", output)
    return int(match[1]) if match and "Status: ok" in output else None


LEVEL_GAMES = {"com.sidhant." + suffix for suffix in (
    "arrowescape", "binarypuzzle", "blockblast", "blocksort", "bubbleshooter", "colorgram", "colorstack",
    "einsteinriddle", "findwords", "flow", "huesort", "huespill", "learnmath", "match3", "matrixpuzzle",
    "nonogram", "oneline", "pipes", "queens", "shikaku", "slitherlink", "tents", "triplematch")}


def puzzle_move(pkg, folder, nodes):
    # The pinned board is 4 x 4. Only act on the game screen after checking
    # its layout and the first empty cell. Check the cell and the move count.
    if not (any(label == "Undo" and abs(y - 1070) < 10 for label, _, y in nodes)
            and any(label == "Moves" and abs(x - 205) < 10 for label, x, _ in nodes)):
        return None
    def cell(items):
        return {label for label, x, y in items if abs(x - 111) < 12 and abs(y - 397) < 12}
    if cell(nodes) or not foreground(pkg) or sh("input tap 111 397"):
        return None
    time.sleep(0.5)
    moved = labels(pkg, folder, "move.json")
    if not moved or not foreground(pkg):
        return None
    shot(folder / "move.png")
    return "0" in cell(moved) and any(label == "1" and abs(x - 205) < 10 and abs(y - 218) < 10
                                      for label, x, y in moved)


def exercise(row, folder, restart=False):
    pkg = row["package"]
    apk = Path(ABI) / (pkg + ".apk")
    if not apk.exists():
        return "unavailable"
    if not restart:
        install = adb("install", "--no-incremental", "--abi", ABI, str(apk), seconds=110)
        if "Success" not in install:
            row["error"] = install[-180:]
            return "install"
    abi = sh("dumpsys package " + pkg + " | grep primaryCpuAbi=")
    if "primaryCpuAbi=" + ABI not in abi.split():
        row["error"] = abi[:120]
        return "wrong-abi"
    row["abi"] = ABI
    if MODE == "aotc" and os.getenv("AOTC_PREPARE") == "1" and not restart:
        from prepare import prepare
        row["prepare"] = prepare(sh, pkg)
        print("preparation", pkg, row["prepare"]["status"], flush=True)
    if MODE == "aotc" and os.getenv("AOTC_PROFILE") == "1" and not restart:
        if not re.fullmatch(r"[a-zA-Z0-9_]+(?:\.[a-zA-Z0-9_]+)+", pkg):
            raise ValueError("invalid package")
        # Create just an empty marker, never a cache owned by the shell.
        marker = f"/data/user/0/{pkg}/code_cache/.aotc-profile"
        library = os.getenv("AOTC_TRACE_LIBRARY", "")
        if library and not re.fullmatch(r"lib[A-Za-z0-9_.+-]{1,88}\.so", library):
            raise ValueError("invalid trace library")
        err = sh(f"mkdir -p {marker}" + (f"/trace-{library}" if library else ""))
        if err:
            row["profile_error"] = err[:180]
    component = sh("cmd package resolve-activity --brief -a android.intent.action.MAIN "
                   "-c android.intent.category.LAUNCHER " + pkg + " | tail -1")
    if not re.fullmatch(re.escape(pkg) + r"/[a-zA-Z0-9_.$]+", component):
        return "no-launcher"
    component = "'" + component + "'"
    adb("logcat", "-b", "main", "-b", "system", "-b", "crash", "-c")
    row["since"] = sh("date '+%m-%d %H:%M:%S.%3N'")
    tag = "restart" if restart else "cold"
    elapsed = row[tag + "_ms"] = launch(component, folder, tag)
    time.sleep(4 if pkg in ("com.xs.fm", "tv.danmaku.bili") else 2)
    if is_qq_run() and not foreground(pkg) and app_pids(pkg):
        # Some launchers request Android permissions before the first
        # activity becomes interactive. Only dismiss a system deny button.
        import yingyongbao
        if yingyongbao.deny_optional_prompt(sh):
            row["denied_permission"] = True
            time.sleep(1)
    if not foreground(pkg):
        return "launch"
    row["opened"] = True
    pid = row["pids"] = app_pids(pkg)
    if not pid:
        return "missing-pid"
    if not elapsed:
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
    maps = sh("grep -E '(/lib/(arm64|x86_64)/|/lib[a-zA-Z0-9_.-]+[.]so|/recompiled[.]so)' /proc/" +
              pid[0] + "/maps | awk '{print $6}' | sort -u | head -240")
    (folder / "libraries.txt").write_text(maps)
    row["mapped"] = bool(re.search(r"/lib/(arm64|x86_64)/|/recompiled\.so", maps))
    if is_qq_run():
        import yingyongbao
        return yingyongbao.exercise(row, folder, component, pid)
    choice = target(pkg, folder)
    if not choice and not elapsed and not (folder / "labels.json").exists() and foreground(pkg):
        choice = target(pkg, folder)
    if not foreground(pkg) or app_pids(pkg) != pid:
        return "lost-focus"
    if pkg in ("com.filestech.notes_tech", "dev.encgallery", "com.baidu.video"):
        # The secure window disallows screenshots. Test its accessible splash
        # or consent control only and report this separately from visual checks.
        splash = choice and (choice[0].lower().startswith("notes tech splash") or choice[0] == "Next")
        if choice and (pkg == "com.baidu.video" or splash):
            row["tap"] = choice
            row["tapped"] = not sh("input tap %d %d" % tuple(choice[1:]), seconds=9)
            time.sleep(2)
            row["same_process"] = bool(row["pids"]) and pid == sh("pidof " + pkg).split()
            if pkg == "com.baidu.video":
                nodes = labels(pkg, folder, "after.json")
                old = {n[0] for n in json.loads((folder / "labels.json").read_text())}
                new = {n[0] for n in nodes}
                row["new_labels"] = len(new - old)
                row["removed_labels"] = len(old - new)
        return "no-screenshot"
    idle = shot(folder / "idle.png")
    # A Flutter activity may have displayed only a uniform launch surface.
    if not choice and max(idle.histogram()) > idle.width * idle.height * 0.99:
        time.sleep(4)
        if not foreground(pkg):
            return "lost-focus"
        choice = target(pkg, folder)
        idle = shot(folder / "idle.png")
    time.sleep(0.6)
    before = shot(folder / "before.png")
    if pkg == "tv.danmaku.bili" and choice is None:
        # Guest-mode prompt in the pinned English build. Its policy hyperlink
        # has no separate accessibility node. Verify the colors and never tap
        # the pink confirmation button. Screenshot uses physical coordinates.
        with Image.open(folder / "before.png") as screen:
            if screen.size == (720, 1280) and (folder / "labels.json").exists():
                prompt = json.loads((folder / "labels.json").read_text())
                choice = policy_link(screen, prompt)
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
    if not choice and before.size == (720, 1100) and max(before.histogram()) < 0.97 * before.width * before.height:
        choice = CANVAS.get(pkg)
        if choice:
            row["canvas"] = True
    if not foreground(pkg) or app_pids(pkg) != pid:
        return "lost-focus"
    if pkg == "io.github.pastthepixels.freepaint":
        # A tap creates an empty path in this version. Draw an actual stroke.
        row["tap"] = ("draw", 220, 440, 490, 710)
        response = sh("input swipe 220 440 490 710 360", seconds=9)
    elif not choice:
        # Avoid blind taps on unknown prompts, permission dialogs or consent.
        # A scroll is a separate category and never counts as a button click.
        row["tap"] = ("scroll", 335, 610, 335, 295)
        response = sh("input swipe 335 610 335 295 350", seconds=9)
    else:
        row["tap"] = choice
        response = sh("input tap %d %d" % tuple(choice[1:]), seconds=9)
        if pkg == "com.jherkenhoff.qalculate" and choice[0] == "7" and not response:
            keys = {n[0]: n[1:] for n in json.loads((folder / "labels.json").read_text())}
            if all(k in keys for k in ("+", "8", "=")) and foreground(pkg):
                for key in ("+", "8", "="):
                    response = sh("input tap %d %d" % tuple(keys[key]), seconds=9)
                    if response:
                        break
                if not response:
                    row["tap"] = ("7+8=", *choice[1:])
    if response:
        row["error"] = response[:150]
        return "input"
    row["tapped"] = True
    time.sleep(12 if pkg == "cn.kuwo.player" else (8 if pkg in ("tv.danmaku.bili", "com.baidu.newapp", "com.baidu.searchcraft") else 2))
    after = shot(folder / "after.png")
    row["idle_delta"] = changed_pixels(idle, before)
    row["tap_delta"] = changed_pixels(before, after)
    row["changed"] = row["tap_delta"] > max(0.002, row["idle_delta"] * 1.5)
    row["same_process"] = bool(row["pids"]) and pid == sh("pidof " + pkg).split()
    if not row["same_process"] or not foreground(pkg):
        return "left-app"
    if MODE == "aotc":
        nodes = labels(pkg, folder, "after.json")
        new = {n[0] for n in nodes}
        old_path = folder / "labels.json"
        old = {n[0] for n in json.loads(old_path.read_text())} if old_path.exists() else set()
        if old_path.exists() and (folder / "after.json").exists():
            row["new_labels"] = len(new - old)
            row["removed_labels"] = len(old - new)
        if row["tap"][0] == "7+8=" and old and new:
            row["assertion"] = "15" in new - old
        if pkg in LEVEL_GAMES and choice and new:
            # Several start menus already show the current level number.
            # Require the Start/Play control to disappear as well.
            screen = {" ".join(label.lower().split()) for label in new}
            row["assertion"] = ("level 1" in screen and choice[0].lower() not in screen
                                and row["changed"])
            if pkg == "com.sidhant.binarypuzzle" and row["assertion"] and before.size == (720, 1100):
                row["move"] = puzzle_move(pkg, folder, nodes)
        if not foreground(pkg) or pid != sh("pidof " + pkg).split():
            return "left-app"
        if choice and row["changed"] and pkg != "io.github.pastthepixels.freepaint":
            row["back_sent"] = not sh("input keyevent BACK", seconds=8)
            time.sleep(1)
            if foreground(pkg) and pid == sh("pidof " + pkg).split():
                returned = shot(folder / "back.png")
                row["back_delta"] = changed_pixels(before, returned)
                row["restored"] = (row["back_delta"] <= max(0.005, row["idle_delta"] * 1.5)
                                   and row["back_delta"] * 2 < row["tap_delta"])
    if row["paired"]:
        sh("am force-stop " + pkg)
        row["restart_ms"] = launch(component, folder, "restart")
        time.sleep(1)
        if not foreground(pkg):
            return "restart"
    return "observed" if row["changed"] else "unchanged"


def translation_metrics(log):
    # Each count is cumulative within its process. The HLE bootstrap is not
    # proof that the application loaded a guest library.
    latest = {}
    for line in log.splitlines():
        match = re.match(r"\S+\s+\S+\s+(\d+)\s+.*\[AOT\] ready=(\d+) roots=(\d+) "
                         r"entries=(\d+) builds=(\d+) hits=(\d+) ms=([\d.]+)", line)
        if not match:
            continue
        pid, ready, roots, entries, builds, hits, ms = match.groups()
        row = latest.setdefault(pid, dict(builds=0, hits=0, ready=0, roots=0, entries=0, ms=0))
        row.update(builds=int(builds), hits=int(hits))
        for key, value in (("ready", ready), ("roots", roots), ("entries", entries)):
            row[key] += int(value)
        row["ms"] += float(ms)
    return latest


def reported_fills(log):
    """A lower bound. The bridge samples later totals to avoid log spam."""
    last = {}
    for pid, count in re.findall(r"^\S+\s+\S+\s+(\d+)\s+.*\[JIT\] fills=(\d+)\b", log, re.MULTILINE):
        last[pid] = max(last.get(pid, 0), int(count))
    return sum(last.values())


EVENT = re.compile(
    r"Displayed |aotc-(diag|jni|fatal|debug|guest)|Fatal signal|F DEBUG|ANR in |AndroidRuntime|"
    r"UnsatisfiedLinkError|linker :|cannot locate symbol|dlopen failed|NativeBridge|chromium|"
    r"[Cc]ronet|[Ff]atal error|panicked at|RustStdoutStderr|Input dispatching timed out|"
    r"am_anr|am_crash|ActivityManager: (Reason:|PID:|Start proc |Process .* has died)")


def event_log(log):
    """Keep all matching lines, including the middle of a noisy startup."""
    return "\n".join(line for line in log.splitlines() if EVENT.search(line))


PROFILE_V2 = struct.Struct("<20Q96s8Q" + "48s" * 8)
PROFILE_V3 = struct.Struct(PROFILE_V2.format + "Q")
PROFILE = struct.Struct(PROFILE_V3.format + "5Q")
PROFILE_LAYOUTS = {2: PROFILE_V2, 3: PROFILE_V3, 4: PROFILE}


def decode_profile(data, pid):
    layout = PROFILE_LAYOUTS.get(int.from_bytes(data[:8], "little"))
    if layout is None or len(data) != layout.size:
        return None
    version, owner, *v = layout.unpack(data)
    if owner != int(pid):
        return None
    result = dict(zip(("aot", "jit", "fills", "builds", "hits", "build_ns",
                       "load_ns", "recover_ns", "wait_ns"), v))
    if version == 4:
        result.update(zip(("dynamic_calls", "dynamic_builds", "dynamic_links", "dynamic_changes", "dynamic_ns"),
                          v[36:]))
    if v[9] == 2:
        fault = dict(zip(("host", "address", "guest", "host_entry", "guest_entry",
                          "elf_base", "recovered", "lr"), v[10:]))
        fault["library"] = v[18].partition(b"\0")[0].decode("utf8", errors="replace")
        fault["imports"] = [[name.partition(b"\0")[0].decode("utf8", errors="replace"), lr]
                            for lr, name in zip(v[19:27], v[27:]) if name[0]]
        if version >= 3 and v[35]:
            fault["source_pc"] = v[35]
        result["fault"] = fault
    return result


def profiles(pkg, pids):
    traces = {}
    if not re.fullmatch(r"[a-zA-Z0-9_]+(?:\.[a-zA-Z0-9_]+)+", pkg):
        return traces
    for pid in sorted(pids):
        if not re.fullmatch(r"[1-9][0-9]{0,8}", pid):
            continue
        path = f"/data/user/0/{pkg}/code_cache/android-aot/aotc-profile-{pid}.bin"
        data = adb("exec-out", f"test -f {path} && test ! -L {path} && head -c {PROFILE.size + 1} {path}",
                   binary=True, seconds=4)
        trace = decode_profile(data, pid)
        if trace:
            traces[pid] = trace
    return traces


def process_ids(log, name, launched):
    """Android 17 can include a parent PID between the crashing PID and TID."""
    pids = set(launched)
    pids.update(re.findall(r"Start proc (\d+):" + name, log))
    pids.update(re.findall(r"\bpid: (\d+), (?:ppid: \d+, )?tid: \d+,[^\n]*?>>> " + name, log))
    pids.update(re.findall(r"^\S+\s+\S+\s+(\d+)\s+\d+\s+I aotc-diag: \[INIT\] "
                           r"[^\n]*private_dir=/data/(?:user/\d+|data)/" + name, log, re.MULTILINE))
    return pids


def anr_main_threads(dump, pkg, pids, workers=False):
    """Keep the app's main stack from this launch, never a previous AVD app."""
    stacks = []
    for process in re.split(r"(?m)(?=^----- pid \d+ at )", dump):
        match = re.match(r"----- pid (\d+) at ", process)
        if not match or match[1] not in pids:
            continue
        cmd = re.search(r"(?m)^Cmd line: ([^\n]+)", process)
        if not cmd or cmd[1].strip().partition(":")[0] != pkg:
            continue
        process = re.split(r"(?m)^----- end ", process, maxsplit=1)[0]
        for stack in re.finditer(r'(?ms)^"([^"\n]+)" [^\n]*\n.*?(?=\n\n|^"|^-----|\Z)', process):
            # A native dump can use the process name instead of "main".
            # Match the kernel TID in the thread heading or ART metadata,
            # never the Java tid or a number printed in a frame.
            tid = re.search(r'(?m)^(?:"[^"\n]+"[ \t]+|[ \t]*\|[ \t]+)sysTid=(\d+)(?=\s|$)', stack[0])
            leader = tid[1] == match[1] if tid else stack[1] == "main"
            if leader != workers:
                stacks.append("\n".join((process.splitlines()[0], cmd[0], stack[0].rstrip())))
    return "\n\n".join(stacks)


def run(pkg, version, paired, attempt=0, repeats=0):
    out = OUT.parent / f"restart-{attempt}" / MODE if attempt else OUT
    folder = out / pkg
    folder.mkdir(parents=True, exist_ok=True)
    row = dict(package=pkg, version=version, mode=MODE, paired=paired)
    try:
        row["status"] = exercise(row, folder, restart=bool(attempt))
        if (MODE, os.getenv("AOTC_DOCUMENT")) in (("aotc", "1"), ("ndk", "ndk")):
            import pdf_probe
            row["document_status"] = pdf_probe.exercise(row, folder)
            if row["document_status"] == "startup":
                row["startup_focus"] = sh("dumpsys window | grep -m1 mCurrentFocus=")[:180]
                row["startup_pids"] = app_pids(pkg)
                if len(row["startup_pids"]) > 1:
                    import yingyongbao
                    row["activity_owners"] = sorted(yingyongbao.activity_owners(sh, pkg))
                    row["startup_parents"] = [sh("grep '^PPid:' /proc/" + p + "/status")[:48]
                                              for p in row["startup_pids"][:8]]
    except Exception as exc:
        row.update(status="driver-error", error=str(exc)[:180])
    if "since" in row:
        log = adb("logcat", "-b", "main", "-b", "system", "-b", "crash", "-t", row.pop("since"),
                  "-v", "threadtime", seconds=18)
        name = re.escape(pkg) + r"(?=[:/,\s]|$)"
        pids = process_ids(log, name, row.pop("pids", []))
        owned = "\n".join(line for line in log.splitlines()
                          if (m := re.match(r"\S+\s+\S+\s+(\d+)\s+", line)) and m[1] in pids)
        displayed = re.search(r"Displayed (?:\w+ )?" + re.escape(pkg) +
                              r"/[^ ]+.*?\+(?:(\d+)s)?(\d+)ms", log)
        if displayed:
            row["display_ms"] = int(displayed[1] or 0) * 1000 + int(displayed[2])
        (folder / "events.txt").write_text(event_log(log), encoding="utf-8")
        row["translation"] = translation_metrics(owned)
        if MODE == "aotc":
            if os.getenv("AOTC_PROFILE") == "1":
                row["profiles"] = profiles(pkg, pids)
            row["reported_jit_fills"] = reported_fills(owned)
            row["host_helper"] = "[HOST] OK " in owned
        row["missing"] = sorted(set(re.findall(r"\[missing\] (\S+)", owned)))
        row["failures"] = [line[:360] for line in owned.splitlines()
                           if "aotc-fatal" in line or "[LOAD] FAIL" in line][:20]
        row["aot_ready"] = sum(map(int, re.findall(r"\[AOT\] ready=(\d+)", owned)))
        row["loaded"] = "[LOAD] OK " in owned or any(
            "[LOAD] OK " in line and pkg in line for line in log.splitlines())
        row["anr"] = bool(re.search(r"ANR in " + name, log))
        row["crash"] = bool(re.search(r"aotc-fatal|FATAL EXCEPTION|Fatal signal \d+", owned)
                            or re.search(r"(?:>>> |AndroidRuntime: Process: )" + name, log))
        if not log or log == "TIMEOUT" or log.startswith("ADB failed"):
            row["status"] = "missing-log"
        elif row["anr"]:
            row["status"] = "anr"
            dump = sh("dumpsys activity lastanr-traces", seconds=12)
            trace = anr_main_threads(dump, pkg, pids)
            workers = anr_main_threads(dump, pkg, pids, workers=True)
            if workers:
                (folder / "anr-workers.txt").write_text(workers + "\n", encoding="utf-8")
            row["anr_main_stack"] = bool(trace)
            if trace:
                (folder / "anr-main.txt").write_text(trace + "\n", encoding="utf-8")
        elif row["crash"]:
            row["status"] = "crash-log"
    again = bool(row.get("abi")) and attempt < repeats and row.get("document_status") != "import-limit"
    if row["status"] != "unavailable":
        sh("am force-stop " + pkg)
        if not again:
            adb("uninstall", pkg, seconds=22)
    with (out / "results.jsonl").open("a") as log_file:
        print(json.dumps(row, ensure_ascii=False), file=log_file)
    print(MODE, pkg, row["status"], row.get("restart_ms" if attempt else "cold_ms"), flush=True)
    return again


if __name__ == "__main__":
    MODE = sys.argv[1]
    ABI = "x86_64" if MODE == "native" else "arm64-v8a"
    OUT = Path("evidence") / MODE
    OUT.mkdir(parents=True, exist_ok=True)
    for line in Path("selection.tsv").read_text().splitlines():
        package, version, native = line.split("\t")
        if MODE != "native" or native == "True":
            repeats = int(os.environ.get("AOTC_QQ_RESTARTS", "0")) if is_qq_run() else 0
            if not 0 <= repeats <= 2:
                raise ValueError("AOTC_QQ_RESTARTS must be 0, 1 or 2")
            for attempt in range(repeats + 1):
                if not run(package, version, native == "True", attempt, repeats):
                    break
