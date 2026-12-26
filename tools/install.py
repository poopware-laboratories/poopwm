"""Puts PoopWM into the system and removes it again.

tools/dev collects the files as the user. Only `apply` and `remove` run with more
rights, as a program of their own, so this file uses nothing but the standard library.
"""

import os
import re
import shutil
import sys
from dataclasses import dataclass
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parent.parent
# Login managers look here, and Ly for one nowhere else, whatever the prefix is.
SESSIONS = PurePosixPath("/usr/share/wayland-sessions")
# The prefix ends up in the login entry, where other characters have a meaning.
PREFIX = re.compile(r"(/[\w.+-]+)+", re.ASCII)


class InstallError(Exception):
    pass


@dataclass(frozen=True)
class File:
    source: Path
    target: PurePosixPath
    mode: int = 0o644
    template: bool = False  # replace @bindir@


def clean_prefix(prefix):
    top = str(prefix).rstrip("/")  # completion in a shell adds one
    if not PREFIX.fullmatch(top) or ".." in PurePosixPath(top).parts:
        raise InstallError(f"PREFIX has to be a plain absolute path, not '{prefix}'")
    return PurePosixPath(top)


def prepare_destdir(text):
    """Makes the directory that stands for the root of the system. Fails before a build
    rather than after it."""
    path = Path(text).expanduser().resolve()  # not every shell expands DESTDIR=~/x
    try:
        path.mkdir(parents=True, exist_ok=True)
    except OSError as error:
        raise InstallError(f"DESTDIR: {error}") from None
    if not os.access(path, os.W_OK):
        raise InstallError(f"DESTDIR: {path} is not writable")
    return path


def plan(prefix, programs):
    """What to install. Programs is the directory with the finished ones."""
    top = clean_prefix(prefix)
    data = ROOT / "data"
    units = ("poopwm-session.target", "poopwm-session-shutdown.target")
    return [
        File(programs / "poopwm", top / "bin/poopwm", 0o755),
        File(programs / "poopwm-session", top / "bin/poopwm-session", 0o755),
        File(programs / "poopwm-x11", top / "bin/poopwm-x11", 0o755),
        *(File(data / "systemd" / unit, top / "lib/systemd/user" / unit) for unit in units),
        File(data / "poopwm-portals.conf", top / "share/xdg-desktop-portal/poopwm-portals.conf"),
        File(data / "poopwm.desktop.in", SESSIONS / "poopwm.desktop", template=True),
    ]


def below(top, path):
    """Where an absolute path is inside top, which stands for the root of the system."""
    return Path(top) / PurePosixPath(path).relative_to("/")


def manifest_path(prefix):
    return clean_prefix(prefix) / "share/poopwm/manifest"


def read_manifest(destdir, prefix):
    """Our files, and the directories that we made for them. Trusts no line in it."""
    path = below(destdir, manifest_path(prefix))
    if not path.exists():
        return set(), set()
    files, folders = set(), set()
    tops = (clean_prefix(prefix), SESSIONS)
    for line in path.read_text().splitlines():
        entry = PurePosixPath(line)
        inside = any(entry.is_relative_to(top) for top in tops)
        above = any(top.is_relative_to(entry) for top in tops)
        is_folder = line.endswith("/")
        if not entry.is_absolute() or ".." in entry.parts or not (inside or (is_folder and above)):
            raise InstallError(f"{path}: the manifest names '{line}', which cannot be ours")
        (folders if is_folder else files).add(entry)
    return files, folders


def check_conflicts(targets, destdir, prefix):
    """Refuses to replace files that something else has installed."""
    ours, _ = read_manifest(destdir, prefix)
    for path in (below(destdir, target) for target in targets):
        if path.is_dir():
            raise InstallError(f"{path} is a folder, but a file has to go there")
    foreign = [
        str(path)
        for target in targets
        if target not in ours and os.path.lexists(path := below(destdir, target))
    ]
    if foreign:
        raise InstallError(
            f"not ours, so not replaced: {', '.join(foreign)}. "
            "Remove the package or the other installation that it belongs to first"
        )


