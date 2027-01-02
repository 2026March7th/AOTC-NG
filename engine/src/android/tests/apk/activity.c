/* ARM64 half of the NativeActivity test. No application-specific libraries. */
#define _GNU_SOURCE 1
#include <android/configuration.h>
#include <android/looper.h>
#include <android/log.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <android/api-level.h>
#include <android/native_activity.h>
#include <dlfcn.h>
#include <dirent.h>
#include <errno.h>
#include <fenv.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <fts.h>
#include <libgen.h>
#include <math.h>
#include <stdint.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <poll.h>
#include <signal.h>
#include <sys/ucontext.h>
#include <sys/eventfd.h>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/system_properties.h>
#include <sched.h>
#include <wchar.h>
#include <wctype.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <unistd.h>

static int never_ready(int fd, int events, void* data) { return 0; }

/* Match the checked pipe write used by the Dart event loop. */
extern ssize_t checked_write(int, const void*, size_t, size_t) __asm__("__write_chk");
static int check_pipe(void) {
    int fds[2];
    if (pipe(fds) != 0) return 0;
    const uint64_t msg[] = {1, 2, 3};
    uint64_t received[3];
    int ok = checked_write(fds[1], msg, sizeof msg, sizeof msg) == sizeof msg &&
             read(fds[0], received, sizeof received) == sizeof received &&
             !memcmp(msg, received, sizeof received);
    close(fds[0]);
    close(fds[1]);
    return ok;
}

static long raw_svc(long number, long first, long second, long third, long fourth) {
    register long id __asm__("x8") = number;
    register long x0 __asm__("x0") = first;
    register long x1 __asm__("x1") = second;
    register long x2 __asm__("x2") = third;
    register long x3 __asm__("x3") = fourth;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(id), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}

static int check_file_syscalls(void) {
    const char* path = "/dev/zero";
    FILE* file = fopen(path, "r");
    if (!file) return 0;
    int fd = fileno(file);
    struct stat native, by_fd;
    struct {
        struct stat st;
        uint64_t guard;
    } by_path = {.guard = UINT64_MAX};
    _Static_assert(sizeof(struct stat) == 128, "ARM64 stat size");
    unsigned char data[3] = {1, 2, 3};
    int ok = fd >= 0 && !fstat(fd, &native);
    errno = ERANGE;
    ok = ok && !raw_svc(79, AT_FDCWD, (long)path, (long)&by_path.st, AT_SYMLINK_NOFOLLOW) &&
         by_path.guard == UINT64_MAX && by_path.st.st_ino == native.st_ino &&
         by_path.st.st_dev == native.st_dev && by_path.st.st_mode == native.st_mode &&
         !syscall(80, fd, &by_fd) && by_fd.st_rdev == native.st_rdev &&
         by_fd.st_ino == native.st_ino && by_fd.st_size == native.st_size &&
         raw_svc(63, fd, (long)data, 2, 0) == 2 && !data[0] && !data[1] && data[2] == 3 &&
         raw_svc(63, -1, (long)data, 1, 0) == -EBADF &&
         raw_svc(80, fd, 0, 0, 0) == -EFAULT && errno == ERANGE &&
         syscall(63, -1, data, 1) == -1 && errno == EBADF &&
         syscall(79, AT_FDCWD, "", &by_fd, 0) == -1 && errno == ENOENT;
    return !fclose(file) && ok;
}

extern struct cmsghdr* next_control(struct msghdr*, struct cmsghdr*) __asm__("__cmsg_nxthdr");
extern int read_entry(DIR*, struct dirent*, struct dirent**) __asm__("readdir_r");

static int check_control_messages(void) {
    union { struct cmsghdr align; unsigned char bytes[CMSG_SPACE(1) + CMSG_SPACE(0)]; } storage = {0};
    struct msghdr msg = {.msg_control = storage.bytes, .msg_controllen = sizeof storage.bytes};
    struct cmsghdr* first = CMSG_FIRSTHDR(&msg);
    struct cmsghdr* second = (struct cmsghdr*)(storage.bytes + CMSG_SPACE(1));
    first->cmsg_len = CMSG_LEN(1);
    second->cmsg_len = CMSG_LEN(0);
    if (next_control(&msg, first) != second || next_control(&msg, second)) return 0;
    --msg.msg_controllen;
    if (next_control(&msg, first)) return 0;
    first->cmsg_len = SIZE_MAX;
    if (next_control(&msg, first)) return 0;
    return !next_control(&msg, (struct cmsghdr*)(uintptr_t)1);
}

static int check_directory(const char* directory, const char* name) {
    DIR* dir = opendir(directory);
    if (!dir) return 0;
    struct dirent entry, *result = NULL;
    int found = 0, rc;
    while (!(rc = read_entry(dir, &entry, &result)) && result) {
        if (result != &entry) { rc = EINVAL; break; }
        if (!strcmp(entry.d_name, name)) found = 1;
    }
    return !closedir(dir) && !rc && found;
}

