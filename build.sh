#!/usr/bin/env bash
# build.sh [kit|get|tools|ps5|pack]... : builds Clang and LLD as libraries for a PS5 app, all in work/. Without arguments: everything.
#   kit   : ps5-kit's SDK, checked against its SHA-256
#   get   : LLVM's source, checked in the same way, and kit
#   tools : the two table generators that LLVM's build runs on this computer
#   ps5   : the libraries. STOP_AFTER (such as 280m) ends it early; run it again to go on
#   pack  : work/ps5-clang.tar.zst
# Needs Ubuntu 24.04 with clang-18 lld-18 llvm-18 cmake ninja-build zstd patch curl, and about 6 GB. ccache is used if it is there.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$here/work"; cd "$here/work"
export LLVM_BIN=${LLVM_BIN:-/usr/lib/llvm-18/bin} PS5_SDK=$PWD/kit/sdk; export PS5_LLD=$LLVM_BIN/ld.lld PS5_EMPTY=$PWD/empty
llvm=18.1.3
common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"
  -DLLVM_TARGETS_TO_BUILD=X86 "-DLLVM_ENABLE_PROJECTS=clang;lld" -DLLVM_APPEND_VC_REV=OFF)
for o in LLVM_INCLUDE_{TESTS,BENCHMARKS,EXAMPLES,DOCS} LLVM_ENABLE_{ZLIB,ZSTD,TERMINFO,LIBXML2,LIBEDIT,BINDINGS} CLANG_ENABLE_{ARCMT,STATIC_ANALYZER}; do
  common+=("-D$o=OFF")
done
if command -v ccache > /dev/null; then common+=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache); fi

fetch() { # URL FILE SHA256
  [[ -f $2 ]] || { curl -fsSL --retry 3 -o "$2.part" "$1"; mv "$2.part" "$2"; }
  echo "$3  $2" | sha256sum --check --strict --quiet
}
kit() {
  fetch https://github.com/Cloudiny/dkb-ps5-recomp/releases/download/ps5-kit-v1/ps5-kit-v1.tar.zst kit.tar.zst \
    57f1c2a98b915eae28435387452bb91979a6b14847ffc9cc42a94903a4596081
  [[ -d kit/sdk ]] || tar --zstd -xf kit.tar.zst --wildcards '*kit/sdk/*' --transform 's,^.*kit/sdk/,kit/sdk/,'
  mkdir -p empty; for l in m rt; do [[ -f empty/lib$l.a ]] || "$LLVM_BIN/llvm-ar" rc empty/lib$l.a; done
  [[ -f $PS5_SDK/target/lib/libc++.a ]] || { echo "ps5-kit has no SDK where it is expected" >&2; exit 1; }
}
get() {
  fetch https://github.com/llvm/llvm-project/releases/download/llvmorg-$llvm/llvm-project-$llvm.src.tar.xz llvm.tar.xz \
    2929f62d69dec0379e529eb632c40e15191e36f3bd58c2cb2df0413a0dc48651
  if [[ ! -d src ]]; then
    mkdir -p unpack
    tar -xJf llvm.tar.xz -C unpack --strip-components=1 --exclude='*/test/*' --exclude='*/unittests/*' \
      llvm-project-$llvm.src/{llvm,clang,lld,cmake,third-party,libunwind,LICENSE.TXT}
    patch -s -p1 -d unpack < "$here/patches/read-files.patch"
    mv unpack src
  fi
  kit
}
tools() {
  [[ -f host/build.ninja ]] || cmake -S src/llvm -B host "${common[@]}" -DCMAKE_C_COMPILER="$LLVM_BIN/clang" -DCMAKE_CXX_COMPILER="$LLVM_BIN/clang++" > host.log
  ninja -C host llvm-tblgen llvm-min-tblgen clang-tblgen | tail -n 2
}
ps5() {
  [[ -f ps5/build.ninja ]] || cmake -S src/llvm -B ps5 "${common[@]}" -DCMAKE_TOOLCHAIN_FILE="$here/toolchain/ps5.cmake" \
    -DLLVM_NATIVE_TOOL_DIR="$PWD/host/bin" -DLLVM_TABLEGEN="$PWD/host/bin/llvm-tblgen" -DCLANG_TABLEGEN="$PWD/host/bin/clang-tblgen" \
    -DLLVM_DEFAULT_TARGET_TRIPLE=x86_64-sie-ps5 -DLLVM_HOST_TRIPLE=x86_64-unknown-freebsd11 -DLLVM_ENABLE_THREADS=ON \
    -DLLVM_ENABLE_BACKTRACES=OFF -DLLVM_ENABLE_CRASH_OVERRIDES=OFF -DLLVM_ENABLE_PLUGINS=OFF -DLLVM_BUILD_TOOLS=OFF \
    -DCLANG_BUILD_TOOLS=OFF -DCLANG_SPAWN_CC1=OFF > ps5.log || { tail -n 20 ps5.log; grep -h "error:" ps5/CMakeFiles/CMakeConfigureLog.yaml | sort | uniq -c | sort -rn | head -n 40; exit 1; }
  timeout "${STOP_AFTER:-0}" ninja -C ps5 clangFrontend clangCodeGen clang-resource-headers lldELF | awk 'NR % 100 == 0 || /error|FAILED/ { print; fflush() }'
}
pack() {
  rm -rf ps5-clang; mkdir -p ps5-clang/{lib,include,headers}
  cp ps5/lib/lib{clang,lld,LLVM}*.a ps5-clang/lib/
  for d in src/llvm/include ps5/include src/clang/include ps5/tools/clang/include src/lld/include; do
    (cd $d && find . -name '*.h' -o -name '*.def' -o -name '*.inc' -o -name '*.gen' | tar -cf - -T -) | tar -xf - -C ps5-clang/include
  done
  cp -r ps5/lib/clang/18/include/. ps5-clang/headers/
  cp src/LICENSE.TXT ps5-clang/LLVM-LICENSE.TXT
  tar --zstd -cf ps5-clang.tar.zst ps5-clang
  ls -lh ps5-clang.tar.zst
}
for step in "${@:-get tools ps5 pack}"; do for s in $step; do echo "== $s"; $s; done; done
