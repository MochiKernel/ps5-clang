"""build_lift.py : the lifter's part of a whole build. ps5-kit's lifter runs as it is, but each file of C goes to the compiler (app.put)
as soon as it is made, in small pieces, and never to the disk. SPDX-License-Identifier: GPL-3.0-or-later"""
import builtins
import collections
import os
import re
import time

import app
import run_lift

WAITING, RUNNING, DONE, FAILED = range(4)
READ, FIND, WRITE = range(3)
PIECE = 4200000     # bytes of C in a file: a compile takes about 0.4 GB (the lifter's own 25 MB files take 1.8 GB, and no less time)
CHUNK = re.compile(r"code_\d{3}\.c")


class Lines:
    """Prints on, and moves the first steps on the screen"""

    def __init__(self, out):
        self.out, self.at, self.since = out, READ, time.time()
        app.step(READ, RUNNING, "")

    def next(self):
        now = time.time()
        app.step(self.at, DONE, "%.0f s" % (now - self.since))
        self.at, self.since = self.at + 1, now
        if self.at <= WRITE:
            app.step(self.at, RUNNING, "")

    def write(self, text):
        self.out.write(text)
        for line in text.splitlines():
            if (self.at, line[:7]) in ((READ, "image: "), (FIND, "discove")):
                self.next()
        return len(text)

    def flush(self):
        pass


class Taken:
    """A file the lifter thinks it writes; done(text) when it closes it"""

    def __init__(self, done):
        self.done, self.parts = done, []

    def write(self, text):
        self.parts.append(text)

    def __enter__(self):
        return self

    def __exit__(self, kind, *_):
        if kind is None:
            self.done("".join(self.parts))


class Hand:
    def __init__(self, gen):
        self.gen, self.lifter, self.functions, self.table = gen, None, 0, {}
        self.marks = collections.Counter()

    def prepare(self):
        import a64_lift
        import a64_rtgen
        import chunks
        import fastfp
        import lifted_c
        import split_giants
        self.a64_lift, self.a64_rtgen, self.fastfp, self.split_giants, self.lifted_c = a64_lift, a64_rtgen, fastfp, split_giants, lifted_c
        a64_lift.CHUNK_BYTES = PIECE
        a64_lift.open = self.open
        fastfp.open = lambda path, mode="r", **more: Taken(lambda text: None) if path.endswith("a64_fpx.h") else builtins.open(path, mode, **more)
        base = chunks.write

        def write(lifter, *args, **more):
            self.lifter = lifter
            return base(lifter, *args, **more)
        chunks.write = write
        # What the lifter does to its files afterwards. The edits of oot_patches are for another game and change nothing here; the page
        # marks are made in chunk(). split_big only makes parts of about equal cost.
        chunks.split_big = lambda *_: []
        chunks.edit_c = lambda *_, **__: None

    def open(self, path, mode="r", **more):
        """a64_lift's open"""
        name = os.path.basename(path)
        if "w" in mode:
            if CHUNK.fullmatch(name):
                return Taken(lambda text: self.chunk(name, text))
            if name == "a64_fpx.h":
                return Taken(lambda text: self.headers(path, text))
            if name in ("a64_table.c", "a64_hooks.c"):
                return Taken(lambda text: self.once(name, text))
        return builtins.open(path, mode, **more)

    def headers(self, path, text):
        """The lifter's first file: what the others include has to be whole before one of them is compiled"""
        if self.fastfp.fastfp_mode():   # (it adds this at its end otherwise)
            text += self.fastfp.FASTFP_HEADER
        with open(path, "w", newline="\n") as f:
            f.write(text)
        self.a64_rtgen.write(self.gen)   # (once more at the lifter's end, when it finds them the same and leaves them)
        self.lifter._write_table(self.gen)   # (known already, and long to compile)

    def once(self, name, text):
        if name not in self.table:
            self.table[name] = hash(text)
            app.put(name, text)
        elif self.table[name] != hash(text):
            raise ValueError(name + " changed while the C was written")

    def chunk(self, name, text):
        if not os.environ.get("A64_MARK_EACH"):
            text = self.a64_lift.mark_groups(text, self.marks)
        count = len(self.lifted_c.HEAD.findall(text))
        text, _ = self.split_giants.split_text(text)
        app.put(name, text)
        self.functions += count
        app.progress(self.functions, len(self.lifter.funcs))


def main(kit_src, exefs, work, port):
    """port/stubs.txt: names whose empty stubs the port defines itself"""
    import sys
    lines = sys.stdout = sys.stderr = Lines(sys.stdout)
    gen = os.path.join(work, "sa", "gen")
    hand = Hand(gen)
    try:
        run_lift.main(kit_src, exefs, work, hand.prepare)
        with open(os.path.join(port, "stubs.txt")) as f:
            ours = set(f.read().split())
        for name in ("a64_stubs.c", "a64_suyu.c", "hos_image.c", "nvn2_exports.c"):
            with open(os.path.join(gen, name), encoding="utf-8") as f:
                text = f.read()
            if name == "a64_stubs.c":
                text = "".join(l for l in text.splitlines(True) if not (l.startswith("void imp_") and l[len("void imp_"):].split("(")[0] in ours))
            app.put(name, text)
        with open(os.path.join(port, "a64_rt.c"), encoding="utf-8") as f:
            app.put("a64_rt.c", f.read())
        if hand.functions != len(hand.lifter.funcs):
            raise ValueError("%d of %d functions were written" % (hand.functions, len(hand.lifter.funcs)))
        lines.next()
    except BaseException:
        app.step(min(lines.at, WRITE), FAILED, "failed")
        raise
