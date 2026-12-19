/* NDK 交叉编译官方 bridge 的适配前导头：补齐 bionic 相对 glibc 的少量差异。
 * 官方源码一行不改，只通过 -include 注入本文件。 */
#include <complex.h>
/* 官方 hle_gles/hle_icu/gl_program.c 用标识符 I 做枚举/变量；NDK 的 complex.h
 * 把 I 定义成宏（官方上游用 C23 编译器无此问题），这里只 undef I。
 * 注意保留 complex 本身：官方 hle_libm.c 用了合法的 `double complex` 类型。 */
#undef I
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <zlib.h>
#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif
#ifndef MFD_ALLOW_SEALING
#define MFD_ALLOW_SEALING 0x0002U
#endif
#if !defined(__ANDROID_API__) || __ANDROID_API__ < 30
static inline int memfd_create(const char* name, unsigned int flags) {
    return (int)syscall(__NR_memfd_create, name, flags);
}
#endif
#ifndef ZLIB_VERSION
#define ZLIB_VERSION "1.2"
#endif
extern int uncompress2(Bytef* dest, uLongf* destLen, const Bytef* source, uLong* sourceLen);
extern size_t gzfread(void* buf, size_t size, size_t nitems, gzFile file);
extern size_t gzfwrite(const void* buf, size_t size, size_t nitems, gzFile file);
extern int getentropy(void* buffer, size_t length);
extern int sched_getcpu(void);

#define link snx_gl_local_link
#define access snx_glslc_local_access
