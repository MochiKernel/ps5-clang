# ps5-clang

Clang and LLD 18.1.3 as static libraries for a PS5 app, so an app can compile C on the console itself.

A PS5 app cannot start another program, so the compiler has to be part of the app and run on its threads.

This repository holds only build scripts and a small patch. It has no game files, no game code and no keys.

## Build

GitHub Actions builds it (`.github/workflows/build.yml`). On Ubuntu 24.04:

```bash
./build.sh
```

The result is `work/ps5-clang.tar.zst`: the libraries, their headers and Clang's own C headers.

`./build-python.sh` makes `work/ps5-python.tar.zst` in the same way (`.github/workflows/python.yml`): Python 3.12.3 as a library, its C modules built in, and its own library as compiled files.

## The lifter

`lifter/` runs ps5-kit's lifter, which turns a game's program into C, in Python inside an app. `python3 lifter/test_app.py EXEFS GEN` builds a test app that lifts your own dump on the PS5 and compares the result with a computer's. For Splatoon Raiders it takes 11 minutes and the files are the same. [Measurements](app/NOTES.md).

## The linker

`app/linker.cpp` is LLD as a function. `python3 linker/test_app.py ARGS SUM` builds a test app that links a game's code on the PS5 and compares the file with a computer's: 5 seconds for Splatoon Raiders, and the same file.

## All in one

`builder/` puts the three together: `build_run` (`builder/build.h`) makes a game's `game_code.so` out of the program in its `exefs` folder. The lifter hands each piece of C to the compiler's threads as soon as it is written, so the C never goes to the disk. A build that was closed goes on where it was. For Splatoon Raiders the PS5 makes the same file as a Mac, in about 20 minutes ([measurements](app/NOTES.md)). `builder/port.py` collects what it needs for one game, `builder/host_build.sh` makes the same builder for a Mac, and `builder/test_app.py` a test app for the PS5.

## How it works

- `toolchain/ps5.cmake` compiles LLVM with the ordinary Clang 18 for FreeBSD, with the PS5's macros and the PS5 headers and libraries of ps5-kit. The PS5 target cannot build LLVM itself: there, an empty base class does not pass on its alignment, and LLVM's `TrailingObjects` depends on that. The C++ library's types have the same sizes both ways.
- `patches/read-files.patch` makes LLVM read files instead of mapping them, because an app may not map a file.

## The test app

`app/` turns the libraries into a function that compiles C (`compiler.cpp`), with a memory allocator for its threads (`fast_heap.c`) and a progress screen. `app/test_app.py` builds an app that measures how fast a console compiles a file of a ps5-kit project's generated C. That file is the game's code: the built app is only for your own console and must not be shared.

Measured on a PS5: 1.2 MB of C a second with 12 threads. See [app/NOTES.md](app/NOTES.md).

## Credits

- [LLVM](https://llvm.org), Apache License 2.0 with LLVM exceptions
- [dread-ps5](https://github.com/ayanemran/dread-ps5) by ayanemran, GPL-3.0, which first ran Clang and Python inside a PS5 app and found both problems above; `patches/python.patch` and the settings in `build-python.sh` are from it
- [Python](https://www.python.org), PSF License 2
- suyu's instruction translator, GPL-2.0-or-later, as ps5-kit has it (used by `lifter/_lift.cpp`, not in this repo)
- [Montserrat](https://github.com/JulietaUla/Montserrat), SIL Open Font License 1.1 (`app/font`)
- [ps5-kit](https://github.com/Cloudiny/dkb-ps5-recomp) and [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), GPL-3.0

License: GPL-3.0, see [LICENSE](LICENSE).
