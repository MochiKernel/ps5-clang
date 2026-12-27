![PS5-CLANG by MochiKernel](docs/banner.jpg)

# ps5-clang

Clang and LLD 18.1.3, and Python 3.12.3, as static libraries for a PS5 app. With them an app can compile and link on the console itself.

[Mochi Builder](https://github.com/MochiKernel/MochiBuilder) uses them to build a game from your own dump, without a computer.

This repository has no game files, no game code and no keys.

## Build the libraries

A PS5 app cannot start another program, so the compiler has to be part of the app and run on its threads.

GitHub Actions builds it (`.github/workflows/build.yml`). On Ubuntu 24.04:

```bash
./build.sh
```

The result is `work/ps5-clang.tar.zst`: the libraries, their headers and Clang's own C headers.

`./build-python.sh` makes `work/ps5-python.tar.zst` in the same way (`.github/workflows/python.yml`): Python 3.12.3 as a library, its C modules built in, and its own library as compiled files.

## How it works

- `toolchain/ps5.cmake` compiles LLVM with the ordinary Clang 18 for FreeBSD, with the PS5's macros and the PS5 headers and libraries of ps5-kit. The PS5 target cannot build LLVM itself: there, an empty base class does not pass on its alignment, and LLVM's `TrailingObjects` depends on that. The C++ library's types have the same sizes both ways.
- `patches/read-files.patch` makes LLVM read files instead of mapping them, because an app may not map a file.

The functions that call the compiler, the linker and Python from an app are in Mochi Builder: [`app/`](https://github.com/MochiKernel/MochiBuilder/tree/main/app) and [`lifter/`](https://github.com/MochiKernel/MochiBuilder/tree/main/lifter). The story of the whole thing, with diagrams and numbers: [Building a game on the console it runs on](https://github.com/MochiKernel/MochiBuilder/blob/main/docs/how-it-works.md).

## Credits

- [LLVM](https://llvm.org), Apache License 2.0 with LLVM exceptions
- [dread-ps5](https://github.com/ayanemran/dread-ps5) by ayanemran, GPL-3.0, which first ran Clang and Python inside a PS5 app and found both problems above; `patches/python.patch` and the settings in `build-python.sh` are from it
- [Python](https://www.python.org), PSF License 2
- [ps5-kit](https://github.com/Cloudiny/dkb-ps5-recomp) and [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), GPL-3.0

License: GPL-3.0, see [LICENSE](LICENSE).
