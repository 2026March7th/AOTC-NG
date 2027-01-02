#!/usr/bin/env python3
import io
import unittest

import call_bench as bench


def log(mutable=False, reverse=False, count=50000):
    lines = ["Model name: Test CPU"]
    builds = list(zip(bench.ROLES, ("a" * 64, "b" * 64)))
    for build, digest in reversed(builds) if reverse else builds:
        lines.extend((f"CALL_BEGIN {build}", f"{digest}  ./out/libaotc.so"))
        for phase, mode in ((4, "static"), (5, "hybrid-bench")):
            for n in range(14):
                for i in range(1 if phase == 4 else 4):
                    lines.append(f"AotcProbe: CALL phase={phase} round={n} slot={i} pair={i} "
                                 f"count={count} ns=123456 value={7 * count + n}")
            lines.append(f"AotcProbe: PASS arm64 result=42 run=1-2-{mode}")
        if mutable:
            for n in range(14):
                lines.append(f"AotcProbe: MUTABLE round={n} words=96 count=500 "
                             f"first_ns=560 ns=175000 value={(96 + n) * 500}")
            lines.append("AotcProbe: PASS arm64 result=42 run=1-2-mutable-bench")
        lines.append(f"CALL_END {build}")
    return "\n".join(lines)


class PairedCalls(unittest.TestCase):
    def extract(self, text, mutable=False, balanced=False):
        digests = dict(zip(bench.ROLES, ("a" * 64, "b" * 64)))
        return [r for api in ("36.1", "37.0") for r in bench.extract(api, text, digests, mutable, balanced)]

    def test_long_pairs_require_both_orders(self):
        a = log(True, count=2000000)
        b = log(True, reverse=True, count=2000000)
        rows = self.extract(a + "\n" + b, True, True)
        self.assertEqual(len(rows), 672)
        bench.validate(rows, True, True)
        for bad in (a, a + "\n" + a, a + "\n" + log(True, reverse=True)):
            with self.assertRaises(ValueError):
                bench.validate(self.extract(bad, True, True), True, True)

    def test_cache_turnover_needs_all_samples_and_checksums(self):
        times = "".join(f"AotcProbe: REUSE round={n} words=1536 ns=9 value={n + 1788}\n" for n in range(14))
        passed = "AotcProbe: PASS arm64 result=42 run=1-2-reuse-bench"
        logs = log(True).replace("CALL_END", times + passed + "\nCALL_END")
        digests = dict(zip(bench.ROLES, ("a" * 64, "b" * 64)))

        def parse(text):
            rows = [r for api in ("36.1", "37.0") for r in bench.extract(api, text, digests, True, reuse=True)]
            bench.validate(rows, True, reuse=True)

        parse(logs)
        for bad in (logs.replace(passed, "", 1), logs.replace(times, "", 1), logs.replace(times, times * 2, 1),
                    logs.replace("value=1788", "value=0", 1), logs.replace("words=1536", "words=3", 1)):
            with self.assertRaises(ValueError):
                parse(bad)
        with self.assertRaisesRegex(ValueError, "--reuse"):
            self.extract(logs, True)

    def test_complete(self):
        rows = self.extract(log())
        bench.validate(rows)
        self.assertEqual(len(rows), 280)

    def test_missing_thread_time_or_object(self):
        data = "\n".join(line + (" thread_ns=120000" if "CALL phase=" in line else "")
                         for line in log().splitlines())
        rows = self.extract(data)
        bench.validate(rows)
        self.assertEqual(rows[0]["thread_ns"], 120000)
        for bad in (data.replace(" thread_ns=120000", "", 1), data.replace("thread_ns=120000", "thread_ns=0", 1)):
            with self.assertRaisesRegex(ValueError, "thread time"):
                bench.validate(self.extract(bad))
        digests = dict(zip(bench.ROLES, ("a" * 64, "b" * 64)))
        objects = []
        blobs = "".join(f"AOT_OBJECT {'a' * 64}  {n:032x}.x64.objs\n" for n in range(4))
        data = data.replace("AotcProbe: PASS", blobs + "AotcProbe: PASS", 1)
        with self.assertRaisesRegex(ValueError, "missing or duplicate objects"):
            list(bench.extract("36.1", data, digests, objects=objects))
        self.assertEqual(len(objects), 4)

    def test_object_digest_consistency(self):
        rows = self.extract(log())
        runs = sorted({(r["api"], r["build"], str(r["order"]), r["bridge_sha256"]) for r in rows})
        objects = [(*run, f"{n:032x}.x64.objs", f"{n:064x}") for run in runs for n in range(4)]
        bench.validate_objects(objects, rows)
        with self.assertRaisesRegex(ValueError, "inconsistent digest"):
            bench.validate_objects([(*objects[0][:-1], "f" * 64), *objects[1:]], rows)
        with self.assertRaisesRegex(ValueError, "different object set"):
            bench.validate_objects([(*objects[0][:4], f"{8:032x}.x64.objs", "a" * 64), *objects[1:]], rows)

    def test_object_replay_checks_timing_identity_and_all_runs(self):
        timings = self.extract(log(True, count=2000000) + "\n" + log(True, True, 2000000), True, True)
        runs = sorted({(r["api"], r["build"], str(r["order"]), r["bridge_sha256"]) for r in timings})
        header = "\t".join(bench.OBJECT_FIELDS)
        objects = ["\t".join((*run, f"{n:032x}.x64.objs", f"{n:064x}")) for run in runs for n in range(4)]

        def replay(lines, columns=header):
            bench.replay_objects(io.StringIO("\n".join([columns, *lines])), timings)

        replay(objects)
        for bad in ([], objects[4:], objects[1:], objects + objects[:1],
                    [line.replace("a" * 64, "c" * 64) for line in objects],
                    [line.replace(".x64.objs", ".tmp") for line in objects],
                    [line[:-1] for line in objects]):
            with self.assertRaises(ValueError):
                replay(bad)
        with self.assertRaisesRegex(ValueError, "header"):
            replay(objects, "bad")

    def test_wrong_reference_or_failed_guest(self):
        for bad in (log().replace("a" * 64, "c" * 64), log().replace("PASS", "FAIL", 1),
                    log().replace("CALL_END current", "")):
            with self.assertRaises(ValueError):
                self.extract(bad)

    def test_require_mutable_results_and_guest_assertions(self):
        data = log(True)
        rows = self.extract(data, True)
        bench.validate(rows, True)
        self.assertEqual(len(rows), 336)
        with self.assertRaises(ValueError):
            self.extract(data)
        for bad in (log(), data.replace("mutable-bench", "other", 1),
                    data.replace("MUTABLE round=1 ", "MUTABLE round=2 ", 1),
                    data.replace("words=96", "words=95", 1), data.replace("value=48000", "value=0", 1),
                    data.replace("first_ns=560", "first_ns=0", 1)):
            with self.assertRaises(ValueError):
                bench.validate(self.extract(bad, True), True)

    def test_invalid_clock_keeps_raw_evidence_even_without_end_marker(self):
        signals = (
            "CALL_CLOCK_INVALID phase=5 round=13 slot=2 pair=0 count=50000 value=350013 "
            "wall_begin=100 wall_end=200 cpu_begin=90 cpu_end=90",
            "MUTABLE_CLOCK_INVALID round=0 words=96 count=500 first=96 value=48000 "
            "wall_begin=100 wall_ready=100 wall_end=200",
        )
        for signal in signals:
            with self.subTest(signal=signal):
                marker = f"AotcProbe: {signal}"
                complete = log(True).replace("CALL_END current", marker + "\nCALL_END current")
                for data in (complete, complete.split("CALL_END current", 1)[0]):
                    with self.assertRaisesRegex(ValueError, "invalid APK benchmark clock") as caught:
                        self.extract(data, True)
                    self.assertIn(marker, str(caught.exception))

    def test_smoke_passes_are_not_benchmark_samples(self):
        smoke = "\n".join(line for line in log(True).splitlines()
                          if "AotcProbe: CALL " not in line and "AotcProbe: MUTABLE " not in line)
        with self.assertRaisesRegex(ValueError, "missing 336 samples"):
            bench.validate(self.extract(smoke, True), True)

    def test_incomplete_or_repeated(self):
        rows = self.extract(log())
        for bad in (rows[1:], rows[:-1] + rows[:1],
                    rows[:-1] + [dict(rows[-1], value=42)],
                    rows[:-1] + [dict(rows[-1], slot=0)],
                    rows[:-1] + [dict(rows[-1], host="different")]):
            with self.assertRaises(ValueError):
                bench.validate(bad)


if __name__ == "__main__":
    unittest.main()
