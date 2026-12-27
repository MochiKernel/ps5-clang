"""python-library.py LIB OUT.zip : Python's own library as compiled files in a zip that is not packed, so an app can use them where they lie.
Run it with the same version of Python."""
import importlib.util
import marshal
import sys
import zipfile
from pathlib import Path

LEFT_OUT = {"test", "tests", "idlelib", "tkinter", "turtledemo", "ensurepip", "lib2to3", "pydoc_data", "venv", "distutils", "sqlite3", "curses", "dbm",
            "xmlrpc", "wsgiref", "asyncio", "unittest", "msilib", "__phello__", "email", "http", "html", "xml", "ctypes"}
lib = Path(sys.argv[1])
with zipfile.ZipFile(sys.argv[2], "w", zipfile.ZIP_STORED) as z:
    for f in sorted(lib.rglob("*.py")):
        name = f.relative_to(lib)
        if LEFT_OUT & set(name.parts) or name.name in ("turtle.py", "antigravity.py", "this.py"):
            continue
        code = compile(f.read_bytes(), name.as_posix(), "exec", dont_inherit=True, optimize=1)
        z.writestr(zipfile.ZipInfo(name.as_posix() + "c", (2020, 1, 1, 0, 0, 0)), importlib.util.MAGIC_NUMBER + b"\0" * 12 + marshal.dumps(code))
    print(len(z.namelist()), "files")
