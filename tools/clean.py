"""Removes what the other tools/dev commands have built or downloaded."""

import contextlib
import fcntl
import shutil
import subprocess

import wrap
from building import CommandFailed

# What Meson adds to a checkout.
MESON_HASH = ".meson-subproject-wrap-hash.txt"


def size_of(path):
    """In bytes. Links count nothing, and neither does what disappears meanwhile."""
    total = 0
    for each in [] if path.is_symlink() else [path, *path.rglob("*")]:
        with contextlib.suppress(FileNotFoundError):
            total += 0 if each.is_symlink() else each.lstat().st_size
    return total


def readable(size):
    for unit in ("bytes", "KB", "MB"):
        if size < 1000:
            return f"{size:.0f} {unit}"
        size /= 1000
    return f"{size:.1f} GB"


def remove(path):
    """Returns how large it was. A link goes, but not what it leads to."""
    size = size_of(path)
    if path.is_symlink() or path.is_file():
        path.unlink()
    else:
        shutil.rmtree(path)
    return size


@contextlib.contextmanager
def nobody_builds(top):
    """Fails if a build is going on in one of these folders, and lets none begin meanwhile."""
    with contextlib.ExitStack() as stack:
        for path in sorted(top.glob("*/.poop-lock")):
            lock = stack.enter_context(path.open("w"))
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                raise CommandFailed(f"a build is going on in {path.parent}") from None
        yield


def remove_builds(root):
    """Returns how large they were."""
    top = root / "build"
    size = 0
    if top.is_dir():
        with nobody_builds(top):
            # The folder itself can be a link to a faster disk.
            size += sum(remove(path) for path in sorted(top.iterdir()))
        if not top.is_symlink():
            top.rmdir()
    caches = [root / "tools" / "__pycache__", root / "tools" / "tests" / "__pycache__"]
    return size + sum(remove(cache) for cache in caches if cache.is_dir())


def own_work(checkout, pin):
    """What somebody would miss in the checkout of this wrap file, or None."""

    def git(*command):
        done = subprocess.run(["git", *command], cwd=checkout, capture_output=True, text=True)
        return done.stdout.splitlines()

    if not (checkout / ".git").exists():
        return None  # an unpacked archive
    overlays = pin.parent / "packagefiles"
    text = pin.read_text()
    if not wrap.is_current(checkout, wrap.revision(text)):
        return "is not at the pinned commit"
    if git("stash", "list"):
        return "has a git stash"
    if not wrap.is_patched(checkout, [overlays / name for name in wrap.patches(text)]):
        return "has changes"
    ours = overlays / checkout.name
    added = {path.relative_to(ours).as_posix() for path in ours.rglob("*") if path.is_file()}
    if set(git("ls-files", "--others", "--exclude-standard")) - added - {MESON_HASH}:
        return "has new files"
    return None


def remove_downloads(root):
    """Returns how large they were, and why some have stayed: a list of folders and reasons."""
    top = root / "subprojects"
    size, kept = 0, []
    for path in sorted(top.iterdir()):
        if path.name == "packagefiles" or not (path.is_dir() or path.is_symlink()):
            continue
        pin = top / f"{path.name}.wrap"
        reason = own_work(path, pin) if pin.exists() and not path.is_symlink() else None
        if reason:
            kept.append((path, reason))
        else:
            size += remove(path)
    (top / ".wraplock").unlink(missing_ok=True)
    return size, kept
