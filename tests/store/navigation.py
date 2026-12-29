"""Version-pinned tab transitions for signed-out store tests."""
import re
from typing import NamedTuple
import xml.etree.ElementTree as ET


class Step(NamedTuple):
    label: str
    view: str
    markers: tuple = ()
    selected: bool = True


CALLIGRAPHY = ("com.zivn.cloudbrush3", "2.5.8")
KAISHU = Step("楷", "")
BILIBILI = ("tv.danmaku.bili", "9.24.0")
BILI_TABS = {"For You": "For You,5之1,标签", "Trending": "Trending,5之2,标签"}


# The initial page, followed by the required transitions. Resource IDs are
# scoped to the exact package and version. Never infer success from pixels.
ROUTES = {
    BILIBILI: (
        ("Home", "For You", "Trending"), Step("Trending", "tab_title"), Step("For You", "tab_title")),
    ("com.shuqi.controller", "12.7.3.271"): (
        ("书城", "书架", "分类"), Step("分类", "home_tab_item_textview"), Step("书架", "home_tab_item_textview")),
    ("cn.missevan", "6.8.4"): (
        ("新人", "发现", "广播剧"), Step("发现", "tv_tab"), Step("广播剧", "tv_tab")),
    ("com.baidu.searchcraft", "6.0.0.10"): (
        ("Ai搜索", "全网搜索"), Step("全网搜索", ""), Step("Ai搜索", "")),
    ("cn.etouch.ecalendar", "10.1.10"): (
        ("实用工具", "查吉日", "更多"), Step("更多", "tools_more_txt", ("全局搜索", "常用工具", "节日节气"), False),
        Step("节日节气", "tv_title", ("元旦", "春节"), False)),
    ("com.jujie.xbreader", "5.13.0"): (
        ("小白PDF阅读器", "书架", "本地文件"),
        Step("本地文件", "irc2", ("本地PDF文件",)), Step("书架", "iay0", ("小白PDF阅读器",))),
    CALLIGRAPHY: (
        ("字典", "请输入汉字", "搜索"), Step("发现", "navigation_dashboard", ("诗词", "精选")),
        Step("精选", "", ("篆", "隶", "楷", "行", "草", "筛选"), False), KAISHU),
    ("com.tencent.news", "8.1.00"): (
        ("新闻", "视频", "要闻"), Step("视频", "channelbar_text"), Step("要闻", "channelbar_text")),
    ("com.dragon.read", "7.4.9.32"): (
        ("书城", "书架", "我的"), Step("书架", "gf5", ("浏览历史", "编辑")), Step("书城", "gf5")),
}
GUIDE = Step("知道了", "watch_drama_guide_close")


def loading(pkg, labels):
    if pkg == BILIBILI[0] and any(s.startswith("AI translation enabled based on ") for s in labels):
        return True
    if len(labels) > 3:
        return False
    return any((pkg == "com.shuqi.controller" and text.startswith("数据升级中"))
               or (pkg == "cn.etouch.ecalendar" and text.startswith("初始化本地数据")) for text in labels)


def label(node):
    return (node.get("text") or node.get("content-desc") or "").strip()


def available(node, pkg):
    return (node.get("package") == pkg and node.get("enabled") == "true"
            and node.get("visible-to-user") != "false" and node.get("password") != "true")


def screen(xml, pkg):
    try:
        root = ET.fromstring(xml)
    except ET.ParseError:
        return [], {}
    nodes = [n for n in root.iter("node") if available(n, pkg)]
    return nodes, {child: parent for parent in root.iter("node") for child in parent}


def match(nodes, pkg, step):
    view = pkg + ":id/" + step.view if step.view else ""
    matches = [n for n in nodes if label(n) == step.label and n.get("resource-id", "") == view]
    return matches[0] if len(matches) == 1 else None


