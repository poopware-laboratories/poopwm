# 8. Semantic versioning

2026-12-24, accepted

**Context.** Users and packagers need to know what an update can break. Nothing is
released yet, and there is little to promise so far.

**Decision.** Follow [SemVer 2.0](https://semver.org/spec/v2.0.0.html) for releases,
tags and whatever else carries a version.

SemVer needs a public API. Ours is what users and their scripts rely on:

- the options and exit codes of `poopwm` and `poopwm-session`, except the options that
  the session uses to start the compositor (`--socket-fd`, `--ready-fd`, `--parent-fd`,
  `--launch-fd`)
- the config file and the control socket, once they exist
- the names of installed files and services, and the environment variables we read or set

Log messages, C code and everything else can change at any time.

| Since the last release | Before 1.0 | From 1.0 on |
|---|---|---|
| A breaking change (`!` or `BREAKING CHANGE:`) | minor | major |
| A `feat:` | minor | minor |
| Only `fix:` or `perf:` | patch | patch |
| Nothing of these | no release | no release |

Between releases, `meson.build` has the next patch version with `-dev`, so that it sorts
after the last release and before any next one. Builds add the commit:
`0.1.0-dev+1a2b3c4`. Release candidates are called `-rc.1`.

**Milestones.**

- `0.1.0`: you can log in and use it. That takes the session and the compositor core.
- `0.2.0` and up: each further core, and features in between.
- `1.0.0`: all four cores are done, it has been somebody's daily desktop for a while, and
  we are ready to keep the public API stable. Not before.

**To release,** set the version in `meson.build` in a pull request. Tag its merge commit
on `main` as `v0.1.0`, signed. The next pull request sets `0.1.1-dev`. GitHub refuses to
move or delete a `v*` tag, because a released version never changes. A mistake gets a
new version.

**Consequences.** The commit types decide the number, so they have to be right. Below
1.0, any minor release may break things, and has to say what.
