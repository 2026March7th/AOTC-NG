"""Replay observed early library order in a fresh, disposable test AVD.

The app UID builds the private objects. No root translation, app code, or
previous cache replacement. Actual cache hits are measured at launch.
"""
import csv
from pathlib import Path
import re
import time


# Baseline load order, not a list of libraries the bridge may execute.
# A later dlopen or a different load order can still require compilation.
def load_recipes(path):
    recipes = {}
    with path.open(encoding="utf-8", newline="") as data:
        rows = csv.DictReader(data, delimiter="\t")
        if rows.fieldnames != ["package", "libraries"]:
            raise ValueError("bad startup manifest")
        for row in rows:
            package = row["package"]
            libs = (row["libraries"] or "").split()
            if (None in row or not re.fullmatch(r"[A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)+", package)
                    or package in recipes or not 1 <= len(libs) <= 32 or len(set(libs)) != len(libs)
                    or any(not re.fullmatch(r"[A-Za-z0-9_+.-]{1,96}", name) for name in libs)):
                raise ValueError(f"bad startup recipe for {package}")
            recipes[package] = libs
    return recipes


STARTUP = load_recipes(Path(__file__).with_name("startup.tsv"))


def workload(sh, package):
    if package not in STARTUP:
        return {"status": "no-recipe"}
    root = f"/data/user/0/{package}/code_cache"
    uid = sh(f"stat -c %u {root}")
    if not re.fullmatch(r"[1-9][0-9]{4}", uid):
        return {"status": "no-app-uid"}
    paths = sh(f"pm path {package}").splitlines()
    base = next((p[8:] for p in paths if p.startswith("package:") and p.endswith("/base.apk")), "")
    if not re.fullmatch(r"/data/app/(?:[~a-zA-Z0-9_+=.-]+/)*[a-zA-Z0-9_.]+-[~a-zA-Z0-9_+=.-]+/base\.apk",
                        base) or "/../" in base or "/./" in base:
        return {"status": "no-base"}
    folder = base.rsplit("/", 1)[0] + "/lib/arm64"
    libs = [f"lib{item}.so" for item in STARTUP[package]]
    source = folder if sh(f"test -f {folder}/{libs[0]} && echo yes") == "yes" else base + "!/lib/arm64-v8a"
    files = " ".join(f"{source}/{lib}" for lib in libs)
    owner = f"su {uid} "
    if sh(owner + "id -u") != uid:
        return {"status": "uid-switch-failed"}
    return dict(root=root, owner=owner, files=files)


def compile_objects(sh, job, stage, tmp="/data/local/tmp"):
    start = time.monotonic()
    output = sh(job["owner"] + f"env AOTC_LAYOUT=record timeout 225 {tmp}/aotc-prepare "
                f"{tmp}/libaotc.so {stage} {job['files']}", seconds=240)
    result = {"ms": round((time.monotonic() - start) * 1000)}
    counts = re.search(r"(?m)^builds=(\d+) hits=(\d+) misses=0 guest=0\Z", output.strip())
    if not counts or output.startswith("ADB failed") or not any(map(int, counts.groups())):
        return dict(result, status="preparation-failed", error=output[-300:])
    return dict(result, status="ready", builds=int(counts[1]), hits=int(counts[2]))


def prepare(sh, package):
    job = workload(sh, package)
    if "status" in job:
        return job
    root, owner = job["root"], job["owner"]
    stage = root + "/.prepare"
    if sh(owner + f"mkdir -m 700 {stage} && echo ready") != "ready":
        return {"status": "staging-failed"}
    result = compile_objects(sh, job, stage)
    if result["status"] != "ready":
        return result
    publish = (f"test ! -e {root}/android-aot && test ! -L {root}/android-aot && "
               f"mv {stage}/android-aot {root}/android-aot && echo published")
    if sh(owner + f"sh -c '{publish}'") != "published":
        return dict(result, status="publish-failed")
    return result
