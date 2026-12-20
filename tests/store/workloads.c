/* SPDX-License-Identifier: GPL-3.0-or-later
   Deterministic, same-source Android workloads. Only vector_ops uses vector
   extensions. Keep automatic vectorization disabled in the scalar probes. */
#include <jni.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <zlib.h>

static uint32_t integer_ops(uint32_t x) {
    uint32_t y = x + 13;
    for (unsigned i = 0; i < 800000; ++i) {
        x = (x + y) * 17 + i;
        y = (y >> 1) + (x ^ (y << 3));
    }
    return x + y;
}

static uint32_t floating(unsigned seed) {
    /* No FMA contraction. Both ABIs perform the same binary64 operations. */
    double x = seed + 0.125, y = 0.75;
    for (unsigned i = 1; i <= 600000; ++i) {
        x = 0.9375 * x + y * 0.025;
        y = 0.875 * y + x * 0.0625 + ((i + seed) & 31);
    }
    uint64_t bits;
    memcpy(&bits, &x, sizeof bits);
    return (uint32_t)(bits ^ (bits >> 32));
}

typedef uint32_t Pixels __attribute__((vector_size(16)));
static uint32_t vector_ops(unsigned seed) {
    Pixels x = {seed, 11, 21, 35}, y = {37, 51, 63, seed + 1};
    for (unsigned i = 0; i < 500000; ++i) {
        x += (y << 2) ^ (x >> 3);
        y += (x >> 5) ^ (y << 1);
    }
    Pixels z = x ^ y;
    return z[0] + z[1] + z[2] + z[3];
}

static uint8_t input[65536], output[65536], packed[66560];

static uint32_t memory(unsigned seed) {
    memset(input, seed, sizeof input);
    uint32_t sum = 0;
    for (unsigned i = 0; i < 256; ++i) {
        input[i * 97] += (uint8_t)i;
        memcpy(output, input, sizeof output);
        sum += output[(i * 123) & 65535];
    }
    return sum;
}

static int compression(unsigned seed, uint32_t* result) {
    for (unsigned i = 0; i < sizeof input; ++i) input[i] = (uint8_t)((i >> 5) + seed * i);
    uint32_t sum = 0;
    for (unsigned i = 0; i < 10; ++i) {
        input[i] = (uint8_t)(i + seed);
        uLongf n = sizeof packed, m = sizeof output;
        if (compress2(packed, &n, input, sizeof input, 1) != Z_OK ||
            uncompress(output, &m, packed, n) != Z_OK || m != sizeof input ||
            memcmp(output, input, m)) return -1;
        sum += output[i] + output[65535 - i];
    }
    *result = sum;
    return 0;
}

/* Decode every code point in a repeated G.711 mu-law stream to signed PCM. */
static uint32_t audio(unsigned seed) {
    uint32_t sum = 0;
    for (unsigned i = 0; i < 1000000; ++i) {
        unsigned u = (i + seed) ^ 255u;
        int value = (int)(((u & 15) * 8 + 132) << ((u >> 4) & 7)) - 132;
        sum = sum * 3 + (uint32_t)((u & 128) ? -value : value);
    }
    return sum;
}

static void* worker(void* data) {
    uint32_t* value = data;
    *value = integer_ops(*value);
    return NULL;
}

static int threads(unsigned seed, uint32_t* result) {
    uint32_t x = seed + 1;
    pthread_t child;
    if (pthread_create(&child, NULL, worker, &x)) return -1;
    uint32_t y = integer_ops(seed);
    if (pthread_join(child, NULL)) return -1;
    *result = x + y;
    return 0;
}

JNIEXPORT jlong JNICALL Java_org_aotc_timing_Main_work(
    JNIEnv* env, jclass cls, jint kind, jint seed, jbyteArray payload) {
    (void)cls;
    uint32_t sum = 0;
    switch (kind) {
    case 0: return integer_ops(seed);
    case 1: return floating(seed);
    case 2: return vector_ops(seed);
    case 3: return memory(seed);
    case 4: return compression(seed, &sum) ? -1 : (jlong)sum;
    case 5: return audio(seed);
    case 6: return threads(seed, &sum) ? -1 : (jlong)sum;
    case 7:
        for (unsigned i = 0; i < 50000; ++i)
            sum += (unsigned)(*env)->GetArrayLength(env, payload);
        return sum;
    default: return -1;
    }
}
