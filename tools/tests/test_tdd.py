"""Tests for tools/tdd.py, using small temporary Git repositories."""

import contextlib
import io
import os
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import tdd

KINDS = ("normal", "edge", "failure")
GIT_ENV = {
    **{k: v for k, v in os.environ.items() if not k.startswith("GIT_")},
    "GIT_CONFIG_GLOBAL": os.devnull,
    "GIT_CONFIG_SYSTEM": os.devnull,
    "GIT_AUTHOR_NAME": "Test",
    "GIT_AUTHOR_EMAIL": "test@example.invalid",
    "GIT_COMMITTER_NAME": "Test",
    "GIT_COMMITTER_EMAIL": "test@example.invalid",
}


def declare(behavior, kinds=KINDS):
    return "".join(f"POOP_TEST({behavior}, {kind}, works)\n{{\n}}\n" for kind in kinds)


def results(behavior, value, kinds=KINDS):
    return "".join(f"{behavior}__{kind}__works {value}\n" for kind in kinds)


def fake_run(tree):
    """Reads results from a file in the tree. Unlisted tests pass."""
    if (tree / "broken").exists():
        raise tdd.BuildError("compiler says no")
    outcome = dict.fromkeys(tdd.declared_tests(tree), "pass")
    listed = tree / "results"
    for line in listed.read_text().splitlines() if listed.exists() else []:
        test, value = line.split()
        if value == "missing":
            outcome.pop(test, None)
        elif test in outcome:
            outcome[test] = value
    return outcome


