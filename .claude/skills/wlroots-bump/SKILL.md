---
name: wlroots-bump
description: Use when updating the pinned wlroots commit, or when a wlroots API change broke the build
---

# Update wlroots

1. Start from a clean branch where `tools/dev check` passes.
2. Note the old `revision` in `subprojects/wlroots.wrap`.
3. Run `tools/dev bump-wlroots`. It moves the pin and runs `check`. It doesn't commit.
4. Read what changed upstream, even if `check` passed. Look for removed functions,
   new asserts and changed lifetimes:
   `https://gitlab.freedesktop.org/wlroots/wlroots/-/compare/<old>...<new>`

| Result | Commit |
|---|---|
| Passes unchanged | `build: update wlroots to <short sha>` |
| Needs changes in `src/` | `refactor: update wlroots to <short sha>`, with the pin and the changes together so that it builds |
| Needs changes in `tests/` too | `test: update wlroots to <short sha>`, with everything it takes to build and pass |
| Changes what users see | A normal red and green pair after the bump |

In the message, name the upstream changes that affected us. Keep a bump in its own
pull request.

If the memory sanitizer build says that a library is too old, raise that library's
version in `subprojects/<name>.wrap`, in a `build:` commit before the bump.

If one of our patches no longer fits, look at what changed there upstream. Remove the patch
from `subprojects/wlroots.wrap` and `subprojects/packagefiles/wlroots/` if that fixed the
mistake: its test tells. Otherwise, write it again for the new code, in the same commit as
the pin.

If wlroots itself doesn't build with its own `-Werror`, don't turn that off. Pin the
newest commit that builds, and tell the user.
