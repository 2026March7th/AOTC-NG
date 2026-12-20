/* SPDX-License-Identifier: GPL-3.0-or-later
   Private to bridge.c. All mutation after bootstrap is under b.lock. */
#ifdef __ANDROID__
#include "android/bridge/placement.h"
#include <fcntl.h>
#include <sys/stat.h>

static Placement layout;
static size_t pending_layout, recorded;
static int recording_fd = -1;

static void placement_open(const char* cache) {
    if (!cache || !*cache) return;
    const char* opt = getenv("AOTC_LAYOUT");
    if (opt && !strcmp(opt, "0")) return;
    char file[768];
    int n = snprintf(file, sizeof file, "%s/placement-v1", cache);
    if (n <= 0 || (size_t)n >= sizeof file) return;
    int flags = O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
    if (b.prepare && opt && !strcmp(opt, "record")) {
        /* Opt in only in a new private staging directory. The helper exits
           after preparation and the caller publishes the directory on success. */
        recording_fd = open(file, flags | O_WRONLY | O_CREAT | O_EXCL, 0600);
        return;
    }
    int fd = open(file, flags | O_RDONLY);
    if (fd < 0) return;
    struct stat st;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() &&
        !(st.st_mode & 0077) && st.st_size > 0 && (uint64_t)st.st_size <= sizeof layout.hints &&
        read(fd, layout.hints, st.st_size) == st.st_size) pending_layout = (size_t)st.st_size;
    close(fd);
}

static uint64_t placement_lookup(const char* path, size_t size, size_t align) {
    const char* slash = strrchr(path, '/');
    const char* leaf = slash ? slash + 1 : path;
    if (recording_fd >= 0) {
        PlacementHint h;
        if (recorded == PLACEMENT_LIMIT || !placement_hint(&h, leaf, size, align) ||
            write(recording_fd, &h, sizeof h) != sizeof h) {
            close(recording_fd);
            recording_fd = -1;
        } else {
            ++recorded;
        }
        return 0;
    }
    if (pending_layout) {
        /* Leave at least three quarters of the remaining window for other
           modules. Do this after bootstrap's own fixed reservation. */
        uint64_t end = b.next + (b.exports_base - b.next) / 4;
        b.next = placement_plan(&layout, pending_layout, b.next, end);
        pending_layout = 0;
        if (profile) aotc_logf(4, "aotc-diag", "LAYOUT", "planned=%zu", layout.count);
    }
    return placement_take(&layout, leaf, size, align);
}
#endif