static int check_openat(const char* directory, const char* path, int original) {
    /* O_DIRECTORY and O_NOFOLLOW have different ARM64 and x86-64 bits. */
    int flags = O_RDONLY | O_CLOEXEC | O_DIRECTORY;
    errno = ERANGE;
    long bad = raw_svc(56, AT_FDCWD, (long)path, flags, 0);
    if (bad >= 0) close((int)bad);
    if (bad != -ENOTDIR || errno != ERANGE) return 0;
    long dir = raw_svc(56, AT_FDCWD, (long)directory, flags, 0);
    if (dir < 0) return 0;
    const char* name = strrchr(path, '/') + 1;
    long fd = syscall(56, dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW, 0);
    const struct timespec times[2] = {{.tv_nsec = UTIME_OMIT}, {1234567890, 123456789}};
    int stamped = !utimensat((int)dir, name, times, AT_SYMLINK_NOFOLLOW);
    int ok = raw_svc(57, dir, 0, 0, 0) == 0;
    if (fd < 0) return 0;
    struct stat a, b;
    ok = ok && fcntl((int)fd, F_GETFD) == FD_CLOEXEC && !fstat(original, &a) && !fstat((int)fd, &b) &&
         a.st_dev == b.st_dev && a.st_ino == b.st_ino && stamped &&
         a.st_mtim.tv_sec == times[1].tv_sec && a.st_mtim.tv_nsec == times[1].tv_nsec &&
         utimensat(-1, name, NULL, 0) == -1 && errno == EBADF;
    return !syscall(57, fd) && ok && syscall(57, -1) == -1 && errno == EBADF &&
           check_directory(directory, name);
}

static int check_timer_syscalls(void) {
    errno = ERANGE;
    if (raw_svc(85, -1, 0, 0, 0) != -EINVAL || errno != ERANGE) return 0;
    if (syscall(85, -1, 0) != -1 || errno != EINVAL) return 0;
    long fd = syscall(85, CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd < 0) return 0;
    struct itimerspec spec = {.it_value.tv_sec = 60}, observed = {0};
    int ok = !syscall(86, fd, 0, &spec, NULL) && !syscall(87, fd, &observed) &&
             observed.it_value.tv_sec > 0 && observed.it_value.tv_sec <= 60;
    close((int)fd);
    return ok;
}

static void increment(void* arg) { ++*(int*)arg; }

static int check_remap(void) {
    size_t page = (size_t)getpagesize();
    unsigned char* p = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return 0;
    p[0] = 42;
    unsigned char* q = mremap(p, page, page * 2, MREMAP_MAYMOVE);
    if (q == MAP_FAILED) {
        munmap(p, page);
        return 0;
    }
    int ok = q[0] == 42 && !q[page] && syscall(216, q, page * 2, page, 0, NULL) == (long)q;
    munmap(q, ok ? page : 2 * page);
    return ok;
}

/* The host enters this function from a new thread with SIGWINCH blocked.
   A pthread created here must inherit the guest's explicitly empty set. */
static void* mask_child(void* arg) {
    sigset_t mask;
    return !pthread_sigmask(SIG_SETMASK, NULL, &mask) && !sigismember(&mask, SIGWINCH) ? arg : NULL;
}

int Java_org_aotc_probe_Probe_threadMask(int signal_number) {
    sigset_t initial, empty;
    if (signal_number != SIGWINCH || pthread_sigmask(SIG_SETMASK, NULL, &initial) ||
        sigismember(&initial, SIGWINCH) != 1 || sigemptyset(&empty) ||
        pthread_sigmask(SIG_SETMASK, &empty, NULL)) return 0;
    pthread_t child;
    void* result = NULL;
    int ok = !pthread_create(&child, NULL, mask_child, &initial) && !pthread_join(child, &result) && result == &initial;
    return ok && !pthread_sigmask(SIG_SETMASK, &initial, NULL);
}

static int check_epoll(void) {
    int queue = (int)syscall(20, EPOLL_CLOEXEC);
    if (queue < 0) return 0;
    int fd = eventfd(1, EFD_NONBLOCK);
    struct epoll_event in = {.events = EPOLLIN, .data.u64 = UINT64_C(0x9988776655443322)}, out = {0};
    sigset_t before = {0}, mask = {0}, after = {0};
    int ok = fd >= 0 && !sigprocmask(SIG_SETMASK, NULL, &before) &&
             !sigaddset(&mask, SIGUSR1) && !syscall(21, queue, EPOLL_CTL_ADD, fd, &in) &&
             epoll_pwait(queue, &out, 1, 0, &mask) == 1 && out.events == EPOLLIN &&
             out.data.u64 == in.data.u64 && !sigprocmask(SIG_SETMASK, NULL, &after) &&
             !memcmp(&before, &after, sizeof before);
    out.data.u64 = 0;
    ok = ok && syscall(22, queue, &out, 1, 0, &mask, 4) == -1 && errno == EINVAL &&
         syscall(22, queue, &out, 1, 0, NULL, 8) == 1 && out.data.u64 == in.data.u64 &&
         !syscall(21, queue, EPOLL_CTL_DEL, fd, NULL) && !epoll_pwait(queue, &out, 1, 0, NULL);
    if (fd >= 0) close(fd);
    close(queue);
    return ok;
}

static void check_abi(void* cookie, const char* name, const char* value, uint32_t serial) {
    *(int*)cookie = !strcmp(name, "ro.product.cpu.abi") && !strcmp(value, "arm64-v8a");
}

static int wide_args(wchar_t* text, size_t length, const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    int result = vswprintf(text, length, format, args);
    va_end(args);
    return result;
}

/* Resolve the ABI symbols explicitly. A C macro or compiler builtin would
   classify the inputs in guest code and miss a broken bridge binding. */
