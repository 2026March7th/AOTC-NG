#!/usr/bin/env python3
import unittest

import call_bench as bench


def log():
    lines = ["Model name: Test CPU"]
    for build, digest in zip(bench.ROLES, ("a" * 64, "b" * 64)):
        lines.extend((f"CALL_BEGIN {build}", f"{digest}  ./out/libaotc.so"))
        for phase, mode in ((4, "static"), (5, "hybrid-bench")):
            for n in range(14):
                for i in range(1 if phase == 4 else 4):
                    lines.append(f"AotcProbe: CALL phase={phase} round={n} slot={i} pair={i} "
                                 f"count=50000 ns=123456 value={350000 + n}")
            lines.append(f"AotcProbe: PASS arm64 result=42 run=1-2-{mode}")
        lines.append(f"CALL_END {build}")
    return "\n".join(lines)


class PairedCalls(unittest.TestCase):
    def extract(self, text):
        digests = dict(zip(bench.ROLES, ("a" * 64, "b" * 64)))
        return [r for api in ("36.1", "37.0") for r in bench.extract(api, text, digests)]

    def test_complete(self):
        rows = self.extract(log())
        bench.validate(rows)
        self.assertEqual(len(rows), 280)

    def test_wrong_reference_or_failed_guest(self):
        for bad in (log().replace("a" * 64, "c" * 64), log().replace("PASS", "FAIL", 1),
                    log().replace("CALL_END current", "")):
            with self.assertRaises(ValueError):
                self.extract(bad)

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