class HistoryTest(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.repo = Path(scratch.name) / "repo"
        self.repo.mkdir()
        self.git("init", "-q", "-b", "main")
        self.commit("build: add the verifier", {"tools/tdd.py": "x", "tests/a.c": declare("old")})
        self.git("switch", "-q", "-c", "work")

    def git(self, *args):
        return subprocess.run(
            ["git", *args], cwd=self.repo, env=GIT_ENV, check=True, capture_output=True, text=True
        ).stdout.strip()

    def commit(self, message, files):
        for name, content in files.items():
            path = self.repo / name
            if content is None:
                path.unlink()
            else:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(content)
        self.git("add", "-A")
        self.git("commit", "-q", "--allow-empty", "-m", message)
        return self.git("rev-parse", "--short=7", "HEAD")

    def red(self, value="fail", kinds=KINDS, **extra):
        files = {"tests/b.c": declare("new", kinds), "src/b.c": "stub", **extra}
        return self.commit("test: specify b", {**files, "results": results("new", value, kinds)})

    def green(self, subject="feat: add b", **extra):
        return self.commit(subject, {"src/b.c": "real", "results": "", **extra})

    def check(self, base="main", run=fake_run):
        return tdd.check_history(self.repo, base, run, workers=3)

    def printed(self):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            problems = self.check()
        self.assertEqual(problems, [])
        return output.getvalue()

    def assert_problem(self, *fragments, count=1):
        problems = self.check()
        self.assertEqual(len(problems), count, problems)
        for fragment in fragments:
            self.assertIn(fragment, "\n".join(problems))

    def test_red_then_green_is_accepted(self):
        self.red()
        self.green()
        self.assertEqual(self.check(), [])

    def test_fix_after_red_is_accepted(self):
        self.red()
        self.green("fix: repair b")
        self.assertEqual(self.check(), [])

    def test_feature_without_red_commit(self):
        sha = self.commit("feat: add b", {"src/b.c": "real"})
        self.assert_problem(sha, "test:")

    def test_new_test_that_passes_before_the_code(self):
        self.red("pass")
        self.green()
        self.assert_problem("must fail", count=3)

    def test_new_test_that_crashes(self):
        self.red("crash")
        self.green()
        self.assert_problem("crash", count=3)

    def test_new_test_that_is_skipped(self):
        self.red("skip")
        self.green()
        self.assert_problem("skip", count=3)

    def test_red_commit_that_does_not_build(self):
        self.red(broken="x")
        self.green(broken=None)
        self.assert_problem("does not build", "compiler says no")

    def test_red_commit_that_breaks_an_existing_test(self):
        self.commit(
            "test: specify b",
            {
                "tests/b.c": declare("new"),
                "results": results("new", "fail") + "old__edge__works fail\n",
            },
        )
        self.green()
        self.assert_problem("old__edge__works")

    def test_maintenance_of_tests_is_accepted(self):
        self.commit("test: tidy", {"tests/a.c": declare("old") + "// tidy\n"})
        self.assertEqual(self.check(), [])

    def test_maintenance_that_breaks_tests(self):
        self.commit("test: tidy", {"results": "old__edge__works fail\n"})
        self.assert_problem("old__edge__works")

    def test_maintenance_does_not_count_as_a_red_commit(self):
        self.commit("test: tidy", {"notes": "x"})
        self.green()
        self.assert_problem("adds tests")

    def test_red_commit_without_green(self):
        self.red()
        self.assert_problem("not followed by")

    def test_feature_that_edits_tests(self):
        self.red()
        self.green(**{"tests/a.c": declare("old") + "// weaker\n"})
        self.assert_problem("tests/a.c")

    def test_refactor_that_edits_tests(self):
        self.commit("refactor: tidy", {"tests/a.c": declare("old") + "// weaker\n"})
        self.assert_problem("tests/a.c")

    def test_refactor_that_breaks_tests(self):
        self.commit("refactor: tidy", {"src/a.c": "x", "results": "old__edge__works fail\n"})
        self.assert_problem("old__edge__works")

    def test_docs_that_edit_source(self):
        self.commit("docs: explain", {"src/a.c": "x"})
        self.assert_problem("src/a.c")

    def test_docs_and_ci_are_accepted(self):
        self.commit("docs: explain", {"README.md": "x"})
        self.commit("ci: check", {".github/workflows/check.yml": "x"})
        self.assertEqual(self.check(), [])

    def test_behavior_missing_a_kind(self):
        self.red(kinds=("normal", "edge"))
        self.green()
        self.assert_problem("new", "failure")

    def test_green_commit_that_still_fails(self):
        self.red()
        self.green(results="new__edge__works fail\n")
        self.assert_problem("new__edge__works")

    def test_declared_test_that_never_reports(self):
        self.red()
        self.green(results="new__edge__works missing\n")
        self.assert_problem("new__edge__works", "no result")

    def test_removed_test(self):
        self.commit("test: drop old", {"tests/a.c": "\n"})
        self.assert_problem("old", "Removes-Behavior")

    def test_removed_test_with_trailer(self):
        self.commit("test: drop old\n\nRemoves-Behavior: old", {"tests/a.c": "\n"})
        self.assertEqual(self.check(), [])

    def test_duplicate_test(self):
        self.commit("test: specify b", {"tests/b.c": declare("old")})
        self.assert_problem("declared twice")

    def test_style_that_edits_tests(self):
        self.commit("style: tidy", {"tests/a.c": declare("old") + "// weaker\n"})
        self.assert_problem("tests/a.c")

    def test_performance_and_style_may_edit_source(self):
        self.commit("perf(core)!: go faster", {"src/a.c": "x"})
        self.commit("style: tidy", {"src/a.c": "y"})
        self.assertEqual(self.check(), [])

    def test_chore_that_edits_source(self):
        self.commit("chore: tidy", {"src/a.c": "x"})
        self.assert_problem("src/a.c")

    def test_unknown_commit_type(self):
        self.commit("stuff", {"notes": "x"})
        self.assert_problem("stuff", "commit type")

    def test_added_lines_in_existing_tests_are_shown(self):
        self.commit("test: tidy", {"tests/a.c": "// early return\n" + declare("old")})
        self.assertIn("review: tests/a.c", self.printed())

    def test_new_test_files_are_not_shown(self):
        self.red()
        self.green()
        self.assertNotIn("review: tests/b.c", self.printed())

    def test_untested_source_changes_are_shown(self):
        self.commit("refactor: tidy", {"src/a.c": "x"})
        self.assertIn("review: src/a.c", self.printed())

    def test_changes_to_the_checks_are_shown(self):
        self.commit("build: tidy", {"tools/tdd.py": "y", ".clang-tidy": "x"})
        output = self.printed()
        self.assertIn("review: tools/tdd.py", output)
        self.assertIn("review: .clang-tidy", output)

    def test_maintenance_of_tests_that_edits_source(self):
        self.commit("test: tidy", {"src/a.c": "x"})
        self.assert_problem("src/a.c")

    def test_wlroots_update_may_edit_tests_and_source(self):
        self.commit("test: update wlroots", {"src/a.c": "x", "subprojects/wlroots.wrap": "x"})
        self.assertIn("review: src/a.c", self.printed())

    def test_paths_with_unusual_characters(self):
        self.commit("docs: explain", {"src/caf\u00e9 \t.c": "x"})
        self.assert_problem("src/caf")

    def test_old_commits_are_not_skipped_when_the_base_has_the_verifier(self):
        self.git("switch", "-q", "--orphan", "stale")
        self.commit("Initial commit", {"notes": "x"})
        self.git("switch", "-q", "main")
        self.git("merge", "-q", "--allow-unrelated-histories", "--no-edit", "stale")
        self.git("switch", "-q", "stale")
        self.commit("anything goes", {"src/a.c": "x"})
        self.commit("build: add the verifier", {"tools/tdd.py": "x"})
        self.assertTrue(any("anything goes" in problem for problem in self.check()))

    def test_commits_up_to_the_verifier_are_skipped(self):
        self.git("switch", "-q", "--orphan", "fresh")
        root = self.commit("Initial commit", {"notes": "x"})
        self.commit("anything goes", {"src/a.c": "x"})
        self.commit("build: add the verifier", {"tools/tdd.py": "x"})
        self.assertEqual(self.check(base=root), [])
        self.commit("anything goes", {"notes": "y"})
        self.assertEqual(len(self.check(base=root)), 1)

    def test_merge_from_base_is_accepted_inside_a_pair(self):
        self.red()
        self.git("switch", "-q", "main")
        self.commit("docs: elsewhere", {"README.md": "x"})
        self.git("switch", "-q", "work")
        self.git("merge", "-q", "--no-edit", "main")
        self.green()
        self.assertEqual(self.check(), [])

    def test_merge_with_extra_changes(self):
        self.commit("docs: here", {"notes": "x"})
        self.git("switch", "-q", "main")
        self.commit("docs: elsewhere", {"README.md": "x"})
        self.git("switch", "-q", "work")
        self.git("merge", "-q", "--no-commit", "--no-ff", "main")
        self.commit("Merge branch 'main'", {"src/sneaky.c": "x"})
        self.assert_problem("merge")

    def conflict(self, **resolution):
        """Merges a conflicting main. Extra files are changes smuggled into the merge."""
        self.commit("docs: here", {"README.md": "ours\n"})
        self.git("switch", "-q", "main")
        self.commit("docs: elsewhere", {"README.md": "theirs\n"})
        self.git("switch", "-q", "work")
        subprocess.run(
            ["git", "merge", "-q", "main"], cwd=self.repo, env=GIT_ENV, capture_output=True
        )
        self.commit("Merge branch 'main'", {"README.md": "ours\ntheirs\n", **resolution})

    def test_resolved_conflict_is_accepted_and_shown(self):
        self.conflict()
        self.assertIn("review: README.md", self.printed())

    def test_resolved_conflict_with_other_changes(self):
        self.conflict(**{"src/sneaky.c": "x"})
        self.assert_problem("src/sneaky.c")

    def test_resolved_conflict_that_breaks_tests(self):
        self.conflict(results="old__edge__works fail\n")
        self.assertTrue(self.check())

    def test_merge_that_brings_in_a_duplicate_test(self):
        self.red()
        self.green()
        self.git("switch", "-q", "main")
        self.commit("test: elsewhere", {"tests/c.c": declare("new")})
        self.git("switch", "-q", "work")
        self.git("merge", "-q", "--no-edit", "main")
        self.assert_problem("declared twice")

    def test_merge_from_another_branch(self):
        self.git("switch", "-q", "-c", "side")
        self.commit("sneaky", {"src/sneaky.c": "x"})
        self.git("switch", "-q", "work")
        self.commit("docs: here", {"notes": "x"})
        self.git("merge", "-q", "--no-edit", "side")
        self.assert_problem("merge")

    def test_commits_run_at_the_same_time_in_trees_of_their_own(self):
        self.red()
        self.green()
        self.commit("docs: explain b", {"docs/b.md": "b"})
        everyone = threading.Barrier(3, timeout=20)
        seen = set()

        def run(tree):
            everyone.wait()  # raises if the others don't come
            seen.add(tree)
            return fake_run(tree)

        self.assertEqual(self.check(run=run), [])
        self.assertEqual(len(seen), 3)

    def test_every_commit_runs_once_even_with_few_workers(self):
        self.red()
        self.green()
        for number in range(5):
            self.commit(f"docs: explain b, part {number}", {"docs/b.md": str(number)})
        heads = []

        def run(tree):
            heads.append((tree / ".git").exists() and tdd._lines(tree, "rev-parse", "HEAD")[0])
            return fake_run(tree)

        self.assertEqual(self.check(run=run), [])
        self.assertEqual(sorted(heads), sorted(self.git("rev-list", "main..HEAD").splitlines()))

    def test_a_problem_belongs_to_its_commit(self):
        self.red()
        self.green()
        self.commit("docs: explain b", {"docs/b.md": "b"})
        sha = self.commit("refactor: break b", {"src/b.c": "wrong", "broken": "yes"})
        self.commit("refactor: repair b", {"src/b.c": "real", "broken": None})
        self.assert_problem(sha, "does not build")

    def test_worktree_is_removed_even_when_the_run_raises(self):
        self.red()

        def explode(_tree):
            raise KeyboardInterrupt

        with self.assertRaises(KeyboardInterrupt):
            tdd.check_history(self.repo, "main", explode)
        self.assertEqual(len(self.git("worktree", "list").splitlines()), 1)


class ParseTapTest(unittest.TestCase):
    def test_every_outcome(self):
        text = """TAP version 14
1..4
ok 1 - a__normal__x
not ok 2 - a__edge__x
  ---
  message: |-
    1 != 2
  ...
not ok 3 - a__failure__x
  ---
  message: 'Test failed with exception: Segmentation fault(11)'
  ...
ok 4 - b__edge__x # SKIP
# not ok - cases
"""
        self.assertEqual(
            tdd.parse_tap(text),
            {
                "a__normal__x": "pass",
                "a__edge__x": "fail",
                "a__failure__x": "crash",
                "b__edge__x": "skip",
            },
        )

    def test_empty_output(self):
        self.assertEqual(tdd.parse_tap(""), {})


if __name__ == "__main__":
    unittest.main()
