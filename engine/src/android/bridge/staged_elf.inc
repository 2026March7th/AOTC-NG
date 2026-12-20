/* SPDX-License-Identifier: GPL-3.0-or-later
   Experimental, explicitly enabled ELF staging. A private reservation is
   host RW during loading. No code is published until the loader seals an
   entire RX segment. The host mapping is never executable. */
#include "android/bridge/staged_elf.h"
#include "android/bridge/log.h"
#include "android/bridge/host.h"
#include <pthread.h>

typedef struct {
    uint64_t base;
    size_t span;
} StagedImage;

static struct {
    pthread_mutex_t lock;
    StagedImage images[32];
    size_t count, reserved;
} staging_elf = {.lock = PTHREAD_MUTEX_INITIALIZER};

#define stage_log(...) aotc_logf(4, "aotc-diag", "ELF_STAGE", __VA_ARGS__)

static void* stage_image(size_t size, int flags, int fd, uint64_t offset) {
    const size_t budget = 64u << 20;
    stage_log("request bytes=%zu flags=%x", size, flags);
    if (fd != -1 || offset || size < 4096 || size > budget ||
        (flags & ~L_MAP_NORESERVE) != (L_MAP_ANONYMOUS | L_MAP_PRIVATE) || getpagesize() != 4096)
        return NULL;
    size_t span = (size + 4095) & ~(size_t)4095;
    pthread_mutex_lock(&staging_elf.lock);
    void* result = NULL;
    if (staging_elf.count < 32 && span <= budget - staging_elf.reserved) {
        uint64_t base = bridge_window_reserve(span, 4096);
        if (base) {
            staging_elf.reserved += span;
            void* page = (void*)(uintptr_t)base;
            if (mmap(page, span, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS,
                     -1, 0) != MAP_FAILED) {
                staging_elf.images[staging_elf.count++] = (StagedImage){base, span};
                result = page;
            }
        }
    }
    pthread_mutex_unlock(&staging_elf.lock);
    return result;
}

/* A released, replaced or inaccessible header must never be dereferenced.
   The staging reservation budget is per process and is not recycled. */
static void stage_forget(uint64_t at, size_t size) {
    if (!size) return;
    pthread_mutex_lock(&staging_elf.lock);
    for (size_t i = staging_elf.count; i-- > 0;) {
        StagedImage m = staging_elf.images[i];
        if (at < m.base + m.span && (at >= m.base || size > m.base - at))
            staging_elf.images[i] = staging_elf.images[--staging_elf.count];
    }
    pthread_mutex_unlock(&staging_elf.lock);
}

/* A dispatch miss never grants executable status. Record only the layout
   class of a previously reserved image, without saving page contents. */
void bridge_stage_diagnose(uint64_t pc) {
    pthread_mutex_lock(&staging_elf.lock);
    for (size_t i = 0; i < staging_elf.count; ++i) {
        StagedImage m = staging_elf.images[i];
        if (pc < m.base || pc - m.base >= m.span) continue;
        union { Elf64_Ehdr eh; unsigned char page[4096]; } h;
        if (!host_copy_checked(h.page, (void*)(uintptr_t)m.base, sizeof h)) break;
        bool elf = !memcmp(h.eh.e_ident, ELFMAG, SELFMAG);
        size_t offset = pc - m.base;
        stage_log("unsealed offset=%zu ELF=%d", offset, elf);
        if (!elf || h.eh.e_phoff >= sizeof h || h.eh.e_phentsize != sizeof(Elf64_Phdr) ||
            h.eh.e_phnum > (sizeof h - h.eh.e_phoff) / sizeof(Elf64_Phdr)) break;
        for (unsigned n = 0; n < h.eh.e_phnum; n++) {
            Elf64_Phdr p;
            memcpy(&p, h.page + h.eh.e_phoff + n * sizeof p, sizeof p);
            if (p.p_type == PT_LOAD && offset >= p.p_vaddr && offset - p.p_vaddr < p.p_memsz)
                stage_log("PT_LOAD flags=%x size=%zu", p.p_flags, (size_t)p.p_filesz);
        }
        break;
    }
    pthread_mutex_unlock(&staging_elf.lock);
}

static bool stage_seal(uint64_t at, size_t size) {
    if (!size || (at & 4095) || size > (64u << 20)) return false;
    size_t length = (size + 4095) & ~(size_t)4095;
    bool ok = false;
    pthread_mutex_lock(&staging_elf.lock);
    for (size_t i = 0; i < staging_elf.count; ++i) {
        StagedImage m = staging_elf.images[i];
        size_t offset = at - m.base;
        if (offset >= m.span || length > m.span - offset) continue;
        StagedText text;
        const void* header = (const void*)(uintptr_t)m.base;
        if (!staged_text(header, m.span, offset, length, &text)) {
            stage_log("invalid load offset=%zu length=%zu", offset, length);
            break;
        }
        void* pages = (void*)(uintptr_t)at;
        if (mprotect(pages, length, PROT_READ)) break;
        uint64_t start = m.base + text.start;
        char error[192] = {0};
        /* No dispatch-time recovery for a manually staged image. */
        bridge_add_code(start, text.bytes, false, m.base, "<staged-elf>");
        uint64_t root = start;
        ok = bridge_precompile(start, 0, &root, 1, error, sizeof error);
        if (!ok) {
            bridge_invalidate(at, length);
            mprotect(pages, length, PROT_READ | PROT_WRITE);
        }
        stage_log("static offset=%zu bytes=%zu ready=%d", text.start, text.bytes, ok);
        break;
    }
    pthread_mutex_unlock(&staging_elf.lock);
    return ok;
}
