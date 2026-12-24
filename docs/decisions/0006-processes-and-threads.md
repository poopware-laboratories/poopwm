# 6. Processes first, threads for slow work

2026-12-24, accepted

**Context.** A desktop does many things at once, and one of them hanging or crashing
must not take the others along. Objects of Wayland and wlroots are not made for use
from several threads, and wlroots creates no threads itself.

**Decision.**

- **Separate processes** for whatever may crash or should not be trusted: the
  session, Xwayland, bars, launchers, notifications, wallpapers, the lock screen,
  portals and the secret service. They talk to `poopwm` over Wayland protocols, and
  to the rest of the desktop over D-Bus.
- **One main thread** in `poopwm` for everything that touches Wayland or wlroots. It
  has realtime priority, so it never waits for a disk, the network or an answer over
  D-Bus.
- **Worker threads** for slow work without such objects, such as decoding images,
  encoding screenshots and loading fonts. A worker gets its own copy of the data, runs
  at normal priority, and wakes the main loop with the result. We add the first one
  when something needs it.

A render thread per monitor and window management in its own process were considered.
Both add a lot of coordination. The first may return if measurements show missed frames.

**Consequences.** Most code needs no locks, and a crashed helper can be started again.
If the lock screen crashes, `poopwm` must keep the screen locked. Slow code on the
main thread delays every monitor at once, so the compositor will have to report passes
of its loop that take longer than a frame. GPU drivers create threads of their own.
The thread sanitizer runs on every pull request, but not with those drivers.
