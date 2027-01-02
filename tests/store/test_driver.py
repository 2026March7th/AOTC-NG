"""Offline checks for the store driver. No emulator or account needed."""
import contextlib
import csv
import hashlib
import io
import json
from pathlib import Path
from subprocess import CompletedProcess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
import zipfile

from PIL import Image
import drive
import cache_pair
import cache_replay
import prepare
import prepare_pair
import fetch_qq
import daily_matrix
import interactions
import navigation
import replay_daily
import reader
import fault_cluster
import yingyongbao
import report


class DriverTest(unittest.TestCase):
    def test_translation_requires_correct_input_and_visible_result(self):
        pkg, version = yingyongbao.TRANSLATE
        query = yingyongbao.translation_control

        def screen(source="Translate text", answer="girasol", password="false", target="Spanish"):
            nodes = [(source, "EditText"), (answer, "TextView"), ("English", "Button"), (target, "Button")]
            return "<hierarchy>" + "".join(
                f'<node package="{pkg}" text="{text}" enabled="true" focused="true" password="{password}" '
                f'class="android.widget.{kind}" bounds="[12,60][120,180]"/>' for text, kind in nodes) + "</hierarchy>"

        self.assertEqual(query(screen(), False), "type")
        self.assertEqual(query(screen("sunflower"), True), "result")
        for xml in (screen("sunflower", "sunflower"), screen("other"), screen("sunflower", target="French"),
                    screen("sunflower").replace(pkg, "other"), screen("sunflower", password="true"), "bad"):
            self.assertIsNone(query(xml, True))
        self.assertIsNone(query(screen(password="true"), False))
        row = dict(package=pkg, version=version, status="feature-observed", arm64_executed=True,
                   feature=True, query_entered=True, translation_verified=True, opened=True, background=True,
                   same_process=True, resumed=True, crash=False, anr=False)
        self.assertTrue(daily_matrix.translation_pass(row))
        for key in ("query_entered", "translation_verified", "arm64_executed", "same_process"):
            self.assertFalse(daily_matrix.translation_pass({**row, key: False}))
        self.assertFalse(daily_matrix.translation_pass(dict(row, translation_error=True)))

    def test_cache_pair(self):
        orders = list(cache_pair.orders("test"))
        self.assertEqual(len(orders), 13)
        self.assertEqual(sum(order[0] == "candidate" for order in orders[3:]), 5)
        job = dict(root="/private", owner="su 10432 ", files="/app/lib.so")
        cold = dict(status="ready", builds=1, hits=0, ms=23)
        warm = dict(status="ready", builds=0, hits=1, ms=2)
        hashes = dict.fromkeys(cache_pair.VARIANTS, ["cli", "bridge"])
        with patch.object(cache_pair, "workload", return_value=job), \
                patch.object(cache_pair, "sh", side_effect=lambda cmd: "ready" if "mkdir" in cmd else "4096"), \
                patch.object(cache_pair, "compile_objects") as compile_call:
            compile_call.side_effect = [cold, cold] + [warm] * 24
            output = io.StringIO()
            cache_pair.compare("org.demo", "test", csv.writer(output), hashes)
            self.assertEqual(len(output.getvalue().splitlines()), 26)
            compile_call.side_effect = [cold, cold, warm, cold]
            with self.assertRaisesRegex(RuntimeError, "cache miss"):
                cache_pair.compare("org.demo", "test", csv.writer(output), hashes)

    def test_replay_cache_pairs(self):
        rows = []
        for api in cache_replay.APIS:
            for i, order in enumerate(cache_pair.orders(api + "org.test")):
                for pos, variant in enumerate(order):
                    factor = 2 if variant == "baseline" else 1
                    rows.append(dict(api=api, package="org.test", trial=i - 1, order=pos, variant=variant,
                                     builds=0 if i else 5, hits=5 if i else 0, bytes=100 * factor,
                                     ms=10 * factor if i == 0 or i > 2 else 999,
                                     tool_sha256="e" * 64, bridge_sha256=str(factor) * 64))
        packages = ("org.test",)
        _, ratios = cache_replay.check(rows, packages)
        self.assertEqual(ratios, {api: (0.5, 0.5, 0.5) for api in cache_replay.APIS})
        for change in (dict(order=1), dict(hits=3), dict(bytes=0), dict(ms=0), dict(bridge_sha256="f" * 64)):
            with self.assertRaises(ValueError):
                cache_replay.check([dict(rows[0], **change), *rows[1:]], packages)
        with self.assertRaises(ValueError):
            cache_replay.check(rows[:-1], packages)

    def test_startup_input(self):
        self.assertLessEqual(set(prepare.STARTUP), {r["package"] for r in fetch_qq.manifest(True)})
        with TemporaryDirectory() as folder:
            path = Path(folder) / "startup.tsv"
            for value in ("bad;cmd", "../relative", "lib lib", "x\nother", "", "x\tmore"):
                path.write_text("package\tlibraries\nfoo.bar\t" + value + "\n")
                with self.assertRaises(ValueError):
                    prepare.load_recipes(path)

    def test_prepare_only_publishes_checked_nonroot_output(self):
        calls = []
        reply = "builds=4 hits=3 misses=0 guest=0"

        def sh(cmd, **kw):
            calls.append(cmd)
            if cmd.startswith("stat ") or cmd.endswith(" id -u"):
                return "10432"
            if cmd.startswith("pm path "):
                return "package:/data/app/~~xx==/tv.danmaku.bili-yy==/base.apk"
            if cmd.endswith("echo yes"):
                return "yes"
            self.assertTrue(cmd.startswith("su 10432 "))
            if "mkdir -m 700" in cmd:
                return "ready"
            if "aotc-prepare " in cmd:
                self.assertIn("/lib/arm64/libignet.so", cmd)
                return reply
            if "test ! -e" in cmd and "mv " in cmd:
                return "published"
            raise AssertionError(cmd)

        self.assertEqual(prepare.prepare(sh, "org.unlisted")["status"], "no-recipe")
        self.assertFalse(calls)
        out = prepare.prepare(sh, "tv.danmaku.bili")
        self.assertEqual((out["status"], out["builds"], out["hits"]), ("ready", 4, 3))
        for reply in ("TIMEOUT", "builds=4 hits=3 misses=0 guest=1",
                      "builds=4 hits=3 misses=0 guest=0\nfailed",
                      "ADB failed (1) \nbuilds=4 hits=3 misses=0 guest=0"):
            calls.clear()
            self.assertEqual(prepare.prepare(sh, "tv.danmaku.bili")["status"], "preparation-failed")
            self.assertFalse(any("mv " in cmd for cmd in calls))

    def test_prepare_rejects_untrusted_paths_and_uid(self):
        self.assertEqual(prepare.prepare(lambda cmd: "0", "com.xs.fm")["status"], "no-app-uid")
        for path in ("x;exit", "../x", "bad name", "x$(whoami)"):
            def sh(cmd):
                if cmd.startswith("stat "):
                    return "10432"
                self.assertEqual(cmd, "pm path com.xs.fm")
                return f"package:/data/app/{path}/com.xs.fm-xx==/base.apk"
            self.assertEqual(prepare.prepare(sh, "com.xs.fm")["status"], "no-base")

    def test_anr_stack_requires_current_process_and_package(self):
        part = ('----- pid 17 at 2026-12-20 -----\nCmd line: org.sample:media\n'
                '"main" prio=5 tid=1 Blocked\n  at com.example.Player.load(Player.java:13)\n\n'
                '"RenderThread" prio=5 tid=2 Native\n  native: worker\n\n')
        all_traces = part.replace("org.sample", "org.other") + part + part.replace("17 at", "27 at")
        stack = drive.anr_main_threads(all_traces, "org.sample", {"17"})
        self.assertIn("Player.load", stack)
        for wrong in ("RenderThread", "org.other", "pid 27"):
            self.assertNotIn(wrong, stack)
        self.assertFalse(drive.anr_main_threads("TIMEOUT", "org.sample", {"17"}))
        workers = drive.anr_main_threads(all_traces, "org.sample", {"17"}, workers=True)
        self.assertIn("RenderThread", workers)
        for wrong in ("Player.load", "org.other", "pid 27"):
            self.assertNotIn(wrong, workers)

    def test_failed_pid_query_cannot_authorize_input(self):
        for response in ("", "TIMEOUT", "ADB failed (1)", "123 TIMEOUT", "0", "-8", "3.14"):
            with patch.object(drive, "sh", return_value=response):
                self.assertEqual(drive.app_pids("org.example"), [])
        with patch.object(drive, "sh", return_value="17 29"):
            self.assertEqual(drive.app_pids("org.example"), ["17", "29"])

    def test_only_a_verified_activity_child_may_join_the_original_pid(self):
        record = "      app=ProcessRecord{abc 17:org.reader/u0a111}"
        for current, owners, parents, final, expected in (
                ("29 17", record, "17", "17 29", True),
                ("17 29", record, "1", "17 29", False),
                ("17 29", record, "17", "29", False),
                ("17 29", record, "TIMEOUT", "17 29", False),
                ("17 29", record + record.replace("17:", "29:"), "17", "17 29", False),
                ("17 29", record.replace("org.reader", "orgXreader"), "17", "17 29", False),
                ("17 29", record.replace("17:", "29:"), "17", "17 29", False),
                ("17 17", record, "17", "17 17", False),
                ("17 -2", record, "17", "17 29", False),
                ("29", record, "", "29", False)):
            responses = iter((current, owners, parents, final))
            self.assertEqual(yingyongbao.same_process(lambda cmd: next(responses), "org.reader", ["17"]), expected)

    def test_tombstone_parent_never_belongs_to_app(self):
        log = ("F DEBUG: pid: 5538, ppid: 2395, tid: 5538, name: app  >>> org.sample <<<\n"
               "F DEBUG: pid: 123, tid: 456, name: media  >>> org.sample:media <<<\n"
               "I ActivityManager: Start proc 6789:org.sampleplus/u0a200\n"
               "12-20 15:45:18.001 987 987 I aotc-diag: [INIT] private_dir=/data/user/0/org.sample/code_cache\n")
        pids = drive.process_ids(log, r"org\.sample(?=[:/,\s]|$)", ["100"])
        self.assertEqual(pids, {"5538", "123", "987", "100"})

    def test_middle_fault_evidence(self):
        lines = ["I aotc-diag: [AOT] ok"] * 500
        lines += ["E ActivityManager: ANR in org.sample", "E ActivityManager: Reason: input wait",
                  "F DEBUG   : " + "x" * 800 + " #00 pc 00001234", "I other: noise"]
        lines += ["I aotc-diag: [JIT] ok"] * 500
        events = drive.event_log("\n".join(lines))
        self.assertIn("ANR in org.sample", events)
        self.assertIn("Reason: input wait", events)
        self.assertIn("#00 pc 00001234", events)
        self.assertNotIn("I other", events)

    def test_profile_layout_and_privacy(self):
        data = drive.PROFILE_V2.pack(2, 42, 7, 3, 1, 2, 1, 1000000, 500000, 3000000, 3000,
                                  2, 0x987650, 12, 2048, 0x987640, 0x1018, 0x1000, 0, 16, b"libok.so",
                                  *([0] * 7), 0x1030, *([b""] * 7), b"getpid")
        self.assertEqual(len(data), 704)
        v3 = b"\x03" + data[1:] + (0x1024).to_bytes(8, "little")
        self.assertEqual(drive.decode_profile(v3, 42)["fault"]["source_pc"], 0x1024)
        v4 = (4).to_bytes(8, "little") + v3[8:] + b"".join(
            n.to_bytes(8, "little") for n in (3, 2, 1, 1, 300000))
        profile = drive.decode_profile(v4, 42)
        self.assertEqual(profile["fault"]["source_pc"], 0x1024)
        row = dict(profiles={"42": profile})
        report.profile_metrics(row)
        self.assertEqual((row["dynamic_calls"], row["dynamic_builds"], row["dynamic_links"]), (3, 2, 1))
        self.assertEqual((row["dynamic_ms"], row["dynamic_changes"], row["jit_percent"]), (0.3, 1, 30.0))
        self.assertIsNone(drive.decode_profile(v4[:-8], 42))
        self.assertIsNone(drive.decode_profile(v4, 43))
        totals = dict(profiles={"42": drive.decode_profile(v3, 42)}, object_hits=10,
                      prepare=dict(status="ready", ms=23))
        report.profile_metrics(totals)
        self.assertEqual(totals["jit_percent"], 30.0)
        self.assertEqual(totals["object_hits"], 1)
        self.assertEqual((totals["prepared"], totals["prepare_ms"]), ("ready", 23))
        self.assertIsNone(drive.decode_profile(v3[:-8], 42))
        self.assertIsNone(drive.decode_profile(data, 43))
        self.assertIsNone(drive.decode_profile(data[:-1], 42))
        p = drive.decode_profile(data, 42)
        self.assertEqual(p["fault"]["imports"], [["getpid", 0x1030]])
        row = dict(profiles={"42": p})
        report.profile_metrics(row)
        self.assertEqual(row["fault_blocks"], "aot/libok.so+0x18")
        self.assertNotIn("fault_instructions", row)
        exact = dict(profiles={"42": drive.decode_profile(v3, 42)})
        report.profile_metrics(exact)
        self.assertEqual(exact["fault_instructions"], "aot/libok.so+0x24")
        self.assertEqual((row["aot_dispatches"], row["jit_dispatches"]), (7, 3))
        self.assertEqual((row["static_load_ms"], row["compile_wait_ms"]), (0.5, 0.003))
        p["fault"]["library"] = "/data/user/0/sample/libok.so"
        row = dict(profiles={"42": p})
        report.profile_metrics(row)
        self.assertNotIn("fault_blocks", row)
        row = dict(profiles={})
        report.profile_metrics(row)
        self.assertNotIn("jit_dispatches", row)

    def test_fault_grouping(self):
        lines = [
            "date time 31 34 I aotc-diag: [LOAD] OK /app/libok.so",
            "date time 31 35 I aotc-diag: [LOAD] OK /app/libother.so",
            "date time 51 51 F DEBUG : pid: 31, ppid: 10, tid: 34, name: worker  >>> a.b:task <<<",
            "date time 52 52 F DEBUG : pid: 35, tid: 40, name: worker  >>> a.bc <<<",
            "date time 52 52 F DEBUG : signal 11 (SIGSEGV), fault addr 0xc (read)",
            "date time 51 51 F DEBUG : signal 11 (SIGSEGV), fault addr 0x0000000c (read)",
            "date time 52 52 F DEBUG : #00 pc 0010 /lib/abc.so",
            "date time 51 51 F DEBUG : #00 pc 0010 /memfd:snx-jit-code (deleted)",
        ]
        self.assertEqual(list(fault_cluster.faults(lines, "a.b")), [("a.b:task", "libok.so", "snx")])
        lines[5] = lines[5].replace("(read)", "(write)")
        self.assertFalse(list(fault_cluster.faults(lines, "a.b")))

    def test_digest_and_denominator(self):
        with TemporaryDirectory() as base:
            root = Path(base)
            folder = root / "store-0"
            folder.mkdir()
            app = dict(package="a.b", version="1", sha256="1"*64, abis="arm64-v8a", baseline_api="36")
            key = ("aotc", "a.b", "36")
            row = dict(shard=folder.name, package="a.b", version="1", status="tap-only", opened=True,
                       background=True, resumed=True, same_process=True, crash=False, anr=False,
                       abi="arm64-v8a", aot_dispatches=10, jit_dispatches=0)
            digest = "2"*64
            (folder / "mount.txt").write_text("Bridge mounted in emulator: " + digest + "\n")
            fetch = folder / "fetch.log"
            fetch.write_text("a.b arm64-v8a " + app["sha256"] + "\n")
            def run(hash_value=digest, baseline=False):
                return list(daily_matrix.matrix(root, {key: row}, [app], hash_value, baseline))
            first, absent = run()
            self.assertTrue(first["recovered"] and first["arm64_executed"])
            self.assertEqual((absent["api"], absent["status"]), ("37", "missing"))
            self.assertEqual(len(run(baseline=True)), 1)
            with self.assertRaisesRegex(ValueError, "wrong bridge"):
                run("3"*64)
            row["anr"] = True
            row.pop("jit_dispatches")
            self.assertFalse(run()[0]["recovered"])
            self.assertNotIn("arm64_executed", run()[0])
            row["version"] = "2"
            with self.assertRaisesRegex(ValueError, "unrecognized APK"):
                run()
            row["version"] = "1"
            fetch.write_text("a.b arm64-v8a " + digest)
            with self.assertRaisesRegex(ValueError, "unverified APK"):
                run()

    def test_daily_dispatch_uses_totals_and_reports_counter_coverage(self):
        row = dict(package="a", aot_dispatches="95", jit_dispatches="5", dynamic_calls="4", dynamic_links="3")
        small = dict(row, aot_dispatches="0", jit_dispatches="1", dynamic_calls="1", dynamic_links="0")
        absent = dict(row, aot_dispatches="-", jit_dispatches="-", dynamic_calls="-", dynamic_links="-")
        self.assertEqual(replay_daily.dispatch_summary([row, small, absent]),
                         "counters 2/3 static 95/101 (94.059%) links 3/5 (60.000%)")
        zero = dict(row, aot_dispatches="0", jit_dispatches="0", dynamic_calls="0", dynamic_links="0")
        self.assertEqual(replay_daily.dispatch_summary([zero, absent]), "counters 1/2 static n/a links n/a")
        for bad in (dict(row, dynamic_links="5"), dict(row, dynamic_calls="6"), dict(row, dynamic_calls="-"),
                    dict(row, jit_dispatches="-1"), dict(row, dynamic_links=True)):
            with self.assertRaisesRegex(ValueError, "v4 counters"):
                replay_daily.dispatch_summary([bad])

    def test_daily_execution_requires_both_counters_and_an_arm64_install(self):
        row = dict(package="a", abi="arm64-v8a", aot_dispatches="0", jit_dispatches="1")
        self.assertTrue(replay_daily.arm64_evidence(row))
        self.assertFalse(replay_daily.arm64_evidence(dict(row, abi="x86_64")))
        self.assertFalse(replay_daily.arm64_evidence(dict(row, jit_dispatches="0")))
        for invalid in ("-", "-1", "True"):
            with self.assertRaisesRegex(ValueError, "dispatch counters"):
                replay_daily.arm64_evidence(dict(row, aot_dispatches=invalid))

    def test_daily_retry_must_preserve_observed_failures(self):
        expected = {("36", "a"): "1", ("37", "a"): "1"}
        missing = dict(api="36", package="a", version="1", status="missing-pid",
                       recovered=False, bridge_sha256="a" * 64)
        failed = dict(missing, api="37", status="crash-log", crash=True)
        success = dict(missing, status="tap-only", recovered=True, opened=True,
                       resumed=True, background=True, same_process=True, crash=False, anr=False)

        def write(path, rows):
            with path.open("w", encoding="utf8", newline="") as out:
                writer = csv.DictWriter(out, daily_matrix.COLUMNS, delimiter="\t", restval="-")
                writer.writeheader()
                writer.writerows(rows)

        with TemporaryDirectory() as tmp:
            first, retry = Path(tmp) / "first", Path(tmp) / "retry"
            write(first, [missing, failed])
            write(retry, [success])
            rows = replay_daily.load(first, retry, expected)
            self.assertTrue(rows["36", "a"]["recovered"])
            self.assertTrue(rows["37", "a"]["crash"])
            for bad in ([], [success, success], [dict(success, api="37")],
                        [dict(success, version="2")], [dict(success, bridge_sha256="b" * 64)],
                        [dict(success, arm64_executed=True)],
                        [dict(success, arm64_executed=True, abi="arm64-v8a", aot_dispatches="0", jit_dispatches="0")],
                        [dict(success, anr=True)]):
                write(retry, bad)
                with self.assertRaises(ValueError):
                    replay_daily.load(first, retry, expected)

    def test_same_avd_preparation_pairs(self):
        app = dict(package="a.b", version="1", sha256="1" * 64, abis="arm64-v8a")
        digest = "2" * 64
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            for api in daily_matrix.APIS:
                folder = root / ("store-" + api)
                folder.mkdir()
                (folder / "props.txt").write_text("emulator\n" + api + "\n")
                (folder / "mount.txt").write_text("Bridge mounted in emulator: " + digest)
                (folder / "fetch.log").write_text("a.b arm64-v8a " + app["sha256"])
                order = folder / "prepare-order.txt"
                order.write_text("1\n0\n")
                row = dict(mode="aotc", package="a.b", version="1", abi="arm64-v8a", status="anr", anr=True)
                for mode in (folder / "unprepared", folder):
                    if mode == folder:
                        row["prepare"] = dict(status="ready", ms=300)
                    (mode / "aotc").mkdir(parents=True)
                    (mode / "aotc/results.jsonl").write_text(json.dumps(row))
            rows = list(prepare_pair.compare(root, [app], digest))
            self.assertEqual([(r["order"], r.get("prepare_ms")) for r in rows], [(2, None), (1, 300)] * 2)
            self.assertFalse(any(r["recovered"] for r in rows))
            with self.assertRaises(ValueError):
                report.read_results(root, restart=1, unprepared=True)
            order.write_text("1\n1\n")
            with self.assertRaisesRegex(ValueError, "invalid order"):
                list(prepare_pair.compare(root, [app], digest))
            order.write_text("1\n0\n")
            (folder / "unprepared/aotc/results.jsonl").write_text(json.dumps(row))
            with self.assertRaisesRegex(ValueError, "preparation state"):
                list(prepare_pair.compare(root, [app], digest))

    def test_daily_matrix(self):
        daily = fetch_qq.manifest(True)
        self.assertEqual(len(daily), 120)
        parts = [fetch_qq.manifest(True, baseline_api=api) for api in ("36", "37")]
        self.assertEqual(list(map(len, parts)), [63, 57])
        for total in (12, 16):
            rows = [app for n in range(total + 1)
                    for app in fetch_qq.shard_apps(daily, n, total, "com.microsoft.emmx")]
            self.assertCountEqual([a["package"] for a in daily], [a["package"] for a in rows])
        self.assertEqual(fetch_qq.manifest(True, "com.xs.fm")[0]["baseline_api"], "37")
        with self.assertRaises(ValueError):
            fetch_qq.manifest(True, "com.typo")

    def test_transient_tls_failure_retries_without_disabling_verification(self):
        url = "https://imtt.dd.qq.com/test.apk"
        with TemporaryDirectory() as tmp, patch.object(fetch_qq.subprocess, "run") as run:
            run.side_effect = [CompletedProcess([], 35, stdout="000"), CompletedProcess([], 0, stdout="200")]
            self.assertIsNone(fetch_qq.download(url, Path(tmp, "payload")))
            self.assertEqual(run.call_count, 2)
            self.assertEqual(run.call_args_list[0], run.call_args_list[1])
            self.assertNotIn("--insecure", run.call_args.args[0])

    def test_temporary_redirect_retries_only_the_original_url(self):
        url = "https://imtt.dd.qq.com/test.apk"
        with TemporaryDirectory() as tmp, patch("time.sleep"), patch.object(fetch_qq.subprocess, "run") as run:
            payload = Path(tmp, "payload")
            payload.write_bytes(b"redirect")
            run.side_effect = [CompletedProcess([], 0, stdout="302"), CompletedProcess([], 0, stdout="200")]
            self.assertIsNone(fetch_qq.download(url, payload))
            self.assertEqual(run.call_count, 2)
            for call in run.call_args_list:
                args = call.args[0]
                self.assertEqual(args[-1], url)
                self.assertFalse({"--continue-at", "-L", "--location"}.intersection(args))

    def test_download_resume_and_cache(self):
        data = io.BytesIO()
        with zipfile.ZipFile(data, "w") as apk:
            apk.writestr("lib/arm64-v8a/libsample.so", b"test")
        payload = data.getvalue()
        app = dict(package="org.test", url="https://imtt.dd.qq.com/test.apk",
                   abis="arm64-v8a", sha256=hashlib.sha256(payload).hexdigest())
        with TemporaryDirectory() as tmp, patch("builtins.print"):
            folder = Path(tmp)
            target = folder / "org.test.apk"
            target.write_bytes(b"stale")

            def transfer(args, **kwargs):
                self.assertFalse(target.exists())
                path = Path(args[args.index("-o") + 1])
                if "--continue-at" not in args:
                    path.write_bytes(payload[:12])
                    return CompletedProcess(args, 28, stdout="200")
                self.assertEqual(args[args.index("--continue-at") + 1], "-")
                path.write_bytes(path.read_bytes() + payload[12:])
                return CompletedProcess(args, 0, stdout="206")

            with patch.object(fetch_qq.subprocess, "run", side_effect=transfer) as run:
                fetch_qq.fetch(app, folder)
                self.assertEqual(target.read_bytes(), payload)
                fetch_qq.fetch(app, folder)
                self.assertEqual(run.call_count, 2)
                self.assertEqual(fetch_qq.fetch(dict(app, sha256="f" * 64), folder),
                                 "org.test unavailable hash-mismatch")
                self.assertFalse(target.exists())
                self.assertEqual(run.call_count, 4)
            for code, status in [(22, "404"), (0, "302"), (28, "000")]:
                with patch("time.sleep"), patch.object(fetch_qq.subprocess, "run",
                                                       return_value=CompletedProcess([], code, stdout=status)) as run:
                    self.assertEqual(fetch_qq.fetch(app, folder), f"org.test unavailable curl={code} http={status}")
                    self.assertEqual(run.call_count, 1 if status == "404" else 2)
                    self.assertFalse(target.exists())
            target.write_bytes(payload)
            self.assertEqual(fetch_qq.validation_error(target, dict(app, abis="x86")), "abi-mismatch")
            target.write_bytes(b"bad")
            self.assertEqual(fetch_qq.validation_error(target, dict(app, sha256=hashlib.sha256(b"bad").hexdigest())),
                             "bad-zip")

    def test_fallback_reports_are_cumulative_per_process(self):
        log = "\n".join(f"01-02 12:34:00.000 {pid} 42 I aotc-diag: [JIT] fills={n} offset=0x40"
                        for pid, n in ((1, 2), (1, 1), (1, 2), (2, 8)))
        self.assertEqual(drive.reported_fills(log), 10)
        self.assertEqual(drive.reported_fills(""), 0)

    def test_timing_relaunch_keeps_first_run(self):
        trial = "".join(f"{i} {100 + i} 90\n" for i in range(12))
        repeat = "0 100 1\n1 101 2\n"
        self.assertEqual(report.first_trial(trial + repeat), report.first_trial(trial))
        self.assertEqual(report.first_trial(trial + repeat)[0], (0, 100, 90))
        for invalid in (repeat, repeat + trial, trial + "0 101 1\n", trial + "12 100 1\n",
                        trial.replace("11 111 90", "11 111 0")):
            self.assertFalse(report.first_trial(invalid))

    def test_cpu_time_requires_matching_wall_trial(self):
        with TemporaryDirectory() as tmp, patch("builtins.print") as output:
            folder = Path(tmp)
            trial = "".join(f"{i} {100 + i} 9000000\n" for i in range(12))
            (folder / "timing-native.txt").write_text(trial)
            cpu = folder / "cpu-native.txt"
            cpu.write_text(trial.replace("9000000", "2000000"))
            report.timings(folder)
            output.assert_any_call(folder.name, "native", "thread CPU median ms", 2.0)
            output.reset_mock()
            cpu.write_text(trial.replace("111 ", "112 "))
            report.timings(folder)
            output.assert_any_call(cpu, "incomplete or inconsistent")

    def test_module_counts(self):
        lines = ["01-02 12:34:00.000 " + pid + " 123 I aotc-diag: [AOT] ready=3 roots=3 entries=5 "
                 "builds=" + builds + " hits=1 ms=0.5" for pid, builds in [("1", "0"), ("1", "1"), ("2", "0")]]
        metrics = drive.translation_metrics("\n".join(lines))
        self.assertEqual(metrics["1"], dict(ready=6, roots=6, entries=10, builds=1, hits=1, ms=1))
        self.assertEqual(metrics["2"]["hits"], 1)
        self.assertFalse(drive.translation_metrics("not a module"))

    def test_offline_dialog(self):
        def choose(message, label, pkg="org.test", accepted=False, clickable="true"):
            xml = (f'<hierarchy><node package="org.test" text="{message}"/>'
                   f'<node package="{pkg}" clickable="{clickable}" enabled="true" '
                   f'text="{label}" bounds="[5,20][15,60]"/></hierarchy>')
            return yingyongbao.choose(xml, "org.test", accepted, set())[0]

        self.assertEqual(choose("隐私政策", "同意并继续"), ("privacy", "同意并继续", 10, 40))
        self.assertEqual(choose("本地内容", "播放"), ("feature", "播放", 10, 40))
        self.assertIsNone(choose("隐私政策", "同意", accepted=True))
        self.assertIsNone(choose("隐私政策", "同意", pkg="other"))
        self.assertIsNone(choose("隐私政策", "同意", clickable="false"))
        self.assertIsNone(choose("隐私政策及监护人授权", "同意"))
        self.assertEqual(choose("监护人", "不同意并进入基本功能模式")[0], "guest")
        self.assertEqual(choose("Privacy Notice", "I Agree")[0], "privacy")
        self.assertIsNone(choose("购买", "同意"))
        self.assertIsNone(choose("登录", "同意并登录"))
        self.assertIsNone(choose("隐私政策", "确定"))

    def test_reject_ambiguous_and_checkable_actions(self):
        node = '<node package="org.sample" enabled="true" clickable="true" text="Play" bounds="[1,2][31,42]"/>'
        for other in (node.replace("[1,2]", "[11,2]") + node,
                      node.replace("text=", 'checkable="true" text='),
                      node.replace("text=", 'visible-to-user="false" text=')):
            action, _ = yingyongbao.choose("<hierarchy>" + other + "</hierarchy>", "org.sample", False, set())
            self.assertIsNone(action)

    def test_discard_coordinates_when_app_restarts_in_foreground(self):
        row = {"package": "org.sample"}
        with TemporaryDirectory() as folder, patch("time.sleep"), \
                patch.object(drive, "sh", return_value="8") as shell, \
                patch.object(drive, "foreground", return_value=True), \
                patch.object(yingyongbao, "deny_optional_prompt", return_value=False):
            status = yingyongbao.exercise(row, Path(folder), "org.sample/.Main", ["7"])
        self.assertEqual(status, "lost-focus")
        self.assertFalse(any(call.args[0].startswith("input tap") for call in shell.call_args_list))

    def test_playback_evidence(self):
        first = "Session #0:\n package=org.player\n state=PlaybackState {state=PAUSED(2)}\n"
        second = "Session #1:\n package=org.player.other\n state=PlaybackState {state=PLAYING(3)}\n"
        self.assertFalse(yingyongbao.is_playing(first + second, "org.player"))
        self.assertTrue(yingyongbao.is_playing(first + second, "org.player.other"))
        self.assertTrue(yingyongbao.is_playing(first.replace("PAUSED(2)", "3"), "org.player"))
        self.assertFalse(yingyongbao.is_playing("", "org.player"))

    def test_reader_menu_clock(self):
        frame = Image.new("L", (1080, 1740), 255)
        menu = reader.fingerprint(frame, menu=True)
        body = reader.fingerprint(frame)
        frame.putpixel((851, 969), 0)
        self.assertEqual(reader.fingerprint(frame, menu=True), menu)
        self.assertNotEqual(reader.fingerprint(frame), body)
        frame.putpixel((111, 940), 0)
        self.assertNotEqual(reader.fingerprint(frame, menu=True), menu)
        with self.assertRaises(ValueError):
            reader.fingerprint(Image.new("L", (720, 1100)), menu=True)

    def test_reader_guide_does_not_count_as_the_document(self):
        with TemporaryDirectory() as tmp, patch.object(reader, "OUT", Path(tmp)), \
                patch.object(reader, "checked") as command, patch.object(reader, "shot"), \
                patch.object(reader, "fingerprint") as digest, patch("time.sleep"):
            current = unittest.mock.Mock()
            self.assertEqual(reader.document_after_guide("unknown", current), "unknown")
            command.assert_not_called()
            first = Path(tmp, "first.png")
            first.write_bytes(b"guide")
            digest.side_effect = [reader.QUICKSTART, reader.PAGES["first"]]
            self.assertEqual(reader.document_after_guide(reader.QUICKSTART, current), reader.PAGES["first"])
            self.assertEqual(Path(tmp, "quickstart.png").read_bytes(), b"guide")
            command.assert_called_once_with(reader.OPEN_DOCUMENT)
            self.assertEqual(current.call_count, 3)
            Path(tmp, "quickstart.png").rename(first)
            digest.side_effect = None
            digest.return_value = reader.QUICKSTART
            with self.assertRaisesRegex(RuntimeError, "chapter.txt"):
                reader.document_after_guide(reader.QUICKSTART, current)
            self.assertEqual(command.call_count, 2)

    def test_reader_dismiss_requires_specific_close_button(self):
        frame = Image.new("L", (720, 1100), 120)
        # Two intersecting strokes in the 32x32 close button.
        for y in range(7, 25):
            for x in range(7, 25):
                if abs(x - y) <= 1 or abs(x + y - 31) <= 1:
                    frame.putpixel((565 + x, 279 + y - 80), 200)
        labels = ["Close", "番茄畅听发来了一个红包"]
        self.assertEqual(yingyongbao.reader_control(frame, labels), ("dismiss", "关闭红包弹窗", 581, 295))
        for other in (labels[:1], labels[1:], labels + ["Close"], labels + ["付款"]):
            self.assertIsNone(yingyongbao.reader_control(frame, other))
        frame.putpixel((581, 295 - 80), 120)
        self.assertIsNone(yingyongbao.reader_control(frame, labels))

    def test_reader_play_button(self):
        # White triangle on the pinned 720x1280 mini-player. Store the spans
        # of the binary mask only, without text or surrounding imagery.
        frame = Image.new("L", (720, 1100), 160)
        left = [31, 29, 29] + [28] * 27 + [29, 30]
        width = [1, 5, 7, 10, 11, 13, 15, 16, 18, 20, 21, 23, 25, 26, 27, 27,
                 28, 27, 27, 26, 24, 23, 21, 19, 18, 16, 14, 13, 11, 9, 7, 4]
        for y, (x, length) in enumerate(zip(left, width), 929 - 80):
            frame.paste(255, (588 + x, y, 588 + x + length, y + 1))
        tabs = ["首页", "推荐", "音乐", "听书"]
        self.assertEqual(yingyongbao.reader_control(frame, tabs), ("feature", "播放", 625, 945))
        self.assertIsNone(yingyongbao.reader_control(frame, []))
        self.assertIsNone(yingyongbao.reader_control(frame, tabs + ["监护人"]))
        frame.putpixel((625, 945 - 80), 160)
        self.assertIsNone(yingyongbao.reader_control(frame, tabs))

    def test_media_session_without_headers(self):
        log = (" package=org.player\n state=PlaybackState {state=PAUSED(2)}\n"
               " package=org.player.other\n state=PlaybackState {state=PLAYING(3)}\n")
        self.assertFalse(yingyongbao.is_playing(log, "org.player"))
        self.assertTrue(yingyongbao.media_state(log, "org.player", 2))
        self.assertTrue(yingyongbao.is_playing(log, "org.player.other"))
        audio = " piid:345 u/pid:10123/552 state:started\n piid:346 u/pid:10124/400 state:paused"
        self.assertTrue(yingyongbao.audio_active(audio, "10123"))
        self.assertFalse(yingyongbao.audio_active(audio, "10124"))
        self.assertFalse(yingyongbao.audio_active(audio, "1012"))
        self.assertFalse(yingyongbao.audio_active(audio, "TIMEOUT"))

    def test_position_requires_one_matching_session(self):
        position = yingyongbao.media_position
        playing = " package=org.player\n state=PlaybackState {state=PLAYING(3), position=54, buffered position=95}"
        self.assertEqual(position(playing, "org.player", 3), 54)
        self.assertIsNone(position(playing, "org.player", 2))
        self.assertIsNone(position(playing, "org.play", 3))
        self.assertIsNone(position(playing + "\n" + playing, "org.player", 3))
        self.assertIsNone(position(playing.replace("position=54, ", ""), "org.player", 3))
        self.assertIsNone(position(playing.replace("54", "-1"), "org.player", 3))

    def test_media_keys_follow_one_session_and_require_measured_progress(self):
        owner = "Media button session is org.player/Example/1 (userId=0)"
        def session(tag, position, target=owner):
            return f"{target}\n package=org.player\n state=PlaybackState {{state={tag}, position={position}}}"

        for scenario in ("advanced", "buffering", "owner-changed", "ambiguous", "lost-focus"):
            keys, samples = [], []

            def sh(cmd):
                if cmd.startswith("stat "):
                    return "10223"
                if cmd == "dumpsys audio":
                    return "piid:1 u/pid:10223/7000 state:started"
                if cmd == "dumpsys media_session":
                    samples.append(cmd)
                    if scenario == "owner-changed":
                        return session(3, 500, owner.replace("/1 ", "/2 "))
                    if scenario == "ambiguous":
                        return session(3, 500, owner + "\n" + owner)
                    position = 100 if scenario == "advanced" and len(samples) >= 2 else 0
                    return session(2 if len(keys) == 1 else 3, position)
                self.assertTrue(cmd.startswith("input keyevent KEYCODE_MEDIA_"))
                keys.append(cmd.split("_")[-1])
                return ""

            with TemporaryDirectory() as tmp, patch("time.sleep"):
                row = {}
                yingyongbao.check_player(sh, row, Path(tmp), "org.player",
                                        lambda: scenario != "lost-focus", session(3, 0))
            if scenario in ("advanced", "buffering"):
                self.assertEqual(keys, ["PAUSE", "PLAY"])
                self.assertTrue(row["paused"] and row["played_again"] and row["audio_active"])
                self.assertEqual(row["media_progress_ms"], 100 if scenario == "advanced" else 0)
            else:
                self.assertFalse(keys)
                self.assertNotIn("media_progress_ms", row)

    def test_listening_needs_one_complete_run(self):
        required = ("opened", "background", "resumed", "same_process", "arm64_executed", "feature",
                    "playback", "audio_active", "paused", "played_again", "background_playing", "background_audio")
        row = dict.fromkeys(required, True)
        row.update(package="com.xs.fm", version="6.8.6.32", status="feature-observed",
                   media_progress_ms=3000, anr=False, crash=False)
        self.assertTrue(daily_matrix.listening_pass(row))
        for field in required + ("crash", "anr"):
            self.assertFalse(daily_matrix.listening_pass({**row, field: not row[field]}), field)
        for value in (0, -1, None, True, "100"):
            self.assertFalse(daily_matrix.listening_pass(dict(row, media_progress_ms=value)))

    def test_resume_after_permission_prompt(self):
        row = {"package": "org.sample"}
        with patch("time.sleep"), patch.object(yingyongbao, "deny_optional_prompt", return_value=True) as deny:
            for after, visible in (("7", True), ("8", False), ("TIMEOUT", False)):
                focus = iter((False, True))
                pids = iter(("7", after, after))
                yingyongbao.resume_state(row, lambda cmd: next(pids), lambda pkg: next(focus), ["7"], "Status: ok")
                self.assertEqual(row["resumed"], visible)
                self.assertTrue(row["denied_permission_on_resume"])
            self.assertEqual(deny.call_count, 3)
            for p, output in (("8", "Status: ok"), ("7", "timeout")):
                yingyongbao.resume_state(row, lambda cmd: p, lambda pkg: False, ["7"], output)
                self.assertFalse(row["resumed"])
            self.assertEqual(deny.call_count, 3)

    def test_deny_button(self):
        owner = "com.android.permissioncontroller"
        focus = f"mCurrentFocus=Window{{123 u0 {owner}/.GrantPermissionsActivity}}"
        xml = ('<hierarchy><node package="' + owner + '" enabled="true" bounds="[0,2][60,40]" '
               'resource-id="' + owner + ':id/permission_deny_button"/></hierarchy>')
        from unittest.mock import Mock
        shell = Mock(side_effect=[focus, xml, focus, ""])
        self.assertTrue(yingyongbao.deny_optional_prompt(shell))
        shell.assert_called_with("input tap 30 21")
        google = "com.google.android.permissioncontroller"
        window = focus.replace(owner, google)
        mixed = xml.replace(owner, google, 1)
        self.assertTrue(yingyongbao.deny_optional_prompt(Mock(side_effect=[window, mixed, window, ""])))
        self.assertFalse(yingyongbao.deny_optional_prompt(Mock(side_effect=[focus, xml, "changed"])))
        self.assertFalse(yingyongbao.deny_optional_prompt(Mock(side_effect=[focus, xml.replace("deny", "allow")])))

    def test_permission_during_ui_dump_discards_old_coordinates(self):
        row = {"package": "org.test"}
        xml = ('<hierarchy><node package="org.test" enabled="true" clickable="true" '
               'text="Play" bounds="[0,0][10,10]"/></hierarchy>')
        with TemporaryDirectory() as folder, patch("time.sleep"), \
                patch.object(drive, "sh", side_effect=lambda cmd, **kw: "7" if cmd.startswith("pidof ") else xml) as shell, \
                patch.object(drive, "foreground", return_value=False), \
                patch.object(yingyongbao, "deny_optional_prompt", side_effect=[False, True, False, False]):
            status = yingyongbao.exercise(row, Path(folder), "org.test/.Main", ["7"])
        self.assertTrue(row["denied_permission"])
        self.assertEqual(status, "lost-focus")
        self.assertEqual(row["actions"], [])
        commands = [call.args[0] for call in shell.call_args_list]
        self.assertEqual(sum(cmd.startswith(": > /data/local/tmp/aotc-ui.xml && uiautomator dump") for cmd in commands), 2)
        self.assertTrue(all(cmd.startswith((": > /data/local/tmp/aotc-ui.xml && uiautomator dump", "pidof ", "dumpsys window ")) for cmd in commands))

    def test_transient_focus_retries_only_in_the_original_process(self):
        for pid, focus, dumps in (("7", "mCurrentFocus=null", 4), ("7", " another.app/.Login", 1),
                                  ("8", "mCurrentFocus=null", 1)):
            def sh(cmd, **kw):
                if cmd.startswith("pidof "):
                    return pid
                if cmd.startswith("dumpsys window "):
                    return focus
                self.assertTrue(cmd.startswith(": > /data/local/tmp/aotc-ui.xml && uiautomator dump"))
                return "<hierarchy/>"
            with TemporaryDirectory() as folder, patch("time.sleep"), patch.object(drive, "sh", side_effect=sh) as shell, \
                    patch.object(drive, "foreground", return_value=False), \
                    patch.object(yingyongbao, "deny_optional_prompt", return_value=False) as deny:
                row = {"package": "org.test"}
                status = yingyongbao.exercise(row, Path(folder), "org.test/.Main", ["7"])
            self.assertEqual(status, "lost-focus")
            self.assertEqual(sum(c.args[0].startswith(": > /data/local/tmp/aotc-ui.xml && uiautomator dump") for c in shell.call_args_list), dumps)
            if pid != "7":
                deny.assert_not_called()

    def test_separate_avd(self):
        apps = [{"package": pkg} for pkg in ("a", "b", "c", "d", "e")]
        self.assertEqual([fetch_qq.shard_apps(apps, i, 2, "c") for i in range(3)],
                         [[apps[0], apps[4]], [apps[1], apps[3]], [apps[2]]])
        with self.assertRaises(ValueError):
            fetch_qq.shard_apps(apps, 2, 2, None)
        with self.assertRaises(ValueError):
            fetch_qq.shard_apps(apps + [apps[0]], 0, 2, None)
        with self.assertRaises(ValueError):
            fetch_qq.shard_apps(apps, 2, 2, "none")

    def test_control_selection(self):
        xml = """<hierarchy>
          <node package="org.other" enabled="true" text="Play" bounds="[0,0][30,60]"/>
          <node package="org.test" enabled="false" text="Start" bounds="[0,0][40,60]"/>
          <node package="org.test" enabled="true" text="Play" bounds="[-20,0][0,60]"/>
          <node package="org.test" enabled="true" text="Agree" bounds="[2,4][68,84]"/>
          <node package="org.test" enabled="true" content-desc="Settings" bounds="[2,4][30,60]"/>
        </hierarchy>"""
        with TemporaryDirectory() as root, patch.object(drive, "sh", return_value=xml):
            self.assertEqual(drive.target("org.test", Path(root)), ("Settings", 16, 32))
        with TemporaryDirectory() as root, patch.object(drive, "sh", return_value="TIMEOUT"):
            self.assertIsNone(drive.target("org.test", Path(root)))
            self.assertFalse((Path(root) / "labels.json").exists())

    def test_tab_and_policy_target(self):
        with patch.object(drive, "labels", return_value=[("Planned\nTab 2 of 3", 360, 84)]):
            self.assertEqual(drive.target("com.tracker.momentum", None), ("Planned Tab 2 of 3", 360, 84))
        prompt = [("Welcome to bilibili", 359, 444), ("Accept", 359, 733)]
        image = Image.new("RGB", (720, 1280), "white")
        self.assertIsNone(drive.policy_link(image, prompt))
        image.paste("blue", (355, 596, 535, 609))
        self.assertIsNone(drive.policy_link(image, []))
        self.assertIsNone(drive.policy_link(image, [prompt[0], ("Accept", 359, 605)]))
        self.assertEqual(drive.policy_link(image, prompt)[1:], (445, 602))

    def test_board_requires_known_controls(self):
        board = [("Undo", 382, 1070), ("Moves", 205, 250)]
        with patch.object(drive, "sh") as sh:
            self.assertIsNone(drive.puzzle_move("game", None, []))
            self.assertIsNone(drive.puzzle_move("game", None, board + [("1", 111, 397)]))
            sh.assert_not_called()
        with TemporaryDirectory() as root, patch.object(drive, "foreground", return_value=True), \
                patch.object(drive, "sh", return_value="") as sh, patch.object(drive, "shot"), \
                patch.object(drive.time, "sleep"), patch.object(drive, "labels") as labels:
            labels.return_value = [("0", 111, 397), ("1", 205, 218)]
            self.assertTrue(drive.puzzle_move("game", Path(root), board))
            sh.assert_called_once_with("input tap 111 397")
            labels.return_value = [("0", 111, 397)]
            self.assertFalse(drive.puzzle_move("game", Path(root), board))

    def test_frame_difference(self):
        before = Image.new("L", (10, 10))
        after = before.copy()
        after.putpixel((5, 4), 11)
        self.assertEqual(drive.changed_pixels(before, after), 0)
        after.putpixel((5, 4), 12)
        self.assertEqual(drive.changed_pixels(before, after), 0.01)

    def test_same_package_on_different_android_versions(self):
        with TemporaryDirectory() as root:
            for i, api in enumerate(("36", "37")):
                shard = Path(root) / f"store-{i}"
                (shard / "aotc").mkdir(parents=True)
                (shard / "props.txt").write_text(f"build\n{api}\n")
                (shard / "aotc/results.jsonl").write_text(json.dumps(dict(mode="aotc", package="app")))
            records = report.read_results(Path(root))
            self.assertEqual(set(records), {("aotc", "app", "36"), ("aotc", "app", "37")})

    def test_restart_keeps_first_launch_record(self):
        def launch(row, folder, restart=False):
            row["abi"] = "arm64-v8a"
            row["restart_ms" if restart else "cold_ms"] = 70 if restart else 540
            return "no-control"

        with TemporaryDirectory() as root, patch.object(drive, "adb") as adb, patch.object(drive, "sh"), \
                patch.object(drive, "MODE", "aotc", create=True), \
                patch.object(drive, "OUT", Path(root) / "aotc", create=True), \
                patch.object(drive, "exercise", side_effect=launch):
            self.assertTrue(drive.run("org.test", "1", False, 0, 1))
            adb.assert_not_called()
            self.assertFalse(drive.run("org.test", "1", False, 1, 1))
            adb.assert_called_once_with("uninstall", "org.test", seconds=22)
            cold = json.loads((drive.OUT / "results.jsonl").read_text())
            warm = json.loads((Path(root) / "restart-1/aotc/results.jsonl").read_text())
            self.assertEqual((cold["cold_ms"], warm["restart_ms"]), (540, 70))
            self.assertNotIn("cold_ms", warm)
            self.assertNotIn("restart_ms", cold)

    def test_restart_report_does_not_borrow_a_cold_result(self):
        with TemporaryDirectory() as root:
            shard = Path(root) / "store-0"
            for child, timing in (("aotc", {"cold_ms": 600}), ("restart-1/aotc", {"restart_ms": 0})):
                folder = shard / child
                folder.mkdir(parents=True)
                (folder / "results.jsonl").write_text(json.dumps(dict(mode="aotc", package="app", **timing)))
            (shard / "props.txt").write_text("build\n37\n")
            key = ("aotc", "app", "37")
            self.assertEqual(report.read_results(Path(root))[key]["cold_ms"], 600)
            warm = report.read_results(Path(root), 1)[key]
            self.assertEqual(warm["restart_ms"], 0)
            self.assertNotIn("cold_ms", warm)
            with self.assertRaises(ValueError):
                report.read_results(Path(root), 2)

    def test_evidence(self):
        with TemporaryDirectory() as root:
            path = Path(root) / "store-0" / "aotc" / "results.jsonl"
            path.parent.mkdir(parents=True)
            rows = [dict(mode="aotc", package="a", status="unavailable"),
                    dict(mode="aotc", package="b", status="left-app", tapped=True,
                         tap=["scroll", 1, 2, 3, 4],
                         failures=["E aotc-fatal: NO_CODE outside guest text: " + value for value in (
                             "libart.so+0x923290 (symbol) LR=0x20", "libart.so+0x923290",
                             "/data/private.so+0x1", "bad.so+0x123xyz", "libart.so+0x94afd0 (other)")]),
                    dict(mode="aotc", package="c", status="observed", tapped=True,
                         tap=["Settings", 10, 20], missing=["regcomp"],
                         failures=["E aotc-fatal: NO_CODE libtest.so+0x42 LR=0x10"],
                         translation={"111": dict(builds=2, hits=0, entries=42, ms=1.5),
                                      "222": dict(builds=0, hits=1, entries=7, ms=0.2)})]
            path.write_text("".join(json.dumps(r) + "\n" for r in rows))
            self.assertEqual([r["action"] for r in report.read_results(Path(root)).values()],
                             ["none", "gesture", "click"])
            records = report.read_results(Path(root))
            self.assertNotIn("backend_calls", records["aotc", "a", "-"])
            app = records["aotc", "c", "-"]
            self.assertEqual(app["bridge_errors"], "NO_CODE libtest.so+0x42")
            self.assertNotIn("platform_misses", app)
            host = records["aotc", "b", "-"]
            self.assertEqual(host["bridge_errors"], "NO_CODE")
            self.assertEqual(host["platform_misses"], "libart.so+0x923290,libart.so+0x94afd0")
            self.assertEqual((app["backend_calls"], app["object_hits"], app["dispatch_entries"],
                              app["translation_ms"], app["missing_imports"]), (2, 1, 49, 1.7, "regcomp"))
            with path.open("a") as out:
                print(json.dumps(rows[2]), file=out)
            with self.assertRaises(ValueError):
                report.read_results(Path(root))

    # This fixture covers the generic driver. Store jobs set the QQ route,
    # preparation and profiling flags before running this same test suite.
    @patch.dict("os.environ", AOTC_QQ="0", AOTC_QQ_OFFLINE="0", AOTC_PREPARE="0", AOTC_PROFILE="0")
    def test_secure_window_reads_consent_labels_without_screenshot(self):
        pkg = "com.baidu.video"
        prompt = [["欢迎使用百搜视频", 539, 735], ["不同意并退出应用", 539, 1018], ["同意并继续", 539, 1096]]
        with TemporaryDirectory() as root, contextlib.chdir(root):
            abi = Path("arm64-v8a")
            abi.mkdir()
            (abi / (pkg + ".apk")).write_bytes(b"")
            folder = Path(root) / "evidence"
            folder.mkdir()
            (folder / "labels.json").write_text(json.dumps(prompt, ensure_ascii=False))

            def shell(command, **kw):
                if command.startswith("dumpsys package "):
                    return "primaryCpuAbi=arm64-v8a"
                if command.startswith("cmd package resolve-activity "):
                    return pkg + "/.WelcomeActivity"
                if command.startswith("grep -E "):
                    return "/data/app/x/lib/arm64/libfoo.so"
                if command.startswith("pidof "):
                    return "41"
                return ""

            with patch.object(drive, "ABI", "arm64-v8a", create=True), \
                    patch.object(drive, "MODE", "aotc", create=True), \
                    patch.object(drive, "adb", return_value="Success"), \
                    patch.object(drive, "sh", side_effect=shell) as sh, \
                    patch.object(drive, "launch", return_value=1554), \
                    patch.object(drive, "foreground", return_value=True), \
                    patch.object(drive, "app_pids", return_value=["41"]), \
                    patch.object(drive, "target", return_value=("同意并继续", 539, 1096)), \
                    patch.object(drive, "labels", return_value=[("电视剧", 107, 907), ("电影", 324, 907)]), \
                    patch("time.sleep"):
                row = {"package": pkg}
                status = drive.exercise(row, folder)
        self.assertEqual(status, "no-screenshot")
        self.assertEqual(row["tap"], ("同意并继续", 539, 1096))
        self.assertTrue(row["tapped"])
        self.assertTrue(row["same_process"])
        self.assertEqual((row["new_labels"], row["removed_labels"]), (2, 3))
        self.assertIn("input tap 539 1096", [call.args[0] for call in sh.call_args_list])


