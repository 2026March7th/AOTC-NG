/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_ART_STACK_H
#define AOTC_ART_STACK_H
#include <jni.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static inline bool art_stack_supported(uint64_t self, uint64_t target, uint64_t stream,
                                       uint8_t check_suspended, uint8_t dump_locks) {
    return self && self == target && stream && !check_suspended && !dump_locks;
}

/* Caller owns *text on success. No app stack text is logged. */
bool art_stack_text(JNIEnv* env, char** text, size_t* size);
#endif
