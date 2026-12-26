# 12. A helper of our own for X11 apps

2026-12-26, accepted

**Context.** Many games and older apps only know X11. They need an X server, which Xwayland
is, and that needs a window manager: a program that tells it where windows go, which one has
the focus, and what is on the clipboard. There were four ways to get one:

| Way | Against it |
|---|---|
| wlroots does it inside `poopwm` | It waits for answers of the X server on the main thread. An X server that hangs would freeze the desktop |
| `xwayland-satellite`, a program that turns X11 windows into Wayland ones | Apps can't place their own windows, and all monitors share one scale. Mistakes in it are not ours to fix |
| A whole X11 desktop in one window | Its apps would not be windows among the others |
| A helper of our own | More code for us |

**Decision.** We write the helper. It is the window manager of Xwayland, in a process of its
own as in [decision 6](0006-processes-and-threads.md), and tells `poopwm` about the windows
with a [protocol of ours](../../protocols/poopwm-x11-v1.xml).

- **Pictures go from Xwayland directly to `poopwm`,** not through the helper. A prototype
  showed that both ways are as fast as a native Wayland app: about 15,600 frames per second
  with `vkcube` on a Radeon RX 6500 XT, where the GPU is the limit. But the direct way costs
  the helper no time at all, and has one step less that can fail.
- **`poopwm` never speaks X11,** and never waits for the X server or the helper.
- **Programs that need a whole X11 desktop** don't work: screen recorders and color pickers
  for X11, panels, and window managers. Their Wayland versions do.

**Consequences.** If the helper or Xwayland crashes or hangs, only X11 apps notice. `poopwm`
knows their windows as well as all others, so they get tiles, workspaces, dialogs and
fullscreen, and menus are where the app puts them.

X11 itself can't isolate apps: each one sees what the others show and type. This stays true
among X11 apps, but they learn nothing about Wayland apps.

If `poopwm` crashes, Xwayland ends, and all X11 apps with it. Wayland apps can survive that,
if their toolkit connects again. X11 has nothing like it.
