/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_PRINTF_FIELD_H
#define AOTC_PRINTF_FIELD_H

#include <stdbool.h>
#include <string.h>
#include <wchar.h>

enum Kind { NONE, INT, LONG, LLONG, PTR, DOUBLE, QUAD };
enum { MAX_POSITION = 128 };
typedef struct {
    char spec[64], conv;
    int stars, index[2], position;
    enum Kind kind;
    bool wide_arg;
} Field;

static unsigned unit(const void* s, bool wide, size_t i) {
    return wide ? (unsigned)((const wchar_t*)s)[i] : ((const unsigned char*)s)[i];
}

/* A leading decimal width is not an index unless it ends in '$'. */
static int position(const void* s, bool wide, size_t* cursor) {
    size_t i = *cursor;
    int n = 0;
    unsigned ch;
    while ((ch = unit(s, wide, i)) >= '0' && ch <= '9') {
        if (n <= MAX_POSITION) n = n * 10 + (int)ch - '0';
        ++i;
    }
    if (ch != '$') return 0;
    *cursor = i + 1;
    return n && n <= MAX_POSITION ? n : -1;
}

/* Parse ASCII conversion syntax once for both printf families. Only the
   validated spec without position markers is ever passed to the host. */
static bool field(const void* s, bool wide, size_t* cursor, Field* f) {
    size_t i = *cursor + 1, n = 1;
    f->spec[0] = '%';
    f->stars = 0;
    f->position = position(s, wide, &i);
    if (f->position < 0) return false;
#define CURRENT unit(s, wide, i)
#define IN(chars) (CURRENT && CURRENT < 128 && strchr((chars), (int)CURRENT))
#define TAKE() do { if (n >= sizeof f->spec - 1) return false; f->spec[n++] = (char)CURRENT; ++i; } while (0)
    while (IN("-+ #0'")) TAKE();
    for (int part = 0; part < 2; ++part) {
        if (part && CURRENT != '.') break;
        if (part) TAKE();
        if (CURRENT == '*') {
            TAKE();
            int slot = position(s, wide, &i);
            if (slot < 0 || !!slot != !!f->position) return false;
            f->index[f->stars++] = slot;
        } else {
            while (CURRENT >= '0' && CURRENT <= '9') TAKE();
        }
    }
    unsigned len = 0;
    if (IN("hljztqL")) {
        len = CURRENT;
        TAKE();
        if ((len == 'h' || len == 'l') && CURRENT == len) {
            len = len == 'h' ? 'H' : 'q';
            TAKE();
        }
    }
    f->wide_arg = len == 'l';
    if (IN("diouxX") && len != 'L') {
        f->kind = !len || len == 'h' || len == 'H' ? INT : len == 'q' ? LLONG : LONG;
    } else if (IN("aAeEfFgG") && (!len || len == 'l' || len == 'L')) {
#if !defined(__ANDROID__) || !defined(__LP64__)
        if (len == 'L') return false;
#endif
        f->kind = len == 'L' ? QUAD : DOUBLE;
    } else if (IN("sc") && (!len || len == 'l')) {
        f->kind = CURRENT == 's' ? PTR : INT;
    } else if (CURRENT == 'p' && !len) f->kind = PTR;
    else if (CURRENT == 'm' && !len && !f->position && !f->stars) f->kind = NONE;
    else return false;
    f->conv = (char)CURRENT;
    TAKE();
    if (f->conv == 'm') f->spec[n - 1] = 's';
    f->spec[n] = 0;
    *cursor = i;
#undef TAKE
#undef IN
#undef CURRENT
    return true;
}

static bool record_kind(enum Kind* kinds, int index, enum Kind kind, int* last) {
    if (!index || (kinds[index] && kinds[index] != kind)) return false;
    if (*last < index) *last = index;
    kinds[index] = kind;
    return true;
}

#endif
