#!/usr/bin/env python3
"""Verify and summarize paired APK call loops. Keep warmups and require every cell."""
import argparse
import csv
from pathlib import Path
import re
from statistics import median

FIELDS = "api host build order bridge_sha256 phase round slot pair count ns value".split()
PAIRS = ("aot-aot", "aot-jit", "jit-aot", "jit-jit")
SAMPLE = re.compile(r"AotcProbe: CALL phase=(\d+) round=(\d+) slot=(\d+) pair=(\d+) "
                    r"count=(\d+) ns=(\d+) value=(\d+)")
ROLES = ("reference", "current")


def validate(rows):
    """Totals alone cannot detect repeats, wrong results or missing late rounds."""
    expected = {(api, build, phase, n, pair)
                for api in ("36.1", "37.0") for build in ROLES
                for phase in (4, 5) for n in range(14)
                for pair in (PAIRS if phase == 5 else PAIRS[:1])}
    seen, slots, metadata, hashes = set(), set(), {}, {}
    for row in rows:
        api, build = row["api"], row["build"]
        phase, n, slot, count, ns, value, order = (int(row[k]) for k in
            ("phase", "round", "slot", "count", "ns", "value", "order"))
        key = (api, build, phase, n, row["pair"])
        pos = (*key[:4], slot)
        if key not in expected or key in seen or pos in slots or not 0 <= slot < (4 if phase == 5 else 1):
            raise ValueError(f"unexpected or repeated measurement {key} slot {slot}")
        seen.add(key)
        slots.add(pos)
        if count != 50000 or ns <= 0 or value != n + 7 * count:
            raise ValueError(f"bad output or time {key}")
        digest = row["bridge_sha256"]
        if not re.fullmatch("[0-9a-f]{64}", digest) or hashes.setdefault(build, digest) != digest:
            raise ValueError(f"inconsistent bridge {build}")
        if order not in (1, 2) or not row["host"] or metadata.setdefault((api, order), (row["host"], build)) != (row["host"], build):
            raise ValueError(f"inconsistent controls {api}")
    if seen != expected:
        raise ValueError(f"missing {len(expected - seen)} samples")
    for api in ("36.1", "37.0"):
        if metadata[api, 1][0] != metadata[api, 2][0]:
            raise ValueError(f"different hosts {api}")


def extract(api, log, digests):
    host = re.search(r"Model name:\s+([^\r\n]+)", log)
    runs = list(re.finditer(r"CALL_BEGIN (reference|current)\r?\n(.*?)CALL_END \1\b", log, re.S))
    if not host or len(runs) != 2 or len({m[1] for m in runs}) != 2:
        raise ValueError(f"expected two completed APK runs on one host for {api}")
    for order, match in enumerate(runs, 1):
        build, body = match.groups()
        digest = digests[build]
        if not re.search(rf"\b{re.escape(digest)}  (?:\.|reference)/out/libaotc\.so\b", body):
            raise ValueError(f"wrong binary {api} {build}")
        for mode in ("static", "hybrid-bench"):
            if not re.search(rf"AotcProbe: PASS arm64 result=42 run=[\d-]+-{mode}\b", body):
                raise ValueError(f"missing APK result {api} {build} {mode}")
        if "AotcProbe: FAIL" in body:
            raise ValueError(f"APK assertion failed {api} {build}")
        for sample in SAMPLE.finditer(body):
            phase, n, slot, pair, count, ns, value = map(int, sample.groups())
            if pair >= len(PAIRS):
                raise ValueError("unknown call direction")
            yield dict(api=api, host=host[1].strip(), build=build, order=order, bridge_sha256=digest,
                       phase=phase, round=n, slot=slot, pair=PAIRS[pair], count=count, ns=ns, value=value)


def summarize(rows):
    validate(rows)
    for api in ("36.1", "37.0"):
        for build in ROLES:
            times = {}
            for r in rows:
                if r["api"] == api and r["build"] == build and int(r["round"]) >= 2:
                    key = "static" if int(r["phase"]) == 4 else r["pair"]
                    times.setdefault(key, []).append(int(r["ns"]) / int(r["count"]))
            print(api, build, "median ns/iteration",
                  *(f"{k}={median(times[k]):.3f}" for k in ("static", *PAIRS)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("table", type=Path)
    parser.add_argument("--logs", nargs=2, type=Path, metavar=("QPR2", "ANDROID17"))
    parser.add_argument("--sha256", nargs=2, metavar=("REFERENCE", "CURRENT"))
    args = parser.parse_args()
    if bool(args.logs) != bool(args.sha256):
        parser.error("provide both --logs and --sha256, or neither to replay a table")
    if args.logs:
        digests = dict(zip(ROLES, args.sha256))
        rows = [r for api, path in zip(("36.1", "37.0"), args.logs)
                for r in extract(api, path.read_text(encoding="utf8"), digests)]
        summarize(rows)
        with args.table.open("w", newline="", encoding="utf8") as out:
            writer = csv.DictWriter(out, FIELDS, delimiter="\t", lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)
    else:
        with args.table.open(encoding="utf8") as f:
            summarize(list(csv.DictReader(f, delimiter="\t")))


if __name__ == "__main__":
    main()
