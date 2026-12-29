/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Exercise the Android copy path against the pinned ScarletNX types. */
#include <assert.h>
#include <string.h>
#include "common/cpu/recompiler/loader/code_loader_int.h"
#include "common/cpu/recompiler/object/elf_object.h"
#include "android/bridge/object_image.h"

unsigned char* snx_code_at(const SnxCodeLoader* loader, uint64_t address) {
    assert(address < loader->reserved);
    return loader->base + address;
}

uint64_t snx_code_next_free(const SnxCodeLoader* loader, int r) {
    return loader->region[r].start + loader->region[r].used;
}

/* The arena already contains an older module, then bytes left by a failed
   load. BSS may precede DATA in the input but comes after it in the arena. */
int main(void) {
    unsigned char memory[192], expected[192];
    SnxCodeLoader loader = {.base = memory, .reserved = sizeof memory};
    for (int i = 0; i < SNX_CODE_REGIONS; ++i) {
        loader.region[i].start = 64 * i;
        loader.region[i].used = 3;
    }
    const uint64_t base[SNX_ELF_KINDS] = {
        [SNX_ELF_TEXT] = 8, [SNX_ELF_RODATA] = 72, [SNX_ELF_DATA] = 136, [SNX_ELF_BSS] = 172
    };
    uint64_t end[] = {60, 112, 188};
    unsigned char bytes[] = {1, 2, 3, 4, 5, 6};
    SnxLinkInput input = {.data = bytes, .size = sizeof bytes};
    Elf64_Ehdr eh = {.e_shnum = 6};
    int kinds[] = {SNX_ELF_BSS, SNX_ELF_DATA, SNX_ELF_TEXT, -1, SNX_ELF_RODATA, SNX_ELF_TEXT};
    Elf64_Shdr sh[] = {{.sh_size = 5}, {.sh_size = 1}, {.sh_size = 3, .sh_offset = 1}, {0},
                       {.sh_size = 2, .sh_offset = 4}, {0}};
    uint64_t pos[2][6] = {{0, 0, 0, 0, 1, 4}, {8, 8, 10, 0, 3, 13}};
    uint64_t addresses[2][6] = {0};
    SnxElfObject objects[2];
    for (int i = 0; i < 2; ++i)
        objects[i] = (SnxElfObject){.input = &input, .eh = &eh, .sh = sh, .kind = kinds,
                                    .address = addresses[i], .position = pos[i]};
    for (int trap = 0; trap <= 0xcc; trap += 0xcc) {
        memset(memory, 0x55, sizeof memory);
        memcpy(expected, memory, sizeof memory);
        /* Reference: fill complete spans, then overwrite each section. */
        for (int r = 0; r < 3; ++r) {
            size_t start = snx_code_next_free(&loader, r);
            memset(expected + start, r == SNX_CODE_TEXT ? trap : 0, end[r] - start);
        }
        assert(!aotc_copy_image(&loader, objects, 2, base, end, trap));
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 6; ++j) {
                if (kinds[j] < 0) continue;
                size_t at = base[kinds[j]] + pos[i][j];
                assert(addresses[i][j] == at);
                if (kinds[j] != SNX_ELF_BSS) memcpy(expected + at, bytes + sh[j].sh_offset, sh[j].sh_size);
            }
        assert(!memcmp(memory, expected, sizeof memory));
    }
    pos[1][2] = 1;
    assert(aotc_copy_image(&loader, objects, 2, base, end, 0xcc));
    pos[1][2] = UINT64_MAX;
    assert(aotc_copy_image(&loader, objects, 2, base, end, 0xcc));
    pos[1][2] = 51;
    assert(aotc_copy_image(&loader, objects, 2, base, end, 0xcc));
    end[SNX_CODE_TEXT] = 2;
    assert(aotc_copy_image(&loader, objects, 2, base, end, 0xcc));
    return 0;
}