class NavigationTest(unittest.TestCase):
    pkg = "cn.missevan"
    route = navigation.ROUTES[pkg, "6.8.4"]

    def tabs(self, selected="新人", extra=""):
        attrs = 'package="cn.missevan" enabled="true"'
        def tab(label):
            state = str(selected == label).lower()
            return (f'<node {attrs} clickable="true" bounds="[3,8][120,140]"><node {attrs}>'
                    f'<node {attrs} text="{label}" resource-id="cn.missevan:id/tv_tab" '
                    f'selected="{state}" bounds="[6,18][106,70]"/>{extra}</node></node>')
        return "<hierarchy>" + "".join(map(tab, ("新人", "发现", "广播剧"))) + "</hierarchy>"

    def test_only_known_splash_pages_extend_the_wait(self):
        self.assertTrue(navigation.loading("com.shuqi.controller", ["数据升级中...", "书旗小说"]))
        self.assertTrue(navigation.loading("cn.etouch.ecalendar", ["初始化本地数据"]))
        self.assertFalse(navigation.loading(self.pkg, ["初始化本地数据"]))
        self.assertFalse(navigation.loading("cn.etouch.ecalendar", ["获取验证码"]))

    def test_nested_tabs_and_sequence(self):
        def choose(xml, previous):
            return navigation.choose(xml, self.pkg, self.route, previous)
        self.assertEqual(choose(self.tabs(), []), ("feature", "发现", 56, 44))
        first = dict(role="feature", label="发现", verified=True)
        self.assertIsNone(choose(self.tabs("发现"), []))
        self.assertIsNone(choose(self.tabs(), [first]))
        self.assertIsNone(choose(self.tabs("发现"), [dict(first, verified=False)]))
        self.assertEqual(choose(self.tabs("发现"), [first])[1], "广播剧")
        self.assertIsNone(choose(self.tabs("广播剧"), [first, dict(first, label="广播剧")]))

    def test_ambiguous_or_unsafe_container(self):
        for xml in ("TIMEOUT", self.tabs().replace("新人", "发现"),
                    self.tabs().replace("tv_tab", "other"),
                    self.tabs().replace('enabled="true"', 'enabled="false"'),
                    self.tabs().replace('text="发现"', 'text="发现" visible-to-user="false"'),
                    self.tabs().replace('text="发现"', 'text="发现" checkable="true"'),
                    self.tabs().replace("106,70", "900,70"),
                    self.tabs(extra='<node package="cn.missevan" text="登录"/>'),
                    self.tabs(extra='<node package="cn.missevan" clickable="true"/>'),
                    self.tabs(extra='<node package="another.app"/>')):
            self.assertIsNone(navigation.choose(xml, self.pkg, self.route, []))

    def test_after_tap_waits_only_for_transient_windows_in_same_process(self):
        from unittest.mock import Mock
        own = "mCurrentFocus=Window{42 u0 cn.missevan/.Main}"
        prompt = "mCurrentFocus=Window{13 u0 com.google.android.permissioncontroller/.Act}"
        for replies, expected, denials in (
                (["7", prompt, "7", "mCurrentFocus=null", "7", own, "7"], True, 1),
                (["7", " another.app/.Login"], False, 0),
                (["7", own, "8"], False, 0),
                (["8"], False, 0),
                (["7", "mCurrentFocus=null"] * 5, False, 0)):
            shell, deny = Mock(side_effect=replies), Mock(return_value=True)
            with patch("time.sleep"):
                result = yingyongbao.return_after_tap(shell, lambda pkg: True, self.pkg, ["7"], deny, True)
            self.assertIs(result, expected)
            self.assertEqual(deny.call_count, denials)

    def test_exercise_requires_a_stable_target_and_two_real_transitions(self):
        for moved, expected in ((False, [True, True]), (True, [])):
            states = iter([self.tabs(), self.tabs("发现" if moved else "新人"), self.tabs("发现"),
                           self.tabs("发现"), self.tabs("发现"), self.tabs("广播剧")])
            def sh(cmd, **kw):
                if cmd.startswith("pidof "):
                    return "7"
                if cmd.startswith("dumpsys window "):
                    return "mCurrentFocus=Window{42 u0 cn.missevan/.Main}"
                if cmd.startswith(": > /data/local/tmp/aotc-ui.xml && uiautomator dump"):
                    return next(states, "<hierarchy/>")
                if cmd.startswith("input tap"):
                    self.assertFalse(moved)
                    return ""
                self.assertEqual(cmd, "input keyevent KEYCODE_HOME")
                return "stop after navigation"
            with TemporaryDirectory() as folder, patch("time.sleep"), patch.object(drive, "sh", side_effect=sh), \
                    patch.object(drive, "foreground", return_value=True), patch.object(drive, "shot"), \
                    patch.object(drive, "changed_pixels", return_value=0):
                row = dict(package=self.pkg, version="6.8.4")
                status = yingyongbao.exercise(row, Path(folder), self.pkg + "/.Main", ["7"])
            self.assertEqual(status, "home-failed")
            self.assertEqual([a["verified"] for a in row["actions"]], expected)
            self.assertFalse(row.get("feature_changed"))


