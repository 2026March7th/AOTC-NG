/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* The guest's dynamic linker (linker.h). The formats are the ELF specification, its AArch64 supplement, and Android's
   packed relocations (DT_ANDROID_RELA, "APS2") as bionic's linker documents them */
#include "android/bridge/linker.h"
#include "android/bridge/bridge.h"
#include "android/bridge/hle.h"
#include "android/bridge/host.h"
#include "android/bridge/packed_reloc.h"
#ifdef __ANDROID__
#include "android/bridge/dynamic_memory.h"
#endif
#include "common/cpu/recompiler/object/elf_defs.h" /* the ELF names on every host, whose own may have none */
#include "common/cpu/recompiler/object/elf_hash.h"
#include "common/utilities/common.h"
#include "common/utilities/zip.h"
#include "common/platform/file.h"
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define LIBRARY_OPEN_FLAGS (O_RDONLY | O_BINARY | O_NOINHERIT)
#else
#include <unistd.h>
#define LIBRARY_OPEN_FLAGS (O_RDONLY | O_CLOEXEC)
#endif

#ifndef DT_ANDROID_RELA
#define DT_ANDROID_RELA   0x60000011
#define DT_ANDROID_RELASZ 0x60000012
#endif
#ifndef R_AARCH64_TLS_DTPMOD64
#define R_AARCH64_TLS_DTPMOD64 1028
#define R_AARCH64_TLS_DTPREL64 1029
#define R_AARCH64_TLSDESC      1031
#endif
/* LLD --use-android-relr-tags, used by Android 9/10 binaries. */
#ifndef DT_ANDROID_RELR
#define DT_ANDROID_RELR 0x6fffe000
#define DT_ANDROID_RELRSZ 0x6fffe001
#endif
#ifndef DT_RELR
#define DT_RELR   36
#define DT_RELRSZ 35
#endif

#ifndef DT_FLAGS_1
#define DT_FLAGS_1 0x6ffffffb
#endif
#ifndef DF_1_GLOBAL
#define DF_1_GLOBAL 0x2
#endif

typedef struct {
    GuestLibrary** libs;
    size_t count, capacity;
} Scope;

/* Needed only until relocation and initialization finish. Keep a private
   copy of phdrs even when the first PT_LOAD omits the ELF header. */
typedef struct {
    const Elf64_Rela *rela, *jmprel;
    const unsigned char* packed;
    const uint64_t* relr;
    size_t rela_size, jmprel_size, packed_size, relr_size, init_size, preinit_size;
    uint64_t init, init_array, preinit_array;
    struct Resolver* resolvers;
    size_t resolver_count;
    Elf64_Phdr ph[];
} LoadInfo;

#define GUEST_LIBRARY_MAGIC UINT64_C(0x534e58474c494231) /* "SNXGLIB1" */

struct GuestLibrary {
    uint64_t magic;
    char* name; /* its soname, or its file's name */
    char* path;
    uint64_t base, start, size; /* load bias, mapped start and mapped length */
    const Elf64_Dyn* dynamic;
    const Elf64_Sym* symbols;
    const char* strings;
    size_t strings_size, symbol_count, gnu_end;
    const uint32_t* hash;     /* DT_HASH */
    const uint32_t* gnu_hash; /* DT_GNU_HASH */
    GuestLibrary** needed;
    size_t needed_count;
    GuestLibrary* next;
    GuestLibrary* root; /* first dlopen that introduced this object */
    Scope tree;
    LoadInfo* load;
    bool symbolic, global;
    uint64_t phdr; /* its program headers, in guest memory */
    unsigned phnum;
    unsigned tls_module; /* its PT_TLS's module (1 on), 0 for none */
    uint64_t handle; /* guest-visible handle page, laid out as bionic's soinfo */
};

static GuestLibrary* library_alloc(void) { return snx_alloc(sizeof(GuestLibrary)); }
static void library_free(GuestLibrary* l) { free(l); }

/* The guest's dlopen handle is a page laid out as bionic's soinfo, separate
   from this loader's own node: packers rewrite the handle (mprotect then
   store) to point lookups at a decrypted image, and must not touch our
   bookkeeping. */
static uint64_t handle_alloc(void) {
    void* p = plat_mem_alloc((uint64_t)plat_mem_page());
    return p ? (uint64_t)(uintptr_t)p : 0;
}

static void handle_free(uint64_t handle) {
    if (handle) plat_mem_release((void*)(uintptr_t)handle, (uint64_t)plat_mem_page());
}

static uint64_t handle_read64(uint64_t handle, size_t offset) {
    uint64_t v = 0;
    if (handle) memcpy(&v, (const void*)(uintptr_t)(handle + offset), sizeof v);
    return v;
}

static void handle_write64(uint64_t handle, size_t offset, uint64_t v) {
    if (handle) memcpy((void*)(uintptr_t)(handle + offset), &v, sizeof v);
}

static void handle_write32(uint64_t handle, size_t offset, uint32_t v) {
    if (handle) memcpy((void*)(uintptr_t)(handle + offset), &v, sizeof v);
}

/* bionic's soinfo for this object, as its linker fills it after prelinking. */
static void handle_mirror(GuestLibrary* l, const Elf64_Rela* rela, size_t rela_size,
                          const Elf64_Rela* jmprel, size_t jmprel_size, uint64_t init,
                          uint64_t init_array, size_t init_size, uint64_t preinit_array,
                          size_t preinit_size) {
    uint64_t h = l->handle;
    if (!h) return;
    memset((void*)(uintptr_t)h, 0, plat_mem_page());
    handle_write64(h, 0x00, l->phdr);
    handle_write64(h, 0x08, l->phnum);
    handle_write64(h, 0x10, l->base);
    handle_write64(h, 0x18, l->size);
    handle_write64(h, 0x20, (uint64_t)(uintptr_t)l->dynamic);
    handle_write32(h, 0x30, 0x40000000u | (l->gnu_hash ? 0x40u : 0u));
    handle_write64(h, 0x38, (uint64_t)(uintptr_t)l->strings);
    handle_write64(h, 0x40, (uint64_t)(uintptr_t)l->symbols);
    if (l->hash) {
        handle_write64(h, 0x48, l->hash[0]);
        handle_write64(h, 0x50, l->hash[1]);
        handle_write64(h, 0x58, (uint64_t)(uintptr_t)(l->hash + 2));
        handle_write64(h, 0x60, (uint64_t)(uintptr_t)(l->hash + 2 + l->hash[0]));
    }
    if (jmprel) {
        handle_write64(h, 0x68, (uint64_t)(uintptr_t)jmprel);
        handle_write64(h, 0x70, jmprel_size / sizeof(Elf64_Rela));
    }
    if (rela) {
        handle_write64(h, 0x78, (uint64_t)(uintptr_t)rela);
        handle_write64(h, 0x80, rela_size / sizeof(Elf64_Rela));
    }
    if (preinit_array) {
        handle_write64(h, 0x88, preinit_array);
        handle_write64(h, 0x90, preinit_size / 8);
    }
    if (init_array) {
        handle_write64(h, 0x98, init_array);
        handle_write64(h, 0xa0, init_size / 8);
    }
    handle_write64(h, 0xb8, init);
    handle_write64(h, 0x100, l->base);
    handle_write64(h, 0x150, l->strings_size);
    if (l->gnu_hash) {
        const uint32_t* g = l->gnu_hash;
        const uint64_t* bloom = (const uint64_t*)(g + 4);
        const uint32_t* buckets = (const uint32_t*)(bloom + g[2]);
        handle_write64(h, 0x158, g[0]);
        handle_write64(h, 0x160, (uint64_t)(uintptr_t)buckets);
        handle_write64(h, 0x168, (uint64_t)(uintptr_t)buckets + ((uint64_t)g[0] - (uint64_t)g[1]) * 4);
        handle_write32(h, 0x170, g[2] ? g[2] - 1 : 0);
        handle_write32(h, 0x174, g[3]);
        handle_write64(h, 0x178, (uint64_t)(uintptr_t)bloom);
    }
}

static struct {
    GuestLibrary* first; /* registry in load order, including RTLD_LOCAL objects */
    GuestLibrary* last;
    /* Every loaded object, independent of the nodes' next links, so a
       corrupted link cannot steer symbol lookups into foreign memory. */
    GuestLibrary** list;
    size_t list_count, list_capacity;
    Scope globals;
    char* library_dir;
    char* extra_dir; /* AOTC-NG: guest library root (Google-official translated .so); system libs still go to HLE */
    /* A load holds it from its first look at the group to its last constructor, as bionic's linker holds its own, and
       every walk of the group takes it: a lookup on another thread waits for a load that put its library in the group
       before its relocations, or took it out again. Recursive, since a constructor looks symbols up and loads
       libraries of its own */
    pthread_mutex_t lock;
    pthread_once_t lock_once;
} g = {.lock_once = PTHREAD_ONCE_INIT};
static void group_lock_init(void) {
    pthread_mutexattr_t recursive;
    pthread_mutexattr_init(&recursive);
    pthread_mutexattr_settype(&recursive, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&g.lock, &recursive);
    pthread_mutexattr_destroy(&recursive);
}
static void group_lock(void) {
    pthread_once(&g.lock_once, group_lock_init);
    pthread_mutex_lock(&g.lock);
}
static void group_unlock(void) { pthread_mutex_unlock(&g.lock); }

