/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_STAGED_ELF_H
#define AOTC_STAGED_ELF_H
#include <elf.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Only an exact, read-only executable PT_LOAD can be published. Inspect
   a bounded snapshot of the first page, never arbitrary guest pointers. */
typedef struct {
    size_t start, bytes;
} StagedText;

static bool staged_text(const void* page, size_t span, size_t offset, size_t length, StagedText* out) {
    Elf64_Ehdr eh;
    if (span < 4096 || !length || offset > span || length > span - offset) return false;
    memcpy(&eh, page, sizeof eh);
    if (memcmp(eh.e_ident, ELFMAG, SELFMAG) || eh.e_ident[EI_CLASS] != ELFCLASS64 ||
        eh.e_ident[EI_DATA] != ELFDATA2LSB || eh.e_type != ET_DYN || eh.e_machine != EM_AARCH64 ||
        eh.e_ehsize != sizeof eh || eh.e_phentsize != sizeof(Elf64_Phdr) ||
        eh.e_phoff < sizeof eh || eh.e_phoff > 4096 ||
        eh.e_phnum > (4096 - eh.e_phoff) / sizeof(Elf64_Phdr)) return false;
    bool found = false;
    for (unsigned i = 0; i < eh.e_phnum; ++i) {
        Elf64_Phdr p;
        memcpy(&p, (const char*)page + eh.e_phoff + i * sizeof p, sizeof p);
        if (p.p_type != PT_LOAD || !p.p_memsz) continue;
        size_t at = p.p_vaddr;
        if (p.p_filesz > p.p_memsz || at > span || p.p_memsz > span - at ||
            ((at ^ p.p_offset) & 4095)) return false;
        if (at >= offset + length || at + p.p_memsz <= offset) continue;
        if (found || p.p_flags != (PF_R | PF_X) || (at & 3) || !p.p_filesz ||
            (at & ~(size_t)4095) != offset || (at + p.p_memsz - 1) / 4096 != (offset + length - 1) / 4096)
            return false;
        out->start = at;
        out->bytes = p.p_filesz & ~(size_t)3;
        found = out->bytes != 0;
    }
    return found;
}
#endif