class InteractionTest(unittest.TestCase):
    row = dict(package="app", version="1", shard="store-0", tapped=True, feature_changed=False,
               recovered=True, arm64_executed=True, listening_pass=False, translation_pass=False)

    def test_control_roles_and_missing_after_frame(self):
        for role, label in (("privacy", "同意"), ("guest", "Skip"), ("dismiss", "Cancel"), ("retry", "Try again")):
            flags = interactions.classify(self.row, [[role, label, 1]])
            self.assertIn("any_change", flags)
            self.assertNotIn("feature", flags)
        events = [["privacy", "同意", 1], ["feature", "发现", None], ["feature", "精选", 0.01999]]
        flags = interactions.classify(self.row, events)
        self.assertIn("feature", flags)
        self.assertIn("unmeasured", flags)
        self.assertNotIn("feature_change", flags)

    def test_change_and_resume_must_be_in_the_same_assignment(self):
        row = dict(self.row, feature_changed=True)
        events = [["feature", "发现", 0.02]]
        flags = interactions.classify(row, events)
        self.assertIn("change_arm64_resume", flags)
        self.assertNotIn("listening_pass", flags)
        for field in ("recovered", "arm64_executed"):
            failed = interactions.classify(dict(row, **{field: False}), events)
            self.assertNotIn("change_arm64_resume", failed)
        by_key = {("36", "a"): flags, ("37", "a"): failed, ("36", "b"): flags, ("37", "b"): flags}
        self.assertEqual(list(map(len, interactions.groups(by_key, "change_arm64_resume"))), [2, 1, 2, 1])

    def test_reject_inconsistent_or_invalid_actions(self):
        for events in ([], [["feature", "同意", 0]], [["feature", "发现", 0.5]],
                       [["feature", "发现", True]], [["guest", "Skip", float("nan")]],
                       [["guest", "Skip", -1]], [["unknown", "Skip", None]]):
            with self.assertRaises(ValueError):
                interactions.classify(self.row, events)

    def test_transition_is_independent_of_pixels_and_core_tasks(self):
        row = dict(self.row, package="cn.missevan", version="6.8.4")
        events = [["feature", "发现", 0, True], ["feature", "广播剧", 0.01, True]]
        flags = interactions.classify(row, events)
        self.assertIn("route_arm64_resume", flags)
        self.assertNotIn("feature_change", flags)
        self.assertNotIn("listening_pass", flags)
        self.assertNotIn("route_arm64_resume", interactions.classify(row, events[:1]))
        self.assertNotIn("route_arm64_resume", interactions.classify(dict(row, recovered=False), events))
        for invalid in (events[::-1], [events[0], events[0]], [["feature", "发现", None, True]],
                        [["feature", "发现", 0, False], events[1]]):
            with self.assertRaises(ValueError):
                interactions.classify(row, invalid)

    def test_filter_requires_mixed_input_selected_style_and_matching_works(self):
        package, version = navigation.CALLIGRAPHY
        row = dict(self.row, package=package, version=version)
        events = [["feature", label, 0, True] for label in ("发现", "精选", "楷")]
        for counts in ([], [2, 1, 3, 3], [5, 3, 1, 1], [5, 3, 3, 2], [2, 3, 3, 3], [5, 3, True, True]):
            with self.assertRaises(ValueError):
                interactions.classify(row, events[:-1] + [[*events[-1], counts]])
        events[-1].append([5, 3, 4, 4])
        self.assertIn("kaishu_filter_pass", interactions.classify(row, events))
        self.assertNotIn("kaishu_filter_pass", interactions.classify(dict(row, arm64_executed=False), events))
        events[-1][3] = False
        self.assertNotIn("kaishu_filter_pass", interactions.classify(row, events))

    def test_action_replay_requires_exact_coverage(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "actions.tsv"
            key = ("36", "app")
            event = [*key, "1", "store-0", json.dumps([["feature", "发现", 0]])]
            for records in ([event], [], [event, event], [[*key, "2", *event[3:]]]):
                with path.open("w", newline="") as out:
                    csv.writer(out, delimiter="\t").writerows([interactions.HEADER, *records])
                if records == [event]:
                    self.assertIn("feature", interactions.replay(path, {key: self.row})[key])
                else:
                    with self.assertRaises(ValueError):
                        interactions.replay(path, {key: self.row})


class BilibiliTabsTest(unittest.TestCase):
    pkg, version = navigation.BILIBILI
    route = navigation.ROUTES[pkg, version]

    def page(self, active):
        def tab(name, index):
            selected = "true" if active == name else "false"
            attrs = f'package="{self.pkg}" enabled="true" selected="{selected}"'
            box = "[8,119][149,182]" if index == 1 else "[149,119][291,182]"
            title = "[33,134][129,167]" if index == 1 else "[169,136][271,166]"
            return (f'<node {attrs} content-desc="{name},5之{index},标签" clickable="true" bounds="{box}">'
                    f'<node {attrs} resource-id="{self.pkg}:id/tab_title" clickable="false" '
                    f'text="{name}" bounds="{title}"/></node>')
        home = f'<node package="{self.pkg}" enabled="true" text="Home"/>'
        return "<hierarchy>" + home + tab("For You", 1) + tab("Trending", 2) + "</hierarchy>"

    def test_checked_round_trip(self):
        first, second = self.page("For You"), self.page("Trending")
        self.assertEqual(navigation.choose(first, self.pkg, self.route, []), ("feature", "Trending", 220, 151))
        history = [dict(role="feature", label="Trending", verified=True)]
        self.assertIsNone(navigation.choose(first, self.pkg, self.route, history))
        self.assertEqual(navigation.choose(second, self.pkg, self.route, history), ("feature", "For You", 81, 150))
        self.assertTrue(navigation.arrived(navigation.screen(first, self.pkg)[0], self.pkg, self.route[-1]))

    def test_transient_and_ambiguous_targets(self):
        xml = self.page("For You")
        banner = f'<node package="{self.pkg}" enabled="true" text="AI translation enabled based on system language."/>'
        birthday = f'<node package="{self.pkg}" enabled="true" text="When\'s your birthday?"/>'
        for bad in (xml.replace("</hierarchy>", banner + "</hierarchy>"),
                    xml.replace("</hierarchy>", birthday + "</hierarchy>"),
                    xml.replace("Trending,5之2,标签", "Settings"), xml.replace("tab_title", "tab_text"),
                    xml.replace('selected="false"', 'selected="true"', 1),
                    xml.replace('selected="false"', 'selected="true"'),
                    xml.replace("/></node>", '/><node text="Other"/></node>')):
            self.assertIsNone(navigation.choose(bad, self.pkg, self.route, []))


if __name__ == "__main__":
    unittest.main()
