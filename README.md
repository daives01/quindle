# Quindle

E-reader firmware for the Xteink X4 Pro. It is a personal fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader).

![Home, Apps and a nonogram](docs/screens.png)

What it adds to CrossPoint:

- A cover-first Home and a Library with list and cover grid views
- Apps: chess puzzles, Sudoku, nonograms and Minesweeper, plus [your own in Lua](apps/README.md)
- Lock screens with the current book's cover or your own pictures
- Less text on every screen

It also reads EPUB, TXT and XTC, and keeps CrossPoint's dictionaries, highlights, fonts, plugins, sync and Wi-Fi transfer.

## Install

Only for the Xteink X4 Pro. The reader must already run CrossPoint, whose firmware menu does the install.

1. Back up the card.
2. Copy `quindle-<version>-x4pro.bin` from [Releases](https://github.com/daives01/quindle/releases) to the card, or build it.
3. On the reader, open Settings → System → SD Card Firmware Update and pick the file.

This writes only the app. Never flash a bootloader or partition table.

## Build

You need [uv](https://docs.astral.sh/uv/).

```sh
git clone --recursive https://github.com/daives01/quindle
cd quindle
sh apps/prepare.sh    # fetches Lua
uv tool run --python 3.13 --from platformio --with-requirements requirements.txt pio run
```

The app image is `.pio/build/quindle/firmware.bin`. The build refuses to upload to a reader.

## Test

```sh
cmake -S test -B build/test && cmake --build build/test -j && ctest --test-dir build/test -j
sh apps/verify.sh
for t in test/test_*.py; do uv run --no-project --with pillow --with freetype-py --with fonttools python "$t"; done
node test/test_webui_plugin_navigation.cjs
```

To run it on a computer, install SDL2 and build with `pio run -e simulator`. On macOS, first `git apply simulator/mac-sdk.patch`, and undo it afterwards with `git apply -R`.

## Guides

[Apps](apps/README.md) · [Dictionaries](docs/dictionary.md) · [Fonts](docs/sd-card-fonts.md) · [Plugins](docs/sd-plugins.md) · [Web API](docs/webserver-endpoints.md) · [File formats](docs/file-formats.md)

## License

The code is [MIT](LICENSE), and most of it was written by the CrossPoint contributors. Built firmware is GPLv3 because it includes wolfSSL. See [licenses](licenses/README.md).

Not affiliated with Xteink.
