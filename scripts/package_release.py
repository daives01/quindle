#!/usr/bin/env python3
"""Name the built firmware as the updater expects and add its license file."""

from __future__ import annotations

import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys

PROJECT_DIR = Path(__file__).resolve().parent.parent
BOARD = "x4pro"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=PROJECT_DIR / ".pio" / "release")
    args = parser.parse_args()

    branding = (PROJECT_DIR / "src" / "Branding.h").read_text(encoding="utf-8")
    version = re.search(r'VERSION\[\] = "([^"]+)"', branding).group(1)
    firmware = PROJECT_DIR / ".pio" / "build" / "quindle" / "firmware.bin"
    if not firmware.is_file():
        sys.exit("Build the firmware first.")
    image = firmware.read_bytes()
    if version.encode() + b"\0" not in image:
        sys.exit(f"The firmware is not version {version}. Build it again.")

    if not (PROJECT_DIR / "freeink-sdk/libs/assets/Icons/lucide/LICENSE").is_file():
        sys.exit("Run git submodule update --init --recursive first.")

    args.output.mkdir(parents=True, exist_ok=True)
    asset = args.output / f"quindle-{version}-{BOARD}.bin"
    shutil.copyfile(firmware, asset)
    licenses = args.output / "LICENSE"
    subprocess.run(
        [sys.executable, PROJECT_DIR / "scripts" / "build_release_license.py",
         "--env", "quindle", "--output", licenses],
        check=True,
    )
    print(f"gh release create {version} {asset} {licenses}")


if __name__ == "__main__":
    main()
