"""Offline failure cases for the matched performance evidence."""
import contextlib
import io
from pathlib import Path
import tempfile
import unittest

import suite


class EvidenceTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name)
        self.digest = "1" * 64
        (self.path / "mount.txt").write_text("Bridge mounted in emulator: " + self.digest)
        (self.path / "order.txt").write_text("\n".join(reversed(suite.MODES)))
        (self.path / "houdini-mount.txt").write_text("Bridge mounted in emulator: " + suite.HOUDINI)
        for stage in ("bench", "suite"):
            (self.path / f"{stage}-aotc.log").write_text("[LOAD] OK /app/lib/arm64/librender.so\n")
        for mode in suite.MODES:
            (self.path / f"crash-{mode}.txt").touch()
            (self.path / f"suite-crash-{mode}.log").touch()
            (self.path / f"props-{mode}.txt").write_text("fingerprint\n37\n17\nx86_64,arm64-v8a\n")
            (self.path / f"before-{mode}.txt").write_text("stock\n")
            for name in ("cpu", "timing"):
                (self.path / f"{name}-{mode}.txt").write_text("".join(
                    f"{i} {-i} {30000 if i < 2 else 900}\n" for i in suite.SAMPLES))
            (self.path / f"suite-{mode}.txt").write_text("".join(
                f"{w} {i} {i} 101 99\n" for i in suite.SAMPLES for w in suite.WORK[1:]) + "complete\n")

    def collect(self):
        self.rows = []
        self.log = io.StringIO()
        with contextlib.redirect_stdout(self.log):
            api, errors = suite.compare(self.path, self.rows.append, self.digest)
        self.assertEqual(api, "37")
        return errors

    def test_complete(self):
        self.assertEqual(self.collect(), [])
        self.assertEqual(len(self.rows), 432)
        self.assertIn("AOTC / native wall time 1.0", self.log.getvalue())

    def test_second_smoothing_trial_is_preserved(self):
        for name in ("timing", "cpu"):
            path = self.path / f"{name}-native.txt"
            path.write_text(path.read_text() + path.read_text().replace(" 900", " 123"))
        self.assertEqual(self.collect(), [])
        self.assertEqual(len(self.rows), 444)
        self.assertIn("AOTC / native wall time 1.0", self.log.getvalue())
        path.write_text(path.read_text().replace("2 -2 123", "2 -3 123"))
        self.assertTrue(self.collect())
        self.assertNotIn("AOTC /", self.log.getvalue())

    def test_wrong_result(self):
        path = self.path / "suite-houdini.txt"
        path.write_text(path.read_text().replace("fp64 2 2 ", "fp64 2 3 "))
        self.assertIn("fp64 result mismatch", self.collect())
        self.assertNotIn("AOTC /", self.log.getvalue())

    def test_missing_sample(self):
        path = self.path / "suite-ndk.txt"
        path.write_text(path.read_text().replace("jni 4 4 101 99\n", ""))
        self.assertIn("jni incomplete", self.collect())
        self.assertNotIn("AOTC /", self.log.getvalue())

    def test_failed_run_is_ineligible(self):
        (self.path / "suite-crash-aotc.log").write_text("Fatal signal")
        (self.path / "bench-aotc.log").write_text("[LOAD] OK /app/lib/x86_64/librender.so")
        self.assertEqual(len(self.collect()), 2)
        self.assertNotIn("AOTC /", self.log.getvalue())

    def test_duplicate(self):
        path = self.path / "suite-native.txt"
        path.write_text(path.read_text() + "complete\n")
        self.assertRaisesRegex(ValueError, "multiple trials", self.collect)

    def test_unmatched_image(self):
        (self.path / "before-aotc.txt").write_text("wrong")
        self.assertRaisesRegex(ValueError, "changed", self.collect)


if __name__ == "__main__":
    unittest.main()
