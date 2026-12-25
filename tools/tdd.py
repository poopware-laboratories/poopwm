"""Verifies the 3:1 TDD workflow by replaying commits. Run it with tools/dev tdd.

Every feature starts with a red commit (test:) whose new tests fail, followed by
a green commit (feat: or fix:) that makes them pass without touching tests.
Each behavior needs a normal, an edge and a failure test. A test: commit that adds
no tests is maintenance: everything must still pass.

This proves that the tests of a feature failed before its code existed. It cannot
tell whether an assertion is meaningful, whether a refactor: really changes no
behavior, or whether a change to the checks weakens them. It prints those files
as "review:", because only a reviewer can judge them.
"""

import contextlib
import os
import re
import subprocess
import tempfile
import threading
from concurrent.futures import Future, ThreadPoolExecutor
from pathlib import Path

import commits as messages

VERIFIER = "tools/tdd.py"
KINDS = ("normal", "edge", "failure")
DECLARATION = re.compile(r"\bPOOP_TEST\(\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*\)")
TAP_LINE = re.compile(r"(not )?ok \d+ - (\S+)(.*)")

TESTS = ("tests/",)
SOURCES = ("src/", "include/")
# Files that decide what gets checked, and how.
CHECKS = ("tools/", ".github/", ".clang", "meson.", "subprojects/")
WLROOTS_PIN = "subprojects/wlroots.wrap"
FORBIDDEN = {
    "test": (),
    "feat": TESTS,
    "fix": TESTS,
    "refactor": TESTS,
    "perf": TESTS,
    "style": TESTS,
    "docs": SOURCES + TESTS,
    "build": SOURCES + TESTS,
    "ci": SOURCES + TESTS,
    "chore": SOURCES + TESTS,
}


class BuildError(Exception):
    """The commit does not build."""


def parse_tap(text):
    """Maps each test in cmocka's TAP output to pass, fail, skip or crash."""
    results = {}
    current = None
    for line in text.splitlines():
        match = TAP_LINE.match(line)
        if match:
            failed, current, rest = match.groups()
            results[current] = "fail" if failed else "skip" if "# SKIP" in rest else "pass"
        elif current and results[current] == "fail" and "Test failed with exception" in line:
            results[current] = "crash"
    return results


def declared_tests(tree):
    """Returns the ids of all tests declared with POOP_TEST under tests/."""
    found = set()
    for path in sorted((Path(tree) / "tests").rglob("*.c")):
        for parts in DECLARATION.findall(path.read_text()):
            test = "__".join(parts)
            if test in found:
                raise ValueError(f"{test} is declared twice")
            found.add(test)
    return found


def behavior_of(test):
    return test.split("__")[0]


def _git(repo, *args, check=True):
    env = {
        k: v
        for k, v in os.environ.items()
        if k not in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE")
    }
    done = subprocess.run(["git", *args], cwd=repo, env=env, capture_output=True, text=True)
    if check and done.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)}: {done.stderr.strip()}")
    return done


def _lines(repo, *args):
    return _git(repo, *args).stdout.splitlines()


def _is_ancestor(repo, old, new):
    return _git(repo, "merge-base", "--is-ancestor", old, new, check=False).returncode == 0


def _fields(repo, *args, check=True):
    """Runs a Git command that separates its output with NUL, so no path gets quoted."""
    return _git(repo, *args, check=check).stdout.split("\0")


def _check_merge(repo, base, parents, sha):
    """Allows merges of the base branch that change nothing beyond conflicts.

    Returns the problems found and the files whose conflicts were resolved by hand.
    """
    if len(parents) != 2 or not _is_ancestor(repo, parents[1], base):
        return ["merge of something other than the base branch"], []
    automatic, *rest = _fields(
        repo, "merge-tree", "--write-tree", "--name-only", "-z", *parents, check=False
    )
    conflicts = rest[: rest.index("")] if "" in rest else []
    changed = _fields(repo, "diff-tree", "-r", "--name-only", "--no-renames", "-z", automatic, sha)
    extra = sorted(set(filter(None, changed)) - set(conflicts))
    return [f"merge changes {path}, which had no conflict" for path in extra], conflicts


def _not_passing(results, tests):
    return [
        f"{test} should pass, but gave {results.get(test, 'no result')}"
        for test in sorted(tests)
        if results.get(test) != "pass"
    ]


def _check_red(results, new, existing):
    problems = []
    for test in sorted(new):
        outcome = results.get(test, "no result")
        if outcome != "fail":
            problems.append(f"new test {test} must fail on an assertion, but result: {outcome}")
    return problems + _not_passing(results, existing)


def _missing_kinds(tests):
    kinds = {}
    for test in tests:
        behavior, kind = test.split("__")[:2]
        kinds.setdefault(behavior, set()).add(kind)
    return [
        f"behavior {behavior} has no {kind} test"
        for behavior, present in sorted(kinds.items())
        for kind in KINDS
        if kind not in present
    ]


