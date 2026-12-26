"""Verify a paired cache experiment and report candidate / baseline ratios."""
import argparse
import csv
from pathlib import Path
import re
from statistics import geometric_mean, median

from cache_pair import VARIANTS, orders
from fetch_qq import manifest

PACKAGES = ("cn.missevan", "com.xs.fm", "tv.danmaku.bili")
APIS = ("36", "37")
FIELDS = "api package trial order variant ms builds hits bytes tool_sha256 bridge_sha256".split()


def check(rows, packages=PACKAGES):
    groups = {}
    hashes = {}
    for r in rows:
        key = r["api"], r["package"], r["variant"]
        pair = r["tool_sha256"], r["bridge_sha256"]
        if (not all(re.fullmatch("[0-9a-f]{64}", value) for value in pair)
                or hashes.setdefault(key[2], pair) != pair):
            raise ValueError(f"missing or inconsistent binaries for {key}")
        groups.setdefault(key, []).append(r)
    if len(groups) != len(APIS) * len(packages) * len(VARIANTS):
        raise ValueError("incomplete or unexpected comparison groups")
    result = {}
    for api in APIS:
        ratios = []
        for package in packages:
            sequence = list(orders(api + package))
            count = None
            values = []
            for variant in VARIANTS:
                samples = groups.get((api, package, variant), [])
                if [int(r["trial"]) for r in samples] != list(range(-1, 12)):
                    raise ValueError(f"incomplete trials for {api} {package} {variant}")
                size = int(samples[0]["bytes"])
                if count is None:
                    count = int(samples[0]["builds"])
                for i, r in enumerate(samples):
                    expected = (0, count) if i else (count, 0)
                    if (min(size, count, int(r["ms"])) <= 0 or int(r["bytes"]) != size
                            or (int(r["builds"]), int(r["hits"])) != expected
                            or int(r["order"]) != sequence[i].index(variant)):
                        raise ValueError(f"invalid sample for {api} {package} {variant} at {i - 1}")
                values.append((size, int(samples[0]["ms"]), median(int(r["ms"]) for r in samples[3:])))
            ratios.append([new / old for old, new in zip(*values)])
        result[api] = tuple(geometric_mean(column) for column in zip(*ratios))
    return hashes, result


def collect(folder):
    apps = manifest(True, " ".join(PACKAGES))
    for path in sorted(folder.glob("store-*/cache.tsv")):
        api = (path.parent / "props.txt").read_text().splitlines()[1]
        fetch = (path.parent / "fetch.log").read_text().splitlines()
        for app in apps:
            if f"{app['package']} {app['abis']} {app['sha256']}" not in fetch:
                raise ValueError(f"unverified APK for {api} {app['package']}")
        with path.open(encoding="utf-8", newline="") as source:
            table = csv.DictReader(source, delimiter="\t")
            if table.fieldnames != FIELDS[1:]:
                raise ValueError(f"unexpected columns in {path}")
            for row in table:
                yield dict(row, api=api)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="artifact directory or a published TSV")
    parser.add_argument("--save", type=Path, help="write checked records from the artifact directory")
    args = parser.parse_args()
    if args.source.is_dir():
        rows = list(collect(args.source))
    else:
        if args.save:
            parser.error("--save requires a directory")
        with args.source.open(encoding="utf-8", newline="") as source:
            table = csv.DictReader(source, delimiter="\t")
            if table.fieldnames != FIELDS:
                parser.error("unexpected timing columns")
            rows = list(table)
    hashes, result = check(rows)
    if args.save:
        with args.save.open("x", encoding="utf-8", newline="") as dest:
            writer = csv.DictWriter(dest, FIELDS, delimiter="\t", lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)
    for variant, pair in hashes.items():
        print(variant, "tool and bridge", *pair)
    print("API, object bytes, cold wall time (one trial), warm median wall time")
    for api, ratios in result.items():
        print(api, *(round(v, 4) for v in ratios))


if __name__ == "__main__":
    main()