static int check_fp_symbols(void) {
    int (*nan_d)(double) = dlsym(RTLD_DEFAULT, "isnan");
    int (*inf_f)(float) = dlsym(RTLD_DEFAULT, "__isinff");
    int (*finite_l)(long double) = dlsym(RTLD_DEFAULT, "isfinitel");
    int (*normal_d)(double) = dlsym(RTLD_DEFAULT, "__isnormal");
    int (*sign_l)(long double) = dlsym(RTLD_DEFAULT, "__signbitl");
    int (*kind_f)(float) = dlsym(RTLD_DEFAULT, "__fpclassifyf");
    int (*kind_d)(double) = dlsym(RTLD_DEFAULT, "__fpclassifyd");
    int (*kind_l)(long double) = dlsym(RTLD_DEFAULT, "__fpclassifyl");
    return nan_d && inf_f && finite_l && normal_d && sign_l && kind_f && kind_d && kind_l &&
           nan_d(NAN) && !nan_d(INFINITY) && !nan_d(-0.) &&
           inf_f(-INFINITY) && !inf_f(NAN) && finite_l(0x1p12000L) && !finite_l(INFINITY) &&
           normal_d(-1.) && !normal_d(0x1p-1074) && sign_l(-0.L) && !sign_l(0.L) &&
           kind_f(0x1p-149f) == FP_SUBNORMAL && kind_f(1.f) == FP_NORMAL &&
           kind_d(-0.) == FP_ZERO && kind_d(INFINITY) == FP_INFINITE && kind_d(NAN) == FP_NAN &&
           kind_l(0x1p-16494L) == FP_SUBNORMAL && kind_l(0x1p-16382L) == FP_NORMAL;
}

static int check_quad_math(void) {
    typedef long double Q;
    typedef long double _Complex Z;
    Q (*root)(Q) = dlsym(RTLD_DEFAULT, "sqrtl");
    Q (*fused)(Q, Q, Q) = dlsym(RTLD_DEFAULT, "fmal");
    Q (*frac)(Q, Q*) = dlsym(RTLD_DEFAULT, "modfl");
    Q (*split)(Q, int*) = dlsym(RTLD_DEFAULT, "frexpl");
    Q (*scale)(Q, int) = dlsym(RTLD_DEFAULT, "ldexpl");
    double (*step)(double, Q) = dlsym(RTLD_DEFAULT, "nexttoward");
    Z (*conjugate)(Z) = dlsym(RTLD_DEFAULT, "conjl");
    Q (*magnitude)(Z) = dlsym(RTLD_DEFAULT, "cabsl");
    long long (*rounded)(Q) = dlsym(RTLD_DEFAULT, "llrintl");
    if (!root || !fused || !frac || !split || !scale || !step || !conjugate || !magnitude || !rounded) return 0;
    const Q extra = 1.L + 0x1p-100L;
    int exponent = 0;
    Q integer = 0;
    Z z;
    __real__ z = 3;
    __imag__ z = -4;
    Z opposite = conjugate(z);
    errno = ERANGE;
    if (root(0x1p12000L) != 0x1p6000L || fused(extra, 1.L, -1.L) != 0x1p-100L ||
        frac(extra, &integer) != 0x1p-100L || integer != 1.L ||
        split(0x1p12000L, &exponent) != 0.5L || exponent != 12001 ||
        scale(0.5L, exponent) != 0x1p12000L || step(1., extra) != 0x1.0000000000001p0 ||
        __real__ opposite != 3 || __imag__ opposite != 4 || magnitude(z) != 5 || errno != ERANGE) return 0;
    int previous = fegetround();
    if (previous < 0 || fesetround(FE_DOWNWARD)) return 0;
    int ok = rounded(-1.25L) == -2 && rounded(0x1.00000000000008p+53L) == 9007199254740993LL;
    return !fesetround(previous) && ok;
}

static int check_wide(void) {
    wchar_t text[64];
    volatile wint_t letter = L'A';
    if (!iswalpha(letter) || !iswupper(letter) || iswlower(letter) || towupper(L'a') != letter) return 0;
    int n = swprintf(text, 64, L"\u9875%*.*ls/%d/%.1f/%%", 3, 2, L"abc", -7, 2.5);
    if (n != 13 || wcscmp(text, L"\u9875 ab/-7/2.5/%") || wcsspn(text, L"\u9875 ab") != 4) return 0;
    n = wide_args(text, 64, L"%lc%u%u%u%u%u%u%lld:%s", L'Z', 1u, 2u, 3u, 4u, 5u, 6u, 4294967297LL, "OK");
    if (n != 20 || wcscmp(text, L"Z1234564294967297:OK")) return 0;
    n = wide_args(text, 64, L"%4$*1$.*2$Lf %3$ls/%3$ls", 5, 2, L"ok", 3.25L);
    if (n != 11 || wcscmp(text, L" 3.25 ok/ok")) return 0;
    /* Six integers spill x7, then eight ordinary doubles consume v0..v7.
       The following quad must skip eight bytes of stack alignment padding. */
    n = wide_args(text, 64, L"%d%d%d%d%d%d/%.0f%.0f%.0f%.0f%.0f%.0f%.0f%.0f/%.2Lf/%d",
                  1, 2, 3, 4, 5, 6, 1., 2., 3., 4., 5., 6., 7., 8., -7.75L, 91);
    if (n != 24 || wcscmp(text, L"123456/12345678/-7.75/91")) return 0;
    char buf[64];
    n = snprintf(buf, sizeof buf, "%3$.*2$Lf/%1$s/%1$s", "XY", 20, 0x1.0000000000000001p0L);
    if (n != 28 || strcmp(buf, "1.00000000000000000005/XY/XY")) return 0;
    errno = 0;
    if (wide_args(text, 64, L"%2$ls", 1, L"unused") != -1 || errno != EINVAL) return 0;
    text[4] = L'!';
    return swprintf(text, 4, L"%ls", L"abcd") < 0 && text[4] == L'!';
}

