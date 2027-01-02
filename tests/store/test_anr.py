"""Check attribution in Java and native-only Android ANR dumps."""
import unittest

from drive import anr_main_threads


class ThreadIdentityTest(unittest.TestCase):
    def test_process_leader_can_have_an_app_name(self):
        dump = ('----- pid 48 at 2026-12-29 -----\nCmd line: org.sample\n'
                '"org.sample" sysTid=48\n    #00 pc 1234  libc.so (syscall)\n\n'
                '"main" prio=5 tid=2 Native\n  | group="main"\n  | sysTid=481 nice=0\n'
                '  native: impostor\n\n'
                '"pool" sysTid=148\n  at service.Worker.run\n\n')
        main = anr_main_threads(dump, "org.sample", {"48"})
        workers = anr_main_threads(dump, "org.sample", {"48"}, workers=True)
        self.assertIn("syscall", main)
        self.assertNotIn("syscall", workers)
        for marker in ("impostor", "Worker.run"):
            self.assertIn(marker, workers)
            self.assertNotIn(marker, main)
        self.assertFalse(anr_main_threads(dump, "org.sample", {"481"}))
        self.assertFalse(anr_main_threads(dump, "org.other", {"48"}))

    def test_java_metadata_and_name_fallback(self):
        dump = ('----- pid 39 at 2026-12-29 -----\nCmd line: org.sample:media\n'
                '"renamed" prio=5 tid=1 Native\n  | group="main"\n  | sysTid=39 nice=0\n'
                '  at service.Media.open\n\n'
                '"worker" prio=5 tid=39 Native\n  native: message sysTid=39\n\n')
        main = anr_main_threads(dump, "org.sample", {"39"})
        self.assertIn("Media.open", main)
        self.assertNotIn("message", main)
        unnamed = dump.replace("sysTid=39 nice", "nice")
        self.assertFalse(anr_main_threads(unnamed, "org.sample", {"39"}))
        self.assertIn("Media.open", anr_main_threads(unnamed.replace('"renamed"', '"main"'), "org.sample", {"39"}))


if __name__ == "__main__":
    unittest.main()
