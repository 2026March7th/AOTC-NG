#!/usr/bin/env python3
"""Verify and summarize paired APK call loops. Keep warmups and require every cell."""
import argparse
import csv
from pathlib import Path
import re
from statistics import median

FIELDS = "api host build order bridge_sha256 phase round slot pair count ns value".split()
OBJECT_FIELDS = ("api", "build", "order", "bridge_sha256", "object", "sha256")
PAIRS = ("aot-aot", "aot-jit", "jit-aot", "jit-jit")
SAMPLE = re.compile(r"AotcProbe: CALL phase=(\d+) round=(\d+) slot=(\d+) pair=(\d+) "
                    r"count=(\d+) ns=(\d+) value=(\d+)(?: thread_ns=(\d+))?")
MUTABLE = re.compile(r"AotcProbe: MUTABLE round=(\d+) words=(\d+) count=(\d+) "
                     r"first_ns=(\d+) ns=(\d+) value=(\d+)")
REUSE = re.compile(r"AotcProbe: REUSE round=(\d+) words=(\d+) ns=(\d+) value=(\d+)")
ROLES = ("reference", "current")


def validate(rows, mutable=False, balanced=False, reuse=False):
    """Totals alone cannot detect repeats, wrong results or missing late rounds."""
    expected = {(api, build, phase, n, pair)
                for api in ("36.1", "37.0") for build in ROLES
                for phase in (4, 5) for n in range(14)
                for pair in (PAIRS if phase == 5 else PAIRS[:1])}
    if mutable:
        expected.update((api, build, 6, n, "writable")
                        for api in ("36.1", "37.0") for build in ROLES for n in range(14))
    if reuse:
        expected.update((api, build, 7, n, "reuse")
                        for api in ("36.1", "37.0") for build in ROLES for n in range(14))
    rounds = 2 if balanced else 1
    threaded = any("thread_ns" in r for r in rows)
    expected = {(i, *item) for i in range(rounds) for item in expected}
    seen, slots, metadata, hashes = set(), set(), {}, {}
    for row in rows:
        api, build = row["api"], row["build"]
        phase, n, slot, count, ns, value, order = (int(row[k]) for k in
            ("phase", "round", "slot", "count", "ns", "value", "order"))
        key = ((order - 1) // 2, api, build, phase, n, row["pair"])
        pos = (*key[:-1], slot)
        if key not in expected or key in seen or pos in slots or not 0 <= slot < (4 if phase == 5 else 1):
            raise ValueError(f"unexpected or repeated measurement {key} slot {slot}")
        seen.add(key)
        slots.add(pos)
        if phase == 7:
            if count != 1 or ns <= 0 or int(row.get("words", 0)) != 1536 or value != n + 1788:
                raise ValueError(f"bad reuse result or time {key}")
        elif phase == 6:
            if (count != 500 or ns <= 0 or int(row.get("words", 0)) != 96 or
                    int(row.get("first_ns", 0)) <= 0 or value != (96 + n) * count):
                raise ValueError(f"bad mutable result or time {key}")
        elif count != (2000000 if balanced else 50000) or ns <= 0 or value != n + 7 * count:
            raise ValueError(f"bad output or time {key}")
        elif threaded and (not str(row.get("thread_ns", "")).isdigit() or int(row["thread_ns"]) <= 0):
            raise ValueError(f"bad thread time {key}")
        digest = row["bridge_sha256"]
        if not re.fullmatch("[0-9a-f]{64}", digest) or hashes.setdefault(build, digest) != digest:
            raise ValueError(f"inconsistent bridge {build}")
        if not row["host"] or metadata.setdefault((api, order), (row["host"], build)) != (row["host"], build):
            raise ValueError(f"inconsistent controls {api}")
    if seen != expected:
        raise ValueError(f"missing {len(expected - seen)} samples")
    for api in ("36.1", "37.0"):
        if metadata[api, 1][0] != metadata[api, 2][0]:
            raise ValueError(f"different hosts {api}")
        if balanced and (metadata[api, 3] != metadata[api, 2] or metadata[api, 4] != metadata[api, 1]):
            raise ValueError(f"expected the reverse order on the same host for {api}")


def extract(api, log, digests, mutable=False, balanced=False, objects=None, reuse=False):
    bad_clock = re.search(r"AotcProbe: (?:CALL|MUTABLE)_CLOCK_INVALID [^\r\n]+", log)
    if bad_clock:
        raise ValueError(f"invalid APK benchmark clock {api}: {bad_clock[0]}")
    host = re.search(r"Model name:\s+([^\r\n]+)", log)
    runs = list(re.finditer(r"CALL_BEGIN (reference|current)\r?\n(.*?)CALL_END \1\b", log, re.S))
    if not host or len(runs) != (4 if balanced else 2) or len({m[1] for m in runs}) != 2:
        raise ValueError(f"missing or extra APK runs for {api}")
    for order, match in enumerate(runs, 1):
        build, body = match.groups()
        digest = digests[build]
        if not re.search(rf"\b{re.escape(digest)}  (?:\.|reference)/out/libaotc\.so\b", body):
            raise ValueError(f"wrong binary {api} {build}")
        if objects is not None:
            blobs = re.findall(r"\bAOT_OBJECT ([0-9a-f]{64})\s+([0-9a-f]+\.x64\.objs)\b", body)
            if len(blobs) != 4 or len({name for _, name in blobs}) != 4:
                raise ValueError(f"missing or duplicate objects {api} {build}")
            objects.extend((api, build, order, digest, name, value) for value, name in sorted(blobs))
        modes = ("static", "hybrid-bench", "mutable-bench") if mutable else ("static", "hybrid-bench")
        if reuse:
            modes += ("reuse-bench",)
        for mode in modes:
            if not re.search(rf"AotcProbe: PASS arm64 result=42 run=[\d-]+-{mode}\b", body):
                raise ValueError(f"missing APK result {api} {build} {mode}")
        if "AotcProbe: FAIL" in body:
            raise ValueError(f"APK assertion failed {api} {build}")
        if mutable:
            for sample in MUTABLE.finditer(body):
                n, words, count, first, ns, value = map(int, sample.groups())
                yield dict(api=api, host=host[1].strip(), build=build, order=order, bridge_sha256=digest,
                           phase=6, round=n, slot=0, pair="writable", count=count, ns=ns,
                           value=value, words=words, first_ns=first)
        elif "AotcProbe: MUTABLE " in body:
            raise ValueError("use --mutable to include the writable samples")
        if reuse:
            for sample in REUSE.finditer(body):
                n, words, ns, value = map(int, sample.groups())
                yield dict(api=api, host=host[1].strip(), build=build, order=order, bridge_sha256=digest,
                           phase=7, round=n, slot=0, pair="reuse", count=1, ns=ns, value=value, words=words)
        elif "AotcProbe: REUSE " in body:
            raise ValueError("use --reuse to include the cache turnover samples")
        for sample in SAMPLE.finditer(body):
            phase, n, slot, pair, count, ns, value = map(int, sample.groups()[:7])
            if pair >= len(PAIRS):
                raise ValueError("unknown call direction")
            row = dict(api=api, host=host[1].strip(), build=build, order=order, bridge_sha256=digest,
                       phase=phase, round=n, slot=slot, pair=PAIRS[pair], count=count, ns=ns, value=value)
            if sample[8]:
                row["thread_ns"] = int(sample[8])
            yield row


def validate_objects(objects, rows):
    """Match each measured run to four distinct objects with stable contents."""
    expected = {(r["api"], r["build"], str(r["order"]), r["bridge_sha256"]) for r in rows}
    runs, digests = {}, {}
    for api, build, order, digest, name, sha in objects:
        run = api, build, str(order), digest
        if run not in expected or not re.fullmatch(r"[0-9a-f]{32}\.x64\.objs", name):
            raise ValueError(f"unexpected object or run {run}")
        names = runs.setdefault(run, set())
        if name in names:
            raise ValueError(f"duplicate object {name} in {run}")
        names.add(name)
        if not re.fullmatch("[0-9a-f]{64}", sha) or digests.setdefault(name, sha) != sha:
            raise ValueError(f"object {name} has an inconsistent digest")
    if runs.keys() != expected or len(digests) != 4 or any(len(names) != 4 for names in runs.values()):
        raise ValueError("missing run or different object set")


def replay_objects(source, rows):
    reader = csv.reader(source, delimiter="\t")
    if tuple(next(reader, ())) != OBJECT_FIELDS:
        raise ValueError("unexpected object header")
    validate_objects(reader, rows)


def summarize(rows, mutable=False, balanced=False, reuse=False):
    validate(rows, mutable, balanced, reuse)
    for api in ("36.1", "37.0"):
        for build in ROLES:
            times = {}
            cpu = {}
            for r in rows:
                if r["api"] == api and r["build"] == build and int(r["round"]) >= 2:
                    key = "static" if int(r["phase"]) == 4 else r["pair"]
                    times.setdefault(key, []).append(int(r["ns"]) / int(r["count"]))
                    if int(r["phase"]) in (4, 5) and "thread_ns" in r:
                        cpu.setdefault(key, []).append(int(r["thread_ns"]) / int(r["count"]))
            print(api, build, "median ns/iteration",
                  *(f"{k}={median(times[k]):.3f}" for k in ("static", *PAIRS)))
            if cpu:
                print(api, build, "thread ns/iteration",
                      *(f"{k}={median(cpu[k]):.3f}" for k in ("static", *PAIRS)))
            if reuse:
                cold = [int(r["ns"]) for r in rows if r["api"] == api and r["build"] == build
                        and int(r["phase"]) == 7 and not int(r["round"])]
                print(api, build, "reuse ns/1536 words", f"cold={median(cold)} stable={median(times['reuse']):.1f}")
            if mutable:
                first = [(int(r["round"]), int(r["first_ns"])) for r in rows
                         if r["api"] == api and r["build"] == build and int(r["phase"]) == 6]
                print(api, build, "writable ns/96 words",
                      f"cold={median(t for n, t in first if not n)} patch={median(t for n, t in first if n >= 2):.1f}",
                      f"stable={median(times['writable']):.3f}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("table", type=Path)
    parser.add_argument("--logs", nargs=2, type=Path, metavar=("QPR2", "ANDROID17"))
    parser.add_argument("--sha256", nargs=2, metavar=("REFERENCE", "CURRENT"))
    parser.add_argument("--mutable", action="store_true", help="require the 56 writable-page samples")
    parser.add_argument("--reuse", action="store_true", help="require the 1536-word working set in every run")
    parser.add_argument("--long", action="store_true", help="two pairs in reverse order, 2M calls per sample")
    parser.add_argument("--objects", type=Path, help="write CLI object digests with --logs or verify them during replay")
    args = parser.parse_args()
    if args.long or args.reuse:
        args.mutable = True
    if args.objects and (not args.long or args.objects.resolve() == args.table.resolve()):
        parser.error("use --objects with --long and a separate file")
    if bool(args.logs) != bool(args.sha256):
        parser.error("provide both --logs and --sha256, or neither to replay a table")
    if args.logs:
        digests = dict(zip(ROLES, args.sha256))
        objects = [] if args.objects else None
        rows = [r for api, path in zip(("36.1", "37.0"), args.logs)
                for r in extract(api, path.read_text(encoding="utf8"), digests, args.mutable, args.long, objects, args.reuse)]
        if objects is not None:
            validate_objects(objects, rows)
        summarize(rows, args.mutable, args.long, args.reuse)
        with args.table.open("w", newline="", encoding="utf8") as out:
            fields = FIELDS + ["words", "first_ns"] if args.mutable else FIELDS
            if any("thread_ns" in r for r in rows):
                fields = fields + ["thread_ns"]
            writer = csv.DictWriter(out, fields, delimiter="\t", lineterminator="\n", restval="-")
            writer.writeheader()
            writer.writerows(rows)
        if args.objects:
            with args.objects.open("w", newline="", encoding="utf8") as out:
                writer = csv.writer(out, delimiter="\t", lineterminator="\n")
                writer.writerow(OBJECT_FIELDS)
                writer.writerows(objects)
    else:
        with args.table.open(encoding="utf8") as f:
            rows = list(csv.DictReader(f, delimiter="\t"))
        if args.objects:
            with args.objects.open(encoding="utf8", newline="") as f:
                replay_objects(f, rows)
        summarize(rows, args.mutable, args.long, args.reuse)


if __name__ == "__main__":
    main()
