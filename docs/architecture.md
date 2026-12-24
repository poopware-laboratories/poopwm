# Architecture

```
src/main.c          reads the environment, runs the server, reports errors
   |
src/platform/       Wayland and wlroots: server, later outputs, input, shells
   |
src/core/           pure logic: errors, host check, later layout, focus, config
```

Dependencies point down only. `core` knows nothing about the layers above it.

## Core

Plain C11 that takes values and returns values. It doesn't read the environment,
open files or call Wayland, so its tests are fast and need no compositor. The
build gives it no wlroots dependency, and `tools/dev lint` rejects Wayland,
wlroots and platform headers in it.

## Platform

Owns every wlroots object and translates between wlroots types and `core` types.
Keep decisions out of it: gather the facts, ask `core`, apply the answer.

## Conventions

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
- **Exit status:** 0 after SIGINT or SIGTERM, 1 for errors, 2 for bad arguments,
  3 if there is nowhere to run. Repeating the last two cannot help.
- **Realtime priority:** entered right before announcing readiness, unless `--safe`.
  Code that computes for 100 ms without a pause loses it. Children don't inherit it.
- **Explicit sync:** offered if renderer, backend and GPU support it. It only works
  for surfaces drawn through the scene graph.
