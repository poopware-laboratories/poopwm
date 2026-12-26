"""Tests for tools/building.py."""

import sys
import tempfile
import threading
import time
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import building


class CompileAllTest(unittest.TestCase):
    """The steps of a check share the debug build."""

    def compile_twice(self, *folders):
        """Returns how many ran at the same time at most."""
        running, most, guard = 0, 0, threading.Lock()

        def run(*_args, **_options):
            nonlocal running, most
            with guard:
                running += 1
                most = max(most, running)
            time.sleep(0.2)
            with guard:
                running -= 1

        with mock.patch.object(building, "run", run), ThreadPoolExecutor(2) as pool:
            list(pool.map(building.compile_all, folders))
        return most

    def test_waits_for_another_build_of_the_same_folder(self):
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual(self.compile_twice(Path(folder), Path(folder)), 1)

    def test_does_not_wait_for_other_folders(self):
        with tempfile.TemporaryDirectory() as one, tempfile.TemporaryDirectory() as other:
            self.assertEqual(self.compile_twice(Path(one), Path(other)), 2)

    def test_a_failure_lets_the_next_one_build(self):
        with tempfile.TemporaryDirectory() as folder:
            failure = mock.Mock(side_effect=building.CommandFailed)
            with (
                mock.patch.object(building, "run", failure),
                self.assertRaises(building.CommandFailed),
            ):
                building.compile_all(Path(folder))
            self.assertEqual(self.compile_twice(Path(folder), Path(folder)), 1)


if __name__ == "__main__":
    unittest.main()
