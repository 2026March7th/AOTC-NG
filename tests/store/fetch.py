"""Fetch original store APKs on the runner. Never execute or publish them here."""
import csv
import hashlib
import os
from pathlib import Path
import re
import subprocess
import zipfile

MIRRORS = ("https://f-droid.org/repo/", "https://ftp.fau.de/fdroid/repo/",
           "https://mirror.cyberbits.eu/fdroid/repo/", "https://ftp.agdsn.de/fdroid/repo/")


def fetch(package, name, digest, abi):
    if name == "-":
        return
    if not re.fullmatch(r"[A-Za-z0-9_.]+", package):
        raise ValueError(package)
    if name.startswith("https://imtt.dd.qq.com/"):
        urls = [name]
    elif re.fullmatch(r"[A-Za-z0-9._-]+\.apk", name):
        urls = [mirror + name for mirror in MIRRORS]
    else:
        raise ValueError(name)
    target = Path(abi) / (package + ".apk")
    target.parent.mkdir(exist_ok=True)
    for url in urls:
        if subprocess.call(["curl", "-fsSL", "--proto", "=https", "--connect-timeout", "15",
                            "--retry", "2" if len(urls) == 1 else "0",
                            "--max-time", "65", "-o", str(target), url]):
            continue
        with target.open("rb") as apk:
            if hashlib.file_digest(apk, "sha256").hexdigest() != digest:
                continue
        with zipfile.ZipFile(target) as apk:
            abis = {f.split("/")[1] for f in apk.namelist() if f.startswith("lib/") and f.endswith(".so")}
        if abis != {abi}:
            break
        print(package, abi, sorted(abis), digest, flush=True)
        return
    target.unlink(missing_ok=True)
    print(package, abi, "unavailable or mismatched", flush=True)


if __name__ == "__main__":
    shard, total = int(os.getenv("SHARD", "0")), int(os.getenv("TOTAL", "1"))
    with open("apps.tsv", encoding="utf-8") as file:
        apps = list(csv.DictReader(file, delimiter="\t"))
    if len({x["package"] for x in apps}) != len(apps):
        raise ValueError("duplicate application")
    with open("selection.tsv", "w", encoding="utf-8") as file:
        for app in apps[:int(os.getenv("LIMIT", len(apps)))][shard::total]:
            pkg = app["package"]
            fetch(pkg, app["arm64"], app["sha256"], "arm64-v8a")
            fetch(pkg, app["x86_64"], app["native_sha256"], "x86_64")
            print(pkg, app["version"], app["x86_64"] != "-", sep="\t", file=file)
