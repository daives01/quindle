"""Let CMake compile the same harnesses as the standalone scripts."""
from pathlib import Path
import sys


def emit_sources(files):
    if sys.argv[1:2] != ["--generate"]:
        return
    output = Path(sys.argv[2])
    output.mkdir(parents=True, exist_ok=True)
    for name, content in files.items():
        (output / name).write_text(content)
    sys.exit()
