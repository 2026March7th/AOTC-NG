/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Compare the cached-object name check with the byte-wise definition
   over every short string table, including empty and unterminated tails. */
#include "common/cpu/recompiler/object/elf_object.h"
#include <assert.h>
#include <stddef.h>
#include <string.h>

typedef struct {
    Elf64_Ehdr eh;
    Elf64_Shdr sh[3];
    Elf64_Sym sym;
    char names[8];
} Example;

static int parse(const Example* file) {
    SnxLinkInput input = {(const unsigned char*)file, sizeof *file, "name fixture"};
    SnxElfObject object;
    unsigned machine = 0, abi = 0;
    char error[256];
    int status = snx_elf_parse(&object, &input, &machine, &abi, error, sizeof error);
    snx_elf_free(&object);
    return status == 0;
}

int main(void) {
    Example file = {0};
    memcpy(file.eh.e_ident, ELFMAG, SELFMAG);
    file.eh.e_ident[EI_CLASS] = ELFCLASS64;
    file.eh.e_ident[EI_DATA] = ELFDATA2LSB;
    file.eh.e_machine = EM_X86_64;
    file.eh.e_type = ET_REL;
    file.eh.e_shoff = offsetof(Example, sh);
    file.eh.e_shnum = 3;
    file.eh.e_shentsize = sizeof(Elf64_Shdr);
    file.sh[1] = (Elf64_Shdr){.sh_type = SHT_SYMTAB, .sh_link = 2,
        .sh_offset = offsetof(Example, sym), .sh_size = sizeof file.sym, .sh_entsize = sizeof file.sym};
    file.sh[2] = (Elf64_Shdr){.sh_type = SHT_STRTAB, .sh_offset = offsetof(Example, names)};
    for (unsigned n = 0; n <= sizeof file.names; ++n) {
        file.sh[2].sh_size = n;
        for (unsigned mask = 0; mask < (1u << n); ++mask) {
            for (unsigned i = 0; i < n; ++i) file.names[i] = mask & (1u << i) ? 'a' : 0;
            for (unsigned offset = 0; offset <= n; ++offset) {
                file.sym.st_name = offset;
                assert(parse(&file) == (offset < n && memchr(file.names + offset, 0, n - offset) != NULL));
            }
        }
    }
    file.sym.st_name = UINT32_MAX;
    assert(!parse(&file));
    file.sym.st_info = ELF64_ST_INFO(STB_LOCAL, STT_SECTION);
    assert(parse(&file));
}
