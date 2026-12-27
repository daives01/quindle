#!/usr/bin/env python3
"""Run TypingRefresh and the SDK's own panel drivers against one simulated panel."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
SDK = REPO / "freeink-sdk/libs/display/FreeInkDisplay"

with tempfile.TemporaryDirectory(prefix="typing-refresh-") as directory:
    root = Path(directory)
    # The drivers include their bus by relative path, so the fake one has to sit in a copy.
    shutil.copytree(SDK / "src/driver", root / "src/driver")
    shutil.copytree(SDK / "src/lut", root / "src/lut")
    shutil.copytree(SDK / "include", root / "include")
    for name in ("Arduino.h", "BoardConfig.h", "SPI.h", "sdkconfig.h"):
        shutil.copy2(SDK / "test/host/pro_stubs" / name, root / name)
    shutil.copy2(HERE / "stubs/esp_heap_caps.h", root)
    for bus in ("src/bus", "bus"):
        (root / bus).mkdir()
    shutil.copy2(HERE / "stubs/EpdBus.h", root / "src/bus/EpdBus.h")
    (root / "bus/EpdBus.h").write_text('#pragma once\n#include "../src/bus/EpdBus.h"\n')
    for name in ("TypingRefresh.h", "TypingRefresh.cpp"):
        shutil.copy2(REPO / "lib/hal" / name, root)
    (root / "vcom.cpp").write_text(
        '#include "src/driver/UcVcom.h"\n'
        "namespace freeink {\n"
        "uint8_t ucVcomFromHistory(uint8_t fallback) { return fallback; }\n"
        "bool ucRecordVcomReading(EpdBus&, ucvcom::Window) { return true; }\n"
        "}\n"
    )
    sources = [HERE / "test_typing_refresh.cpp", root / "TypingRefresh.cpp", root / "vcom.cpp"]
    sources += [root / f"src/driver/{name}Driver.cpp" for name in ("Uc8179", "Uc8279X4")]
    command = [os.environ.get("CXX", "c++"), "-std=c++20", "-O2", "-fsanitize=address,undefined"]
    command += ["-DBOARD_HAS_PSRAM=1", "-DFREEINK_DEVICE_X4PRO=1", f"-I{root}", f"-I{root / 'include'}"]
    subprocess.run([*command, *map(str, sources), "-o", str(root / "test")], check=True)
    subprocess.run([str(root / "test")], check=True)
