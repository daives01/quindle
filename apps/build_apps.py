"""Join each app's icon, code and data into built/.

  icons/NAME.txt + NAME-body.lua + records -> built/Name.lua

Lines such as "-- progress" stand for shared Lua helpers.
"""
from pathlib import Path
import nonograms
from app_format import validate

here = Path(__file__).parent
def build(app, name, records=(), **constants):
    assert len({len(r) for r in records}) < 2
    rows = (here / "icons" / f"{name}.txt").read_text().split()
    assert len(rows) in range(8, 33) and all(len(r) == len(rows) and set(r) <= set("#.") for r in rows), name
    body = (here / f"{name}-body.lua").read_text()
    for helper in ("progress", "clock"):
        body = body.replace(f"-- {helper}\n", (here / f"{helper}.lua").read_text())
    for constant, value in constants.items(): body = body.replace(constant, str(value))
    code = "-- icon\n" + "".join(f"-- {r}\n" for r in rows) + body
    if records: code += "-- data\n" + "\n".join(records) + "\n"
    text = code.encode("ascii")
    validate(text, app)
    (here / "built" / app).write_bytes(text)
    print(app, len(records), "records,", len(code), "bytes")
chess = (here / "chess-puzzles.txt").read_text().splitlines()
sudoku = (here / "sudoku-puzzles.txt").read_text().splitlines()
pictures, *patterns = nonograms.levels()
build("Chess.lua", "chess", chess, PER_LEVEL=len(chess) // 9)
build("Minesweeper.lua", "mines")
build("Nonograms.lua", "nonogram", pictures + sum(patterns, []), PICTURES=len(pictures), PER_LEVEL=nonograms.PER_LEVEL)
build("Sudoku.lua", "sudoku", sudoku, PER_LEVEL=len(sudoku) // 3)
