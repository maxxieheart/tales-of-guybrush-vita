#!/bin/sh
# Print one decompiled function from a decomp.sh output file, without declarations and
# exception-handling noise:  tools/ghidra/show.sh <file.c> "<name prefix>"
awk -v F="$2" 'index($0,"/* " F)==1,/^\/\/ [0-9a-f]{8} size/' "$1" | grep -v \
  -e '^\s*$' -e 'Unwind' -e '= &stack' -e '= auStack' -e '= 0xffffffff;$' \
  -e '^  [a-zA-Z_<>:, *0-9]* \**[a-zA-Z]*_[0-9a-f]* *\[*[0-9]*\]*;$' \
  -e '^  [a-zA-Z_<>:, *0-9]* \**[a-z]Var[0-9]*;$' -e 'local_[0-9a-f]* = \*(undefined4 \*)(DAT_' \
  -e 'pcVar1\[[0-3]\] = ' -e 'pcVar1 = segment_command'