static char* copy(const char* s) {
    size_t n = strlen(s) + 1;
    char* c = snx_alloc(n);
    memcpy(c, s, n);
    return c;
}

static bool linker_verbose;
void linker_set_verbose(bool verbose) {
    linker_verbose = verbose;
}

void linker_set_library_dir(const char* dir) {
    group_lock();
    free(g.library_dir);
    g.library_dir = dir ? copy(dir) : NULL;
    group_unlock();
}

/* AOTC-NG: an additional search root for real guest libraries (libsqlite.so,
 * libc++_shared.so, app-owned NDK libs).  Libraries found here are loaded and
 * recompiled by the official engine, so app imports bind to real code instead
 * of the HLE stubs.  System libraries are never taken from here: they must go
 * through HLE, because the guest's raw syscalls (svc) are not answered. */
void linker_set_extra_dir(const char* dir) {
    group_lock();
    free(g.extra_dir);
    g.extra_dir = dir ? copy(dir) : NULL;
    group_unlock();
}

static GuestLibrary* node_of_handle(const GuestLibrary* handle);

const char* linker_name(const GuestLibrary* library) {
    group_lock();
    GuestLibrary* l = node_of_handle(library);
    const char* name = l ? l->name : NULL;
    group_unlock();
    return name;
}

static const char* base_name(const char* path) {
    const char* slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/* ---- symbols ---- */

/* A symbol may be bound locally without being visible to other DSOs. */
static bool exported_symbol(const Elf64_Sym* s) {
    unsigned visibility = s->st_other & 3;
    return s->st_shndx != SHN_UNDEF && ELF64_ST_BIND(s->st_info) != STB_LOCAL &&
           (visibility == STV_DEFAULT || visibility == 3 /* STV_PROTECTED */);
}

static bool binds_locally(const GuestLibrary* l, const Elf64_Sym* s) {
    return s->st_shndx != SHN_UNDEF &&
           (l->symbolic || ELF64_ST_BIND(s->st_info) == STB_LOCAL || (s->st_other & 3) != STV_DEFAULT);
}

static bool inside_image(const GuestLibrary* l, uintptr_t at, size_t size) {
    return at >= l->start && at - l->start <= l->size && size <= l->size - (at - l->start);
}

static bool library_valid(const GuestLibrary* l) {
    if (!l || l->magic != GUEST_LIBRARY_MAGIC) return false;
    if (!l->name || !l->path || !l->size || l->start > UINT64_MAX - l->size) return false;
    if (l->gnu_hash && !inside_image(l, (uintptr_t)l->gnu_hash, 16)) return false;
    if (l->hash && !inside_image(l, (uintptr_t)l->hash, 8)) return false;
    if (l->symbols && (l->symbol_count > l->size / sizeof(Elf64_Sym) ||
                       !inside_image(l, (uintptr_t)l->symbols, l->symbol_count * sizeof(Elf64_Sym))))
        return false;
    if (l->strings && !inside_image(l, (uintptr_t)l->strings, l->strings_size)) return false;
    return true;
}

static GuestLibrary* node_of_handle(const GuestLibrary* handle) {
    uint64_t h = (uint64_t)(uintptr_t)handle;
    if (!h) return NULL;
    for (size_t i = 0; i < g.list_count; ++i) {
        GuestLibrary* l = g.list[i];
        if (l->handle == h && library_valid(l)) return l;
    }
    return NULL;
}

/* Whether the guest rewrote its handle page (bionic soinfo) since we made it. */
static bool handle_changed(const GuestLibrary* l) {
    uint64_t h = l->handle;
    if (!h) return false;
    if (handle_read64(h, 0x10) != l->base || handle_read64(h, 0x18) != l->size ||
        handle_read64(h, 0x38) != (uint64_t)(uintptr_t)l->strings ||
        handle_read64(h, 0x40) != (uint64_t)(uintptr_t)l->symbols ||
        handle_read64(h, 0x100) != l->base)
        return true;
    uint64_t nb = l->hash ? l->hash[0] : 0, nc = l->hash ? l->hash[1] : 0;
    uint64_t bucket = l->hash ? (uint64_t)(uintptr_t)(l->hash + 2) : 0;
    uint64_t chain = l->hash ? (uint64_t)(uintptr_t)(l->hash + 2 + l->hash[0]) : 0;
    return handle_read64(h, 0x48) != nb || handle_read64(h, 0x50) != nc ||
           handle_read64(h, 0x58) != bucket || handle_read64(h, 0x60) != chain;
}

/* A mapped, readable region known to hold guest memory. */
static bool guest_region(uint64_t address, uint64_t* lo, uint64_t* hi) {
#ifdef __ANDROID__
    if (dynamic_region(address, lo, hi)) return true;
#endif
    for (size_t i = 0; i < g.list_count; ++i) {
        GuestLibrary* l = g.list[i];
        if (!library_valid(l)) continue;
        if (address >= l->start && address - l->start < l->size) {
            *lo = l->start;
            *hi = l->start + l->size;
            return true;
        }
    }
    return false;
}

static bool guest_readable(uint64_t address, uint64_t size) {
    uint64_t lo, hi;
    if (!size) return true;
    if (!address || address > UINT64_MAX - size) return false;
    if (!guest_region(address, &lo, &hi)) return false;
    return address + size <= hi;
}

static bool guest_name_equals(uint64_t address, const char* name) {
    uint64_t lo, hi;
    if (!address || !guest_region(address, &lo, &hi)) return false;
    size_t remaining = (size_t)(hi - address);
    size_t n = strlen(name);
    if (n + 1 > remaining) return false;
    const char* p = (const char*)(uintptr_t)address;
    const char* zero = memchr(p, 0, remaining);
    return zero && (size_t)(zero - p) == n && !memcmp(p, name, n);
}

/* Symbol lookup through the handle's bionic soinfo tables. Pointers come from
   guest-writable memory, so every table and string is range-checked against
   regions known to be mapped before being read. */
static bool sysv_lookup(uint64_t symtab, uint64_t strtab, uint64_t nb, uint64_t nc,
                        uint64_t bucket, uint64_t chain, uint64_t load_bias, const char* name,
                        uint64_t* out) {
    if (!nb || !nc || nb > (1u << 20) || nc > (1u << 20)) return false;
    if (!guest_readable(bucket, nb * 4) || !guest_readable(chain, nc * 4) ||
        !guest_readable(symtab, nc * sizeof(Elf64_Sym)) || !guest_readable(strtab, 1))
        return false;
    const uint32_t* b = (const uint32_t*)(uintptr_t)bucket;
    const uint32_t* c = (const uint32_t*)(uintptr_t)chain;
    const Elf64_Sym* syms = (const Elf64_Sym*)(uintptr_t)symtab;
    uint32_t i = b[snx_elf_sysv_hash(name) % (uint32_t)nb];
    for (size_t left = (size_t)nc; i && i < nc && left; --left) {
        const Elf64_Sym* s = &syms[i];
        uint64_t at = strtab + (uint64_t)s->st_name;
        if (at >= strtab && guest_name_equals(at, name) && exported_symbol(s)) {
            uint64_t a = (s->st_shndx == SHN_ABS ? 0 : load_bias) + s->st_value;
            if (s->st_shndx != SHN_ABS && !guest_readable(a, 1)) return false;
            *out = a;
            return true;
        }
        uint32_t next = c[i];
        if (next == i) break;
        i = next;
    }
    return false;
}

static bool gnu_lookup_fields(uint64_t symtab, uint64_t strtab, uint64_t load_bias, uint64_t nb,
                              uint64_t symoffset, uint64_t buckets, const char* name, uint64_t* out) {
    if (!nb || !buckets || nb > (1u << 20) || !guest_readable(buckets, nb * 4)) return false;
    uint64_t h = snx_elf_gnu_hash(name);
    uint32_t idx;
    memcpy(&idx, (const void*)(uintptr_t)(buckets + (h % nb) * 4), 4);
    if (idx < symoffset) return false;
    uint64_t chain = buckets + nb * 4;
    for (size_t n = 0; n < (1u << 20); ++n, ++idx) {
        uint64_t at = chain + (uint64_t)(idx - symoffset) * 4;
        if (!guest_readable(at, 4)) return false;
        uint32_t c;
        memcpy(&c, (const void*)(uintptr_t)at, 4);
        if ((c | 1) == ((uint32_t)h | 1)) {
            uint64_t sym_at = symtab + (uint64_t)idx * sizeof(Elf64_Sym);
            if (!guest_readable(sym_at, sizeof(Elf64_Sym))) return false;
            Elf64_Sym sym;
            memcpy(&sym, (const void*)(uintptr_t)sym_at, sizeof sym);
            uint64_t name_at = strtab + (uint64_t)sym.st_name;
            if (name_at >= strtab && guest_name_equals(name_at, name) && exported_symbol(&sym)) {
                uint64_t a = (sym.st_shndx == SHN_ABS ? 0 : load_bias) + sym.st_value;
                if (sym.st_shndx != SHN_ABS && !guest_readable(a, 1)) return false;
                *out = a;
                return true;
            }
        }
        if (c & 1) break;
    }
    return false;
}

static bool handle_lookup(const GuestLibrary* l, const char* name, uint64_t* out) {
    uint64_t h = l->handle;
    if (!h) return false;
    uint64_t strtab = handle_read64(h, 0x38), symtab = handle_read64(h, 0x40);
    uint64_t load_bias = handle_read64(h, 0x100);
    if (!strtab || !symtab) return false;
    uint64_t nb = handle_read64(h, 0x48), nc = handle_read64(h, 0x50);
    uint64_t bucket = handle_read64(h, 0x58), chain = handle_read64(h, 0x60);
    if (nb && nc && bucket && chain)
        return sysv_lookup(symtab, strtab, nb, nc, bucket, chain, load_bias, name, out);
    uint64_t gnb = handle_read64(h, 0x158), gbuckets = handle_read64(h, 0x160);
    if (gnb && gbuckets) {
        uint64_t gchain = handle_read64(h, 0x168);
        uint64_t symoffset = (uint64_t)(((int64_t)(gbuckets + gnb * 4) - (int64_t)gchain) / 4);
        return gnu_lookup_fields(symtab, strtab, load_bias, gnb, symoffset, gbuckets, name, out);
    }
    return false;
}

static void list_add(GuestLibrary* l) {
    if (g.list_count == g.list_capacity) {
        g.list_capacity = g.list_capacity ? g.list_capacity * 2 : 16;
        g.list = snx_realloc(g.list, g.list_capacity * sizeof *g.list);
    }
    g.list[g.list_count++] = l;
}

/* a symbol the library defines, NULL for none */
static const Elf64_Sym* defined(const GuestLibrary* l, const char* name) {
    if (!library_valid(l)) return NULL;
    if (l->gnu_hash) {
        const uint32_t* h = l->gnu_hash;
        uint32_t buckets = h[0], offset = h[1], bloom_size = h[2], shift = h[3];
        if (!buckets || !bloom_size || shift >= 32) return NULL; /* a table of no bucket or no filter word holds no symbol */
        const uint64_t* bloom = (const uint64_t*)(h + 4);
        const uint32_t* bucket = (const uint32_t*)(bloom + bloom_size);
        const uint32_t* chain = bucket + buckets;
        uint32_t hash = snx_elf_gnu_hash(name);
        uint64_t word = bloom[(hash / 64) % bloom_size];
        if (!((word >> (hash % 64)) & (word >> ((hash >> shift) % 64)) & 1)) return NULL;
        for (size_t i = bucket[hash % buckets]; i >= offset && i && i < l->gnu_end; ++i) {
            const Elf64_Sym* s = &l->symbols[i];
            uint32_t c = chain[i - offset];
            if ((c | 1) == (hash | 1) && s->st_name < l->strings_size && exported_symbol(s) && !strcmp(l->strings + s->st_name, name))
                return s;
            if (c & 1) break;
        }
        return NULL;
    }
    if (l->hash) {
        uint32_t buckets = l->hash[0];
        if (!buckets) return NULL;
        const uint32_t *bucket = l->hash + 2, *chain = bucket + buckets;
        size_t left = l->symbol_count;
        for (uint32_t i = bucket[snx_elf_sysv_hash(name) % buckets]; i && i < l->hash[1] && left; i = chain[i], --left) {
            const Elf64_Sym* s = &l->symbols[i];
            if (s->st_name < l->strings_size && exported_symbol(s) && !strcmp(l->strings + s->st_name, name)) return s;
        }
    }
    return NULL;
}

static uint64_t symbol_address(const GuestLibrary* l, const Elf64_Sym* s) {
    return s->st_shndx == SHN_ABS ? s->st_value : l->base + s->st_value;
}

/* One breadth-first list per dlopen root. Reuse it for all relocations,
   including imports from children into their parent or a sibling. */
static void append_library(Scope* scope, GuestLibrary* lib) {
    for (size_t i = 0; i < scope->count; ++i)
        if (scope->libs[i] == lib) return;
    if (scope->count == scope->capacity) {
        scope->capacity = scope->capacity ? scope->capacity * 2 : 4;
        scope->libs = snx_realloc(scope->libs, scope->capacity * sizeof *scope->libs);
    }
    scope->libs[scope->count++] = lib;
}

static const Scope* dependency_tree(GuestLibrary* root) {
    Scope* tree = &root->tree;
    if (!tree->count) {
        append_library(tree, root);
        for (size_t i = 0; i < tree->count; ++i) {
            GuestLibrary* l = tree->libs[i];
            for (size_t j = 0; j < l->needed_count; ++j) append_library(tree, l->needed[j]);
        }
    }
    return tree;
}

static const Elf64_Sym* lookup(const Scope* scope, const char* name, const GuestLibrary** owner,
                               const GuestLibrary** after, bool skip_global) {
    for (size_t i = 0; i < scope->count; ++i) {
        const GuestLibrary* l = scope->libs[i];
        if (!library_valid(l)) continue;
        if (skip_global && l->global) continue;
        if (*after) {
            if (l == *after) *after = NULL;
            continue;
        }
        const Elf64_Sym* s = defined(l, name);
        if (s) {
            *owner = l;
            return s;
        }
    }
    return NULL;
}

static const Elf64_Sym* scoped_symbol(const GuestLibrary* caller, const char* name, bool next,
                                      const GuestLibrary** owner) {
    const GuestLibrary* after = next ? caller : NULL;
    const Elf64_Sym* s = lookup(&g.globals, name, owner, &after, false);
    if (!s && caller) s = lookup(&caller->root->tree, name, owner, &after, true);
    return s;
}

bool linker_has_handle(const GuestLibrary* library) {
    group_lock();
    bool present = node_of_handle(library) != NULL;
    group_unlock();
    return present;
}

uint64_t linker_symbol(GuestLibrary* library, const char* name) {
    uint64_t a = 0;
    group_lock();
    if (library) {
        GuestLibrary* l = node_of_handle(library);
        if (!l) {
            group_unlock();
            return 0;
        }
        if (handle_changed(l)) {
            /* The guest rewrote its soinfo (a packer's decrypted image): its
               rewritten tables replace the object's original ones. */
            if (!handle_lookup(l, name, &a)) {
                const Scope* tree = dependency_tree(l);
                for (size_t i = 0; i < tree->count && !a; ++i) {
                    GuestLibrary* d = tree->libs[i];
                    if (d == l) continue;
                    const Elf64_Sym* s = defined(d, name);
                    if (s) a = symbol_address(d, s);
                }
            }
        } else {
            const GuestLibrary *owner = NULL, *after = NULL;
            const Elf64_Sym* s = lookup(dependency_tree(l), name, &owner, &after, false);
            if (s) a = symbol_address(owner, s);
        }
    } else {
        /* ART can search all loaded JNI implementations. This is separate
           from a guest relocation or dlsym(RTLD_DEFAULT, ...). */
        for (size_t i = 0; i < g.list_count && !a; ++i) {
            GuestLibrary* l = g.list[i];
            if (!library_valid(l)) continue;
            if (handle_changed(l)) {
                uint64_t found = 0;
                if (handle_lookup(l, name, &found)) a = found;
            } else {
                const Elf64_Sym* s = defined(l, name);
                if (s) a = symbol_address(l, s);
            }
        }
    }
    group_unlock();
    return a ? a : hle_symbol(name);
}

/* A LuaJIT guest cannot execute generated ARM64 traces in a static image.
   After opening its libraries, select the VM's built-in interpreter via
   luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF). Both flags
   are zero. Never mix a state from one Lua implementation with another. */
static void open_lua_interpreted(CPU* cpu, void* data) {
    uint64_t args[] = {cpu->x[0], 0, 0};
    uint64_t open_libs = (uintptr_t)data;
    GuestLibrary* vm = linker_owner(open_libs);
    const Elf64_Sym* mode = vm ? defined(vm, "luaJIT_setmode") : NULL;
    bridge_call(open_libs, args, 1);
    if (mode) bridge_call(symbol_address(vm, mode), args, 3);
}

static uint64_t lua_open_import(uint64_t address) {
    GuestLibrary* vm = linker_owner(address);
    const Elf64_Sym* mode = vm ? defined(vm, "luaJIT_setmode") : NULL;
    if (!mode || ELF64_ST_TYPE(mode->st_info) != STT_FUNC) return address;
    char key[48];
    snprintf(key, sizeof key, "<luaL_openlibs:%llx>", (unsigned long long)address);
    uint64_t wrapper = bridge_export(key, open_lua_interpreted, (void*)(uintptr_t)address);
    return wrapper ? wrapper : address;
}

/* Resolve in the caller's ELF scope before falling back to platform adapters. */
static uint64_t resolve(GuestLibrary* l, uint32_t index, bool function, char* error, size_t error_size) {
    const Elf64_Sym* s = &l->symbols[index];
    const char* name = l->strings + s->st_name;
    if (binds_locally(l, s)) return symbol_address(l, s);
    const GuestLibrary* owner = NULL;
    const Elf64_Sym* def = scoped_symbol(l, name, false, &owner);
    uint64_t a = def ? symbol_address(owner, def) : hle_symbol(name);
    if (a && function && s->st_shndx == SHN_UNDEF && !strcmp(name, "luaL_openlibs"))
        return lua_open_import(a);
    if (!a && s->st_shndx != SHN_UNDEF) a = symbol_address(l, s);
    if (!a && ELF64_ST_BIND(s->st_info) != STB_WEAK) {
        if (function || ELF64_ST_TYPE(s->st_info) == STT_FUNC || ELF64_ST_TYPE(s->st_info) == STT_NOTYPE)
            return hle_missing(name);
        snprintf(error, error_size, "cannot locate symbol \"%s\" referenced by \"%s\"", name, l->name);
    }
    return a;
}

/* ---- relocations ---- */

/* ---- thread-local storage ----
   Each library's PT_TLS is a module of dynamic TLS, as bionic gives a dlopen'd library's: each thread gets the
   module's block (its .tdata image, then zeros for .tbss) the first time it reaches it, through a TLS descriptor's
   resolver or __tls_get_addr (hle_dl.c). Static TLS (TPREL relocations of an executable's initial-exec model) is
   not here */
enum { TLS_MODULES = 256 };
typedef struct {
    uint64_t image, filesz, memsz, align;
} TlsModule;
/* a module is written before the count that gives its number out, then read only: the count is what a thread reading
   its own TLS takes, with no lock on that path */
static TlsModule tls_modules[TLS_MODULES];
static _Atomic unsigned tls_count;
typedef struct {
    unsigned char* blocks[TLS_MODULES];
    void* raw[TLS_MODULES];
} TlsThread;
static pthread_key_t tls_key;
static pthread_once_t tls_once = PTHREAD_ONCE_INIT;
static void tls_thread_free(void* p) {
    TlsThread* t = p;
    for (unsigned i = 0; i < TLS_MODULES; ++i) free(t->raw[i]);
    free(t);
}
static int tls_error;
static void tls_init(void) { tls_error = pthread_key_create(&tls_key, tls_thread_free); }

uint64_t linker_tls_address(unsigned module, uint64_t offset) {
    if (!module || module > atomic_load_explicit(&tls_count, memory_order_acquire)) return 0;
    pthread_once(&tls_once, tls_init);
    if (tls_error) return 0;
    TlsThread* t = pthread_getspecific(tls_key);
    if (!t) {
        t = calloc(1, sizeof *t);
        if (!t) return 0;
        if (pthread_setspecific(tls_key, t)) {
            free(t);
            return 0;
        }
    }
    if (!t->blocks[module - 1]) {
        const TlsModule* m = &tls_modules[module - 1];
        uint64_t align = m->align > 16 ? m->align : 16;
        unsigned char* raw = malloc((size_t)(m->memsz + align));
        if (!raw) return 0;
        unsigned char* block = (unsigned char*)(((uintptr_t)raw + (align - 1)) & ~(uintptr_t)(align - 1));
        memcpy(block, (const void*)(uintptr_t)m->image, (size_t)m->filesz);
        memset(block + m->filesz, 0, (size_t)(m->memsz - m->filesz));
        t->raw[module - 1] = raw;
        t->blocks[module - 1] = block;
    }
    return (uint64_t)(uintptr_t)t->blocks[module - 1] + offset;
}

/* a TLS relocation's symbol: its module and its offset in the module's block (the library's own block for none) */
static bool tls_symbol(const GuestLibrary* l, uint32_t index, unsigned* module, uint64_t* value) {
    if (!index) {
        *module = l->tls_module;
        *value = 0;
        return l->tls_module != 0;
    }
    const GuestLibrary* owner = l;
    const Elf64_Sym* s = &l->symbols[index];
    if (!binds_locally(l, s)) {
        const Elf64_Sym* def = scoped_symbol(l, l->strings + s->st_name, false, &owner);
        if (def) s = def;
    }
    if (s->st_shndx == SHN_UNDEF || ELF64_ST_TYPE(s->st_info) != STT_TLS || !owner->tls_module)
        return false;
    *module = owner->tls_module;
    *value = s->st_value;
    return true;
}

typedef struct {
    GuestLibrary* l;
    char* error;
    size_t error_size;
    bool failed;
    uint64_t* targets;
    size_t count, capacity;
    struct Resolver { uint64_t slot, fn; } *resolvers;
    size_t resolver_count;
} Relocating;

static void store64(uint64_t at, uint64_t value) {
    memcpy((void*)(uintptr_t)at, &value, 8);
}

static bool contains(const GuestLibrary* l, uint64_t at, size_t size) {
    return size <= l->size && at - l->start <= l->size - size;
}

/* Determine the searchable symbol count even for GNU-only libraries. The
   final nonempty GNU bucket ends at a chain word with its low bit set. */
static bool symbol_tables(GuestLibrary* l) {
    if (!l->strings_size || !contains(l, (uintptr_t)l->strings, l->strings_size) ||
        !l->symbols || ((uintptr_t)l->symbols & 7)) return false;
    /* Some producers include non-string padding in DT_STRSZ. Retain only
       the terminated prefix, so every accepted offset has a bounded NUL. */
    while (l->strings_size && l->strings[l->strings_size - 1]) --l->strings_size;
    if (!l->strings_size) return false;
    size_t count = 0;
    if (l->hash) {
        const uint32_t* h = l->hash;
        if (((uintptr_t)h & 3) || !contains(l, (uintptr_t)h, 8) ||
            !contains(l, (uintptr_t)h, (2ULL + h[0] + h[1]) * 4)) return false;
        count = h[1];
    }
    if (l->gnu_hash) {
        const uint32_t* h = l->gnu_hash;
        if (((uintptr_t)h & 7) || !contains(l, (uintptr_t)h, 16) ||
            !contains(l, (uintptr_t)h, 16ULL + 8ULL * h[2] + 4ULL * h[0])) return false;
        const uint32_t* buckets = h + 4 + 2ULL * h[2];
        const uint32_t* chain = buckets + h[0];
        size_t last = 0;
        for (size_t i = 0; i < h[0]; ++i)
            if (buckets[i] > last) last = buckets[i];
        size_t end = h[1];
        if (last) {
            if (last < h[1]) return false;
            end = last;
            do {
                if (!contains(l, (uintptr_t)chain + (end - h[1]) * 4, 4)) return false;
            } while (!(chain[end++ - h[1]] & 1));
        }
        l->gnu_end = end;
        if (end > count) count = end;
    }
    if ((!l->hash && !l->gnu_hash) || !contains(l, (uintptr_t)l->symbols, count * sizeof *l->symbols)) return false;
    l->symbol_count = count;
    return true;
}

/* A relocated pointer can be the sole reference to a stripped callback,
   such as a RegisterNatives entry, a vtable member or an init array. */
static void add_target(Relocating* r, uint64_t fn) {
    if ((fn & 3) || !contains(r->l, fn, 4)) return;
    if (r->count == r->capacity) {
        r->capacity = r->capacity ? r->capacity * 2 : 128;
        r->targets = snx_realloc(r->targets, r->capacity * sizeof *r->targets);
    }
    r->targets[r->count++] = fn;
}

static void array_targets(Relocating* r, uint64_t at, size_t bytes) {
    for (size_t off = 0; off < bytes; off += 8) {
        uint64_t fn;
        memcpy(&fn, (const void*)(uintptr_t)(at + off), sizeof fn);
        add_target(r, fn);
    }
}

/* Android lld's .eh_frame_hdr v1: pcrel sdata4, udata4 count and
   datarel sdata4 table. Other encodings do not supply hints. */
static void unwind_targets(Relocating* r, const Elf64_Phdr* hdr) {
    uint64_t base = r->l->base + hdr->p_vaddr;
    const unsigned char* p = (const unsigned char*)(uintptr_t)base;
    if (hdr->p_filesz < 12 || !contains(r->l, base, hdr->p_filesz) ||
        memcmp(p, "\x01\x1b\x03\x3b", 4)) return;
    uint32_t count;
    memcpy(&count, p + 8, 4);
    if (count > (hdr->p_filesz - 12) / 8) return;
    for (size_t i = 0; i < count; ++i) {
        int32_t delta;
        memcpy(&delta, p + 12 + 8 * i, 4);
        add_target(r, base + (int64_t)delta);
    }
}

static bool prepare_entries(Relocating* r, const Elf64_Phdr* ph, uint64_t init,
                            uint64_t pre, size_t pre_size, uint64_t array, size_t size) {
    GuestLibrary* l = r->l;
    add_target(r, init);
    array_targets(r, pre, pre_size);
    array_targets(r, array, size);
    for (size_t i = 1; i < l->symbol_count; ++i) {
        const Elf64_Sym* s = &l->symbols[i];
        unsigned type = ELF64_ST_TYPE(s->st_info);
        if (s->st_shndx != SHN_UNDEF && (type == STT_FUNC || type == STT_GNU_IFUNC))
            add_target(r, symbol_address(l, s));
    }
    for (size_t i = 0; i < l->phnum; ++i)
        if (ph[i].p_type == 0x6474e550 /* PT_GNU_EH_FRAME */) unwind_targets(r, &ph[i]);

    uint64_t* roots = r->count ? snx_alloc(r->count * sizeof *roots) : NULL;
    bool ok = true;
    for (size_t i = 0; i < l->phnum && ok; ++i) {
        if (ph[i].p_type != PT_LOAD || !(ph[i].p_flags & PF_X) || !ph[i].p_memsz) continue;
        uint64_t at = l->base + ph[i].p_vaddr;
        size_t length = (ph[i].p_memsz + 3) & ~(size_t)3;
        if ((at & 3) || !contains(l, at, length)) {
            snprintf(r->error, r->error_size, "%s: invalid code range", l->name);
            ok = false;
            break;
        }
        size_t n = 0;
        for (size_t j = 0; j < r->count; ++j)
            if (r->targets[j] - at < length) roots[n++] = r->targets[j];
        bridge_add_code(at, length, !(ph[i].p_flags & PF_W), l->base, l->name);
        /* lld commonly puts switch tables in an earlier read-only LOAD.
           Include that prefix as data, never as executable text. Exclude
           writable segments and any preceding executable mapping. */
        uint64_t begin = at;
        for (size_t j = 0; j < l->phnum; ++j) {
            if (ph[j].p_type != PT_LOAD || ph[j].p_vaddr >= ph[i].p_vaddr) continue;
            if ((ph[j].p_flags & (PF_X | PF_W)) || ph[j].p_memsz > ph[i].p_vaddr - ph[j].p_vaddr) {
                begin = at;
                break;
            }
            uint64_t start = l->base + ph[j].p_vaddr;
            if (start < begin) begin = start;
        }
        ok = bridge_precompile(at, at - begin, roots, n, r->error, r->error_size);
    }
    free(roots);
    return ok;
}

static void apply(Relocating* r, uint64_t offset, uint64_t info, int64_t addend) {
    GuestLibrary* l = r->l;
    uint64_t at = l->base + offset;
    uint32_t type = (uint32_t)ELF64_R_TYPE(info), sym = (uint32_t)ELF64_R_SYM(info);
    if (type == R_AARCH64_NONE) return;
    if (!contains(l, at, type == R_AARCH64_TLSDESC ? 16 : 8) ||
        (sym && (!contains(l, (uintptr_t)l->symbols + sizeof(Elf64_Sym) * sym, sizeof(Elf64_Sym)) ||
                 l->symbols[sym].st_name >= l->strings_size))) {
        snprintf(r->error, r->error_size, "%s: relocation outside mapped image", l->name);
        r->failed = true;
        return;
    }
    switch (type) {
    case R_AARCH64_RELATIVE:
        store64(at, l->base + (uint64_t)addend);
        add_target(r, l->base + (uint64_t)addend);
        break;
    case R_AARCH64_GLOB_DAT:
    case R_AARCH64_JUMP_SLOT:
    case R_AARCH64_ABS64: {
        uint64_t s = resolve(l, sym, type == R_AARCH64_JUMP_SLOT, r->error, r->error_size);
        if (!s && r->error[0]) r->failed = true;
        store64(at, s ? s + (uint64_t)addend : 0);
        if (s) add_target(r, s + (uint64_t)addend);
        break;
    }
    case R_AARCH64_IRELATIVE: {
        /* Calling a resolver before the static module is ready would enter
           untranslated code. Preparation must not run guest code at all. */
        uint64_t fn = l->base + (uint64_t)addend;
        add_target(r, fn);
        r->resolvers = snx_realloc(r->resolvers, (r->resolver_count + 1) * sizeof *r->resolvers);
        r->resolvers[r->resolver_count++] = (struct Resolver){at, fn};
        break;
    }
    case R_AARCH64_TLSDESC:
    case R_AARCH64_TLS_DTPMOD64:
    case R_AARCH64_TLS_DTPREL64: {
        unsigned module;
        uint64_t value;
        if (!tls_symbol(l, sym, &module, &value)) {
            snprintf(r->error, r->error_size, "\"%s\": a TLS relocation's symbol %u has no TLS module", l->name, (unsigned)sym);
            r->failed = true;
            break;
        }
        value += (uint64_t)addend;
        if (type == R_AARCH64_TLS_DTPMOD64) {
            store64(at, module);
        } else if (type == R_AARCH64_TLS_DTPREL64) {
            store64(at, value);
        } else {
            /* the descriptor: the resolver, and its argument (the module above the offset's 48 bits) */
            store64(at, hle_symbol("__snx_tlsdesc"));
            store64(at + 8, (uint64_t)module << 48 | (value & 0xffffffffffffull));
        }
        break;
    }
    default:
        snprintf(r->error, r->error_size, "\"%s\": unknown relocation type %u", l->name, (unsigned)type);
        r->failed = true;
        break;
    }
}

static void apply_rela(Relocating* r, const Elf64_Rela* rela, size_t count) {
    for (size_t i = 0; i < count && !r->failed; ++i) apply(r, rela[i].r_offset, rela[i].r_info, rela[i].r_addend);
}

static bool packed_one(void* context, uint64_t offset, uint64_t info, int64_t addend) {
    Relocating* r = context;
    apply(r, offset, info, addend);
    return !r->failed;
}

static void apply_packed(Relocating* r, const unsigned char* p, size_t size) {
    if (!aps_relocations(p, size, r->l->size, packed_one, r) && !r->failed) {
        snprintf(r->error, r->error_size, "%s: invalid APS2 relocation stream", r->l->name);
        r->failed = true;
    }
}

/* A direct entry sets the cursor. Each following bitmap describes 63 words. */
static bool apply_relr(Relocating* r, const uint64_t* relr, size_t count) {
    GuestLibrary* l = r->l;
    uint64_t where = 0;
    for (size_t i = 0; i < count; ++i) {
        uint64_t e = relr[i];
        bool bitmap = e & 1;
        if (!bitmap) where = l->base + e;
        else if (!where) return false;
        uint64_t bits = bitmap ? e >> 1 : 1;
        while (bits) {
            uint64_t at = where + 8 * (unsigned)__builtin_ctzll(bits);
            if (!contains(l, at, 8)) return false;
            uint64_t v;
            memcpy(&v, (const void*)(uintptr_t)at, 8);
            store64(at, v + l->base);
            add_target(r, v + l->base);
            bits &= bits - 1;
        }
        where += bitmap ? 63 * 8 : 8;
    }
    return true;
}

/* ---- loading ---- */

static GuestLibrary* find_loaded(const char* path) {
    const char* name = base_name(path);
    for (size_t i = 0; i < g.list_count; ++i) {
        GuestLibrary* l = g.list[i];
        if (!library_valid(l)) continue;
        if (!strcmp(l->path, path) || !strcmp(l->name, name) || !strcmp(base_name(l->path), name)) return l;
    }
    return NULL;
}

/* a segment's access: its code is read, never run, by the host */
static int access_of(uint32_t flags) {
    return (flags & PF_R ? HOST_READ : 0) | (flags & PF_W ? HOST_READ | HOST_WRITE : 0) | (flags & PF_X ? HOST_READ : 0);
}

/* A stored APK member is a bounded slice of the archive. Keep the original
   path for DT_NEEDED and dl_iterate_phdr, and never unpack into a shared dir. */
typedef struct {
    int fd;
    uint64_t start, size;
} LibraryFile;

static bool apk_slice(LibraryFile* file, const char* archive, const char* member, bool* tried,
                      char* error, size_t error_size) {
    /* Index the same file we read, even if the package is replaced. */
#ifdef __linux__
    char descriptor[64];
    snprintf(descriptor, sizeof descriptor, "/proc/self/fd/%d", file->fd);
    archive = descriptor;
#endif
    SnxZip* zip = snx_zip_open(archive, error, error_size);
    if (!zip) return false;
    uint32_t index;
    bool ok = false;
    if (!snx_zip_find(zip, member, &index)) {
        *tried = false; /* a missing sibling may fall back to the guest root */
    } else {
        file->size = snx_zip_size(zip, index);
        uint64_t size = snx_file_size(archive);
        ok = snx_zip_stored_at(zip, index, &file->start) && file->start <= size && file->size <= size - file->start;
        if (!ok) snprintf(error, error_size, "\"%s\": invalid or compressed APK library", member);
    }
    snx_zip_close(zip);
    return ok;
}

static bool open_library_file(const char* path, LibraryFile* file, bool* tried, char* error, size_t error_size) {
    const char* sep = strstr(path, "!/");
    *tried = true;
    if (sep && (sep == path || !snx_zip_safe_name(sep + 2))) {
        snprintf(error, error_size, "invalid library path \"%s\"", path);
        return false;
    }
    char* archive = sep ? copy(path) : NULL;
    if (archive) archive[sep - path] = 0;
    const char* source = archive ? archive : path;
    bool ok = false;
    if (!snx_is_file(source)) {
        *tried = false;
    } else if ((file->fd = open(source, LIBRARY_OPEN_FLAGS)) < 0) {
        snprintf(error, error_size, "cannot open library \"%s\"", source);
    } else if (sep) {
        ok = apk_slice(file, source, sep + 2, tried, error, error_size);
        if (!ok) close(file->fd);
    } else {
        file->start = 0;
        file->size = snx_file_size(source);
        ok = true;
    }
    free(archive);
    return ok;
}

static bool read_library(const LibraryFile* file, void* out, uint64_t size, uint64_t offset) {
    return offset <= file->size && size <= file->size - offset &&
           plat_pread_fd(file->fd, out, size, file->start + offset) == (int64_t)size;
}

/* The caller has reserved and committed this exact PT_LOAD range. Map
   complete pages privately so relocations never write into the APK and
   clean pages can be shared. Edges and unaligned ZIP members still use
   bounded reads, leaving adjacent segments and zero-filled BSS intact. */
static bool load_segment(const LibraryFile* file, const GuestLibrary* l, const Elf64_Phdr* ph) {
    uint64_t at = l->base + ph->p_vaddr, size = ph->p_filesz, off = ph->p_offset;
    if (!contains(l, at, size) || off > file->size || size > file->size - off) return false;
#ifdef __ANDROID__
    size_t mask = (size_t)getpagesize() - 1;
    size_t head = (0 - at) & mask;
    uint64_t position = file->start + off;
    if (size > head && ((position ^ at) & mask) == 0) {
        size_t whole = (size - head) & ~mask;
        void* page = (void*)(uintptr_t)(at + head);
        if (whole && mmap(page, whole, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED,
                          file->fd, (off_t)(position + head)) != MAP_FAILED) {
            if (head && !read_library(file, (void*)(uintptr_t)at, head, off)) return false;
            size_t copied = head + whole;
            return size == copied ||
                   read_library(file, (void*)(uintptr_t)(at + copied), size - copied, off + copied);
        }
    }
#endif
    return read_library(file, (void*)(uintptr_t)at, size, off);
}

static bool read_header(const LibraryFile* file, Elf64_Ehdr* eh) {
    return read_library(file, eh, sizeof *eh, 0) && !memcmp(eh->e_ident, ELFMAG, SELFMAG) &&
           eh->e_ident[EI_CLASS] == ELFCLASS64 && eh->e_ident[EI_DATA] == ELFDATA2LSB &&
           eh->e_machine == EM_AARCH64 && eh->e_type == ET_DYN;
}

bool linker_is_supported(const char* path) {
    LibraryFile file;
    char error[256];
    bool tried;
    if (!path || !open_library_file(path, &file, &tried, error, sizeof error)) return false;
    Elf64_Ehdr eh;
    bool ok = read_header(&file, &eh);
    close(file.fd);
    return ok;
}

static GuestLibrary* load_file(const char* path, const LibraryFile* file, char* error, size_t error_size);

/* Load a candidate path if it exists.  *tried reports whether the file was
 * present, so the caller stops searching even when load_file() itself fails:
 * an existing-but-broken library must not silently fall through to another
 * directory.  Takes ownership of `path` and always frees it. */
static GuestLibrary* try_load_path(char* path, bool* tried, char* error, size_t error_size) {
    *tried = false;
    if (!path) return NULL;
    LibraryFile file;
    GuestLibrary* l = NULL;
    if (open_library_file(path, &file, tried, error, error_size)) {
        l = load_file(path, &file, error, error_size);
        close(file.fd);
    }
    free(path);
    return l;
}

/* a DT_NEEDED name: an HLE library (NULL, no error), the app's own, or an error */
static GuestLibrary* load_needed(const char* name, bool* hle, char* error, size_t error_size) {
    *hle = false;
    GuestLibrary* l = find_loaded(name);
    if (l) return l;

    /* A name containing '/' is a caller-supplied path, not a bare soname:
     * load it directly and never classify it as an HLE system library. */
    if (strchr(name, '/')) {
        bool tried;
        l = try_load_path(copy(name), &tried, error, error_size);
        if (tried) return l;
    } else {
        /* Route platform sonames to the guest ABI adapters. */
        if (hle_is_system_library(name)) {
            *hle = true;
            return NULL;
        }

        /* Prefer the app over the optional system guest directory. */
        const char* roots[] = {g.library_dir, g.extra_dir};
        for (size_t i = 0; i < sizeof roots / sizeof *roots; ++i) {
            if (!roots[i]) continue;
            bool tried;
            l = try_load_path(snx_format("%s/%s", roots[i], name), &tried, error, error_size);
            if (tried) return l;
        }
    }

    snprintf(error, error_size, "library \"%s\" not found", name);
    return NULL;
}

static GuestLibrary* load_file(const char* path, const LibraryFile* file, char* error, size_t error_size) {
    Elf64_Ehdr eh = {0};
    Elf64_Phdr ph[64];
    if (!read_header(file, &eh)) {
        if (memcmp(eh.e_ident, ELFMAG, SELFMAG))
            snprintf(error, error_size, "\"%s\" has no readable ELF header", path);
        else
            snprintf(error, error_size, "\"%s\" is not a 64-bit ARM shared library (class=%u machine=%u type=%u)",
                     path, eh.e_ident[EI_CLASS], eh.e_machine, eh.e_type);
        return NULL;
    }
    if (eh.e_phnum > 64 || eh.e_phentsize != sizeof(Elf64_Phdr) ||
        !read_library(file, ph, eh.e_phnum * sizeof *ph, eh.e_phoff)) {
        snprintf(error, error_size, "\"%s\" has an invalid program header table", path);
        return NULL;
    }
    uint64_t lo = UINT64_MAX, hi = 0, align = 0x10000;
    const Elf64_Phdr* dyn = NULL;
    for (unsigned i = 0; i < eh.e_phnum; ++i) {
        if (ph[i].p_type == PT_DYNAMIC) dyn = &ph[i];
        if (ph[i].p_type != PT_LOAD) continue;
        if (ph[i].p_filesz > ph[i].p_memsz || ph[i].p_offset > file->size ||
            ph[i].p_filesz > file->size - ph[i].p_offset ||
            ph[i].p_memsz > UINT64_MAX - ph[i].p_vaddr) {
            snprintf(error, error_size, "\"%s\": invalid load segment", path);
            return NULL;
        }
        if (ph[i].p_vaddr < lo) lo = ph[i].p_vaddr;
        if (ph[i].p_vaddr + ph[i].p_memsz > hi) hi = ph[i].p_vaddr + ph[i].p_memsz;
        if (ph[i].p_align > align) align = ph[i].p_align;
    }
    if (!dyn || lo >= hi || hi > UINT64_MAX - 0xffff || dyn->p_vaddr < lo ||
        dyn->p_vaddr >= hi || dyn->p_memsz > hi - dyn->p_vaddr || dyn->p_memsz < sizeof(Elf64_Dyn)) {
        snprintf(error, error_size, "\"%s\": missing PT_DYNAMIC or invalid load range", path);
        return NULL;
    }
    lo &= ~(uint64_t)0xfff;
    hi = (hi + 0xffff) & ~(uint64_t)0xffff;
    for (unsigned i = 0; i < eh.e_phnum; ++i) {
        if (ph[i].p_type != PT_TLS) continue;
        if (ph[i].p_filesz > ph[i].p_memsz || ph[i].p_vaddr < lo || ph[i].p_vaddr > hi ||
            ph[i].p_filesz > hi - ph[i].p_vaddr || ph[i].p_align > SIZE_MAX - ph[i].p_memsz ||
            ph[i].p_memsz > SIZE_MAX - 16 || (ph[i].p_align & (ph[i].p_align - 1))) {
            snprintf(error, error_size, "invalid TLS segment in %s", path);
            return NULL;
        }
    }
    uint64_t span = hi - lo, at = bridge_library_reserve(path, span, align);
    if (!at || plat_mem_commit((void*)(uintptr_t)at, span)) {
        snprintf(error, error_size, "\"%s\": no room in the code window", path);
        return NULL;
    }
    GuestLibrary* l = library_alloc();
    if (!l) {
        snprintf(error, error_size, "\"%s\": out of memory", path);
        return NULL;
    }
    memset(l, 0, sizeof *l);
    l->magic = GUEST_LIBRARY_MAGIC;
    l->base = at - lo;
    l->start = at;
    l->size = span;
    /* the program headers in its image: PT_PHDR's, else where the first segment, read from offset 0, holds them */
    l->phnum = eh.e_phnum;
    l->phdr = l->base + eh.e_phoff;
    for (unsigned i = 0; i < eh.e_phnum; ++i) {
        if (ph[i].p_type == PT_PHDR) l->phdr = l->base + ph[i].p_vaddr;
        else if (ph[i].p_type == PT_LOAD && ph[i].p_offset == 0 && i == 0)
            l->phdr = l->base + ph[i].p_vaddr + eh.e_phoff;
    }
    l->path = copy(path);
    for (unsigned i = 0; i < eh.e_phnum; ++i) {
        if (ph[i].p_type != PT_LOAD || !ph[i].p_filesz) continue;
        if (!load_segment(file, l, &ph[i])) {
            snprintf(error, error_size, "\"%s\": cannot read its segments", path);
            free(l->path);
            library_free(l);
            return NULL;
        }
    }
    /* the dynamic section */
    l->dynamic = (const Elf64_Dyn*)(uintptr_t)(l->base + dyn->p_vaddr);
    size_t entries = dyn->p_memsz / sizeof(Elf64_Dyn);
    if (l->dynamic[entries - 1].d_tag != DT_NULL) {
        size_t i = 0;
        while (i < entries && l->dynamic[i].d_tag != DT_NULL) ++i;
        if (i == entries) {
            snprintf(error, error_size, "unterminated dynamic section in %s", path);
            free(l->path);
            library_free(l);
            return NULL;
        }
    }
    const Elf64_Rela *rela = NULL, *jmprel = NULL;
    const unsigned char* packed = NULL;
    const uint64_t* relr = NULL;
    size_t rela_size = 0, jmprel_size = 0, packed_size = 0, relr_size = 0, init_size = 0, preinit_size = 0;
    uint64_t init = 0, init_array = 0, preinit_array = 0, soname = 0;
    for (const Elf64_Dyn* d = l->dynamic; d->d_tag != DT_NULL; ++d) {
        uint64_t v = d->d_un.d_val, p = l->base + v;
        switch (d->d_tag) {
        case DT_STRSZ: l->strings_size = v; break;
        case DT_STRTAB: l->strings = (const char*)(uintptr_t)p; break;
        case DT_SYMTAB: l->symbols = (const Elf64_Sym*)(uintptr_t)p; break;
        case DT_HASH: l->hash = (const uint32_t*)(uintptr_t)p; break;
        case DT_GNU_HASH: l->gnu_hash = (const uint32_t*)(uintptr_t)p; break;
        case DT_RELA: rela = (const Elf64_Rela*)(uintptr_t)p; break;
        case DT_RELASZ: rela_size = v; break;
        case DT_JMPREL: jmprel = (const Elf64_Rela*)(uintptr_t)p; break;
        case DT_PLTRELSZ: jmprel_size = v; break;
        case DT_ANDROID_RELA: packed = (const unsigned char*)(uintptr_t)p; break;
        case DT_ANDROID_RELASZ: packed_size = v; break;
        case DT_ANDROID_RELR:
        case DT_RELR: relr = (const uint64_t*)(uintptr_t)p; break;
        case DT_ANDROID_RELRSZ:
        case DT_RELRSZ: relr_size = v; break;
        case DT_INIT: init = p; break;
        case DT_INIT_ARRAY: init_array = p; break;
        case DT_INIT_ARRAYSZ: init_size = v; break;
        case DT_PREINIT_ARRAY: preinit_array = p; break;
        case DT_PREINIT_ARRAYSZ: preinit_size = v; break;
        case DT_SONAME: soname = v; break;
        case DT_FLAGS_1: l->global = (v & DF_1_GLOBAL) != 0; break;
        case DT_SYMBOLIC: l->symbolic = true; break;
        case DT_FLAGS: if (v & DF_SYMBOLIC) l->symbolic = true; break;
        default: break;
        }
    }
    if ((relr_size && (!relr || relr_size % 8 || !contains(l, (uintptr_t)relr, relr_size))) ||
        (rela_size && (!rela || rela_size % sizeof *rela || !contains(l, (uintptr_t)rela, rela_size))) ||
        (jmprel_size && (!jmprel || jmprel_size % sizeof *jmprel || !contains(l, (uintptr_t)jmprel, jmprel_size))) ||
        (packed_size && (!packed || !contains(l, (uintptr_t)packed, packed_size))) ||
        (init_size && (init_size % 8 || !contains(l, init_array, init_size))) ||
        (preinit_size && (preinit_size % 8 || !contains(l, preinit_array, preinit_size)))) {
        snprintf(error, error_size, "invalid relocation or constructor table in %s", path);
        free(l->path);
        library_free(l);
        return NULL;
    }
    if (!symbol_tables(l) || soname >= l->strings_size) {
        snprintf(error, error_size, "\"%s\": invalid dynamic symbol or string table", path);
        free(l->path);
        library_free(l);
        return NULL;
    }

    l->name = copy(soname ? l->strings + soname : base_name(path));
    l->handle = handle_alloc();
    if (!l->handle) {
        snprintf(error, error_size, "\"%s\": out of memory", path);
        free(l->name);
        free(l->path);
        library_free(l);
        return NULL;
    }
    handle_mirror(l, rela, rela_size, jmprel, jmprel_size, init, init_array, init_size, preinit_array,
                  preinit_size);

    l->load = snx_alloc(sizeof *l->load + eh.e_phnum * sizeof *ph);
    *l->load = (LoadInfo){
        .rela = rela, .jmprel = jmprel, .packed = packed, .relr = relr,
        .rela_size = rela_size, .jmprel_size = jmprel_size, .packed_size = packed_size, .relr_size = relr_size,
        .init_size = init_size, .preinit_size = preinit_size, .init = init,
        .init_array = init_array, .preinit_array = preinit_array,
    };
    memcpy(l->load->ph, ph, eh.e_phnum * sizeof *ph);
    return l;
}

static bool register_tls(GuestLibrary* l) {
    const Elf64_Phdr* ph = l->load->ph;
    /* its TLS segment, a module */
    for (unsigned i = 0; i < l->phnum; ++i)
        if (ph[i].p_type == PT_TLS && ph[i].p_memsz) {
            unsigned made = atomic_load_explicit(&tls_count, memory_order_relaxed); /* a load is the one writer */
            if (made == TLS_MODULES || l->tls_module) return false;
            tls_modules[made] = (TlsModule){l->base + ph[i].p_vaddr, ph[i].p_filesz, ph[i].p_memsz, ph[i].p_align};
            atomic_store_explicit(&tls_count, made + 1, memory_order_release);
            l->tls_module = made + 1;
        }
    return true;
}

/* Register the whole DT_NEEDED graph before resolving imports. A repeated
   edge (including a cycle) now finds the mapped object, without recursing
   into load_file or running a constructor against an unrelocated parent. */
static bool map_dependencies(GuestLibrary* root, char* error, size_t error_size) {
    GuestLibrary** tail = &root->next;
    root->root = root;
    list_add(root);
    for (GuestLibrary* l = root; l; l = l->next) {
        for (const Elf64_Dyn* d = l->dynamic; d->d_tag != DT_NULL; ++d) {
            if (d->d_tag != DT_NEEDED) continue;
            if (d->d_un.d_val >= l->strings_size) {
                snprintf(error, error_size, "invalid dependency name in %s", l->path);
                return false;
            }
            bool hle;
            GuestLibrary* n = load_needed(l->strings + d->d_un.d_val, &hle, error, error_size);
            if (hle) continue;
            if (!n) return false;
            if (!n->root) {
                n->root = root;
                *tail = n;
                tail = &n->next;
                list_add(n);
            }
            l->needed = snx_realloc(l->needed, (l->needed_count + 1) * sizeof *l->needed);
            l->needed[l->needed_count++] = n;
        }
    }
    dependency_tree(root);
    return true;
}

static bool relocate(GuestLibrary* l, char* error, size_t error_size) {
    LoadInfo* p = l->load;
    error[0] = 0;
    Relocating r = {.l = l, .error = error, .error_size = error_size};
    if (p->packed) apply_packed(&r, p->packed, p->packed_size);
    if (!r.failed && p->relr && !apply_relr(&r, p->relr, p->relr_size / 8)) {
        snprintf(error, error_size, "%s: invalid RELR entry", l->name);
        r.failed = true;
    }
    if (p->rela) apply_rela(&r, p->rela, p->rela_size / sizeof *p->rela);
    if (p->jmprel) apply_rela(&r, p->jmprel, p->jmprel_size / sizeof *p->jmprel);
    if (!r.failed)
        r.failed = !prepare_entries(&r, p->ph, p->init, p->preinit_array, p->preinit_size, p->init_array, p->init_size);
    free(r.targets);
    p->resolvers = r.resolvers;
    p->resolver_count = r.resolver_count;
    return !r.failed;
}

static void finish_relocations(GuestLibrary* l) {
    LoadInfo* p = l->load;
    const Elf64_Phdr* ph = p->ph;
    if (!bridge_preparing()) {
        const uint64_t args[] = {0};
        for (size_t i = 0; i < p->resolver_count; ++i)
            store64(p->resolvers[i].slot, bridge_call(p->resolvers[i].fn, args, 1));
    }
    free(p->resolvers);
    /* Final permissions follow relocation, including any IRELATIVE stores. */
    for (unsigned i = 0; i < l->phnum; ++i) {
        if (ph[i].p_type != PT_LOAD) continue;
        uint64_t s = (l->base + ph[i].p_vaddr) & ~(uint64_t)0xfff;
        uint64_t e = (l->base + ph[i].p_vaddr + ph[i].p_memsz + 0xfff) & ~(uint64_t)0xfff;
        plat_mem_protect((void*)(uintptr_t)s, e - s, access_of(ph[i].p_flags));
    }
    for (unsigned i = 0; i < l->phnum; ++i)
        if (ph[i].p_type == PT_GNU_RELRO) {
            uint64_t s = (l->base + ph[i].p_vaddr) & ~(uint64_t)0xfff;
            uint64_t e = (l->base + ph[i].p_vaddr + ph[i].p_memsz) & ~(uint64_t)0xfff;
            if (e > s) plat_mem_protect((void*)(uintptr_t)s, e - s, HOST_READ);
        }
}

/* Mark before descending so cycles and dlopen from a constructor cannot
   run the same initializer twice. Existing dependencies stay untouched. */
static void initialize_library(GuestLibrary* l) {
    LoadInfo* p = l->load;
    if (!p) return;
    l->load = NULL;
    for (size_t i = 0; i < l->needed_count; ++i)
        if (l->needed[i]->root == l->root) initialize_library(l->needed[i]);
    if (bridge_preparing()) {
        free(p);
        return;
    }
    /* its constructors, as bionic runs them: DT_PREINIT_ARRAY (an executable's), DT_INIT, then DT_INIT_ARRAY. Each
       gets argc, argv and envp, which a library's seldom reads */
    uint64_t args[3] = {0, 0, 0};
    for (size_t i = 0; i < p->preinit_size / 8; ++i) {
        uint64_t f;
        memcpy(&f, (const void*)(uintptr_t)(p->preinit_array + 8 * i), 8);
        if (f && f != UINT64_MAX) {
            bridge_call(f, args, 3);
        }
    }
    if (p->init) {
        bridge_call(p->init, args, 3);
    }
    for (size_t i = 0; i < p->init_size / 8; ++i) {
        uint64_t f;
        memcpy(&f, (const void*)(uintptr_t)(p->init_array + 8 * i), 8);
        if (f && f != UINT64_MAX) {
            bridge_call(f, args, 3);
        }
    }
    if (linker_verbose)
        fprintf(stderr, "scarletnx-android: loaded %s at 0x%llx\n", l->name, (unsigned long long)l->base);
    free(p);
}

static void discard_group(GuestLibrary* l) {
    while (l) {
        GuestLibrary* next = l->next;
        l->magic = 0;
        bridge_invalidate(l->start, l->size);
        free(l->load->resolvers);
        free(l->load);
        free(l->tree.libs);
        free(l->needed);
        free(l->name);
        free(l->path);
        handle_free(l->handle);
        library_free(l);
        l = next;
    }
}

/* The caller holds group_lock. No guest code runs before all new objects
   have successfully relocated and their static modules are available. */
static GuestLibrary* open_group(const char* path, bool global, bool no_load, char* error, size_t error_size) {
    GuestLibrary* root;
    if (no_load) {
        root = find_loaded(path);
        if (!root) snprintf(error, error_size, "library \"%s\" is not loaded", path);
    } else {
        bool hle;
        root = load_needed(path, &hle, error, error_size);
        if (hle) snprintf(error, error_size, "\"%s\" is a system library", path);
    }
    if (!root) return NULL;
    if (root->root) {
        if (global && !root->global) {
            root->global = true;
            append_library(&g.globals, root);
        }
        return root;
    }
    GuestLibrary* previous_last = g.last;
    size_t previous_list = g.list_count;
    if (g.last) g.last->next = root;
    else g.first = root;
    size_t previous = g.globals.count;
    unsigned previous_tls = atomic_load_explicit(&tls_count, memory_order_relaxed);
    if (!map_dependencies(root, error, error_size)) goto fail;
    for (GuestLibrary* l = root; l; l = l->next) g.last = l;
    root->global |= global;
    for (GuestLibrary* l = root; l; l = l->next) {
        if (l->global) append_library(&g.globals, l);
        if (!register_tls(l)) {
            snprintf(error, error_size, "%s: duplicate PT_TLS or exhausted TLS module table", l->name);
            goto fail;
        }
    }
    for (GuestLibrary* l = root; l; l = l->next) {
        if (!relocate(l, error, error_size)) goto fail;
    }
    for (size_t i = root->tree.count; i; --i) {
        GuestLibrary* l = root->tree.libs[i - 1];
        if (l->root == root) finish_relocations(l);
    }
    initialize_library(root);
    return root;
fail:
    if (previous_last) previous_last->next = NULL;
    else g.first = NULL;
    g.last = previous_last;
    g.list_count = previous_list;
    g.globals.count = previous;
    atomic_store_explicit(&tls_count, previous_tls, memory_order_release);
    discard_group(root);
    return NULL;
}

GuestLibrary* linker_open(const char* path, bool global, bool no_load, char* error, size_t error_size) {
    group_lock();
    GuestLibrary* l = open_group(path, global, no_load, error, error_size);
    GuestLibrary* handle = l ? (GuestLibrary*)(uintptr_t)l->handle : NULL;
    group_unlock();
    return handle;
}

GuestLibrary* linker_load(const char* path, char* error, size_t error_size) {
    return linker_open(path, false, false, error, error_size);
}

GuestLibrary* linker_load_app(const char* path, bool global, char* error, size_t error_size) {
    /* Keep selection and load under the same recursive lock. A concurrent ART
       load from another split must not change our root during DT_NEEDED. */
    if (!strchr(path, '/')) return linker_open(path, global, false, error, error_size);
    group_lock();
    char* previous = g.library_dir;
    g.library_dir = snx_dirname(path);
    GuestLibrary* l = open_group(path, global, false, error, error_size);
    if (l) free(previous);
    else {
        free(g.library_dir);
        g.library_dir = previous;
    }
    group_unlock();
    return l ? (GuestLibrary*)(uintptr_t)l->handle : NULL;
}

int linker_each(int (*fn)(void* context, uint64_t base, const char* name, uint64_t phdr, unsigned count),
                void* context) {
    int r = 0;
    group_lock();
    for (size_t i = 0; i < g.list_count && !r; ++i) {
        GuestLibrary* l = g.list[i];
        if (!library_valid(l)) continue;
        r = fn(context, l->base, l->path, l->phdr, l->phnum);
    }
    group_unlock();
    return r;
}

GuestLibrary* linker_owner(uint64_t address) {
    GuestLibrary* owner = NULL;
    group_lock();
    for (size_t i = 0; i < g.list_count && !owner; ++i) {
        GuestLibrary* l = g.list[i];
        if (!library_valid(l)) continue;
        if (address - l->start < l->size) owner = l;
    }
#ifdef __ANDROID__
    /* A packed library's rewritten handle may declare its decrypted image
       (a guest mapping) as the object's base and size. */
    for (size_t i = 0; i < g.list_count && !owner; ++i) {
        GuestLibrary* l = g.list[i];
        if (!library_valid(l) || !handle_changed(l)) continue;
        uint64_t lo = handle_read64(l->handle, 0x10);
        uint64_t size = handle_read64(l->handle, 0x18);
        if (!size || address < lo || address - lo >= size) continue;
        if (dynamic_contains(lo, size)) owner = l;
    }
#endif
    group_unlock();
    return owner;
}

uint64_t linker_caller_symbol(uint64_t caller, const char* name, bool next) {
    group_lock();
    const GuestLibrary* owner = NULL;
    const Elf64_Sym* s = scoped_symbol(linker_owner(caller), name, next, &owner);
    uint64_t a = s ? symbol_address(owner, s) : 0;
    group_unlock();
    return a ? a : hle_symbol(name);
}

bool linker_address(uint64_t address, const char** library, uint64_t* base, const char** symbol,
                    uint64_t* symbol_at) {
    group_lock();
    const GuestLibrary* l = linker_owner(address);
    if (!l) {
        group_unlock();
        return false;
    }
    *library = l->name;
    *base = l->base;
    *symbol = NULL;
    *symbol_at = 0;
    if (handle_changed(l)) {
        uint64_t h = l->handle;
        *base = handle_read64(h, 0x10);
        uint64_t load_bias = handle_read64(h, 0x100);
        uint64_t symtab = handle_read64(h, 0x40), strtab = handle_read64(h, 0x38);
        uint64_t nc = handle_read64(h, 0x50);
        if (nc > (1u << 20)) nc = 0;
        if (symtab && strtab && guest_readable(symtab, nc * sizeof(Elf64_Sym))) {
            const Elf64_Sym* syms = (const Elf64_Sym*)(uintptr_t)symtab;
            for (size_t i = 1; i < nc; ++i) {
                const Elf64_Sym* s = &syms[i];
                if (s->st_shndx == SHN_UNDEF) continue;
                uint64_t a = (s->st_shndx == SHN_ABS ? 0 : load_bias) + s->st_value;
                uint64_t size = s->st_size ? s->st_size : 1;
                if (!(a <= address && address - a < size && a > *symbol_at)) continue;
                uint64_t at = strtab + (uint64_t)s->st_name;
                if (at < strtab || !guest_readable(at, 1)) continue;
                uint64_t lo, hi;
                if (!guest_region(at, &lo, &hi) || !memchr((const void*)(uintptr_t)at, 0, (size_t)(hi - at)))
                    continue;
                *symbol = (const char*)(uintptr_t)at;
                *symbol_at = a;
            }
        }
    } else {
        for (size_t i = 1; i < l->symbol_count; ++i) {
            const Elf64_Sym* s = &l->symbols[i];
            uint64_t a = symbol_address(l, s);
            uint64_t size = s->st_size ? s->st_size : 1;
            if (s->st_name < l->strings_size && s->st_shndx != SHN_UNDEF && a <= address && a > *symbol_at && address - a < size) {
                *symbol = l->strings + s->st_name;
                *symbol_at = a;
            }
        }
    }
    group_unlock();
    return true;
}
