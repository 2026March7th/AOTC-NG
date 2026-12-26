/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Android LP64 uses IEEE binary128 on both sides. AAPCS64 assigns one
   vector register per component, independently of integer arguments. */
#include <float.h>

typedef long double Quad;
typedef long double _Complex QuadComplex;
_Static_assert(LDBL_MANT_DIG == 113 && sizeof(Quad) == sizeof(V128), "binary128 required");
_Static_assert(sizeof(QuadComplex) == 2 * sizeof(V128), "unexpected complex layout");

static Quad quad(const CPU* c, unsigned i) {
    Quad x;
    memcpy(&x, &c->v[i], sizeof x);
    return x;
}
static QuadComplex quad_pair(const CPU* c, unsigned i) {
    QuadComplex z;
    memcpy(&z, c->v + i, sizeof z);
    return z;
}
static void put_quad(CPU* c, Quad x, int kept) {
    memcpy(c->v, &x, sizeof x);
    errno = kept;
}
static void q_q(CPU* c, void* fn) {
    int kept = errno;
    put_quad(c, ((Quad (*)(Quad))fn)(quad(c, 0)), kept);
}
static void q_qq(CPU* c, void* fn) {
    int kept = errno;
    put_quad(c, ((Quad (*)(Quad, Quad))fn)(quad(c, 0), quad(c, 1)), kept);
}
static void q_complex(CPU* c, void* fn) {
    int kept = errno;
    put_quad(c, ((Quad (*)(QuadComplex))fn)(quad_pair(c, 0)), kept);
}
static void complex_complex(CPU* c, void* fn) {
    int kept = errno;
    QuadComplex z = ((QuadComplex (*)(QuadComplex))fn)(quad_pair(c, 0));
    memcpy(c->v, &z, sizeof z);
    errno = kept;
}
static void complex_pow(CPU* c, void* data) {
    (void)data;
    int kept = errno;
    QuadComplex z = cpowl(quad_pair(c, 0), quad_pair(c, 2));
    memcpy(c->v, &z, sizeof z);
    errno = kept;
}

/* Keep these calls typed. Some signatures mix X and V registers, or
   write through a guest pointer in addition to returning a value. */
#define QUAD_CALL(name, expression)                     \
    static void name(CPU* c, void* data) {              \
        (void)data;                                     \
        int kept = errno;                               \
        put_quad(c, (expression), kept);                \
    }
QUAD_CALL(q_fma, fmal(quad(c, 0), quad(c, 1), quad(c, 2)))
QUAD_CALL(q_scalbn, scalbnl(quad(c, 0), arg_int(c, 0)))
QUAD_CALL(q_scalbln, scalbnl(quad(c, 0), arg_long_int(c, 0)))
QUAD_CALL(q_frexp, frexpl(quad(c, 0), PTR(0)))
QUAD_CALL(q_modf, modfl(quad(c, 0), PTR(0)))
QUAD_CALL(q_remquo, remquol(quad(c, 0), quad(c, 1), PTR(0)))
QUAD_CALL(q_nan, nanl(STR(0)))
QUAD_CALL(q_lgamma, lgammal_r(quad(c, 0), &g_hle_libm.signgam))
QUAD_CALL(q_lgamma_r, lgammal_r(quad(c, 0), PTR(0)))
#undef QUAD_CALL

static void q_sincos(CPU* c, void* data) {
    (void)data;
    int kept = errno;
    sincosl(quad(c, 0), PTR(0), PTR(1));
    errno = kept;
}
static void q_ilogb(CPU* c, void* data) {
    (void)data;
    int kept = errno;
    X(0) = (uint32_t)ilogbl(quad(c, 0));
    errno = kept;
}
static void q_next_d(CPU* c, void* data) {
    (void)data;
    int kept = errno;
    hle_set_d(c, nexttoward(hle_d(c, 0), quad(c, 1)));
    errno = kept;
}
static void q_next_f(CPU* c, void* data) {
    (void)data;
    int kept = errno;
    hle_set_f(c, nexttowardf(hle_f(c, 0), quad(c, 1)));
    errno = kept;
}

enum { Q_NEARBY, Q_RINT, Q_LRINT, Q_LROUND };
static void q_round(CPU* c, void* data) {
    int kept = errno;
    uintptr_t mode = (uintptr_t)data;
    Quad x = quad(c, 0), r;
    if (mode == Q_LROUND) r = roundl(x);
    else switch ((c->fpcr >> RMODE_SHIFT) & 3u) {
        case 1: r = ceill(x); break;
        case 2: r = floorl(x); break;
        case 3: r = truncl(x); break;
        default: r = nearbyintl(x); break;
    }
    if (mode == Q_NEARBY || mode == Q_RINT) {
        if (mode == Q_RINT) {
            if (isnan(x)) {
                if (!(c->v[0].d[1] & (1ULL << 47))) c->fpsr |= FPSR_IOC;
            } else if (r != x) c->fpsr |= FPSR_IXC;
        }
        put_quad(c, r, kept);
        return;
    }
    if (!(r >= -0x1p63L && r < 0x1p63L)) {
        c->fpsr |= FPSR_IOC;
        X(0) = isnan(r) ? 0 : r > 0 ? (uint64_t)INT64_MAX : (uint64_t)1 << 63;
    } else {
        if (mode == Q_LRINT && x != r) c->fpsr |= FPSR_IXC;
        X(0) = (uint64_t)(int64_t)r;
    }
    errno = kept;
}
