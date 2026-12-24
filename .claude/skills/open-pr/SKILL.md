---
name: open-pr
description: Use when work on a branch is finished and the user wants it pushed, submitted or turned into a pull request
---

# Open a pull request

1. Run `git fetch origin`. If `main` moved, merge it: `git merge origin/main`. Don't
   rebase commits that are already pushed.
2. Run `tools/dev check`. Everything must pass. Don't open a pull request to "let CI
   find out".
3. Run `git log --format='%h %G? %s' origin/main..HEAD`. No line may show `N`, which
   means unsigned. If signing fails, tell the user. Never work around it.
4. Read `git diff origin/main...HEAD` as a reviewer would. Look for leftover debug
   code, private details, and docs that no longer match.
5. Push the branch and run `gh pr create`. The title follows Conventional Commits,
   because it becomes the merge commit's message. Fill in the template. Under "Not verified",
   be honest: real displays and GPU rendering are usually not tested.
6. Wait for CI. If it fails, fix the cause and push again.

Then stop. **Don't merge, and don't enable auto-merge**, unless the user told you to
for this pull request. No approval is required, so auto-merge is a merge.

If GitHub says the branch is out of date, merge `main` into it. The rebase option
creates unsigned commits, which `main` rejects. Resolve conflicts in the merge commit
and change nothing else in it: `tools/dev tdd` compares it with an automatic merge.
