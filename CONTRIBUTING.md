# Contributing

## Set up

PoopWM is developed on Arch Linux. It follows wlroots' development branch, so it
needs recent versions of the Wayland libraries.

```sh
sudo pacman -S --needed git python clang lld llvm compiler-rt llvm-bolt meson ninja \
  pkgconf cmocka glslang hwdata lcms2 libdisplay-info libdrm libglvnd libinput \
  libliftoff libxcb libxkbcommon mesa pixman seatd systemd-libs vulkan-headers \
  vulkan-icd-loader wayland wayland-protocols xcb-util-errors xcb-util-renderutil \
  xcb-util-wm xorg-xwayland
tools/dev test
```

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

## Make a change

1. Branch from `main`.
2. Write the tests and a stub. Run `tools/dev test` and watch them fail. Commit
   as `test: specify <behavior>`.
3. Implement it without touching the tests. Commit as `feat: ...` or `fix: ...`.
4. Run `tools/dev check`.

[AGENTS.md](AGENTS.md) has the full rules, and
[docs/testing.md](docs/testing.md) has an example.

## Open a pull request

- CI runs the same checks as `tools/dev check`, one job for each.
- Pull requests are merged with a merge commit. Squashing would erase the
  test-first history, and GitHub cannot sign commits it rebases.
- If `main` moves on, choose "Update with merge commit", not rebase.

AI-assisted contributions are welcome under the same rules. You are responsible
for what you submit.

Report security problems [privately](SECURITY.md), not in an issue.
