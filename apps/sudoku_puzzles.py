"""Choose Sudoku grids from the Sudoku Exchange puzzle bank (public domain) and add their solutions.

https://github.com/grantm/sudoku-exchange-puzzle-bank, rated by Sukaku Explainer: easy below 1.5, medium below 2.5,
hard below 5.0. Writes sudoku-puzzles.txt: 1-9 for a given digit, a-i for the solution of a blank.
  python apps/sudoku_puzzles.py FOLDER  (easy.txt, medium.txt, hard.txt)
"""
import sys
from pathlib import Path

PER_LEVEL = 500
PEERS = [{j for j in range(81) if j // 9 == i // 9 or j % 9 == i % 9 or
          (j // 27, j % 9 // 3) == (i // 27, i % 9 // 3)} - {i} for i in range(81)]
def solutions(grid, limit=2):
    best = None
    for i in range(81):
        if grid[i] == '0':
            options = set('123456789') - {grid[j] for j in PEERS[i]}
            if best is None or len(options) < len(best[1]): best = i, options
            if len(options) < 2: break
    if best is None: return [grid]
    out = []
    for digit in sorted(best[1]):
        out += solutions(grid[:best[0]] + digit + grid[best[0] + 1:], limit - len(out))
        if len(out) >= limit: break
    return out
if __name__ == '__main__':
    out = []
    for name in ('easy', 'medium', 'hard'):
        rows = [r.split() for r in (Path(sys.argv[1]) / f'{name}.txt').read_text().splitlines()[:40000] if len(r) >= 98]
        rows.sort(key=lambda r: (float(r[2]), r[0]))
        # Spread over the ratings of the level, from easy to hard.
        for i in range(PER_LEVEL):
            grid = rows[i * len(rows) // PER_LEVEL][1]
            solved = solutions(grid)
            assert len(solved) == 1, grid
            out.append(''.join(g if g != '0' else chr(48 + int(s) + 48) for g, s in zip(grid, solved[0])))
    assert len(set(out)) == 3 * PER_LEVEL and all(len(r) == 81 for r in out)
    Path(__file__).with_name('sudoku-puzzles.txt').write_text('\n'.join(out) + '\n')
