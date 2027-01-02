/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
#ifndef SNX_ANDROID_BRIDGE_H
#define SNX_ANDROID_BRIDGE_H
#include "common/cpu/aarch64/cpu.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The native bridge's core (docs/platforms/android-apps/native.md): the code window that holds the guest libraries, its dispatch
   table and static compiler, each thread's CPU state, calls from the host into guest code, and the addresses of
   host functions that guest code calls. Guest memory is the host's: every CPU has mem 0 */

bool bridge_init(const char* cache, char* error, size_t error_size);
/* Enable compiler diagnostics before bridge_init. */
void bridge_set_verbose(bool verbose);

/* size bytes of the code window for a library, aligned to align (a power of two): its guest address, 0 when the
   window is full */
uint64_t bridge_window_reserve(size_t size, size_t align);
uint64_t bridge_library_reserve(const char* path, size_t size, size_t align);
/* guest code written at address (in the window, page-aligned) from the host's bytes: readable by the compiler */
void bridge_map_code(uint64_t address, const void* code, size_t size);
/* Only read-only ELF text qualifies for hybrid-mode dispatch recovery. */
void bridge_add_code(uint64_t address, size_t size, bool immutable_text, uint64_t base, const char* library);
/* Sort and deduplicate the caller's scratch array in place. */
bool bridge_precompile(uint64_t address, size_t prefix, uint64_t* roots, size_t count, char* error, size_t capacity);
bool bridge_preparing(void);
/* Retire static translations affected by a mapping change. */
void bridge_invalidate(uint64_t address, size_t size);

/* A host function that guest code calls: handler runs with the caller's CPU (its arguments in the registers), then
   the call returns to x30. data is the handler's own. The same name gives the same address */
typedef void (*BridgeHandler)(CPU* c, void* data);
uint64_t bridge_export(const char* name, BridgeHandler handler, void* data);
/* the export at address can wait (a lock, a sleep, a read): a guest signal runs its handler while it waits */
void bridge_export_blocks(uint64_t address);
/* the name of an export's address, NULL for another address */
const char* bridge_export_name(uint64_t address);

/* the calling thread's CPU state, made with its guest stack and TLS the first time */
CPU* bridge_cpu(void);
/* the guest function at fn called with up to 8 integer arguments on this thread: its x0 */
uint64_t bridge_call(uint64_t fn, const uint64_t* args, unsigned count);

/* for the guest's signals (hle_signal.c): the address a handler returns to, which ends its run; the run of a handler
   from c's state, true at that return and false when it left through the end of a host call (c is at its end) */
uint64_t bridge_sigreturn(void);
/* the guest address whose compiled code starts nearest below host address host (a function's or a block leader's,
   in any translated module): the guest code that a host fault at host is in. 0 when none is below it. For a crash
   report: it reads the units without the lock */
uint64_t bridge_guest_of_host(uintptr_t host);
bool bridge_profile_fault(const CPU* c, uintptr_t pc, uintptr_t address);
bool bridge_run_handler(CPU* c);
#ifdef __ANDROID__
/* External mappings only. False preserves the original static/ELF path. */
bool bridge_dynamic_memory(long nr, const uint64_t args[6], bool libc_call, long* result);
/* A page protection change inside the code window: text may be rewritten in place. */
void bridge_code_protect(uint64_t address, size_t size, int prot, bool replaced);
#endif
bool bridge_in_window(uint64_t address, size_t size);
bool bridge_covers_code(uint64_t address, size_t size);
bool bridge_is_guest_code(uint64_t address);

/* the calling thread's guest stack: its lowest address and its size */
void bridge_stack(uint64_t* base, size_t* size);
/* The calling thread keeps what, which end(what) ends as the thread does, whoever made it: one of the JVM's ends with
   no call into the bridge. One what for each end: a later one replaces it, and NULL takes it back (end is not called).
   The pairs are in the heap, not in the thread-locals: a host may have freed those before end runs (Darwin does), so
   end takes all it needs from what, and a thread-local of the same is a cache that end clears only if it still holds
   it */
void bridge_thread_keep(void (*end)(void* what), void* what);
/* all the calling thread keeps ended now: as a thread that ran guest code ends */
void bridge_thread_end(void);

/* the guest's stack guard (bionic's __stack_chk_guard, TLS slot 5) */
uint64_t bridge_stack_guard(void);
#endif
