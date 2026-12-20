"""Correlate 0xc tombstones with the last ELF load on the crashing thread."""
import argparse
import csv
from pathlib import Path
import re

from report import read_results

HEADER = re.compile(r"\bpid: (\d+), (?:ppid: \d+, )?tid: (\d+), name: .*? >>> ([^ ]+) <<<")
FAULT = re.compile(r"\bsignal 11 \(SIGSEGV\).*fault addr 0x0*c \(read\)", re.I)
LIB = re.compile(r"\[LOAD\] OK (?:.*/)?([\w.+-]+\.so)\s*$")
FRAME = re.compile(r"#00\s+pc\s+[a-fA-F0-9]+\s+(\S+)")
FIELDS = ("api", "package", "process", "last_load", "frame")


def faults(lines, package):
    """Keep independent debuggerd streams apart, including interleaved tombstones."""
    recent = {}
    active = {}
    for line in lines:
        parts = line.split(maxsplit=4)
        if len(parts) < 5:
            continue
        thread = tuple(parts[2:4])
        if match := LIB.search(line):
            recent[thread] = match[1]
        if "DEBUG" not in parts[-1]:
            continue
        if header := HEADER.search(line):
            pid, tid, name = header.groups()
            active.pop(thread, None)
            if name.split(":", 1)[0] == package:
                active[thread] = (name, recent.get((pid, tid), "-"), False)
        elif thread in active:
            process, library, seen = active[thread]
            if FAULT.search(line):
                active[thread] = (process, library, True)
            elif frame := FRAME.search(line):
                del active[thread]
                if seen:
                    yield process, library, "snx" if frame[1] == "/memfd:snx-jit-code" else "other"


def collect(folder):
    for (mode, package, api), row in read_results(folder).items():
        if mode != "aotc":
            continue
        log = folder / row["shard"] / mode / package / "events.txt"
        if not log.is_file():
            if row.get("crash"):
                raise ValueError(f"missing crash evidence: {api} {package}")
            continue
        with log.open(encoding="utf-8") as data:
            for process, library, frame in faults(data, package):
                # The nearest entry and exact instruction are independent
                # evidence. Do not impute either from a recent library load.
                yield api, package, process, library, frame


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    rows = sorted(collect(args.folder))
    with args.output.open("w", encoding="utf8", newline="") as out:
        writer = csv.writer(out, delimiter="\t", lineterminator="\n")
        writer.writerow(FIELDS)
        writer.writerows(rows)
    print(len(rows), "matching tombstones in", len({row[1] for row in rows}), "packages")


if __name__ == "__main__":
    main()
