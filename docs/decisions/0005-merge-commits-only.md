# 5. Merge commits only

2026-12-24, accepted

**Context.** `tools/dev tdd` relies on separate red and green commits, and every
commit on `main` must be signed.

**Decision.** Allow only merge commits. No squashing or rebasing on GitHub.

**Consequences.** The test-first history survives, and each commit keeps its
author's signature. Squashing would erase the first, and GitHub's rebase the
second. History is not linear; `git log --first-parent` shows one line per pull
request.
