# Installing

```sh
make install
```

Run it as yourself, not with `sudo`. It checks first that it can become root through
`sudo`, `doas` or `run0`, builds, tests the result, and becomes root only to copy the
files. You need the packages in [CONTRIBUTING.md](../CONTRIBUTING.md#set-up).

The build is tuned for the CPU it runs on and may not start on another one.

## Log in

Choose "PoopWM" on the login screen, or log in on a TTY and run `poopwm-session`. So far,
the TTY has been tried on a single computer, with an AMD GPU and one monitor, and the login
screen only in a virtual machine. So save your work before the first time.

**To try it next to your desktop,** which keeps running:

1. Run `echo $XDG_VTNR` in a terminal there. It prints the number of its TTY, such as 2.
2. Press Ctrl+Alt+F3, or another number that is free. Log in and run `poopwm-session`.
3. Ctrl+Alt+F2, with the number from step 1, shows your desktop again. In PoopWM,
   Super+Ctrl+Alt+2 does the same, for keyboards without F keys.
4. Super+Shift+E, pressed twice, logs out of PoopWM.

Autostart apps and portals stay with your desktop meanwhile, because both sessions share
one message bus. If PoopWM hangs and no shortcut works, log in over SSH, or press the power
button briefly, which shuts most systems down cleanly.

A login over SSH has no screen of its own, so PoopWM doesn't start there. With
`WLR_BACKENDS=headless poopwm-session` it does, and draws nothing.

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
| `poopwm`, `poopwm-session`, `poopwm-x11` | `/usr/local/bin` |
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

## Switch the screen off

PoopWM doesn't switch it off by itself yet. `swayidle` and `wlopm` can do that when nobody has
used the computer for a while, here for ten minutes. Start them with the session, through
`~/.config/autostart/swayidle.desktop`:

```ini
[Desktop Entry]
Type=Application
Name=Screen off when nobody is there
Exec=swayidle -w timeout 600 "wlopm --off '*'" resume "wlopm --on '*'"
```

This doesn't lock the screen. There is no lock screen for PoopWM yet.

## Share the screen

Programs that take pictures of the screen themselves, such as `grim`, `wf-recorder` or OBS,
work right away. Browsers and apps in a sandbox ask through a portal. That needs PipeWire
and `xdg-desktop-portal-wlr`, and one step more for now: all the menus with which it could
ask you for the monitor need a protocol that PoopWM doesn't have yet. So sharing fails,
unless you choose a monitor before, in `~/.config/xdg-desktop-portal-wlr/config`:

```ini
[screencast]
chooser_type=none
output_name=DP-1
```

`wayland-info` shows the names of your monitors. The file counts from the next login.

**With it, every app that asks gets this monitor without a question,** also one in a sandbox.
Delete the file when you don't need it any more.

## If it crashes

Each crash of `poopwm` leaves a text file in `~/.local/state/poopwm/crashes`, or below
`$XDG_STATE_HOME`: its version, the reason, and its last 200 messages. The newest ten stay.
Only you can read them, and PoopWM never sends them anywhere. If you attach one to a bug
report, look through it first: it names your monitors and input devices, for example.

**Core dumps** show where in the code it crashed. On most systems with systemd, the system
stores them, and only you and root can read them. The record has the command that opens
the right one. If a dump is made, it holds a copy of the memory of `poopwm`:

- The pictures of the screen and of your windows are left out, because `poopwm` tells Linux
  to skip memory that it shares with others. If that fails, it turns dumps off.
- Other things can be in it, such as titles of windows, the last keys that you typed, and
  environment variables. So don't give a dump to others. A backtrace is enough:
  `coredumpctl info`, with the number from the record.
- To have none at all, run `ulimit -c 0` before `poopwm-session` starts, for example in
  `~/.profile` if your login manager reads it.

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
