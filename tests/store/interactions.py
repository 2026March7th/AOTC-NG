"""Replay per-control observations without equating a tap, a redraw and a completed task."""
import argparse
import csv
import json
from pathlib import Path

from daily_matrix import APIS, COLUMNS, INCOMPLETE, manifest, matrix, read_results
from navigation import GUIDE, KAISHU, ROUTES, filter_pass
from replay_daily import load
from yingyongbao import AGREE, FEATURES, GUEST

# Export only test controls. Never copy arbitrary UI text, coordinates or device logs.
CONTROLS = {
    "privacy": AGREE,
    "guest": GUEST + ("不同意协议，进入基本功能模式", "不同意并进入基本功能模式", "仅使用基本功能", "进入基本功能模式"),
    "dismiss": ("Cancel", "关闭兴趣选择", "关闭红包弹窗", "取消推送通知", GUIDE.label),
    "retry": ("Try again",),
    "feature": FEATURES + ("Translate text",),
}
HEADER = ["api", "package", "version", "shard", "actions"]


def classify(row, events):
    if not isinstance(events, list):
        raise ValueError("expected an array of actions")
    flags = set()
    route = ROUTES.get((row["package"], row.get("version")), ())
    verified = 0
    for event in events:
        if not isinstance(event, list) or len(event) not in (3, 4, 5):
            raise ValueError("expected role, control, pixel fraction or null and optional transition result")
        role, control, delta = event[:3]
        if len(event) >= 4:
            if (role != "feature" or type(event[3]) is not bool or (event[3] and delta is None)
                    or verified + 1 >= len(route)
                    or route[verified + 1].label != control or "unverified" in flags):
                raise ValueError("unexpected transition")
            is_filter = route[verified + 1] == KAISHU
            if len(event) == 5 and not is_filter:
                raise ValueError("unexpected filter evidence")
            if event[3]:
                if is_filter and (len(event) != 5 or not filter_pass(event[4])):
                    raise ValueError("missing or inconsistent filter evidence")
                verified += 1
            else:
                flags.add("unverified")
        elif not isinstance(role, str) or control not in CONTROLS.get(role, ()):
            raise ValueError("unknown role or control")
        elif role == "feature":
            if verified:
                raise ValueError("mixed checked and unchecked transitions")
            # Legacy taps have no destination check, even on a known tab.
            flags.add("unverified")
        flags.update(("tap", role))
        if delta is None:
            flags.add("unmeasured")
        elif type(delta) not in (float, int) or not 0 <= delta <= 1:
            raise ValueError("invalid pixel fraction")
        elif delta >= 0.02:
            flags.add("any_change")
            if role == "feature":
                flags.add("feature_change")
    for field, flag in (("tapped", "tap"), ("feature_changed", "feature_change")):
        if (row[field] is True) != (flag in flags):
            raise ValueError(f"inconsistent {field} for {row['package']}")
    if row["arm64_executed"] is True and row["recovered"] is True:
        flags.add("arm64_resume")
        if verified:
            flags.add("transition_arm64_resume")
            if verified == len(route) - 1:
                flags.add("route_arm64_resume")
                if route[-1] == KAISHU:
                    flags.add("kaishu_filter_pass")
        if "feature_change" in flags:
            flags.add("change_arm64_resume")
        for task in ("listening_pass", "translation_pass"):
            if row[task] is True:
                flags.add(task)
    return flags


def export(path, table, apps, source, retry):
    digest, = {r["bridge_sha256"] for r in table.values() if r["status"] != "missing"}

    def extract(folder):
        records = read_results(folder, include_timings=False)
        return {(r["api"], r["package"]): r for r in matrix(folder, records, apps, digest)}

    raw = extract(source)
    if retry:
        replacements = {k: r for k, r in extract(retry).items() if r["status"] != "missing"}
        gaps = {k for k, r in raw.items() if r["status"] in INCOMPLETE}
        if replacements.keys() != gaps or any(raw[k].get("anr") or raw[k].get("crash") for k in gaps):
            raise ValueError("expected retries only for incomplete, failure-free assignments")
        raw.update(replacements)
    lines = []
    for key, row in sorted(table.items()):
        record = raw[key]
        for field in COLUMNS:
            expected = record.get(field)
            if field == "recovered" and record["status"] == "missing":
                expected = False
            if str(row[field]) != ("-" if expected is None else str(expected)):
                raise ValueError(f"{key} does not match the published {field}")
        events = []
        for a in record.get("actions", []):
            event = [a["role"], a["label"], a.get("change")]
            if "verified" in a:
                event.append(a["verified"])
            if "styles" in a:
                event.append(a["styles"])
            events.append(event)
        classify(row, events)
        lines.append([*key, row["version"], row["shard"], json.dumps(events, ensure_ascii=False, separators=(",", ":"))])
    with path.open("w", encoding="utf8", newline="") as out:
        writer = csv.writer(out, delimiter="\t", lineterminator="\n")
        writer.writerow(HEADER)
        writer.writerows(lines)


def replay(path, table):
    flags = {}
    with path.open(encoding="utf8", newline="") as source:
        reader = csv.reader(source, delimiter="\t")
        if next(reader, None) != HEADER:
            raise ValueError("wrong action table header")
        for api, pkg, version, shard, actions in reader:
            key = api, pkg
            if key not in table or key in flags or (version, shard) != (table[key]["version"], table[key]["shard"]):
                raise ValueError(f"unexpected or duplicate assignment {key}")
            flags[key] = classify(table[key], json.loads(actions))
    if flags.keys() != table.keys():
        raise ValueError("missing action records")
    return flags


def groups(flags, metric):
    first, second = ({p for (api, p), values in flags.items() if api == target and metric in values}
                     for target in APIS)
    return first, second, first | second, first & second


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("daily", type=Path)
    parser.add_argument("actions", type=Path)
    parser.add_argument("--retry", type=Path)
    parser.add_argument("--export", type=Path, help="generate actions from raw store-N directories before replay")
    parser.add_argument("--retry-evidence", type=Path)
    parser.add_argument("--packages", nargs="+", default=[])
    args = parser.parse_args()
    if (args.retry_evidence and not args.export) or (args.export and bool(args.retry_evidence) != bool(args.retry)):
        parser.error("export needs matching daily and retry evidence")
    apps = manifest(True, " ".join(args.packages))
    expected = {(api, a["package"]): a["version"] for a in apps for api in APIS}
    table = load(args.daily, args.retry, expected)
    if args.export:
        export(args.actions, table, apps, args.export, args.retry_evidence)
    flags = replay(args.actions, table)
    print(f"{len(apps)} packages | {sum(r['status'] in INCOMPLETE for r in table.values())} incomplete assignments")
    print("metric", *APIS, "either both")
    for metric in ("tap", "privacy", "guest", "unmeasured", "any_change", "feature", "feature_change",
                   "arm64_resume", "change_arm64_resume", "transition_arm64_resume", "route_arm64_resume",
                   "kaishu_filter_pass", "listening_pass", "translation_pass"):
        print(metric, *map(len, groups(flags, metric)))


if __name__ == "__main__":
    main()