def stage(files, prefix, folder):
    """Collects the files under folder, as they will be in the system."""
    bindir = str(clean_prefix(prefix) / "bin")
    for file in files:
        path = below(folder, file.target)
        path.parent.mkdir(parents=True, exist_ok=True)
        if file.template:
            path.write_text(file.source.read_text().replace("@bindir@", bindir))
        else:
            shutil.copyfile(file.source, path)
        path.chmod(file.mode)


def make_folder(destdir, folder, made):
    if folder == PurePosixPath("/"):
        return
    path = below(destdir, folder)
    if path.is_dir():
        return
    make_folder(destdir, folder.parent, made)
    path.mkdir()
    path.chmod(0o755)  # whatever the umask says
    made.append(folder)


def new_name(path):
    return path.with_name(path.name + ".new")


def write_new(path, data, mode):
    """Never follows a link: the file must not exist yet."""
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
    with open(fd, "wb") as file:  # noqa: PTH123, there is no path to open
        file.write(data)
        file.flush()
        os.fchmod(fd, mode)
        os.fsync(fd)


def remove_folders(destdir, folders):
    for folder in sorted(folders, key=lambda path: len(path.parts), reverse=True):
        path = below(destdir, folder)
        if path.is_dir() and not any(path.iterdir()):
            path.rmdir()


def apply(folder, destdir, prefix):
    """Copies everything next to its final place first, then renames. So a failure while
    copying changes nothing, and a program that is running keeps its file."""
    staged = {
        PurePosixPath("/") / path.relative_to(folder).as_posix(): path
        for path in sorted(Path(folder).rglob("*"))
        if path.is_file()
    }
    manifest = manifest_path(prefix)
    ours = {*staged, manifest}
    check_conflicts(sorted(ours), destdir, prefix)
    old_files, old_folders = read_manifest(destdir, prefix)
    made, renames = [], []

    def prepare(target, data, mode=0o644):
        final = below(destdir, target)
        new = new_name(final)
        if os.path.lexists(new):
            new.unlink()  # left by an attempt that was killed
        renames.append((new, final))
        write_new(new, data, mode)

    def swap():
        while renames:
            new, final = renames[0]
            new.replace(final)
            renames.pop(0)

    def listing(files):
        lines = [str(path) for path in sorted(files)]
        lines += [f"{path}/" for path in sorted({*made, *old_folders})]
        return "".join(f"{line}\n" for line in lines).encode()

    try:
        for target in sorted(ours):
            make_folder(destdir, target.parent, made)
        # First comes a list of the old and the new files. If we are killed after that,
        # the installation can still be repeated or undone.
        prepare(manifest, listing(ours | old_files))
        swap()
        for target, path in staged.items():
            prepare(target, path.read_bytes(), path.stat().st_mode & 0o777)
    except BaseException:
        for new, _ in renames:
            new.unlink(missing_ok=True)
        if not old_files:
            below(destdir, manifest).unlink(missing_ok=True)
        remove_folders(destdir, made)
        raise
    swap()
    for path in old_files - ours:
        remove_file(destdir, path)
    prepare(manifest, listing(ours))
    swap()


def remove_file(destdir, target):
    path = below(destdir, target)
    path.unlink(missing_ok=True)
    new_name(path).unlink(missing_ok=True)


def require_installed(destdir, prefix):
    if not read_manifest(destdir, prefix)[0]:
        raise InstallError(f"PoopWM is not installed in {below(destdir, clean_prefix(prefix))}")


def remove(destdir, prefix):
    require_installed(destdir, prefix)
    files, folders = read_manifest(destdir, prefix)
    manifest = manifest_path(prefix)
    for path in [*sorted(files - {manifest}), manifest]:  # so that it can be repeated
        remove_file(destdir, path)
    remove_folders(destdir, folders)


def main(arguments):
    try:
        match arguments:
            case ["apply", folder, destdir, prefix]:
                apply(Path(folder), Path(destdir), prefix)
            case ["remove", destdir, prefix]:
                remove(Path(destdir), prefix)
            case _:
                raise InstallError("use make install or make uninstall")
    except (InstallError, OSError) as error:
        print(f"install: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
