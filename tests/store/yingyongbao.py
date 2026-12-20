"""Explicitly enabled, offline UI flow for the pinned YingYongBao corpus."""
import json
import os
import re
import time
import xml.etree.ElementTree as ET

FEATURES = (
    "本地音乐", "本地视频", "本地播放", "播放", "试听", "开始游戏", "练习", "单机模式", "离线模式",
    "本地", "文件", "文件夹", "书架", "书库", "阅读", "分类", "发现", "推荐", "搜索", "日历", "工具",
    "文档", "最近", "历史记录", "我的", "设置", "关于", "Play", "Local", "Search", "Settings",
)
GUEST = ("游客模式", "游客体验", "先逛逛", "暂不登录", "跳过", "稍后再说", "暂不开启", "我知道了",
         "以后再说", "暂不", "进入首页", "稍后", "Skip", "Not now", "Guest mode")
AGREE = ("同意并继续", "同意并使用", "同意并进入", "同意并开始使用", "同意并接受", "同意", "我同意",
         "接受并继续", "同意并开启", "Agree", "Agree and continue", "Accept")
POLICY = re.compile(r"隐私政策|隐私保护|隐私协议|隐私声明|个人信息保护|Privacy Policy", re.I)
RESTRICTED = re.compile(r"监护人|已满|满\d+周岁|已成年|未成年人声明|实名认证|自动续费|付款|付费订阅|"
                        r"同意并登录|绑定手机|家长同意|guardian|over 18|at least \d+|subscribe|payment", re.I)


def choose(xml, pkg, accepted, used):
    """Never infer consent from colour, a checkbox or a generic OK button."""
    nodes, labels = {}, []
    try:
        tree = ET.fromstring(xml)
    except ET.ParseError:
        return None, []
    for node in tree.iter("node"):
        if node.get("package") != pkg:
            continue
        label = (node.get("text") or node.get("content-desc") or "").strip()
        if not label:
            continue
        labels.append(label)
        if node.get("enabled") != "true" or node.get("clickable") != "true":
            continue
        match = re.fullmatch(r"\[(\d+),(\d+)\]\[(\d+),(\d+)\]", node.get("bounds", ""))
        if not match:
            continue
        x, y, right, bottom = map(int, match.groups())
        if x < right <= 1280 and y < bottom <= 1280:
            nodes[label] = ((x + right) // 2, (y + bottom) // 2)
    text = "\n".join(labels)
    if RESTRICTED.search(text):
        return None, labels
    choices = [("guest", GUEST), ("feature", FEATURES)]
    if POLICY.search(text) and nodes.keys() & set(AGREE):
        choices = [] if accepted else [("privacy", AGREE)]
    for role, options in choices:
        for label in options:
            if label in nodes and label not in used:
                return (role, label, *nodes[label]), labels
    return None, labels


def exercise(row, folder, component, pid):
    from drive import changed_pixels, foreground, sh, shot

    pkg = row["package"]
    dialogs = os.getenv("AOTC_QQ_DIALOGS") == "1"
    actions = row["actions"] = []
    for step in range(5):
        xml = sh("uiautomator dump /data/local/tmp/ui.xml >/dev/null && cat /data/local/tmp/ui.xml", seconds=8)
        choice, labels = choose(xml, pkg, not dialogs or row.get("privacy"), {a["label"] for a in actions})
        if not foreground(pkg):
            return "lost-focus"
        (folder / f"screen-{step}.json").write_text(json.dumps(labels, ensure_ascii=False))
        before = shot(folder / f"screen-{step}.png")
        if not choice:
            if not step and not labels:
                time.sleep(3)
                continue
            break
        role, label, x, y = choice
        focus = sh("dumpsys window | grep -m1 'mCurrentFocus='")
        if " " + pkg + "/" not in focus or not foreground(pkg):
            return "overlay"
        if sh(f"input tap {x} {y}"):
            return "input-failed"
        action = dict(role=role, label=label, x=x, y=y)
        actions.append(action)
        row[role] = True
        time.sleep(3)
        if not foreground(pkg):
            return "left-app"
        after = shot(folder / f"after-{step}.png")
        action["change"] = changed_pixels(before, after)
        if role == "feature":
            row["feature_changed"] = action["change"] >= 0.02
            if label in {"播放", "本地播放", "试听", "Play"}:
                media = sh("dumpsys media_session")
                (folder / "media.txt").write_text(media)
                row["playback"] = any(
                    re.search(r"package=" + re.escape(pkg) + r"\s", block)
                    and re.search(r"state=PlaybackState \{state=(?:PLAYING\()?3\b", block)
                    for block in re.split(r"(?m)^\s*Session #\d+", media)[1:])
            break
    if sh("input keyevent KEYCODE_HOME"):
        return "home-failed"
    time.sleep(2)
    row["background"] = not foreground(pkg) and bool(pid) and pid == sh("pidof " + pkg).split()
    out = sh("am start -W -a android.intent.action.MAIN -c android.intent.category.LAUNCHER "
             "-f 0x10200000 -n " + component, seconds=24)
    (folder / "resume.txt").write_text(out)
    time.sleep(2)
    row["resumed"] = foreground(pkg) and "Status: ok" in out
    row["same_process"] = bool(pid) and pid == sh("pidof " + pkg).split()
    if not row["resumed"] or not row["same_process"] or not row["background"]:
        return "resume-failed"
    shot(folder / "resume.png")
    if row.get("feature_changed"):
        return "feature-observed"
    return "tap-only" if actions else "no-control"
