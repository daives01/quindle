"""Cuts the fixed cost of a firmware build.

Always: remembers work PlatformIO and SCons repeat, and header dependencies between
builds. The firmware stays the same, byte for byte.

With QUINDLE_FAST_LINK=1: also links in about half the time, for checking that a change
builds and fits. The code is the same but laid out differently, so build without it
before installing on a reader.
"""

import os
import re
from pathlib import Path

import SCons.Node.FS
from SCons.Script import SetOption

Import("env")  # noqa: F821 -- provided by PlatformIO

# Reuse each file's header list until the file or one of those headers changes.
SetOption("implicit_cache", True)

# File name matching in the linker is slower with a UTF-8 locale.
env["ENV"]["LC_ALL"] = "C"


def remember_library_builds():
    builder = env.ConfigureProjectLibBuilder.method.__globals__["LibBuilderBase"]
    build = builder.build

    # PlatformIO walks a library again for every path that leads to it. Only the first
    # visit does anything.
    def build_once(self):
        if getattr(self, "quindle_built", False):
            return []
        libs = build(self)
        self.quindle_built = True
        return libs

    builder.build = build_once

    # Which library a header belongs to, asked thousands of times for the same pairs.
    contains = builder.is_common_builder
    known = {}

    def contains_once(self, root_path, child_path):
        key = (root_path, child_path)
        if key not in known:
            known[key] = contains(self, root_path, child_path)
        return known[key]

    builder.is_common_builder = contains_once


def remember_folders():
    finder = SCons.Node.FS.FileFinder
    lookup = finder.filedir_lookup
    known = {}

    def lookup_once(self, p, fd=""):
        key = (p, fd or self.default_filedir)
        if key not in known:
            known[key] = lookup(self, p, fd)
        return known[key]

    finder.filedir_lookup = lookup_once


remember_library_builds()
remember_folders()


# The Xtensa linker keeps constants close to the code that uses them. For almost every
# constant it measures the whole program again, but never looks past an assignment in
# the linker script. So give each folder and library its own entry: constants, code,
# then an assignment that changes nothing.
def split_linker_script(target, source, env):
    stock = next(
        path for path in (Path(env.subst(str(d))) / "sections.ld" for d in env["LIBPATH"]) if path.exists()
    )
    folders = {os.path.dirname(str(node)) for node in source if str(node).endswith(".o")}
    folders = sorted(folders, key=lambda folder: (-folder.count("/"), folder))
    libraries = dict.fromkeys(
        os.path.basename(name) if name.endswith(".a") else f"lib{name}.a"
        for name in map(str, env.Flatten(env["LIBS"]))
        if not name.startswith("-")
    )
    lines = []
    found = False
    for line in stock.read_text(encoding="utf-8").splitlines(keepends=True):
        if line.startswith(" *(EXCLUDE_FILE(") and " .literal " in line:
            found = True
            excluded = re.search(r"EXCLUDE_FILE\(([^)]*)\)", line)[1].split()
            for folder in folders:
                lines.append(f" {folder}/*(.literal .literal.*) {folder}/*(.text .text.*) . = .;\n")
            for library in libraries:
                own = [name for name in excluded if name.lstrip("*").split(":")[0] == library]
                if f"*{library}" in own:
                    continue
                skip = f"EXCLUDE_FILE({' '.join(own)}) " if own else ""
                lines.append(
                    f" *{library}:({skip}.literal {skip}.literal.*) *{library}:({skip}.text {skip}.text.*) . = .;\n"
                )
        lines.append(line)
    if not found:
        raise RuntimeError(f"{stock} has changed; update scripts/fast_build.py")
    script = Path(env.subst("$BUILD_DIR")) / "fast_link" / "sections.ld"
    script.parent.mkdir(exist_ok=True)
    script.write_text("".join(lines), encoding="utf-8")


if os.environ.get("QUINDLE_FAST_LINK") == "1":
    print("Fast link: for checking only, not for installing")
    # The linker uses the first sections.ld it finds.
    env.Prepend(LINKFLAGS=["-L$BUILD_DIR/fast_link"])
    env.AddPreAction("$BUILD_DIR/${PROGNAME}.elf", split_linker_script)
