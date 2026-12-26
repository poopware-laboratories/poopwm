"""Tests for tools/clean.py."""

import fcntl
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import clean
from building import CommandFailed

PATCH = """What it is for.

--- a/code.c
+++ b/code.c
@@ -1 +1 @@
-old
+patched
"""


def git(folder, *command):
    settings = ["-c", "user.name=T", "-c", "user.email=t@localhost", "-c", "commit.gpgsign=false"]
    done = subprocess.run(
        ["git", *settings, *command], cwd=folder, check=True, capture_output=True, text=True
    )
    return done.stdout.strip()


class CleanTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)

    def write(self, name, text=""):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path


class RemoveBuildsTest(CleanTest):
    def test_removes_all_and_says_how_much(self):
        self.write("build/debug/poopwm", "x" * 5000)
        self.write("build/debug/.poop-lock")
        self.write("src/main.c")
        self.assertGreaterEqual(clean.remove_builds(self.root), 5000)
        self.assertFalse((self.root / "build").exists())
        self.assertTrue((self.root / "src" / "main.c").exists())

    def test_nothing_to_remove(self):
        self.assertEqual(clean.remove_builds(self.root), 0)

    def test_a_link_to_another_disk_stays(self):
        self.write("disk/debug/poopwm")
        (self.root / "build").symlink_to(self.root / "disk")
        clean.remove_builds(self.root)
        self.assertTrue((self.root / "build").is_symlink())
        self.assertEqual(list((self.root / "disk").iterdir()), [])

    def test_what_a_link_leads_to_stays(self):
        self.write("home/precious", "x" * 5000)
        self.write("build/debug/poopwm")
        (self.root / "build" / "link").symlink_to(self.root / "home")
        self.assertLess(clean.remove_builds(self.root), 5000)
        self.assertTrue((self.root / "home" / "precious").exists())

    def test_waits_for_no_build_but_refuses(self):
        self.write("build/debug/poopwm")
        self.write("build/release/poopwm")
        self.write("tools/__pycache__/clean.pyc")
        with self.write("build/release/.poop-lock").open("w") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            with self.assertRaisesRegex(CommandFailed, "going on in .*release"):
                clean.remove_builds(self.root)
        self.assertTrue((self.root / "build" / "debug" / "poopwm").exists())
        self.assertTrue((self.root / "tools" / "__pycache__").exists())
        clean.remove_builds(self.root)
        self.assertFalse((self.root / "tools" / "__pycache__").exists())
        self.assertFalse((self.root / "build").exists())


class RemoveDownloadsTest(CleanTest):
    def setUp(self):
        """A checkout as Meson leaves it, with a patch and a file of ours."""
        super().setUp()
        self.checkout = self.root / "subprojects" / "lib"
        self.write("subprojects/lib/code.c", "old\n")
        git(self.checkout, "init", "-q")
        git(self.checkout, "add", ".")
        git(self.checkout, "commit", "-qm", "first")
        self.pin = self.write(
            "subprojects/lib.wrap",
            f"[wrap-git]\nrevision = {git(self.checkout, 'rev-parse', 'HEAD')}\n"
            "diff_files = lib/fix.patch\n",
        )
        self.write("subprojects/packagefiles/lib/fix.patch", PATCH)
        self.write("subprojects/packagefiles/lib/meson.build")
        self.write("subprojects/lib/code.c", "patched\n")
        self.write("subprojects/lib/meson.build")
        self.write("subprojects/lib/.meson-subproject-wrap-hash.txt")

    def expect_kept(self, reason):
        _, kept = clean.remove_downloads(self.root)
        self.assertEqual(kept, [(self.checkout, reason)])
        self.assertTrue(self.checkout.is_dir())

    def test_removes_what_can_be_downloaded_again(self):
        self.write("subprojects/packagecache/lib.tar", "x" * 5000)
        self.write("subprojects/archive-1.0/code.c")
        size, kept = clean.remove_downloads(self.root)
        self.assertGreaterEqual(size, 5000)
        self.assertEqual(kept, [])
        left = sorted(path.name for path in (self.root / "subprojects").iterdir())
        self.assertEqual(left, ["lib.wrap", "packagefiles"])

    def test_a_link_goes_but_not_its_checkout(self):
        moved = self.checkout.rename(self.root / "elsewhere")
        self.checkout.symlink_to(moved)
        clean.remove_downloads(self.root)
        self.assertFalse(self.checkout.is_symlink())
        self.assertTrue((moved / "code.c").exists())

    def test_keeps_changes(self):
        self.write("subprojects/lib/code.c", "a better patch\n")
        self.expect_kept("has changes")

    def test_keeps_new_files(self):
        self.write("subprojects/lib/idea.c")
        self.expect_kept("has new files")

    def test_keeps_a_stash(self):
        git(self.checkout, "stash")
        self.expect_kept("has a git stash")

    def test_keeps_commits(self):
        git(self.checkout, "commit", "-qam", "mine")
        self.expect_kept("is not at the pinned commit")


class ReadableTest(unittest.TestCase):
    def test_uses_the_right_unit(self):
        for size, text in (
            (0, "0 bytes"),
            (999, "999 bytes"),
            (20_000, "20 KB"),
            (206_000_000, "206 MB"),
            (1_900_000_000, "1.9 GB"),
        ):
            self.assertEqual(clean.readable(size), text)


if __name__ == "__main__":
    unittest.main()
