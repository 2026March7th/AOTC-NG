"""Compare app observations on matched, freshly booted translator images.

Probe initialization, an ARM64 install, a mapped library, and a dispatch
counter are separate evidence. Other runtimes do not expose AOTC counters.
"""
import argparse
import csv
from pathlib import Path
import re
import sys

import daily_matrix as daily
import suite

MODES = ("aotc", "ndk", "houdini")
FIELDS = ("api", "package", "version", "mode", "shard", "order", "probes_ok", "probe_status", "matched",
          "status", "abi", "mapped", "opened", "tapped", "recovered", "crash", "anr",
          "feature_changed", "media_progress_ms", "listening_observed", "translation_observed",
          "display_ms", "cold_ms", "prepare_ms", "aot_dispatches", "jit_dispatches",
          "bridge_errors", "bridge_sha256")


def collect(folder, apps, digest):
    if not re.fullmatch("[0-9a-f]{64}", digest):
        raise ValueError("expected the AOTC bridge digest")
    records = daily.read_results(folder, include_timings=False)
    expected = {(api, a["package"]): a for api in daily.APIS for a in apps}
    assigned = {}
    errors = []
    for shard in sorted(folder.glob("store-*")):
        try:
            api, problems = suite.compare(shard, lambda row: None, digest)
        except FileNotFoundError as exc:
            # ADB may disconnect before a translator is mounted. Preserve
            # completed rows, but exclude the entire shard from comparisons.
            api = (shard / "props.txt").read_text().splitlines()[1]
            problems = [f"missing {Path(exc.filename).name}"]
        errors.extend(f"{shard.name}: {msg}" for msg in problems)
        order = (shard / "order.txt").read_text().split()
        before = (shard / "before-ndk.txt").read_text().split()
        if len(before) != 2 or not re.fullmatch("[0-9a-f]{64}", before[0]) or before[1] != "/system/lib64/libndk_translation.so":
            raise ValueError("unverified stock translator")
        hashes = dict(ndk=before[0])
        for mode, name, sha in (("aotc", "mount.txt", digest), ("houdini", "houdini-mount.txt", suite.HOUDINI)):
            if (shard / name).is_file():
                if (shard / name).read_text().strip() != "Bridge mounted in emulator: " + sha:
                    raise ValueError(f"wrong {mode} binary")
                hashes[mode] = sha
        fetch = (shard / "fetch.log").read_text().splitlines()
        for line in (shard / "selection.tsv").read_text().splitlines():
            pkg, version, paired = line.split("\t")
            key = api, pkg
            if key not in expected or key in assigned or paired != "False" or version != expected[key]["version"]:
                raise ValueError(f"unexpected or repeated assignment {key}")
            app = expected[key]
            verified = f"{pkg} {app['abis']} {app['sha256']}" in fetch
            assigned[key] = shard.name, order, hashes, problems, verified

    rows = []
    for (api, pkg), app in sorted(expected.items()):
        group = []
        for mode in MODES:
            row = records.pop((mode, pkg, api), None)
            meta = assigned.get((api, pkg))
            if not row:
                errors.append(f"missing {api} {pkg} {mode}")
                group.append(dict(api=api, package=pkg, version=app["version"], mode=mode, status="missing"))
                continue
            if not meta or row["shard"] != meta[0] or row["version"] != app["version"]:
                raise ValueError(f"unmatched {api} {pkg} {mode}")
            shard, order, hashes, problems, verified = meta
            if verified != (row["status"] != "unavailable"):
                raise ValueError(f"inconsistent download {shard} {pkg}")
            if not verified:
                errors.append(f"unavailable {api} {pkg} {mode}")
            if daily.recovered(row) and row.get("abi") != "arm64-v8a":
                raise ValueError(f"unverified ABI {shard} {pkg}")
            if mode not in hashes:
                raise ValueError(f"missing mount for recorded {mode} run")
            row.update(order=order.index(mode) + 1, probes_ok=not problems, bridge_sha256=hashes[mode],
                       probe_status=problems[0] if problems else "complete",
                       recovered=daily.recovered(row))
            if pkg == "com.xs.fm":
                row["listening_observed"] = daily.listening_observed(row)
            if pkg == daily.TRANSLATE[0]:
                row["translation_observed"] = daily.translation_observed(row)
            group.append(row)
        # Retain genuine crashes and ANRs as outcomes. A broken fixture,
        # missing log or an install failure cannot establish a comparison.
        matched = all(r.get("probes_ok") and r.get("abi") == "arm64-v8a"
                      and r["status"] not in {"missing-log", "driver-error", "install", "wrong-abi", "unavailable"}
                      and type(r.get("anr")) is bool and type(r.get("crash")) is bool for r in group)
        if not matched:
            errors.append(f"unmatched {api} {pkg}")
        rows.extend(dict(r, matched=matched) for r in group)
    if records:
        raise ValueError(f"unexpected record {next(iter(records))}")
    return rows, errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("digest")
    parser.add_argument("output", type=Path)
    parser.add_argument("--packages", default="", help="space-separated subset of daily120, both images")
    args = parser.parse_args()
    rows, errors = collect(args.folder, daily.manifest(True, args.packages), args.digest)
    with args.output.open("w", encoding="utf-8", newline="") as out:
        writer = csv.DictWriter(out, FIELDS, delimiter="\t", lineterminator="\n")
        writer.writeheader()
        for row in rows:
            writer.writerow({k: row[k] if row.get(k) is not None else "-" for k in FIELDS})
    for msg in errors:
        print(msg, file=sys.stderr)
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main())
