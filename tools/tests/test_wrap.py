"""Tests for tools/wrap.py."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import wrap  # noqa: E402

OLD, NEW = "a" * 40, "b" * 40
TEXT = f"[wrap-git]\nurl = https://example.invalid/x.git\nrevision = {OLD}\ndepth = 1\n"


class SetRevisionTest(unittest.TestCase):
    def test_replaces_only_the_revision(self):
        self.assertEqual(wrap.set_revision(TEXT, NEW), TEXT.replace(OLD, NEW))

    def test_same_revision_changes_nothing(self):
        self.assertEqual(wrap.set_revision(TEXT, OLD), TEXT)

    def test_rejects_anything_but_a_full_sha(self):
        for bad in ("", "master", "abc123", "B" * 40, NEW + "\n"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                wrap.set_revision(TEXT, bad)

    def test_rejects_a_wrap_without_revision(self):
        with self.assertRaises(ValueError):
            wrap.set_revision("[wrap-git]\nurl = x\n", NEW)


if __name__ == "__main__":
    unittest.main()
