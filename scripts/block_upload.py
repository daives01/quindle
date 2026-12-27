"""Refuse upload and erase: PlatformIO would also write a bootloader and partition table."""
from SCons.Script import COMMAND_LINE_TARGETS

# Default 'pio run' has no explicit target. Only permit named local build tasks.
for target in COMMAND_LINE_TARGETS:
    if target not in {"buildprog", "size", "clean", "compiledb", "envdump", "idedata", "__idedata"}:
        raise RuntimeError("This build never touches a reader. Install the app image from the reader's SD firmware menu.")
