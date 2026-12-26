# 3. mimalloc

2026-12-24, accepted

**Context.** A compositor allocates often and should do so quickly.

**Decision.** Link mimalloc statically and let it replace `malloc` for the whole
process, including shared libraries.

**Consequences.** This is about speed, not safety. mimalloc does not prevent leaks,
use after free or overflows, and allocation can still fail. The sanitizers find
those bugs. They need their own allocator, so their builds leave mimalloc out.

mimalloc checks itself unless `NDEBUG` is defined. Until 2026-12-26 we missed that, so
release builds were slower than without mimalloc. Now only debug builds have these
checks, and `tools/dev release` fails if it finds them.

One free and one allocation of 24 to 4000 bytes, with 2000 blocks alive, on one thread of
an x86-64 desktop with glibc:

| Allocator | Time |
|---|---|
| glibc | 18.8 ns |
| mimalloc with its checks | 69.9 ns |
| mimalloc without them | 12.1 ns |

This is a loop that does nothing else. We have not measured what it means for a frame.
