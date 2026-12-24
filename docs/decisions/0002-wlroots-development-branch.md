# 2. Follow wlroots' development branch

2026-12-24, accepted

**Context.** Release-based compositors wait months for new wlroots features. The
development branch has them now, but its API changes without notice.

**Decision.** Build wlroots from its `master` branch, statically, pinned to an
exact commit.

**Consequences.** The pin keeps builds reproducible, and `tools/dev bump-wlroots`
moves it when we choose. API changes are our work at each bump. Linking statically
lets LTO, PGO and BOLT optimize wlroots together with our code.
