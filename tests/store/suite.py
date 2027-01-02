"""Validate four matched Android CPU probes. Keep incomplete groups visible."""
import argparse
import csv
from pathlib import Path
import re
from statistics import geometric_mean, median
import sys

# From the pinned comparison package. The runner verifies its input commit.
HOUDINI = "5c4f83b03b6f5b1159fe19d32a65677e6529b02e866f154d59d28df48da8ec7c"
MODES = ("native", "ndk", "aotc", "houdini")
WORK = ("smooth", "integer", "fp64", "vector128", "memory", "zlib", "mulaw", "threads", "jni")
SAMPLES = range(12)
COLUMNS = ("api", "order", "mode", "work", "trial", "sample", "result", "wall_ns", "thread_ns")


def numeric(path):
    data = []
    for line in path.read_text().splitlines():
        if line.startswith("---------"):
            continue
        if not re.fullmatch(r"\d+ -?\d+ \d+", line):
            raise ValueError(f"unexpected record in {path.name}")
        data.append(tuple(map(int, line.split())))
    if not data or len(data) % 12 or any(index != i % 12 or value != data[index][1] or ns <= 0
                                        for i, (index, value, ns) in enumerate(data)):
        raise ValueError(f"incomplete or inconsistent trial in {path.name}")
    return data


