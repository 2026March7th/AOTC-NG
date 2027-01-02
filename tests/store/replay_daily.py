"""Compare two pinned daily matrices. A retry must cover exactly the missing assignments."""
import argparse
import csv
from pathlib import Path
import re

from daily_matrix import APIS, COLUMNS, INCOMPLETE, manifest, recovered


def arm64_evidence(row):
    """Recompute execution from the install ABI and both dispatch counters."""
    counters = row["aot_dispatches"], row["jit_dispatches"]
    if counters == ("-", "-"):
        return "-"
    if not all(re.fullmatch("[0-9]+", v) for v in counters):
        raise ValueError(f"invalid dispatch counters for {row['package']}")
    return row["abi"] == "arm64-v8a" and sum(map(int, counters)) > 0


def read(path, expected, digests):
    rows = {}
    with path.open(encoding="utf8", newline="") as source:
        reader = csv.DictReader(source, delimiter="\t")
        if tuple(reader.fieldnames or ()) != COLUMNS:
            raise ValueError(f"unexpected header in {path}")
        for row in reader:
            key = row["api"], row["package"]
            if (None in row or None in row.values() or key in rows or key not in expected
                    or expected[key] != row["version"]):
                raise ValueError(f"unexpected, malformed or duplicate assignment {path} {key}")
            if row["status"] != "missing":
                digest = row["bridge_sha256"]
                if not re.fullmatch("[0-9a-f]{64}", digest):
                    raise ValueError(f"missing bridge digest {path} {key}")
                digests.add(digest)
            parsed = {k: {"True": True, "False": False}.get(v, v) for k, v in row.items()}
            if parsed["status"] == "missing" and parsed["recovered"] == "-":
                parsed["recovered"] = False
            if parsed["arm64_executed"] != arm64_evidence(row):
                raise ValueError(f"inconsistent ARM64 execution {path} {key}")
            if parsed["recovered"] is not recovered(parsed):
                raise ValueError(f"inconsistent recovery {path} {key}")
            if parsed["status"] in INCOMPLETE and (parsed["crash"] is True or parsed["anr"] is True):
                raise ValueError(f"cannot retry a known failure {path} {key}")
            rows[key] = parsed
    if rows.keys() != expected.keys() or len(digests) != 1:
        raise ValueError(f"incomplete assignments or mixed bridges in {path}")
    return rows


def load(path, retry, expected):
    digests = set()
    rows = read(path, expected, digests)
    if retry:
        missing = {key: expected[key] for key, r in rows.items() if r["status"] in INCOMPLETE}
        rows.update(read(retry, missing, digests))
    return rows


def counts(rows):
    return [sum(all(r[k] is True for k in keys.split()) for r in rows)
            for keys in ("opened", "recovered", "recovered arm64_executed", "tapped",
                         "recovered arm64_executed feature_changed", "crash", "anr")]


def dispatch_summary(rows):
    """Sum v4 dispatches without counting anonymous calls twice."""
    fields = ("aot_dispatches", "jit_dispatches", "dynamic_calls", "dynamic_links")
    covered = aot = jit = calls = links = 0
    for row in rows:
        values = [row[k] for k in fields]
        if values == ["-"] * len(fields):
            continue
        if not all(isinstance(v, str) and re.fullmatch(r"[0-9]+", v) for v in values):
            raise ValueError(f"expected complete v4 counters for {row['package']}")
        static, fallback, dynamic, hits = map(int, values)
        if not hits <= dynamic <= fallback:
            raise ValueError(f"inconsistent v4 counters for {row['package']}")
        covered += 1
        aot += static
        jit += fallback
        calls += dynamic
        links += hits

    def ratio(n, d):
        return f"{n}/{d} ({100 * n / d:.3f}%)" if d else "n/a"

    return f"counters {covered}/{len(rows)} static {ratio(aot, aot + jit)} links {ratio(links, calls)}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("daily", type=Path, nargs=2)
    parser.add_argument("--retry", nargs=2, default=(None, None),
                        type=lambda s: None if s == "-" else Path(s),
                        help="retry table for each build, using - for a run without retries")
    parser.add_argument("--dispatch", action="store_true", help="report aggregate v4 dispatch and link counters")
    args = parser.parse_args()
    apps = manifest(True)
    expected = {(api, app["package"]): app["version"] for api in APIS for app in apps}
    tables = [load(p, r, expected) for p, r in zip(args.daily, args.retry)]
    print("opened, recovered, ARM64 recovered, tapped, ARM64 change + recovery, crash, ANR")
    for api in APIS:
        keys = [key for key in expected if key[0] == api]
        matched = [key for key in keys if all(t[key]["status"] not in INCOMPLETE for t in tables)]
        for name, table in zip(args.daily, tables):
            group = [table[key] for key in keys]
            print(api, name.stem, "all", len(keys), counts(group),
                  "incomplete", sum(r["status"] in INCOMPLETE for r in group),
                  "matched", len(matched), counts([table[key] for key in matched]))
            if args.dispatch:
                print(api, name.stem, dispatch_summary(group))
    print("recovered on both", [sum(all(t[api, a["package"]]["recovered"] is True for api in APIS)
                                    for a in apps) for t in tables])


if __name__ == "__main__":
    main()
