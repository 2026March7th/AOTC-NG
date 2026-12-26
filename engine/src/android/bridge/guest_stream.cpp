// SPDX-License-Identifier: GPL-3.0-or-later
// Built for ARM64 only. Let the NDK select the virtual base and streambuf
// methods. These calls must run in the guest, even for a statically linked STL.
#include <ostream>

extern "C" long aotc_stream_write(std::ostream* out, const char* text, long size) {
    if (!out || !text || size < 0) return -1;
    std::streambuf* buffer = out->rdbuf();
    return buffer ? buffer->sputn(text, size) : -1;
}
