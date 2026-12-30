<h1 align="center">Quindle</h1>

<p align="center">E-reader firmware for the Xteink X4 Pro.</p>

<p align="center">
  <a href="#install">Install</a> ·
  <a href="#build">Build</a> ·
  <a href="#guides">Guides</a> ·
  <a href="apps/README.md">Write an app</a>
</p>

<p align="center">
  <img src="docs/screens.png" alt="Three screens: Home with the current book and recent covers, the Apps grid, and a nonogram" />
</p>

Quindle is a personal fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader), built only for the X4 Pro. It changes the Home, Library and lock screens, and adds apps for library loans, news and puzzles, and support for small Lua apps.

## Changes from CrossPoint

- **Home:** shows the current book and recent books with their covers.
- **Library:** can be shown as a list or a grid of covers, and sorted by series.
- **Reading:** search inside a book, tap the bottom left for the page, time left or clock, and go back after a jump.
- **Clock:** sets its time and zone over Wi-Fi. The zone comes from the weather town or, without one, from [ipinfo.io](https://ipinfo.io), which sees your IP address.
- **Libby:** borrowed ebooks download straight to the reader. You need a library card and a [ByteBooks ID](https://dtsbytebooks.com/register), which replaced the Adobe ID. Your holds are listed too. If Libby blocks a download, the reader shows a page where you add the loan’s `.acsm` file from its website. You can also copy the file to the card and tap the loan again.
- **News:** saves articles from RSS and Atom feeds to read offline.
- **Stats:** reading time, streak and time left in the current book.
- **Clippings:** the passages you saved from every book.
- **Puzzles:** 4,500 chess puzzles, 1,500 Sudoku grids, nonograms and Minesweeper. They work offline.
- **Lua apps:** you can add your own by copying a file to the SD card. See the [app guide](apps/README.md).
- **Lock screen:** shows the current book's cover, your own pictures, a random clipping, or a calendar with the weather. The forecast comes from [Open-Meteo](https://open-meteo.com), which receives the town you pick.
- **Interface:** less text on each screen.

CrossPoint's other features are still included: EPUB, TXT and XTC books, highlights, dictionaries, custom fonts, plugins, progress sync and Wi-Fi transfer.

## Install

> [!WARNING]
> Quindle is only for the Xteink X4 Pro. Never flash a bootloader or partition table.

The reader must already be running CrossPoint, since you install Quindle from its settings menu. Later updates install over Wi-Fi from **Settings → System → Check for Updates**.

1. Back up the SD card.
2. Download the `.bin` file from the [latest release](https://github.com/daives01/quindle/releases/latest) and copy it to the card.
3. On the reader, open **Settings → System → SD Card Firmware Update** and pick the file.

## Build

You need [uv](https://docs.astral.sh/uv/).

```sh
git clone --recursive https://github.com/daives01/quindle
cd quindle
sh apps/prepare.sh    # fetches Lua
uv tool run --python 3.13 --from platformio --with-requirements requirements.txt pio run
```

The firmware is `.pio/build/quindle/firmware.bin`. The build never writes to a reader.

### Check a change

```sh
python3 scripts/check.py              # staged, unstaged and untracked changes
python3 scripts/check.py --fix        # format changed C++ files first
python3 scripts/check.py cpp firmware # named steps
python3 scripts/check.py --all        # include the simulator, page fuzzing and memory checks
```

Steps are `format`, `cpp` (CMake), `python`, `apps`, `node`, `firmware`, `simulator` (SDL2), `screens`, `fuzz` and `sanitize`.
`screens` saves the main screens in light and dark mode to `.pio/screens/`.
Use `fuzz` after changing page rendering. It builds the simulator with page checks enabled, then turns pages at random.
`sanitize` runs the `cpp` tests with memory-error checks. Use it after changing a file parser.
Logs are in `.pio/check/`.

The checker uses `QUINDLE_FAST_LINK=1`. Rebuild with the normal command above before installing.

### Release

Raise `VERSION` in `src/Branding.h`, commit and push. Then:

```sh
python3 scripts/release.py              # tests, builds and packages
python3 scripts/release.py --publish    # does the same, then releases it on GitHub
```

Everything is built on your computer. Readers find the release under **Settings → System → Check for Updates**.

## Guides

- [Write an app](apps/README.md)
- [Add a dictionary](docs/dictionary.md)
- [Add fonts](docs/sd-card-fonts.md)
- [Plugins](docs/sd-plugins.md)
- [Web API](docs/webserver-endpoints.md)
- [File formats](docs/file-formats.md)

## License

The source is [MIT](LICENSE), and most of it was written by the CrossPoint contributors. Built firmware is GPLv3 because it includes wolfSSL. [Licenses](licenses/README.md) has the details.

Quindle is not affiliated with Xteink.
