"""Tests for tools/wrap.py."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import wrap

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


class PatchesTest(unittest.TestCase):
    def test_reads_their_names_in_order(self):
        self.assertEqual(wrap.patches(TEXT + "diff_files = x/b.patch\n"), ["x/b.patch"])
        self.assertEqual(
            wrap.patches(TEXT + "diff_files = x/b.patch, x/a.patch\n"), ["x/b.patch", "x/a.patch"]
        )

    def test_wrap_without_patches(self):
        self.assertEqual(wrap.patches(TEXT), [])


class CheckoutTest(unittest.TestCase):
    """A Git repository with two versions of nothing."""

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


class IsCurrentTest(CheckoutTest):
    def test_pinned_commit_and_tag(self):
        self.assertTrue(wrap.is_current(self.checkout, self.first))
        self.assertTrue(wrap.is_current(self.checkout, "v1"))

    def test_checkout_that_moved_on(self):
        self.commit("two")
        self.assertFalse(wrap.is_current(self.checkout, self.first))
        self.assertFalse(wrap.is_current(self.checkout, "v1"))

    def test_revision_the_checkout_does_not_have(self):
        self.assertFalse(wrap.is_current(self.checkout, NEW))


class IsPatchedTest(CheckoutTest):
    def setUp(self):
        super().setUp()
        self.file = self.checkout / "a.c"
        self.file.write_text(self.text("one", "two", "three"))
        self.git("add", "a.c")
        self.commit("a.c")
        self.first_patch = self.patch("one", "1")
        self.second_patch = self.patch("three", "3")

    def text(self, *lines):
        """So far apart that a patch for one does not mention the others."""
        return ("\n" + "-\n" * 9).join(lines) + "\n"

    def patch(self, old, new):
        """Writes a patch, and leaves the file as it was."""
        text = self.file.read_text()
        self.file.write_text(text.replace(old, new))
        path = self.checkout / f"{old}.patch"
        path.write_text("Why it is needed.\n\n" + self.git("diff") + "\n")
        self.file.write_text(text)
        return path

    def test_all_of_them_and_nothing_else(self):
        patches = [self.first_patch, self.second_patch]
        self.assertFalse(wrap.is_patched(self.checkout, patches))
        self.file.write_text(self.text("1", "two", "three"))
        self.assertFalse(wrap.is_patched(self.checkout, patches))
        self.file.write_text(self.text("1", "two", "3"))
        self.assertTrue(wrap.is_patched(self.checkout, patches))
        self.file.write_text(self.text("1", "2", "3"))
        self.assertFalse(wrap.is_patched(self.checkout, patches))

    def test_without_patches_nothing_may_have_changed(self):
        self.assertTrue(wrap.is_patched(self.checkout, []))
        self.file.write_text(self.text("1", "two", "three"))
        self.assertFalse(wrap.is_patched(self.checkout, []))

    def test_looking_changes_nothing(self):
        self.file.write_text(self.text("1", "two", "three"))
        before = self.git("status", "--short")
        self.assertTrue(wrap.is_patched(self.checkout, [self.first_patch]))
        self.assertEqual(self.git("status", "--short"), before)

    def test_a_patch_that_does_not_fit(self):
        self.file.write_text("other\n")
        self.git("add", "a.c")
        self.commit("other")
        self.assertFalse(wrap.is_patched(self.checkout, [self.first_patch]))


if __name__ == "__main__":
    unittest.main()
