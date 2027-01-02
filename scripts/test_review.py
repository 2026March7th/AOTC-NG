"""Offline regression tests for the review ledger."""
import contextlib
import io
import unittest
from unittest.mock import call, patch

import review


class ReviewTest(unittest.TestCase):
    def snapshot(self, *intervals, data=b"a\nb\nc\n", current="a" * 40):
        rows = [review.HEADER]
        for span in intervals:
            rows.append(["engine/a.c", "a" * 40, "b" * 40, span, "finding", "-", "test"])
        ledger = "".join("\t".join(row) + "\n" for row in rows)
        return {review.LEDGER: ("c" * 40, ledger.encode()), "engine/a.c": (current, data)}

    def test_overlaps_count_once(self):
        rows = list(review.inventory(self.snapshot("1-2,2-2", "2-3")))
        self.assertEqual(rows[-1][3:], (3, 3))

    def test_invalid_ranges(self):
        for value in ["2-1", "0-1", "1", "1-4", "1-2,", "-1-3"]:
            with self.subTest(value=value), self.assertRaises(ValueError):
                list(review.inventory(self.snapshot(value)))

    def test_file_changed(self):
        with contextlib.redirect_stderr(io.StringIO()) as log:
            rows = list(review.inventory(self.snapshot("1-3", current="d" * 40)))
        self.assertIn("historical", log.getvalue())
        self.assertEqual(rows[-1][4], 0)

    def test_binary_excluded(self):
        data = b"\x7fELF\0"
        self.assertEqual(list(review.inventory(self.snapshot(data=data)))[-1][3:], (0, 0))
        with self.assertRaises(ValueError):
            list(review.inventory(self.snapshot("1-1", data=data)))

    def test_history_checks_path_and_blob(self):
        files = self.snapshot("2-3")
        history = b"b" * 40 + b"\n"
        with patch.object(review, "git", side_effect=[history, b"a" * 40 + b" blob 6\n"]) as git:
            list(review.inventory(files, verify=True))
            self.assertEqual(git.call_args_list, [
                call("rev-list", "HEAD"),
                call("cat-file", "--batch-check", data=b"b" * 40 + b":engine/a.c\n"),
            ])
        with patch.object(review, "git", side_effect=[history, b"d" * 40 + b" blob 6\n"]):
            with self.assertRaises(ValueError):
                list(review.inventory(files, verify=True))

    def test_history_rejects_an_unmerged_blob_even_if_it_exists_locally(self):
        with patch.object(review, "git", return_value=b"a" * 40 + b"\n") as git:
            with self.assertRaisesRegex(ValueError, "outside HEAD history"):
                list(review.inventory(self.snapshot("1-1"), verify=True))
            git.assert_called_once_with("rev-list", "HEAD")


if __name__ == "__main__":
    unittest.main()