static volatile unsigned hook_order;
static void prepare_one(void) { hook_order = hook_order * 10 + 1; }
static void prepare_two(void) { hook_order = hook_order * 10 + 2; }
static void parent_one(void) { hook_order = hook_order * 10 + 3; }
static void parent_two(void) { hook_order = hook_order * 10 + 4; }
static void unexpected_child(void) { hook_order = 9; }

static int check_process_errors(void) {
    typedef void (*action)(void);
    int (*atfork)(action, action, action) = dlsym(RTLD_DEFAULT, "pthread_atfork");
    int (*reg)(action, action, action, void*) = dlsym(RTLD_DEFAULT, "__register_atfork");
    int (*clone_fn)(int (*)(void*), void*, int, void*, ...) = dlsym(RTLD_DEFAULT, "clone");
    pid_t (*vfork_fn)(void) = dlsym(RTLD_DEFAULT, "vfork");
    pid_t (*fork_fn)(void) = dlsym(RTLD_DEFAULT, "fork");
    if (!atfork || !reg || !clone_fn || !vfork_fn || !fork_fn) return 0;
    errno = 0;
    if (clone_fn(NULL, NULL, 0, NULL) != -1 || errno != ENOSYS) return 0;
    errno = ERANGE;
    if (atfork(prepare_one, parent_one, unexpected_child) || errno != ERANGE ||
        reg(prepare_two, parent_two, unexpected_child, NULL) || errno != ERANGE) return 0;
    if (fork_fn() != -1 || errno != ENOSYS || hook_order != 2134) return 0;
    errno = 0;
    return vfork_fn() == -1 && errno == ENOSYS && hook_order == 2134;
}

int check_thread_exit(void);

static int check_runtime(void) {
    if (!check_process_errors() || !check_thread_exit()) return 0;
    const uintptr_t* tp;
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(tp));
    if (tp[1] != (uintptr_t)pthread_self() || pthread_gettid_np(pthread_self()) != gettid()) return 0;
    int abi = 0;
    const prop_info* prop = __system_property_find("ro.product.cpu.abi");
    if (!prop) return 0;
    __system_property_read_callback(prop, check_abi, &abi);
    char key[PROP_NAME_MAX], property[PROP_VALUE_MAX];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    if (__system_property_read(prop, key, property) != 9 || strcmp(key, "ro.product.cpu.abi") ||
        strcmp(property, "arm64-v8a") || __system_property_read(prop, NULL, property) != 9) return 0;
#pragma clang diagnostic pop
    cpu_set_t set;
    if (!abi || sched_getaffinity(0, sizeof set, &set) || !CPU_COUNT(&set)) return 0;
    char state[128] __attribute__((aligned(8)));
    char* previous = initstate(123, state, sizeof state);
    if (!previous) return 0;
    long first = random();
    srandom(123);
    long second = random();
    if (!setstate(previous) || first != second || !getprogname()) return 0;
    int count = 0;
    pthread_cleanup_push(increment, &count);
    pthread_cleanup_push(increment, &count);
    pthread_cleanup_pop(0);
    pthread_cleanup_pop(1);
    wchar_t text[8];
    wmemset(text, 0, 8);
    wcscpy(text, L"ab");
    wcscat(text, L"cd");
    if (count != 1 || wcscmp(text, L"abcd") || wcschr(text, L'c') != text + 2) return 0;
    int fd = eventfd(0, EFD_NONBLOCK);
    if (fd < 0) return 0;
    struct pollfd wait = {fd, POLLIN, 0};
    struct timespec now = {0};
    eventfd_t value = 0;
    int ok = ppoll(&wait, 1, &now, NULL) == 0 && eventfd_write(fd, 42) == 0 &&
             ppoll(&wait, 1, &now, NULL) == 1 && (wait.revents & POLLIN) &&
             eventfd_read(fd, &value) == 0 && value == 42;
    close(fd);
    return ok;
}

/* Indirect destinations after a return and a conditional branch.
   No relocation names the individual cases. */
