"""Explicitly enabled UI flow for the pinned YingYongBao corpus."""
import hashlib
import json
import os
import re
import time
import xml.etree.ElementTree as ET

import navigation

FEATURES = (
    "本地播放", "播放", "试听", "立即播放", "播放全部", "开始播放", "继续播放", "Play", "Play all",
    "本地音乐", "本地视频", "开始游戏", "练习", "单机模式", "离线模式",
    "本地", "影视", "综艺", "音乐", "视频", "精选", "排行榜", "文件", "文件夹", "书架", "书库", "阅读", "分类", "发现", "推荐", "搜索", "日历", "工具",
    "每日一句", "频道", "要闻", "热门", "榜单", "歌曲", "书城", "漫画", "首页", "本地文件", "我的音乐",
    "Toy model", "Purikura", "History", "Browse", "Offline", "Library", "Music", "Videos", "Explore",
    "文档", "最近", "历史记录", "我的", "设置", "关于", "Local", "Search", "Settings",
    "天气", "预报", "时刻表", "路线", "课程", "目录", "首页推荐", "精选推荐", "听书", "随便听听",
    "有声书", "有声小说", "免费专区", "歌单", "电台", "推荐视频", "短视频", "全部分类", "放映厅",
    "Home", "Discover", "Recommended", "Trending", "Radio", "Books", "Files", "Tools", "More",
)
GUEST = ("游客模式", "游客体验", "先逛逛", "暂不登录", "跳过", "稍后再说", "暂不开启", "我知道了",
         "以后再说", "暂不", "进入首页", "稍后", "直接进入", "进入应用", "跳过登录", "先体验", "游客访问", "基本功能模式", "Skip", "Not now", "Not Now", "Guest mode")
AGREE = ("同意并继续", "同意并使用", "同意并进入", "同意并开始使用", "同意并接受", "同意", "我同意",
         "接受并继续", "同意并开启", "同意隐私协议", "同意并体验", "同意并启动", "接受",
         "Agree", "I Agree", "Agree and continue", "Agree and Continue", "Accept")
POLICY = re.compile(r"隐私政策|隐私保护|隐私协议|隐私声明|个人信息保护|Privacy (?:Policy|Notice)|"
                    r"Personal Information Protection Policy", re.I)
RESTRICTED = re.compile(r"监护人|已满|满\d+周岁|已成年|未成年人声明|实名认证|自动续费|付款|付费订阅|"
                        r"同意并登录|绑定手机|家长同意|guardian|over 18|at least \d+|subscribe|payment", re.I)


