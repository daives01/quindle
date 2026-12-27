#!/usr/bin/env python3
"""Run HalDisplay, the SDK's display class and its panel drivers against a recorded panel.

An argument sets how many random sessions each controller gets.
"""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
SDK = REPO / "freeink-sdk/libs/display/FreeInkDisplay"
DRIVERS = ("Ssd1677", "Uc8179", "Uc8279X4")

with tempfile.TemporaryDirectory(prefix="page-refresh-") as directory:
    root = Path(directory)
    # The SDK includes its bus by relative path, so the fake one has to sit in a copy.
    shutil.copytree(SDK / "src", root / "src", ignore=shutil.ignore_patterns("bus"))
    shutil.copytree(SDK / "include", root / "include")
    (root / "src/bus").mkdir()
    shutil.copy2(HERE.parent / "typing_refresh/stubs/EpdBus.h", root / "src/bus/EpdBus.h")
    (root / "bus").mkdir()
    (root / "bus/EpdBus.h").write_text('#pragma once\n#include "../src/bus/EpdBus.h"\n')
    for name in ("Arduino.h", "SPI.h", "sdkconfig.h"):
        shutil.copy2(SDK / "test/host/pro_stubs" / name, root / name)
    board = (SDK / "test/host/pro_stubs/BoardConfig.h").read_text()
    (root / "BoardConfig.h").write_text(
        board + "namespace BoardConfig { inline bool isEegoA4() { return false; } inline bool isPicco() { return false; } }\n"
    )
    shutil.copy2(HERE.parent / "typing_refresh/stubs/esp_heap_caps.h", root)
    shutil.copy2(HERE / "stubs/HalGPIO.h", root)
    for name in ("TypingRefresh.h", "TypingRefresh.cpp", "HalDisplay.h", "HalDisplay.cpp"):
        shutil.copy2(REPO / "lib/hal" / name, root)
    (root / "vcom.cpp").write_text(
        '#include "src/driver/UcVcom.h"\n'
        "namespace freeink {\n"
        "uint8_t ucVcomFromHistory(uint8_t fallback) { return fallback; }\n"
        "bool ucRecordVcomReading(EpdBus&, ucvcom::Window) { return true; }\n"
        "}\n"
    )
    sources = [HERE / "test_page_refresh.cpp", root / "src/FreeInkDisplay.cpp", root / "vcom.cpp"]
    sources += [root / "TypingRefresh.cpp", root / "HalDisplay.cpp"]
    sources += [root / f"src/driver/{name}Driver.cpp" for name in DRIVERS]
    command = [os.environ.get("CXX", "c++"), "-std=c++20", "-O2", "-fsanitize=address,undefined", "-DARDUINO=1"]
    command += ["-DBOARD_HAS_PSRAM=1", "-DFREEINK_DEVICE_X4PRO=1", "-DEINK_DISPLAY_SINGLE_BUFFER_MODE=1"]
    command += [f"-DFREEINK_DRIVER_{name}=1" for name in ("SSD1677", "UC8179", "UC8279_X4")]
    command += [f"-I{root}", f"-I{root / 'include'}"]
    subprocess.run([*command, *map(str, sources), "-o", str(root / "test")], check=True)
    subprocess.run([str(root / "test"), *sys.argv[1:]], check=True)
