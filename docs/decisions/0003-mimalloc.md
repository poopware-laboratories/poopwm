# 3. mimalloc

2026-12-24, accepted

**Context.** A compositor allocates often and should do so quickly.

**Decision.** Link mimalloc statically and let it replace `malloc` for the whole
process, including shared libraries.

**Consequences.** This is about speed, not safety. mimalloc does not prevent leaks,
use after free or overflows, and allocation can still fail. The sanitizers find
those bugs. They need their own allocator, so their builds leave mimalloc out. We
have not benchmarked the gain.