extern int hidden_switch(unsigned index);
extern int inline_words(unsigned index);
extern int link_offset(void);
extern int table_switch(unsigned index);
extern int signed_switch(unsigned index);
__asm__(".text\n"
        ".p2align 2\n"
        ".pushsection .rodata\n"
        ".p2align 1\n"
        ".Lcases: .hword 0, 2\n"
        ".fill 94, 2, 0\n"
        ".hword 3\n"
        ".p2align 2\n"
        ".Lsigned: .word -12, -4\n"
        ".fill 94, 4, -12\n"
        ".word 0\n"
        ".popsection\n"
        ".hidden signed_switch\n"
        "signed_switch:\n"
        "mov w12, w0\n"
        "cmp w0, #96\n"
        "b.hi 2f\n"
        "mov w13, w12\n"
        "adrp x9, .Lsigned\n"
        "add x9, x9, :lo12:.Lsigned\n"
        "adr x10, 1f\n"
        "ldrsw x11, [x9, x13, lsl #2]\n"
        "add x10, x10, x11\n"
        "mov w0, #41\n"
        "br x10\n"
        "mov w0, #40\n"
        "ret\n"
        "mov w0, #42\n"
        "1: add w0, w0, #1\n"
        "ret\n"
        "2: mov w0, #0\n"
        "ret\n"
        ".hidden table_switch\n"
        "table_switch:\n"
        "mov w12, w0\n"
        "cmp w0, #96\n"
        "b.hi 2f\n"
        "mov w13, w12\n"
        "adrp x9, .Lcases\n"
        "add x9, x9, :lo12:.Lcases\n"
        "adr x10, 1f\n"
        "ldrh w11, [x9, x13, lsl #1]\n"
        "add x10, x10, x11, lsl #2\n"
        "mov w0, #41\n"
        "br x10\n"
        "1: mov w0, #40\n"
        "ret\n"
        "mov w0, #42\n"
        "add w0, w0, #1\n"
        "ret\n"
        "2: mov w0, #0\n"
        "ret\n"
        ".hidden link_offset\n"
        "link_offset:\n"
        "mov x9, x30\n"
        "bl 1f\n"
        "mov x1, x0\n"
        "add x1, x1, #24\n"
        "br x1\n"
        "1: mov x0, x30\n"
        "ret\n"
        "mov w0, #0\n"
        "mov w0, #42\n"
        "mov x30, x9\n"
        "ret\n"
        ".hidden inline_words\n"
        "inline_words:\n"
        "adr x8, 1f\n"
        "add x8, x8, w0, uxtw #2\n"
        "br x8\n"
        "1: ret\n"
        ".rept 5\n"
        "nop\n"
        ".endr\n"
        "mov w0, #42\n"
        "ret\n"
        ".hidden hidden_switch\n"
        "hidden_switch:\n"
        "adr x8, 1f\n"
        "add x8, x8, x0, lsl #3\n"
        "br x8\n"
        "1: mov w0, #39\n"
        "ret\n"
        "mov w0, #40\n"
        "ret\n"
        "mov w0, #41\n"
        "cbz w0, 2f\n"
        "mov w0, #42\n"
        "2: ret\n");

/* A guest fetch from a non-executable data page must reach its signal
   handler, without starting a compiler or executing host bytes. */
static volatile sig_atomic_t caught_fetch;
static void fetch_fault(int signo, siginfo_t* info, void* context) {
    ucontext_t* uc = context;
    if (signo == SIGSEGV && (uintptr_t)info->si_addr == uc->uc_mcontext.pc)
        caught_fetch = info->si_code;
    uc->uc_mcontext.pc = uc->uc_mcontext.regs[30];
}

static int check_fetch_fault(void) {
    struct sigaction action = {.sa_sigaction = fetch_fault, .sa_flags = SA_SIGINFO}, saved;
    if (sigaction(SIGSEGV, &action, &saved)) return 0;
    void* page = mmap(NULL, 4096, PROT_READ, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    caught_fetch = 0;
    if (page != MAP_FAILED) {
        ((void (*)(void))page)();
        munmap(page, 4096);
    }
    int protected_page = caught_fetch == SEGV_ACCERR;
    caught_fetch = 0;
    void (*volatile unmapped)(void) = (void (*)(void))(uintptr_t)4;
    unmapped();
    return !sigaction(SIGSEGV, &saved, NULL) && protected_page && caught_fetch == SEGV_MAPERR;
}

/* Aliases keep the test independent of compiler fortify rewrites. */
extern char* copy_end(char*, const char*) __asm__("stpcpy");
extern int checked_print(char*, int, size_t, const char*, ...) __asm__("__sprintf_chk");
extern int checked_limit(char*, size_t, int, size_t, const char*, ...) __asm__("__snprintf_chk");

/* libsibling.so exports the same name from a different local group. */
int scope_value(void) { return 42; }
static int (*volatile local_value)(void) = scope_value;

static int check_scope(void) {
    typedef int (*Value)(void);
    if (dlopen("liboptional.so", RTLD_NOW | RTLD_NOLOAD) || !dlerror() || dlerror()) return 0;
    void* optional = dlopen("liboptional.so", RTLD_NOW);
    if (!optional || dlopen("liboptional.so", RTLD_NOW | RTLD_NOLOAD) != optional) return 0;
    Value init_count = (Value)dlsym(optional, "init_count");
    if (!init_count || init_count() != 1 || dlclose(optional) || dlclose(optional)) return 0;
    /* A non-library handle cannot resolve even a valid system name. */
    if (dlsym(&optional, "strlen") || !dlerror() || dlerror() ||
        dlclose(&optional) != -1 || !dlerror() || dlerror()) return 0;
    Value current = (Value)dlsym(RTLD_DEFAULT, "scope_value");
    if (local_value() != 42 || !current || current() != 42 || dlsym(RTLD_DEFAULT, "twice")) return 0;
    void* sibling = dlopen("libsibling.so", RTLD_NOW | RTLD_LOCAL);
    if (!sibling) return 0;
    Value other = (Value)dlsym(sibling, "scope_value");
    if (!other || other() != 19 ||
        dlopen("libsibling.so", RTLD_NOW | RTLD_NOLOAD | RTLD_GLOBAL) != sibling) return 0;
    Value promoted = (Value)dlsym(RTLD_DEFAULT, "scope_value");
    return promoted && promoted() == 19 && local_value() == 42;
}

static int check_system_cpp(void) {
    void* cpp = dlopen("libstdc++.so", RTLD_NOW);
    if (!cpp) return 0;
    void* (*allocate)(size_t) = dlsym(cpp, "_Znam");
    void (*destroy)(void*) = dlsym(cpp, "_ZdaPv");
    int (*acquire)(uint64_t*) = dlsym(cpp, "__cxa_guard_acquire");
    void (*release)(uint64_t*) = dlsym(cpp, "__cxa_guard_release");
    void (*cancel)(uint64_t*) = dlsym(cpp, "__cxa_guard_abort");
    if (!allocate || !destroy || !acquire || !release || !cancel) return 0;
    /* Code may inspect the guest entry as data before calling it. */
    if (*(const volatile uint32_t*)(uintptr_t)allocate != 0) return 0;
    uint64_t guard = 0;
    if (!acquire(&guard)) return 0;
    cancel(&guard);
    if (!acquire(&guard)) return 0;
    unsigned char* p = allocate(64);
    if (!p) return 0;
    memset(p, 42, 64);
    int value = p[63];
    destroy(p);
    release(&guard);
    return value == 42 && (guard & 1) && !acquire(&guard);
}

static int only_dots(const struct dirent* d) {
    return !strcmp(d->d_name, ".") || !strcmp(d->d_name, "..");
}
static int reverse_names(const struct dirent** a, const struct dirent** b) {
    return strcmp((*b)->d_name, (*a)->d_name);
}
static int check_process(const char* dir) {
    struct dirent** list = NULL;
    int count = scandir(dir, &list, only_dots, reverse_names);
    if (count < 0) return 0;
    int sorted = count == 2 && !strcmp(list[0]->d_name, "..") && !strcmp(list[1]->d_name, ".");
    for (int i = 0; i < count; ++i) free(list[i]);
    free(list);
    if (!sorted) return 0;
    FILE* f = fopen("/proc/self/status", "r");
    if (!f) return 0;
    char line[512];
    unsigned uid = (unsigned)-1;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "Uid: %u", &uid) == 1) break;
    fclose(f);
    if (uid != getuid()) return 0;
    int fd = open("/proc/self/cmdline", O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = read(fd, line, sizeof line);
    close(fd);
    return n >= (ssize_t)sizeof "org.aotc.probe" &&
           !memcmp(line, "org.aotc.probe", sizeof "org.aotc.probe");
}

