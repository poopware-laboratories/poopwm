"""The optimized build: ThinLTO, then PGO, then BOLT, tested at the end.

Both profiles come from tests/headless/program_test.c, which runs the real
program on the headless backend. That does not exercise DRM or GPU rendering,
so make no claims about speed without a benchmark.

poopwm-session and poopwm-x11 get ThinLTO and hardening only: they sleep almost all the time.

BOLT profiles by instrumentation because not every CPU can record branches.
"""

import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from building import (
    ISOLATED,
    ROOT,
    CommandFailed,
    build_env,
    compile_all,
    configure,
    run,
    run_tests,
)

THIN_LTO = ["--buildtype=release", "-Db_lto=true", "-Db_lto_mode=thin"]
# meson.build hardens our own code. This covers wlroots, which parses what clients send.
# Zeroing local variables is for release builds only: elsewhere it would hide forgotten
# assignments from the tests and MemorySanitizer.
HARDENING = [
    "-U_FORTIFY_SOURCE",
    "-D_FORTIFY_SOURCE=3",
    "-fstack-protector-strong",
    "-ftrivial-auto-var-init=zero",
]
OUTPUT = ROOT / "build" / "release"


def require_profiles(folder, pattern):
    """Returns the profiles in folder. Training that recorded nothing is an error."""
    found = sorted(Path(folder).glob(pattern))
    if not found:
        raise CommandFailed(f"training wrote no profile to {folder}/{pattern}")
    for path in found:
        if path.stat().st_size == 0:
            raise CommandFailed(f"{path.name} is empty")
    return found


def require_good_allocator(binary):
    """mimalloc has to be hardened, but without its debug checks: with them, glibc is faster."""
    # It reports how it was built when the program starts. A wrong argument ends that early.
    env = build_env(MIMALLOC_VERBOSE="1", **ISOLATED)
    done = subprocess.run([binary, "--nonsense"], env=env, capture_output=True, text=True)
    levels = dict(re.findall(r"(debug|secure) level\s*:\s*(\d+)", done.stderr))
    if len(levels) != 2:
        raise CommandFailed(f"mimalloc does not say how it was built in {binary}")
    if levels["debug"] != "0":
        raise CommandFailed(f"mimalloc has its debug checks in {binary}")
    if levels["secure"] != "2":
        raise CommandFailed(f"mimalloc is not hardened in {binary}")


def exercise(build, binary, test="program_test", **extra_env):
    """Runs a black-box test of a build against any poopwm binary."""
    with tempfile.TemporaryDirectory(prefix="poopwm-") as runtime:
        env = build_env(
            XDG_RUNTIME_DIR=runtime,
            WLR_BACKENDS="headless",
            WLR_RENDERER="pixman",
            POOPWM_BINARY=str(binary),
            **ISOLATED,
            **extra_env,
        )
        run(build / "tests" / test, env=env, quiet=True)


def build(native=False, prefix="/usr/local"):
    """The prefix matters because poopwm-session contains the path of poopwm."""
    options = [*THIN_LTO, f"--prefix={prefix}"]
    if OUTPUT.exists():
        shutil.rmtree(OUTPUT)
    profiles = OUTPUT / "profiles"
    profiles.mkdir(parents=True)

    print("release: 1/6 building with PGO instrumentation", flush=True)
    generate = configure("release-generate", [*options, "-Db_pgo=generate"], native, HARDENING)
    compile_all(generate, quiet=True)

    print("release: 2/6 recording the PGO profile", flush=True)
    exercise(generate, generate / "src" / "poopwm", LLVM_PROFILE_FILE=str(profiles / "%p.profraw"))
    merged = profiles / "default.profdata"
    run("llvm-profdata", "merge", "-o", merged, *require_profiles(profiles, "*.profraw"))

    print("release: 3/6 building with the profile, then running all tests", flush=True)
    # BOLT needs the relocations to move functions around.
    optimized = configure(
        "release-use",
        [*options, "-Db_pgo=use", "-Dc_link_args=-Wl,--emit-relocs"],
        native,
        HARDENING,
    )
    # Clang looks for this name in the build directory. Ninja does not track it,
    # so a new profile needs a clean build.
    run("ninja", "-C", optimized, "-t", "clean", quiet=True)
    shutil.copyfile(merged, optimized / "default.profdata")
    compile_all(optimized, quiet=True)
    run_tests(optimized, quiet=True)
    linked = optimized / "src" / "poopwm"
    require_good_allocator(linked)

    print("release: 4/6 recording the BOLT profile", flush=True)
    instrumented = OUTPUT / "poopwm-instrumented"
    run(
        "llvm-bolt",
        linked,
        "-o",
        instrumented,
        "-instrument",
        f"-instrumentation-file={profiles / 'bolt'}",
        "-instrumentation-file-append-pid",
        quiet=True,
    )
    exercise(optimized, instrumented)
    layout = profiles / "merged.bolt"
    run("merge-fdata", "-o", layout, *require_profiles(profiles, "bolt.*"), quiet=True)
    require_profiles(profiles, layout.name)

    print("release: 5/6 optimizing the layout with BOLT", flush=True)
    final = OUTPUT / "poopwm"
    run(
        "llvm-bolt",
        linked,
        "-o",
        final,
        f"-data={layout}",
        "-reorder-blocks=ext-tsp",
        "-reorder-functions=cdsort",
        "-split-functions",
        "-plt=hot",  # safe because everything is bound at startup (-z now)
        quiet=True,
    )
    instrumented.unlink()

    print("release: 6/6 testing the final programs", flush=True)
    session = OUTPUT / "poopwm-session"
    for program in ("poopwm-session", "poopwm-x11"):
        shutil.copy2(optimized / "src" / program, OUTPUT / program)
    exercise(optimized, final)
    exercise(
        optimized,
        final,
        "session_test",
        POOPWM_SESSION_BINARY=str(session),
        FAKE_COMPOSITOR=str(optimized / "tests" / "fake-compositor"),
    )
    print(f"release: {os.path.relpath(final)}, poopwm-session and poopwm-x11 are ready")
