/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_PACKED_RELOC_H
#define AOTC_PACKED_RELOC_H
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    const unsigned char *next, *end;
    bool failed;
} ApsReader;

/* Signed LEB128 represented as a 64-bit bit pattern. The tenth byte
   supplies the sign bit only. Never interpret an absent byte as zero. */
static uint64_t aps_read(ApsReader* s) {
    uint64_t value = 0;
    for (unsigned shift = 0; shift < 64 && s->next < s->end; shift += 7) {
        unsigned byte = *s->next++;
        if (shift == 63 && byte != 0 && byte != 0x7f) break;
        value |= (uint64_t)(byte & 0x7f) << shift;
        if (!(byte & 0x80)) {
            if ((byte & 0x40) && shift < 57) value |= UINT64_MAX << (shift + 7);
            return value;
        }
    }
    s->failed = true;
    return 0;
}

typedef bool (*ApsVisitor)(void*, uint64_t offset, uint64_t info, int64_t addend);

/* APS2 uses deltas for offsets and addends. A grouped addend delta applies
   once at the start of the group. Keep the arithmetic unsigned for wrap. */
static bool aps_relocations(const unsigned char* data, size_t bytes, size_t limit,
                            ApsVisitor visit, void* context) {
    enum { BY_INFO = 1, BY_OFFSET = 2, BY_ADDEND = 4, HAS_ADDEND = 8 };
    if (bytes < 4 || memcmp(data, "APS2", 4)) return false;
    ApsReader s = {data + 4, data + bytes, false};
    uint64_t count = aps_read(&s);
    uint64_t offset = aps_read(&s), info = 0, addend = 0;
    if (s.failed || count > limit) return false;
    while (count) {
        uint64_t group = aps_read(&s);
        uint64_t flags = aps_read(&s);
        if (s.failed || !group || group > count || flags > 15) return false;
        uint64_t delta = flags & BY_OFFSET ? aps_read(&s) : 0;
        if (flags & BY_INFO) info = aps_read(&s);
        if (!(flags & HAS_ADDEND)) addend = 0;
        else if (flags & BY_ADDEND) addend += aps_read(&s);
        if (s.failed) return false;
        for (uint64_t i = 0; i < group; ++i) {
            offset += flags & BY_OFFSET ? delta : aps_read(&s);
            if (!(flags & BY_INFO)) info = aps_read(&s);
            if ((flags & HAS_ADDEND) && !(flags & BY_ADDEND)) addend += aps_read(&s);
            if (s.failed || !visit(context, offset, info, (int64_t)addend)) return false;
        }
        count -= group;
    }
    return true;
}
#endif
