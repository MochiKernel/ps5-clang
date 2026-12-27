"""lift_test.py : what the test app runs: the lifter, then every file it wrote against the list from a computer (SHA-256, expected.txt).
SPDX-License-Identifier: GPL-3.0-or-later"""
import os
import sys
import time

import app

RUNNING, DONE, FAILED = 1, 2, 3
# The lifter prints "lift: <what> in <seconds>" at the end of each part of its work; the parts that end a step on the screen:
ENDS = ("image", "discover", "emit", "page-mark groups")
READ, FIND, WRITE, EDIT, COMPARE = range(5)


class Steps:
    """Prints on, and moves the steps on the screen"""

    def __init__(self, out):
        self.out, self.at, self.since = out, READ, time.time()
        app.step(READ, RUNNING, "")

    def next(self, state=DONE):
        now = time.time()
        app.step(self.at, state, "%.0f s" % (now - self.since))
        self.at, self.since = self.at + 1, now
        if state == DONE and self.at <= COMPARE:
            app.step(self.at, RUNNING, "")

    def write(self, text):
        self.out.write(text)
        for line in text.splitlines():
            if self.at <= EDIT and (line.startswith("discovered ") if self.at == FIND else line.startswith("image: ") if self.at == READ else
                                    line.startswith("lift: ") and ENDS[self.at] in line):
                self.next()
        return len(text)

    def flush(self):
        pass


def sha256(path):
    import _sha2
    h = _sha2.sha256()
    with open(path, "rb") as f:
        while block := f.read(1 << 20):
            h.update(block)
    return h.hexdigest()


def main(kit_src, exefs, work, expected):
    import run_lift
    steps = sys.stdout = sys.stderr = Steps(sys.stdout)
    began = time.time()
    try:
        run_lift.main(kit_src, exefs, work)
        print("THE LIFT TOOK %.1f s" % (time.time() - began))
        while steps.at < COMPARE:
            steps.next()
        gen = os.path.join(work, "sa", "gen")
        with open(expected) as f:
            want = dict(reversed(line.split()) for line in f)
        have = {name: sha256(os.path.join(gen, name)) for name in sorted(os.listdir(gen))}
        wrong = sorted(name for name in want.keys() | have.keys() if want.get(name) != have.get(name))
        print("%d files, %d the same as the computer's%s" % (len(have), len(want) - len(wrong), ", others: " + " ".join(wrong) if wrong else ""))
        for name in have:   # (1.5 GB, only this app's own files)
            os.remove(os.path.join(gen, name))
        if wrong:
            raise ValueError("the C is not the computer's")
        steps.next()
    except BaseException:
        steps.next(FAILED)
        raise
