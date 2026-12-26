/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_ART_STACK_H
#define AOTC_ART_STACK_H
#include <jni.h>
#include <stdbool.h>
#include <stddef.h>

/* Caller owns *text on success. No app stack text is logged. */
bool art_stack_text(JNIEnv* env, char** text, size_t* size);
#endif
