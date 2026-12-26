#!/bin/sh
# Decompile iPad functions to a C file:  tools/ghidra/decomp.sh <out.c> <hexaddr|name-regex>...
# Names are looked up (first match, regex on the demangled name) in MonkeyIsland101_symbols.tsv.
# Read-only on the project; ~1 min start-up. Ghidra allows one user per project: parallel runs
# set TOMI_GHIDRA_PROJECT to their own copy (cp ghidra/tomi_ios.gpr + .rep to a new name).
# Run from the project folder. GHIDRA_HEADLESS: Ghidra's analyzeHeadless (default: analyzeHeadless on PATH;
# on Windows give the full path to support/analyzeHeadless.bat).
out=$1; shift
T=exe/ios-ch1-1.1/MonkeyIsland101_symbols.tsv
addrs=""
for a in "$@"; do
  case "$a" in
    *[!0-9a-fA-F]*) addrs="$addrs $(grep -P "\t[tT]\t" $T | grep -E "$(printf '\t')$a" | head -50 | cut -f1 | tr '\n' ' ')";;
    *) addrs="$addrs $a";;
  esac
done
"${GHIDRA_HEADLESS:-analyzeHeadless}" "$(cygpath -w ghidra)" "${TOMI_GHIDRA_PROJECT:-tomi_ios}" \
  -process MonkeyIsland101 -readOnly -noanalysis -scriptPath "$(cygpath -w tools/ghidra)" \
  -postScript DumpFuncs.java "$(cygpath -w "$out")" $addrs > tmp/decomp.log 2>&1 || tail -5 tmp/decomp.log
echo "$(echo $addrs | wc -w) functions -> $out"
