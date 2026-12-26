// SPDX-License-Identifier: GPL-3.0-or-later
#include <cassert>
#include <sstream>
extern "C" long aotc_stream_write(std::ostream*, const char*, long);

struct Short : std::streambuf {
    std::streamsize xsputn(const char*, std::streamsize n) override { return n - 1; }
};

int main() {
    std::ostringstream out;
    assert(aotc_stream_write(&out, "a\0b", 3) == 3);
    assert(out.str() == std::string("a\0b", 3));
    assert(aotc_stream_write(&out, "", 0) == 0);
    assert(aotc_stream_write(&out, "x", -1) == -1);
    assert(aotc_stream_write(nullptr, "x", 1) == -1);
    assert(aotc_stream_write(&out, nullptr, 1) == -1);
    Short limited;
    std::ostream partial(&limited), missing(nullptr);
    assert(aotc_stream_write(&partial, "abc", 3) == 2);
    assert(aotc_stream_write(&missing, "abc", 3) == -1);
}
