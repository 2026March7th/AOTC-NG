#!/usr/bin/env python3
"""Compare the linked HLE name index with ARM64 dynamic exports (pyelftools).

Only the static HleSymbol tables are counted. A match does not prove that a
handler works. Media, graphics and other dynamic resolvers can add names.
Neither the bridge nor the reference libraries are executed.
"""
import argparse
from collections import defaultdict
import csv
import hashlib
import io
from pathlib import Path

from elftools.elf.elffile import ELFFile
from audit_guest import inspect, references
from verify_logic import GUEST, ROOT, require, system_libraries


def static_index(data):
    """Read the actual tables[] and their name relocations, not C macros."""
    elf = ELFFile(io.BytesIO(data))
    require(elf.little_endian and elf.elfclass == 64 and elf["e_machine"] == "EM_X86_64"
            and elf["e_type"] == "ET_DYN", "expected the x86-64 bridge")
    syms = elf.get_section_by_name(".symtab")
    rela = elf.get_section_by_name(".rela.dyn")
    require(syms and rela, "use the unstripped project build with RELA relocations")
    tables = syms.get_symbol_by_name("tables") or []
    require(len(tables) == 1, "ambiguous or missing HLE table list")
    start, size = tables[0]["st_value"], tables[0]["st_size"]
    require(0 < size <= 4096 and size % 8 == 0, "unexpected table list layout")
    objects = {s["st_value"]: s for s in syms.iter_symbols()
               if s["st_info"]["type"] == "STT_OBJECT" and s.name.startswith("hle_")}
    relative = {r["r_offset"]: r["r_addend"] for r in rela.iter_relocations()
                if r["r_info_type"] == 8}  # R_X86_64_RELATIVE
    result = defaultdict(list)
    for slot in range(start, start + size, 8):
        table = objects.get(relative.get(slot))
        require(table is not None, "missing HLE array relocation")
        base, length = table["st_value"], table["st_size"]
        # HleSymbol is three LP64 pointers. Every array ends in an empty name.
        require(0 < length <= len(data) and length % 24 == 0, f"bad size for {table.name}")
        for entry in range(base, base + length, 24):
            require(entry in relative, f"missing name relocation in {table.name}")
            offset = next(elf.address_offsets(relative[entry]), None)
            require(offset is not None, f"unmapped name in {table.name}")
            end = data.find(b"\0", offset, offset + 4096)
            require(end >= offset, f"unterminated name in {table.name}")
            name = data[offset:end].decode("ascii")
            require(bool(name) == (entry + 24 < base + length), f"bad terminator in {table.name}")
            if name:
                result[name].append(table.name)
    return dict(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("--bridge", type=Path, default=ROOT / "prebuilt/libaotc.so")
    parser.add_argument("--archive", type=Path, help="local reference ZIP instead of the packaged ELFs")
    args = parser.parse_args()
    data = args.bridge.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    index = static_index(data)
    names = system_libraries()
    libs = references(args.archive) if args.archive else {
        p.name: inspect(p.read_bytes(), p.name) for p in (GUEST / "lib64/arm64").glob("*.so") if p.name in names}
    with args.report.open("x", encoding="utf-8", newline="") as report:
        writer = csv.writer(report, delimiter="\t", lineterminator="\n")
        writer.writerow("library reference_sha256 exported_names static_name_matches bridge_sha256".split())
        for name in sorted(names):
            lib = libs.get(name)
            if lib is None:
                writer.writerow((name, "-", "-", "-", digest))
                continue
            exports = {symbol for symbol, _ in lib.exports}
            writer.writerow((name, lib.digest, len(exports), len(exports & index.keys()), digest))
    print(len(index), "distinct static names,", len(names & libs.keys()), "of", len(names), "libraries present")
    for name, sources in sorted(index.items()):
        if len(sources) > 1 and not (len(sources) == 2 and "hle_gles" in sources):
            print("duplicate", name, *sources)


if __name__ == "__main__":
    main()
