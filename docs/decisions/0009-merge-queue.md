# 9. A merge queue

2026-12-24, accepted

**Context.** `main` only took branches that contained its newest commits. Several pull
requests are open at the same time, so each merge meant updating all others and running
their checks again.

**Decision.** Pull requests enter GitHub's merge queue. It merges each one into the
newest `main` on a temporary branch, runs `check` there, and moves `main` to that commit
if it passes.

**Consequences.** `main` still only gets what was tested exactly as it is merged, and
nobody updates branches by hand. Every pull request runs CI twice: for the branch, and in
the queue. The queue uses merge commits, as [decided](0005-merge-commits-only.md).
