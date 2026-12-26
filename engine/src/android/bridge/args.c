/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* A guest call's arguments and the guest's printf (args.h) */
#include "android/bridge/args.h"
#include "android/bridge/hle_impl.h"
#include <stdio.h>
#include <limits.h>
#include <string.h>
#ifdef __ANDROID__
#include <errno.h>
#include <wchar.h>
#endif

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

/* one piece of output: n bytes at text, into out as far as it has room */
static void put(char* out, size_t size, size_t* at, const char* text, size_t n) {
    if (*at < size) memcpy(out + *at, text, n < size - *at ? n : size - *at);
    *at = n > SIZE_MAX - *at ? SIZE_MAX : *at + n;
}

int guest_format(char* out, size_t size, const char* format, GuestArgs* a) {
    size_t at = 0;
    for (const char* p = format; *p;) {
        if (*p != '%') {
            const char* end = strchr(p, '%');
            size_t n = end ? (size_t)(end - p) : strlen(p);
            put(out, size, &at, p, n);
            p += n;
            continue;
        }
        /* one conversion: copied into spec with the guest's arguments read for its * fields */
        char spec[64];
        size_t s = 0;
        spec[s++] = *p++;
        int star[2], stars = 0;
        while (*p && strchr("-+ #0", *p) && s < 40) spec[s++] = *p++;
        if (*p == '*') {
            star[stars++] = (int)args_int(a);
            spec[s++] = *p++;
        }
        while (*p >= '0' && *p <= '9' && s < 40) spec[s++] = *p++;
        if (*p == '.') {
            spec[s++] = *p++;
            if (*p == '*') {
                star[stars++] = (int)args_int(a);
                spec[s++] = *p++;
            }
            while (*p >= '0' && *p <= '9' && s < 40) spec[s++] = *p++;
        }
        /* the length: the guest's long is 64 bits as the host's (LP64) */
        int length = 0; /* 0 int, 1 long, 2 long long, 3 size_t/intmax/ptrdiff, 4 long double, -1 short, -2 char */
        for (;;) {
            if (*p == 'l') length = length == 1 ? 2 : 1;
            else if (*p == 'h') length = length == -1 ? -2 : -1;
            else if (*p == 'z' || *p == 'j' || *p == 't' || *p == 'q') length = 3;
            else if (*p == 'L') length = 4;
            else break;
            ++p;
        }
        char conv = *p ? *p++ : 0;
        /* Write into the remaining capacity. snprintf returns the full length
           even when truncated or called to measure with a zero-size buffer. */
        size_t left = at < size ? size - at : 0;
        if (left > INT_MAX) left = INT_MAX;
        char* dest = left ? out + at : NULL;
        int n;
#define FORMAT(value) (stars == 2 ? snprintf(dest, left, spec, star[0], star[1], (value)) : \
                       stars == 1 ? snprintf(dest, left, spec, star[0], (value)) : \
                                    snprintf(dest, left, spec, (value)))
        if (conv && strchr("diuxXo", conv)) {
            spec[s++] = 'l';
            spec[s++] = 'l';
        } else if (length == 1 && (conv == 's' || conv == 'c')) {
            spec[s++] = 'l';
        }
        spec[s++] = conv;
        spec[s] = 0;
        switch (conv) {
        case '%': put(out, size, &at, "%", 1); continue;
        case 'd': case 'i': {
            uint64_t v = args_int(a);
            long long value = length == -2 ? (int8_t)v : length == -1 ? (int16_t)v :
                              length == 0 ? (int32_t)v : (int64_t)v;
            n = FORMAT(value);
            break;
        }
        case 'u': case 'x': case 'X': case 'o': {
            uint64_t v = args_int(a);
            unsigned long long value = length == -2 ? (uint8_t)v : length == -1 ? (uint16_t)v :
                                       length == 0 ? (uint32_t)v : v;
            n = FORMAT(value);
            break;
        }
        case 'c': {
            int v = (int)args_int(a);
            n = length == 1 ? FORMAT((unsigned)v) : FORMAT(v);
            break;
        }
        case 'p': {
            void* v = (void*)(uintptr_t)args_int(a);
            n = FORMAT(v);
            break;
        }
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
            double v = args_double(a);
            n = FORMAT(v);
            break;
        }
        case 's': {
            const void* v = (const void*)(uintptr_t)args_int(a);
            if (length == 1) n = FORMAT(v ? (const wchar_t*)v : L"(null)");
            else if (s == 2 && v) {
                put(out, size, &at, v, strlen(v));
                continue;
            } else n = FORMAT(v ? (const char*)v : "(null)");
            break;
        }
        case 'n': args_int(a); continue; /* bionic disallows %n */
        case 'm': {
            char unknown[32];
            const char* text = hle_error_text(*hle_errno_location(), unknown, sizeof unknown);
            spec[s - 1] = 's';
            n = FORMAT(text);
            break;
        }
        default: put(out, size, &at, spec, s - !conv); continue;
        }
