# 10. Our own patches for wlroots

2026-12-25, accepted

**Context.** wlroots has mistakes that users of PoopWM would see, and that we can't work
around from outside. Until a fix there is accepted and reaches us, it takes a while, if it
happens at all.

**Decision.** We keep small patches in `subprojects/packagefiles/wlroots/`, and Meson applies
them to the pinned commit. Each one fixes a single mistake and has a test of ours. New
features don't go there: they belong into PoopWM.

**Consequences.** Users get the fix with the next release. At each update of wlroots, a
patch may have to be written again, or go because wlroots has fixed the mistake itself.
PoopWM can't use a wlroots from the system, which it [never did](0002-wlroots-development-branch.md).
