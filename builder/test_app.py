"""Build the whole build's test app into work/buildtest/<title ID>: python3 builder/test_app.py PROJECT SPLIT SUM

PROJECT, SPLIT: see port.py. SUM: what `host_test sum` (../linker) says of the game_code.so that host_main made with the same files.
app/app.py says what is needed. The app holds your game's program in input/. Never publish it.
"""
import glob
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(os.path.dirname(HERE), "app")]
import app  # noqa: E402
import port  # noqa: E402

project, split = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
sources, libraries, flags, local = app.lifter()
sources += [os.path.join(HERE, n) for n in ("test_main.c", "build.c")] + [
    os.path.join(app.APP, n) for n in ("compiler.cpp", "linker.cpp", "fast_heap.c", "missing.c", "ui.c", "draw.c", "screen.c")]
flags["build.c"] = ["-I" + os.path.join(app.ROOT, "lifter")]
out = app.build("PPSA99339", "Build test", os.path.join(app.ROOT, "work", "buildtest"), sources, libraries + sorted(glob.glob(app.CLANG + "/lib/lib*.a")),
                icon="A > .so", flags=flags, local=local)
port.lifter(os.path.join(out, "lifter"))
port.port(project, split, os.path.join(out, "port"))
port.version(out)
shutil.rmtree(os.path.join(out, "input"), ignore_errors=True)
os.makedirs(os.path.join(out, "input"))
shutil.copytree(os.path.join(project, "work", "ns2", "exefs"), os.path.join(out, "input", "exefs"), ignore=shutil.ignore_patterns(".*"))
with open(os.path.join(out, "input", "expected.txt"), "w") as f:
    f.write(sys.argv[3] + "\n")
