"""Limits shared by the app builder and the firmware bundle."""
import re


def validate(text, name):
    parts = re.split(rb"\r?\n-- data\r?\n", text, maxsplit=1)
    if not 0 < len(parts[0]) <= 8192 or len(text) > 524288:
        raise ValueError(f"Invalid app size: {name}")
    if len(parts) == 2:
        rows = parts[1].split(b"\n")
        if len(rows) < 2 or rows[-1] or len(set(map(len, rows[:-1]))) != 1 or not 1 <= len(rows[0].removesuffix(b"\r")) <= 128:
            raise ValueError(f"Invalid records: {name}")