/* MPEG-1 Layer III stereo silence. No microphone, network or audio output.
   Read frames through the extractor and require actual PCM from the codec. */
static int check_media(int fd) {
    uint8_t frame[417] = {0xff, 0xfb, 0x90, 0x00}; /* 128 kb/s at 44100 Hz */
    for (int i = 0; i < 12; ++i)
        if (write(fd, frame, sizeof frame) != sizeof frame) return 0;
    AMediaExtractor* ex = AMediaExtractor_new();
    AMediaFormat* fmt = NULL;
    AMediaCodec* codec = NULL;
    int started = 0, pcm = 0, sent = 0;
    const char* mime = NULL;
    float rate = 0;
    if (!ex || AMediaExtractor_setDataSourceFd(ex, fd, 0, 12 * sizeof frame) != AMEDIA_OK ||
        AMediaExtractor_getTrackCount(ex) != 1 || AMediaExtractor_selectTrack(ex, 0) != AMEDIA_OK)
        goto done;
    fmt = AMediaExtractor_getTrackFormat(ex, 0);
    if (!fmt || !AMediaFormat_getString(fmt, AMEDIAFORMAT_KEY_MIME, &mime) || strcmp(mime, "audio/mpeg"))
        goto done;
    codec = AMediaCodec_createDecoderByType(mime);
    AMediaFormat_setFloat(fmt, "aotc-rate", 1.25f);
    if (!AMediaFormat_getFloat(fmt, "aotc-rate", &rate) || rate != 1.25f || !codec ||
        AMediaCodec_configure(codec, fmt, NULL, NULL, 0) != AMEDIA_OK ||
        AMediaCodec_start(codec) != AMEDIA_OK) goto done;
    started = 1;
    for (int i = 0; i < 40 && !pcm; ++i) {
        ssize_t in = sent < 12 ? AMediaCodec_dequeueInputBuffer(codec, 10000) : -1;
        if (in >= 0) {
            size_t cap = 0;
            uint8_t* data = AMediaCodec_getInputBuffer(codec, in, &cap);
            ssize_t size = data ? AMediaExtractor_readSampleData(ex, data, cap) : -1;
            if (size <= 0 || (size_t)size > cap || AMediaCodec_queueInputBuffer(
                    codec, in, 0, size, AMediaExtractor_getSampleTime(ex), 0) != AMEDIA_OK) break;
            ++sent;
            AMediaExtractor_advance(ex);
        }
        AMediaCodecBufferInfo info = {0};
        ssize_t out = AMediaCodec_dequeueOutputBuffer(codec, &info, 20000);
        if (out >= 0) {
            size_t cap = 0;
            uint8_t* data = AMediaCodec_getOutputBuffer(codec, out, &cap);
            if (data && info.size > 0 && info.offset >= 0 && (size_t)info.offset + info.size <= cap &&
                !(info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG)) pcm = info.size;
            if (AMediaCodec_releaseOutputBuffer(codec, out, false) != AMEDIA_OK) pcm = 0;
        }
    }
done:
    __android_log_print(ANDROID_LOG_INFO, "AotcProbe", "media track=%d started=%d sent=%d pcm=%d",
                        fmt != NULL, started, sent, pcm);
    if (started) AMediaCodec_stop(codec);
    if (codec) AMediaCodec_delete(codec);
    if (fmt) AMediaFormat_delete(fmt);
    if (ex) AMediaExtractor_delete(ex);
    return pcm > 0;
}

