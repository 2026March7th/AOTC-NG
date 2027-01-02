"""Negative cases for the signed-out PDF preview check."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from fetch_qq import manifest
import pdf_probe as probe


class DocumentTest(unittest.TestCase):
    def test_fixture(self):
        data = probe.fixture()
        self.assertEqual(hashlib.sha256(data).hexdigest(),
                         "a80e2349c558b6b7ee41208bf6bf4593302518cb04197b7ef820f7951df2cadb")
        start = int(data.split(b"startxref\n")[1].splitlines()[0])
        for number, line in enumerate(data[start:].splitlines()[3:12], 1):
            self.assertTrue(data[int(line[:10]):].startswith(f"{number} 0 obj\n".encode()))

    def test_reject_wrong_window_or_prompt(self):
        button = (f'<node package="{probe.PACKAGE}" text="取消" resource-id="android:id/button2" '
                  'enabled="true" clickable="true" bounds="[428,750][540,834]"/>')
        prompt = f'<node package="{probe.PACKAGE}" resource-id="{probe.PACKAGE}:id/iwq5" text="{probe.CLOUD}"/>'

        def target(body):
            return probe.control("<hierarchy>" + body + "</hierarchy>", "取消", "android:id/button2")

        self.assertEqual(target(prompt + button), (484, 792))
        for body in (button, prompt + button * 2, prompt + button.replace(probe.PACKAGE, "other"),
                     prompt + button.replace("true", "false"), prompt + button.replace("834", "9999"),
                     prompt + button.replace("button2", "button1"), prompt.replace("iwq5", "other") + button,
                     prompt + button.replace('clickable="true"', 'clickable="false"'),
                     prompt + button.replace("enabled=", 'visible-to-user="false" enabled='), "<"):
            self.assertIsNone(target(body))

    def test_membership_limit_stops_before_tapping(self):
        xml = (f'<hierarchy><node package="{probe.PACKAGE}" resource-id="android:id/message" '
               'text="该设备历史上共导入3本PDF书籍。非会员用户最多只能导入3本PDF书籍，注册"/>'
               f'<node package="{probe.PACKAGE}" text="取消" resource-id="android:id/button2" '
               'enabled="true" clickable="true" bounds="[428,750][540,834]"/></hierarchy>')
        self.assertTrue(probe.import_limited(xml))
        for other in (xml.replace(probe.PACKAGE, "other"), xml.replace("message", "title"), "<"):
            self.assertFalse(probe.import_limited(other))
        row = dict(package=probe.PACKAGE, version=probe.VERSION, mode="aotc", pids=["54"],
                   resumed=True, same_process=True)
        with tempfile.TemporaryDirectory() as tmp, patch("time.sleep"), \
                patch("drive.sh", side_effect=[" " + probe.PACKAGE + "/.Main", "Status: ok"]) as shell, \
                patch("yingyongbao.same_process", return_value=True), patch("drive.foreground", return_value=True), \
                patch("drive.profiles", return_value={"54": {"aot": 34, "jit": 0}}), \
                patch("yingyongbao.dump_ui", return_value=xml):
            self.assertEqual(probe.exercise(row, Path(tmp)), "import-limit")
            self.assertEqual(shell.call_count, 2)
            self.assertEqual((Path(tmp) / "import.xml").read_text(encoding="utf-8"), xml)

    def test_driver_does_not_retry_an_import_limit(self):
        import drive

        def launch(row, folder, restart=False):
            row["abi"] = "arm64-v8a"
            return "feature-observed"

        with tempfile.TemporaryDirectory() as tmp, patch("drive.adb") as adb, patch("drive.sh"), \
                patch.dict("os.environ", AOTC_DOCUMENT="1"), patch("drive.MODE", "aotc", create=True), \
                patch("drive.OUT", Path(tmp) / "aotc", create=True), patch("drive.exercise", side_effect=launch), \
                patch.object(probe, "exercise", return_value="import-limit"):
            self.assertFalse(drive.run(probe.PACKAGE, probe.VERSION, False, repeats=2))
            adb.assert_called_once_with("uninstall", probe.PACKAGE, seconds=22)
            row = json.loads((drive.OUT / "results.jsonl").read_text(encoding="utf-8"))
            self.assertEqual(row["document_status"], "import-limit")

    def test_shelf_return_requires_one_visible_title_not_a_click_target(self):
        view = probe.PACKAGE + ":id/imd7"
        title = (f'<node package="{probe.PACKAGE}" resource-id="{view}" text="aotc-pages" '
                 'bounds="[142,182][304,225]" enabled="true" clickable="false"/>')
        self.assertEqual(probe.control(title, "aotc-pages", view), (223, 203))
        for xml in (title.replace("aotc-pages", "other"), title.replace("enabled=", 'visible-to-user="false" enabled='),
                    "<hierarchy>" + title * 2 + "</hierarchy>"):
            self.assertIsNone(probe.control(xml, "aotc-pages", view))

    def test_guide_variant_only_matches_first_page(self):
        self.assertTrue(probe.matches_page(probe.FIRST_WIDE_GUIDES, 1))
        for page in (2, 3):
            self.assertFalse(probe.matches_page(probe.FIRST_WIDE_GUIDES, page))
        gray = "8a9cdc50fd406bcb12e601d7826b677865b77c12c0f9d088e79bc0333e519e32"
        for digest in (gray, None, probe.FIRST_WIDE_GUIDES[:-1], probe.PAGES[2]):
            self.assertFalse(probe.matches_page(digest, 1))

    def test_missing_reader_pid_stops_before_input(self):
        row = dict(package=probe.PACKAGE, version=probe.VERSION, mode="aotc", resumed=True, same_process=True)
        with patch("drive.sh") as sh:
            self.assertEqual(probe.exercise(row, None), "startup")
            sh.assert_not_called()

    def test_stock_requires_unmodified_bridge_and_full_preview(self):
        app, = manifest(True, probe.PACKAGE)
        digest = "4" * 64
        pages = [n for _, n in probe.STEPS]
        doc = dict(pages=pages, fixture=hashlib.sha256(probe.fixture()).hexdigest(), background=True)
        row = dict(mode="ndk", package=probe.PACKAGE, version=probe.VERSION, abi="arm64-v8a",
                   status="feature-observed", opened=True, background=True, resumed=True, same_process=True,
                   crash=False, anr=False, document=doc, document_status="complete")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            base = root / "ndk" / probe.PACKAGE
            base.mkdir(parents=True)
            lib = "/system/lib64/libndk_translation.so"
            (root / "stock.txt").write_text(digest + "  " + lib)
            (base / "libraries.txt").write_text(lib)
            (root / "fetch.log").write_text(f"{probe.PACKAGE} {app['abis']} {app['sha256']}\n")
            (base / "return.xml").write_text(
                f'<node package="{probe.PACKAGE}" resource-id="{probe.PACKAGE}:id/imd7" text="aotc-pages" '
                'bounds="[142,182][304,225]" enabled="true" clickable="false"/>')

            def replay(**changes):
                (root / "ndk/results.jsonl").write_text(json.dumps(dict(row, **changes)))
                with patch.object(probe, "page_hash", side_effect=[probe.PAGES[i] for i in pages]):
                    return probe.verify_ndk(root)

            self.assertEqual(replay(), digest)
            for change in (dict(crash=True), dict(anr=True), dict(status="missing-log"), dict(mode="aotc"),
                           dict(same_process=False), dict(document=dict(doc, pages=[1]))):
                with self.assertRaises(ValueError):
                    replay(**change)
            with self.assertRaisesRegex(ValueError, "before preview"):
                replay(document_status="startup", status="left-app")
            (root / "mount.txt").touch()
            with self.assertRaisesRegex(ValueError, "stock bridge"):
                replay()

    def test_full_chain(self):
        app, = manifest(True, probe.PACKAGE)
        digest = "3" * 64
        trace = dict(aot=850, jit=0, fills=0, hits=2, builds=0, build_ns=0, load_ns=1, recover_ns=0, wait_ns=0)
        doc = dict(pages=[1, 2, 3, 2, 2, 3], fixture=hashlib.sha256(probe.fixture()).hexdigest(),
                   background=True, pid="4030", before=600)
        row = dict(mode="aotc", package=probe.PACKAGE, version=probe.VERSION, abi="arm64-v8a",
                   status="feature-observed", opened=True, background=True, resumed=True, same_process=True,
                   crash=False, anr=False, document=doc, document_status="complete", profiles={"4030": trace})

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "props.txt").write_text("image\n36\n")
            (root / "fetch.log").write_text(f"{probe.PACKAGE} {app['abis']} {app['sha256']}\n")
            (root / "mount.txt").write_text("Bridge mounted in emulator: " + digest)
            (root / "aotc").mkdir()

            def replay(pages, **changes):
                (root / "aotc/results.jsonl").write_text(json.dumps(dict(row, **changes)))
                with patch.object(probe, "page_hash", side_effect=[probe.PAGES[i] for i in pages]):
                    return probe.verify(root, digest)

            self.assertEqual(replay(doc["pages"]), 250)
            shelf = root / "aotc" / probe.PACKAGE / "return.xml"
            shelf.parent.mkdir()
            title = (f'<node package="{probe.PACKAGE}" resource-id="{probe.PACKAGE}:id/imd7" text="aotc-pages" '
                     'bounds="[142,182][304,225]" enabled="true" clickable="false"/>')
            shelf.write_text(title.replace("aotc-pages", "other"), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "bookshelf"):
                replay(doc["pages"])
            shelf.write_text(title, encoding="utf-8")
            self.assertEqual(replay(doc["pages"]), 250)
            with self.assertRaises(ValueError):
                replay([1, 2, 3, 2, 1, 3])
            for changes in (dict(crash=True), dict(anr=True), dict(same_process=False),
                            dict(abi="x86_64"), dict(document_status="resume-page"),
                            dict(document=dict(doc, before=850)), dict(document=dict(doc, background=False)),
                            dict(document=dict(doc, pages=[1, 2, 3])), dict(document=dict(doc, fixture="other"))):
                with self.assertRaises(ValueError):
                    replay(doc["pages"], **changes)


if __name__ == "__main__":
    unittest.main()
