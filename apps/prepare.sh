#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p .pio/puzzle-lua
cd .pio/puzzle-lua
if [ ! -f lua.tar.gz ]; then curl -fLsS https://www.lua.org/ftp/lua-5.4.8.tar.gz -o lua.tar.gz; fi
echo "4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae  lua.tar.gz" | shasum -a 256 -c -
tar xzf lua.tar.gz
# Lua's stock luaconf.h defines this unconditionally. Use matching 32-bit values on both targets.
python3 - <<'PY'
from pathlib import Path
p=Path("lua-5.4.8/src/luaconf.h")
s=p.read_text()
assert "#define LUA_32BITS\t0" in s
p.write_text(s.replace("#define LUA_32BITS\t0", "#define LUA_32BITS\t1"))
# Keep the source-only contract even if a future caller changes the load mode.
p=p.with_name('ldo.c')
s=p.read_text()
loader='cl = luaU_undump(L, p->z, p->name);'
if s.count(loader)!=1:
    raise SystemExit("Unexpected Lua loader. Review the pinned source.")
p.write_text(s.replace(loader, 'luaG_runerror(L, "text source required");'))
PY
