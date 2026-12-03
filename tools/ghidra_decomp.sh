#!/bin/sh
# Decompile functions containing ADDRs in an already-imported Ghidra project.
# usage: tools/ghidra_decomp.sh <program-name-in-project> <outfile> <addr>...
# Projects live in build/ghidra/libs3e.gpr (libs3e_android.so is rebased to 0x10000 by Ghidra:
# Ghidra addr = file vaddr + 0x10000) and build/ghidra/s3e.gpr (unpacked .s3e).
ROOT=$(cd "$(dirname "$0")/.." && pwd -W 2>/dev/null || pwd)
PROJ=${PROJ:-libs3e}
prog=$1; out=$2; shift 2
JAVA_HOME="C:\Program Files\Microsoft\jdk-21.0.13.103-hotspot" \
  cmd //c "C:\Users\luis1\tools\ghidra_12.1.4_PUBLIC\support\analyzeHeadless.bat" \
  "$ROOT/build/ghidra" "$PROJ" -process "$prog" -noanalysis -readOnly \
  -scriptPath "$ROOT/tools/ghidra" -postScript DecompileAt.java "$out" "$@" 2>&1 | grep -E "ERROR|Exception" | head
