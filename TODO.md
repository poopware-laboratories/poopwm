# TODO

What is done, what is planned and what you can take. The order is a plan, not a promise.

## Take a task

1. **Check that it is free:** look through the
   [open pull requests](https://github.com/poopware-laboratories/poopwm/pulls).
2. **Do it,** and tick its box here.
3. **Open a pull request** when it is done. If it will take you long, you can open a draft
   earlier, so that nobody else starts on it.

The line under a task names the skills it takes, what has to be done first, and the
design behind it. No design yet? Propose one in an
[issue](https://github.com/poopware-laboratories/poopwm/issues) before you write much
code. *Good first tasks* need little knowledge of the rest.

[CONTRIBUTING.md](CONTRIBUTING.md) explains the set-up and the rules. Everything people
see or operate also has to follow [ACCESSIBILITY.md](ACCESSIBILITY.md).

## 0.1.0: log in and use it

### Session

- [x] **Crash recovery:** restart the compositor, with a safe mode if it keeps failing\
  [design](docs/architecture.md#two-programs)
- [x] **Realtime priority and explicit sync,** where the system allows them\
  [design](docs/architecture.md#conventions)
- [x] **Installing:** `make install` and `make uninstall`\
  [design](docs/installing.md)
- [x] **Message bus:** use the one that runs or start one, and tell it and systemd about
  the session\
  [design](docs/architecture.md#the-message-bus)
- [x] **Priority through rtkit,** if the user's own limit forbids realtime\
  [design](docs/architecture.md#priority)
- [ ] **Notice X11 sessions:** treat one of the same user, such as i3, as another session.
  An X server that answers in `/tmp/.X11-unix` is a sign of it\
  C, X11 · [design](docs/architecture.md#the-message-bus)
- [x] **Services with systemd:** start autostart apps and portals, and stop them at logout\
  [design](docs/architecture.md#services)
- [x] **Built-in services:** the same without systemd, with restarts and nothing left
  behind\
  [design](docs/architecture.md#services)
- [ ] **`poopwm-session check`:** says what was found, what is missing and what that means\
  C · needs both kinds of services
- [ ] **Crash records:** the reason and the last messages, kept on your computer only\
  C

### Input

- [x] **Keyboard:** layouts, repeat, and several keyboards at once\
  [design](docs/architecture.md#input)
- [x] **Pointer:** mice, touchpads and cursor themes\
  [design](docs/architecture.md#input)
- [x] **Shortcuts:** a terminal and logging out. Those for windows come with them\
  [design](docs/architecture.md#input)

### Windows

- [x] **Layout tree:** split, nest, resize and move focus, as in i3. Pure logic without
  wlroots, so it can start now\
  C · [design](docs/decisions/0004-core-platform-split.md)
- [x] **Monitors:** draw on each one, at its own scale\
  C, wlroots
- [ ] **App windows:** show, tile, focus and close them, also with shortcuts that a 60 %
  keyboard has\
  C, wlroots · needs the layout tree, monitors, keyboard and pointer
- [ ] **Floating and fullscreen windows**\
  C, wlroots · needs app windows
- [ ] **Workspaces**\
  C · needs the layout tree
- [ ] **X11 apps** through Xwayland. Without systemd, the session has to end it after the
  apps: wlroots detaches it, so it becomes a child of the session\
  C, X11, wlroots · needs app windows
- [ ] **Bars, launchers and wallpapers** as programs of their own\
  C, wlroots · needs monitors · [design](docs/decisions/0006-processes-and-threads.md)

### Desktop

- [ ] **Real screens:** start from the login screen, and switch to another TTY\
  C, wlroots, a computer to test on · needs the keyboard and monitors
- [ ] **Copy and paste,** also by drag and drop\
  C, wlroots · needs app windows
- [ ] **Screenshots and screen sharing**\
  C, wlroots, portals · needs monitors · [design](docs/decisions/0007-simd.md)
- [ ] **Lock screen** that stays locked if it crashes\
  C, wlroots · needs the keyboard and monitors ·
  [design](docs/decisions/0006-processes-and-threads.md)
- [ ] **List of Wayland protocols:** what wlroots offers, and what we support so far ·
  *good first task*\
  docs, some Wayland

## 0.2.0: settings and control

### Settings

- [ ] **Config file** in [KDL 2.0](https://kdl.dev): readable, optional, and with errors that
  name the line\
  C · needs shortcuts
- [ ] **Live reload:** a mistake keeps the last settings that worked\
  C · needs the config file
- [ ] **Accessibility settings:** contrast, borders, cursor size, animations\
  C · needs the config file · [design](ACCESSIBILITY.md)

### Control

- [ ] **Control socket** for scripts in any language\
  C, protocol design · needs app windows and workspaces
- [ ] **Screen readers:** announce focus, and let their shortcuts through\
  C, D-Bus, AT-SPI · needs app windows · [design](ACCESSIBILITY.md)

### Desktop

- [ ] **App launching:** desktop entries, default apps and icon themes\
  C, XDG standards · needs app windows
- [ ] **Desktop services:** notifications, tray icons and media keys, by us or by a program
  we recommend\
  D-Bus, docs · needs the message bus

## 0.3.0: hardware

### Power

- [ ] **Suspend, lid and power button** through logind or elogind, locked before sleep\
  C, D-Bus, a laptop to test on · needs the message bus and lock screen

### Graphics

- [ ] **GPUs that come, go or fail,** and choosing between several\
  C, wlroots, two GPUs to test with · needs real screens
- [ ] **Variable refresh rate,** and tearing for games\
  C, wlroots, a monitor to test with · needs real screens
- [ ] **HDR, 10-bit color and color management**\
  C, wlroots, a monitor to test with · needs real screens
- [ ] **Video memory for the focused app** first\
  C, cgroups · needs app windows and both kinds of services

### Input

- [ ] **Touchscreens and drawing tablets**\
  C, wlroots, a device to test with · needs the pointer and app windows

## 1.0.0: ready to rely on

- [ ] Everything above has been somebody's daily desktop for a while\
  [design](docs/decisions/0008-semantic-versioning.md)
- [ ] Options, config file and control socket can stay as they are\
  [design](docs/decisions/0008-semantic-versioning.md)

## Any time

### Systems

- [x] **Linux** on x86-64 and ARM64, with glibc and musl\
  [design](docs/building.md)
- [ ] **Your distribution:** build it, run `tools/dev test` and report what breaks ·
  *good first task*\
  a distribution other than Arch, Alpine or Fedora
- [ ] **OpenRC services** · *good first task*\
  shell, OpenRC · needs the built-in services
- [ ] **dinit services** · *good first task*\
  dinit · needs the built-in services
- [ ] **runit services** · *good first task*\
  shell, runit · needs the built-in services
- [ ] **Process groups through elogind,** so that nothing survives logout\
  C, cgroups · needs the built-in services
- [ ] **FreeBSD**\
  C, FreeBSD

### Security

- [ ] **AppArmor profiles**\
  AppArmor · needs both kinds of services
- [ ] **SELinux labels**\
  SELinux, Fedora · needs both kinds of services

## Ideas: discuss first

Open an issue before you start on one of these.

- A portal backend of our own, for what the existing ones can't do
- Manual pages and shell completion
- Packages for distributions, from 0.1.0 on
- The name and version of PoopWM in fastfetch, from 0.1.0 on
- Backtraces in crash records that also work on musl
- Realtime priority on the GPU
- One render thread per monitor, if measurements show missed frames
  ([decision](docs/decisions/0006-processes-and-threads.md))

## Not planned

- **SIMD written by hand:** the compiler does it
  ([decision](docs/decisions/0007-simd.md))
- **A general service manager:** `poopwm-session` only runs what a session needs
- **Network access:** nothing leaves your computer
- **io_uring, a CPU scheduler of our own, and Capsicum for the compositor**