def styles(nodes):
    """Count visible typed works, not filter labels or arbitrary page text."""
    return [label(n) for n in nodes if n.get("resource-id") == CALLIGRAPHY[0] + ":id/tv_wordType"
            and box(n) is not None]


def filter_pass(counts):
    """Require a mixed list before the tap and at least two matching works after it."""
    return (isinstance(counts, list) and len(counts) == 4 and all(type(n) is int for n in counts)
            and 2 <= counts[1] <= counts[0] and 2 <= counts[2] == counts[3])


def bili_tab(nodes, selected):
    """Require both tab titles and their exact, single-child accessibility containers."""
    for text, desc in BILI_TABS.items():
        title = match(nodes, BILIBILI[0], Step(text, "tab_title"))
        tab = match(nodes, BILIBILI[0], Step(desc, ""))
        state = "true" if text == selected else "false"
        if (title is None or tab is None or list(tab) != [title]
                or title.get("selected") != state or tab.get("selected") != state
                or tab.get("clickable") != "true" or title.get("clickable") != "false"):
            return False
    return selected in BILI_TABS


def arrived(nodes, pkg, step):
    if pkg == BILIBILI[0]:
        return bili_tab(nodes, step.label)
    if not set(step.markers).issubset(label(n) for n in nodes):
        return False
    if not step.selected:
        return bool(step.markers)
    node = match(nodes, pkg, step)
    return node is not None and node.get("selected") == "true"


def box(node):
    bounds = re.fullmatch(r"\[(\d+),(\d+)\]\[(\d+),(\d+)\]", node.get("bounds", ""))
    if bounds:
        x, y, right, bottom = map(int, bounds.groups())
        if x < right <= 720 and y < bottom <= 1280:
            return x, y, right, bottom
    return None


def point(node, parents, pkg):
    """Use at most two containers around a tab label, with no competing controls."""
    target = node
    for _ in range(3):
        if target is None or not available(target, pkg) or target.get("selected") == "true":
            return None
        if target.get("clickable") == "true":
            break
        target = parents.get(target)
    else:
        return None
    for child in target.iter("node"):
        # Only this pinned tab's container repeats its title with a position suffix.
        descriptor = (pkg == BILIBILI[0] and child is target and parents.get(node) is target
                      and label(target) == BILI_TABS.get(label(node)))
        if (child.get("package") != pkg or child.get("checkable") == "true"
                or child.get("password") == "true" or (not descriptor and label(child) not in ("", label(node)))
                or (child is not target and child.get("clickable") == "true")):
            return None
    bounds, container = box(node), box(target)
    if bounds and container:
        x, y, right, bottom = bounds
        if container[0] <= x and container[1] <= y and right <= container[2] and bottom <= container[3]:
            return (x + right) // 2, (y + bottom) // 2
    return None


def choose(xml, pkg, route, actions):
    nodes, parents = screen(xml, pkg)
    labels = {label(n) for n in nodes}
    start, *steps = route
    previous = [a for a in actions if a["role"] == "feature"]
    index = len(previous)
    if index >= len(steps) or any(a["label"] != steps[i].label or not a.get("verified")
                                  for i, a in enumerate(previous)):
        return None
    if pkg == BILIBILI[0]:
        if loading(pkg, labels) or "When's your birthday?" in labels:
            return None
        if not index and not bili_tab(nodes, "For You"):
            return None
    if index:
        if not arrived(nodes, pkg, steps[index - 1]):
            return None
    elif not set(start) <= labels:
        return None
    step = steps[index]
    role = "feature"
    if pkg == "com.shuqi.controller" and "去看剧" in labels:
        if index or any(a["label"] == GUIDE.label for a in actions):
            return None
        role, step = "dismiss", GUIDE
    if step == KAISHU and len(set(styles(nodes)) - {""}) < 2:
        return None
    if arrived(nodes, pkg, step):
        return None
    node = match(nodes, pkg, step)
    coords = point(node, parents, pkg) if node is not None else None
    if coords:
        return role, step.label, *coords
    return None
