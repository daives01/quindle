#!/usr/bin/env python3
"""Read a generated book in the simulator with random gestures and settings.

Needs a simulator built with -DQUINDLE_CHECK_PAGES, which draws every page about to be shown a second
time and logs whether both are the same.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import random
import re
import shutil
import struct
import subprocess
import tempfile
import zipfile
import zlib

REPO = Path(__file__).resolve().parents[1]
WORDS = (
    "the of and lamp river quiet office waffle fjord AVATAR difficult running because however letter "
    "suddenly “quoted” it’s — naïve Zürich 1984 Type Toy affluent bookbinder illumination extraordinarily"
).split()
ARABIC = "كان يا ما في قديم الزمان ملك عظيم يحب القراءة والكتب الجميلة".split()
HEBREW = "היה היה פעם מלך גדול אשר אהב לקרוא ספרים יפים".split()


def png(width, height, rng):
    rows = b"".join(b"\0" + bytes((x * 255 // width + rng.randrange(20)) % 256 for x in range(width)) for _ in range(height))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    header = struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def write_book(path, rng):
    """A book with every kind of page: plain, styled, linked, right to left, with pictures, nearly empty."""
    count = 9

    def words(source, low, high):
        out = []
        for _ in range(rng.randrange(low, high)):
            word = rng.choice(source)
            if rng.random() < 0.08:
                word = rng.choice(("<b>{}</b>", "<i>{}</i>", "<b><i>{}</i></b>", "<u>{}</u>", "<sup>{}</sup>")).format(word)
            out.append(word)
        return " ".join(out)

    def chapter(n):
        kind = ("plain", "styled", "links", "arabic", "short", "pictures", "hebrew", "plain", "links")[n]
        body = [f'<h1 id="top">Chapter {n + 1}</h1>']
        for i in range(2 if kind == "short" else 45):
            source = {"arabic": ARABIC, "hebrew": HEBREW}.get(kind, WORDS)
            text = words(source, 5, 110)
            if kind == "links" and rng.random() < 0.6:
                target = rng.randrange(count)
                text += f' <a href="c{target}.xhtml#p{rng.randrange(40)}">see there</a><a epub:type="noteref" href="#n{i % 5}">{i}</a>'
            if kind == "styled" and i % 6 == 0:
                body.append(f"<blockquote><p>{text}</p></blockquote><hr/>")
            elif kind == "styled" and i % 6 == 3:
                body.append("<ul>" + "".join(f"<li>{words(source, 2, 12)}</li>" for _ in range(5)) + "</ul>")
            else:
                right = ' dir="rtl"' if source is not WORDS else ""
                body.append(f'<p id="p{i}"{right}>{text}</p>')
            if kind == "pictures" and i % 7 == 2:
                body.append(f'<p><img src="{rng.choice(("a", "b"))}.png" alt=""/></p>')
        if kind == "links":
            body += [f'<aside epub:type="footnote" id="n{i}"><p>{words(WORDS, 4, 30)}</p></aside>' for i in range(5)]
        return (
            '<?xml version="1.0" encoding="utf-8"?><html xmlns="http://www.w3.org/1999/xhtml" '
            'xmlns:epub="http://www.idpf.org/2007/ops"><head><title>x</title><style>blockquote{margin:1em 2em}'
            "p{text-indent:1em}</style></head><body>" + "".join(body) + "</body></html>"
        )

    ids = range(count)
    manifest = "".join(f'<item id="c{i}" href="c{i}.xhtml" media-type="application/xhtml+xml"/>' for i in ids)
    manifest += '<item id="a" href="a.png" media-type="image/png"/><item id="b" href="b.png" media-type="image/png"/>'
    manifest += '<item id="nav" href="nav.xhtml" properties="nav" media-type="application/xhtml+xml"/>'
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
            f'<manifest>{manifest}</manifest><spine>{"".join(f"<itemref idref=%sc{i}%s/>" % (chr(34), chr(34)) for i in ids)}</spine></package>',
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
    for _ in range(6):
        do("DOWN", 600)
    do("QUIT", 0)
    return ";".join(events)


def session(program, seed, seconds, font, keep):
    with tempfile.TemporaryDirectory(prefix="fuzz-reader-", ignore_cleanup_errors=True) as directory:
        return read(program, seed, seconds, font, keep, Path(directory))


def read(program, seed, seconds, font, keep, root):
    rng = random.Random(seed)
    (root / "Books").mkdir()
    (root / ".crosspoint").mkdir()
    write_book(root / "Books/Fuzz.epub", rng)
    if font:
        (root / "fonts").mkdir()
        shutil.copyfile(font, root / "fonts" / font.name)
    chosen = settings(rng, font)
    (root / ".crosspoint/settings.json").write_text(json.dumps(chosen))
    env = dict(
        os.environ,
        CROSSPOINT_SIM_HIDDEN="1",
        CROSSPOINT_SIM_SD=str(root),
        CROSSPOINT_SIM_HTTP_PORT=str(20000 + seed % 20000),
        CROSSPOINT_SIM_INPUT_SCRIPT=script(rng, seconds, chosen["orientation"] % 2 == 1),
    )
    log = root / "log.txt"
    with log.open("wb") as out:
        try:
            code = subprocess.run([program], env=env, stdout=out, stderr=out, timeout=seconds + 90).returncode
        except subprocess.TimeoutExpired:
            code = "hung"
    text = log.read_text(errors="replace")
    result = {
        "seed": seed,
        "code": code,
        "checked": len(re.findall(r"\[CHECK\] Page \S+ same", text)),
        "marked": len(re.findall(r"highlighted_words=[1-9]", text)),
        "ahead": len(re.findall(r"Drew page", text)),
        "wrong": re.findall(r".*\[CHECK\] (?!Page \S+ same).*", text),
        "errors": sorted(set(re.sub(r"^\[\d+\] ", "", line) for line in re.findall(r".*\[ERR\].*|.*(?:Sanitizer|runtime error).*", text))),
    }
    if keep and (code or result["wrong"]):
        shutil.copy2(log, keep / f"{seed}.log")
        (keep / f"{seed}.json").write_text(json.dumps({"settings": chosen, "script": env["CROSSPOINT_SIM_INPUT_SCRIPT"]}, indent=1))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", type=Path, default=REPO / ".pio/build/simulator/program")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--sessions", type=int, default=8)
    parser.add_argument("--seconds", type=int, default=40)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--font", type=Path, help="a TrueType font to use in some sessions")
    parser.add_argument("--keep", type=Path, help="folder for the logs of failed sessions")
    args = parser.parse_args()
    if args.keep:
        args.keep.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(args.jobs) as pool:
        seeds = range(args.seed, args.seed + args.sessions)
        results = list(pool.map(lambda seed: session(args.program, seed, args.seconds, args.font, args.keep), seeds))
    for r in results:
        print(f"seed {r['seed']}: {r['checked']} pages checked, {r['ahead']} drawn ahead, {r['marked']} drawn with marks, exit {r['code']}")
        for line in r["wrong"][:5] + r["errors"][:8]:
            print("   ", line[:200])
    checked = sum(r["checked"] for r in results)
    failed = [r["seed"] for r in results if r["code"] or r["wrong"] or not r["checked"]]
    print(f"{checked} pages checked in {len(results)} sessions, failed: {failed or 'none'}")
    return bool(failed)


if __name__ == "__main__":
    raise SystemExit(main())
