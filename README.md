# PoopWM

A Wayland compositor in strict C11, built on the development branch of
[wlroots](https://gitlab.freedesktop.org/wlroots/wlroots).

**Status: early.** It shows the windows of apps side by side on every monitor, lets you
copy and drag things from one to another, and restarts after a crash. You can log in to
it, but so far that has only been tried in a virtual machine, and much is missing, such as
a lock screen, bars and settings. The first release will be 0.1.0. See
[versions](docs/decisions/0008-semantic-versioning.md).

## Try it

You need the packages listed in [CONTRIBUTING.md](CONTRIBUTING.md#set-up).

```sh
make run
```

This builds PoopWM and opens it in a window of your Wayland or X11 desktop, until Ctrl+C.
Nothing gets installed. It prints the name of its socket, so
`WAYLAND_DISPLAY=wayland-1 foot` opens an app in it, with the name that you see.

**Shortcuts of your desktop come first,** so those that it has on Super too don't reach
PoopWM. Turn them off meanwhile, for example with a `mode` of its own in Sway.

`WLR_BACKENDS=headless make run` needs no desktop and draws nothing. On a TTY, `make run`
takes the whole screen. Super+Shift+E, pressed twice, ends it, and [Ctrl+Alt+F2](#shortcuts)
and the like show another TTY.

`make` lists what else there is.

## Shortcuts

There is no config file yet, so these are fixed. None needs the arrows, so all of them
work on a 60 % keyboard.

| Keys | Do |
|---|---|
| Super+Return | Start a terminal, `poopterm`. Only `poopwm-session` can do that |
| Super+H, J, K, L, or the arrows | Focus the window to the left, below, above or to the right |
| Super+Shift with these | Move the window there |
| Super+Ctrl with these | Resize it, by moving a border that way |
| Super+B, Super+V | Open the next window beside this one, or below it. Otherwise, it takes half of the longer side |
| Super+Shift+Space | Let the window float above the others, or put it back |
| Super+Space | Focus the floating windows, or go back to the others |
| Super+F | Let the window cover its monitor, or end that |
| Super+1 to 9 | Show another workspace. Each monitor has its own |
| Super+Shift+1 to 9 | Move the window there, together with its dialogs |
| Super+Q, Super+Shift+Q | Close the window |
| Super+Shift+E, twice within two seconds | Log out. All apps end |
| Ctrl+Alt+F1 to F12, or Super+Ctrl+Alt+1 to 9 | Show another TTY |

A click also focuses a window, and the app gets it, too. Moving the mouse alone doesn't.
Dialogs, and windows that can't be resized, float from the start.

The mouse arranges windows, too:

| Hold | Windows that float | All others |
|---|---|---|
| Super and the left button | Move the window. It stays on the monitor where the mouse is | Take the window to another place. An area shows where it goes: beside another window, or in the middle of one to trade places |
| Super and the right button | Resize it. The closest corner or side follows the mouse | Move the border to its neighbor |

Title bars and edges that an app draws itself work as well.

The environment decides about the rest, for example in `~/.profile`:

| Variable | Sets |
|---|---|
| `XKB_DEFAULT_LAYOUT` | The keyboard layout, such as `br` or `us,ru`. `XKB_DEFAULT_VARIANT` and `XKB_DEFAULT_OPTIONS` add to it, see `man xkeyboard-config` |
| `XCURSOR_THEME`, `XCURSOR_SIZE` | How the cursor looks |
| `WLR_RENDERER` | What PoopWM draws with: `vulkan`, `gles2` or `pixman`. Not set, it is Vulkan if that works. Only Vulkan can convert colors |

## Install

`make install` builds an optimized version for your CPU and adds PoopWM to the login
screen. See [installing](docs/installing.md), also for how to get back to your other desktop.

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
