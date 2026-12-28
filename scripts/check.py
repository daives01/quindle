#!/usr/bin/env python3
"""Check changes against HEAD, including untracked files."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
LOGS = Path(".pio/check")
FIRMWARE = Path(".pio/build/quindle/firmware.bin")
STEPS = ("format", "cpp", "python", "apps", "node", "firmware", "simulator", "screens", "fuzz", "sanitize")
STOP = threading.Event()


def changed():
    def paths(*args):
        return set(os.fsdecode(subprocess.check_output(["git", *args, "-z"])).split("\0")[:-1])

    return paths("diff", "--name-only", "--no-renames", "HEAD") | paths("ls-files", "--others", "--exclude-standard")


def affected(files):
    steps = set()
    for name in files:
        if name.startswith("docs/") or name.endswith(".md"):
            continue
        if name.startswith("test/test_") and name.endswith(".py"):
            steps.add("python")
        elif name.startswith("test/") and name.endswith(".cjs"):
            steps.add("node")
        elif name.startswith("test/"):
            steps.add("cpp")
        elif name.startswith("apps/"):
            steps.update(("apps", "firmware"))
        elif name.startswith("simulator/"):
            steps.update(("simulator", "screens"))
            if name == "simulator/fuzz_reader.py":
                steps.add("fuzz")
        elif name.startswith(("src/", "lib/")):
            steps.update(("cpp", "python", "firmware"))
            if name.startswith("src/network/"):
                steps.add("node")
            if name.startswith("src/activities/puzzles/"):
                steps.add("apps")
        else:
            steps.update(STEPS[:-2])
    return steps


def simulator_flags(run):
    deps = Path(".pio/libdeps/simulator")
    stamp = deps / ".catchup"
    digest = hashlib.sha256(Path("simulator/sim_catchup.py").read_bytes()).hexdigest()
    if not stamp.exists() or stamp.read_text() != digest:
        if deps.exists():
            shutil.rmtree(deps)
        deps.mkdir(parents=True)
        stamp.write_text(digest)

    flags = "-DQUINDLE_CHECK_PAGES"
    if sys.platform == "darwin" and subprocess.run(
        ["clang++", "-E", "-x", "c++", "-include", "__charconv/from_chars_floating_point.h", "/dev/null"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    ).returncode:
        # Older Apple SDKs lack floating-point from_chars. Give Clang a private patched source.
        source = Path("lib/Epub/Epub/css/CssParser.cpp")
        copy = LOGS / source
        copy.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, copy)
        run("git", "apply", f"--directory={LOGS}", "simulator/mac-sdk.patch")
        overlay = LOGS / "mac.json"
        overlay.write_text(json.dumps({"version": 0, "roots": [
            {"type": "file", "name": str(source.resolve()), "external-contents": str(copy.resolve())}
        ]}))
        flags += f" -ivfsoverlay{overlay}"
    return flags


def execute(step, run, jobs, sources, fix, fast):
    if step == "format":
        flags = ["-i"] if fix else ["--dry-run", "--Werror"]
        run("uv", "tool", "run", "clang-format==21.1.8", *flags, "--", *sources)
    elif step in {"cpp", "sanitize"}:
        build = "build/test" if step == "cpp" else "build/test-sanitize"
        run("cmake", "-S", "test", "-B", build, f"-DTEST_SANITIZERS={'ON' if step == 'sanitize' else 'OFF'}")
        run("cmake", "--build", build, "-j", str(jobs))
        # Tests name their files alike, so checkouts must not share a temporary folder.
        temp = Path(build, "tmp").resolve()
        temp.mkdir(exist_ok=True)
        run("ctest", "--test-dir", build, "-j", str(jobs), "--output-on-failure", "--no-tests=error",
            env={**os.environ, "TMPDIR": str(temp)})
    elif step == "python":
        # Resolve the packages once, then run the tests at the same time.
        uv = ("uv", "run", "--no-project", "--with", "pillow", "--with", "freetype-py", "--with", "fonttools", "python")
        run(*uv, "-c", "")
        with ThreadPoolExecutor(jobs) as pool:
            list(pool.map(lambda test: run(*uv, test), sorted(Path("test").glob("test_*.py"))))
    elif step == "node":
        run("node", "test/test_webui_plugin_navigation.cjs")
    elif step == "apps":
        run("sh", "apps/verify.sh")
    elif step == "screens":
        run(sys.executable, "simulator/scenario.py", "--jobs", str(min(jobs, 4)))
    elif step == "fuzz":
        run(sys.executable, "simulator/fuzz_reader.py", "--jobs", str(min(jobs, 4)))
    elif step == "prepare":
        run("sh", "apps/prepare.sh")
    elif step in {"firmware", "simulator"}:
        env = os.environ.copy()
        env.pop("QUINDLE_FAST_LINK", None)
        if step == "simulator":
            env["PLATFORMIO_BUILD_FLAGS"] = simulator_flags(run)
        elif fast:
            env["QUINDLE_FAST_LINK"] = "1"
        run("uv", "tool", "run", "--python", "3.13", "--from", "platformio",
            "--with-requirements", "requirements.txt", "pio", "run", "-j", str(jobs),
            "-e", "quindle" if step == "firmware" else "simulator", env=env)
        if step == "firmware":
            size = FIRMWARE.stat().st_size
            record = LOGS / "firmware.size"
            detail = f"  {size:,} bytes"
            previous = record.read_text() if record.exists() else ""
            if previous.isdigit():
                detail += f" ({size - int(previous):+,})"
            record.write_text(str(size))
            return detail
    return ""


def check(step, jobs, sources, fix, fast):
    start = time.monotonic()
    path = LOGS / f"{step}.log"
    with path.open("w") as log:
        def run(*cmd, env=None):
            if STOP.is_set():
                raise InterruptedError()
            print("$", *cmd, file=log, flush=True)
            with subprocess.Popen(cmd, env=env, stdout=log, stderr=subprocess.STDOUT, start_new_session=True) as p:
                while p.poll() is None:
                    if STOP.is_set():
                        os.killpg(p.pid, signal.SIGKILL)
                        raise InterruptedError()
                    try:
                        p.wait(timeout=0.2)
                    except subprocess.TimeoutExpired:
                        pass
                if p.returncode:
                    raise subprocess.CalledProcessError(p.returncode, cmd)

        try:
            detail = execute(step, run, jobs, sources, fix, fast)
        except InterruptedError:
            return False
        except (OSError, subprocess.CalledProcessError) as error:
            log.flush()
            lines = path.read_text(errors="replace").splitlines()
            errors = [s for s in lines if re.search(r"error:|subprocess.TimeoutExpired:|^make.*Error \d", s)]
            tail = errors[:10] or lines[-14:]
            for i, line in enumerate(lines):
                if re.search(r"\*\*\*Failed|AssertionError|^✖|^not ok", line):
                    tail = lines[i:i + 12] + lines[max(i + 12, len(lines) - 6):]
                    break
            if isinstance(error, OSError):
                tail.append(str(error))
            print(f"FAIL {step} ({path})\n" + "\n".join(tail), flush=True)
            return False
    print(f"ok {step}  {time.monotonic() - start:.1f}s{detail}", flush=True)
    return True


def validate(steps, jobs, sources=(), fix=False, fast=True):
    LOGS.mkdir(parents=True, exist_ok=True)
    steps = set(steps)
    if steps & {"screens", "fuzz"}:
        steps.add("simulator")
    if not sources:
        steps.discard("format")
    if not steps:
        print("Nothing to check.")
        return True

    def lane(names, count):
        passed = True
        for name in names:
            if name in steps and not STOP.is_set():
                if not check(name, count, sources, fix, fast):
                    passed = False
                    if name == "simulator":
                        break
        return passed

    with ThreadPoolExecutor(max_workers=5) as pool:
        try:
            tasks = []
            if fix and "format" in steps:
                if not pool.submit(lane, ["format"], 1).result():
                    return False
                steps.remove("format")
            for step in ("format", "node"):
                if step in steps:
                    tasks.append(pool.submit(lane, [step], 1))
            if steps & {"apps", "firmware", "simulator"} and not Path(".pio/puzzle-lua/lua-5.4.8/src/ldo.c").exists():
                if not pool.submit(check, "prepare", 1, (), False, False).result():
                    return False
            # verify.sh uses four jobs and has a 60s timeout. Avoid competing compilers.
            apps_ok = "apps" not in steps or pool.submit(lane, ["apps"], 4).result()
            if "python" in steps:
                tasks.append(pool.submit(lane, ["python"], 4))
            # Both PlatformIO builds generate the same headers. Keep them in one lane.
            builds = ["firmware", "simulator", "screens", "fuzz"]
            if steps.intersection(builds) and "cpp" in steps and jobs > 1:
                tasks.append(pool.submit(lane, builds, jobs // 2))
                jobs -= jobs // 2
                builds = []
            tasks.append(pool.submit(lane, ["cpp", *builds, "sanitize"], jobs))
            results = [task.result() for task in tasks]
            return apps_ok and all(results)
        except KeyboardInterrupt:
            STOP.set()
            raise


def main():
    os.chdir(ROOT)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("steps", nargs="*", metavar="STEP", help=", ".join(STEPS))
    parser.add_argument("--all", action="store_true", help="include the simulator, page fuzzing and memory checks")
    parser.add_argument("--fix", action="store_true", help="format changed C++ files in place")
    parser.add_argument("-j", "--jobs", type=int, default=min(os.cpu_count() or 4, 8))
    args = parser.parse_args()
    if args.jobs < 1 or set(args.steps) - set(STEPS) or (args.all and args.steps):
        parser.error("choose --all or named steps and a positive job count")
    files = changed()
    suffixes = {".cpp", ".h", ".hpp", ".cc", ".c", ".cxx", ".hh"}
    sources = sorted(f for f in files if Path(f).suffix in suffixes and Path(f).is_file())
    steps = set(STEPS if args.all else args.steps or affected(files))
    if args.fix or not args.steps:
        steps.add("format")
    return validate(steps, args.jobs, sources, args.fix)


if __name__ == "__main__":
    try:
        sys.exit(0 if main() else 1)
    except KeyboardInterrupt:
        sys.exit(130)
