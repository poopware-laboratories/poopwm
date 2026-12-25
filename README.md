# PoopWM

A Wayland compositor in strict C11, built on the development branch of
[wlroots](https://gitlab.freedesktop.org/wlroots/wlroots).

**Status: not usable yet.** It starts, draws an empty screen on every monitor,
accepts Wayland clients, restarts after a crash and shuts down cleanly. It does
not show windows or handle input. The first release, 0.1.0, will be the first
that you can log in to and use. See
[versions](docs/decisions/0008-semantic-versioning.md).

## Try it

You need the packages listed in [CONTRIBUTING.md](CONTRIBUTING.md#set-up).

```sh
tools/dev build
WLR_BACKENDS=headless build/debug/src/poopwm
```

To see it recover from crashes, run it in a session:

```sh
WLR_BACKENDS=headless build/debug/src/poopwm-session --compositor build/debug/src/poopwm
```

It prints the socket name for clients and runs until Ctrl+C. Without
`WLR_BACKENDS` it connects to your current Wayland or X11 session. It refuses to
start on a bare TTY, because without input handling you could not get out.

## Install

`make install` builds an optimized version for your CPU and adds PoopWM to the login
screen. See [installing](docs/installing.md). Choosing it there does nothing useful yet:
without input handling it refuses to start on a real screen.

## Documentation

- [TODO](TODO.md): what is planned, and what you can take
- [Contributing](CONTRIBUTING.md): set-up, workflow and pull requests
- [Installing](docs/installing.md)
- [Architecture](docs/architecture.md), [building](docs/building.md) and
  [testing](docs/testing.md)
- [Decisions](docs/decisions/): why things are the way they are
- [Security](SECURITY.md) and [accessibility](ACCESSIBILITY.md)
- [AGENTS.md](AGENTS.md): rules for AI agents, and a good summary for people

## License

[AGPL-3.0](LICENSE)
