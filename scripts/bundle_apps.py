Import("env")
core = "lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib"
source = env.subst("$PROJECT_DIR/.pio/puzzle-lua/lua-5.4.8/src")
env.Append(CPPPATH=[source], CPPDEFINES=["READER_PUZZLES", ("LUAI_MAXCCALLS", 24)])
env.BuildSources("$BUILD_DIR/puzzle-lua", source, src_filter=["+<" + name + ".c>" for name in core.split()])

# Bundle apps/built so a card without an Apps folder starts with them.
from pathlib import Path

apps = sorted(Path(env.subst("$PROJECT_DIR/apps/built")).glob("*.lua"))
lines = ["#pragma once", "#include <cstddef>", "", "struct StarterApp {", "  const char* file;", "  const char* source;",
         "  size_t size;", "};", "", "inline constexpr StarterApp STARTER_APPS[] = {"]
for app in apps:
    text = app.read_bytes()
    code = text.split(b"\n-- data", 1)[0]
    if len(code) > 8192 or len(text) > 524288 or b')APP"' in text:
        raise RuntimeError(f"Cannot bundle {app.name}")
    lines.append(f'    {{"{app.name}", R"APP({text.decode("ascii")})APP", {len(text)}}},')
lines.append("};\n")
generated = Path(env.subst("$PROJECT_DIR/.pio/puzzle-lua/generated"))
generated.mkdir(parents=True, exist_ok=True)
header = generated / "StarterApps.generated.h"
content = "\n".join(lines).encode()
if not header.exists() or header.read_bytes() != content:
    header.write_bytes(content)
env.Append(CPPPATH=[str(generated)])
