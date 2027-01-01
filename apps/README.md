# Quindle apps

An app is one Lua file in `/Apps` on the card. The name is 1-32 letters, digits, `-` or `_`, then `.lua`. Progress is saved next to it as `.NAME.lua.save` and survives deleting the app.

## App format

```lua
-- icon
-- ..##..      a square of 8 to 32 rows, optional
-- app         lists it with the apps; without this line it is a game
return function(key, saved, data, seconds)
  return message, tools, cells, save, extra, levels, newBoard
end, {columns=8, rows=8}
-- data
one record per line, all the same length
```

Code may use 8 KiB before the exact `-- data` line. The whole file may use 512 KiB. End each fixed-width record with a newline (LF or CRLF). Records may contain up to 128 bytes before the newline.

Lua's standard libraries are not available. An app gets 64 KB of memory and 100,000 instructions per call. Each call may load eight records. Repeated reads of the last record are free.

| Input | Meaning |
| --- | --- |
| `key` | 0 at the start, 1 to 100 for a square (left to right, top to bottom; square 101 is 131 and so on), 101 and up for a tool, 121 to 130 for a level. 120 only passes on the time, before the app closes |
| `saved(i)` | byte `i` of the last save, 1 to 1024 |
| `data(n)` | record `n` as text, or nothing. `data(n, i)` is one byte, `data(n, i, j)` a part of it |
| `seconds` | playing time since the last call, up to 300 |

| Output | Meaning |
| --- | --- |
| `message` | up to 40 characters above the board, often `""` |
| `tools` | one button per character, or words as `"*Fill\|Mark"`; `*` fills a button and also makes a lone word such as `"*Next"` one button. `~` before a character makes its button gray, but taps still reach the app. `/` starts a second row |
| `cells` | a character code per square, or 1 to 9 for a printed digit (bold, on a dotted square); negative means filled (or framed, in chess) |
| `save` | up to 1,024 bytes, written when the app closes or the reader sleeps |
| `extra` | with `clues=true`: numbers for each column, then each row, such as `"3 1"`. With `notes=true`: small digits per square, 1 for a 1, 2 for a 2, 4 for a 3 and so on, added up |
| `levels` | optional menu shown before the board, up to 10 rows such as `"*Easy\|Hard"`. `*` marks the current level, whose name joins the title. Text after a colon goes on the right: `"Easy:12 of 500"`. Back returns to the menu |
| `newBoard` | optional boolean. True discards pending taps for the previous board. If omitted, the reader infers a change from the clues and cells |

Layout fields: `columns` (up to 10) and `rows` (up to 12), `box` (squares between heavy lines), `chess` (a checkered board where `KQRBNPkqrbnp` are pieces), `clues` and `notes`. Without a layout the board is 9 by 9 with heavy lines every 3 squares.

Only install apps you trust: the limits above are not a security audit.

## Build and test

```sh
sh apps/prepare.sh   # fetches Lua; rerun after an update
sh apps/verify.sh    # plays every puzzle on the computer
```

The firmware unpacks `built/` when `/Apps` is missing. Opening Apps updates unchanged stock files and leaves edits, deletions and saves alone. Before a release, add the size and SHA-256 of each outgoing version to `scripts/bundle_apps.py`.

`build_apps.py` makes the four apps in `built/` from their icon, code and puzzles. `progress.lua` counts the solved puzzles in three of them. These scripts make the puzzles:

- `sudoku_puzzles.py` picks 500 grids per level from the Sudoku Exchange bank and checks that each has one solution.
- `chess_puzzles.py` picks 500 puzzles for each category from the Lichess file. Mates are checked to have one solution; for the other categories that is up to Lichess.
- `nonograms.txt` holds the hand-drawn pictures. `nonograms.py` reads them and makes 300 patterns per level. Every one can be solved line by line without guessing.
- `pieces.py` converts the chess piece art.

## Credits

Chess puzzles come from the [Lichess database](https://database.lichess.org) (CC0) and Sudoku grids from the [Sudoku Exchange puzzle bank](https://github.com/grantm/sudoku-exchange-puzzle-bank) (public domain). See the `*-LICENSE` files for Lua and the chess pieces.
