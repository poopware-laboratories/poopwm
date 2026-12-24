---
name: tdd-cycle
description: Use when adding, changing, fixing or removing any behavior in src/ or include/, before writing the implementation
---

# TDD cycle

The rules are in AGENTS.md under "TDD, 3:1". This is how to follow them without
having to rewrite commits.

## Red

1. Name the behavior in one or two words, such as `focus_next`. For a bug, use the
   existing behavior and add the test that would have caught it.
2. Declare the header and write a stub that compiles and returns a wrong answer.
3. Write `normal`, `edge` and `failure` tests. Before each one, name the mistake in
   the implementation that would make it fail. If you can't, pick another test.
4. Run `tools/dev test`. In `build/debug/meson-logs/testlog.txt`, every new test
   must say `not ok` with an assertion message.
5. Run `tools/dev lint` **now**. After this commit, a `feat:` commit can't touch
   `tests/`.
6. Commit as `test: specify <behavior>`, with a description of why it is needed.

| Problem | Fix |
|---|---|
| A new test passes | It can't tell the stub from working code. Assert both outcomes, or check a result the stub gets wrong |
| `Test failed with exception` | It crashed. Assert that the pointer or status is right before using it |
| `unused function` | Add the test to the `cases` array in `main` |

## Green

1. Write the least code that passes. Don't touch `tests/`.
2. Run `tools/dev test` and `tools/dev lint`.
3. Commit as `feat: ...` or `fix: ...` with a description, directly after the red commit.
4. Run `tools/dev check`.

If a test turns out to be wrong, stop. Undo the implementation, fix the test and
amend the red commit if it isn't pushed yet. Never bend the code to a wrong test, or
the test to the code.
