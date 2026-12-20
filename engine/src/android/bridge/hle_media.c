/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
/* Synchronous NDK media APIs for LP64. Never send a guest callback or
   guest JNI environment to the platform codec. */
#include "android/bridge/hle.h"
#include "android/bridge/hle_impl.h"

#ifdef __ANDROID__
#include <dlfcn.h>
#include <pthread.h>
#include <string.h>

const HleSymbol hle_media[] = {{"", NULL, NULL}};

static void* media;
static pthread_once_t media_once = PTHREAD_ONCE_INIT;
static void open_media(void) {
    media = dlopen("libmediandk.so", RTLD_NOW | RTLD_LOCAL);
}

static void set_float(CPU* c, void* fn) {
    ((void (*)(void*, const char*, float))fn)(PTR(0), STR(1), hle_f(c, 0));
}
static void set_double(CPU* c, void* fn) {
    ((void (*)(void*, const char*, double))fn)(PTR(0), STR(1), hle_d(c, 0));
}

/* The opaque objects stay on the host. BufferInfo, off64_t, size_t and
   the scalar out-parameters have identical layouts on both Android ABIs. */
#define N(fn) {#fn, hle_pass, false}
#define B(fn) {#fn, hle_pass, true}
static const struct {
    const char* name;
    BridgeHandler call;
    bool blocking;
} methods[] = {
    N(AMediaFormat_new), N(AMediaFormat_delete), N(AMediaFormat_toString),
    N(AMediaFormat_clear), N(AMediaFormat_copy),
    N(AMediaFormat_getInt32), N(AMediaFormat_getInt64), N(AMediaFormat_getSize),
    N(AMediaFormat_getString), N(AMediaFormat_getBuffer), N(AMediaFormat_getRect),
    N(AMediaFormat_getFloat), N(AMediaFormat_getDouble),
    N(AMediaFormat_setInt32), N(AMediaFormat_setInt64), N(AMediaFormat_setSize),
    N(AMediaFormat_setString), N(AMediaFormat_setBuffer), N(AMediaFormat_setRect),
    {"AMediaFormat_setFloat", set_float, false}, {"AMediaFormat_setDouble", set_double, false},
    B(AMediaCodec_createDecoderByType), B(AMediaCodec_createEncoderByType), B(AMediaCodec_createCodecByName),
    B(AMediaCodec_delete), B(AMediaCodec_configure), B(AMediaCodec_start), B(AMediaCodec_stop),
    B(AMediaCodec_flush), B(AMediaCodec_dequeueInputBuffer), B(AMediaCodec_dequeueOutputBuffer),
    N(AMediaCodec_getInputBuffer), N(AMediaCodec_getOutputBuffer), N(AMediaCodec_getOutputFormat),
    N(AMediaCodec_getInputFormat), N(AMediaCodec_getBufferFormat), B(AMediaCodec_queueInputBuffer),
    B(AMediaCodec_releaseOutputBuffer), B(AMediaCodec_releaseOutputBufferAtTime),
    N(AMediaCodec_getName), N(AMediaCodec_releaseName), B(AMediaCodec_setOutputSurface),
    B(AMediaCodec_setParameters), B(AMediaCodec_signalEndOfInputStream),
    N(AMediaExtractor_new), B(AMediaExtractor_delete), B(AMediaExtractor_setDataSourceFd),
    N(AMediaExtractor_getTrackCount), N(AMediaExtractor_getTrackFormat), N(AMediaExtractor_getFileFormat),
    N(AMediaExtractor_selectTrack), N(AMediaExtractor_unselectTrack), B(AMediaExtractor_readSampleData),
    N(AMediaExtractor_getSampleFlags), N(AMediaExtractor_getSampleTime), N(AMediaExtractor_getSampleSize),
    N(AMediaExtractor_getSampleTrackIndex), B(AMediaExtractor_advance), B(AMediaExtractor_seekTo)
};
#undef B
#undef N

uint64_t hle_media_symbol(const char* name) {
    pthread_once(&media_once, open_media);
    if (!media) return 0;
    /* Keys are exported const char* variables, so the guest needs the
       address of the variable, with no trampoline or extra dereference. */
    if (!strncmp(name, "AMEDIAFORMAT_KEY_", 17)) return (uintptr_t)dlsym(media, name);
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; ++i) {
        if (strcmp(name, methods[i].name)) continue;
        void* fn = dlsym(media, name);
        if (!fn) return 0;
        uint64_t entry = bridge_export(name, methods[i].call, fn);
        if (methods[i].blocking) bridge_export_blocks(entry);
        return entry;
    }
    return 0;
}
#else
/* Desktop builds without Android's media service. */
#define KEYS(F)                                                                                                        \
    F(MIME, "mime") F(SAMPLE_RATE, "sample-rate") F(CHANNEL_COUNT, "channel-count") F(IS_ADTS, "is-adts")             \
    F(WIDTH, "width") F(HEIGHT, "height") F(DURATION, "durationUs") F(MAX_INPUT_SIZE, "max-input-size")               \
    F(BIT_RATE, "bitrate") F(COLOR_FORMAT, "color-format") F(FRAME_RATE, "frame-rate") F(STRIDE, "stride")            \
    F(CSD_0, "csd-0") F(CSD_1, "csd-1") F(AAC_PROFILE, "aac-profile") F(LANGUAGE, "language")
#define KEY_OBJECT(name, text) static const char* const key_##name = text;
KEYS(KEY_OBJECT)
#define KEY_ENTRY(name, text) {"AMEDIAFORMAT_KEY_" #name, NULL, (void*)&key_##name},

/* AMediaCodec_createDecoderByType and kin: NULL, no codec of the type */
static void no_codec(CPU* c, void* data) {
    (void)data;
    X(0) = 0;
}

const HleSymbol hle_media[] = {
    KEYS(KEY_ENTRY)
    {"AMediaCodec_createDecoderByType", no_codec, NULL},
    {"AMediaCodec_createEncoderByType", no_codec, NULL},
    {"AMediaCodec_createCodecByName", no_codec, NULL},
    {"AMediaExtractor_new", no_codec, NULL},
    {"", NULL, NULL},
};
#endif