_Static_assert(offsetof(FTSENT, fts_info) == 102 && offsetof(FTSENT, fts_name) == 120,
               "unexpected guest file tree entry");
static int check_file_walk(char* path, int fd) {
    long limit = pathconf(path, _PC_NAME_MAX);
    if (limit <= 0 || fpathconf(fd, _PC_NAME_MAX) != limit) return 0;
    errno = 0;
    if (fpathconf(fd, -1) != -1 || errno != EINVAL) return 0;

    char* roots[] = {path, NULL};
    FTS* tree = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR | FTS_NOSTAT, NULL);
    if (!tree) return 0;
    FTSENT* node = fts_read(tree);
    int ok = node && node->fts_level == FTS_ROOTLEVEL && node->fts_info == FTS_F &&
             !strcmp(node->fts_path, path) && !strcmp(node->fts_name, strrchr(path, '/') + 1);
    errno = 0;
    ok = ok && !fts_read(tree) && !errno;
    return !fts_close(tree) && ok;
}

static int check_io(ANativeActivity* activity) {
    if (!check_process(activity->internalDataPath)) return 0;
    if (accept4(-1, NULL, NULL, SOCK_CLOEXEC) != -1 || errno != EBADF) return 0;
    if (!check_scope() || !check_system_cpp() || !check_control_messages()) return 0;
    if (!check_fetch_fault()) return 0;
    if (table_switch(0) != 40 || table_switch(1) != 43 || table_switch(96) != 42 || table_switch(97) != 0) return 0;
    if (signed_switch(0) != 40 || signed_switch(1) != 43 || signed_switch(96) != 42 || signed_switch(97) != 0) return 0;
    if (link_offset() != 42) return 0;
    if (inline_words(0) || inline_words(6) != 42) return 0;
    if (hidden_switch(0) != 39 || hidden_switch(1) != 40 || hidden_switch(3) != 42) return 0;
    if (!check_timer_syscalls() || !check_epoll() || !check_remap() || !check_file_syscalls()) return 0;
    errno = ERANGE;
    if (raw_svc(-1, 0, 0, 0, 0) != -ENOSYS || errno != ERANGE ||
        raw_svc(172, 0, 0, 0, 0) != getpid() || raw_svc(178, 0, 0, 0, 0) != gettid()) return 0;
    if (!check_pipe() || !check_runtime() || !check_wide() || !check_fp_symbols() || !check_quad_math()) return 0;
    char buf[650], *text = NULL;
    /* stpcpy returns the address of the terminator, even for an empty string. */
    if (copy_end(buf, "arm") != buf + 3 || copy_end(buf + 3, "64") != buf + 5 ||
        copy_end(buf + 5, "") != buf + 5 || strcmp(buf, "arm64")) return 0;
    if (checked_print(buf, 0, sizeof buf, "%s-%d%d%d%d", "arm", 6, 4, 2, 1) != 8 ||
        strcmp(buf, "arm-6421") || memmem(buf, 8, "642", 3) != buf + 4 ||
        fnmatch("arm-64??", buf, 0) || !fnmatch("arm-65*", buf, 0)) return 0;
    if (checked_limit(buf, 4, 0, sizeof buf, "%d%d%d%d", 1, 2, 3, 4) != 4 ||
        strcmp(buf, "123")) return 0;
    if (snprintf(buf, sizeof buf, "%*.*s:%hhd", 620, 3, "abcd", -2) != 623 ||
        strcmp(buf + 617, "abc:-2") || snprintf(NULL, 0, "%0600u", 7u) != 600) return 0;
    int written = asprintf(&text, "A%cB%u", 0, 42u);
    int formatted = written == 5 && text && !memcmp(text, "A\0B42", 6);
    free(text);
    if (!formatted) return 0;
    char path[1024];
    int length = snprintf(path, sizeof path, "%s/io-XXXXXX", activity->internalDataPath);
    if (length < 0 || (size_t)length >= sizeof path) return 0;
    int file = mkstemp(path);
    if (file < 0) return 0;
    int opened = check_openat(activity->internalDataPath, path, file);
    int walked = check_file_walk(path, file);
    unlink(path);
    if (!opened || !walked) {
        __android_log_print(ANDROID_LOG_ERROR, "AotcProbe", "openat=%d file walk=%d errno=%d", opened, walked, errno);
        close(file);
        return 0;
    }
    struct statfs fs;
    int allocated = !fstatfs(file, &fs) && fs.f_bsize && posix_fallocate64(file, 0, 4096) == 0 &&
                    !posix_fadvise(file, 0, 4096, POSIX_FADV_NORMAL) &&
                    posix_fadvise(-1, 0, 4096, POSIX_FADV_NORMAL) == EBADF && lseek(file, 0, SEEK_END) == 4096;
    void* page = mmap64(NULL, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE, file, 0);
    int intact = page != MAP_FAILED && lseek(file, 0, SEEK_END) == 4096;
    if (page != MAP_FAILED) munmap(page, 8192);
    int decoded = !ftruncate(file, 0) && !lseek(file, 0, SEEK_SET) && check_media(file);
    FILE* stream = fdopen(file, "r+");
    if (!stream) {
        close(file);
        return 0;
    }
    fpos_t pos;
    int restored = !fseek(stream, 0, SEEK_END) && putc(42, stream) == 42 &&
                   !fseek(stream, -1, SEEK_END) && fgetc(stream) == 42 &&
                   !fseek(stream, 0, SEEK_SET) && !fgetpos(stream, &pos) &&
                   fgetc(stream) == 0xff && !fsetpos(stream, &pos) && fgetc(stream) == 0xff;
    fclose(stream);
    if (!allocated || !intact || !decoded || !restored) return 0;
    if (android_get_device_api_level() != activity->sdkVersion) return 0;
    int fd = open("/proc/self/aotc-missing-file", O_RDONLY);
    if (fd >= 0 || errno != ENOENT) return 0;
    fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd < 0) return 0;
    struct itimerspec spec = {0};
    ALooper* loop = ALooper_forThread();
    int ok = loop && timerfd_settime(fd, 0, &spec, NULL) == 0 &&
             timerfd_gettime(fd, &spec) == 0 &&
             ALooper_addFd(loop, fd, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT, never_ready, NULL) == 1 &&
             ALooper_removeFd(loop, fd) == 1;
    close(fd);
    return ok;
}

