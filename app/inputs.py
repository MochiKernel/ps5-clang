"""Put a file of a game's generated C, its headers and the compiler's options in a folder the test app can use.

    python3 app/inputs.py SOURCE OUT [PREFIX]

SOURCE is <project>/work/lift/sa/gen/<name>.c of a ps5-kit project that was built. The options are those ps5-kit compiles it with,
taken from Clang itself. PREFIX is where the app finds OUT (/app0/input). What this makes holds game code: never publish it.
"""
import json
import os
import shutil
import subprocess
import sys

kit = os.path.join(os.environ.get("PS5_KIT") or os.path.expanduser("~/ps5-kit"), "kit")
clang = os.path.join(os.environ.get("LLVM_BIN") or "/opt/homebrew/opt/llvm@18/bin", "clang")


def options(sources, out, prefix, made=None):
    """(Clang's own options for these files of one project, how many headers and folders were copied into out). prefix: where the app finds
    out. made: what stands for the folder of the lifter's files, whose headers are then not copied."""
    gen = next(os.path.dirname(s) for s in sources if os.path.basename(os.path.dirname(s)) == "gen")
    work = os.path.dirname(os.path.dirname(os.path.dirname(gen)))
    with open(os.path.join(kit, "kit.json")) as f:
        info = json.load(f)
    flags = [a.replace("{kit}", kit).replace("{rt64}", os.path.join(work, "rt64")).replace("{gen}", gen)
             for a in info["target_flags"] + info["game_flags"]]

    def run(*more):
        return subprocess.run([clang] + flags + list(more), capture_output=True, text=True, check=True)
    line = [l for l in run("-###", "-c", sources[0], "-o", "x.o").stderr.splitlines() if '"-cc1"' in l][0].strip()
    line = [a.replace('\\"', '"') for a in line[1:-1].split('" "')]
    wanted = sorted({os.path.realpath(p) for s in sources for p in run("-M", s).stdout.replace("\\\n", " ").split()[2:]})
    folders, args, taken = {}, [], set()
    at = line.index("-cc1") + 1
    while at < len(line):
        a = line[at]
        if a in ("-o", "-x", "-isysroot", "-resource-dir", "-main-file-name", "-fcoverage-compilation-dir", "-target-linker-version"):
            at += 2
            continue
        if a.startswith(("-fdebug-compilation-dir", "-fcoverage-compilation-dir")) or a == sources[0]:
            at += 1
            continue
        if a in ("-I", "-isystem", "-internal-isystem", "-internal-externc-isystem"):
            folder = os.path.realpath(line[at + 1])
            files = [p for p in wanted if p.startswith(folder + os.sep)]
            if files and made and folder == os.path.realpath(gen):
                args += [a, made]
                taken.update(files)
            elif files:
                number = folders.setdefault(folder, len(folders))
                args += [a, "%s/%d" % (prefix, number)]
                for p in files:
                    target = os.path.join(out, str(number), os.path.relpath(p, folder))
                    os.makedirs(os.path.dirname(target), exist_ok=True)
                    shutil.copyfile(p, target)
                    taken.add(p)
            at += 2
            continue
        args.append(a)
        at += 1
    left = [p for p in wanted if p not in taken]
    if left:
        raise SystemExit("no include folder has: " + " ".join(left))
    return args, len(taken), len(folders)


def main(source, out, prefix="/app0/input"):
    args, headers, folders = options([source], out, prefix)
    # Cut it into parts of about 4 MB, and its giant functions into pieces, with ps5-kit's own code. A part of 4 MB needs 0.4 GB to
    # compile and the whole file 1.8 GB; the time is the same in all.
    sys.path.insert(0, os.path.join(kit, "src", "nx2"))
    import lifted_c
    import split_giants
    with open(source, "rb") as f:
        text = f.read()
    marks = [m.start() for m in lifted_c.HEAD_BYTES.finditer(text)]
    count = max(1, round((len(text) - marks[0]) / 4.2e6))
    first, parts = marks[0], 0
    for end in marks[1:] + [len(text)]:
        if end < len(text) and end - marks[0] < (parts + 1) * (len(text) - marks[0]) / count:
            continue
        part = text[:marks[0]] + text[first:end]
        split, about = split_giants.split_text(part.decode(), split_giants.PIECE_KB)
        with open(os.path.join(out, "p%d.c" % parts), "wb") as f:
            f.write(split.encode() if about["functions_split"] else part)
        first, parts = end, parts + 1
    with open(os.path.join(out, "args.txt"), "w") as f:
        f.write("\n".join(args) + "\n")
    print("%d options, %d headers in %d folders, %.1f MB of C in %d parts" % (len(args), headers, folders, len(text) / 1e6, parts))


if __name__ == "__main__":
    main(os.path.abspath(sys.argv[1]), *sys.argv[2:4])
