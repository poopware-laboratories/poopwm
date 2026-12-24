"""Tests for tools/release.py."""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import release  # noqa: E402
from building import CommandFailed  # noqa: E402


class RequireProfilesTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.folder = Path(scratch.name)

    def test_returns_the_profiles(self):
        for name in ("b.profraw", "a.profraw", "other.txt"):
            (self.folder / name).write_text("data")
        found = release.require_profiles(self.folder, "*.profraw")
        self.assertEqual([path.name for path in found], ["a.profraw", "b.profraw"])

    def test_no_profiles(self):
        with self.assertRaisesRegex(CommandFailed, "no profile"):
            release.require_profiles(self.folder, "*.profraw")

    def test_empty_profile(self):
        (self.folder / "a.profraw").write_text("data")
        (self.folder / "b.profraw").touch()
        with self.assertRaisesRegex(CommandFailed, "b.profraw is empty"):
            release.require_profiles(self.folder, "*.profraw")


if __name__ == "__main__":
    unittest.main()
