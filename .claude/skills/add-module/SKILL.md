---
name: add-module
description: Use when creating a new C source or header file in PoopWM, or deciding whether code belongs in core or platform
---

# Add a module

## Core or platform?

Ask: can this be written without a `wl_` or `wlr_` type?

- **Yes:** `core`. It takes and returns plain values.
- **No:** `platform`. Move any decision it makes into a `core` function, and keep
  only the wlroots calls here.
- **Partly:** split it. For example, `core` picks which window gets focus from a
  list of ids, and `platform` tells wlroots.

## Files

For a core module `layout`:

| File | Change |
|---|---|
| `include/poopwm/core/layout.h` | Guard `POOPWM_CORE_LAYOUT_H`. Comment what callers must know |
| `src/core/layout.c` | Includes its own header first |
| `src/meson.build` | Add to the `poopwm-core` sources |
| `tests/unit/layout_test.c` | `normal`, `edge` and `failure` for each behavior |
| `tests/meson.build` | Add the name to the `foreach` over unit tests |

A platform module goes in `platform/`, in the `poopwm-platform` sources, with tests
in `tests/headless/` and its own `test()` after the `have_platform` check.

All of this belongs in the red commit, with stubs. Follow the `tdd-cycle` skill.

## Conventions

- `poop_<module>_<verb>`. File-local functions are `static` and have no prefix.
- Functions that can fail return `enum poop_error`. A new error needs a string in
  `src/core/error.c`, or it won't compile, and an entry in `tests/unit/error_test.c`.
- `_create` has a matching `_destroy` that accepts `NULL`.
- Include what you use. clang-tidy checks it.
