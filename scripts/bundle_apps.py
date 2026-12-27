Import("env")
core = "lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib"
source = env.subst("$PROJECT_DIR/.pio/puzzle-lua/lua-5.4.8/src")
env.Append(CPPPATH=[source], CPPDEFINES=["READER_PUZZLES", ("LUAI_MAXCCALLS", 24)])
env.BuildSources("$BUILD_DIR/puzzle-lua", source, src_filter=["+<" + name + ".c>" for name in core.split()])

# Bundle apps/built so a card without an Apps folder starts with them.
from pathlib import Path

apps = sorted(Path(env.subst("$PROJECT_DIR/apps/built")).glob("*.lua"))
lines = ["#pragma once", "#include <cstddef>", "", "struct StarterApp {", "  const char* file;", "  const char* source;",
         "  size_t size;", "};", ""]
for app in apps:
    text = app.read_bytes()
    code = text.split(b"\n-- data", 1)[0]
    if len(code) > 8192 or len(text) > 524288:
        raise RuntimeError(f"Cannot bundle {app.name}")
    # Not a raw string: GCC drops spaces between a backslash and the end of a line.
    lines.append(f"inline constexpr char {app.stem}[] =")
    for line in text.decode("ascii").splitlines(keepends=True):
        lines.append('    "' + line.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"')
    lines[-1] += ";"
    lines.append(f"static_assert(sizeof({app.stem}) == {len(text) + 1});\n")
lines.append("inline constexpr StarterApp STARTER_APPS[] = {")
lines += [f'    {{"{app.name}", {app.stem}, sizeof({app.stem}) - 1}},' for app in apps]
lines.append("};\n")
generated = Path(env.subst("$PROJECT_DIR/.pio/puzzle-lua/generated"))
generated.mkdir(parents=True, exist_ok=True)
header = generated / "StarterApps.generated.h"
content = "\n".join(lines).encode()
if not header.exists() or header.read_bytes() != content:
    header.write_bytes(content)
env.Append(CPPPATH=[str(generated)])
