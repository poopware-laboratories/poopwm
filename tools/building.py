"""Building and testing with Meson. Shared by the tools/dev commands."""

import contextlib
import fcntl
import filecmp
import os
import platform
import shutil
import subprocess
import tempfile
from pathlib import Path

import wrap

ROOT = Path(__file__).resolve().parent.parent

TOOLCHAIN = {
    "CC": "clang",
    "CC_LD": "lld",
    "CXX": "clang++",  # only for tests of libxkbcommon
    "AR": "llvm-ar",
    "NM": "llvm-nm",
}
# Flags exported by the user's shell would make builds differ between machines.
IGNORED_ENV = ("CFLAGS", "CPPFLAGS", "LDFLAGS")

DEBUG = ["--buildtype=debug"]
SANITIZERS = ("address", "undefined", "thread", "memory")
# What one local run covers. Only address and undefined can share a build.
SANITIZER_GROUPS = (("address", "undefined"), ("thread",), ("memory",))

# MemorySanitizer needs these built with it. All other builds use the system's copies.
INSTRUMENTED = ("basu", "expat", "libdrm", "libxkbcommon", "pixman", "wayland")

# Tests must never reach the message bus, the services, the screen, the X server and the
# settings of whoever runs them. They start their own bus where they need one.
NOWHERE = "/nonexistent/poopwm-tests"
ISOLATED = {
    "DBUS_SESSION_BUS_ADDRESS": f"unix:path={NOWHERE}",
    "DBUS_SYSTEM_BUS_ADDRESS": f"unix:path={NOWHERE}",
    "LIBSEAT_BACKEND": "none",  # not a real one, so libseat finds no screen
    "POOPWM_X11_SOCKETS": NOWHERE,
    "XDG_CONFIG_HOME": NOWHERE,
    "XDG_CONFIG_DIRS": NOWHERE,
    "XDG_STATE_HOME": NOWHERE,
    "XCURSOR_PATH": NOWHERE,
    "XKB_DEFAULT_LAYOUT": "us",
    "XKB_DEFAULT_OPTIONS": "",
    "XKB_DEFAULT_VARIANT": "",
}


def available_cores():
    """The cores that we may use, which can be fewer than the computer has."""
    if hasattr(os, "sched_getaffinity"):  # not on FreeBSD
        return len(os.sched_getaffinity(0))
    return os.cpu_count() or 1


JOBS = available_cores()
# What only computes makes way for the tests, because those have to be in time. So several
# steps can run at once and each can use all cores.
POLITELY = ("nice", "-n", "15")
# The long tests wait for most of their time, so there can be more of them than cores.
TESTS_AT_ONCE = 3 * JOBS
# Tests compute several times as much with a sanitizer, and a replay runs whole suites at once.
# A limit is there to end a test that hangs, not one that is slow.
MORE_PATIENCE = 4


class CommandFailed(Exception):
    pass


def build_env(**extra):
    env = {k: v for k, v in os.environ.items() if k not in IGNORED_ENV}
    env.update(TOOLCHAIN)
    env.update(extra)
    return env


def run(*args, env=None, quiet=False):
    """Runs a command. With quiet, its output appears only if it fails."""
    args = [str(a) for a in args]
    capture = (
        {"stdout": subprocess.PIPE, "stderr": subprocess.STDOUT, "text": True} if quiet else {}
    )
    done = subprocess.run(args, env=env or build_env(), cwd=ROOT, **capture)
    if done.returncode != 0:
        output = "\n".join((done.stdout or "").splitlines()[-40:])
        raise CommandFailed(" ".join(args) + (f"\n{output}" if output else ""))


def march(native):
    """CPU target. Passed through c_args so that subprojects get it too."""
    if native:
        return ["-march=native"]
    return ["-march=x86-64"] if platform.machine() == "x86_64" else []


