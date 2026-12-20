"""Add optional source ranges to scratch copies of the pinned x86 emitter.

Only the NDK core object consumes these files. Generated machine code and
object cache keys are unchanged. Fail the build on a mismatched upstream.
"""
from pathlib import Path
import sys


def once(text, anchor, replacement):
    if text.count(anchor) != 1:
        raise ValueError(f"unexpected ScarletNX emitter around {anchor!r}")
    return text.replace(anchor, replacement)


def instrument(header, source):
    # SgXIns.src survives packing and register allocation. Sample the writer
    # immediately around each live instruction, excluding glue and padding.
    header = once(header, "static inline void sgx_region_assemble(SgXAsm* a, SgX* x) {",
                  """static inline void sgx_region_assemble(SgXAsm* a, SgX* x) {
    const int trace = atomic_load_explicit(&aotc_mapping, memory_order_acquire);""")
    header = once(header, """        if (s->dead) continue;
        switch (s->kind) {
        case SGX_K_SEL: sgx_assemble_sel(a, i); break;""",
                  """        if (s->dead) continue;
        const size_t at_byte = b->n;
        switch (s->kind) {
        case SGX_K_SEL: sgx_assemble_sel(a, i); break;""")
    header = once(header, """    }
    a->next_call = NULL;
    if (x->count) x->seen.bytes += b->n - region_at;""",
                  """        if (trace && s->src >= 0 && at_byte < b->n)
            aotc_source(a->machine, s->src, at_byte, b->n);
    }
    a->next_call = NULL;
    if (x->count) x->seen.bytes += b->n - region_at;""")
    source = once(source, '#include "a64_x64.inc"', """extern _Atomic int aotc_mapping;
static void aotc_source(void*, int, size_t, size_t);
#include "a64_x64.inc" """.rstrip())
    anchor = '#include "common/cpu/recompiler/mach/mach_codegen.inc"'
    source = once(source, anchor, anchor + """
extern void aotc_source_range(uint64_t, uint64_t, size_t, size_t);
static void aotc_source(void* machine, int index, size_t first, size_t end) {
    Unit* u = (Unit*)machine;
    if (!u || !u->f || (size_t)index >= u->f->count || first < u->at0) return;
    aotc_source_range(u->f->start, snx_function_address(u->f, (size_t)index),
                      first - u->at0, end - u->at0);
}
""")
    return header, source


if __name__ == "__main__":
    build, out = map(Path, sys.argv[1:])
    header, = build.rglob("a64_x64.inc")
    source = Path("src/common/cpu/recompiler/x64/x64_codegen.c")
    h, s = instrument(header.read_text(encoding="utf8"), source.read_text(encoding="utf8"))
    (out / header.name).write_text(h, encoding="utf8")
    (out / source.name).write_text(s, encoding="utf8")