#undef FORMAT
        if (n < 0 || at > (size_t)(INT_MAX - n)) return -1;
        at += (size_t)n;
    }
    if (size) out[at < size ? at : size - 1] = 0;
    return at > INT_MAX ? -1 : (int)at;
}

#ifdef __ANDROID__
/* AArch64 and x86-64 bionic share wchar_t but not va_list. Pass a single
   validated conversion to bionic at a time. Width, precision and output
   sizes stay in wide characters, including for multibyte %s input. */
int guest_wformat(wchar_t* out, size_t size, const wchar_t* format, GuestArgs* a) {
    if (!size) return -1;
    size_t at = 0;
    out[0] = 0;
    const wchar_t* p = format;
    while (*p) {
        if (*p != L'%' || p[1] == L'%') {
            if (at + 1 >= size || at == INT_MAX) return -1;
            if (*p == L'%') ++p;
            out[at++] = *p++;
            out[at] = 0;
            continue;
        }
        const wchar_t* begin = p++;
        p += wcsspn(p, L"-+ #0'");
        int star[2], stars = 0;
        for (int field = 0; field < 2; ++field) {
            if (field && *p != L'.') break;
            if (field) ++p;
            if (*p == L'*') {
                star[stars++] = (int)args_int(a);
                ++p;
            } else p += wcsspn(p, L"0123456789");
        }
        wchar_t length = *p && wcschr(L"hljztL", *p) ? *p++ : 0;
        int twice = (length == L'h' || length == L'l') && *p == length;
        if (twice) ++p;
        wchar_t spec[64];
        if (!*p || (size_t)(p - begin) >= sizeof spec / sizeof *spec - 1) goto unsupported;
        wchar_t conv = *p++;
        size_t len = (size_t)(p - begin);
        wmemcpy(spec, begin, len);
        spec[len] = 0;
        int n;
#define WFORMAT(v) (stars == 2 ? swprintf(out + at, size - at, spec, star[0], star[1], (v)) : \
                    stars == 1 ? swprintf(out + at, size - at, spec, star[0], (v)) : \
                                 swprintf(out + at, size - at, spec, (v)))
        if (wcschr(L"diouxX", conv) && length != L'L') {
            uint64_t x = args_int(a);
            int sign = conv == L'd' || conv == L'i';
            if (!length || length == L'h')
                n = sign ? WFORMAT((int)x) : WFORMAT((unsigned)x);
            else if (twice)
                n = sign ? WFORMAT((long long)x) : WFORMAT((unsigned long long)x);
            else
                n = sign ? WFORMAT((long)x) : WFORMAT((unsigned long)x);
        } else if (wcschr(L"aAeEfFgG", conv) && (!length || (length == L'l' && !twice))) {
            n = WFORMAT(args_double(a));
        } else if (conv == L'p' && !length) {
            n = WFORMAT((void*)(uintptr_t)args_int(a));
        } else if (conv == L's' && (!length || (length == L'l' && !twice))) {
            uintptr_t ptr = (uintptr_t)args_int(a);
            n = length ? WFORMAT((const wchar_t*)ptr) : WFORMAT((const char*)ptr);
        } else if (conv == L'c' && (!length || (length == L'l' && !twice))) {
            n = length ? WFORMAT((wint_t)args_int(a)) : WFORMAT((int)args_int(a));
        } else goto unsupported;
#undef WFORMAT
        if (n < 0 || (size_t)n >= size - at || at > (size_t)(INT_MAX - n)) return -1;
        at += (size_t)n;
    }
    return (int)at;
unsupported:
    /* Never guess the register class of a positional or binary128 argument. */
    errno = EINVAL;
    return -1;
}
#endif
