"""Build the linker's test app into work/linktest/<title ID>: python3 linker/test_app.py ARGS SUM

ARGS: ld.lld's arguments for a game's code on a computer, one per line, in double quotes. SUM: what `host_test sum` says of the file they made.
app/app.py says what is needed. The app's input/ links to your game's compiled code. Never publish it.
"""
import glob
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "app"))
import app  # noqa: E402


def prepare(args_file, folder, there, out):
    """The arguments with the input files in folder (links to them, they are large), which the app sees as there"""
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    with open(args_file) as f:
        args = [line.strip().strip('"') for line in f]
    args[args.index("-o") + 1] = out
    for i, a in enumerate(args):
        if a.startswith("/") and a != out:
            name = os.path.basename(a)
            os.symlink(a, os.path.join(folder, name))
            args[i] = there + "/" + name
    with open(os.path.join(folder, "args.txt"), "w") as f:
        f.writelines(a + "\n" for a in args)


if __name__ == "__main__":
    if sys.argv[1] == "--prepare":   # for host_test: ARGS FOLDER OUT
        prepare(sys.argv[2], sys.argv[3], os.path.abspath(sys.argv[3]), sys.argv[4])
        raise SystemExit
    sources = [os.path.join(HERE, "test_main.c")] + [os.path.join(app.APP, n) for n in ("linker.cpp", "missing.c", "ui.c", "draw.c", "screen.c")]
    out = app.build("PPSA99338", "Linker test", os.path.join(app.ROOT, "work", "linktest"), sources, sorted(glob.glob(app.CLANG + "/lib/lib*.a")), icon=".so")
    prepare(sys.argv[1], out + "/input", "/app0/input", "/data/ps5-clang/game_code.so")
    with open(out + "/input/expected.txt", "w") as f:
        f.write(sys.argv[2] + "\n")
