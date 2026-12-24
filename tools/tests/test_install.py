"""Tests for tools/install.py."""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import install

EVERYTHING = {
    "usr/local/bin/poopwm": 0o755,
    "usr/local/bin/poopwm-session": 0o755,
    "usr/local/share/poopwm/manifest": 0o644,
    "usr/local/share/xdg-desktop-portal/poopwm-portals.conf": 0o644,
    "usr/share/wayland-sessions/poopwm.desktop": 0o644,
}
ENTRY = "usr/share/wayland-sessions/poopwm.desktop"


class InstallTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.scratch = Path(scratch.name)
        self.dest = self.scratch / "dest"
        self.dest.mkdir()
        self.programs = self.scratch / "programs"
        self.programs.mkdir()
        self.build("first")

    def build(self, content):
        for name in ("poopwm", "poopwm-session"):
            (self.programs / name).write_text(f"{name} {content}")

    def install(self, prefix="/usr/local"):
        with tempfile.TemporaryDirectory(dir=self.scratch) as stage:
            install.stage(install.plan(prefix, self.programs), prefix, Path(stage))
            install.apply(Path(stage), self.dest, prefix)

    def tree(self):
        return {
            path.relative_to(self.dest).as_posix(): path.stat().st_mode & 0o777
            for path in self.dest.rglob("*")
            if path.is_file()
        }

    def test_installs_every_file(self):
        self.install()
        self.assertEqual(self.tree(), EVERYTHING)

    def test_entry_has_the_full_path(self):
        self.install("/opt/p")
        entry = (self.dest / ENTRY).read_text()
        self.assertIn("\nExec=/opt/p/bin/poopwm-session\n", entry)
        self.assertIn("\nDesktopNames=poopwm;wlroots;\n", entry)
        self.assertNotIn("@", entry)

    def test_refuses_a_strange_prefix(self):
        for prefix in ("relative", "/a b", "/usr/../etc", "/x\nExec=evil", "/", ""):
            with self.subTest(prefix), self.assertRaisesRegex(install.InstallError, "PREFIX"):
                install.plan(prefix, self.programs)

    def test_uninstall_restores_the_tree(self):
        foreign = self.dest / "usr/share/wayland-sessions/sway.desktop"
        foreign.parent.mkdir(parents=True)
        foreign.write_text("sway")
        before = sorted(self.dest.rglob("*"))
        self.install()
        install.remove(self.dest, "/usr/local")
        self.assertEqual(sorted(self.dest.rglob("*")), before)

    def test_uninstall_after_an_update(self):
        self.install()
        self.install()
        install.remove(self.dest, "/usr/local")
        self.assertEqual(list(self.dest.iterdir()), [])

    def test_uninstall_without_an_installation(self):
        with self.assertRaisesRegex(install.InstallError, "not installed"):
            install.remove(self.dest, "/usr/local")

    def test_update_keeps_the_running_program(self):
        self.install()
        with (self.dest / "usr/local/bin/poopwm").open() as running:
            self.build("second")
            self.install()
            self.assertEqual(running.read(), "poopwm first")
        self.assertEqual((self.dest / "usr/local/bin/poopwm").read_text(), "poopwm second")
        self.assertEqual(self.tree(), EVERYTHING)

    def test_update_removes_what_is_no_longer_part_of_it(self):
        self.install()
        manifest = self.dest / "usr/local/share/poopwm/manifest"
        old = self.dest / "usr/local/share/poopwm/old"
        old.write_text("old")
        manifest.write_text(manifest.read_text() + "/usr/local/share/poopwm/old\n")
        self.install()
        self.assertEqual(self.tree(), EVERYTHING)

    def test_refuses_to_replace_what_is_not_ours(self):
        entry = self.dest / ENTRY
        entry.parent.mkdir(parents=True)
        entry.write_text("from a package")
        with self.assertRaisesRegex(install.InstallError, ENTRY):
            self.install()
        self.assertEqual(self.tree(), {ENTRY: entry.stat().st_mode & 0o777})
        self.assertEqual(entry.read_text(), "from a package")

    def test_failed_copy_changes_nothing(self):
        self.install()
        self.build("second")
        # The last file cannot be written.
        blocker = self.dest / (ENTRY + ".new")
        blocker.mkdir()
        (blocker / "file").touch()
        with self.assertRaises(OSError):
            self.install()
        self.assertEqual((self.dest / "usr/local/bin/poopwm").read_text(), "poopwm first")
        (blocker / "file").unlink()
        blocker.rmdir()
        self.assertEqual(self.tree(), EVERYTHING)

    def test_does_not_write_through_a_link(self):
        victim = self.scratch / "victim"
        victim.write_text("precious")
        link = self.dest / "usr/local/bin/poopwm.new"
        link.parent.mkdir(parents=True)
        link.symlink_to(victim)
        self.install()
        self.assertEqual(victim.read_text(), "precious")

    def test_manifest_cannot_lead_elsewhere(self):
        victim = self.dest / "etc/passwd"
        victim.parent.mkdir()
        victim.write_text("precious")
        for line in ("/etc/passwd", "/usr/local/../../etc/passwd", "etc/passwd", "/usr/localx"):
            with self.subTest(line):
                self.install()
                manifest = self.dest / "usr/local/share/poopwm/manifest"
                manifest.write_text(manifest.read_text() + line + "\n")
                with self.assertRaisesRegex(install.InstallError, "manifest"):
                    install.remove(self.dest, "/usr/local")
                self.assertTrue(victim.exists())
                self.assertTrue((self.dest / "usr/local/bin/poopwm").exists())
                manifest.unlink()
                (self.dest / ENTRY).unlink()
                (self.dest / "usr/local/bin/poopwm").unlink()
                (self.dest / "usr/local/bin/poopwm-session").unlink()
                (self.dest / "usr/local/share/xdg-desktop-portal/poopwm-portals.conf").unlink()


if __name__ == "__main__":
    unittest.main()
