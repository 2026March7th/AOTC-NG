/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_OBJECT_IMAGE_H
#define AOTC_OBJECT_IMAGE_H

#include <stdint.h>
#include <string.h>

/* Included by ScarletNX's ELF code loader. snx_elf_layout with no text
   permutation places each kind in object/section order. Track independent
   cursors because sections of different kinds can be interleaved. BSS is
   last in the data region, so the final zero fill also initializes it. */
static int aotc_copy_image(const SnxCodeLoader* loader, SnxElfObject* objects, size_t count,
                           const uint64_t* base, const uint64_t* end, int code_fill) {
    uint64_t next[SNX_CODE_REGIONS];
    for (int r = 0; r < SNX_CODE_REGIONS; ++r) {
        next[r] = snx_code_next_free(loader, r);
        if (end[r] < next[r]) return -1;
    }
    for (size_t i = 0; i < count; ++i) {
        SnxElfObject* o = &objects[i];
        for (size_t j = 0; j < o->eh->e_shnum; ++j) {
            int kind = o->kind[j];
            if (kind < 0) continue;
            int r;
            switch (kind) {
            case SNX_ELF_TEXT: r = SNX_CODE_TEXT; break;
            case SNX_ELF_RODATA: r = SNX_CODE_RODATA; break;
            case SNX_ELF_DATA:
            case SNX_ELF_BSS: r = SNX_CODE_DATA; break;
            default: return -1;
            }
            if (base[kind] > end[r] || o->position[j] > end[r] - base[kind]) return -1;
            uint64_t addr = base[kind] + o->position[j];
            uint64_t bytes = o->sh[j].sh_size;
            if (addr < next[r] || bytes > end[r] - addr) return -1;
            o->address[j] = addr;
            if (kind == SNX_ELF_BSS || !bytes) continue;

            /* Only gaps need a fill. Retried loads may reuse dirty pages. */
            if (next[r] < addr)
                memset(snx_code_at(loader, next[r]), r == SNX_CODE_TEXT ? code_fill : 0, addr - next[r]);
            memcpy(snx_code_at(loader, addr), o->input->data + o->sh[j].sh_offset, bytes);
            next[r] = addr + bytes;
        }
    }
    /* Include alignment, unused stubs, GOT slots and all BSS bytes. */
    for (int r = 0; r < SNX_CODE_REGIONS; ++r)
        if (next[r] < end[r])
            memset(snx_code_at(loader, next[r]), r == SNX_CODE_TEXT ? code_fill : 0, end[r] - next[r]);
    return 0;
}

#endif
