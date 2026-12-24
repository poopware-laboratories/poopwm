"""Tests for tools/wrap.py."""

import os
import subprocess
import sys
import tempfile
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


class RevisionTest(unittest.TestCase):
    def test_reads_the_revision(self):
        self.assertEqual(wrap.revision(TEXT), OLD)
        self.assertEqual(wrap.revision("[wrap-git]\nrevision = v3.7.3\n"), "v3.7.3")

    def test_wrap_without_revision(self):
        with self.assertRaises(ValueError):
            wrap.revision("[wrap-git]\nurl = x\n")


class IsCurrentTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.checkout = Path(scratch.name)
        self.git("init", "-q")
        self.first = self.commit("one")
        self.git("tag", "v1")

    def git(self, *args):
        env = {**os.environ, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_SYSTEM": os.devnull}
        identity = ["-c", "user.name=Test", "-c", "user.email=test@example.invalid"]
        command = ["git", *identity, *args]
        return subprocess.run(
            command, cwd=self.checkout, env=env, check=True, capture_output=True, text=True
        ).stdout.strip()

    def commit(self, message):
        self.git("commit", "-q", "--allow-empty", "-m", message)
        return self.git("rev-parse", "HEAD")

    def test_pinned_commit_and_tag(self):
        self.assertTrue(wrap.is_current(self.checkout, self.first))
        self.assertTrue(wrap.is_current(self.checkout, "v1"))

    def test_checkout_that_moved_on(self):
        self.commit("two")
        self.assertFalse(wrap.is_current(self.checkout, self.first))
        self.assertFalse(wrap.is_current(self.checkout, "v1"))

    def test_revision_the_checkout_does_not_have(self):
        self.assertFalse(wrap.is_current(self.checkout, NEW))


if __name__ == "__main__":
    unittest.main()
