"""Build the compiler's test app into work/test/<title ID>: python3 app/test_app.py SOURCE

SOURCE is a file of a game's generated C (see inputs.py). app.py says what is needed.
The app holds your game's code in input/. Never publish it.
"""
import glob
import os
import shutil
import subprocess
import sys

import app

sources = [os.path.join(app.APP, n) for n in ("test_main.c", "compiler.cpp", "fast_heap.c", "missing.c", "ui.c", "draw.c", "screen.c")]
out = app.build("PPSA99336", "Compiler test", os.path.join(app.ROOT, "work", "test"), sources, sorted(glob.glob(app.CLANG + "/lib/lib*.a")))
shutil.rmtree(out + "/input", ignore_errors=True)
subprocess.run([sys.executable, os.path.join(app.APP, "inputs.py"), sys.argv[1], out + "/input"], check=True)
