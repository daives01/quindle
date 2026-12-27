"""Turn the 45x45 SVG chess pieces (see CBURNETT-LICENSE) into src/activities/puzzles/ChessPieces.h.

usage: uv run --with resvg-py --with pillow python apps/pieces.py FOLDER  (kl.svg, kd.svg, ...)
"""
import io, sys
from pathlib import Path
import resvg_py
from PIL import Image

SIZE = 48
def bits(on):
    out = []
    for y in range(SIZE):
        for x in range(0, SIZE, 8):
            out.append(sum(on(x + b, y) << (7 - b) for b in range(8)))
    return out
lines = ["#pragma once", "#include <cstdint>", "",
         "// Chess pieces by Colin M.L. Burnett, BSD license (apps/CBURNETT-LICENSE). Made by apps/pieces.py.",
         "// KQRBNP then kqrbnp. Each has two one-bit planes, high bit first: covered pixels, then black pixels.",
         f"inline constexpr int CHESS_PIECE_SIZE = {SIZE};",
         f"inline constexpr uint8_t CHESS_PIECES[12][2][CHESS_PIECE_SIZE * CHESS_PIECE_SIZE / 8] = {{"]
for color in "ld":
    for piece in "kqrbnp":
        svg = (Path(sys.argv[1]) / f"{piece}{color}.svg").read_text()
        if "viewBox" not in svg:
            svg = svg.replace("<svg ", '<svg viewBox="0 0 45 45" ', 1)
        im = Image.open(io.BytesIO(bytes(resvg_py.svg_to_bytes(svg_string=svg, width=SIZE * 4, height=SIZE * 4)))).convert("RGBA")
        im = im.resize((SIZE, SIZE), Image.BOX)
        px = im.load()
        solid = lambda x, y: 0 <= x < SIZE and 0 <= y < SIZE and px[x, y][3] > 110
        # One pixel of white around the piece keeps it clear of the dark squares.
        cover = bits(lambda x, y: any(solid(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)))
        black = bits(lambda x, y: solid(x, y) and px[x, y][0] < 140)
        lines.append("    {{" + ", ".join(f"0x{v:02x}" for v in cover) + "},")
        lines.append("     {" + ", ".join(f"0x{v:02x}" for v in black) + "}},")
lines.append("};")
Path(__file__).resolve().parent.parent.joinpath("src/activities/puzzles/ChessPieces.h").write_text("\n".join(lines) + "\n")
