"""Edits Meson wrap files."""

import re
import subprocess

FULL_SHA = re.compile(r"[0-9a-f]{40}")
REVISION = re.compile(r"^revision = .*$", re.MULTILINE)


def set_revision(wrap_text, sha):
    """Returns wrap_text pinned to the given full commit SHA."""
    if not FULL_SHA.fullmatch(sha):
        raise ValueError(f"not a full commit SHA: {sha!r}")
    updated, count = REVISION.subn(f"revision = {sha}", wrap_text)
    if count != 1:
        raise ValueError(f"expected one revision line, found {count}")
    return updated


def revision(wrap_text):
    """Returns the commit or tag that a wrap file pins."""
    match = re.search(r"^revision = (\S+)$", wrap_text, re.MULTILINE)
    if not match:
        raise ValueError("no revision line")
    return match[1]


def is_current(checkout, wanted):
    """Whether a Git checkout is at the wanted commit or tag."""

    def resolve(name):
        command = ["git", "rev-parse", "--verify", "--quiet", f"{name}^{{commit}}"]
        return subprocess.run(command, cwd=checkout, capture_output=True, text=True).stdout.strip()

    head = resolve("HEAD")
    return bool(head) and head == resolve(wanted)
