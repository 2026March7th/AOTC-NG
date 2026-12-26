/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* A guest call's arguments and the guest's printf (args.h) */
#include "android/bridge/args.h"
#include "android/bridge/hle_impl.h"
#include <stdio.h>
#include <limits.h>
#include <string.h>
#include <errno.h>
#include <float.h>
#include <stdlib.h>
#include <wchar.h>

#include "android/bridge/printf_field.h"

static uint64_t load64(uint64_t address) {
    uint64_t v;
    memcpy(&v, (const void*)(uintptr_t)address, 8);
    return v;
}
static double load_double(uint64_t address) {
    double v;
    memcpy(&v, (const void*)(uintptr_t)address, 8);
    return v;
}

void args_from_registers(GuestArgs* a, const CPU* c, unsigned first, unsigned vfirst) {
    memset(a, 0, sizeof *a);
    a->c = c;
    a->next_x = first;
    a->next_v = vfirst;
    a->stack = c->x[31];
}

void args_from_va_list(GuestArgs* a, uint64_t va_list) {
    memset(a, 0, sizeof *a);
    a->va = true;
    a->stack = load64(va_list);
    a->gr_top = load64(va_list + 8);
    a->vr_top = load64(va_list + 16);
    uint32_t offs[2];
    memcpy(offs, (const void*)(uintptr_t)(va_list + 24), 8);
    a->gr_offs = (int32_t)offs[0];
    a->vr_offs = (int32_t)offs[1];
}

uint64_t args_int(GuestArgs* a) {
    if (a->va) {
        if (a->gr_offs < 0) {
            uint64_t v = load64(a->gr_top + (uint64_t)(int64_t)a->gr_offs);
            a->gr_offs += 8;
            return v;
        }
    } else if (a->next_x < 8) {
        return a->c->x[a->next_x++];
    }
    uint64_t v = load64(a->stack);
    a->stack += 8;
    return v;
}

double args_double(GuestArgs* a) {
    if (a->va) {
        if (a->vr_offs < 0) {
            /* each vector register saved whole: 16 bytes, the double in the low 8 */
            double v = load_double(a->vr_top + (uint64_t)(int64_t)a->vr_offs);
            a->vr_offs += 16;
            return v;
        }
    } else if (a->next_v < 8) {
        double v;
        memcpy(&v, &a->c->v[a->next_v++].df[0], 8);
        return v;
    }
    double v = load_double(a->stack);
    a->stack += 8;
    return v;
}

/* Integer and floating arguments use independent register banks until they
   spill to the same stack. A positional format must describe every slot up
   to the largest index before any argument can be fetched. */
typedef union {
    uint64_t integer;
    double real;
    long double quad;
} Value;

static Value read_value(GuestArgs* a, enum Kind kind) {
    Value v;
    if (kind == DOUBLE) v.real = args_double(a);
#if defined(__ANDROID__) && defined(__LP64__)
    else if (kind == QUAD) {
        _Static_assert(sizeof(long double) == 16, "16-byte long double required");
        _Static_assert(LDBL_MANT_DIG == 113, "binary128 required");
        const void* src;
        if (a->va && a->vr_offs < 0) {
            src = (const void*)(uintptr_t)(a->vr_top + (uint64_t)(int64_t)a->vr_offs);
            a->vr_offs += 16;
        } else if (!a->va && a->next_v < 8) {
            src = &a->c->v[a->next_v++];
        } else {
            a->stack = (a->stack + 15) & ~(uint64_t)15;
            src = (const void*)(uintptr_t)a->stack;
            a->stack += 16;
        }
        memcpy(&v.quad, src, 16);
    }
#endif
    else v.integer = args_int(a);
    return v;
}

static Value* positional(const void* s, bool wide, size_t i, GuestArgs* a) {
    enum Kind kinds[MAX_POSITION + 1] = {NONE};
    int last = 0;
    while (unit(s, wide, i)) {
        if (unit(s, wide, i) != '%') { ++i; continue; }
        if (unit(s, wide, i + 1) == '%') { i += 2; continue; }
        Field f;
        if (!field(s, wide, &i, &f)) goto invalid;
        if (f.kind == NONE) continue;
        if (!record_kind(kinds, f.position, f.kind, &last)) goto invalid;
        for (int k = 0; k < f.stars; ++k)
            if (!record_kind(kinds, f.index[k], INT, &last)) goto invalid;
    }
    for (int k = 1; k <= last; ++k)
        if (kinds[k] == NONE) goto invalid;
    Value* values = malloc((size_t)(last + 1) * sizeof *values);
    if (!values) return NULL;
    for (int k = 1; k <= last; ++k) values[k] = read_value(a, kinds[k]);
    return values;
invalid:
    errno = EINVAL;
    return NULL;
}

