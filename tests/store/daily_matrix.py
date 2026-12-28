"""Summarize both systems against the pinned APKs, including absent results."""
import argparse
from collections import Counter
import csv
from pathlib import Path
import re
import sys

from fetch_qq import manifest
from report import read_results
from yingyongbao import TRANSLATE

APIS = ("36", "37")
INCOMPLETE = {"missing", "unavailable", "driver-error", "install", "wrong-abi", "missing-log", "missing-pid"}
COLUMNS = ("api", "package", "version", "status", "abi", "loaded", "opened", "background", "resumed", "same_process",
           "crash", "anr", "recovered", "tapped", "feature_changed", "playback", "audio_active", "paused",
           "played_again", "background_playing", "background_audio", "media_progress_ms", "listening_pass",
           "denied_permission_on_resume", "query_entered", "translation_error", "translation_verified",
           "translation_pass", "arm64_executed",
           "prepared", "prepare_ms", "aot_dispatches", "jit_dispatches", "jit_percent", "jit_fills", "object_hits", "backend_calls",
           "static_build_ms", "static_load_ms", "jit_ms", "compile_wait_ms", "cold_ms", "display_ms", "fault_blocks",
           "dynamic_calls", "dynamic_builds", "dynamic_links", "dynamic_changes", "dynamic_ms",
           "fault_instructions", "bridge_errors", "shard", "bridge_sha256")


def recovered(row):
    return (row["status"] in {"feature-observed", "tap-only", "no-control"}
            and all(row.get(k) is True for k in ("opened", "background", "resumed", "same_process"))
            and all(row.get(k) is False for k in ("crash", "anr")))


def listening_observed(row):
    progress = row.get("media_progress_ms")
    return (row.get("package") == "com.xs.fm" and row.get("version") == "6.8.6.32"
            and recovered(row) and type(progress) is int and progress > 0
            and all(row.get(k) is True for k in ("feature", "playback", "audio_active", "paused",
                                                "played_again", "background_playing", "background_audio")))


def listening_pass(row):
    return row.get("arm64_executed") is True and listening_observed(row)


def translation_observed(row):
    return ((row.get("package"), row.get("version")) == TRANSLATE
            and recovered(row) and row.get("translation_error", False) is False
            and all(row.get(k) is True for k in ("feature", "query_entered", "translation_verified")))


def translation_pass(row):
    return row.get("arm64_executed") is True and translation_observed(row)


def matrix(folder, records, apps, digest, baseline=False):
    expected = {(api, app["package"]): app for app in apps
                for api in ((app["baseline_api"],) if baseline else APIS)}
    if not re.fullmatch(r"[a-f0-9]{64}", digest):
        raise ValueError("expected the tested libaotc.so SHA-256")
    seen = set()
    for (mode, pkg, api), row in records.items():
        if mode != "aotc":
            continue
        key = api, pkg
        if key not in expected or row["version"] != expected[key]["version"]:
            raise ValueError(f"unrecognized APK or assignment: {key}")
        directory = folder / row["shard"]
        if (directory / "mount.txt").read_text().strip() != "Bridge mounted in emulator: " + digest:
            raise ValueError(f"wrong bridge: {key}")
        if row["status"] != "unavailable":
            fetch = (directory / "fetch.log").read_text().splitlines()
            if f"{pkg} {expected[key]['abis']} {expected[key]['sha256']}" not in fetch:
                raise ValueError(f"unverified APK: {key}")
        seen.add(key)
        result = dict(row, recovered=recovered(row), bridge_sha256=digest)
        counts = [row.get(k) for k in ("aot_dispatches", "jit_dispatches")]
        if all(isinstance(n, int) for n in counts):
            result["arm64_executed"] = row.get("abi") == "arm64-v8a" and sum(counts) > 0
        if pkg == "com.xs.fm" and "media_progress_ms" in result:
            result["listening_pass"] = listening_pass(result)
        if pkg == TRANSLATE[0] and "translation_verified" in result:
            result["translation_pass"] = translation_pass(result)
        yield result
    for api, pkg in expected.keys() - seen:
        yield dict(api=api, package=pkg, version=expected[api, pkg]["version"], status="missing")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("digest", help="expected libaotc.so SHA-256")
    parser.add_argument("output", type=Path)
    parser.add_argument("--baseline", action="store_true", help="use the original single-OS assignment")
    parser.add_argument("--packages", nargs="+", default=[], help="explicit pinned subset, never inferred from results")
    args = parser.parse_args()
    apps = manifest(True, " ".join(args.packages))
    rows = sorted(matrix(args.folder, read_results(args.folder), apps, args.digest, args.baseline),
                  key=lambda r: (r["api"], r["package"]))
    with args.output.open("w", encoding="utf8", newline="") as out:
        writer = csv.DictWriter(out, COLUMNS, delimiter="\t", lineterminator="\n",
                                extrasaction="ignore", restval="-")
        writer.writeheader()
        for row in rows:
            writer.writerow({k: v for k, v in row.items() if v is not None})
    for api in APIS:
        group = [r for r in rows if r["api"] == api]
        print(api, len(group), dict(Counter(r["status"] for r in group)))
        print({k: sum(r.get(k) is True for r in group)
               for k in ("opened", "recovered", "playback", "crash", "anr")})
        print("changed and recovered", sum(bool(r.get("recovered") and r.get("feature_changed")) for r in group),
              "ARM64 confirmed", sum(r.get("arm64_executed") is True for r in group),
              "unknown", sum("arm64_executed" not in r for r in group))
    if any(r["status"] in INCOMPLETE for r in rows):
        sys.exit("incomplete matrix, keep missing rows in the denominator")


if __name__ == "__main__":
    main()
