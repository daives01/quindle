#!/usr/bin/env python3
"""Read a generated book in the simulator with random gestures and settings.

Needs a simulator built with -DQUINDLE_CHECK_PAGES, which draws every page about to be shown a second
time and logs whether both are the same.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import random
import re
import shutil
import tempfile

if __package__:
    from .sim import PROGRAM, errors, run, write_epub
else:
    from sim import PROGRAM, errors, run, write_epub

WORDS = (
    "the of and lamp river quiet office waffle fjord AVATAR difficult running because however letter "
    "suddenly “quoted” it’s — naïve Zürich 1984 Type Toy affluent bookbinder illumination extraordinarily"
).split()
ARABIC = "كان يا ما في قديم الزمان ملك عظيم يحب القراءة والكتب الجميلة".split()
HEBREW = "היה היה פעם מלך גדול אשר אהב לקרוא ספרים יפים".split()


def write_book(path, rng):
    """A book with every kind of page: plain, styled, linked, right to left, with pictures, nearly empty."""
    kinds = ["plain", "styled", "links", "arabic", "short", "pictures", "hebrew", "pictures", "links"]
    rng.shuffle(kinds)
    count = len(kinds)

    def words(source, low, high):
        out = []
        for _ in range(rng.randrange(low, high)):
            word = rng.choice(source)
            if rng.random() < 0.08:
                word = rng.choice(("<b>{}</b>", "<i>{}</i>", "<b><i>{}</i></b>", "<u>{}</u>", "<sup>{}</sup>")).format(word)
            out.append(word)
        return " ".join(out)

    def chapter(n):
        kind = kinds[n]
        body = [f'<h1 id="top">Chapter {n + 1}</h1>']
        for i in range(2 if kind == "short" else 22):
            source = {"arabic": ARABIC, "hebrew": HEBREW}.get(kind, WORDS)
            text = words(source, 5, 110)
            if kind == "links" and rng.random() < 0.6:
                target = rng.randrange(count)
                text += f' <a href="c{target}.xhtml#p{rng.randrange(20)}">see there</a><a epub:type="noteref" href="#n{i % 5}">{i}</a>'
            if kind == "styled" and i % 6 == 0:
                body.append(f"<blockquote><p>{text}</p></blockquote><hr/>")
            elif kind == "styled" and i % 6 == 3:
                body.append("<ul>" + "".join(f"<li>{words(source, 2, 12)}</li>" for _ in range(5)) + "</ul>")
            else:
                right = ' dir="rtl"' if source is not WORDS else ""
                body.append(f'<p id="p{i}"{right}>{text}</p>')
            if rng.random() < (0.5 if kind == "pictures" else 0.15):
                body.append(f'<p><img src="{rng.choice(("a", "b"))}.png" alt=""/></p>')
        if kind == "links":
            body += [f'<aside epub:type="footnote" id="n{i}"><p>{words(WORDS, 4, 30)}</p></aside>' for i in range(5)]
        return (
            '<?xml version="1.0" encoding="utf-8"?><html xmlns="http://www.w3.org/1999/xhtml" '
            'xmlns:epub="http://www.idpf.org/2007/ops"><head><title>x</title><style>blockquote{margin:1em 2em}'
            "p{text-indent:1em}</style></head><body>" + "".join(body) + "</body></html>"
        )

    write_epub(path, rng, count, chapter)


def settings(rng, font):
    choice = lambda usual, *rest: usual if rng.random() < 0.6 else rng.choice(rest)
    chosen = {
        "refreshFrequency": rng.randrange(5),
        "screenInverted": int(rng.random() < 0.2),
        "lineHeight": rng.randrange(4),
        "wordSpacing": rng.choice((80, 100, 130)),
        "characterSpacing": choice(2, 0, 1, 3, 4),
        "screenMargin": rng.choice((0, 5, 20, 40)),
        "paragraphAlignment": rng.randrange(5),
        "embeddedStyle": rng.randrange(2),
        "focusReadingEnabled": int(rng.random() < 0.2),
        "hyphenationEnabled": rng.randrange(2),
        "orientation": choice(0, 1, 2, 3),
        "extraParagraphSpacing": rng.randrange(2),
        "textAntiAliasing": int(rng.random() < 0.8),
        "imageRendering": choice(0, 1, 2, 3),
        "readerMenuStyle": choice(1, 0),
        "pageTurnGesture": choice(0, 1, 2, 3),
        "previousPageGesture": choice(0, 1, 2, 3),
        "longPressButtonBehavior": rng.randrange(3),
        "statusBarChapterPageCount": rng.randrange(2),
        "statusBarBookProgressPercentage": rng.randrange(2),
        "statusBarProgressBar": rng.randrange(3),
        "statusBarTitle": rng.randrange(3),
        "statusBarBattery": rng.randrange(2),
        "fontSize": rng.choice((12, 14, 16, 18)),
        "sleepTimeoutMinutes": 30,
    }
    if font and rng.random() < 0.4:
        chosen["sdFontFamilyName"] = font.stem
    return chosen


def script(rng, seconds, wide):
    """Random reading, mostly page turns: bursts, pauses, and now and then everything else."""
    width, height = (800, 480) if wide else (480, 800)
    events = ["0:WAIT:setup|Home|Library", "1500:TAP:180,770", "2600:TAP:120,200", "3000:WAIT:Rendered page"]
    now = 0
    forward = ("DOWN", "RIGHT", f"SWIPE:{width - 60},300,60,300,90", f"TAP:{width - 25},{height // 2}")
    backward = ("UP", "LEFT", f"SWIPE:60,300,{width - 60},300,90", f"TAP:25,{height // 2}")

    def do(event, wait):
        nonlocal now
        events.append(f"{now}:{event}")
        now += wait

    def touch():
        return f"TAP:{rng.randrange(5, width - 5)},{rng.randrange(5, height - 5)}"

    while now < seconds * 1000:
        what = rng.random()
        if what < 0.68:
            gap = rng.choice((130, 200, 300, 450, 700, 1000, 2500))
            back = rng.random() < 0.35
            for _ in range(rng.randrange(1, 9)):
                if rng.random() < 0.12:
                    back = not back
                do(rng.choice(backward if back else forward), int(gap * rng.uniform(0.8, 1.3)) + 100)
        elif what < 0.73:
            do(f"{rng.choice(('UP', 'DOWN', 'LEFT', 'RIGHT'))}:900", 1500)
        elif what < 0.85:
            # The toolbar or menu, then taps in it.
            do(f"TAP:{width // 2},{height // 2}", rng.choice((150, 600)))
            for _ in range(rng.randrange(1, 5)):
                low = rng.random() < 0.6
                do(f"TAP:{rng.randrange(20, width - 20)},{rng.randrange(height * 5 // 8 if low else 20, height - 20)}", rng.choice((250, 700)))
            for _ in range(rng.randrange(1, 4)):
                do("BACK", 400)
        elif what < 0.95:
            # Hold a word, then Clip in the bar above it. Holding it again removes the clipping.
            x, y = rng.randrange(60, width - 60), rng.randrange(140, height - 80)
            for _ in range(rng.randrange(1, 4)):
                do(f"TAP:{x},{y},900", 1500)
                do(f"TAP:{width // 3},{y - 65}", 900)
        elif what < 0.98:
            do(touch(), 500)
        else:
            do("HOME", 1000)
            events.append(f"{now}:TAP:350,290")
            now += 1500
    # Whatever happened, end in the book.
    for event in ("BACK", "BACK", "HOME", "TAP:350,290"):
        do(event, 1200)
    # Reverse over the same pages to exercise both directions of the draw-ahead cache.
    for key in ("DOWN", "UP"):
        for _ in range(6):
            do(key, 600)
    do("QUIT", 0)
    return ";".join(events)


def session(program, seed, seconds, font, keep, speed):
    with tempfile.TemporaryDirectory(prefix="fuzz-reader-", ignore_cleanup_errors=True) as directory:
        return read(program, seed, seconds, font, keep, speed, Path(directory))


def read(program, seed, seconds, font, keep, speed, root):
    rng = random.Random(seed)
    (root / "Books").mkdir()
    write_book(root / "Books/Fuzz.epub", rng)
    if font:
        (root / "fonts").mkdir()
        shutil.copyfile(font, root / "fonts" / font.name)
    chosen = settings(rng, font)
    events = script(rng, seconds, chosen["orientation"] % 2 == 1)
    code, text = run(program, root, chosen, events, speed=speed, screen_text=False, timeout=seconds / speed + 20)
    result = {
        "seed": seed,
        "code": code,
        "checked": len(re.findall(r"\[CHECK\] (?:Page|Picture) \S+ same", text)),
        "pictures": len(re.findall(r"\[CHECK\] Picture", text)),
        "marked": len(re.findall(r"highlighted_words=[1-9]", text)),
        "ahead": len(re.findall(r"Drew page", text)),
        "wrong": re.findall(r".*\[CHECK\] (?!(?:Page|Picture) \S+ same).*", text),
        "errors": errors(text),
    }
    if keep and (code or result["wrong"]):
        shutil.copy2(root / "log.txt", keep / f"{seed}.log")
        (keep / f"{seed}.json").write_text(json.dumps({"settings": chosen, "script": events}, indent=1))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", type=Path, default=PROGRAM)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--sessions", type=int, default=8)
    parser.add_argument("--seconds", type=int, default=40)
    parser.add_argument("--jobs", type=int, choices=range(1, 7), default=4)
    parser.add_argument("--speed", type=int, choices=range(1, 11), default=5, help="simulated seconds per second")
    parser.add_argument("--font", type=Path, help="a TrueType font to use in some sessions")
    parser.add_argument("--keep", type=Path, help="folder for the logs of failed sessions")
    args = parser.parse_args()
    if args.keep:
        args.keep.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(args.jobs) as pool:
        seeds = range(args.seed, args.seed + args.sessions)
        results = list(pool.map(lambda seed: session(args.program, seed, args.seconds, args.font, args.keep, args.speed), seeds))
    for r in results:
        print(f"seed {r['seed']}: {r['checked']} pages checked, {r['pictures']} with pictures, {r['ahead']} drawn ahead, {r['marked']} drawn with marks, exit {r['code']}")
        for line in r["wrong"][:5] + r["errors"][:8]:
            print("   ", line[:200])
    checked = sum(r["checked"] for r in results)
    failed = [r["seed"] for r in results if r["code"] or r["wrong"] or not r["checked"]]
    print(f"{checked} pages checked in {len(results)} sessions, failed: {failed or 'none'}")
    return bool(failed)


if __name__ == "__main__":
    raise SystemExit(main())
