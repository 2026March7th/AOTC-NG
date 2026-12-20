/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Android x86-64. Run as the owner of a private cache, outside the app's
   startup path. Preparation loads dependencies but never enters guest code. */
#include "native_bridge.h"
#include <dlfcn.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char** argv) {
    if (argc < 4 || argv[1][0] != '/' || argv[2][0] != '/') {
        fprintf(stderr, "usage: aotc-prepare /path/libaotc.so /private/cache /path/lib.so [...]\n");
        return 2;
    }
    struct stat st;
    if (!geteuid() || lstat(argv[2], &st) || !S_ISDIR(st.st_mode) ||
        st.st_uid != geteuid() || (st.st_mode & 0077) || access(argv[2], W_OK | X_OK)) {
        fprintf(stderr, "run as the non-root owner of a private directory (0700)\n");
        return 2;
    }
    umask(0077);
    if (setenv("AOTC_MODE", "prepare", 1) || setenv("AOTC_CACHE", argv[2], 1)) return 1;
    void* bridge = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!bridge) {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
    const NativeBridgeCallbacks* nb = dlsym(bridge, "NativeBridgeItf");
    void (*stats)(uint64_t*, uint64_t*, uint64_t*, uint64_t*) = dlsym(bridge, "aotc_translation_stats");
    if (!nb || nb->version != 8 || !stats) {
        fprintf(stderr, "expected the matching AOTC-NG bridge\n");
        return 1;
    }
    if (!nb->initialize(NULL, argv[2], "x86_64")) {
        fprintf(stderr, "initialize: %s\n", nb->getError());
        return 1;
    }
    for (int i = 3; i < argc; ++i) {
        if (argv[i][0] != '/' || !nb->isSupported(argv[i])) {
            fprintf(stderr, "expected an absolute ARM64 ELF or APK member path: %s\n", argv[i]);
            return 2;
        }
        if (!nb->loadLibrary(argv[i], RTLD_NOW)) {
            fprintf(stderr, "%s: %s\n", argv[i], nb->getError());
            return 1;
        }
    }
    uint64_t builds, hits, misses, runs;
    stats(&builds, &hits, &misses, &runs);
    printf("builds=%" PRIu64 " hits=%" PRIu64 " misses=%" PRIu64 " guest=%" PRIu64 "\n",
           builds, hits, misses, runs);
    return misses || runs || !(builds || hits);
}
