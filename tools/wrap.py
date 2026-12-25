"""Edits Meson wrap files, and compares downloads with them."""

import os
import re
import subprocess
import tempfile
from pathlib import Path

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


def patches(wrap_text):
    """Returns the names of our patches, below packagefiles, in their order."""
    match = re.search(r"^diff_files = (.+)$", wrap_text, re.MULTILINE)
    return [name.strip() for name in match[1].split(",")] if match else []


def is_current(checkout, wanted):
    """Whether a Git checkout is at the wanted commit or tag."""

    def resolve(name):
        command = ["git", "rev-parse", "--verify", "--quiet", f"{name}^{{commit}}"]
        return subprocess.run(command, cwd=checkout, capture_output=True, text=True).stdout.strip()

    head = resolve("HEAD")
    return bool(head) and head == resolve(wanted)


def is_patched(checkout, files):
    """Whether exactly these patches are what changed in a Git checkout since its commit.

    New files don't count. False also if a patch does not fit."""
    with tempfile.TemporaryDirectory() as folder:

        def tree(name, *commands):
            # An index of its own, so that this changes nothing in the checkout.
            env = {**os.environ, "GIT_INDEX_FILE": str(Path(folder) / name)}
            for command in (["read-tree", "HEAD"], *commands, ["write-tree"]):
                done = subprocess.run(
                    ["git", *command], cwd=checkout, env=env, capture_output=True, text=True
                )
                if done.returncode != 0:
                    return None
            return done.stdout

        found = tree("found", ["add", "--update"])
        return found is not None and found == tree(
            "wanted", *(["apply", "--cached", file] for file in files)
        )
