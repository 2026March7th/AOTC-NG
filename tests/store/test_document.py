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
                  'enabled="true" bounds="[428,750][540,834]"/>')
        prompt = f'<node package="{probe.PACKAGE}" text="{probe.CLOUD}"/>'

        def target(body):
            return probe.control("<hierarchy>" + body + "</hierarchy>", "取消", "android:id/button2")

        self.assertEqual(target(prompt + button), (484, 792))
        for body in (button, prompt + button * 2, prompt + button.replace(probe.PACKAGE, "other"),
                     prompt + button.replace("true", "false"), prompt + button.replace("834", "9999"),
                     prompt + button.replace("button2", "button1"), "<"):
            self.assertIsNone(target(body))

    def test_missing_reader_pid_stops_before_input(self):
        row = dict(package=probe.PACKAGE, version=probe.VERSION, mode="aotc", resumed=True, same_process=True)
        with patch("drive.sh") as sh:
            self.assertEqual(probe.exercise(row, None), "startup")
            sh.assert_not_called()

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
