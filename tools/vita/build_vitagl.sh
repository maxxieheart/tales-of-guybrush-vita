#!/bin/sh
# build_vitagl.sh: our vitaGL, into tmp/vitagl/libvitaGL.a (CMakeLists.txt links it when it is there).
# VitaSDK's own vitaGL version (2bdbe89), built with HAVE_SHADER_CACHE=1 (compiled shaders kept between
# starts) and tools/vita/vitagl_tomi.patch: hooks for the scene renderer's direct sceGxm draws, and the
# shader cache written safely (a temporary file renamed when whole; a too-short cached file removed, not loaded).
# Needs VitaSDK (the VITASDK folder) and MSYS2's make. The compilers run with -pipe: under MSYS2's make they find no
# temporary folder ("Cannot create temporary file in the Windows folder", 2026-12-23, also from PowerShell and with
# TMP / TEMP set at the call), and with -pipe they need none. The code they make is the same.
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
src="$root/tmp/vitagl"
if [ ! -d "$src/.git" ]; then
  git clone -q https://github.com/Rinnegatamante/vitaGL "$src"
fi
git -C "$src" checkout -q 2bdbe89
git -C "$src" checkout -q -- . && git -C "$src" clean -q -f source
git -C "$src" apply "$root/tools/vita/vitagl_tomi.patch"
mkdir -p "$src/.tmpdir"
make -C "$src" HAVE_SHADER_CACHE=1 -j8 CC="arm-vita-eabi-gcc -pipe" CXX="arm-vita-eabi-g++ -pipe"
echo "built: $src/libvitaGL.a"
