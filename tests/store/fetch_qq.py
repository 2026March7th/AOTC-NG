"""Fetch only the verified, original Tencent URLs for one offline test shard."""
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
import os
from pathlib import Path
import re
import subprocess
import zipfile


def fetch(app):
    package, url = app["package"], app["url"]
    if not re.fullmatch(r"[a-zA-Z0-9_]+(?:\.[a-zA-Z0-9_]+)+", package):
        raise ValueError(package)
    if not re.fullmatch(r"https://imtt\.dd\.qq\.com/[\w./?%+=&-]+", url):
        raise ValueError(url)
    target = Path("arm64-v8a") / (package + ".apk")
    target.parent.mkdir(exist_ok=True)
    result = subprocess.run(["curl", "-fsS", "--proto", "=https", "--connect-timeout", "12",
                             "--max-time", "165", "--retry", "1", "--retry-max-time", "120",
                             "--max-filesize", "980000000", "-o", str(target), url])
    if not result.returncode:
        with target.open("rb") as apk:
            digest = hashlib.file_digest(apk, "sha256").hexdigest()
        if digest == app["sha256"]:
            with zipfile.ZipFile(target) as apk:
                abis = sorted({n.split("/")[1] for n in apk.namelist()
                               if n.startswith("lib/") and n.endswith(".so")})
            if "arm64-v8a" in abis and ",".join(abis) == app["abis"] and not any(
                    a.startswith("x86") for a in abis):
                print(package, abis, digest, flush=True)
                return
    target.unlink(missing_ok=True)
    print(package, "unavailable or mismatched", flush=True)


def shard_apps(apps, shard, total, isolate):
    # Keep existing assignments stable when one package needs a separate AVD.
    if len({app["package"] for app in apps}) != len(apps):
        raise ValueError("duplicate package")
    if total < 1 or not 0 <= shard < total + bool(isolate):
        raise ValueError("invalid shard")
    if isolate and not any(app["package"] == isolate for app in apps):
        raise ValueError("unknown isolated package")
    if shard == total:
        return [app for app in apps if app["package"] == isolate]
    return [app for app in apps[shard::total] if app["package"] != isolate]


if __name__ == "__main__":
    shard, total = int(os.getenv("SHARD", "0")), int(os.getenv("TOTAL", "1"))
    with open("yingyongbao.tsv", encoding="utf-8") as file:
        apps = list(csv.DictReader(file, delimiter="\t"))
    selected = shard_apps(apps, shard, total, os.getenv("ISOLATE"))
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(fetch, selected))
    with open("selection.tsv", "w", encoding="utf-8") as file:
        for app in selected:
            print(app["package"], app["version"], False, sep="\t", file=file)