def sync_subprojects(source):
    """Meson leaves existing checkouts alone, so moved pins, patches and edited packagefiles need
    a push."""
    overlays = source / "subprojects" / "packagefiles"
    for path in sorted((source / "subprojects").glob("*.wrap")):
        checkout = path.with_suffix("")
        if not checkout.is_dir():  # or an archive, whose directory has the version in its name
            continue
        wanted = wrap.revision(path.read_text())
        patches = [overlays / name for name in wrap.patches(path.read_text())]
        # A link leads to our own checkouts, which share_subprojects found to match.
        if checkout.is_symlink() or (
            wrap.is_current(checkout, wanted) and wrap.is_patched(checkout, patches)
        ):
            continue
        print(f"{checkout.name}: moving to {wanted}", flush=True)
        # It puts what has changed there into a stash, and that includes our patches.
        run("meson", "subprojects", "update", "--sourcedir", source, checkout.name, quiet=True)
        if not wrap.is_current(checkout, wanted):
            raise CommandFailed(f"{checkout} is not at {wanted}; delete it to download it again")
        if patches:
            run("git", "-C", checkout, "apply", *patches, quiet=True)

    files = (path for path in overlays.rglob("*") if path.is_file())
    for overlay in (path for path in files if path.suffix != ".patch"):
        relative = overlay.relative_to(overlays)
        target = source / "subprojects" / relative
        checkout = source / "subprojects" / relative.parts[0]
        if checkout.is_dir() and not (
            target.exists() and filecmp.cmp(overlay, target, shallow=False)
        ):
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(overlay, target)


def c_args_option(flags):
    return "-Dc_args=[" + ",".join(f"'{flag}'" for flag in flags) + "]"


def configure(name, options, native=None, c_args=()):
    """Sets up build/<name>, starting over only when the options changed.

    c_args apply to wlroots and mimalloc too."""
    if native is None:
        native = not os.environ.get("CI")
    sync_subprojects(ROOT)
    return setup(
        ROOT / "build" / name,
        ROOT,
        [*options, c_args_option([*march(native), *c_args])],
        quiet=True,
    )


def sanitizer_options(names):
    """The sanitizers bring their own allocator, so mimalloc stays out. No optimization:
    the optimizer can delete a bug, such as an unused leaked malloc, before it is seen."""
    options = [*DEBUG, "-Db_sanitize=" + ",".join(names), "-Db_lundef=false", "-Dmimalloc=false"]
    if "memory" in names:
        options.append("--force-fallback-for=" + ",".join(INSTRUMENTED))
        for library in INSTRUMENTED:
            # Our warnings are not their concern.
            options += [f"-D{library}:werror=false", f"-D{library}:warning_level=0"]
        options += ["-Dwayland:dtd_validation=false", "-Dpixman:tests=disabled"]
    return options


def setup(build, source, options, quiet=False):
    stamp = build / ".poop-options"
    wanted = "\n".join(options)
    if (build / "build.ninja").exists() and stamp.exists() and stamp.read_text() == wanted:
        return build
    if build.exists():
        shutil.rmtree(build)
    run(*POLITELY, "meson", "setup", build, source, *options, quiet=quiet)
    stamp.write_text(wanted)
    return build


@contextlib.contextmanager
def alone_in(build):
    """Waits until nobody else builds there. Two Ninjas in one folder delete each other's files."""
    with (build / ".poop-lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        yield


def compile_all(build, quiet=False):
    with alone_in(build):
        run(*POLITELY, "meson", "compile", "-C", build, "-j", JOBS, quiet=quiet)


def separate_xwayland(folder):
    """The settings with which tests start tools/xwayland.sh, which says why, as Xwayland."""
    real = shutil.which("Xwayland")
    if real is None:
        return {}
    programs = Path(folder) / "bin"
    programs.mkdir()
    (programs / "Xwayland").symlink_to(ROOT / "tools" / "xwayland.sh")
    path = os.pathsep.join((str(programs), os.environ["PATH"]))
    return {"PATH": path, "REAL_XWAYLAND": real}


def run_tests(build, quiet=False, patience=1, **extra_env):
    with tempfile.TemporaryDirectory(prefix="poopwm-") as runtime:
        isolated = {**ISOLATED, **separate_xwayland(runtime), "XDG_RUNTIME_DIR": runtime}
        run(
            "meson",
            "test",
            "-C",
            build,
            "--no-rebuild",
            "--print-errorlogs",
            "--suite",
            "poopwm",  # not the libraries' own tests
            "--num-processes",
            TESTS_AT_ONCE,
            "--timeout-multiplier",
            patience,
            env=build_env(**isolated, **extra_env),
            quiet=quiet,
        )
