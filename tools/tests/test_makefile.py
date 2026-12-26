"""Tests for the Makefile: it only passes on what tools/dev can do."""

import os
import re
import shlex
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
# What "make test" itself passes on to these tests.
OUTER = ("MAKEFLAGS", "MFLAGS", "MAKELEVEL", "MAKEOVERRIDES", "ARGS", "DESTDIR", "PREFIX")


def output(*command):
    env = {name: value for name, value in os.environ.items() if name not in OUTER}
    done = subprocess.run(command, cwd=ROOT, env=env, check=True, capture_output=True, text=True)
    return done.stdout


class MakefileTest(unittest.TestCase):
    def setUp(self):
        text = (ROOT / "Makefile").read_text()
        phony = re.search(r"^\.PHONY:((?:.*\\\n)*.*)$", text, re.MULTILINE)[1]
        self.targets = set(phony.replace("\\\n", " ").split())
        self.found = set(re.findall(r"^([a-z]+):", text, re.MULTILINE))

    def test_every_target_works_even_if_a_file_has_its_name(self):
        self.assertEqual(self.targets, self.found)

    def test_help_is_the_default_and_lists_all(self):
        shown = output("make")
        self.assertEqual(set(re.findall(r"^  make (\w+)", shown, re.MULTILINE)), self.targets)

    def test_tools_dev_knows_every_command_and_option(self):
        for target in sorted(self.targets - {"help"}):
            with self.subTest(target):
                command = output("make", "-n", target, "ARGS=--help").strip()
                self.assertTrue(command.startswith("tools/dev "), command)
                arguments = shlex.split(command)[1:]
                shown = output(sys.executable, "-B", "tools/dev", *arguments)
                self.assertIn("usage: tools/dev", shown)

    def test_passes_on_where_to_install(self):
        command = output("make", "-n", "install", "PREFIX=/opt/a b", "DESTDIR=/tmp/c d")
        self.assertIn("--prefix '/opt/a b' --destdir '/tmp/c d'", command)


if __name__ == "__main__":
    unittest.main()
