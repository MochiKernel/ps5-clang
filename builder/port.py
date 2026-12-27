"""Make what the builder needs for one game, except the game: python3 builder/port.py PROJECT SPLIT OUT

PROJECT: a ps5-kit project that was built once on a computer (Squid2Recomp). SPLIT: the folder with its link as two files (game.rsp, a64_rt.c).
OUT/lifter: Python, ps5-kit's lifter and ours. OUT/port: the compiler's options and headers, the link's arguments and script, a64_rt.c and
the names of the stubs that the project's runtime has itself. Nothing in OUT comes from the game.
"""
import hashlib
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "app"))
import inputs  # noqa: E402


def lifter(out):
    """Python and the lifter in out"""
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    only = shutil.ignore_patterns("__pycache__", "*.so", "*.dll", ".*")
    for part in ("nx2", "host", os.path.join("third_party", "a64-kit")):
        shutil.copytree(os.path.join(inputs.kit, "src", part), os.path.join(out, "src", part), ignore=only)
    for f in (os.path.join(ROOT, "lifter", "run_lift.py"), os.path.join(HERE, "build_lift.py"), os.path.join(ROOT, "work", "ps5-python", "python.zip")):
        shutil.copy(f, out)


def port(project, split, out):
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    gen = os.path.join(project, "work", "lift", "sa", "gen")
    shutil.copy(os.path.join(split, "a64_rt.c"), out)
    sources = [os.path.join(gen, n) for n in ("a64_stubs.c", "a64_suyu.c", "hos_image.c", "nvn2_exports.c", "a64_hooks.c", "code_020.c")]
    args, headers, _ = inputs.options(sources + [os.path.join(split, "a64_rt.c")], os.path.join(out, "include"), "{app}/port/include", "{work}/sa/gen")
    with open(os.path.join(out, "args.txt"), "w") as f:
        f.writelines(a + "\n" for a in args)

    runtime, stubs = os.path.join(project, "src", "runtime"), set()
    for name in sorted(os.listdir(runtime)):
        with open(os.path.join(runtime, name), encoding="utf-8") as f:
            stubs.update(re.findall(r"^(?:HLE|REMOVABLE|NOTHING)\((_Z\w+)\)", f.read(), re.M))
    with open(os.path.join(out, "stubs.txt"), "w") as f:
        f.writelines(s + "\n" for s in sorted(stubs))

    with open(os.path.join(split, "game.rsp")) as f:
        link = [line.strip().strip('"') for line in f]
    link = [a for a in link if not a.endswith(".o")]
    link[link.index("-o") + 1] = "{work}/game_code.so"
    link[link.index("--strip-debug")] = "--strip-all"
    for i, a in enumerate(link):
        if a.startswith("/"):
            shutil.copy(a, out)
            link[i] = "{app}/port/" + os.path.basename(a)
    with open(os.path.join(out, "link.txt"), "w") as f:
        f.writelines(a + "\n" for a in ["--threads=4"] + link)
    print("%d options, %d headers, %d stubs, %d link arguments" % (len(args), headers, len(stubs), len(link) + 1))


def version(out):
    """port/version.txt: a sum of all of lifter/ and port/. An unfinished build of another version is not just linked."""
    h = hashlib.sha256()
    for part in ("lifter", "port"):
        for folder, folders, names in os.walk(os.path.join(out, part)):
            folders.sort()
            for name in sorted(names):
                path = os.path.join(folder, name)
                with open(path, "rb") as f:
                    h.update(("%s %d\n" % (os.path.relpath(path, out), os.path.getsize(path))).encode() + f.read())
    with open(os.path.join(out, "port", "version.txt"), "w") as f:
        f.write(h.hexdigest() + "\n")


if __name__ == "__main__":
    lifter(os.path.join(sys.argv[3], "lifter"))
    port(os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), os.path.join(sys.argv[3], "port"))
    version(sys.argv[3])
