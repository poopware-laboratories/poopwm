# Testing

## Writing a test

```c
#include "poopwm/core/error.h"

#include "poop_test.h"

POOP_TEST(error_string, edge, success_is_no_error) {
	assert_string_equal(poop_error_string(POOP_OK), "no error");
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(error_string, edge, success_is_no_error),
	};
	return POOP_RUN(cases);
}
```

`POOP_TEST` takes a behavior, a kind (`normal`, `edge` or `failure`) and a name.
A misspelled kind, or a test missing from `main`, does not compile. The assertions
come from [cmocka](https://cmocka.org). Add new files to `tests/meson.build`.

## Red commits

Every new test must fail against the stub. If one passes, it can't tell working
code from missing code. Two ways to fix that:

- Assert something the stub gets wrong, not only that nothing crashed.
- For a yes-or-no answer, assert both outcomes in the test, so that no constant
  can pass.

Check a result before using it. A test that crashes on a stub's `NULL` is
rejected, because a crash doesn't show what was expected.

## Isolation

`tools/dev test` gives the tests a private runtime directory and points
`DBUS_SESSION_BUS_ADDRESS`, `DBUS_SYSTEM_BUS_ADDRESS` and the `XDG_CONFIG_*` variables
nowhere. Otherwise a session under test would talk to your systemd and start your
autostart apps. `LIBSEAT_BACKEND` has a value that doesn't exist, because a test without
`WLR_BACKENDS` would otherwise take over the screen in front of you.
`poop_process_start` refuses to work without that. `Xwayland` leads to `tools/xwayland.sh`,
because servers that start at the same time need different display numbers. A test that needs a
message bus starts its own with `tests/support/bus.c`, and one that needs autostart apps
adds entries with `tests/support/autostart.c`.

## Testing failures

To make a library call fail, wrap it with the linker. `tests/meson.build` lists the
wrapped functions, and `tests/headless/server_test.c` shows how to use them. Turn
the fault off again before asserting.

## Removing a behavior

Delete its tests in a `test:` commit whose message ends with
`Removes-Behavior: <behavior>`, then remove the code in a `refactor:` commit.

## Sanitizers

| Name | Finds | Covers |
|---|---|---|
| `address` | Overflows, use after free, leaks | Everything |
| `undefined` | Undefined behavior | Everything |
| `thread` | Data races | Everything |
| `memory` | Uninitialized reads | All of our code, and the parts of wlroots that need no GPU |

The memory sanitizer takes whatever other libraries write for uninitialized, unless
they are built with it too. So this build brings its own libwayland, libdrm,
libxkbcommon, pixman and basu, pinned in `subprojects/`, and expat to generate Wayland
code.
It leaves out the DRM, libinput, X11, GLES and Vulkan parts of wlroots. If a test fails
in it, cmocka itself may trigger a report while it prints the failure, because cmocka
is not instrumented: look at the failure first. PoopWM is single-threaded so far, so `thread` mostly guards
against future mistakes. Only the Vulkan driver brings threads of its own. Sanitizer builds are not optimized and don't use mimalloc.
Tests compute several times as much there, so each may take four times as long as elsewhere
before it counts as hanging.

If `undefined` is wrong about code in wlroots, add an exception to
`tools/ubsan-exceptions.txt`, with the reason. If `thread` is wrong about a library that is
built without it, use `tools/tsan-exceptions.txt`. Findings in our own code get fixed.

## Speed

Everything uses all cores that it may use, and `tools/dev check` runs its steps at the same
time. Compilers and linters run at low priority, so that they never make a test late.

Tests of a session mostly wait, for example until a program that ignores SIGTERM gets
killed. Their programs run in parts next to each other: Meson starts them with `POOP_PART`,
such as `2/8` for the third of eight parts. So **every test has to work on its own and next
to all others**, with a runtime directory of its own. If you add a long one to a program,
raise the number of its parts in `tests/meson.build`.

## What the checks can't do

`tools/dev tdd` proves that the tests of a `feat:` or `fix:` commit failed before its
code existed. It can't judge:

- whether an assertion is worth anything
- whether a `refactor:`, `perf:` or `style:` commit really changes no behavior
- whether an edit to an existing test weakens it
- whether a change to `tools/`, the build files or CI weakens the checks. A pull
  request is checked with its own copy of them

It prints each file in the last three groups as `review:`. Read those in review.

Tests draw in software. Only `colors_test.c` and `depth_test.c` in `tests/headless/` use
Vulkan, through Mesa's lavapipe.
That needs access to `/dev/udmabuf`: without it, lavapipe can't share pictures as wlroots
wants it, the log says `VK_EXT_image_drm_format_modifier not found`, and these tests fail.
Desktops usually grant that. A container needs `--device /dev/udmabuf`.

**No test covers a real GPU or a real display.** With a GPU, this one can try it, too:

```sh
env -u WAYLAND_DISPLAY -u DISPLAY WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=0 \
	WLR_RENDERER=vulkan build/debug/tests/colors_test
```
