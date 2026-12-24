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


def plan(prefix, programs):
    """What to install. Programs is the directory with the finished ones."""
    if not PREFIX.fullmatch(prefix) or ".." in PurePosixPath(prefix).parts:
        raise InstallError(f"PREFIX has to be a plain absolute path, not '{prefix}'")
    top = PurePosixPath(prefix)
    data = ROOT / "data"
    return [
        File(programs / "poopwm", top / "bin/poopwm", 0o755),
        File(programs / "poopwm-session", top / "bin/poopwm-session", 0o755),
        File(data / "poopwm-portals.conf", top / "share/xdg-desktop-portal/poopwm-portals.conf"),
        File(data / "poopwm.desktop.in", SESSIONS / "poopwm.desktop", template=True),
    ]


def below(top, path):
    """Where an absolute path is inside top, which stands for the root of the system."""
    return Path(top) / PurePosixPath(path).relative_to("/")


def manifest_path(prefix):
    return PurePosixPath(prefix) / "share/poopwm/manifest"


def read_manifest(destdir, prefix):
    """Our files, and the directories that we made for them. Trusts no line in it."""
    path = below(destdir, manifest_path(prefix))
    if not path.exists():
        return set(), set()
    files, folders = set(), set()
    tops = (PurePosixPath(prefix), SESSIONS)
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
    bindir = str(PurePosixPath(prefix) / "bin")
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


def write_new(path, data, mode):
    """Writes next to the final place. Never follows a link that is already there."""
    if os.path.lexists(path):
        path.unlink()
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
    """Copies everything next to its final place first, then renames. So a failure changes
    nothing, and a program that is running keeps its file."""
    staged = {
        PurePosixPath("/") / path.relative_to(folder).as_posix(): path
        for path in sorted(Path(folder).rglob("*"))
        if path.is_file()
    }
    manifest = manifest_path(prefix)
    check_conflicts([*staged, manifest], destdir, prefix)
    old_files, old_folders = read_manifest(destdir, prefix)
    made, renames = [], []
    try:
        for target in [*staged, manifest]:
            make_folder(destdir, target.parent, made)
        lines = [str(path) for path in [*staged, manifest]]
        lines += [f"{path}/" for path in sorted({*made, *old_folders})]
        contents = [
            (target, path.read_bytes(), path.stat().st_mode & 0o777)
            for target, path in staged.items()
        ]
        contents.append((manifest, "".join(f"{line}\n" for line in lines).encode(), 0o644))
        for target, data, mode in contents:
            final = below(destdir, target)
            new = final.with_name(final.name + ".new")
            write_new(new, data, mode)
            renames.append((new, final))
    except BaseException:
        for new, _ in renames:
            new.unlink()
        remove_folders(destdir, made)
        raise
    for new, final in renames:
        new.replace(final)
    for path in old_files - {*staged, manifest}:
        below(destdir, path).unlink(missing_ok=True)


def remove(destdir, prefix):
    files, folders = read_manifest(destdir, prefix)
    if not files:
        raise InstallError(f"PoopWM is not installed in {below(destdir, prefix)}")
    manifest = manifest_path(prefix)
    for path in [*sorted(files - {manifest}), manifest]:  # so that it can be repeated
        below(destdir, path).unlink(missing_ok=True)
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
