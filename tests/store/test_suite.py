"""Offline failure cases for the matched performance evidence."""
import contextlib
import csv
import io
import json
from pathlib import Path
import shutil
import tempfile
import unittest

import suite
import paired_apps


class EvidenceTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name)
        self.digest = "1" * 64
        (self.path / "mount.txt").write_text("Bridge mounted in emulator: " + self.digest)
        (self.path / "order.txt").write_text("\n".join(reversed(suite.MODES)))
        (self.path / "houdini-mount.txt").write_text("Bridge mounted in emulator: " + suite.HOUDINI)
        (self.path / "all-houdini.log").write_text("I houdini : [10] Initialize library(version: test)... successfully.\n")
        for stage in ("bench", "suite"):
            (self.path / f"{stage}-aotc.log").write_text("[LOAD] OK /app/lib/arm64/librender.so\n")
        for mode in suite.MODES:
            (self.path / f"crash-{mode}.txt").touch()
            (self.path / f"suite-crash-{mode}.log").touch()
            (self.path / f"props-{mode}.txt").write_text("fingerprint\n37\n17\nx86_64,arm64-v8a\n")
            (self.path / f"before-{mode}.txt").write_text("2" * 64 + "  /system/lib64/libndk_translation.so\n")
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

    def app_inputs(self):
        folder = self.path / "records"
        shard = folder / "store-0"
        shard.mkdir(parents=True)
        for path in self.path.iterdir():
            if path.is_file():
                shutil.copyfile(path, shard / path.name)
        shutil.copyfile(shard / "props-aotc.txt", shard / "props.txt")
        app = paired_apps.daily.manifest(True, "com.xs.fm")[0]
        (shard / "fetch.log").write_text(f"com.xs.fm {app['abis']} {app['sha256']}\n")
        (shard / "selection.tsv").write_text(f"com.xs.fm\t{app['version']}\tFalse\n")
        for mode in paired_apps.MODES:
            (shard / mode).mkdir()
            row = dict(package="com.xs.fm", version=app["version"], mode=mode, abi="arm64-v8a",
                       status="tap-only", tapped=True, opened=True, background=True, resumed=True,
                       same_process=True, crash=False, anr=False)
            (shard / mode / "results.jsonl").write_text(json.dumps(row) + "\n")
        return folder, [app]

    def test_app_results_retain_absent_system_without_claiming_playback(self):
        folder, apps = self.app_inputs()
        (folder / "store-0.verified").write_text("artifact digest")
        with contextlib.redirect_stdout(io.StringIO()):
            rows, errors = paired_apps.collect(folder, apps, self.digest)
        self.assertEqual(len(rows), 6)
        self.assertEqual(len(errors), 4)
        self.assertEqual(sum(row["matched"] for row in rows), 3)
        self.assertEqual(sum(r.get("recovered") is True for r in rows), 3)
        self.assertFalse(any(r.get("listening_observed") for r in rows))
        self.assertEqual(sum(r["status"] == "missing" for r in rows), 3)

    def test_app_pair_needs_matching_package_and_stock_translator(self):
        folder, apps = self.app_inputs()
        shard = folder / "store-0"
        with contextlib.redirect_stdout(io.StringIO()):
            (shard / "fetch.log").write_text("com.xs.fm wrong digest\n")
            self.assertRaisesRegex(ValueError, "download", paired_apps.collect, folder, apps, self.digest)
            for mode in suite.MODES:
                (shard / f"before-{mode}.txt").write_text("unknown\n")
            self.assertRaisesRegex(ValueError, "stock translator", paired_apps.collect, folder, apps, self.digest)

    def test_disconnect_keeps_other_data_but_invalidates_group(self):
        folder, apps = self.app_inputs()
        shard = folder / "store-0"
        (shard / "houdini-mount.txt").unlink()
        with self.assertRaisesRegex(ValueError, "missing mount"):
            paired_apps.collect(folder, apps, self.digest)
        (shard / "houdini" / "results.jsonl").unlink()
        rows, errors = paired_apps.collect(folder, apps, self.digest)
        self.assertEqual(sum(row["status"] == "missing" for row in rows), 4)
        self.assertFalse(any(row.get("probes_ok") for row in rows))
        self.assertIn("store-0: missing houdini-mount.txt", errors)

    def test_app_crash_remains_comparable_but_missing_evidence_does_not(self):
        folder, apps = self.app_inputs()
        path = folder / "store-0/ndk/results.jsonl"
        row = json.loads(path.read_text())
        for status, crash, expected in (("crash-log", True, 3), ("missing-log", False, 0),
                                        ("missing-pid", False, 0)):
            path.write_text(json.dumps(dict(row, status=status, crash=crash)) + "\n")
            with contextlib.redirect_stdout(io.StringIO()):
                rows, _ = paired_apps.collect(folder, apps, self.digest)
            self.assertEqual(sum(r["matched"] for r in rows), expected)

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

    def published(self):
        self.assertEqual(self.collect(), [])
        return [*self.rows, *(("36", *r[1:]) for r in self.rows)]

    def replay(self, rows):
        file = io.StringIO()
        writer = csv.writer(file, delimiter="\t")
        writer.writerow(suite.COLUMNS)
        writer.writerows(rows)
        file.seek(0)
        with contextlib.redirect_stdout(self.log):
            suite.replay(file)

    def test_runtime_initialization(self):
        path = self.path / "all-houdini.log"
        success = path.read_text()
        for text in ("", success.replace("houdini", "app"), success + success.replace("successfully.", "failed.")):
            path.write_text(text)
            self.assertIn("houdini initialization failed or unconfirmed", self.collect())
        path.unlink()
        self.assertIn("houdini initialization failed or unconfirmed", self.collect())
        self.assertNotIn("AOTC / native", self.log.getvalue())

    def test_replay(self):
        rows = self.published()
        self.replay(rows)
        self.assertIn("36 AOTC / native wall time 1.0", self.log.getvalue())
        self.assertRaisesRegex(ValueError, "duplicate", self.replay, rows + rows[:1])
        self.assertRaisesRegex(ValueError, "incomplete", self.replay, rows[1:])
        rows[0] = (*rows[0][:6], 888, 1, 1)
        self.assertRaisesRegex(ValueError, "mismatch", self.replay, rows)

    def test_replay_timing_identity(self):
        rows = self.published()
        first = rows[0]
        self.assertRaisesRegex(ValueError, "both images", self.replay, self.rows)
        self.assertRaisesRegex(ValueError, "order", self.replay, [(first[0], 2, *first[2:]), *rows[1:]])
        self.assertRaisesRegex(ValueError, "invalid", self.replay, [(*first[:-1], 0), *rows[1:]])
        self.assertRaisesRegex(ValueError, "repeated", self.replay, [*rows, (*first[:4], 2, *first[5:])])

    def test_invalid_duration_preserves_rows_but_blocks_comparisons(self):
        path = self.path / "suite-aotc.txt"
        path.write_text(path.read_text().replace("vector128 5 5 101 99", "vector128 5 5 101 0"))
        problem = "aotc non-positive duration at vector128 sample 5"
        self.assertIn(problem, self.collect())
        self.assertEqual(len(self.rows), 432)
        self.assertEqual([r[6:] for r in self.rows if r[2:6] == ("aotc", "vector128", 1, 5)], [(5, 101, 0)])
        self.assertNotIn("37 vector128 ", self.log.getvalue())
        self.assertNotIn("AOTC /", self.log.getvalue())
        folder, apps = self.app_inputs()
        with contextlib.redirect_stdout(io.StringIO()):
            rows, errors = paired_apps.collect(folder, apps, self.digest)
        self.assertIn("store-0: " + problem, errors)
        affected = [r for r in rows if r["api"] == "37"]
        self.assertEqual(len(affected), 3)
        self.assertTrue(all(not r["matched"] and r["probe_status"] == problem for r in affected))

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

    def test_invalid_stock_snapshot_across_all_modes(self):
        for record in ("stock", "2" * 64 + "  /tmp/other.so"):
            for mode in suite.MODES:
                (self.path / f"before-{mode}.txt").write_text(record)
            self.assertRaisesRegex(ValueError, "stock translator", self.collect)

    def test_both_abis_required(self):
        for abi in ("x86_64", "arm64-v8a"):
            for mode in suite.MODES:
                (self.path / f"props-{mode}.txt").write_text(f"fingerprint\n37\n17\n{abi}\n")
            self.assertRaisesRegex(ValueError, "incompatible ABI", self.collect)

    def test_replay_rejects_impossible_extended_results(self):
        rows = [(*r[:6], -1, *r[7:]) if r[3] == "fp64" else r for r in self.published()]
        self.assertRaisesRegex(ValueError, "invalid", self.replay, rows)

    def test_unmatched_image(self):
        (self.path / "before-aotc.txt").write_text("wrong")
        self.assertRaisesRegex(ValueError, "changed", self.collect)


if __name__ == "__main__":
    unittest.main()