#include "dynamic.inc"
#include "call_bench.inc"

static void start(ANativeActivity* activity) {
    int* state = activity->instance;
    if (!state || *state != 1 || !check_io(activity)) return;
    char path[] = "books/one/chapter.txt";
    lldiv_t result = lldiv(-43, 7);
    if (result.quot != -6 || result.rem != -1 || strcmp(dirname(path), "books/one")) return;
    if (state[1] == 5) {
        *state = call_benchmark(5);
        return;
    }
    if (state[1] == 7) {
        *state = reuse_benchmark();
        return;
    }
    if (state[1] == 6) {
        *state = mutable_benchmark();
        return;
    }
    if (state[1] == 3) {
        *state = dynamic_arithmetic();
        return;
    }
    /* The static bridge must report unsupported executable mappings before
       a VM attempts to branch into an untranslated anonymous page. */
    size_t size = 65536;
    void* mem = mmap(NULL, size, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem != MAP_FAILED) {
        munmap(mem, size);
        return;
    }
    if (errno != EACCES) return;
    mem = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) return;
    *(volatile int*)mem = 42;
    if (mprotect(mem, size, PROT_READ | PROT_EXEC) == -1 && errno == EACCES &&
        !mprotect(mem, size, PROT_READ) && *(volatile int*)mem == 42)
        *state = state[1] == 4 ? call_benchmark(4) : 2;
    munmap(mem, size);
}

static void destroy(ANativeActivity* activity) {
    int* state = activity->instance;
    if (state && *state == 2) *state = 3;
}

void ANativeActivity_onCreate(ANativeActivity* activity, void* saved, size_t size) {
    JNIEnv* env = NULL;
    if (!saved || size != 2 * sizeof(int) || (*activity->vm)->GetEnv(activity->vm, (void**)&env, JNI_VERSION_1_6)
        != JNI_OK || !env || env != activity->env) return;
    AConfiguration* config = AConfiguration_new();
    if (!config) return;
    AConfiguration_delete(config);
    activity->instance = saved;
    *(int*)saved = 1;
    activity->callbacks->onStart = start;
    activity->callbacks->onDestroy = destroy;
}

/* Exercise libc's private file path with a nonzero offset. A private
   patch must neither leak into the backing file nor survive a remap. */
jint Java_org_aotc_probe_Probe_fileCode(jlong directory, jint hybrid) {
    char path[1024];
    int n = snprintf(path, sizeof path, "%s/code-XXXXXX", (const char*)(uintptr_t)directory);
    if (n < 0 || (size_t)n >= sizeof path) return 0;
    int fd = mkstemp(path);
    if (fd < 0) return 0;
    size_t page = (size_t)getpagesize();
    const uint32_t code[] = {0x52800540, 0xd65f03c0}; /* mov w0,#42; ret */
    int rx = PROT_READ | PROT_EXEC;
    int ok = 0;
    uint32_t* p = MAP_FAILED;
    if (unlink(path) || ftruncate(fd, 2 * page) ||
        pwrite(fd, code, sizeof code, page) != sizeof code) goto done;
    p = mmap(NULL, page, rx, MAP_SHARED, fd, page);
    if (p != MAP_FAILED || errno != EACCES) goto done;
    p = mmap(NULL, page, rx, MAP_PRIVATE, fd, page);
    if (!hybrid) {
        ok = p == MAP_FAILED && errno == EACCES;
        goto done;
    }
    if (p == MAP_FAILED || ((int (*)(void))p)() != 42 ||
        mprotect(p, page, PROT_READ | PROT_WRITE)) goto done;
    *p = 0x52800560; /* mov w0,#43 */
    __builtin___clear_cache((char*)p, (char*)(p + 1));
    if (mprotect(p, page, rx) || ((int (*)(void))p)() != 43) goto done;
    if (munmap(p, page)) goto done;
    p = mmap64(NULL, page, rx, MAP_PRIVATE, fd, page);
    ok = p != MAP_FAILED && ((int (*)(void))p)() == 42;
done:
    if (p != MAP_FAILED && munmap(p, page)) ok = 0;
    return close(fd) == 0 && ok;
}