def choose(xml, pkg, accepted, used):
    """Never infer consent from colour, a checkbox or a generic OK button."""
    nodes, labels, ambiguous = {}, [], set()
    try:
        tree = ET.fromstring(xml)
    except ET.ParseError:
        return None, []
    parents = {child: parent for parent in tree.iter("node") for child in parent}
    for node in tree.iter("node"):
        if node.get("package") != pkg:
            continue
        label = (node.get("text") or node.get("content-desc") or "").strip()
        if not label:
            continue
        labels.append(label)
        if (node.get("enabled") != "true" or node.get("checkable") == "true"
                or node.get("visible-to-user") == "false"):
            continue
        if node.get("clickable") != "true":
            # Only use a container with one labelled child, never a row
            # containing multiple choices or a check box.
            parent = parents.get(node)
            if (parent is None or len(parent) != 1 or parent.get("package") != pkg
                    or parent.get("enabled") != "true" or parent.get("clickable") != "true"
                    or parent.get("checkable") == "true" or parent.get("content-desc") not in (None, "", label)):
                continue
        match = re.fullmatch(r"\[(\d+),(\d+)\]\[(\d+),(\d+)\]", node.get("bounds", ""))
        if not match:
            continue
        x, y, right, bottom = map(int, match.groups())
        if x < right <= 720 and y < bottom <= 1280:
            point = ((x + right) // 2, (y + bottom) // 2)
            if label in nodes and nodes[label] != point:
                ambiguous.add(label)
            nodes[label] = point
    text = "\n".join(labels)
    policy = POLICY.search(text) and nodes.keys() & set(AGREE)
    for label in ambiguous:
        del nodes[label]
    if RESTRICTED.search(text):
        for label in ("不同意协议，进入基本功能模式", "不同意并进入基本功能模式", "仅使用基本功能", "进入基本功能模式"):
            if label in nodes and label not in used:
                return ("guest", label, *nodes[label]), labels
        return None, labels
    choices = [("guest", GUEST), ("feature", FEATURES)]
    if policy:
        choices = [] if accepted else [("privacy", AGREE)]
    for role, options in choices:
        for label in options:
            if label in nodes and label not in used:
                return (role, label, *nodes[label]), labels
    return None, labels


PERMISSION_FOCUS = re.compile(r" (com\.(?:google\.)?android\.permissioncontroller)/")


def dump_ui(sh, seconds=8):
    # Android can report a null root, exit zero and leave the previous XML
    # in place. Clear only the driver's scratch file before each observation.
    path = "/data/local/tmp/aotc-ui.xml"
    return sh(f": > {path} && uiautomator dump {path} >/dev/null && cat {path}", seconds=seconds)


def deny_optional_prompt(sh):
    """Dismiss only Android's own deny button in a disposable AVD."""
    focus = sh("dumpsys window | grep -m1 'mCurrentFocus='")
    owner = PERMISSION_FOCUS.search(focus)
    if not owner:
        return False
    package = owner[1]
    xml = dump_ui(sh)
    try:
        tree = ET.fromstring(xml)
    except ET.ParseError:
        return False
    # Google system images may keep the AOSP resource namespace.
    deny_ids = {package + ":id/permission_deny_button",
                "com.android.permissioncontroller:id/permission_deny_button"}
    for node in tree.iter("node"):
        if (node.get("package") != package or node.get("enabled") != "true" or
                node.get("resource-id") not in deny_ids):
            continue
        bounds = re.fullmatch(r"\[(\d+),(\d+)\]\[(\d+),(\d+)\]", node.get("bounds", ""))
        if bounds and sh("dumpsys window | grep -m1 'mCurrentFocus='") == focus:
            x, y, right, bottom = map(int, bounds.groups())
            if not (x < right <= 720 and y < bottom <= 1280):
                return False
            return not sh(f"input tap {(x + right) // 2} {(y + bottom) // 2}")
    return False


TRANSLATE = ("com.google.android.apps.translate", "10.47.83.1045337667.6-release")


def translation_control(xml, typed):
    """One English-to-Spanish query in a fresh, signed-out test profile."""
    try:
        tree = ET.fromstring(xml)
    except ET.ParseError:
        return None
    nodes = [node for node in tree.iter("node") if node.get("package") == TRANSLATE[0]
             and node.get("visible-to-user") != "false" and node.get("enabled") == "true"]
    def label(node):
        return (node.get("text") or node.get("content-desc") or "").strip()

    labels = {label(n) for n in nodes}
    if RESTRICTED.search("\n".join(labels)):
        return None
    if not typed and {"Cancel", "Sign In", "Back up your translation history"} <= labels:
        target, role = "Cancel", "dismiss"
    else:
        languages = [label(n) for n in nodes if label(n) in {"English", "Spanish"}]
        if languages != ["English", "Spanish"]:
            return None
        editors = [n for n in nodes if n.get("class") == "android.widget.EditText"]
        if len(editors) != 1 or editors[0].get("password") != "false":
            return None
        field = editors[0]
        if typed:
            if label(field) != "sunflower":
                return None
            if {"Can't translate", "Try again"} <= labels:
                target, role = "Try again", "retry"
            elif any(n.get("class") == "android.widget.TextView" and label(n).casefold() == "girasol"
                     for n in nodes):
                return "result"
            else:
                return None
        elif label(field) in {"", "Enter text", "Translate text"}:
            if field.get("focused") == "true":
                return "type"
            target, role = "Translate text", "feature"
        else:
            return None
    points = set()
    for node in nodes:
        if label(node) != target or node.get("checkable") == "true":
            continue
        bounds = re.fullmatch(r"\[(\d+),(\d+)\]\[(\d+),(\d+)\]", node.get("bounds", ""))
        if bounds:
            x, y, right, bottom = map(int, bounds.groups())
            if x < right <= 720 and y < bottom <= 1280:
                points.add(((x + right) // 2, (y + bottom) // 2))
    if len(points) == 1:
        return (role, target, *points.pop())
    return None


def playback_records(media, package, state):
    """Yield matching states from this package only.

    Some versions omit Session #N. A second package always ends a record.
    """
    records = re.split(r"(?m)^\s*Session #\d+|(?=^\s*package=)", media)
    for session in records:
        if re.search(r"(?m)^\s*package=" + re.escape(package) + r"(?=\s|$)", session):
            yield from re.finditer(r"state=PlaybackState \{state=(?:[A-Z_]+\()?" + str(state)
                                   + r"\b\)?(?P<fields>[^\n}]*)", session)


def media_state(media, package, state):
    return any(playback_records(media, package, state))


def media_position(media, package, state):
    # Ambiguous sessions, unknown positions (-1) and buffered positions
    # cannot establish that this player advanced.
    matches = list(playback_records(media, package, state))
    if len(matches) == 1:
        position = re.search(r",\s*position=(\d+)\b", matches[0]["fields"])
        if position:
            return int(position[1])
    return None


def is_playing(media, package):
    return media_state(media, package, 3)


def audio_active(audio, uid):
    return uid.isdigit() and any(
        re.search(r"\bu/pid:\s*" + uid + r"/\d+\b", line)
        and re.search(r"\bstate:\s*started\b", line, re.I)
        for line in audio.splitlines() if "piid:" in line
    )


def media_owner(media, package):
    """Keep global media keys and position samples on one Android session."""
    owners = re.findall(r"(?m)^\s*Media button session is (\S+)", media)
    if len(owners) == 1 and owners[0].startswith(package + "/"):
        return owners[0]
    return None


def check_player(sh, row, folder, pkg, current, initial):
    uid = sh(f"stat -c %u /data/user/0/{pkg}")
    owner = media_owner(initial, pkg)
    if not owner or not uid.isdigit():
        return
    start = media_position(initial, pkg, 3)
    # Initial buffering can outlast the first audio snapshot. Wait up to
    # three intervals, without estimating progress from time or speed.
    for i in range(3):
        time.sleep(5)
        session = sh("dumpsys media_session")
        if not current() or media_owner(session, pkg) != owner or not is_playing(session, pkg):
            return
        (folder / f"playing-{i}.txt").write_text(session)
        row["audio_active"] = audio_active(sh("dumpsys audio"), uid)
        now = media_position(session, pkg, 3)
        if row["audio_active"] and start is not None and now is not None and now > start:
            break
    # Use media keys only while the verified player owns the foreground.
    # Record incomplete steps rather than inferring success from a visible UI.
    for tag, key, before, after in (("paused", "PAUSE", 3, 2), ("played_again", "PLAY", 2, 3)):
        session = sh("dumpsys media_session")
        if (media_owner(session, pkg) != owner or not media_state(session, pkg, before)
                or not current()):
            return
        if sh("input keyevent KEYCODE_MEDIA_" + key):
            return
        time.sleep(2)
        session = sh("dumpsys media_session")
        (folder / f"{tag}.txt").write_text(session)
        row[tag] = media_owner(session, pkg) == owner and media_state(session, pkg, after)
        if not row[tag]:
            return
        if tag == "paused":
            end = media_position(session, pkg, after)
            if start is not None and end is not None and end >= start:
                row["media_progress_ms"] = end - start


def reader_control(frame, labels):
    """Optional overlays and a mini-player on the pinned 720x1280 image.

    UIAutomator can time out while a banner animates. Match the actual close
    glyph, the heading and Cancel, or the entire play glyph on a known tab.
    The frame from drive.shot excludes 80 pixels above and 100 below.
    """
    if frame.size != (720, 1100) or frame.mode != "L" or RESTRICTED.search("\n".join(labels)):
        return None

    def match(box, threshold, *expected):
        left, top, right, bottom = box
        pixels = frame.crop((left, top - 80, right, bottom - 80)).tobytes()
        mask = bytes(p < threshold for p in pixels)
        return hashlib.sha256(mask).hexdigest()[:24] in expected

    if ({"选择你感兴趣的内容类型", "我选好了"}.issubset(labels)
            and match((32, 186, 427, 235), 128, "2db70ff4eedd1b30a7fa87dd")
            and match((650, 180, 699, 227), 128, "486a13de999d8d77b8ff5d63")):
        return "dismiss", "关闭兴趣选择", 674, 202
    # A second layout moves the close glyph. Require its accessibility
    # label, the overlay title and the complete X mask at the new location.
    if (labels.count("Close") == 1 and "番茄畅听发来了一个红包" in labels
            and match((565, 279, 597, 311), 170, "362d9318ea9919053eb98a3d")):
        return "dismiss", "关闭红包弹窗", 581, 295
    if (match((580, 298, 628, 345), 100, "38d4e04f022ef8ab3bf88f59")
            and match((263, 692, 460, 742), 128, "2af926f397284c62d588e272")):
        return "dismiss", "关闭红包弹窗", 604, 321
    if (match((201, 858, 273, 908), 128, "a22d070d2048340ac261fe91")
            and match((263, 692, 460, 742), 128, "a7f2f3596a30426fb4ecee15")):
        return "dismiss", "取消推送通知", 237, 883
    if ({"音乐", "听书", "首页", "推荐"}.issubset(labels)
            and match((588, 909, 666, 981), 180, "d390f66f8aab46a60c984f60", "ed3fa4131dc9e37df94109b8")):
        return "feature", "播放", 625, 945
    # The alternative layout has no floating player. Match the selected
    # music tab and the known title before tapping a track, never its banner.
    if ({"音乐", "经典老歌", "热门演唱", "不见楼兰不见你"}.issubset(labels)
            and match((211, 140, 305, 207), 128, "3be6766702db84334ce45eaa")
            and match((134, 304, 385, 349), 128, "8195b0a2ab1c8bc4e6345765", "b23435245a6533bfdecf9b6d")):
        return "feature", "播放", 226, 326
    return None


def activity_owners(sh, pkg):
    text = sh("dumpsys activity activities | grep -F 'app=ProcessRecord{' | grep -F ':" + pkg + "/'")
    return set(re.findall(r"app=ProcessRecord\{[0-9a-f]+ ([1-9][0-9]*):" + re.escape(pkg) + r"/", text))


def same_process(sh, pkg, pid):
    """A fork can retain its parent's argv. Require the original activity owner."""
    current = sh("pidof " + pkg).split()
    if not pid or not all(re.fullmatch(r"[1-9][0-9]{0,8}", p) for p in current):
        return False
    if current == pid:
        return True
    if (len(pid) != 1 or pid[0] not in current or not 2 <= len(current) <= 8
            or len(set(current)) != len(current) or activity_owners(sh, pkg) != set(pid)):
        return False
    # Never ignore another app process or accept a replacement PID. Each
    # extra process must be a direct child of the activity's original PID.
    files = " ".join("/proc/" + p + "/status" for p in current if p != pid[0])
    parents = sh("awk '/^PPid:/ {print $2}' " + files).split()
    return parents == pid * (len(current) - 1) and sorted(sh("pidof " + pkg).split()) == sorted(current)


def resume_state(row, sh, foreground, pid, output):
    """Handle a late permission prompt without treating am start as a resume."""
    pkg = row["package"]
    row["resumed"] = False
    for attempt in range(2):
        row["same_process"] = bool(pid) and same_process(sh, pkg, pid)
        if not row["same_process"] or "Status: ok" not in output:
            return
        if foreground(pkg):
            row["same_process"] = same_process(sh, pkg, pid)
            row["resumed"] = row["same_process"]
            return
        if attempt or not deny_optional_prompt(sh):
            return
        row["denied_permission_on_resume"] = True
        time.sleep(1)


def return_after_tap(sh, foreground, pkg, pid, dismiss, privacy):
    """Wait through a bounded permission handoff, never a switch to another app."""
    attempts = 4 if privacy else 1
    for attempt in range(attempts + 1):
        if not pid or not same_process(sh, pkg, pid):
            return False
        focus = sh("dumpsys window | grep -m1 'mCurrentFocus='")
        if " " + pkg + "/" in focus:
            if foreground(pkg):
                return same_process(sh, pkg, pid)
        elif PERMISSION_FOCUS.search(focus):
            if attempt < attempts and dismiss():
                continue
        elif "mCurrentFocus=null" not in focus:
            return False
        if attempt < attempts:
            time.sleep(1)
    return False


def exercise(row, folder, component, pid):
    from drive import changed_pixels, foreground, sh, shot

    pkg = row["package"]
    dialogs = os.getenv("AOTC_QQ_DIALOGS") == "1"
    actions = row["actions"] = []

    def dismiss_permission():
        if not pid or not same_process(sh, pkg, pid) or not deny_optional_prompt(sh):
            return False
        row["denied_permission"] = True
        time.sleep(1)
        return True

    def has_focus():
        return bool(pid) and same_process(sh, pkg, pid) and foreground(pkg)

    reader = pkg == "com.xs.fm" and row.get("version") == "6.8.6.32"
    translate = (pkg, row.get("version")) == TRANSLATE
    identity = pkg, row.get("version")
    route = navigation.ROUTES.get(identity)
    # Video playback can keep the hierarchy busy beyond the normal timeout.
    # Still require two independently observed controls and a selected tab.
    ui_timeout = 14 if identity == navigation.BILIBILI else 8

    def selection(xml):
        choice, labels = choose(xml, pkg, not dialogs or row.get("privacy"), {a["label"] for a in actions})
        if not route or (choice and choice[0] != "feature"):
            return choice, labels
        text = "\n".join(labels)
        if RESTRICTED.search(text) or (POLICY.search(text) and set(AGREE).intersection(labels)):
            return None, labels
        return navigation.choose(xml, pkg, route, actions), labels

    if translate:
        row["translation_verified"] = False
    deferred = 0
    for step in range(15 if reader else 11 if route else 8):
        if dismiss_permission():
            continue
        xml = dump_ui(sh, ui_timeout)
        choice, labels = selection(xml)
        if not has_focus():
            # A permission request may arrive while uiautomator is waiting
            # for idle. Never tap coordinates from the now stale XML.
            if dismiss_permission():
                continue
            # A launcher handoff or a pending permission dialog can span
            # several dumps. Wait only in the original process, and always
            # take a new hierarchy before selecting any coordinates.
            if deferred < 3 and pid and same_process(sh, pkg, pid):
                window = sh("dumpsys window | grep -m1 'mCurrentFocus='")
                if ("mCurrentFocus=null" in window or " " + pkg + "/" in window
                        or PERMISSION_FOCUS.search(window)):
                    deferred += 1
                    time.sleep(1)
                    continue
            return "lost-focus"
        (folder / f"screen-{step}.json").write_text(json.dumps(labels, ensure_ascii=False))
        before = shot(folder / f"screen-{step}.png")
        if translate:
            choice = translation_control(xml, row.get("query_entered"))
            if choice == "result":
                row["translation_verified"] = True
                break
            if choice == "type":
                window = sh("dumpsys window | grep -m1 'mCurrentFocus='")
                if (" " + pkg + "/" not in window or not has_focus() or
                        not any(a["label"] == "Translate text" for a in actions)):
                    break
                if sh("input text sunflower"):
                    return "input-failed"
                row["query_entered"] = True
                time.sleep(4)
                continue
            if choice and choice[0] == "retry":
                row["translation_error"] = True
            if not choice or any(a["label"] == choice[1] for a in actions):
                time.sleep(2)
                continue
        if reader:
            dismiss = reader_control(before, labels)
            if dismiss:
                if any(a["label"] == dismiss[1] for a in actions):
                    break
                confirm = shot(folder / f"confirm-{step}.png")
                if reader_control(confirm, labels) != dismiss:
                    continue
                choice = dismiss
        if not choice:
            # The first usable hierarchy can arrive well after a splash page.
            loading = route and (not labels or navigation.loading(pkg, labels))
            if ((reader or loading) and step < 8) or (not labels and step < 5) or (step < 3 and
                    (step == 0 or (actions and actions[-1]["role"] == "privacy"))):
                time.sleep(3)
                continue
            break
        role, label, x, y = choice
        if route and role in {"dismiss", "feature"}:
            # A guide can cover the tab, or move its label, during startup.
            confirm = dump_ui(sh, ui_timeout)
            if selection(confirm)[0] != choice:
                continue
        focus = sh("dumpsys window | grep -m1 'mCurrentFocus='")
        if " " + pkg + "/" not in focus or not foreground(pkg) or not same_process(sh, pkg, pid):
            if dismiss_permission():
                continue
            return "overlay"
        if sh(f"input tap {x} {y}"):
            return "input-failed"
        action = dict(role=role, label=label, x=x, y=y)
        if route and role == "feature":
            action["verified"] = False
        actions.append(action)
        row[role] = True
        time.sleep(3)
        if not return_after_tap(sh, foreground, pkg, pid, dismiss_permission, role == "privacy"):
            return "left-app"
        after = shot(folder / f"after-{step}.png")
        action["change"] = changed_pixels(before, after)
        if role == "feature":
            row["feature_changed"] = row.get("feature_changed", False) or action["change"] >= 0.02
            if route:
                index = sum(a["role"] == "feature" for a in actions)
                for attempt in range(2):
                    result = dump_ui(sh, ui_timeout)
                    if not has_focus() or " " + pkg + "/" not in sh("dumpsys window | grep -m1 'mCurrentFocus='"):
                        break
                    nodes, _ = navigation.screen(result, pkg)
                    if not navigation.arrived(nodes, pkg, route[index]):
                        continue
                    if route[index] == navigation.KAISHU:
                        previous = navigation.styles(navigation.screen(confirm, pkg)[0])
                        current = navigation.styles(nodes)
                        counts = [len(previous), len(set(previous) - {""}), len(current), current.count("楷书")]
                        action["styles"] = counts
                        if not navigation.filter_pass(counts):
                            continue
                    action["verified"] = True
                    break
                if not action["verified"] or index == len(route) - 1:
                    break
                continue
            if translate:
                continue
            if label in {"播放", "本地播放", "试听", "立即播放", "播放全部", "开始播放", "继续播放", "Play", "Play all"}:
                for attempt in range(3):
                    if attempt:
                        time.sleep(3)
                    media = sh("dumpsys media_session")
                    (folder / f"media-{attempt}.txt").write_text(media)
                    row["playback"] = is_playing(media, pkg)
                    if row["playback"]:
                        if reader:
                            check_player(sh, row, folder, pkg, has_focus, media)
                        break
            elif sum(a["role"] == "feature" for a in actions) < (4 if reader else 2):
                # A category or library can reveal a separate playback control.
                continue
            break
    if not has_focus():
        return "lost-focus"
    if sh("input keyevent KEYCODE_HOME"):
        return "home-failed"
    time.sleep(2)
    focused = sh("dumpsys window | grep -m1 'mCurrentFocus='")
    row["background"] = bool(re.search(r"mCurrentFocus=Window\{[^}]+ [\w.]+/", focused)) and (
        " " + pkg + "/" not in focused and not foreground(pkg)
        and bool(pid) and same_process(sh, pkg, pid))
    if reader and row["background"] and row.get("played_again"):
        session = sh("dumpsys media_session")
        (folder / "background-media.txt").write_text(session)
        row["background_playing"] = is_playing(session, pkg)
        row["background_audio"] = audio_active(sh("dumpsys audio"), sh(f"stat -c %u /data/user/0/{pkg}"))
    out = sh("am start -W -a android.intent.action.MAIN -c android.intent.category.LAUNCHER "
             "-f 0x10200000 -n " + component, seconds=24)
    (folder / "resume.txt").write_text(out)
    time.sleep(2)
    resume_state(row, sh, foreground, pid, out)
    if not row["resumed"] or not row["same_process"] or not row["background"]:
        return "resume-failed"
    shot(folder / "resume.png")
    if row.get("feature_changed"):
        return "feature-observed"
    return "tap-only" if actions else "no-control"
