# Building

`tools/dev` sets the toolchain and options. Configuration fails with anything
other than Clang and LLD. `CFLAGS`, `CPPFLAGS` and `LDFLAGS` from your shell are
ignored, so that builds don't differ between machines.

`make` lists short names for the most common commands. They only call `tools/dev`, and
`ARGS` passes options on, such as `make sanitize ARGS=address`.

## Clean up

| Command | Removes |
|---|---|
| `make clean` | `build/` and Python's caches. The next build starts over |
| `make distclean` | The downloaded libraries too. The next build needs the network |

Neither touches an installed PoopWM; `make uninstall` removes that. While something is
being compiled, both refuse and remove nothing.

`distclean` keeps a library, and says why, if it holds something that a download would not
bring back: changes, new files, commits or a `git stash`.

## CPU target

| Build | Runs on |
|---|---|
| Local builds | This CPU (`-march=native`) |
| CI, or any build with `CI` set | Any CPU of the architecture |
| `tools/dev release` | Any CPU of the architecture |
| `tools/dev release --native` | This CPU |

The target applies to wlroots and mimalloc too.

## Dependencies

wlroots and mimalloc are downloaded at the versions pinned in `subprojects/*.wrap`
and linked statically. The other pins are only for the
[memory sanitizer](testing.md#sanitizers). Everything else comes from the system as shared libraries,
so release optimization does not reach it.

D-Bus needs the sd-bus library from systemd, elogind or basu, whichever is installed.
None of them has to run. `-Ddbus=disabled` leaves D-Bus and systemd support out, and
`tools/dev test --no-dbus` tests that.

X11 apps need the program `Xwayland`, and the tests start it too. Without it, everything
else works.

When a pin changes, the next `tools/dev` command updates the checkout.

### Patches

A mistake in wlroots that we can't wait for gets fixed here, see
[the decision](decisions/0010-patches-for-wlroots.md):

1. Write a test of ours that shows it.
2. Run `git -C subprojects/wlroots add --update`, so that the diff in step 4 leaves out the
   patches that are already there.
3. Fix the mistake in `subprojects/wlroots`.
4. Save the output of `git -C subprojects/wlroots diff` as
   `subprojects/packagefiles/wlroots/<what it does>.patch`, below a few words on why and an
   empty line.
5. Add it to `diff_files` in `subprojects/wlroots.wrap`, separated by commas. Now the test
   passes.

Meson applies the patches after a download. `tools/dev` makes sure that they, and nothing
else, are what differs from the pinned commit. Any other change there ends up in the
`git stash` of that folder, so do steps 3 to 5 without a `tools/dev` command in between.

### Updating wlroots

`tools/dev bump-wlroots` moves the wlroots pin. If its API changed, adapt our code
in a `refactor:` commit that includes the new pin, so that each commit builds.

## Release pipeline

1. Build with ThinLTO and PGO instrumentation.
2. Run the black-box tests to record a profile.
3. Rebuild with that profile, and run all tests.
4. Instrument the result with BOLT and record a second profile.
5. Let BOLT rearrange the code.
6. Run the black-box tests on the final programs, `build/release/poopwm` and
   `build/release/poopwm-session`.

`poopwm-session` and `poopwm-x11` get ThinLTO and hardening, but no profile and no BOLT,
because they sleep almost all the time.

BOLT uses instrumentation because not every CPU can record branches. The profiles
come from the headless backend, so they say nothing about DRM or GPU rendering.
Nobody has benchmarked the result yet.

Local variables that nobody filled hold zeros instead of leftovers, in our code, wlroots
and mimalloc. This limits the damage of a mistake that got past lint and the memory
sanitizer. Those look for it in the other builds, where nothing is zeroed. Memory from
`malloc` and the system's libraries are not covered.

Everything is optimized with `-O3`, wlroots and mimalloc too, both when compiling and
when linking. Debug and sanitizer builds are not optimized at all, because the
optimizer can hide bugs.

These were tried on the headless profile and left out:

| Flag | Result |
|---|---|
| `-fno-semantic-interposition` | Identical code: a static program has nothing to interpose |
| `-Wl,-z,pack-relative-relocs` | Broken program after BOLT |
| BOLT's `-icf`, `-peepholes`, `-inline-small-functions`, `-simplify-rodata-loads`, `-jump-tables`, `-split-all-cold`, `-split-strategy=cdsplit`, `-frame-opt`, `-sctc-mode` | No change in executed instructions or taken branches |
| BOLT's `-indirect-call-promotion` | Slightly more instructions |

Try them again once a benchmark renders real windows.

Identical code folding is on only in the final build. LLD cannot apply it to
Clang's own runtime libraries, which profiling and the sanitizers link in.

## CI

Each check runs in a rolling Arch Linux container (glibc), and the tests also run
on Alpine Linux edge (musl). On ARM64 the tests run on Fedora Rawhide (glibc) and
Alpine Linux edge (musl). The container images are not pinned, so that we notice
early when a new library or compiler breaks something.

The ARM64 jobs keep their image with all packages in GitHub's cache, because Fedora's
mirrors can take from 14 seconds to 20 minutes. They install the packages again when the
list, `subprojects/*.wrap` or the workflow changes, or after a week without a run. Until
then, only the x86-64 jobs notice new versions. To get them earlier, delete the caches that
start with `image-arm64`:

```sh
gh cache list --key image-arm64
gh cache delete <id>
```

`tools/{arch,fedora,alpine}-packages.txt` list what each of them needs.

Actions are pinned in `.github/workflows/actions.lock`. After changing a `uses:`
line, update it with GitHub's extension and commit the result:

```sh
gh extension install github/gh-actions-lock
gh actions-lock
```

Dependabot updates both by itself.
