/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_PROFILE_FORMAT_H
#define AOTC_PROFILE_FORMAT_H
#include <stdint.h>
#include <stdatomic.h>

/* Android x86-64 little-endian. Corresponds to tests/store/drive.py. */
typedef struct {
    uint64_t version, pid;
    _Atomic uint64_t aot, jit, fills, builds, hits, build_ns, load_ns, recover_ns, wait_ns;
    _Atomic uint64_t fault;
    uint64_t host, address, guest, host_entry, guest_entry, elf_base, recovered, lr;
    char library[96];
    uint64_t callers[8];
    char imports[8][48];
    uint64_t source_pc;
    /* Included in jit dispatches, separate from ELF recovery fills. */
    _Atomic uint64_t dynamic_calls, dynamic_builds, dynamic_links, dynamic_changes, dynamic_ns;
} Profile;
_Static_assert(sizeof(Profile) == 752, "store profile format v4");
#endif
