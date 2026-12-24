# 4. Separate core from platform

2026-12-24, accepted

**Context.** Window management logic mixed with wlroots calls can only be tested
with a running compositor. That makes three tests per behavior slow and awkward.

**Decision.** Logic lives in `core`, which cannot include Wayland or wlroots.
`platform` holds the rest. A sway-style tree and one folder per feature were
considered.

**Consequences.** Most tests are fast and simple. The cost is some code that
translates between wlroots types and ours.
