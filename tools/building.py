"""Building and testing with Meson. Shared by the tools/dev commands."""

import filecmp
import os
import platform
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

TOOLCHAIN = {"CC": "clang", "CC_LD": "lld", "AR": "llvm-ar", "NM": "llvm-nm"}
# Flags exported by the user's shell would make builds differ between machines.
IGNORED_ENV = ("CFLAGS", "CPPFLAGS", "LDFLAGS")

DEBUG = ["--buildtype=debug"]
SANITIZERS = ("address", "undefined", "thread", "memory")
# What one local run covers. Only address and undefined can share a build.
SANITIZER_GROUPS = (("address", "undefined"), ("thread",), ("memory",))

# tools/dev check runs several steps at once and splits the cores between them.
JOBS = int(os.environ.get("POOP_JOBS") or os.cpu_count() or 1)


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
    capture = {"stdout": subprocess.PIPE, "stderr": subprocess.STDOUT, "text": True} if quiet else {}
    done = subprocess.run(args, env=env or build_env(), cwd=ROOT, **capture)
    if done.returncode != 0:
        output = "\n".join((done.stdout or "").splitlines()[-40:])
        raise CommandFailed(" ".join(args) + (f"\n{output}" if output else ""))


def march(native):
    """CPU target. Passed through c_args so that subprojects get it too."""
    if native:
        return ["-march=native"]
    return ["-march=x86-64"] if platform.machine() == "x86_64" else []


def sync_packagefiles(source):
    """Meson copies packagefiles only on download, so later edits need a push."""
    overlays = source / "subprojects" / "packagefiles"
    for overlay in (path for path in overlays.rglob("*") if path.is_file()):
        relative = overlay.relative_to(overlays)
        target = source / "subprojects" / relative
        checkout = source / "subprojects" / relative.parts[0]
        if checkout.is_dir() and not (target.exists() and filecmp.cmp(overlay, target, shallow=False)):
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(overlay, target)


def configure(name, options, native=None):
    """Sets up build/<name>, starting over only when the options changed."""
    if native is None:
        native = not os.environ.get("CI")
    sync_packagefiles(ROOT)
    return setup(ROOT / "build" / name, ROOT, [*options, "-Dc_args=" + ",".join(march(native))], quiet=True)


def sanitizer_options(names):
    """The sanitizers bring their own allocator, so mimalloc stays out. No optimization:
    the optimizer can delete a bug, such as an unused leaked malloc, before it is seen."""
    return [*DEBUG, "-Db_sanitize=" + ",".join(names), "-Db_lundef=false", "-Dmimalloc=false"]


def setup(build, source, options, quiet=False):
    stamp = build / ".poop-options"
    wanted = "\n".join(options)
    if (build / "build.ninja").exists() and stamp.exists() and stamp.read_text() == wanted:
        return build
    if build.exists():
        shutil.rmtree(build)
    run("meson", "setup", build, source, *options, quiet=quiet)
    stamp.write_text(wanted)
    return build


def compile_all(build, quiet=False):
    run("meson", "compile", "-C", build, "-j", JOBS, quiet=quiet)


def run_tests(build, quiet=False, **extra_env):
    with tempfile.TemporaryDirectory(prefix="poopwm-") as runtime:
        run(
            "meson", "test", "-C", build, "--no-rebuild", "--print-errorlogs", "--num-processes", JOBS,
            env=build_env(XDG_RUNTIME_DIR=runtime, **extra_env),
            quiet=quiet,
        )
