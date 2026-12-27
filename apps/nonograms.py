"""Make the nonogram records: 100 squares as 25 hex digits, then a 12-character name.

The pictures in nonograms.txt are drawn by hand. The rest are generated mirrored patterns. Every one can be solved
one line at a time, without guessing, and has at most four clues per line.
"""
import random
from functools import lru_cache
from pathlib import Path

N = 10
PER_LEVEL = 300
def clue(line): return tuple(len(run) for run in ''.join(line).replace('.', ' ').split())
@lru_cache(None)
def fits(runs, length=N):
    if not runs: return ('.' * length,)
    out = []
    for gap in range(length - sum(runs) - len(runs) + 2):
        head = '.' * gap + '#' * runs[0] + ('.' if len(runs) > 1 else '')
        out += [head + rest for rest in fits(runs[1:], length - len(head))]
    return tuple(out)
def passes(picture):
    """How many times all lines must be gone through to finish, or 0 when that is not enough."""
    clues = [clue(r) for r in picture] + [clue(c) for c in zip(*picture)]
    if max(map(len, clues)) > 4: return 0
    options = [fits(runs) for runs in clues]
    grid = [['?'] * N for _ in range(N)]
    count = 0
    while any('?' in r for r in grid):
        count += 1
        # Rows and columns of a pass both start from the same grid, like a careful reader would.
        found = []
        for i in range(2 * N):
            line = grid[i] if i < N else [grid[y][i - N] for y in range(N)]
            options[i] = [o for o in options[i] if all(a in ('?', b) for a, b in zip(line, o))]
            for j, seen in enumerate(zip(*options[i])):
                if line[j] == '?' and len(set(seen)) == 1: found.append((i, j, seen[0]))
        if not found: return 0
        for i, j, value in found:
            y, x = (i, j) if i < N else (j, i - N)
            grid[y][x] = value
    return count
def pattern(rng):
    """A blotchy pattern, mirrored left to right."""
    fill = rng.uniform(0.42, 0.62)
    half = [[rng.random() < fill for _ in range(N // 2)] for _ in range(N)]
    for _ in range(rng.choice((0, 1))):
        def near(y, x):
            cells = [half[b][min(a, N - 1 - a)] for b in range(y - 1, y + 2) for a in range(x - 1, x + 2)
                     if 0 <= b < N and 0 <= a < N]
            return sum(cells) / len(cells) + rng.uniform(-0.12, 0.12) > 0.5
        half = [[near(y, x) for x in range(N // 2)] for y in range(N)]
    return tuple(''.join('.#'[v] for v in row + row[::-1]) for row in half)
def record(picture, name=''):
    return f"{int(''.join(picture).replace('.', '0').replace('#', '1'), 2):025x}" + name.ljust(12)
def pictures():
    lines = Path(__file__).with_name('nonograms.txt').read_text().splitlines()
    out = []
    for i in range(0, len(lines), N + 1):
        name, picture = lines[i], lines[i + 1:i + 1 + N]
        assert len(picture) == N and all(len(r) == N and set(r) <= set('#.') for r in picture), name
        assert len(name) <= 12 and passes(picture), name
        out.append((passes(picture), record(picture, name)))
    return [r for _, r in sorted(out, key=lambda p: p[0])]
def levels():
    """The pictures, then easy, medium and hard patterns."""
    rng = random.Random(10)
    want = ((2, 3), (4, 5), (6, 99))
    found = [{} for _ in want]
    while any(len(f) < PER_LEVEL for f in found):
        picture = pattern(rng)
        if not 34 <= sum(r.count('#') for r in picture) <= 70: continue
        count = passes(picture)
        for level, (low, high) in zip(found, want):
            if low <= count <= high and len(level) < PER_LEVEL: level[record(picture)] = count
    return [pictures()] + [sorted(f, key=f.get) for f in found]
if __name__ == '__main__':
    for level in levels(): print(len(level), level[0], level[-1])
