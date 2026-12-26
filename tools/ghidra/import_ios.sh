#!/bin/sh
# Import the iPad Ch. 1 executable into ghidra/tomi_ios in the project folder (full analysis + names + source tags).
# Run from the project folder in Git Bash / MSYS2. GHIDRA_HEADLESS: Ghidra's analyzeHeadless (default:
# analyzeHeadless on PATH; on Windows give the full path to support/analyzeHeadless.bat). Takes ~30-60 min; log in tmp/ghidra_import.log.
G=${GHIDRA_HEADLESS:-analyzeHeadless}
E=exe/ios-ch1-1.1
"$G" "$(cygpath -w ghidra)" tomi_ios -import "$(cygpath -w $E/MonkeyIsland101)" \
  -processor ARM:LE:32:v7 -scriptPath "$(cygpath -w tools/ghidra)" -analysisTimeoutPerFile 7200 \
  -postScript ApplySymbols.java "$(cygpath -w $E/MonkeyIsland101_symbols.tsv)" "$(cygpath -w $E/function_sources.tsv)"
