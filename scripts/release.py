#!/usr/bin/env python3
"""Test, build and package a release on this computer. With --publish, put it on GitHub."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

PROJECT_DIR = Path(__file__).resolve().parent.parent
OUTPUT = PROJECT_DIR / ".pio" / "release"
BOARD = "x4pro"
REPOSITORY = "daives01/quindle"


def run(*command: str | Path, env: dict[str, str] | None = None) -> None:
    print("$", *command, flush=True)
    if subprocess.run(command, cwd=PROJECT_DIR, env=env).returncode != 0:
        sys.exit(f"Stopped: {command[0]} failed. Nothing was published.")


def output(*command: str) -> str:
    return subprocess.check_output(command, cwd=PROJECT_DIR, text=True).strip()


def check_publishable(version: str) -> None:
    """The release must be exactly what GitHub's main holds, since its license file names the source."""
    if output("git", "status", "--porcelain"):
        sys.exit("Commit your changes first.")
    run("git", "fetch", "--quiet", "--tags", "origin")
    if output("git", "rev-parse", "HEAD") != output("git", "rev-parse", "origin/main"):
        sys.exit("Push main first, and release from it.")
    if output("git", "tag", "--list", version):
        sys.exit(f"{version} is already released. Raise VERSION in src/Branding.h.")
    run("gh", "auth", "status")


def notes() -> str:
    """The features and fixes since the last release."""
    tags = output("git", "tag", "--merged", "HEAD", "--sort=-version:refname", "--list", "[0-9]*").split()
    if not tags:
        return "First release. Only for the Xteink X4 Pro."
    subjects = output("git", "log", "--reverse", "--format=%s", f"{tags[0]}..HEAD").splitlines()
    changes = [s.split(": ", 1)[1] for s in subjects if s.startswith(("feat: ", "fix: "))]
    return "\n".join(f"- {change}" for change in changes) or "Small changes."


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--publish", action="store_true", help="create the GitHub release")
    args = parser.parse_args()

    branding = (PROJECT_DIR / "src" / "Branding.h").read_text(encoding="utf-8")
    version = re.search(r'VERSION\[\] = "([^"]+)"', branding).group(1)
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        sys.exit(f"The updater cannot compare version {version}.")
    if not (PROJECT_DIR / "freeink-sdk/libs/assets/Icons/lucide/LICENSE").is_file():
        sys.exit("Run git submodule update --init --recursive first.")
    if args.publish:
        check_publishable(version)
    revision = output("git", "rev-parse", "HEAD")

    run("cmake", "-S", "test", "-B", "build/test")
    run("cmake", "--build", "build/test", "-j", "4")
    run("ctest", "--test-dir", "build/test", "-j", "4", "--output-on-failure", "--progress")

    env = {k: v for k, v in os.environ.items() if k != "QUINDLE_FAST_LINK"}
    run("uv", "tool", "run", "--python", "3.13", "--from", "platformio", "--with-requirements", "requirements.txt",
        "pio", "run", "--silent", "-e", "quindle", env=env)

    shutil.rmtree(OUTPUT, ignore_errors=True)
    OUTPUT.mkdir(parents=True)
    firmware = OUTPUT / f"quindle-{version}-{BOARD}.bin"
    shutil.copyfile(PROJECT_DIR / ".pio" / "build" / "quindle" / "firmware.bin", firmware)
    if version.encode() + b"\0" not in firmware.read_bytes():
        sys.exit(f"The firmware is not version {version}.")
    licenses = OUTPUT / "LICENSE"
    run(sys.executable, "scripts/build_release_license.py", "--env", "quindle", "--output", licenses)
    print(f"\nPackaged {firmware}")

    text = notes()
    if not args.publish:
        print(f"\nRelease notes:\n{text}\n\nRun again with --publish to release it.")
        return
    if output("git", "rev-parse", "HEAD") != revision or output("git", "status", "--porcelain"):
        sys.exit("The source changed during the build. Nothing was published.")
    run("gh", "release", "create", version, firmware, licenses, "--repo", REPOSITORY, "--target", revision,
        "--title", f"Quindle {version}", "--notes", text)


if __name__ == "__main__":
    main()
