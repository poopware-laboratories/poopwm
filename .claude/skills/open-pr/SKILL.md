---
name: open-pr
description: Use when a piece of work is finished, or when the user wants work pushed, submitted or merged
---

# Open a pull request

Open it once, when everything in it is done. GitHub does the rest.

1. Run `tools/dev check`. Everything must pass. Fix the history now: once a commit is
   pushed, it stays.
2. Run `git log --format='%h %G? %s' origin/main..HEAD`. No line may show `N`, which
   means unsigned. If signing fails, tell the user. Never work around it.
3. Read `git diff origin/main...HEAD` as a reviewer would. Look for leftover debug
   code, private details, and docs that no longer match.
4. Tick the box in `TODO.md`, if the task has one.
5. Push and run `gh pr create`. The title follows Conventional Commits, because it becomes
   the merge commit's message. Fill in the template. Under "Not verified", be honest: real
   displays and GPU rendering are usually not tested.
6. Run `gh pr merge --auto`. Don't ask first.

It then merges by itself: CI checks the branch, and the merge queue checks it once more
together with the newest `main`.

| If | Then |
|---|---|
| CI fails | Fix the cause in a new commit and push. Auto-merge stays on |
| GitHub shows a conflict | Run `git merge origin/main`, resolve it and push. Change nothing else in the merge commit: `tools/dev tdd` compares it with an automatic merge |
| The queue removes it | It fails together with the newest `main`. Merge `main`, fix the cause, push, and run `gh pr merge --auto` again |

Never rebase or replace pushed commits, never merge past a failing check, and leave pull
requests of others to the maintainer.
