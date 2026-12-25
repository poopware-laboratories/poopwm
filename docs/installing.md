# Installing

```sh
make install
```

Run it as yourself, not with `sudo`. It checks first that it can become root through
`sudo`, `doas` or `run0`, builds, tests the result, and becomes root only to copy the
files. You need the packages in [CONTRIBUTING.md](../CONTRIBUTING.md#set-up).

The build is tuned for the CPU it runs on and may not start on another one.

**You can't log in to it yet.** PoopWM can't switch to another TTY, so it refuses to start
on a real screen, and the login manager shows its login screen again at once. Its log has
the reason. To try an installed session, log in to a TTY and run
`WLR_BACKENDS=headless poopwm-session`. It draws nothing, and Ctrl+C ends it.

## Check your system

```sh
poopwm-session check
```

It says what a session finds on your system, what is missing and what that means:

```
ok     Message bus        D-Bus is running
note   Terminal           poopterm is not installed, so Super+Return does nothing
error  Compositor         poopwm is missing or can't be run; 'make install' adds it
```

A `note` costs you something, but a session starts all the same. Only an `error` prevents
one, and then the exit status is 1. The command starts and changes nothing, so you can run
it at any time. It describes the place where you run it: in a terminal of your desktop,
it notes that desktop as another session.

## What goes where

| File | Place |
|---|---|
| `poopwm`, `poopwm-session` | `/usr/local/bin` |
| Units that start and stop autostart apps | `/usr/local/lib/systemd/user/poopwm-session*.target` |
| Which portal does what | `/usr/local/share/xdg-desktop-portal/poopwm-portals.conf` |
| Entry for the login screen | `/usr/share/wayland-sessions/poopwm.desktop` |
| List of the installed files | `/usr/local/share/poopwm/manifest` |

`make install PREFIX=/opt/poopwm` replaces `/usr/local`. The login entry stays where it
is, because login managers such as Ly look nowhere else.

systemd doesn't look for units below such a prefix. Show it where they are, once:

```sh
systemctl --user link /opt/poopwm/lib/systemd/user/poopwm-session*.target
```

## Update and remove

- **Update:** `git pull`, then `make install` again. Do it outside a PoopWM session, or log
  out soon: a running session goes on, but would start the new `poopwm` after a crash.
- **If it fails** while building or copying, the old version stays as it was. If it is
  killed while swapping the files, run `make install` or `make uninstall` again.
- **Remove:** `make uninstall`, with the same `PREFIX`. It removes exactly what was
  installed.

It never replaces a file that something else has installed, such as a package.

## Packages

```sh
tools/dev install --universal --prefix /usr --destdir "$pkgdir"
rm "$pkgdir/usr/share/poopwm/manifest"
```

`--universal` builds for any CPU of the architecture. This doesn't need root. Leave the
manifest out, because `make install` takes the files listed in it for its own.