def measurements(folder, mode, extra):
    data = {}
    errors = []
    try:
        wall = numeric(folder / f"timing-{mode}.txt")
        cpu = numeric(folder / f"cpu-{mode}.txt")
        if [r[:2] for r in wall] != [r[:2] for r in cpu]:
            raise ValueError(f"{mode} inconsistent timing streams")
        # Legacy activity sometimes restarts. Apply report.first_trial's
        # rule, requiring complete, matching repeats, and retain each row.
        for position, ((index, value, ns), (_, _, thread)) in enumerate(zip(wall, cpu)):
            if position < 12:
                data["smooth", index] = value, ns, thread
            else:
                extra(position // 12 + 1, index, value, ns, thread)
        if len(wall) > 12:
            print(mode, "smooth trials", len(wall) // 12, "using first")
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
    return data, errors


def stock_digest(record):
    fields = record.split()
    if (len(fields) != 2 or not re.fullmatch("[0-9a-f]{64}", fields[0])
            or fields[1] != "/system/lib64/libndk_translation.so"):
        raise ValueError("unverified stock translator")
    return fields[0]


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
    if (folder / "houdini-mount.txt").read_text().strip() != "Bridge mounted in emulator: " + HOUDINI:
        raise ValueError("wrong Houdini binary")
    stock_digest(images.pop())
    props = props.pop().splitlines()
    if (len(props) < 4 or not props[0] or props[1] not in {"36", "37"}
            or not {"x86_64", "arm64-v8a"}.issubset(props[3].split(","))):
        raise ValueError("missing platform or incompatible ABI")
    api = props[1]
    groups = {}
    errors = []
    # A matching bind mount alone does not prove that the runtime started.
    # Check the suite log before reporting any ratio for this system.
    log = folder / "all-houdini.log"
    init = []
    if log.is_file():
        with log.open(encoding="utf-8", errors="replace") as stream:
            init = [line for line in stream if re.search(r"\bhoudini\s*:.*Initialize library\(version:", line)]
    if not init or not all(line.rstrip().endswith("successfully.") for line in init):
        errors.append("houdini initialization failed or unconfirmed")
    for n, mode in enumerate(order):
        for file in (f"crash-{mode}.txt", f"suite-crash-{mode}.log"):
            if (folder / file).read_text().strip():
                errors.append(f"{mode} nonempty crash log")
        if mode == "aotc":
            for stage in ("bench", "suite"):
                log = (folder / f"{stage}-aotc.log").read_text()
                if "aotc-fatal:" in log or not re.search(r"\[LOAD\] OK .*?/arm64/librender\.so", log):
                    errors.append(f"{stage} missing clean ARM64 bridge load")
        def repeated(*values):
            write((api, n + 1, mode, "smooth", *values))
        data, problems = measurements(folder, mode, repeated)
        errors.extend(problems)
        groups[mode] = data
        for (work, i), values in data.items():
            write((api, n + 1, mode, work, 1, i, *values))
    summarize(api, groups, errors)
    return api, errors


def summarize(api, groups, errors):
    medians = {}
    for work in WORK:
        if any(m not in groups or (work, i) not in groups[m] for m in MODES for i in SAMPLES):
            errors.append(f"{work} incomplete")
            continue
        # Keep the complete raw trial and associated app observations, but
        # never use invalid clocks for a workload or a platform comparison.
        invalid = [(m, i) for m in MODES for i in SAMPLES if min(groups[m][work, i][1:]) <= 0]
        if invalid:
            errors.extend(f"{m} non-positive duration at {work} sample {i}" for m, i in invalid)
            continue
        if any(len({groups[m][work, i][0] for m in MODES}) != 1 for i in SAMPLES):
            errors.append(f"{work} result mismatch")
            continue
        medians[work] = {m: tuple(median(groups[m][work, i][f] for i in SAMPLES if i >= 2)
                                  for f in (1, 2)) for m in MODES}
        print(api, work, *(round(medians[work][m][0] / 1e6, 4) for m in MODES))
    if errors:
        return
    for other in ("native", "ndk", "houdini"):
        for field, label in enumerate(("wall time", "calling thread CPU")):
            ratio = geometric_mean(t["aotc"][field] / t[other][field] for t in medians.values())
            print(api, "AOTC /", other, label, round(ratio, 4))
    for work, t in medians.items():
        relative = t["aotc"][0] / min(t["ndk"][0], t["houdini"][0])
        if relative > 1.1:
            print(api, work, "slower than faster translator by", round((relative - 1) * 100, 2), "%")


def replay(source):
    """Recompute published numbers. Only the raw logs can attest mounts and crashes."""
    reader = csv.reader(source, delimiter="\t")
    if tuple(next(reader, ())) != COLUMNS:
        raise ValueError("unexpected timing header")
    systems = {"36": {}, "37": {}}
    order = {api: {} for api in systems}
    repeats = {}
    for api, pos, mode, work, trial, index, result, wall, cpu in reader:
        trial, i, pos = int(trial), int(index), int(pos)
        values = int(result), int(wall), int(cpu)
        if (api not in systems or mode not in MODES or work not in WORK or i not in SAMPLES
                or (work != "smooth" and values[0] < 0)
                or min(values[1:]) <= 0 or not 1 <= pos <= len(MODES)
                or order[api].setdefault(pos, mode) != mode or trial < 1 or (trial > 1 and work != "smooth")):
            raise ValueError("invalid timing row or order")
        data = (systems[api].setdefault(mode, {}) if trial == 1
                else repeats.setdefault((api, mode, trial), {}))
        if (work, i) in data:
            raise ValueError("duplicate timing sample")
        data[work, i] = values
    for (api, mode, trial), data in repeats.items():
        if ((trial > 2 and (api, mode, trial - 1) not in repeats)
                or len(data) != len(SAMPLES)
                or any(systems[api].get(mode, {}).get(k, (None,))[0] != v[0] for k, v in data.items())):
            raise ValueError("incomplete or inconsistent repeated trial")
    if any(set(o.values()) != set(MODES) for o in order.values()):
        raise ValueError("expected all four modes on both images")
    for api, groups in systems.items():
        errors = []
        summarize(api, groups, errors)
        if errors:
            raise ValueError(f"{api} " + ", ".join(errors))


def shards(folder):
    """Keep incomplete shards visible, but skip adjacent artifact checksum files."""
    return sorted(p for p in folder.glob("store-*") if p.is_dir())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="raw artifact directory or published TSV with --replay")
    parser.add_argument("digest", nargs="?")
    parser.add_argument("output", type=Path, nargs="?")
    parser.add_argument("--replay", action="store_true", help="check the published arithmetic only")
    args = parser.parse_args()
    if args.replay:
        if args.digest is not None or args.output is not None:
            parser.error("--replay accepts only one timing table")
        print("api workload", *MODES, "(wall time in ms, table only)")
        try:
            with args.folder.open(encoding="utf8", newline="") as f:
                replay(f)
        except (ValueError, OSError, csv.Error) as e:
            parser.error(str(e))
        return
    if not args.output or not re.fullmatch(r"[a-f0-9]{64}", args.digest or ""):
        parser.error("expected the SHA-256 of libaotc.so")
    seen = set()
    failures = []
    with args.output.open("w", encoding="utf8", newline="") as out:
        writer = csv.writer(out, delimiter="\t", lineterminator="\n")
        writer.writerow(COLUMNS)
        print("api workload", *MODES, "(wall time in ms)")
        for folder in shards(args.folder):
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
