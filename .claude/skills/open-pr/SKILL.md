---
name: open-pr
description: Use when starting work that will become a pull request, when a draft is finished, or when the user wants work pushed or submitted
---

# Open a pull request

Every pull request starts as a draft and becomes ready when all of its work is done.

## At the first commit: open the draft

1. Push the branch and run `gh pr create --draft`. The title follows Conventional
   Commits, because it becomes the merge commit's message.
2. In the description, list what the pull request will contain, as checkboxes. Tick them
   as you go. CI may fail while tests are red.

## When everything is done: mark it ready

1. Run `git fetch origin`. If `git merge-tree --write-tree HEAD origin/main` reports a
   conflict, run `git merge origin/main`. Otherwise leave the branch as it is: the merge
   queue tests it together with the newest `main`.
2. Run `tools/dev check`. Everything must pass.
3. Run `git log --format='%h %G? %s' origin/main..HEAD`. No line may show `N`, which
   means unsigned. If signing fails, tell the user. Never work around it.
4. Read `git diff origin/main...HEAD` as a reviewer would. Look for leftover debug
   code, private details, and docs that no longer match.
5. Tick the box in `TODO.md`, if the task has one. Fill in the template. Under "Not
   verified", be honest: real displays and GPU rendering are usually not tested.
6. Push, and wait for CI. If it fails, fix the cause and push again.
7. Run `gh pr ready` and `gh pr merge --auto` without asking. Check that both worked:
   `gh pr view --json isDraft,autoMergeRequest,mergeStateStatus`. Right after the first,
   the second can fail; then run it again.
8. If the queue removes it, its checks failed together with the newest `main`. Merge
   `main` into the branch, fix the cause, and go on with step 2.

**Nobody has to approve, so ready means merged as soon as CI passes twice:** for the
branch, and in the queue. If something from
the list is missing, it stays a draft: finish it, or tell the user what blocks it. Do
this only for your own pull requests, and never merge past a failing check.

Never rebase commits that are already pushed: it replaces them, and it takes a force
push. Resolve conflicts in the merge commit and change nothing else in it:
`tools/dev tdd` compares it with an automatic merge.
