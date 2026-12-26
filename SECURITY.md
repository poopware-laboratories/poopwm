# Security

## Reporting

Report vulnerabilities through GitHub's
[private reporting](https://github.com/poopware-laboratories/poopwm/security/advisories/new).
Please don't open a public issue. Include the commit, how to reproduce the
problem, and what an attacker gains.

## Supported versions

There are no [releases](docs/decisions/0008-semantic-versioning.md) yet. Only the
latest commit on `main` gets fixes. PoopWM is not ready for daily use.

## What a compositor must protect

A compositor sees all input and every window. Clients may be hostile, so these
count as vulnerabilities:

- memory corruption or a crash triggered by a client
- a client reading another client's input, windows or clipboard outside the
  protocols meant for that
- a client gaining the compositor's privileges
- anything getting past a lock screen, once there is one

Bugs in wlroots or libwayland should go to those projects, but tell us if PoopWM
makes them worse.

## What we do today

- Tests run under Clang's address, leak, undefined, thread and memory sanitizers.
  The memory sanitizer leaves out the parts of wlroots that need a GPU or real devices.
- Release builds use PIE, full RELRO, stack protectors and `_FORTIFY_SOURCE=3`,
  for wlroots too. System libraries are built by your distribution.
- Release builds use [mimalloc's hardening](docs/decisions/0003-mimalloc.md), also for the
  memory that system libraries allocate.
- Dependencies built from source are pinned.
- Apps in a sandbox that says so, such as Flatpak, don't get
  [protocols that watch or control other apps](docs/architecture.md#sandboxed-apps).
  One that gets past this counts as a vulnerability.

PoopWM does not build sandboxes itself. Every program outside of one may use all
protocols, so only start those that you trust.
