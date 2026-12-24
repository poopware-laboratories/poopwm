# Working on PoopWM

PoopWM is a wlroots-based Wayland compositor in strict C11. This file is the
source of truth for how to work here, for agents and people alike.

## Commands

Use `tools/dev` for everything. Don't call Meson or Ninja directly.

| Command | Does |
|---|---|
| `tools/dev build` | Debug build in `build/debug` |
| `tools/dev test` | Build, then run all tests |
| `tools/dev sanitize [name...]` | Run tests under `address`, `undefined`, `thread`, `memory`; all by default |
| `tools/dev lint` | clang-format, clang-tidy and project rules |
| `tools/dev tdd` | Replay this branch's commits to verify the TDD rules |
| `tools/dev check` | All of the above except `build`. **Required before a pull request** |
| `tools/dev release` | ThinLTO, PGO and BOLT build in `build/release` |
| `tools/dev bump-wlroots` | Pin the latest wlroots commit, then run `check` |

To fix formatting: `clang-format -i <files>`.

## Layout

| Path | Holds |
|---|---|
| `src/core/`, `include/poopwm/core/` | Pure logic. Never includes Wayland, wlroots or platform headers |
| `src/platform/`, `include/poopwm/platform/` | Everything that touches Wayland or wlroots |
| `src/main.c` | The program |
| `tests/unit/`, `tests/headless/` | Tests without and with a running compositor |
| `tools/` | `dev` and its helpers |
| `subprojects/` | Pinned wlroots and mimalloc |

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
| `test:` | | Fail only in its new tests. Without new tests it is maintenance, and everything passes |
| `feat:` `fix:` | `tests/` | Directly follow a `test:` commit that adds tests |
| `refactor:` | `tests/` | Keep everything passing |
| `docs:` `build:` `ci:` | `src/`, `include/`, `tests/` | Keep everything passing |

## Rules

- Strict C11. All of C11 is fine; GNU extensions are not. POSIX 2008 is available.
- Never silence a warning, skip a test or weaken an assertion to get green. If a
  clang-tidy finding is wrong, write `NOLINTNEXTLINE(check-name): reason`.
- Names start with `poop_` or `POOP_`. Not `pw_`: that is PipeWire's.
- Check every allocation. mimalloc is fast, but it does not prevent memory errors.
- The wlroots API is unstable. Read the pinned source in `subprojects/wlroots`;
  don't rely on memory or on documentation for a release.
- Never run PoopWM on the user's TTY. Use `WLR_BACKENDS=headless`.
- Report what happened, including failures. Don't claim a result you didn't see.

## Git

- Work on a branch. `main` only accepts pull requests that pass `check`.
- Sign every commit and tag. Never use `--no-gpg-sign` or `--no-verify`.
- Update a branch by merging `main` into it.
- Open pull requests, but never merge one or enable auto-merge unless told to.

## Done means

`tools/dev check` passes, the docs match the change, and the pull request says
what was verified and what was not.
