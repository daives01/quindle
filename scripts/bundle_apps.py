Import("env")
core = "lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib"
source = env.subst("$PROJECT_DIR/.pio/puzzle-lua/lua-5.4.8/src")
env.Append(CPPPATH=[source], CPPDEFINES=["READER_PUZZLES", ("LUAI_MAXCCALLS", 24)])
env.BuildSources("$BUILD_DIR/puzzle-lua", source, src_filter=["+<" + name + ".c>" for name in core.split()])

from pathlib import Path
import hashlib
import runpy
import zlib

root = Path(env.subst("$PROJECT_DIR/apps"))
validate = runpy.run_path(str(root / "app_format.py"))["validate"]
# Append outgoing stock files at release, including versions readers may skip.
previous = {
    "Chess.lua": [
        (350168, "044a77fbce2de6300769838ecb01af86d75b87542ef2d1fccc4d123e9af95115"),
        (350168, "50b1780f9be1f4cfae7a65721d6e5f58b47a00460e97f9b4a57feeb44131b22e"),
        (350811, "c331e4500b5b7a0fc5ab8b7b00e248a64feb5b4e533f1aadac32c5be7fd11238"),
        (351155, "75381ed7adc2c47169638bea5585e87599993b14f5491b62c353f6d87d2a1c75"),
    ],
    "Minesweeper.lua": [
        (4808, "955effe007e9bce97357c78ac7cba6be12363db1c13febf493e6dd15715eadcb"),
        (5301, "0fb651b0e3a2ada2b36b9cbd85d1097a162adcd6cc2d7e7909aa08a0362d341c"),
    ],
    "Nonograms.lua": [
        (40105, "5a66afb8dda6a97df82daa8b54f3afbd987eb72ab94626c51526f33a8c261deb"),
        (40763, "ac1b34154b2145707d9af6dc4d0ab8ffb2c0f2fa541089494911f81b1cca905e"),
        (41058, "119af7364d5352422e1f2a068abdc25c06a66f925762ae210899d1c43730cbfe"),
    ],
    "Sudoku.lua": [
        (127650, "1c56bab1ca8d44d79a3b1f37b724c7587c22cabbfd344b5911ee70db0161c042"),
        (128291, "de3bf1cdd061e345ed81602ad06bae2b7b4cc3736fccc60512e51a0c91821fb2"),
        (128616, "14400badd80837b1193526e01f34b01dfb096b47e1b12da4da0ff831a685ca7f"),
    ],
}

lines = ["#pragma once", "#include <cstdint>", "#include <cstddef>",
         "struct Version { size_t size; uint8_t hash[32]; };",
         "struct StarterApp { const char* file; const uint8_t* data; size_t compressed;",
         "  const Version* versions; size_t count; };"]
entries = []
for app in sorted((root / "built").glob("*.lua")):
    text = app.read_bytes()
    validate(text, app.name)
    data = zlib.compress(text, 9)
    lines.append(f"inline constexpr uint8_t {app.stem}[] = {{")
    for i in range(0, len(data), 32):
        lines.append(",".join(map(str, data[i:i+32])) + ",")
    lines.append("};")
    versions = [(len(text), hashlib.sha256(text).hexdigest()), *previous.get(app.name, [])]
    lines.append(f"inline constexpr Version {app.stem}Versions[] = {{")
    for size, digest in versions:
        lines.append("{%d, {%s}}," % (size, ",".join(map(str, bytes.fromhex(digest)))))
    lines.append("};")
    entries.append(f'    {{"{app.name}", {app.stem}, sizeof({app.stem}), {app.stem}Versions, {len(versions)}}},')
lines += ["inline constexpr StarterApp STARTER_APPS[] = {", *entries, "};\n"]
generated = Path(env.subst("$PROJECT_DIR/.pio/puzzle-lua/generated"))
generated.mkdir(parents=True, exist_ok=True)
header = generated / "StarterApps.generated.h"
content = "\n".join(lines).encode()
if not header.exists() or header.read_bytes() != content:
    header.write_bytes(content)
env.Append(CPPPATH=[str(generated)])
