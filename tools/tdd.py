"""Verifies the 3:1 TDD workflow by replaying commits. Run it with tools/dev tdd.

Every feature starts with a red commit (test:) whose new tests fail, followed by
a green commit (feat: or fix:) that makes them pass without touching tests.
Each behavior needs a normal, an edge and a failure test. A test: commit that adds
no tests is maintenance: everything must still pass, and its edits are printed
for review.

This proves that tests failed before the code existed. It cannot tell whether an
assertion is meaningful: that is what review is for.
"""

import os
import re
import subprocess
import tempfile
from pathlib import Path

VERIFIER = "tools/tdd.py"
KINDS = ("normal", "edge", "failure")
SUBJECT = re.compile(r"(test|feat|fix|refactor|docs|build|ci)(\([^)]+\))?: \S")
DECLARATION = re.compile(r"\bPOOP_TEST\(\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*\)")
TAP_LINE = re.compile(r"(not )?ok \d+ - (\S+)(.*)")

TESTS = ("tests/",)
SOURCES = ("src/", "include/")
FORBIDDEN = {
    "test": (),
    "feat": TESTS,
    "fix": TESTS,
    "refactor": TESTS,
    "docs": SOURCES + TESTS,
    "build": SOURCES + TESTS,
    "ci": SOURCES + TESTS,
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
    env = {k: v for k, v in os.environ.items() if k not in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE")}
    done = subprocess.run(["git", *args], cwd=repo, env=env, capture_output=True, text=True)
    if check and done.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)}: {done.stderr.strip()}")
    return done


def _lines(repo, *args):
    return _git(repo, *args).stdout.splitlines()


def _is_ancestor(repo, old, new):
    return _git(repo, "merge-base", "--is-ancestor", old, new, check=False).returncode == 0


def _merge_problem(repo, base, parents, sha):
    """Only untouched merges of the base branch are allowed, as GitHub creates them."""
    if len(parents) != 2 or not _is_ancestor(repo, parents[1], base):
        return "merge of something other than the base branch"
    merged = _git(repo, "merge-tree", "--write-tree", *parents, check=False)
    tree = _lines(repo, "rev-parse", f"{sha}^{{tree}}")[0]
    if merged.returncode != 0 or merged.stdout.split()[0] != tree:
        return "merge contains changes of its own; rebase instead"
    return None


def _not_passing(results, tests):
    return [
        f"{test} should pass, but {'gave no result' if test not in results else 'result: ' + results[test]}"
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


def check_history(repo, base, run):
    """Checks every commit in base..HEAD and returns the problems found.

    run(tree) builds the checked-out tree and returns parse_tap() results. It
    raises BuildError when the tree does not build.
    """
    commits = _lines(repo, "rev-list", "--reverse", "--first-parent", f"{base}..HEAD")
    added = _lines(repo, "log", "--reverse", "--diff-filter=A", "--format=%H", "HEAD", "--", VERIFIER)
    if added:
        skipped = [sha for sha in commits if _is_ancestor(repo, sha, added[0])]
        commits = commits[len(skipped):]
        if skipped:
            print(f"skipping {len(skipped)} commit(s) made before the verifier existed")
    if not commits:
        return []

    _git(repo, "worktree", "prune")
    with tempfile.TemporaryDirectory(prefix="poopwm-tdd-") as scratch:
        tree = Path(scratch) / "tree"
        _git(repo, "worktree", "add", "--detach", str(tree), f"{commits[0]}^")
        try:
            return _replay(repo, base, run, tree, commits)
        finally:
            _git(repo, "worktree", "remove", "--force", str(tree))


def _replay(repo, base, run, tree, commits):
    problems = []
    before = declared_tests(tree)
    red = None  # the label of a red commit still waiting for its green commit

    for sha in commits:
        subject, _, body = _git(repo, "log", "-1", "--format=%B", sha).stdout.partition("\n")
        label = f"{sha[:7]} {subject}"
        found = []
        _git(tree, "checkout", "--quiet", "--detach", sha)

        parents = _lines(repo, "log", "-1", "--format=%P", sha)[0].split()
        if len(parents) > 1:
            problem = _merge_problem(repo, base, parents, sha)
            if problem:
                problems.append(f"{label}: {problem}")
            before = declared_tests(tree)
            print(f"{'FAIL' if problem else 'ok'}  {label}")
            continue

        try:
            tests = declared_tests(tree)
        except ValueError as error:
            problems.append(f"{label}: {error}")
            print(f"FAIL  {label}")
            continue
        new, removed = tests - before, before - tests

        match = SUBJECT.match(subject)
        kind = match.group(1) if match else None
        if kind is None:
            found.append("unknown commit type; use test, feat, fix, refactor, docs, build or ci")

        changed = _lines(repo, "diff-tree", "--no-commit-id", "--name-only", "-r", "--no-renames", sha)
        for path in changed:
            if path.startswith(FORBIDDEN.get(kind, ())):
                found.append(f"a {kind}: commit must not change {path}")

        allowed = set(re.findall(r"^Removes-Behavior: *(\S+)", body, re.MULTILINE))
        for behavior in sorted({behavior_of(test) for test in removed} - allowed):
            found.append(f"removes tests of {behavior} without a 'Removes-Behavior: {behavior}' trailer")

        if red and kind not in ("feat", "fix"):
            problems.append(f"{red}: not followed by a feat: or fix: commit")
        if kind in ("feat", "fix"):
            if not red:
                found.append("must directly follow a test: commit that adds tests")
            found += _missing_kinds(tests)

        try:
            results = run(tree)
        except BuildError as error:
            found.append(f"does not build:\n{error}")
        else:
            if kind == "test":
                found += _check_red(results, new, tests - new)
            else:
                found += _not_passing(results, tests)

        if kind == "test":
            for path in _edited_tests(repo, sha):
                print(f"      review: {label} edits existing lines in {path}")
        red = label if kind == "test" and new else None
        before = tests
        problems += [f"{label}: {problem}" for problem in found]
        print(f"{'FAIL' if found else 'ok'}  {label}" + (f" ({len(new)} new tests)" if new else ""))

    if red:
        problems.append(f"{red}: not followed by a feat: or fix: commit")
    return problems


def _edited_tests(repo, sha):
    """Files under tests/ in which the commit changed or deleted existing lines."""
    rows = (line.split("\t") for line in _lines(repo, "diff-tree", "--no-commit-id", "--numstat", "-r", sha))
    return [path for _, deleted, path in rows if path.startswith(TESTS) and deleted != "0"]