/* bionic consumes one typed conversion at a time. Never pass the guest's
   va_list across ABIs or treat a guest pointer as a host format string. */
static int render(void* out, size_t left, bool wide, const Field* f, GuestArgs* a, const Value* values) {
    wchar_t spec[sizeof f->spec];
    if (wide) {
        size_t i = 0;
        do { spec[i] = (wchar_t)f->spec[i]; } while (f->spec[i++]);
    }
    int star[2] = {0};
    for (int i = 0; i < f->stars; ++i)
        star[i] = (int)(values ? values[f->index[i]].integer : args_int(a));
#define PRINT(...) (wide ? swprintf(out, left, spec, __VA_ARGS__) : snprintf(out, left, f->spec, __VA_ARGS__))
#define FORMAT(x) (f->stars == 2 ? PRINT(star[0], star[1], (x)) : f->stars ? PRINT(star[0], (x)) : PRINT((x)))
    if (f->kind == NONE) {
        char unknown[32];
        const char* text = hle_error_text(*hle_errno_location(), unknown, sizeof unknown);
        return FORMAT(text);
    }
    Value v = values ? values[f->position] : read_value(a, f->kind);
    if (f->kind == DOUBLE) return FORMAT(v.real);
    if (f->kind == QUAD) return FORMAT(v.quad);
    if (f->conv == 'p') return FORMAT((void*)(uintptr_t)v.integer);
    if (f->conv == 's') {
        const void* p = (const void*)(uintptr_t)v.integer;
        if (f->wide_arg) return FORMAT(p ? (const wchar_t*)p : L"(null)");
        if (!wide && p && f->spec[1] == 's') {
            size_t n = strlen(p);
            if (n > INT_MAX) { errno = EOVERFLOW; return -1; }
            if (left) memcpy(out, p, n < left ? n : left);
            return (int)n; /* format_output writes the terminator */
        }
        return FORMAT(p ? (const char*)p : "(null)");
    }
    if (f->conv == 'c') return f->wide_arg ? FORMAT((wint_t)v.integer) : FORMAT((int)v.integer);
    bool sign = f->conv == 'd' || f->conv == 'i';
    if (f->kind == INT) return sign ? FORMAT((int)v.integer) : FORMAT((unsigned)v.integer);
    if (f->kind == LONG) return sign ? FORMAT((long)v.integer) : FORMAT((unsigned long)v.integer);
    return sign ? FORMAT((long long)v.integer) : FORMAT((unsigned long long)v.integer);
#undef FORMAT
#undef PRINT
}

static int format_output(void* out, size_t size, const void* s, bool wide, GuestArgs* a) {
    if (wide && !size) return -1;
    size_t width = wide ? sizeof(wchar_t) : 1;
    size_t at = 0, i = 0;
    bool sequential = false;
    Value* values = NULL;
    int result = -1;
    while (unit(s, wide, i)) {
        size_t left = at < size ? size - at : 0;
        if (left > INT_MAX) left = INT_MAX;
        void* dest = left ? (char*)out + width * at : NULL;
        if (unit(s, wide, i) != '%' || unit(s, wide, i + 1) == '%') {
            if (unit(s, wide, i) == '%') ++i;
            size_t first = i++;
            while (unit(s, wide, i) && unit(s, wide, i) != '%') ++i;
            size_t n = i - first;
            if (n > INT_MAX - at) goto overflow;
            if (wide && n >= left) goto done;
            if (left) memcpy(dest, (const char*)s + first * width, width * (n < left ? n : left));
            at += n;
            continue;
        }
        Field f;
        size_t start = i;
        if (!field(s, wide, &i, &f) || (sequential && f.position)) {
            errno = EINVAL;
            goto done;
        }
        if (f.position && !values) {
            values = positional(s, wide, start, a);
            if (!values) goto done;
        } else if (!f.position && f.kind != NONE) sequential = true;
        int n = render(dest, left, wide, &f, a, values);
        if (n < 0 || (wide && (size_t)n >= left)) goto done;
        if (at > (size_t)(INT_MAX - n)) goto overflow;
        at += (size_t)n;
    }
    result = (int)at;
    goto done;
overflow:
    errno = EOVERFLOW;
done:
    free(values);
    if (size) memset((char*)out + width * (at < size ? at : size - 1), 0, width);
    return result;
}

int guest_format(char* out, size_t size, const char* format, GuestArgs* a) {
    return format_output(out, size, format, false, a);
}

#ifdef __ANDROID__
int guest_wformat(wchar_t* out, size_t size, const wchar_t* format, GuestArgs* a) {
    return format_output(out, size, format, true, a);
}
#endif
