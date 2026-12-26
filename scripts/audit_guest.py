#!/usr/bin/env python3
"""Compare packaged ARM64 ELFs with a local ZIP. Requires pyelftools.

Read metadata only. Do not extract, execute, replace or publish libraries.
Symbol names and ELF types alone cannot establish ABI compatibility.
"""
import argparse
import csv
from dataclasses import dataclass
import hashlib
import io
from pathlib import Path
import sys
import zipfile

from elftools.elf.elffile import ELFFile
from verify_logic import GUEST, system_libraries


@dataclass(frozen=True)
class Library:
    digest: str
    needed: frozenset
    exports: frozenset


def inspect(data, name):
    elf = ELFFile(io.BytesIO(data))
    if (not elf.little_endian or elf.elfclass != 64 or elf["e_machine"] != "EM_AARCH64"
            or elf["e_type"] != "ET_DYN"):
        raise ValueError(f"{name}: expected an ARM64 shared object")
    dynamic = elf.get_section_by_name(".dynamic")
    symbols = elf.get_section_by_name(".dynsym")
    if dynamic is None or symbols is None:
        raise ValueError(f"{name}: missing dynamic metadata")
    deps = frozenset(t.needed for t in dynamic.iter_tags("DT_NEEDED"))
    exports = frozenset((s.name, s["st_info"]["type"]) for s in symbols.iter_symbols()
                        if s["st_shndx"] != "SHN_UNDEF" and s["st_info"]["bind"] != "STB_LOCAL"
                        and s["st_other"]["visibility"] in {"STV_DEFAULT", "STV_PROTECTED"})
    return Library(hashlib.sha256(data).hexdigest(), deps, exports)


def references(archive):
    libs = {}
    total = 0
    with zipfile.ZipFile(archive) as source:
        for entry in source.infolist():
            name = entry.filename.rsplit("/", 1)[-1]
            if not name.endswith(".so"):
                continue
            total += entry.file_size
            if name in libs or entry.file_size > 128 << 20 or total > 1024 << 20:
                raise ValueError(f"duplicate or oversized library set at {name}")
            libs[name] = inspect(source.read(entry), name)
    if not libs:
        raise ValueError("no reference libraries")
    return libs


def compare(packaged, refs, system):
    for name in sorted(packaged.keys() | refs.keys()):
        old, new = packaged.get(name), refs.get(name)
        route = ("reference" if not old else "hle" if name in system else
                 "excluded" if name == "libnative_bridge_vdso.so" else "guest")
        match = ("reference-only" if not old else "package-only" if not new else
                 "identical" if old.digest == new.digest else "different")
        yield (name, route, match, old.digest if old else "-", new.digest if new else "-",
               len(old.exports - new.exports) if old and new else "-",
               len(new.exports - old.exports) if old and new else "-",
               ",".join(sorted(new.needed - old.needed)) if old and new else "-")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("report", type=Path)
    args = parser.parse_args()
    system = system_libraries()
    libs = {p.name: inspect(p.read_bytes(), p.name) for p in (GUEST / "lib64/arm64").glob("*.so")}
    refs = references(args.archive)
    with args.report.open("x", encoding="utf-8", newline="") as report:
        writer = csv.writer(report, delimiter="\t", lineterminator="\n")
        writer.writerow("name route match package_sha256 reference_sha256 exports_lost exports_added new_needed".split())
        writer.writerows(compare(libs, refs, system))
    print(f"Audited {len(libs)} packaged libraries and {len(refs)} references", file=sys.stderr)


if __name__ == "__main__":
    main()
