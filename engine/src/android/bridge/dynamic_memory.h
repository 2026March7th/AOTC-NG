/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_DYNAMIC_MEMORY_H
#define AOTC_DYNAMIC_MEMORY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>

/* AArch64 Linux ABI. Call only in hybrid mode, outside the ELF window.
   A false return leaves the request to the existing compatibility layer. */
enum { DYN_UNMAP = 215, DYN_REMAP = 216, DYN_MAP = 222, DYN_PROTECT = 226, DYN_ADVISE = 233 };
bool dynamic_memory(long nr, const uint64_t args[6], bool libc_call, long* result);

/* A copy, never a pointer into memory which the application can replace.
   Writable code is fetched one instruction at a time. */
typedef struct {
    uint64_t pc, generation, link_epoch;
    size_t count;
    bool writable;
    uint32_t words[64];
} DynamicImage;
bool dynamic_fetch(uint64_t pc, DynamicImage* image);
bool dynamic_executable(uint64_t pc);
/* An ELF page in the bridge window whose protection the guest changed:
   its bytes may be rewritten and executed (packers decrypt in place). */
bool dynamic_track(uint64_t address, uint64_t length, int prot);
void dynamic_untrack(uint64_t address, uint64_t length);
/* True if any byte intersects a tracked range, including non-executable pages. */
bool dynamic_tracked(uint64_t address, uint64_t size);
bool dynamic_same(const DynamicImage* a, const DynamicImage* b);

/* RX links need the epoch alone. Mutable links must additionally check
   the word under the same lock that protects mapping replacement. */
extern _Atomic uint64_t dynamic_epoch;
bool dynamic_word_matches(uint64_t pc, uint64_t epoch, uint32_t word);
size_t dynamic_words(uint64_t pc, uint64_t epoch, uint32_t* words, size_t capacity);

/* Whether a guest range lies inside one tracked readable mapping. */
bool dynamic_contains(uint64_t address, uint64_t size);
/* The tracked readable span holding address, with its bounds. */
bool dynamic_region(uint64_t address, uint64_t* lo, uint64_t* hi);
#endif
