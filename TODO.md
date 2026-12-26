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
- [x] **Notice X11 sessions:** treat one of the same user, such as i3, as another session\
  [design](docs/architecture.md#the-message-bus)
- [x] **Services with systemd:** start autostart apps and portals, and stop them at logout\
  [design](docs/architecture.md#services)
- [x] **Built-in services:** the same without systemd, with restarts and nothing left
  behind\
  [design](docs/architecture.md#services)
- [x] **`poopwm-session check`:** says what was found, what is missing and what that means\
  [design](docs/installing.md#check-your-system)
- [x] **Crash records:** the reason and the last messages, kept on your computer only\
  [design](docs/installing.md#if-it-crashes)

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
- [x] **App windows:** show, tile, focus and close them, also with shortcuts that a 60 %
  keyboard has\
  [design](docs/architecture.md#windows)
- [x] **Floating windows:** dialogs and windows with a fixed size float over the others, and
  a shortcut lets any window do so\
  [design](docs/architecture.md#floating-windows)
- [x] **Move and resize floating windows with the mouse,** also if the app asks for it\
  [design](docs/architecture.md#floating-windows)
- [x] **Move tiles with the mouse:** near a side of another one, it opens there. In the
  middle, both trade places. An area shows that before the button is released. The right
  button moves the border between two\
  [design](docs/architecture.md#layout)
- [x] **Fullscreen windows:** an app can ask for it, and a shortcut does it for any window\
  [design](docs/architecture.md#fullscreen-windows)
- [ ] **Fullscreen on a chosen monitor:** an app can name one, such as mpv with
  `--fs-screen`. Until then, it covers the one that it is on\
  C, wlroots
- [x] **Workspaces:** nine on each monitor, with a shortcut for each\
  [design](docs/architecture.md#workspaces)
- [ ] **Open where the app was started:** a window that takes long to open appears on the
  workspace that is shown by then\
  C, wlroots · needs workspaces
- [ ] **X11 apps** through Xwayland. Without systemd, the session has to end it after the
  apps: wlroots detaches it, so it becomes a child of the session\
  C, X11, wlroots · needs app windows
- [ ] **Bars, launchers and wallpapers** as programs of their own\
  C, wlroots · needs monitors · [design](docs/decisions/0006-processes-and-threads.md)

### Desktop

- [x] **Real screens:** start from the login screen, and switch to another TTY\
  [design](docs/architecture.md#the-tty)
- [ ] **Windows return to their monitor** after a switch of the TTY, sleep or a loose cable. With
  one monitor they do. With several, they all end up on one, because wlroots takes the monitors
  away one after the other\
  C, wlroots, two monitors to test with · needs real screens
- [x] **Copy and paste,** also by drag and drop\
  [design](docs/architecture.md#copy-and-paste)
- [ ] **Screenshots and screen sharing**\
  C, wlroots, portals · needs `wlr-layer-shell-unstable-v1` ·
  [design](docs/decisions/0007-simd.md)\
  [Programs can do it](docs/architecture.md#screenshots-and-screen-sharing). Missing: a
  portal that asks which monitor to share, and a shortcut for a screenshot
- [ ] **Lock screen** that stays locked if it crashes\
  C, wlroots · needs the keyboard and monitors ·
  [design](docs/decisions/0006-processes-and-threads.md)
- [x] **List of Wayland protocols:** what wlroots offers, and what we support so far\
  [list](#wayland-protocols)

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
- [ ] **Variable refresh rate** while a window is fullscreen. The
  [code](docs/architecture.md#monitors) is there, but nobody has tried it on a monitor yet\
  C, wlroots, a monitor to test with · needs real screens
- [ ] **Tearing** for games that ask for it. The [code](docs/architecture.md#monitors) is there, but
  nobody has tried it on a monitor yet\
  C, wlroots, a monitor to test with · needs real screens
- [ ] **10-bit color,** where the monitor can show it. The
  [code](docs/architecture.md#monitors) is there, but nobody has tried it on a monitor yet\
  C, wlroots, a monitor to test with · needs real screens
- [ ] **HDR on the monitor.** Colors are [converted](docs/architecture.md#colors) already, but every
  monitor is taken for sRGB\
  C, wlroots, a monitor to test with · needs real screens

### Input

- [ ] **Touchscreens and drawing tablets**\
  C, wlroots, a device to test with · needs the pointer and app windows

## 1.0.0: ready to rely on

- [ ] Everything above has been somebody's daily desktop for a while\
  [design](docs/decisions/0008-semantic-versioning.md)
- [ ] Options, config file and control socket can stay as they are\
  [design](docs/decisions/0008-semantic-versioning.md)

## Features of our own

What should make PoopWM more than another tiling compositor: useful things that we have not
found in others, or only in part. They come one by one after real screens, in whichever
release is next.

### Windows and workspaces

- [ ] **Undo:** Super+Z takes back what was done to windows, step by step: moved, resized,
  floated or sent away\
  C · needs workspaces
- [ ] **Peek:** hold Super and a digit to look at a workspace, and let go to be back. A short
  press switches, as now\
  C · needs workspaces
- [ ] **Keys you can see:** hold Super for a moment, and each window shows the key that leads
  to it, and each digit what is on its workspace\
  C, wlroots, drawing text · needs workspaces
- [ ] **Watch a window:** mark one, and PoopWM tells when it goes quiet or starts to change,
  such as a long build. A cursor that blinks doesn't count\
  C, wlroots · needs a design
- [ ] **Macros:** record actions on windows under a letter, and play them again, as in Vim\
  C · needs a design
- [ ] **At home with poopterm:** at least 80 columns where there is room, and a new terminal in
  the same folder. An app started from a terminal takes its place, and gives it back\
  C, protocol design · needs a design
- [ ] **Panic key:** blurs all windows and turns the sound off, without locking. The same key
  ends it\
  C, wlroots, PipeWire · needs a design

### Look inside

- [ ] **Window inspector:** the processes, CPU, memory, frames per second, sandbox and
  protocols behind a window. From there, limit, pause, end or restart it, or attach a
  debugger\
  C, cgroups · needs a design
- [ ] **Latency meter:** the time from a key press to the new picture, for each app, with the
  median and the worst 1 %\
  C, wlroots · needs real screens
- [ ] **Live protocol trace:** the Wayland messages of one running app, without restarting it\
  C, Wayland · needs the control socket

### Automate

- [ ] **Changes that happen together or not at all:** a script sends several at once. It can
  also ask where each window would end up, and nothing moves\
  C, protocol design · needs the control socket
- [ ] **Pipe a window:** hand its picture, or the text of a terminal, to any command\
  C, wlroots · needs a design
- [ ] **Projects as files:** a text file says which apps a workspace has, and where. One command
  opens all of it, and another one writes the file from what is open\
  C · needs the config file and the control socket

### Resources

- [ ] **Workspaces with an environment of their own:** a folder, variables and a network, such as
  a VPN or none at all, for every app that is opened there\
  C, network namespaces · needs a design
- [ ] **CPU and video memory for the focused app first,** so that a build elsewhere does not slow
  down typing\
  C, cgroups · needs app windows and both kinds of services
- [ ] **Frame limit** for windows without the focus, to save power\
  C, wlroots · needs real screens

## Wayland protocols

What apps can ask PoopWM for: every protocol of Wayland itself, of
[wayland-protocols](https://gitlab.freedesktop.org/wayland/wayland-protocols) and of
wlroots, as of December 2026. An app finds out by itself which ones there are, so each can
be added on its own. Tick one when it works and has tests, not when it is only announced.

wlroots implements them unless it says otherwise here, and we connect them to our windows
and devices. All of it takes C and wlroots.

### Already there

- [x] `wl_seat`: keyboards and pointers
- [x] `wl_output`: monitors
- [x] `linux-drm-syncobj-v1`: explicit sync, where the GPU driver supports it
- [x] `wl_compositor` and `wl_subcompositor`: surfaces, which everything else builds on
- [x] `wl_shm`: pictures in shared memory
- [x] `xdg-shell`: windows and menus
- [x] `xdg-decoration-unstable-v1` and `kde-server-decoration`: who draws the title bar
- [x] `wl_data_device_manager`: copy and paste, drag and drop
- [x] `primary-selection-unstable-v1`: paste with the middle button
- [x] `cursor-shape-v1`: cursors from our theme
- [x] `fractional-scale-v1` and `viewporter`: sharp windows at any scale
- [x] `presentation-time`: when a frame was visible, for smooth video
- [x] `single-pixel-buffer-v1`: areas of one color
- [x] `alpha-modifier-v1`: transparency
- [x] `color-management-v1`: [color spaces](docs/architecture.md#colors), such as the wide one of
  HDR videos. wlroots can't read ICC profiles yet
- [x] `color-representation-v1`: how a video [stores its colors](docs/architecture.md#colors)
- [x] `xdg-output-unstable-v1`: position and size of monitors
- [x] `wl_fixes`: small additions to Wayland itself
- [x] `xdg-activation-v1`: an app asks for the focus, for example after a click on a link
- [x] `xdg-foreign-unstable-v1` and `-v2`: a dialog that belongs to another app's window,
  such as the file chooser of a sandboxed app
- [x] `xdg-dialog-v1`: dialogs that block their window. A click on it goes to the dialog
- [x] `security-context-v1`: marks the connections of
  [sandboxed apps](docs/architecture.md#sandboxed-apps)
- [x] `ext-data-control-v1` and `wlr-data-control-unstable-v1`:
  [clipboard managers](docs/architecture.md#copy-and-paste). Hidden from sandboxed apps
- [x] `ext-idle-notify-v1`: [when nobody is there](docs/architecture.md#nobody-there).
  Hidden from sandboxed apps
- [x] `idle-inhibit-unstable-v1`: a video keeps the screen on
- [x] `ext-image-copy-capture-v1`, `ext-image-capture-source-v1` and
  `wlr-screencopy-unstable-v1`:
  [screenshots and screen sharing](docs/architecture.md#screenshots-and-screen-sharing) of a
  monitor. Hidden from sandboxed apps
- [x] `wlr-output-power-management-unstable-v1`:
  [switch monitors off](docs/architecture.md#monitors-that-are-off). Hidden from sandboxed
  apps
- [x] `wlr-gamma-control-unstable-v1`:
  [warmer colors at night](docs/architecture.md#colors-at-night). Hidden from sandboxed apps
- [x] `virtual-keyboard-unstable-v1` and `wlr-virtual-pointer-unstable-v1`: programs
  [type and click](docs/architecture.md#programs-that-type-and-click) for the user. Hidden
  from sandboxed apps

### First: what a terminal needs

- [ ] `linux-dmabuf-v1`: pictures on the GPU. Works, but has no tests: they have no GPU

### First: what wlroots does almost alone

- [x] Two mistakes of wlroots with transparency, with [patches](docs/building.md#patches) of
  our own. If an app faded an area of one color, that got brighter. If a window became
  see-through and kept its size, what was behind it stayed black

### Windows

- [ ] `xdg-toplevel-icon-v1`: icons
- [ ] `xdg-toplevel-tag-v1`: names for windows that stay the same, for rules
- [ ] `xdg-system-bell-v1`: the bell, which also has to be visible
- [ ] `content-type-v1`: whether a window shows a game, a video or a photo
- [x] `tearing-control-v1`: tearing for games
- [ ] `ext-background-effect-v1`: blur behind a window. The effect itself is up to us
- [ ] `xwayland-shell-v1`: windows of X11 apps

### Input

- [ ] `relative-pointer-unstable-v1`, `pointer-constraints-unstable-v1`: the mouse in games
- [ ] `pointer-gestures-unstable-v1`: gestures on a touchpad
- [ ] `pointer-warp-v1`: an app moves the cursor within its window
- [ ] `keyboard-shortcuts-inhibit-unstable-v1`: a virtual machine gets our shortcuts, too
- [ ] `text-input-unstable-v3` and `input-method-unstable-v2`: Chinese, Japanese, Korean,
  emoji and on-screen keyboards
- [ ] `tablet-v2`: drawing tablets

### Monitors

- [ ] `drm-lease-v1`: VR headsets

### Powerful: hidden from sandboxed apps

These can watch or control other apps. As in Sway, every program may use them, except those
in a sandbox, such as Flatpak. Those have to ask through a portal. A new protocol is
[hidden from them](docs/architecture.md#sandboxed-apps) by itself.

- [ ] `wlr-layer-shell-unstable-v1`: bars, launchers, notifications and wallpapers
- [ ] `ext-session-lock-v1`: lock screens
- [ ] `wlr-export-dmabuf-unstable-v1`: screenshots that stay on the GPU. Offered, but the tests
  have no GPU to take one
- [ ] `ext-foreign-toplevel-list-v1` and `wlr-foreign-toplevel-management-unstable-v1`:
  taskbars, and with `ext-image-capture-source-v1` also screenshots of a single window
- [ ] `ext-workspace-v1`: workspaces in a bar
- [ ] `wlr-output-management-unstable-v1`: arrange monitors
- [ ] `ext-transient-seat-v1`: a seat of its own for remote control

### Written by us

wlroots does not have these. If it gets one, we take that instead.

- [ ] `fifo-v1`: one frame for each refresh of the monitor, for video and games
- [ ] `commit-timing-v1`: a frame at a certain time
- [ ] `xdg-session-management-v1`: apps get their windows back where they were
- [ ] `xdg-toplevel-drag-v1`: drag a tab out of a window
- [ ] `input-timestamps-unstable-v1`: more exact times of input
- [ ] `xwayland-keyboard-grab-unstable-v1`: an X11 app takes the whole keyboard

### Experimental

They change without notice, and their authors ask compositors to be careful with them. So
they stay off until a setting switches them on, which needs the config file. wlroots has
none of them.

- [ ] `xx-cutouts-v1`: the notch of a laptop
- [ ] `xx-fractional-scale-v2`: exact positions at any scale
- [ ] `xx-hotkey-v1`: global shortcuts of apps
- [ ] `xx-image-capture-color-management-v1`: screenshots in HDR
- [ ] `xx-input-method-v2`, `xx-text-input-v3` and `xx-keyboard-filter-v1`: the next
  generation of input methods
- [ ] `xx-session-management-v1`: the predecessor of `xdg-session-management-v1`
- [ ] `xx-zones-v1`: apps that place several windows themselves

### Replaced by others

Last, and each only if an app that somebody uses still needs it.

- [ ] `wl_shell`, `xdg-shell-unstable-v5` and `-v6`: `xdg-shell`
- [ ] `drm` and `linux-dmabuf-unstable-v1`: `linux-dmabuf-v1`
- [ ] `linux-explicit-synchronization-unstable-v1`: `linux-drm-syncobj-v1`
- [ ] `tablet-unstable-v1` and `-v2`: `tablet-v2`
- [ ] `text-input-unstable-v1` and `input-method-unstable-v1`: their newer versions
- [ ] `wlr-input-inhibitor-unstable-v1`: `ext-session-lock-v1`
- [ ] `fullscreen-shell-unstable-v1`: one app for the whole screen, without a desktop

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
