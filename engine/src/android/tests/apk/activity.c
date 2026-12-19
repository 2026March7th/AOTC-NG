/* ARM64 half of the NativeActivity test. No application-specific libraries. */
#include <android/configuration.h>
#include <android/native_activity.h>
#include <libgen.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

static void start(ANativeActivity* activity) {
    int* state = activity->instance;
    if (!state || *state != 1) return;
    char path[] = "books/one/chapter.txt";
    lldiv_t result = lldiv(-43, 7);
    if (result.quot != -6 || result.rem != -1 || strcmp(dirname(path), "books/one")) return;
    /* JIT-style code generation with an advisory address near guest text.
       The host only ever needs read access to these AArch64 instructions. */
    size_t size = 65536;
    void* hint = (void*)(((uintptr_t)start & ~(size - 1)) - (16u << 20));
    void* mem = mmap(hint, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) return;
    const uint32_t code[] = {0x52800540, 0xd65f03c0}; /* mov w0, #42; ret */
    memcpy(mem, code, sizeof code);
    if (!mprotect(mem, size, PROT_READ | PROT_EXEC) && ((int (*)(void))mem)() == 42) *state = 2;
    munmap(mem, size);
}

static void destroy(ANativeActivity* activity) {
    int* state = activity->instance;
    if (state && *state == 2) *state = 3;
}

void ANativeActivity_onCreate(ANativeActivity* activity, void* saved, size_t size) {
    JNIEnv* env = NULL;
    if (!saved || size != sizeof(int) || (*activity->vm)->GetEnv(activity->vm, (void**)&env, JNI_VERSION_1_6)
        != JNI_OK || !env || env != activity->env) return;
    AConfiguration* config = AConfiguration_new();
    if (!config) return;
    AConfiguration_delete(config);
    activity->instance = saved;
    *(int*)saved = 1;
    activity->callbacks->onStart = start;
    activity->callbacks->onDestroy = destroy;
}
