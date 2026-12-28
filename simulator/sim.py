"""Isolated headless simulator runs."""

from itertools import count
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import zipfile
import zlib

REPO = Path(__file__).resolve().parents[1]
_PORTS = count(20000 + os.getpid() % 20000)
PROGRAM = REPO / ".pio/build/simulator/program"


def run(program, root, settings, script, *, wake="", speed=1, timeout=15, screen_text=True):
    (root / ".crosspoint").mkdir(exist_ok=True)
    (root / ".crosspoint/settings.json").write_text(json.dumps(settings))
    env = {key: value for key, value in os.environ.items() if not key.startswith("CROSSPOINT_SIM_")}
    env.update(
        SDL_VIDEODRIVER="dummy",
        SDL_RENDER_DRIVER="software",
        CROSSPOINT_SIM_HIDDEN="1",
        CROSSPOINT_SIM_SD=str(root),
        CROSSPOINT_SIM_HTTP_PORT=str(next(_PORTS)),
        CROSSPOINT_SIM_SCREEN_TEXT=str(int(screen_text)),
        CROSSPOINT_SIM_INPUT_SCRIPT=script,
        CROSSPOINT_SIM_INPUT_SCRIPT_AFTER_WAKE=wake,
        CROSSPOINT_SIM_SPEED=str(speed),
        CROSSPOINT_SIM_WAIT_TIMEOUT_MS=str(4000 * speed),
    )
    log = root / "log.txt"
    with log.open("wb") as out:
        try:
            code = subprocess.run([program.resolve()], env=env, stdout=out, stderr=out, timeout=timeout).returncode
        except subprocess.TimeoutExpired:
            code = "hung"
    return code, log.read_text(errors="replace")


def errors(text):
    return sorted({re.sub(r"^\[\d+\] ", "", line) for line in text.splitlines()
                   if re.search(r"\[ERR\]|Sanitizer|runtime error|\[SIM\] (WAIT timed out|Missing label)", line)})


def png(width, height, rng):
    rows = b"".join(b"\0" + bytes((x * 255 // width + rng.randrange(20)) % 256 for x in range(width)) for _ in range(height))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    header = struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def write_epub(path, rng, count, chapter, cover=False):
    ids = range(count)
    manifest = "".join(f'<item id="c{i}" href="c{i}.xhtml" media-type="application/xhtml+xml"/>' for i in ids)
    manifest += '<item id="a" href="a.png" media-type="image/png"/><item id="b" href="b.png" media-type="image/png"/>'
    if cover:
        manifest += '<item id="cover" href="cover.png" properties="cover-image" media-type="image/png"/>'
    manifest += '<item id="nav" href="nav.xhtml" properties="nav" media-type="application/xhtml+xml"/>'
    spine = "".join(f'<itemref idref="c{i}"/>' for i in ids)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as book:
        book.writestr("mimetype", "application/epub+zip", zipfile.ZIP_STORED)
        book.writestr(
            "META-INF/container.xml",
            '<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>'
            '<rootfile full-path="b.opf" media-type="application/oebps-package+xml"/></rootfiles></container>',
        )
        book.writestr(
            "b.opf",
            '<package version="3.0" xmlns="http://www.idpf.org/2007/opf" unique-identifier="u">'
            '<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="u">fuzz</dc:identifier>'
            "<dc:title>Fuzz</dc:title><dc:creator>Nobody</dc:creator><dc:language>en</dc:language></metadata>"
            f"<manifest>{manifest}</manifest><spine>{spine}</spine></package>",
        )
        toc = "".join(f'<li><a href="c{i}.xhtml#top">Chapter {i + 1}</a></li>' for i in ids)
        book.writestr(
            "nav.xhtml",
            '<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><body>'
            f'<nav epub:type="toc"><ol>{toc}</ol></nav></body></html>',
        )
        for i in ids:
            book.writestr(f"c{i}.xhtml", chapter(i))
        book.writestr("a.png", png(300, 200, rng))
        book.writestr("b.png", png(60, 40, rng))
        if cover:
            book.writestr("cover.png", png(200, 300, rng))
