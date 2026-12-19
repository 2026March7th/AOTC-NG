/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AOTC_ACTIVITY_H
#define AOTC_ACTIVITY_H
#include <stddef.h>
#include <stdint.h>

void bridge_activity_create(uint64_t fn, void* activity, void* saved_state, size_t size);
uint64_t bridge_activity_symbol(const char* name);
#endif
