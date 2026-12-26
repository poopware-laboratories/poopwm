"""Tests for tools/release.py."""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import release
from building import CommandFailed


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


class RequireGoodAllocatorTest(unittest.TestCase):
    def program(self, *lines):
        """A program that writes this when it starts, and then fails."""
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        path = Path(scratch.name) / "program"
        echo = "".join(f'echo "$MIMALLOC_VERBOSE {line}" >&2\n' for line in lines)
        path.write_text(f"#!/bin/sh\n{echo}exit 2\n")
        path.chmod(0o755)
        return path

    def test_hardened_without_checks(self):
        release.require_good_allocator(self.program("debug level : 0", "secure level: 2"))

    def test_with_checks(self):
        with self.assertRaisesRegex(CommandFailed, "has its debug checks"):
            release.require_good_allocator(self.program("debug level : 2", "secure level: 2"))

    def test_not_hardened(self):
        with self.assertRaisesRegex(CommandFailed, "is not hardened"):
            release.require_good_allocator(self.program("debug level : 0", "secure level: 0"))

    def test_another_allocator(self):
        with self.assertRaisesRegex(CommandFailed, "does not say"):
            release.require_good_allocator(self.program("hello"))


if __name__ == "__main__":
    unittest.main()
