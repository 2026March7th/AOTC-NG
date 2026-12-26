"""Verify ordered pairs of fresh first starts on a single mounted AOTC bridge."""
import argparse
from collections import Counter
import csv
from pathlib import Path
from statistics import median

import daily_matrix as daily


def compare(folder, apps, digest):
    groups = []
    for disabled in (True, False):
        records = daily.read_results(folder, unprepared=disabled)
        rows = daily.matrix(folder, records, apps, digest)
        groups.append({(r["api"], r["package"]): r for r in rows})
    for key in sorted(groups[0]):
        cold, prepared = (g[key] for g in groups)
        if not cold.get("shard") or cold["shard"] != prepared.get("shard"):
            raise ValueError(f"missing or mismatched first starts for {key}")
        order = (folder / cold["shard"] / "prepare-order.txt").read_text().splitlines()
        if sorted(order) != ["0", "1"]:
            raise ValueError(f"invalid order for {key}")
        if "prepare" in cold or ("abi" in prepared and not prepared.get("prepared")):
            raise ValueError(f"unexpected preparation state for {key}")
        for flag, row in zip(("0", "1"), (cold, prepared)):
            yield dict(row, prepare_enabled=flag, order=order.index(flag) + 1)


def summarize(rows):
    for api in daily.APIS:
        by_mode = [{r["package"]: r for r in rows if r["api"] == api and r["prepare_enabled"] == flag}
                   for flag in ("0", "1")]
        for mode, group in zip(("first start", "prepare"), by_mode):
            print(api, mode, len(group), "statuses", Counter(r["status"] for r in group.values()),
                  "recovered", sum(r["recovered"] for r in group.values()))
        # Do not assign zero startup time to a missing launch or a failed preparation.
        keys = [pkg for pkg, r in by_mode[1].items()
                if r.get("prepared") == "ready" and isinstance(r.get("prepare_ms"), int)
                and all(g[pkg]["recovered"] and g[pkg].get("arm64_executed")
                        and isinstance(g[pkg].get("cold_ms"), int) and g[pkg]["cold_ms"] > 0
                        for g in by_mode)]
        if keys:
            print(api, "common recoveries", len(keys), "median launch ms",
                  *(median(g[p]["cold_ms"] for p in keys) for g in by_mode),
                  "median prepare ms", median(by_mode[1][p]["prepare_ms"] for p in keys))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("digest")
    parser.add_argument("output", type=Path)
    parser.add_argument("--packages", required=True, help="space-separated daily120 subset on both images")
    args = parser.parse_args()
    rows = list(compare(args.folder, daily.manifest(True, args.packages), args.digest))
    with args.output.open("w", encoding="utf8", newline="") as out:
        fields = ("prepare_enabled", "order", *daily.COLUMNS)
        writer = csv.DictWriter(out, fields, delimiter="\t", lineterminator="\n", restval="-",
                                extrasaction="ignore")
        writer.writeheader()
        for row in rows:
            writer.writerow({k: v for k, v in row.items() if v is not None})
    summarize(rows)


if __name__ == "__main__":
    main()
