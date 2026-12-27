#!/usr/bin/env bash
# build-python.sh : Python 3.12.3 as one library for a PS5 app, its C modules built in, and its own library as compiled files: work/ps5-python.tar.zst
# Needs Ubuntu 24.04 (its python3.12 is the same version) with clang-18 lld-18 llvm-18 make zstd patch curl. After dread-ps5's toolbox/python-ps5.sh.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); cd "$here"; ./build.sh kit; cd work
export LLVM_BIN=${LLVM_BIN:-/usr/lib/llvm-18/bin} PS5_SDK=$PWD/kit/sdk; export PS5_LLD=$LLVM_BIN/ld.lld PS5_EMPTY=$PWD/empty
v=3.12.3; [[ $(python3.12 -c 'import platform; print(platform.python_version())') == "$v" ]] || { echo "python3.12 has to be $v" >&2; exit 1; }
[[ -f python.tar.xz ]] || { curl -fsSL --retry 3 -o python.part https://www.python.org/ftp/python/$v/Python-$v.tar.xz; mv python.part python.tar.xz; }
echo "56bfef1fdfc1221ce6720e43a661e3eb41785dd914ce99698d8c7896af4bdaa1  python.tar.xz" | sha256sum --check --strict --quiet
if [[ ! -d Python-$v ]]; then
  rm -rf unpack-python; mkdir unpack-python; tar -xJf python.tar.xz -C unpack-python
  patch -s -p1 -d unpack-python/Python-$v < "$here/patches/python.patch"; mv unpack-python/Python-$v .
fi
if [[ ! -f python-ps5/Makefile ]]; then
  rm -rf python-ps5; mkdir python-ps5; cd python-ps5
  printf 'ac_cv_file__dev_ptmx=no\nac_cv_file__dev_ptc=no\nac_cv_buggy_getaddrinfo=no\n' > config.site
  off=(); for m in _ctypes _ctypes_test _curses _curses_panel _dbm _gdbm _tkinter _sqlite3 _ssl _hashlib _lzma _bz2 _uuid _crypt readline nis ossaudiodev \
    _multiprocessing _posixshmem _testcapi _testclinic _testinternalcapi _testbuffer _testimportmultiple _testmultiphase _testsinglephase _xxtestfuzz \
    _xxsubinterpreters _xxinterpchannels xxlimited xxlimited_35 xxsubtype syslog termios resource grp mmap _socket _asyncio audioop spwd zlib; do
    off+=("py_cv_module_$m=n/a"); done
  # (PKG_CONFIG: or it finds this computer's libraries)
  env CONFIG_SITE="$PWD/config.site" PKG_CONFIG=/bin/false MODULE_BUILDTYPE=static "${off[@]}" CC="$here/toolchain/ps5-cc" AR="$LLVM_BIN/llvm-ar" RANLIB="$LLVM_BIN/llvm-ranlib" \
    READELF="$LLVM_BIN/llvm-readelf" ../Python-$v/configure -C --host=x86_64-unknown-freebsd11 --build=x86_64-linux-gnu --with-build-python=/usr/bin/python3.12 \
    --disable-shared --disable-ipv6 --without-ensurepip --disable-test-modules --without-doc-strings --without-readline --prefix=/app0/python \
    > configure.log 2>&1 || { tail -n 30 configure.log; tail -n 60 config.log; exit 1; }
  # Named by the headers, but not whole or not for an app; memory from mmap would come from a small pool, and malloc's from the large one (dread-ps5).
  sed -i -E 's@^#define (HAVE_MMAP|HAVE_MEMFD_CREATE|HAVE_FORKPTY|HAVE_VFORK|HAVE_OPENPTY|HAVE_LOGIN_TTY|HAVE_COPY_FILE_RANGE) 1@/* & */@' pyconfig.h
  echo '#define HAVE_BROKEN_POSIX_SEMAPHORES 1' >> pyconfig.h   # locks from pthread's, which an app is known to have
  sed -i 's/-DUSE_ZLIB_CRC32//g' Makefile Modules/Setup.stdlib   # Python has its own
  cd ..
fi
make -k -C python-ps5 -j"$(nproc)" libpython3.12.a > python-ps5/make.log 2>&1 || { grep -E -A3 'error: |\*\*\* |not found' python-ps5/make.log | cut -c1-240 | head -n 120 || true; exit 1; }
rm -rf ps5-python; mkdir -p ps5-python/{lib,include}
cp python-ps5/libpython3.12.a $(find python-ps5/Modules -name '*.a') ps5-python/lib/
cp -r Python-$v/Include/. ps5-python/include/; cp python-ps5/pyconfig.h ps5-python/include/; cp Python-$v/LICENSE ps5-python/PYTHON-LICENSE.TXT
python3.12 "$here/toolchain/python-library.py" Python-$v/Lib ps5-python/python.zip
tar --zstd -cf ps5-python.tar.zst ps5-python; ls -lh ps5-python.tar.zst ps5-python/lib ps5-python/python.zip
"$LLVM_BIN/llvm-nm" --defined-only ps5-python/lib/libpython3.12.a 2>/dev/null | grep -c ' T Py' || true
