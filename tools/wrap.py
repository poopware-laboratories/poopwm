"""Edits Meson wrap files."""

import re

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
