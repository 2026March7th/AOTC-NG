#include <stdarg.h>
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

/* API 26/27 do not provide all symbols used by the host-side GNU ABI layer.
   Keep these adapters local so no system or application symbol is replaced. */
__attribute__((visibility("hidden"))) int getentropy(void* out, size_t length) {
    if (length > 256) { errno = EIO; return -1; }
    if (!length) return 0;
    if (!out) { errno = EFAULT; return -1; }
    arc4random_buf(out, length);
    return 0;
}

__attribute__((visibility("hidden"))) int sched_getcpu(void) {
    unsigned cpu;
    if (syscall(__NR_getcpu, &cpu, NULL, NULL) < 0) return -1;
    return (int)cpu;
}

int* __errno_location(void) { return __errno(); }
int bcmp(const void* a, const void* b, size_t n) { return memcmp(a, b, n); }
unsigned long __isoc23_strtoul(const char* s, char** end, int base) { return strtoul(s, end, base); }
unsigned long long __isoc23_strtoull(const char* s, char** end, int base) { return strtoull(s, end, base); }
int __isoc23_sscanf(const char* s, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = vsscanf(s, fmt, ap); va_end(ap); return r;
}
