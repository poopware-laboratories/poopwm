"""Tests for tools/commits.py."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import commits


class MessageProblemsTest(unittest.TestCase):
    def assert_valid(self, message):
        self.assertEqual(commits.message_problems(message), [], message)

    def assert_invalid(self, message, fragment):
        problems = commits.message_problems(message)
        self.assertEqual(len(problems), 1, (message, problems))
        self.assertIn(fragment, problems[0])

    def test_every_type(self):
        for kind in commits.TYPES:
            self.assert_valid(f"{kind}: change something")

    def test_scope_and_breaking_mark(self):
        self.assert_valid("feat(core): add layouts")
        self.assert_valid("feat!: drop the old socket name")
        self.assert_valid("refactor(core)!: rename the error type")

    def test_body_and_footers(self):
        self.assert_valid(
            "fix: keep focus on close\n\nThe next window got none.\n\n"
            "BREAKING CHANGE: focus events arrive earlier\n"
            "Refs: #12\nCo-Authored-By: A <a@example.invalid>\n"
        )
        self.assert_valid("fix: keep focus\n\nBREAKING-CHANGE: focus events arrive earlier")

    def test_malformed_headers(self):
        for header in (
            "",
            "add layouts",
            "Feat: add layouts",
            "feat add layouts",
            "feat:add layouts",
            "feat:  add layouts",
            "feat : add layouts",
            "feat: ",
            "feat(): add layouts",
            "feat(Core Stuff): add layouts",
            "feat!(core): add layouts",
            " feat: add layouts",
            "Merge pull request #1 from somewhere",
        ):
            with self.subTest(header=header):
                self.assert_invalid(header, "type(scope): description")

    def test_unknown_type(self):
        self.assert_invalid("feature: add layouts", "unknown type 'feature'")

    def test_body_without_blank_line(self):
        self.assert_invalid("feat: add layouts\nand more", "blank line")

    def test_breaking_change_in_the_wrong_case(self):
        self.assert_invalid("feat: x\n\nBreaking change: y", "BREAKING CHANGE")

    def test_kind_of(self):
        self.assertEqual(commits.kind_of("feat(core)!: x"), "feat")
        self.assertIsNone(commits.kind_of("feature: x"))
        self.assertIsNone(commits.kind_of("whatever"))


class DescriptionTest(unittest.TestCase):
    def assert_missing(self, message):
        problems = commits.commit_problems(message)
        self.assertEqual(len(problems), 1, (message, problems))
        self.assertIn("description", problems[0])

    def test_sentences_after_the_title(self):
        for message in (
            "fix: keep focus on close\n\nThe next window got none.",
            "fix: keep focus on close\n\nThe next window got none.\n\nRefs: #12\n",
            "fix: keep focus on close\n\n- The next window got none.\n- Neither did the last.",
            "fix: keep focus on close\n\nWhy: the next window\ngot none.",
        ):
            with self.subTest(message=message):
                self.assertEqual(commits.commit_problems(message), [])

    def test_title_only(self):
        self.assert_missing("fix: keep focus on close")
        self.assert_missing("fix: keep focus on close\n\n \n")

    def test_footers_are_no_description(self):
        self.assert_missing("fix: keep focus\n\nCo-Authored-By: A <a@example.invalid>\n")
        self.assert_missing("fix!: keep focus\n\nBREAKING CHANGE: events arrive earlier\nRefs #12")

    def test_the_title_again_is_no_description(self):
        self.assert_missing("fix: keep focus on close\n\nKeep focus on close.\n")

    def test_other_problems_are_still_found(self):
        problems = commits.commit_problems("keep focus on close")
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("type(scope): description", problems[0])

    def test_a_pull_request_title_needs_none(self):
        self.assertEqual(commits.message_problems("fix: keep focus on close"), [])


if __name__ == "__main__":
    unittest.main()
