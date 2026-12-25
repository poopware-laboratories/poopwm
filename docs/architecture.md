# Architecture

```
src/session.c       poopwm-session: options, reports errors
src/main.c          poopwm: options, environment, reports errors
   |
src/platform/       the system, Wayland and wlroots: session, server
   |
src/core/           pure logic: errors, host check, later layout, focus, config
```

Dependencies point down only. `core` knows nothing about the layers above it.

## Two programs

A login manager starts `poopwm-session`. It owns the Wayland socket and runs `poopwm`,
the compositor, as its direct child:

```
poopwm-session      owns the socket, restarts poopwm, ends the session
   |  --socket-fd, --ready-fd, --parent-fd, --safe
poopwm              the compositor: everything on screen
```

The session program does little, so that it has little to crash on. When `poopwm`
fails:

| Failure within a minute | The session |
|---|---|
| First | Starts it again at once |
| Second | Starts it again after a second |
| Third | Starts it with `--safe`: software rendering, nothing optional |
| Third in safe mode | Gives up and exits with status 1 |

- `poopwm` also counts as failed if it doesn't announce itself within 30 seconds
  (`--ready-timeout`). The minute doesn't include the time spent on starting, so that
  one that hangs each time reaches safe mode too.
- Exit statuses 2 and 3 of `poopwm`, or a missing program, end the session at once.
- The socket survives, so an app that connects during a restart only waits. **Apps that
  were already connected lose their connection, and most of them close.** Only toolkits
  that can reconnect, such as Qt 6, may keep their windows.
- SIGTERM, SIGINT and SIGHUP log out: first the [services](#services) stop, then
  `poopwm` gets SIGTERM, and SIGKILL five seconds later.
- If the session program itself dies, `poopwm` logs out too. It could not be restarted
  any more, and the next session would take its socket name.
- `poopwm` prints its `WAYLAND_DISPLAY=` line after each start. The session prints
  only errors.

### The message bus

Before the first program, the session looks for a message bus: the one in
`DBUS_SESSION_BUS_ADDRESS`, then the one in the runtime directory. If there is none, it
starts `dbus-daemon`, and ends it at logout. Nothing waits for a bus for longer than two
seconds, and the session goes on without one.

Programs that the bus or systemd start don't inherit our environment. So once `poopwm`
is ready, the session tells both about `WAYLAND_DISPLAY` and the `XDG_` variables. At
logout, systemd forgets them again, each only if it still has our value. **A bus has no
way to do that,** so one that outlives the session keeps them until the next session
replaces them.

The sessions of a user usually share the bus and systemd. If there is another one, we
leave both alone, and programs they start keep opening there. Signs of one are an
inherited display, another Wayland socket that answers, and an active
`graphical-session.target`, unless a PoopWM that was killed has left it. Only a bus that
we started ourselves always learns about us.

**Known gap:** an X11 session that shows none of these signs, such as i3, goes unnoticed.
Its apps that the bus or systemd start would then open in PoopWM. The same happens with any
X11 desktop if a PoopWM was killed before it started.

### Services

Autostart apps, portals and other programs of the session run under systemd, if it knows
our display. It gives each one a cgroup and a log of its own.

- **Start:** once `poopwm` is ready and systemd has our variables, the session starts
  `poopwm-session.target`. That brings up `graphical-session.target` and the autostart
  apps.
- **After a crash,** it does so again, because most apps end with their display. It waits
  for two seconds first: systemd ignores a start of what still runs. In safe mode, it
  starts nothing, because an app may be what crashes `poopwm`.
- **Stop:** before `poopwm` gets SIGTERM, so that apps can still save their work. The
  session starts `poopwm-session-shutdown.target`, which conflicts with our targets. Its
  start is over when they have stopped, and with them everything that is ordered after
  `graphical-session.target`, such as all autostart apps. After five seconds, the logout
  goes on without them.
- **Next to a session that began later,** nothing is started again, and a logout stops
  only our own target. The other one keeps its services.
- **Without systemd,** without our units, or next to an earlier session, nothing starts
  these programs yet, and the session says so.

### Priority

`poopwm` gives itself realtime priority if the user's limits allow it. If they don't, it
adds `PRIORITY=normal` to its message on `--ready-fd`. The session then asks rtkit, over
the system bus, for a nice level of -10. **`poopwm` doesn't ask itself,** because its main
loop must never wait for an answer. With `--safe`, it wants neither.

## Core

Plain C11 that takes values and returns values. It doesn't read the environment,
open files or call Wayland, so its tests are fast and need no compositor. The
build gives it no wlroots dependency, and `tools/dev lint` rejects Wayland,
wlroots and platform headers in it.

## Platform

Owns every wlroots object and translates between wlroots types and `core` types.
Keep decisions out of it: gather the facts, ask `core`, apply the answer.

## Conventions

- **Threads:** everything that touches Wayland or wlroots runs on the main thread, which
  never waits for slow work. See
  [the decision](decisions/0006-processes-and-threads.md).
- **Errors:** functions that can fail return `enum poop_error` and hand results
  back through an `out` parameter, which is `NULL` on error. Each error has one
  description in `src/core/error.c`.
- **Ownership:** a `_create` function has a matching `_destroy` that accepts `NULL`
  and partly built objects. A failed `_create` releases everything itself.
- **Signals:** SIGINT and SIGTERM are handled by the event loop, and are blocked
  as soon as the server exists. One that arrives during startup stops the server
  as soon as it runs.
- **Backend loss:** if the parent session ends, the server stops and `poopwm`
  exits with an error.
- **Socket handover:** `--socket-fd` passes in a bound Wayland socket. `poopwm`
  calls `listen()` on it again, because clients and tools such as fastfetch take
  the last process that did so for the compositor. The path stays when `poopwm`
  exits, so that a new one can continue on it.
- **Readiness:** `--ready-fd` receives one `KEY=VALUE` per line and an empty line.
- **Parent:** `--parent-fd` is the read end of a pipe. `poopwm` logs out when its other
  end is closed, which the system also does if the parent dies.
- **Exit status:** 0 after SIGINT or SIGTERM, 1 for errors, 2 for bad arguments,
  3 if there is nowhere to run. Repeating the last two cannot help.
- **Realtime priority:** entered right before announcing readiness, unless `--safe`.
  Code that computes for 100 ms without a pause loses it. Children don't inherit it.
- **Explicit sync:** offered if renderer, backend and GPU support it. It only works
  for surfaces drawn through the scene graph.
