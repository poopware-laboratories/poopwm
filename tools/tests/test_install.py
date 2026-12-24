"""Tests for tools/install.py."""

import errno
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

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

    def install(self, prefix="/usr/local", files=None):
        with tempfile.TemporaryDirectory(dir=self.scratch) as stage:
            files = files or install.plan(prefix, self.programs)
            install.stage(files, prefix, Path(stage))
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
        for prefix in ("relative", "/a b", "/usr/../etc", "/x\nExec=evil", "/", "", "//"):
            with self.subTest(prefix):
                with self.assertRaisesRegex(install.InstallError, "PREFIX"):
                    install.plan(prefix, self.programs)
                with self.assertRaisesRegex(install.InstallError, "PREFIX"):
                    install.remove(self.dest, prefix)

    def test_prefix_may_end_with_a_slash(self):
        self.install("/opt/p/")
        self.assertIn("Exec=/opt/p/bin/poopwm-session\n", (self.dest / ENTRY).read_text())
        install.remove(self.dest, "/opt/p/")
        self.assertEqual(list(self.dest.iterdir()), [])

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

    def test_full_disk_leaves_nothing_behind(self):
        for old in ({}, EVERYTHING):
            with self.subTest(old=len(old)):
                full = [None, OSError(errno.ENOSPC, "no space left")]
                with (
                    mock.patch.object(install.os, "fsync", side_effect=full),
                    self.assertRaisesRegex(OSError, "no space"),
                ):
                    self.install()
                self.assertEqual(self.tree(), old)
                self.assertEqual(any(self.dest.iterdir()), bool(old))
                self.install()

    def killed_at(self, rename, files=None):
        """Installs in another process, which dies right before that rename. Returns
        whether it got that far."""
        pid = os.fork()
        if pid == 0:
            left = [rename]
            replace = Path.replace

            def counted(path, target):
                if left[0] == 0:
                    os._exit(9)
                left[0] -= 1
                return replace(path, target)

            try:
                with mock.patch.object(Path, "replace", counted):
                    self.install(files=files)
                os._exit(0)
            finally:
                os._exit(1)  # never run the rest of the tests twice
        status = os.waitstatus_to_exitcode(os.waitpid(pid, 0)[1])
        self.assertIn(status, (0, 9))
        return status == 9

    def test_can_be_repeated_or_removed_after_a_kill(self):
        everything = install.plan("/usr/local", self.programs)
        for before in (None, everything[:2]):  # nothing, or a version with fewer files
            for then in ("install", "remove"):
                rename = 0
                while True:
                    self.scratch.joinpath("dest").mkdir(exist_ok=True)
                    if before:
                        self.install(files=before)
                    killed = self.killed_at(rename)
                    with self.subTest(before=before is not None, then=then, rename=rename):
                        # Killed before the first one, there is nothing to remove yet.
                        if then == "install" or (rename == 0 and not before):
                            self.install()
                            self.assertEqual(self.tree(), EVERYTHING)
                        install.remove(self.dest, "/usr/local")
                        self.assertEqual(self.tree(), {})
                    if not killed:
                        break
                    rename += 1
                self.assertGreater(rename, len(EVERYTHING))

    def test_a_folder_in_the_way_changes_nothing(self):
        self.install()
        entry = self.dest / ENTRY
        entry.unlink()
        entry.mkdir()
        self.build("second")
        with self.assertRaisesRegex(install.InstallError, "folder"):
            self.install()
        self.assertEqual((self.dest / "usr/local/bin/poopwm").read_text(), "poopwm first")

    def test_makes_the_destination(self):
        wanted = self.scratch / "a new" / "place"
        self.assertEqual(install.prepare_destdir(str(wanted)), wanted.resolve())
        self.assertTrue(wanted.is_dir())
        with mock.patch.dict(os.environ, HOME=str(self.scratch)):
            made = install.prepare_destdir("~/pkg")
        self.assertEqual(made, (self.scratch / "pkg").resolve())
        blocked = self.scratch / "file"
        blocked.touch()
        with self.assertRaisesRegex(install.InstallError, "DESTDIR"):
            install.prepare_destdir(str(blocked))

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


class MakefileTest(unittest.TestCase):
    def make(self, *arguments, **variables):
        env = {k: v for k, v in os.environ.items() if k not in ("PREFIX", "DESTDIR", "MAKEFLAGS")}
        command = ["make", "-n", *arguments]
        done = subprocess.run(
            command, cwd=install.ROOT, env=env | variables, capture_output=True, text=True
        )
        self.assertEqual(done.returncode, 0, done.stderr)
        return done.stdout.strip()

    def test_defaults(self):
        expected = "tools/dev install --prefix '/usr/local' --destdir ''"
        self.assertEqual(self.make("install"), expected)

    def test_takes_arguments_and_environment(self):
        expected = "tools/dev uninstall --prefix '/opt/p' --destdir '/srv/a b'"
        given = {"PREFIX": "/opt/p", "DESTDIR": "/srv/a b"}
        arguments = [f"{name}={value}" for name, value in given.items()]
        self.assertEqual(self.make("uninstall", *arguments), expected)
        self.assertEqual(self.make("uninstall", **given), expected)

    def test_installs_nothing_unless_asked(self):
        self.assertNotIn("tools/dev", self.make().replace("in tools/dev", ""))


if __name__ == "__main__":
    unittest.main()
