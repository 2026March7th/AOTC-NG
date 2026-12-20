"""Validate four matched Android CPU probes. Keep incomplete groups visible."""
import argparse
import csv
from pathlib import Path
import re
from statistics import geometric_mean, median
import sys

MODES = ("native", "ndk", "aotc", "houdini")
WORK = ("smooth", "integer", "fp64", "vector128", "memory", "zlib", "mulaw", "threads", "jni")
SAMPLES = range(12)
COLUMNS = ("api", "order", "mode", "work", "sample", "result", "wall_ns", "thread_ns")


def numeric(path):
    data = []
    for line in path.read_text().splitlines():
        if line.startswith("---------"):
            continue
        if not re.fullmatch(r"\d+ -?\d+ \d+", line):
            raise ValueError(f"unexpected record in {path.name}")
        data.append(tuple(map(int, line.split())))
    if [r[0] for r in data] != list(SAMPLES):
        raise ValueError(f"incomplete or repeated trial in {path.name}")
    return data


def measurements(folder, mode):
    data = {}
    errors = []
    try:
        wall = numeric(folder / f"timing-{mode}.txt")
        cpu = numeric(folder / f"cpu-{mode}.txt")
        if [r[:2] for r in wall] != [r[:2] for r in cpu]:
            raise ValueError(f"{mode} inconsistent timing streams")
        for (index, value, ns), (_, _, thread) in zip(wall, cpu):
            data["smooth", index] = value, ns, thread
    except (OSError, ValueError) as e:
        errors.append(str(e))
    path = folder / f"suite-{mode}.txt"
    done = False
    if path.is_file():
        for line in path.read_text().splitlines():
            if line.startswith("---------"):
                continue
            if done:
                raise ValueError(f"multiple trials in {path.name}")
            if line == "complete":
                done = True
                continue
            work, i, value, ns, thread = line.split()
            key = work, int(i)
            if work not in WORK[1:] or key in data or key[1] not in SAMPLES or int(value) < 0:
                raise ValueError(f"unexpected sample in {path.name}: {key}")
            data[key] = int(value), int(ns), int(thread)
    if not done:
        errors.append(f"{mode} missing suite completion")
    if any(min(values[1:]) <= 0 for values in data.values()):
        raise ValueError(f"{mode} non-positive duration")
    return data, errors


def compare(folder, write, digest):
    order = (folder / "order.txt").read_text().split()
    if sorted(order) != sorted(MODES):
        raise ValueError("missing or repeated mode")
    props = {(folder / f"props-{mode}.txt").read_text() for mode in MODES}
    images = {(folder / f"before-{mode}.txt").read_text() for mode in MODES}
    if len(props) != 1 or len(images) != 1:
        raise ValueError("source platform or stock bridge changed")
    if (folder / "mount.txt").read_text().strip() != "Bridge mounted in emulator: " + digest:
        raise ValueError("wrong AOTC binary")
    api = props.pop().splitlines()[1]
    groups = {}
    errors = []
    for n, mode in enumerate(order):
        data, problems = measurements(folder, mode)
        errors.extend(problems)
        groups[mode] = data
        for (work, i), values in data.items():
            write((api, n + 1, mode, work, i, *values))
    medians = []
    for work in WORK:
        if any((work, i) not in data for data in groups.values() for i in SAMPLES):
            errors.append(f"{work} incomplete")
            continue
        if any(len({data[work, i][0] for data in groups.values()}) != 1 for i in SAMPLES):
            errors.append(f"{work} result mismatch")
            continue
        times = {m: median(groups[m][work, i][1] for i in SAMPLES if i >= 2) for m in MODES}
        medians.append(times)
        print(api, work, *(round(times[m] / 1e6, 4) for m in MODES))
    if not errors:
        for other in ("native", "ndk", "houdini"):
            ratio = geometric_mean(t["aotc"] / t[other] for t in medians)
            print(api, "AOTC /", other, "wall time", round(ratio, 4))
    return api, errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("digest")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if not re.fullmatch(r"[a-f0-9]{64}", args.digest):
        parser.error("expected the SHA-256 of libaotc.so")
    seen = set()
    failures = []
    with args.output.open("w", encoding="utf8", newline="") as out:
        writer = csv.writer(out, delimiter="\t", lineterminator="\n")
        writer.writerow(COLUMNS)
        print("api workload", *MODES, "(wall time in ms)")
        for folder in sorted(args.folder.glob("store-*")):
            try:
                api, problems = compare(folder, writer.writerow, args.digest)
                if api in seen:
                    problems.append("duplicate platform")
                seen.add(api)
                failures.extend(f"{api} {p}" for p in problems)
            except (OSError, ValueError, IndexError) as e:
                failures.append(f"{folder.name} {e}")
    if seen != {"36", "37"}:
        failures.append("expected both Android 16 QPR2 and 17")
    if failures:
        sys.exit("\n".join(failures))


if __name__ == "__main__":
    main()
