/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "android/bridge/args.h"

int* hle_errno_location(void) { return &errno; }
const char* hle_error_text(int error, char* buffer, size_t size) {
    (void)error;
    (void)buffer;
    (void)size;
    return "error";
}

int main(void) {
    CPU c = {0};
    GuestArgs a;
    char buf[80];
    c.x[3] = 7;
    c.x[4] = 2;
    c.x[5] = (uintptr_t)"ok";
    c.v[0].df[0] = 1.25;
    const char* fmt = "%4$*1$.*2$f/%3$s/%3$s/%%";
    args_from_registers(&a, &c, 3, 0);
    assert(guest_format(buf, sizeof buf, fmt, &a) == 15);
    assert(!strcmp(buf, "   1.25/ok/ok/%"));
    args_from_registers(&a, &c, 3, 0);
    assert(guest_format(NULL, 0, fmt, &a) == 15);
    args_from_registers(&a, &c, 3, 0);
    assert(guest_format(buf, 5, fmt, &a) == 15 && !strcmp(buf, "   1"));
    args_from_registers(&a, &c, 5, 0);
    assert(guest_format(buf, 2, "%s!", &a) == 3 && !strcmp(buf, "o"));
    c.x[3] = 258;
    c.x[4] = (uint64_t)-5;
    c.x[5] = 3;
    c.x[6] = (uintptr_t)"abcd";
    args_from_registers(&a, &c, 3, 0);
    assert(guest_format(buf, sizeof buf, "%%:%hhu:%*.*s:%m", &a) == 15);
    assert(!strcmp(buf, "%:2:abc  :error"));
    /* No usable argument registers or stack. Invalid index plans must
       fail before trying to fetch the first positional argument. */
    const char* invalid[] = {"%1$d %s", "%1$d%1$p", "%0$d", "%2$d", "%1$*s",
                             "%1$*0$d", "%999999999999999$d", "%", "%n", "%Lx", "%lls"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        args_from_registers(&a, &c, 8, 8);
        errno = 0;
        assert(guest_format(buf, sizeof buf, invalid[i], &a) == -1 && errno == EINVAL);
    }
    puts("format arguments passed");
    return 0;
}
