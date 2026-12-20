"""Fetch only the verified, original Tencent URLs for one test shard."""
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tempfile
import zipfile


def download(url, path):
    # Resume at most once on an interrupted transfer. Only a verified full
    # archive is ever moved into the directory enumerated by the driver.
    args = ["curl", "-fsS", "--proto", "=https", "--connect-timeout", "22",
            "--max-time", "210", "--max-filesize", "980000000", "-o", str(path)]
    result = subprocess.run([*args, url])
    if result.returncode in (6, 7, 18, 28, 52, 55, 56, 92):
        resume = ["--continue-at", "-"] if path.exists() and path.stat().st_size else []
        result = subprocess.run([*args, *resume, url])
    return result.returncode == 0


def verified(path, app):
    with path.open("rb") as apk:
        if hashlib.file_digest(apk, "sha256").hexdigest() != app["sha256"]:
            return False
    try:
        with zipfile.ZipFile(path) as apk:
            abis = sorted({n.split("/")[1] for n in apk.namelist()
                           if n.startswith("lib/") and n.endswith(".so")})
    except zipfile.BadZipFile:
        return False
    return ("arm64-v8a" in abis and ",".join(abis) == app["abis"]
            and not any(a.startswith("x86") for a in abis))


def fetch(app, folder=Path("arm64-v8a")):
    package, url = app["package"], app["url"]
    if not re.fullmatch(r"[a-zA-Z0-9_]+(?:\.[a-zA-Z0-9_]+)+", package):
        raise ValueError(package)
    if not re.fullmatch(r"https://imtt\.dd\.qq\.com/[\w./?%+=&-]+", url):
        raise ValueError(url)
    target = folder / (package + ".apk")
    target.parent.mkdir(exist_ok=True)
    if target.is_symlink() or not target.is_file() or not verified(target, app):
        target.unlink(missing_ok=True)
        with tempfile.TemporaryDirectory(dir=folder) as tmp:
            path = Path(tmp) / "payload"
            if not download(url, path) or not verified(path, app):
                return f"{package} unavailable or mismatched"
            path.replace(target)
    return f"{package} {app['abis']} {app['sha256']}"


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


def manifest(daily, packages="", baseline_api=""):
    path = Path(__file__).with_name("daily120.tsv" if daily else "yingyongbao.tsv")
    with path.open(encoding="utf-8") as file:
        apps = list(csv.DictReader(file, delimiter="\t"))
    names = {app["package"] for app in apps}
    if len(names) != len(apps) or (daily and len(names) != 120):
        raise ValueError("incomplete or duplicate manifest")
    if packages:
        wanted = set(packages.split())
        if not wanted or not wanted <= names:
            raise ValueError("unknown package selection")
        apps = [app for app in apps if app["package"] in wanted]
    if baseline_api:
        if not daily or baseline_api not in {"36", "37"}:
            raise ValueError("invalid baseline assignment")
        apps = [app for app in apps if app["baseline_api"] == baseline_api]
    return apps


if __name__ == "__main__":
    shard, total = int(os.getenv("SHARD", "0")), int(os.getenv("TOTAL", "1"))
    apps = manifest(os.getenv("AOTC_DAILY") == "1", os.getenv("AOTC_PACKAGES"), os.getenv("BASELINE_API"))
    selected = shard_apps(apps, shard, total, os.getenv("ISOLATE"))
    with ThreadPoolExecutor(3) as pool:
        # Keep each verified row intact even when several downloads finish together.
        for result in pool.map(fetch, selected):
            print(result, flush=True)
    with open("selection.tsv", "w", encoding="utf-8") as file:
        for app in selected:
            print(app["package"], app["version"], False, sep="\t", file=file)