def check_history(repo, base, run, workers=1):
    """Checks every commit in base..HEAD and returns the problems found.

    run(tree) builds the checked-out tree and returns parse_tap() results. It
    raises BuildError when the tree does not build. As many workers call it at once,
    each with a tree of its own.
    """
    commits = _lines(repo, "rev-list", "--reverse", "--first-parent", f"{base}..HEAD")
    if _git(repo, "cat-file", "-e", f"{base}:{VERIFIER}", check=False).returncode != 0:
        added = _lines(
            repo, "log", "--reverse", "--diff-filter=A", "--format=%H", "HEAD", "--", VERIFIER
        )
        skipped = [sha for sha in commits if added and _is_ancestor(repo, sha, added[0])]
        commits = commits[len(skipped) :]
        if skipped:
            print(f"skipping {len(skipped)} commit(s) made before the verifier existed")
    if not commits:
        return []

    to_run = _to_run(repo, base, commits)
    workers = max(1, min(workers, len(to_run)))
    _git(repo, "worktree", "prune")
    with tempfile.TemporaryDirectory(prefix="poopwm-tdd-") as scratch:
        trees = [Path(scratch) / str(number) / "tree" for number in range(workers + 1)]
        try:
            for tree in trees:
                _git(repo, "worktree", "add", "--detach", str(tree), f"{commits[0]}^")
            with _running(run, trees[1:], to_run) as outcome:
                return _replay(repo, base, outcome, trees[0], commits)
        finally:
            for tree in trees:
                _git(repo, "worktree", "remove", "--force", str(tree), check=False)


def _parents(repo, sha):
    return _lines(repo, "log", "-1", "--format=%P", sha)[0].split()


def _to_run(repo, base, commits):
    """All but merges without a conflict, because their commits were run already."""

    def is_needed(sha):
        parents = _parents(repo, sha)
        return len(parents) < 2 or bool(_check_merge(repo, base, parents, sha)[1])

    return [sha for sha in commits if is_needed(sha)]


@contextlib.contextmanager
def _running(run, trees, commits):
    """Runs the commits at the same time, and gives a function that waits for one.

    Each tree gets neighbors, because then only what differs between them is built.
    """
    results = {sha: Future() for sha in commits}
    is_over = threading.Event()

    def work(tree, shas):
        for sha in shas:
            if is_over.is_set():
                return
            try:
                _git(tree, "checkout", "--quiet", "--detach", sha)
                results[sha].set_result(run(tree))
            # Also an interruption, or whoever asks for the result would wait forever.
            except BaseException as error:
                results[sha].set_exception(error)

    with ThreadPoolExecutor(len(trees)) as pool:
        for number, tree in enumerate(trees):
            first, end = (n * len(commits) // len(trees) for n in (number, number + 1))
            pool.submit(work, tree, commits[first:end])
        try:
            yield lambda sha: results[sha].result()
        finally:
            is_over.set()


def _replay(repo, base, outcome, tree, commits):
    problems = []
    before = declared_tests(tree)
    red = None  # the label of a red commit still waiting for its green commit

    def report(label, found, review, note=""):
        problems.extend(f"{label}: {problem}" for problem in found)
        print(f"{'FAIL' if found else 'ok'}  {label}{note}")
        for path in review:
            print(f"      review: {path}")

    for sha in commits:
        subject, _, body = _git(repo, "log", "-1", "--format=%B", sha).stdout.partition("\n")
        label = f"{sha[:7]} {subject}"
        _git(tree, "checkout", "--quiet", "--detach", sha)
        try:
            tests = declared_tests(tree)
        except ValueError as error:
            report(label, [str(error)], [])
            continue

        parents = _parents(repo, sha)
        if len(parents) > 1:
            found, resolved = _check_merge(repo, base, parents, sha)
            if resolved and not red:
                found += _run_green(outcome, sha, tests)
            report(label, found, resolved)
            before = tests
            continue

        found = []
        new, removed = tests - before, before - tests
        fields = _fields(
            repo, "diff-tree", "--no-commit-id", "--name-status", "-r", "--no-renames", "-z", sha
        )
        changes = dict(zip(fields[1::2], fields[0::2], strict=False))  # path: status

        kind = messages.kind_of(subject)
        if kind is None:
            found.append(f"unknown commit type; use {', '.join(messages.TYPES)}")
        forbidden = FORBIDDEN.get(kind, ())
        if kind == "test" and not new and WLROOTS_PIN not in changes:
            forbidden = SOURCES
        for path in changes:
            if path.startswith(forbidden):
                found.append(
                    f"a {kind}: commit must not change {path}"
                    + (" without new tests" if kind == "test" else "")
                )

        allowed = set(re.findall(r"^Removes-Behavior: *(\S+)", body, re.MULTILINE))
        for behavior in sorted({behavior_of(test) for test in removed} - allowed):
            found.append(
                f"removes tests of {behavior} without a 'Removes-Behavior: {behavior}' trailer"
            )

        if red and kind not in ("feat", "fix"):
            problems.append(f"{red}: not followed by a feat: or fix: commit")
        if kind in ("feat", "fix"):
            if not red:
                found.append("must directly follow a test: commit that adds tests")
            found += _missing_kinds(tests)

        if kind == "test" and new:
            found += _run_red(outcome, sha, tests, new)
        else:
            found += _run_green(outcome, sha, tests)

        driven = kind in ("feat", "fix") or (kind == "test" and new)
        review = [path for path, status in changes.items() if _needs_review(path, status, driven)]
        report(label, found, review, f" ({len(new)} new tests)" if new else "")
        red = label if kind == "test" and new else None
        before = tests

    if red:
        problems.append(f"{red}: not followed by a feat: or fix: commit")
    return problems


def _needs_review(path, status, driven):
    """What a machine can't judge: edited tests, untested code and changed checks."""
    if path.startswith(TESTS):
        return status != "A"
    if path.startswith(SOURCES):
        return not driven
    return path.startswith(CHECKS)


def _run_red(outcome, sha, tests, new):
    try:
        return _check_red(outcome(sha), new, tests - new)
    except BuildError as error:
        return [f"does not build:\n{error}"]


def _run_green(outcome, sha, tests):
    try:
        return _not_passing(outcome(sha), tests)
    except BuildError as error:
        return [f"does not build:\n{error}"]
