"""Compile the actual emitter cache wrapper with a deterministic CPU probe."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from trace_codegen import cache_host_features


# The surrounding emitter needs generated ScarletNX tables. Keep its policy
# here, replacing the CPUID sequence with a probe that can force migration.
PROBE = """#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <errno.h>
enum { SGX_F_WIN64 = 8 };
static struct { atomic_uint without, win64; } g_x64_codegen;
static _Thread_local int cpu, migrate, probes;
static int current_cpu(void) { errno = EINVAL; return cpu; }
#define sched_getcpu current_cpu

static unsigned host_features(void) {
    unsigned f = 0;
#if defined(_WIN32)
    f |= SGX_F_WIN64;
#else
    if (atomic_load_explicit(&g_x64_codegen.win64, memory_order_relaxed)) f |= SGX_F_WIN64;
#endif
    /* leaf 7 */
    probes++;
    f |= cpu == 0 ? 3u : 5u;
    if (migrate) cpu++;
    return f & ~atomic_load_explicit(&g_x64_codegen.without, memory_order_relaxed);
}
"""

CHECK = """
static void *other_thread(void *unused) {
    assert(host_features() == 3 && probes == 1);
    return unused;
}
int main(void) {
    errno = EIO;
    assert(host_features() == 3 && probes == 1 && errno == EIO);
    g_x64_codegen.without = 2;
    g_x64_codegen.win64 = 1;
    assert(host_features() == 9 && probes == 1 && errno == EIO);
    g_x64_codegen.without = g_x64_codegen.win64 = 0;
    assert(host_features() == 3 && probes == 1);
    pthread_t worker;
    assert(!pthread_create(&worker, NULL, other_thread, NULL));
    assert(!pthread_join(worker, NULL));
    cpu = 1;
    assert(host_features() == 5 && probes == 2);
    cpu = 0;
    migrate = 1;
    assert(host_features() == 3 && probes == 3);
    migrate = 0;
    cpu = 0;
    assert(host_features() == 3 && probes == 4);
    cpu = -1;
    errno = ENOSYS;
    assert(host_features() == 5 && probes == 5 && errno == ENOSYS);
    assert(host_features() == 5 && probes == 6 && errno == ENOSYS);
}
"""


class HostFeatures(unittest.TestCase):
    def test_reject_policy_drift(self):
        with self.assertRaises(ValueError):
            cache_host_features(PROBE.replace("win64", "other"))

    @unittest.skipUnless(sys.platform == "linux", "Linux host ABI")
    def test_probe_lifetime(self):
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / "probe"
            subprocess.run(["clang", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-pthread", "-x", "c", "-", "-o", exe],
                           input=cache_host_features(PROBE) + CHECK, text=True, check=True)
            subprocess.run([exe], check=True)


if __name__ == "__main__":
    unittest.main()
