#!/bin/bash
# build.sh <out dir>: builds the reference BC7 encoder from AMD Compressonator's sources (MIT, downloaded from GitHub) with the one change that
# makes it equal resourcecompiler64's: the C runtime's qsort of Visual C (msvcsort.h) instead of the host's. Makes <out dir>/harness:
#   harness <rgba file> <width> <height> <out blocks> [quality 0.05]
# (the output is what tools/wecompare/dxt/make_blocks.py gets from the original as <case>.bc7.blocks) and <out dir>/flat (mode 6 on every flat colour).
set -eu

here=$(cd "$(dirname "$0")" && pwd)
out=$(realpath -m "$1")
base=https://raw.githubusercontent.com/GPUOpen-Tools/compressonator/master
mkdir -p "$out/shim"

for f in bc7_encode.cpp bc7_encode.h 3dquant_vpc.cpp 3dquant_vpc.h 3dquant_constants.h shake.cpp shake.h reconstruct.cpp reconstruct.h \
    bc7_partitions.cpp bc7_partitions.h bc7_utils.cpp bc7_utils.h bc7_definitions.cpp bc7_definitions.h; do
    curl -fsSL "$base/cmp_compressonatorlib/bc7/$f" -o "$out/$f"
done

curl -fsSL "$base/cmp_framework/common/mathmacros.h" -o "$out/shim/mathmacros.h"
cp "$here/msvcsort.h" "$out/shim/"
sed -i 's/\bqsort(/msvc_qsort(/' "$out/3dquant_vpc.cpp"
sed -i '1i #include "msvcsort.h"' "$out/3dquant_vpc.cpp"

cat > "$out/shim/compressonator.h" <<'H'
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cfloat>
#include <cassert>
#include <mutex>
#include <cstdio>
#include <cstdlib>
typedef uint8_t CMP_BYTE;
typedef uint32_t CMP_DWORD;
typedef int CMP_BOOL;
typedef float CMP_FLOAT;
H

for h in common.h debug.h cmp_core.h; do printf '#pragma once\n#include "compressonator.h"\n' > "$out/shim/$h"; done

cp "$here/harness.cpp" "$here/flat.cpp" "$out/"
cd "$out"
g++ -std=c++17 -O2 -ffp-contract=off -Ishim -I. -o harness harness.cpp bc7_encode.cpp 3dquant_vpc.cpp shake.cpp reconstruct.cpp bc7_partitions.cpp bc7_utils.cpp bc7_definitions.cpp
g++ -std=c++17 -O2 -ffp-contract=off -Ishim -I. -o flat flat.cpp bc7_encode.cpp 3dquant_vpc.cpp shake.cpp reconstruct.cpp bc7_partitions.cpp bc7_utils.cpp bc7_definitions.cpp
