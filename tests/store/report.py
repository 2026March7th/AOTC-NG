"""Summarize extracted store-N artifacts, keeping a missing run distinct from a failure."""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import re
from statistics import median

FIELDS = ("mode", "package", "version", "status", "abi", "loaded", "mapped", "cold_ms", "display_ms",
          "opened", "target", "tapped", "same_process", "idle_delta", "tap_delta", "restart_ms",
          "action", "new_labels", "removed_labels", "back_sent", "back_delta", "restored", "assertion", "move",
          "api", "shard", "aot_ready", "privacy", "guest", "feature", "feature_changed", "background",
          "resumed", "playback", "controls", "crash", "anr", "backend_calls", "object_hits",
          "dispatch_entries", "translation_ms", "missing_imports", "bridge_errors", "platform_misses", "reported_jit_fills",
          "host_helper", "aot_dispatches", "jit_dispatches", "jit_fills", "static_build_ms",
          "static_load_ms", "jit_ms", "compile_wait_ms", "fault_blocks", "fault_instructions",
          "dynamic_calls", "dynamic_builds", "dynamic_links", "dynamic_changes", "dynamic_ms",
          "jit_percent", "prepared", "prepare_ms")
STABLE = {"observed", "unchanged"}


def first_trial(log):
    """Keep the initial 12 samples. A recreated Activity can append a partial repeat."""
    rows = [tuple(map(int, m.groups())) for m in re.finditer(
        r"^(\d+) (-?\d+) (\d+)\s*$", log, re.MULTILINE)]
    if len(rows) < 12:
        return []
    for n, (sample, checksum, ns) in enumerate(rows):
        if sample != n % 12 or ns <= 0 or checksum != rows[sample][1]:
            return []
    return rows[:12]


def timings(shard):
    trials = {}
    for log in shard.glob("timing-*.txt"):
        rows = first_trial(log.read_text())
        if not rows:
            print(log, "incomplete or inconsistent")
            continue
        trials[log.stem[7:]] = rows
    if "native" in trials:
        for mode, rows in sorted(trials.items()):
            if [r[1] for r in rows] != [r[1] for r in trials["native"]]:
                print(shard.name, mode, "result mismatch")
                continue
            ns = median(r[2] for r in rows[2:])
            print(shard.name, mode, "elapsed median ms", round(ns / 1e6, 4),
                  "time/native", round(ns / median(r[2] for r in trials["native"][2:]), 3))
            cpu = shard / f"cpu-{mode}.txt"
            if cpu.exists():
                samples = first_trial(cpu.read_text())
                if [r[:2] for r in samples] != [r[:2] for r in rows]:
                    print(cpu, "incomplete or inconsistent")
                else:
                    print(shard.name, mode, "thread CPU median ms",
                          round(median(r[2] for r in samples[2:]) / 1e6, 4))


def profile_metrics(row):
    if "prepare" in row:
        row["prepared"] = row["prepare"]["status"]
        row["prepare_ms"] = row["prepare"].get("ms", "-")
    traces = row.get("profiles", {})
    if not traces:
        return
    for key, field in (("aot", "aot_dispatches"), ("jit", "jit_dispatches"), ("fills", "jit_fills"),
                       ("hits", "object_hits"), ("builds", "backend_calls")):
        row[field] = sum(t[key] for t in traces.values())
    total = row["aot_dispatches"] + row["jit_dispatches"]
    if all("dynamic_calls" in t for t in traces.values()):
        for key in ("dynamic_calls", "dynamic_builds", "dynamic_links", "dynamic_changes"):
            row[key] = sum(t[key] for t in traces.values())
        row["dynamic_ms"] = round(sum(t["dynamic_ns"] for t in traces.values()) / 1e6, 3)
    if total:
        row["jit_percent"] = round(100 * row["jit_dispatches"] / total, 6)
    for key, field in (("build_ns", "static_build_ms"), ("load_ns", "static_load_ms"),
                       ("recover_ns", "jit_ms"), ("wait_ns", "compile_wait_ms")):
        row[field] = round(sum(t[key] for t in traces.values()) / 1e6, 3)
    blocks = []
    instructions = set()
    for t in traces.values():
        f = t.get("fault")
        if not f or not re.fullmatch(r"[\w.+-]+\.so", f["library"]):
            continue
        offset = f["guest_entry"] - f["elf_base"]
        if f["host_entry"] and 0 <= offset < 1 << 31:
            source = "jit" if f["recovered"] else "aot"
            blocks.append(f"{source}/{f['library']}+0x{offset:x}")
            exact = f.get("source_pc", 0) - f["elf_base"]
            if f.get("source_pc") and 0 <= exact < 1 << 31:
                instructions.add(f"{source}/{f['library']}+0x{exact:x}")
    if instructions:
        row["fault_instructions"] = ",".join(sorted(instructions))
    if blocks:
        row["fault_blocks"] = ",".join(sorted(set(blocks)))


