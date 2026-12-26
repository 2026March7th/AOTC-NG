"""Compare two precompilers on the same APKs in one disposable, offline AVD.

Run after start-avd.sh. Put both binary pairs in baseline/ and candidate/.
This measures process startup, APK/ELF loading and object reuse, without
running guest constructors or launching the application.
"""
import csv
import hashlib
from pathlib import Path
import random
import subprocess

from drive import sh
from fetch_qq import manifest, verified
from prepare import compile_objects, workload

VARIANTS = ("baseline", "candidate")
TMP = "/data/local/tmp"


def orders(seed):
    # One cold build, two warm-ups and ten measurements per variant.
    rng = random.Random(seed)
    for sequence in ([rng.randrange(2)], [0, 1], [0, 1] * 5):
        rng.shuffle(sequence)
        for reverse in sequence:
            yield VARIANTS[::-1] if reverse else VARIANTS


def install_tools(variant):
    target = f"{TMP}/{variant}"
    if sh(f"mkdir {target}") != "":
        raise RuntimeError(f"cannot stage {variant} in a fresh AVD")
    hashes = []
    for name in ("aotc-prepare", "libaotc.so"):
        path = Path(variant) / name
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        subprocess.run(["adb", "push", str(path), f"{target}/{name}"], check=True)
        if sh(f"sha256sum {target}/{name}").split()[:1] != [digest]:
            raise RuntimeError(f"wrong {name} on device")
        hashes.append(digest)
    if sh(f"chmod 755 {target}/aotc-prepare"):
        raise RuntimeError("cannot set executable permission")
    return hashes


def compare(package, seed, writer, hashes):
    job = workload(sh, package)
    if "status" in job:
        raise RuntimeError(job["status"])
    stages = {v: job["root"] + "/.pair-" + v for v in VARIANTS}
    for stage in stages.values():
        if sh(job["owner"] + f"mkdir -m 700 {stage} && echo ready") != "ready":
            raise RuntimeError("cache must start empty")
    count = None
    for trial, variants in enumerate(orders(seed), -1):
        for index, variant in enumerate(variants):
            stage = stages[variant]
            r = compile_objects(sh, job, stage, f"{TMP}/{variant}")
            if r["status"] != "ready":
                raise RuntimeError((package, variant, trial, r["status"]))
            if count is None:
                count = r["builds"]
            if not count or (r["builds"], r["hits"]) != ((count, 0) if trial < 0 else (0, count)):
                raise RuntimeError(f"unmatched module set or cache miss: {package} {variant} {trial} {r}")
            sizes = sh(f"stat -c %s {stage}/android-aot/*.objs").splitlines()
            if len(sizes) != count or not all(s.isdigit() for s in sizes):
                raise RuntimeError("incomplete object inventory")
            writer.writerow([package, trial, index, variant, r["ms"], r["builds"], r["hits"],
                             sum(map(int, sizes)), *hashes[variant]])


def main():
    if not Path("/.dockerenv").exists() or sh("getprop ro.kernel.qemu") != "1" or sh("id -u") != "0":
        raise RuntimeError("requires a disposable test AVD in Docker")
    api = sh("getprop ro.build.version.sdk")
    if api not in ("36", "37"):
        raise RuntimeError(api)
    selected = [line.split("\t")[0] for line in Path("selection.tsv").read_text().splitlines()]
    apps = manifest(True, " ".join(selected))
    if not selected or len(apps) != len(selected):
        raise RuntimeError("invalid APK selection")
    hashes = {v: install_tools(v) for v in VARIANTS}
    with Path("evidence/cache.tsv").open("x", encoding="utf-8", newline="") as output:
        writer = csv.writer(output, delimiter="\t", lineterminator="\n")
        writer.writerow("package trial order variant ms builds hits bytes tool_sha256 bridge_sha256".split())
        for app in apps:
            package = app["package"]
            apk = Path("arm64-v8a") / (package + ".apk")
            if not verified(apk, app) or sh("pm list packages " + package):
                raise RuntimeError("expected pinned APK and clean emulator")
            subprocess.run(["adb", "install", "--no-incremental", "--abi", "arm64-v8a", str(apk)],
                           timeout=120, check=True)
            try:
                compare(package, api + package, writer, hashes)
                output.flush()
                print("verified", package, flush=True)
            finally:
                subprocess.run(["adb", "uninstall", package], timeout=45, check=True)


if __name__ == "__main__":
    main()
