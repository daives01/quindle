#!/usr/bin/env python3
"""Capture named screens in both themes. With no names, run the whole set.

python3 simulator/scenario.py home sudoku reader
uv run --no-project --with pillow simulator/scenario.py --sheet /tmp/screens.png
python3 simulator/scenario.py --compare /tmp/other-program
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path
import random
import re
import tempfile

if __package__:
    from .sim import PROGRAM, errors, run, write_epub
else:
    from sim import PROGRAM, errors, run, write_epub


GAMES = {"Chess": "Mate in 1", "Minesweeper": "Easy", "Nonograms": "Pictures", "Sudoku": "Easy"}
NAMES = ("home", "list", "grid", "apps", *map(str.lower, GAMES), "settings", "menu", "reader", "clip", "sleep", "resume")
ORIENTATIONS = ("portrait", "cw", "inverted", "ccw")


@dataclass(frozen=True)
class Scenario:
    name: str
    dark: bool
    orientation: int = 0

    @property
    def label(self):
        suffix = "-" + ORIENTATIONS[self.orientation] if self.name == "reader" else ""
        return self.name + suffix + ("-dark" if self.dark else "-light")


def illustrated(n):
    return (
        '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>River</title></head><body>'
        f'<h1 id="top">Chapter {n + 1}</h1><p><img src="a.png" alt=""/></p>'
        '<p>The quiet river.</p></body></html>'
    )


def capture(case, program, output):
    """Run one isolated journey. Return the BMPs and any failed assertions."""
    output.mkdir(parents=True, exist_ok=True)
    shots = []
    initial = []
    wake = []
    script = initial
    settings = dict(
        screenInverted=int(case.dark),
        libraryGridView=int(case.name == "grid"),
        orientation=case.orientation,
        readerMenuStyle=0,
        sleepScreen=int(not case.dark),
        refreshFrequency=5,  # Never schedule periodic page cleans.
    )

    if case.name == "grid":  # The clock may tick between its two shots.
        settings.update(statusBarInfo=0, clockShowHeader=0)

    def wait(pattern):
        script.append("0:WAIT:" + pattern)

    def screen(pattern):
        wait("SCREEN:.*" + pattern)

    def tap(label):
        script.append("0:TAPTEXT:" + label)

    def shot(name):
        path = output.resolve() / (name + ".bmp")
        path.unlink(missing_ok=True)
        shots.append(path)
        script.append(f"0:SHOT:{path}")
        wait(f"captured .*/{name}[.]bmp")

    name = case.name
    screen("Fuzz.*Library.*Apps")
    if name in ("list", "grid", "reader", "clip"):
        tap("Library")
        if name == "grid":
            screen("Author [|] Home")  # Covers replace the titles.
            shot("grid")
            script.append("0:TAP:0.66,0.054")  # Unlabelled view switch.
            screen("Recent.*Fuzz.*Nobody")
            script.append("0:TAP:0.66,0.054")
            screen("Author [|] Home")
            shot("grid-again")
        else:
            screen("Recent.*Fuzz.*Nobody")
        if name == "reader":
            tap("Fuzz")
            for page in range(1, 4):
                if page > 1:
                    script.append("0:UP" if case.orientation == 2 else "0:DOWN")
                screen(f"Chapter [|] {page}")
                wait("(Page|Picture) shown")  # Not its frame, shown while the picture is decoded.
                shot(f"page-{page}")
            if case.orientation == 0:
                for info in ("chapter-time", "book-time", "clock", "blank", "page-again"):
                    script.append("600:TAP:0.12,0.97")
                    script.append("700:WAIT:Rendered page")
                    shot(info)
                script.append("600:TAP:0.85,0.9")
                script.append("700:WAIT:Progress saved: spine=3")
                script.append("900:TAP:0.12,0.5")
                script.append("1000:WAIT:Progress saved: spine=2")
            script.append("0:TAP:0.5,0.5")
            screen("Select Chapter")
            shot("menu")
        if name == "clip":
            hold = "SWIPE:0.2,0.37,0.2,0.37,900"
            tap("Fuzz")
            screen("Chapter [|] 1")
            wait("Rendered page")
            script.append("300:" + hold)
            screen("Clip [|] Bookmark")
            shot("select")
            script.append("900:TAPTEXT:Clip")
            screen("Clipping saved")
            script.append("3500:" + hold)
            screen("Remove")
            shot("remove")
            script.append("900:TAPTEXT:Remove")
            screen("Clipping removed")
            shot("removed")
    elif name in ("apps", "resume") or name.capitalize() in GAMES:
        tap("Apps")
        screen("Games.*Chess")
        if name != "apps":
            game = "Minesweeper" if name == "resume" else name.capitalize()
            level = GAMES[game]
            tap(game)
            screen(level)
            tap(level)
            screen(f"{game}: {level}")
    elif name == "settings":
        script.append("0:TAP:0.94,0.05")  # Unlabelled Home menu icon.
        screen("Settings")
        tap("Settings")
        screen("Display")
    elif name == "menu":
        script.append("0:TAP:0.8,0.14")  # Above the book's title: does nothing.
        for tab, text in (("Home", "Open"), ("Library", "Author"), ("Apps", "Games"), ("Transfer", "Hotspot")):
            if tab != "Home":
                tap(tab)
                script.append(f"100:WAIT:SCREEN:.*{text}")
            script.append("500:TAP:0.86,0.105")  # The far corner of the touch target.
            script.append("600:WAIT:SCREEN:.*Files.*Settings")
            shot(tab.lower())
            if tab != "Transfer":
                script.append("300:TAP:0.3,0.7")  # Outside the menu: closes it.
                script.append(f"400:WAIT:SCREEN:.*{text}")
                script.append("300:WAIT:.")
        tap("Settings")
        script.append("100:WAIT:SCREEN:.*Display")
        shot("settings")
    if name in ("sleep", "resume"):
        script.append("0:SLEEP")
        screen("Going to sleep")
        wait("Entering deep sleep")
        shot("sleep")
        script.append("0:POWER")
        script = wake
        screen("Minesweeper: Easy" if name == "resume" else "Fuzz.*Library.*Apps")
        shot("wake")
    if not shots:
        shot(name)
    script.append("0:QUIT")
    with tempfile.TemporaryDirectory(prefix="scenario-") as directory:
        root = Path(directory)
        (root / "Books").mkdir()
        write_epub(root / "Books/Fuzz.epub", random.Random(1), 4, illustrated, cover=name == "grid")
        code, log = run(program, root, settings, ";".join(initial), wake=";".join(wake), speed=3)
    (output / "log.txt").write_text(log)
    failures = errors(log)
    if code:
        failures.append(f"exit {code}")
    failures.extend(check_refreshes(log, case.dark))
    failures.extend(re.findall(r".*\[CHECK\].*DIFFERENT.*", log))
    for path in shots:
        if not path.is_file():
            failures.append(f"missing {path.name}")
    if name == "reader" and case.orientation == 0 and not failures:
        pages = {path.stem: path.read_bytes() for path in shots}
        if pages["page-again"] != pages["page-3"] or len(set(pages.values())) != len(pages) - 2:
            failures.append("bottom-left taps did not cycle")
    if name == "grid" and not failures and shots[0].read_bytes() != shots[1].read_bytes():
        failures.append("covers changed after switching views")
    return shots, failures


def check_refreshes(log, dark):
    expected = "dark" if dark else "light"
    last = None
    allowed = ()
    for line in log.splitlines():
        # Sleep cleans while painting the logo. Wake cleans the retained image once.
        if line.startswith("[SIM] WAIT matched:"):
            continue
        if "Entering activity: Sleep" in line:
            allowed = ("light",)
        elif "Entering deep sleep" in line:
            allowed = ("dark",)
        elif match := re.match(r"\[SIM\] REFRESH (\w+) (\w+)", line):
            mode, last = match.groups()
            if mode == "half" and allowed and last == allowed[0]:
                allowed = allowed[1:]
            elif dark and mode in ("full", "half"):
                yield f"unexpected {mode} refresh ({last})"
        elif line.startswith("[SIM] captured "):
            if last != ("light" if line.endswith("/sleep.bmp") else expected):
                yield f"wrong polarity ({last}) at {line}"
            last = None
    if "[SIM] REFRESH " not in log:
        yield "missing refresh log"


def sheet(paths, target):
    from PIL import Image, ImageDraw

    columns = min(6, len(paths))
    canvas = Image.new("RGB", (columns * 224, ((len(paths) + columns - 1) // columns) * 340), "#dedede")
    draw = ImageDraw.Draw(canvas)
    for i, path in enumerate(paths):
        x, y = i % columns * 224, i // columns * 340
        with Image.open(path) as image:
            image.thumbnail((212, 304))
            canvas.paste(image, (x + (224 - image.width) // 2, y + (312 - image.height) // 2))
        label = path.parent.name
        if not label.startswith(path.stem + "-"):
            label += " / " + path.stem
        draw.text((x + 112, y + 322), label, fill="black", anchor="mm")
    target.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(target, "PNG")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", help=", ".join(NAMES))
    parser.add_argument("--program", type=Path, default=PROGRAM)
    parser.add_argument("--compare", type=Path, metavar="PROGRAM")
    parser.add_argument("--output", type=Path, default=Path(".pio/screens"))
    parser.add_argument("--sheet", type=Path)
    parser.add_argument("--jobs", type=int, choices=range(1, 7), default=4)
    args = parser.parse_args()
    for program in (args.program, args.compare):
        if program and not program.is_file():
            parser.error(f"program not found: {program}")
    if unknown := set(args.names) - set(NAMES):
        parser.error(f"unknown scenarios: {sorted(unknown)}")
    cases = [Scenario(name, dark, angle) for name in dict.fromkeys(args.names or NAMES)
             for angle in range(4 if name == "reader" else 1) for dark in (False, True)]
    paths = []
    failed = False
    changed = []
    with ThreadPoolExecutor(args.jobs) as pool:
        for program, folder in [(args.program, args.output), (args.compare, args.output / "compare")]:
            if not program:
                continue
            results = pool.map(lambda case: capture(case, program, folder / case.label), cases)
            for case, (shots, failures) in zip(cases, results):
                if failures:
                    print(folder / case.label / "log.txt", *failures, sep="\n  ")
                    failed = True
                    continue
                if folder == args.output:
                    paths.extend(shots)
                else:
                    for shot in shots:
                        other = args.output / case.label / shot.name
                        if other.exists() and shot.read_bytes() != other.read_bytes():
                            changed.append(str(shot.relative_to(folder.resolve())))
    if args.sheet and paths:
        try:
            sheet(paths, args.sheet)
        except ModuleNotFoundError:
            parser.error("--sheet needs Pillow. Run with uv run --no-project --with pillow")
    print(f"{len(paths)} screens in {args.output}")
    if args.compare and not failed:
        print("Changed:", ", ".join(changed) or "none")
    return failed


if __name__ == "__main__":
    raise SystemExit(main())