def read_results(folder, restart=0, *, include_timings=True, unprepared=False):
    if unprepared and restart:
        raise ValueError("preparation comparisons use separate first starts")
    records = {}
    for shard in sorted(folder.glob("store-*")):
        if not shard.is_dir():
            continue
        if not restart and include_timings:
            timings(shard)
        props = shard / "props.txt"
        api = props.read_text().splitlines()[1] if props.is_file() else "-"
        attempt = shard / f"restart-{restart}" if restart else shard
        if unprepared:
            attempt = shard / "unprepared"
        for log in sorted(attempt.glob("*/results.jsonl")):
            for line in log.read_text(encoding="utf-8").splitlines():
                row = json.loads(line)
                key = row["mode"], row["package"], api
                if key in records or row["mode"] != log.parent.name:
                    raise ValueError(f"duplicate or inconsistent result {key}")
                row.update(api=api, shard=shard.name)
                modules = list(row.get("translation", {}).values())
                if modules:
                    row["backend_calls"] = sum(m["builds"] for m in modules)
                    row["object_hits"] = sum(m["hits"] for m in modules)
                    row["dispatch_entries"] = sum(m["entries"] for m in modules)
                    row["translation_ms"] = round(sum(m["ms"] for m in modules), 1)
                # Profile counters survive logcat rollover. Don't add module
                # records to them or overwrite them with partial log totals.
                profile_metrics(row)
                if "missing" in row:
                    row["missing_imports"] = ",".join(row["missing"])
                failures = "\n".join(row.get("failures", []))
                # Restrict the public table to failure kinds and ELF offsets.
                # Device paths and other raw log data stay in private artifacts.
                errors = re.findall(r"aotc-fatal: ([A-Z_]+(?: [\w.+-]+\.so\+0x[\da-fA-F]+)?)", failures)
                if errors:
                    row["bridge_errors"] = ",".join(dict.fromkeys(errors))
                # Keep bridge_errors byte-compatible with the pinned daily matrix.
                # Outside-window failures include a host ELF offset after the
                # category. Do not publish symbol text, paths or return addresses.
                misses = re.findall(r"aotc-fatal: NO_CODE outside guest text: "
                                    r"([A-Za-z0-9_][A-Za-z0-9_.+-]*\.so\+0x[0-9a-fA-F]+)(?= |$)",
                                    failures, re.MULTILINE)
                if misses:
                    row["platform_misses"] = ",".join(dict.fromkeys(misses))
                actions = row.get("actions", [])
                if actions:
                    row["controls"] = " > ".join(a["label"] for a in actions)
                    row["tapped"] = True
                    last = actions[-1]
                    row["tap"] = [last["label"], last["x"], last["y"]]
                tap = row.get("tap", [])
                row["target"] = tap[0] if tap else "-"
                row["action"] = ("none" if not row.get("tapped") else
                                 "gesture" if len(tap) == 5 else "canvas" if row.get("canvas") else "click")
                records[key] = row
    if not records:
        raise ValueError(f"no results.jsonl files found for launch attempt {restart}")
    return records


