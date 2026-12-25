# Contributing

## Set up

PoopWM is developed on Arch Linux. It follows wlroots' development branch, so it
needs recent versions of the Wayland libraries.

```sh
sudo pacman -S --needed - < tools/arch-packages.txt
tools/dev test
```

On Alpine Linux edge, install `tools/alpine-packages.txt` instead:
`xargs apk add < tools/alpine-packages.txt`.

`main` only accepts signed commits. To sign with an SSH key, add it to GitHub as a
**signing** key, then:

```sh
git config --global gpg.format ssh
git config --global user.signingkey ~/.ssh/id_ed25519.pub
git config --global commit.gpgsign true
git config --global tag.gpgsign true
```

To verify signatures locally, list the keys you trust as `<email> <public key>`
in a file, and point `gpg.ssh.allowedSignersFile` at it.

### Editor

Any editor with [clangd](https://clangd.llvm.org) works. Run `tools/dev build` once,
and it shows the same findings as `tools/dev lint`. The configuration is in
`.clangd`, `.clang-tidy`, `.clang-format` and `.editorconfig`.

## Make a change

Looking for something to do? [TODO.md](TODO.md) lists open tasks, and how to claim one.

1. Branch from `main`.
2. Write the tests and a stub. Run `tools/dev test` and watch them fail. Commit
   as `test: specify <behavior>`.
3. Implement it without touching the tests. Commit as `feat: ...` or `fix: ...`.
4. Run `tools/dev check`.

[AGENTS.md](AGENTS.md) has the full rules, and
[docs/testing.md](docs/testing.md) has an example.

## Open a pull request

- Open it as a draft as soon as you have a first commit, so that others see what you are
  working on. CI may fail until you are done.
- When everything in it is done and `tools/dev check` passes, mark it ready for review.
- If it needs a pull request that isn't merged yet, choose that branch as the base, and
  [stack](https://docs.github.com/en/pull-requests/get-started/about-stacked-prs) them.
- Titles follow [Conventional Commits](https://www.conventionalcommits.org/en/v1.0.0/),
  such as `feat(core): add tiling layouts`. The title becomes the merge commit.
- CI runs the same checks as `tools/dev check`, one job for each.
- Pull requests are merged with a merge commit. Squashing would erase the
  test-first history, and GitHub cannot sign commits it rebases.
- If `main` moves on, you don't have to do anything: a merge queue tests your pull
  request together with the newest `main`. If GitHub shows a conflict, choose "Update
  with merge commit", not rebase.

AI-assisted contributions are welcome under the same rules. You are responsible
for what you submit.

Report security problems [privately](SECURITY.md), not in an issue.
