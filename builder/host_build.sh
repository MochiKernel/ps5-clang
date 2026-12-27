#!/bin/bash
# The builder as a program for this Mac: builder/host_build.sh OUT. Needs Homebrew's llvm@18, zstd and python@3.12.
set -e
cd "$(dirname "$0")/.."
L=${LLVM:-/opt/homebrew/opt/llvm@18}; P=${PYTHON_FRAMEWORK:-/opt/homebrew/opt/python@3.12/Frameworks/Python.framework/Versions/3.12}
KIT=${PS5_KIT:-$HOME/ps5-kit}/kit; O=$1.objects; mkdir -p "$O"; rm -f "$O"/*.o
I="-iquote app -iquote lifter -iquote builder"   # (not -I: python.h and Python.h are one name on a Mac)
W="-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type"
for f in app/compiler app/linker; do $L/bin/clang++ -std=c++17 -fno-rtti -fno-exceptions -O2 -w -I$L/include -c $f.cpp -o "$O/$(basename $f).o" & done
$L/bin/clang++ -std=c++20 -O2 -w -I$P/include/python3.12 "-DTRANSLATOR=\"$KIT/src/third_party/a64-kit/lift/suyu/arm64_to_c.h\"" -c lifter/_lift.cpp -o "$O/_lift.o" &
for f in lifter/python builder/build builder/host_main; do $L/bin/clang -std=gnu17 -O2 $W $I -I$P/include/python3.12 -c $f.c -o "$O/$(basename $f).o" & done
wait
$L/bin/clang++ "$O"/*.o -o "$1" -Wl,-w -L$L/lib -lclang-cpp -lLLVM -llldELF -llldCommon -lz -L/opt/homebrew/opt/zstd/lib -lzstd $P/Python
