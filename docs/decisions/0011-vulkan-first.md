# 11. Vulkan first

2026-12-26, accepted

**Context.** wlroots can draw with OpenGL, Vulkan or in software. By itself, it takes OpenGL.
But only its Vulkan renderer converts colors, and HDR and wide colors need that. wlroots
calls that renderer "experimental and not expected to be ready for daily use".

**Decision.** PoopWM asks for Vulkan. If that doesn't start, wlroots chooses among the others.
`WLR_RENDERER` still decides if the user sets it, and then nothing else is tried.

**Consequences.** Color management is there whenever Vulkan works, not only after a special
start. In exchange, our users may be the first to meet mistakes of this renderer. If one
crashes PoopWM, the session starts it again, and safe mode draws in software. A picture that
is merely wrong has no such net: `WLR_RENDERER=gles2` avoids it.

The tests draw with Vulkan too, through Mesa's lavapipe, which needs no GPU. So CI compares
real pixels.
