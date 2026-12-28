#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
export PATH="/opt/homebrew/opt/llvm/bin:$PATH"
src=.pio/puzzle-lua/lua-5.4.8/src
out=.pio/puzzle-lua
flags="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -DLUAI_MAXCCALLS=24"
# Always rebuild test objects. Lua's Makefile does not track changed compiler flags.
make -B -C "$src" -j3 liblua.a LIB_O=lauxlib.o CC=clang CFLAGS="$flags" >"$out/test-build.log"
run() {
  clang++ -std=c++17 $flags $2 -I"$src" apps/check.cpp "$src/liblua.a" -o "$out/$1"
  python3 -c 'import subprocess,sys; subprocess.run(sys.argv[1:],check=True,timeout=180)' "$out/$1" "$out/$1.trace"
}
run check "" >"$out/check.log" 2>&1 &
job=$!
run profile -DPUZZLE_PROFILE
wait "$job" || { cat "$out/check.log"; exit 1; }
cmp "$out/check.trace" "$out/profile.trace"
shasum -a 256 "$out/check.trace"
