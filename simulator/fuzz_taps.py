#!/usr/bin/env python3
"""Wander for N simulated seconds, then check that Back can reach Home."""

import argparse
from pathlib import Path
import random
import tempfile

if __package__:
    from .scenario import GAMES, illustrated
    from .sim import PROGRAM, errors, run, write_epub
else:
    from scenario import GAMES, illustrated
    from sim import PROGRAM, errors, run, write_epub


BACK_SWIPE = "SWIPE:0.01,0.25,0.7,0.25,220"


def journey(rng, seconds):
    events = ["0:WAIT:SCREEN:.*Library.*Apps"]
    game = rng.choice(list(GAMES))
    start = rng.choice([
        ["Library"], ["Apps", game, GAMES[game]], ["TAP:0.94,0.05", "Settings"],
        ["Library", "Fuzz"], ["Apps"], [],
    ])
    now = 500
    while now < seconds * 1000:
        if start:
            label = start.pop(0)
            action = label if ":" in label else "TAPTEXT:" + label
        elif rng.random() < 0.7:
            x = rng.random()
            y = rng.random() if rng.random() < 0.6 else rng.choice((0.94, 0.06))
            action = f"TAP:{x:.3f},{y:.3f},{rng.choice((80, 80, 80, 900))}"
        else:
            action = rng.choice([BACK_SWIPE, "DOWN", "UP", "SWIPE:0.5,0.7,0.5,0.2", "HOME"])
        events.append(f"{now}:{action}")
        now += 1350 if action.endswith(",900") else 650

    # On the reading surface a right swipe turns pages. Use the Back key to leave.
    events.extend([f"{now}:SHOT:{{marker}}", f"{now}:WAIT:captured .*/before-back[.]bmp"])
    events.extend(f"{i * 650}:BACK" for i in range(8))
    events.append("5500:QUIT")
    return ";".join(events)


def session(program, seed, seconds):
    rng = random.Random(seed)
    settings = dict(orientation=rng.randrange(4), screenInverted=rng.randrange(2),
                    readerMenuStyle=rng.randrange(2), libraryGridView=0)
    steps = journey(rng, seconds)
    with tempfile.TemporaryDirectory(prefix="taps-") as directory:
        root = Path(directory)
        (root / "Books").mkdir()
        write_epub(root / "Books/Fuzz.epub", rng, 4, illustrated)
        script = steps.format(marker=root / "before-back.bmp")
        code, log = run(program, root, settings, script, speed=4, timeout=seconds / 4 + 15)
    failures = errors(log)
    if code:
        failures.append(f"exit {code}")
    failures.extend(line for line in log.splitlines() if "[CHECK]" in line and "DIFFERENT" in line)
    # Back on Home can reopen a book, so look for any visit during the final presses.
    before, marker, after = log.partition("[SIM] captured ")
    activity = before.rpartition("Entering activity: ")[2].partition("\n")[0]
    if not marker:
        failures.append("did not finish wandering")
    elif activity.strip() != "Home" and "Entering activity: Home" not in after:
        screen = before.rpartition("[SIM] SCREEN:")[2].partition("\n")[0]
        failures.append(f"Back did not reach Home from {screen[:120]}")
    if failures:
        print(f"python3 simulator/fuzz_taps.py --seed {seed} --sessions 1 --seconds {seconds}",
              settings, *failures, steps, sep="\n", flush=True)
    return bool(failures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--program", type=Path, default=PROGRAM)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--sessions", type=int, default=8)
    parser.add_argument("--seconds", type=int, default=30)
    args = parser.parse_args()
    if not args.program.is_file():
        parser.error(f"program not found: {args.program}")
    if args.seconds < 1 or args.sessions < 1:
        parser.error("seconds and sessions must be positive")
    seeds = range(args.seed, args.seed + args.sessions)
    failed = [seed for seed in seeds if session(args.program, seed, args.seconds)]
    print(f"{len(seeds)} sessions, failed seeds: {failed or 'none'}")
    return bool(failed)


if __name__ == "__main__":
    raise SystemExit(main())
