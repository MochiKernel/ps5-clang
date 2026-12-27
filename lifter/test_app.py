"""Build the lifter's test app into work/lifttest/<title ID>: python3 lifter/test_app.py EXEFS GEN

EXEFS: your own dump's exefs folder. GEN: the C a computer made of it with the same ps5-kit (the lifter's own result, not edited later).
app/app.py says what is needed. The app holds your game's program in input/. Never publish it.
"""
import glob
import hashlib
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "app"))
import app  # noqa: E402

KIT_SRC = os.path.join(app.KIT, "src")
sources = [os.path.join(HERE, n) for n in ("test_main.c", "python.c", "wide.c", "none.c", "_lift.cpp")] + [
    os.path.join(app.APP, n) for n in ("missing.c", "ui.c", "draw.c", "screen.c")]
python = ["-I" + app.PYTHON + "/include", "-Wno-unused-parameter", "-Wno-missing-field-initializers", "-Wno-cast-function-type"]
translator = '-DTRANSLATOR="%s/third_party/a64-kit/lift/suyu/arm64_to_c.h"' % KIT_SRC
local = []   # what wide.c and none.c define
for n in ("wide.c", "none.c"):
    with open(os.path.join(HERE, n)) as f:
        text = f.read()
    local += re.findall(r"^(?:size_t|W|int|long) \*?(\w+)\(", text, re.M) + re.findall(r"NONE\((\w+)\)(?! long)", text)
out = app.build("PPSA99337", "Lifter test", os.path.join(app.ROOT, "work", "lifttest"), sources, sorted(glob.glob(app.PYTHON + "/lib/*.a")), icon="A > C",
                flags={"python.c": python, "wide.c": ["-fno-builtin", "-w"], "none.c": ["-fno-builtin", "-w"], "_lift.cpp": ["-std=c++20", translator]}, local=local)
for d in ("input", "lifter"):
    shutil.rmtree(os.path.join(out, d), ignore_errors=True)
    os.makedirs(os.path.join(out, d))
only = shutil.ignore_patterns("__pycache__", "*.so", "*.dll", ".*")
for part in ("nx2", "host", os.path.join("third_party", "a64-kit")):
    shutil.copytree(os.path.join(KIT_SRC, part), os.path.join(out, "lifter", "src", part), ignore=only)
for f in ("run_lift.py", "lift_test.py"):
    shutil.copy(os.path.join(HERE, f), os.path.join(out, "lifter"))
shutil.copy(os.path.join(app.PYTHON, "python.zip"), os.path.join(out, "lifter"))
shutil.copytree(sys.argv[1], os.path.join(out, "input", "exefs"), ignore=only)
with open(os.path.join(out, "input", "expected.txt"), "w") as f:
    for name in sorted(os.listdir(sys.argv[2])):
        with open(os.path.join(sys.argv[2], name), "rb") as c:
            f.write("%s %s\n" % (hashlib.file_digest(c, "sha256").hexdigest(), name))