def summarize(records, restart=0):
    for mode in sorted({m for m, _, _ in records}):
        rows = [r for (m, _, _), r in records.items() if m == mode]
        live = [r for r in rows if r["status"] in STABLE and r.get("same_process") and r.get("tapped")]
        confirmed = [r for r in live if r.get("display_ms")]
        print(mode, len(rows), "runs,", len({r["package"] for r in rows}), "packages",
              dict(Counter(r["status"] for r in rows)))
        for key in ("abi", "cold_ms", "display_ms", "opened", "tapped", "loaded"):
            print(key, sum(bool(r.get(key)) for r in rows), end="  ")
        if restart or any("actions" in row for row in rows):
            print()
            for field in ("aot_ready", "privacy", "guest", "feature", "feature_changed", "background", "resumed",
                          "playback", "crash", "anr"):
                print(field, sum(bool(r.get(field)) for r in rows), end="  ")
            survived = [r for r in rows if r["status"] in {"feature-observed", "tap-only", "no-control"}
                        and r.get("background") and r.get("resumed") and r.get("same_process")
                        and not r.get("crash") and not r.get("anr")]
            print("\nsame process after Home", len(survived), "with click", sum(bool(r.get("tapped")) for r in survived),
                  "with feature change", sum(bool(r.get("feature_changed")) for r in survived))
            continue
        print("\nstable", len(live), "with first frame", len(confirmed),
              "changed", sum(r["status"] == "observed" for r in confirmed))
        if mode == "aotc":
            loaded = [r for r in confirmed if r.get("loaded")]
            print("clicks", sum(len(r.get("tap", [])) == 3 and bool(r.get("tapped")) for r in rows),
                  "stable with new labels", sum(bool(r.get("new_labels")) for r in live),
                  "returned", sum(bool(r.get("restored")) for r in live))
            print("stable with load", sum(bool(r.get("loaded")) for r in live),
                  "with load and first frame", len(loaded), "changed", sum(r["status"] == "observed" for r in loaded))
        else:
            for metric in ("display_ms", "cold_ms", "restart_ms"):
                pairs = []
                for ref in live:
                    run = records.get(("aotc", ref["package"], ref["api"]))
                    if (run and run["version"] == ref["version"] and run["status"] in STABLE
                            and run.get("loaded") and run.get("tapped") and run.get("same_process")
                            and run.get(metric) and ref.get(metric)):
                        pairs.append((run[metric], ref[metric]))
                if pairs:
                    print("matched", metric, len(pairs), "median AOTC/" + mode,
                          round(median(a / b for a, b in pairs), 3))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path)
    parser.add_argument("--restart", choices=(1, 2), type=int, default=0,
                        help="report only this force-stop restart, ignoring first launches")
    parser.add_argument("--tsv", type=Path)
    parser.add_argument("--timings-only", action="store_true",
                        help="summarize CPU probes without requiring store app logs")
    args = parser.parse_args()
    if args.timings_only:
        if args.restart or args.tsv:
            parser.error("--timings-only cannot be combined with --restart or --tsv")
        shards = sorted(args.results.glob("store-*/timing-native.txt"))
        if not shards:
            parser.error("no native timing samples found")
        for log in shards:
            timings(log.parent)
        raise SystemExit
    data = read_results(args.results, args.restart)
    summarize(data, args.restart)
    if args.tsv:
        with args.tsv.open("w", newline="", encoding="utf-8") as out:
            writer = csv.DictWriter(out, FIELDS, delimiter="\t", lineterminator="\n", extrasaction="ignore",
                                    restval="-")
            writer.writeheader()
            for key in sorted(data):
                writer.writerow({k: v if v is not None else "-" for k, v in data[key].items()})
