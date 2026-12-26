# Working on PoopWM

PoopWM is a wlroots-based Wayland compositor in strict C11. This file is the
source of truth for how to work here, for agents and people alike.

## Commands

Use `tools/dev` for everything. Don't call Meson or Ninja directly. The `Makefile` only has
short names for people, and passes them on.

| Command | Does |
|---|---|
| `tools/dev build` | Debug build in `build/debug` |
| `tools/dev run` | Build, then run a session in a window. **With `WLR_BACKENDS=headless`, unless the user asks** |
| `tools/dev test` | Build, then run all tests. `--no-dbus` leaves D-Bus support out |
| `tools/dev sanitize [name...]` | Run tests under `address`, `undefined`, `thread`, `memory`; all by default |
| `tools/dev commits` | Check commit messages against Conventional Commits, and for a description |
| `tools/dev lint` | Check C (clang-format, clang-tidy, project rules), Python (Ruff), Meson, shell (ShellCheck, shfmt) and workflows (actionlint) |
| `tools/dev format` | Fix the format of all of those except workflows |
| `tools/dev tdd` | Replay this branch's commits to verify the TDD rules |
| `tools/dev check` | `commits`, `lint`, `test`, `sanitize` and `tdd`. **Required before a pull request** |
| `tools/dev release` | ThinLTO, PGO and BOLT build in `build/release` |
| `tools/dev install`, `uninstall` | What `make install` and `make uninstall` run. **Only with `--destdir`, unless the user asks** |
| `tools/dev clean` | Remove what was built. `--downloads` also removes the subprojects, except those with work that a download would not bring back |
| `tools/dev bump-wlroots` | Pin the latest wlroots commit, then run `check` |

## Layout

| Path | Holds |
|---|---|
| `src/core/`, `include/poopwm/core/` | Pure logic. Never includes Wayland, wlroots or platform headers |
| `src/platform/`, `include/poopwm/platform/` | Everything that touches Wayland or wlroots |
| `src/x11/`, `include/poopwm/x11/` | Everything that speaks X11, for `poopwm-x11` alone |
| `src/main.c`, `src/session.c`, `src/x11.c` | The programs `poopwm`, `poopwm-session` and `poopwm-x11` |
| `tests/unit/`, `tests/headless/` | Tests without and with a running compositor |
| `protocols/` | Wayland protocols of our own |
| `data/` | What gets installed besides the programs |
| `tools/` | `dev` and its helpers |
| `subprojects/` | Pinned wlroots and mimalloc, and libraries for the memory sanitizer |

Put logic in `core` whenever it can be expressed without a wlroots type. See
[docs/architecture.md](docs/architecture.md).

## TDD, 3:1

Every behavior has at least one `normal`, one `edge` and one `failure` test.

1. **Red.** Commit the tests with stubs, as `test: ...`. It must build, and every
   new test must fail on an assertion, not crash or be skipped.
2. **Green.** Commit the implementation right after, as `feat:` or `fix:`,
   without touching `tests/`. Everything passes.

`tools/dev tdd` replays the commits to check this. See
[docs/testing.md](docs/testing.md).

| Commit type | May not touch | Must |
|---|---|---|
| `test:` | | Fail only in its new tests |
| `test:` without new tests | `src/`, `include/`, unless it updates the wlroots pin | Keep everything passing |
| `feat:` `fix:` | `tests/` | Directly follow a `test:` commit that adds tests |
| `refactor:` `perf:` `style:` | `tests/` | Keep everything passing |
| `docs:` `build:` `ci:` `chore:` | `src/`, `include/`, `tests/` | Keep everything passing |

## C style

LLVM style, enforced by `tools/dev lint`, with these points settled for us:

- Indent with tabs only. No line starts with a space, and nothing is aligned with
  spaces. A tab counts as 4 columns towards the limit of 80.
- Comments use `//`. Block comments would indent with a space.
- No braces around a single statement. `else` never follows a `return`.
- Includes: own header, local, project, libraries, system.
- Names are `snake_case`, as in wlroots, not LLVM's `CamelCase`.

## Rules

- Strict C11. All of C11 is fine; GNU extensions are not. POSIX 2008 is available.
- Works on glibc and musl. CI runs the tests on both, so use no libc-specific API.
- Never silence a warning, skip a test or weaken an assertion to get green. If a
  clang-tidy finding is wrong, write `NOLINTNEXTLINE(check-name): reason`.
- Names start with `poop_` or `POOP_`. Not `pw_`: that is PipeWire's.
- Give every number and pointer a value where it is declared. Leave a struct or buffer
  empty if the next call fills it: a needless zero hides mistakes from the memory
  sanitizer. Release builds zero them.
- Check every allocation. mimalloc is fast, but it does not prevent memory errors.
- The wlroots API is unstable. Read the pinned source in `subprojects/wlroots`;
  don't rely on memory or on documentation for a release. To fix a mistake in it,
  add a [patch](docs/building.md#patches).
- Never run PoopWM on the user's TTY. Use `WLR_BACKENDS=headless`.
- Report what happened, including failures. Don't claim a result you didn't see.

## Git

- Work on a branch. `main` only accepts pull requests that pass `check`.
- Follow [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/):
  `type(scope): description`, with `!` or a `BREAKING CHANGE:` footer for breaking
  changes. Pull request titles too, because they become the merge commit's message.
  To undo work, remove its behavior; there is no `revert:` type.
- Give every commit a description too: a sentence or more on what changes and why, after
  a blank line. Don't repeat the title or the diff. `tools/dev commits` checks for it.
- Versions and tags follow [SemVer 2.0](docs/decisions/0008-semantic-versioning.md),
  below 1.0 for now. Mark a commit that breaks the public API defined there with `!`.
- Sign every commit and tag. Never use `--no-gpg-sign` or `--no-verify`.
- When the work is done, as defined below, open a regular pull request and run
  `gh pr merge --auto`. Don't ask first, and don't open it earlier: nobody has to approve
  it, so it merges as soon as CI passes. Tick its box in [TODO.md](TODO.md), if it has one.
- The merge queue tests it together with the newest `main`, so don't update a branch just
  because `main` moved. Only if there is a conflict, merge `main` into the branch. Resolve
  it in the merge commit, and change nothing else there.
- Do this for your own pull requests only, and never merge past a failing check.

## Done means

`tools/dev check` passes, the docs match the change, nothing the pull request promises
is missing, and it says what was verified and what was not.
