#!/bin/sh
# Build the oracle proxy d3d9.dll (32-bit) with MSYS2's mingw32 gcc. Kept apart from the main
# CMakeLists (that one builds the port). Run from anywhere in Git Bash / MSYS2:
#   sh tests/oracle/d3d9_proxy/build.sh [outdir]       (default outdir: tmp/oracle in the project)
# CC: the 32-bit mingw gcc (default: i686-w64-mingw32-gcc on PATH; with MSYS2, put its mingw32/bin first)
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$here/../../../tmp/oracle}
mkdir -p "$out"
CC=${CC:-i686-w64-mingw32-gcc}
"$CC" -O2 -Wall -Wextra -Wno-cast-function-type -shared -static -static-libgcc \
  -o "$out/d3d9.dll" "$here/proxy.c" -luser32 -Wl,--kill-at -Wl,--enable-stdcall-fixup -s
echo "built $out/d3d9.dll"
