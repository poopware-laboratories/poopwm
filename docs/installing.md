# Installing

```sh
make install
```

Run it as yourself, not with `sudo`. It checks first that it can become root through
`sudo`, `doas` or `run0`, builds, tests the result, and becomes root only to copy the
files. You need the packages in [CONTRIBUTING.md](../CONTRIBUTING.md#set-up).

The build is tuned for the CPU it runs on and may not start on another one.

**There are no windows and no input handling yet.** If you log in to it, you can only get
out from another TTY, with `pkill -TERM poopwm-session`.

## What goes where

| File | Place |
|---|---|
| `poopwm`, `poopwm-session` | `/usr/local/bin` |
| Which portal does what | `/usr/local/share/xdg-desktop-portal/poopwm-portals.conf` |
| Entry for the login screen | `/usr/share/wayland-sessions/poopwm.desktop` |
| List of the installed files | `/usr/local/share/poopwm/manifest` |

`make install PREFIX=/opt/poopwm` replaces `/usr/local`. The login entry stays where it
is, because login managers such as Ly look nowhere else.

## Update and remove

- **Update:** `git pull`, then `make install` again. A running session keeps the old
  version until you log out. If something fails before the end, nothing has changed.
- **Remove:** `make uninstall`, with the same `PREFIX`. It removes exactly what was
  installed.

It never replaces a file that something else has installed, such as a package.

## Packages

```sh
tools/dev install --universal --prefix /usr --destdir "$pkgdir"
```

`--universal` builds for any CPU of the architecture. This doesn't need root.
