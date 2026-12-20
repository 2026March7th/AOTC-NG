/* SPDX-License-Identifier: GPL-3.0-or-later
   Copyright 2026 the ScarletNX contributors */
#ifndef SNX_ANDROID_HLE_PROC_H
#define SNX_ANDROID_HLE_PROC_H
/* On Android the kernel supplies /proc. The desktop runtime supplies
   guest process files. Both handle guest system library stubs. */
#include <stdbool.h>
#include <stddef.h>

#ifndef __ANDROID__
/* the app's package name, before its native code runs */
void hle_proc_set_app(const char* package);
#endif
/* the file at path when it is one of these: a host descriptor of a temporary file with its bytes, at offset 0, or
   -1 and errno. -2 for another path, which the caller gives the host */
int hle_proc_open(const char* path);
/* whether the file of fd is one of the system libraries' stubs (/system/lib64/libvulkan.so, a copy of one): its
   library's name into name */
bool hle_proc_stub_library(int fd, char* name, size_t size);
/* readlink of the exe link: its length (no NUL written), or -2 for another path */
long hle_proc_readlink(const char* path, char* buffer, size_t size);
#endif
