"""Compute line-review coverage from Git blobs. A changed file loses credit.

Run from the repository, after staging a batch. The inventory is generated,
never a source of credit. It excludes itself to avoid a circular digest.
"""
import argparse
import csv
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
LEDGER = "docs/review/ledger.tsv"
OUTPUT = "docs/review/inventory.tsv"
HEADER = "path blob revision lines finding fix regression".split()


def git(*args, data=None):
    return subprocess.run(["git", *args], cwd=ROOT, input=data, stdout=subprocess.PIPE,
                          check=True).stdout


def index():
    files = {}
    for entry in git("ls-files", "--stage", "-z").split(b"\0"):
        if not entry:
            continue
        info, name = entry.decode().split("\t", 1)
        mode, oid, stage = info.split()
        if stage != "0" or not mode.startswith("100"):
            raise ValueError(f"unexpected index entry for {name}")
        if name != OUTPUT:
            files[name] = oid
    # Read the exact staged bytes, including binary files, without relying on
    # checkout line endings or the platform's text encoding.
    objects = dict.fromkeys(files.values())
    raw = git("cat-file", "--batch", data="".join(f"{o}\n" for o in objects).encode())
    pos = 0
    for oid in objects:
        end = raw.index(b"\n", pos)
        actual, kind, size = raw[pos:end].decode().split()
        if actual != oid or kind != "blob":
            raise ValueError(f"invalid object {oid}")
        pos = end + 1
        objects[oid] = raw[pos:pos + int(size)]
        pos += int(size) + 1
    return {name: (oid, objects[oid]) for name, oid in files.items()}


def category(path, data):
    if b"\0" in data:
        return "binary"
    if path.endswith(".tsv"):
        return "data"
    if path.endswith(".md") or path in {"LICENSE", ".gitignore"}:
        return "documentation"
    if path.startswith("prebuilt/") and not path.endswith(".sh"):
        return "packaging"
    return "source"


def ranges(value, limit):
    result = set()
    for part in value.split(","):
        match = re.fullmatch(r"([1-9]\d*)-([1-9]\d*)", part)
        if not match:
            raise ValueError(f"invalid interval {part}")
        start, end = map(int, match.groups())
        if not start <= end <= limit:
            raise ValueError(f"interval outside 1-{limit}: {part}")
        result.update(range(start, end + 1))
    return result


def verify_history(entries):
    if not entries:
        return
    # An old branch or an orphaned object in a local clone may still
    # resolve with cat-file, even if a fresh checkout cannot find it.
    history = set(git("rev-list", "HEAD").decode("ascii").splitlines())
    missing = sorted({r["revision"] for r in entries} - history)
    if missing:
        raise ValueError("review commits outside HEAD history: " + ", ".join(missing))
    specs = [f"{r['revision']}:{r['path']}" for r in entries]
    response = git("cat-file", "--batch-check", data=("\n".join(specs) + "\n").encode())
    results = response.decode().splitlines()
    if len(results) != len(entries):
        raise ValueError("incomplete object lookup")
    for spec, record, result in zip(specs, entries, results):
        if result.split()[:2] != [record["blob"], "blob"]:
            raise ValueError(f"missing history or mismatched revision: {spec}")


def inventory(files, verify=False):
    records = csv.DictReader(files[LEDGER][1].decode("utf8").splitlines(), delimiter="\t")
    if records.fieldnames != HEADER:
        raise ValueError("invalid ledger header")
    checked = {}
    entries = list(records)
    for r in entries:
        if (None in r or not all(v and v.strip() for v in r.values()) or
                not all(re.fullmatch("[0-9a-f]{40}", r[k]) for k in ("blob", "revision"))):
            raise ValueError(f"invalid review record {r}")
        path = r["path"]
        if path not in files or files[path][0] != r["blob"]:
            print(f"historical review only: {path} {r['blob'][:10]}", file=sys.stderr)
            continue
        data = files[path][1]
        if category(path, data) == "binary":
            raise ValueError(f"binary has no reviewable lines: {path}")
        lines = ranges(r["lines"], len(data.splitlines()))
        checked.setdefault(path, set()).update(lines)
    if verify:
        verify_history(entries)
    for path, (oid, data) in files.items():
        group = category(path, data)
        size = 0 if group == "binary" else len(data.splitlines())
        covered = len(checked.get(path, ()))
        yield path, group, oid, size, covered


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="regenerate the tracked inventory")
    parser.add_argument("--check", action="store_true", help="require the staged inventory to match")
    parser.add_argument("--verify-history", action="store_true", help="check cited blobs against commits reachable from HEAD")
    args = parser.parse_args()
    if args.write and args.check:
        parser.error("choose one of --check or --write")
    rows = list(inventory(index(), args.verify_history))
    text = "path\tkind\tblob\tlines\treviewed\n" + "".join(
        "\t".join(map(str, row)) + "\n" for row in rows)
    if args.write:
        (ROOT / OUTPUT).write_bytes(text.encode("utf8"))
    if args.check and git("show", ":" + OUTPUT) != text.encode("utf8"):
        sys.exit("inventory is stale; review staged changes, regenerate and stage it")
    for group in ("source", "documentation", "packaging", "data", "binary"):
        selected = [row for row in rows if row[1] == group]
        msg = f"{group}: {len(selected)} files"
        if group != "binary":
            lines = sum(r[3] for r in selected)
            count = sum(r[4] for r in selected)
            msg += f", {count}/{lines} lines ({100*count/max(1, lines):.2f}%)"
        print(msg)


if __name__ == "__main__":
    main()
