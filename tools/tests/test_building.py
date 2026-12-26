"""Tests for tools/building.py, and for how tools/dev uses it."""

import sys
import tempfile
import threading
import time
import unittest
from concurrent.futures import ThreadPoolExecutor
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import building

loader = SourceFileLoader("dev", str(Path(building.__file__).with_name("dev")))
dev = module_from_spec(spec_from_loader("dev", loader))
loader.exec_module(dev)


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


class ShareSubprojectsTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.ours, self.tree = Path(scratch.name) / "ours", Path(scratch.name) / "tree"
        for root in (self.ours, self.tree):
            (root / "subprojects").mkdir(parents=True)
            (root / "subprojects" / "wlroots.wrap").write_text("revision = new\n")
        (self.ours / "subprojects" / "wlroots").mkdir()
        self.link = self.tree / "subprojects" / "wlroots"
        for name, value in (("ROOT", self.ours), ("sync_subprojects", mock.Mock())):
            patch = mock.patch.object(dev, name, value)
            patch.start()
            self.addCleanup(patch.stop)

    def test_the_same_pin_is_shared(self):
        self.assertFalse(dev.share_subprojects(self.tree))
        self.assertTrue(self.link.is_symlink())
        self.assertFalse(dev.share_subprojects(self.tree))

    def test_another_pin_is_not(self):
        (self.tree / "subprojects" / "wlroots.wrap").write_text("revision = old\n")
        self.assertFalse(dev.share_subprojects(self.tree))
        self.assertFalse(self.link.exists())

    def test_what_was_built_from_an_own_copy_is_outdated(self):
        self.link.mkdir()
        self.assertTrue(dev.share_subprojects(self.tree))
        self.assertTrue(self.link.is_symlink())


if __name__ == "__main__":
    unittest.main()
