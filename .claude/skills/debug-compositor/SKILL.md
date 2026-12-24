---
name: debug-compositor
description: Use when PoopWM or a headless test crashes, hangs, leaks, exits unexpectedly or misbehaves with a client
---

# Debug the compositor

**Never start PoopWM on the user's TTY, and don't set `WLR_BACKENDS=drm`.** It could
take over their screen. Reproduce the problem on the headless backend:

```sh
WLR_BACKENDS=headless WLR_RENDERER=pixman timeout -s INT 5 build/debug/src/poopwm
```

It prints `WAYLAND_DISPLAY=<name>`. Give that name to a client to connect it.

| Symptom | Start with |
|---|---|
| Crash or odd values | `tools/dev sanitize address undefined` |
| Leak | `tools/dev sanitize address`; read the first stack that is ours |
| Fails only sometimes | `tools/dev sanitize thread`, then look at the order of events |
| Assert inside wlroots | Read it in `subprojects/wlroots`. Often a listener was not removed |
| Client misbehaves | `WAYLAND_DEBUG=1` on the client, or `WAYLAND_DEBUG=server` on PoopWM |
| Hang | `gdb -p <pid>`, then `bt`. Only for a process you started |
| Only in release builds | `tools/dev release`, then suspect undefined behavior |

Full test output is in `build/<name>/meson-logs/testlog.txt`.

Find the cause before changing code. Then write a failing test for it with the
`tdd-cycle` skill. If the bug can't be reproduced headless, say so instead of
guessing at a fix.
