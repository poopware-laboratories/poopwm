# 1. Meson and Ninja

2026-12-24, accepted

**Context.** We need one build system that handles wlroots, LTO and PGO, and that
AI agents can edit reliably. CMake, Bazel and handwritten Ninja were considered.

**Decision.** Meson with Ninja, behind `tools/dev`.

**Consequences.** wlroots uses Meson too, so it builds as a subproject with our
options. PGO and ThinLTO are built-in options. BOLT is not, so `tools/release.py`
runs it.
