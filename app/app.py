"""Builds a PS5 app out of the compiler, Python and this folder's screen. Used by test_app.py here and in ../lifter.

Needs work/ps5-clang and work/ps5-python (build.sh and build-python.sh, or their archives unpacked there) as far as the app uses them,
LLVM 18, ps5-kit (PS5_KIT, or ~/ps5-kit), ps5-native-tool (PS5_NATIVE_TOOL) and ImageMagick.
"""
import concurrent.futures
import glob
import json
import os
import re
import shutil
import subprocess
import sys

APP = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(APP)
KIT = os.path.join(os.environ.get("PS5_KIT") or os.path.expanduser("~/ps5-kit"), "kit")
LLVM = os.environ.get("LLVM_BIN") or next(d for d in ("/opt/homebrew/opt/llvm@18/bin", "/usr/lib/llvm-18/bin") if os.path.isdir(d))
NATIVE = os.environ.get("PS5_NATIVE_TOOL") or os.path.expanduser("~/Developer/Squid2Recomp/tools/bin/ps5-native-tool")
CLANG, PYTHON = os.path.join(ROOT, "work", "ps5-clang"), os.path.join(ROOT, "work", "ps5-python")
sdk = os.path.join(KIT, "sdk", "target")
tool = lambda name: os.path.join(LLVM, name)
place = lambda flags: [a.replace("{kit}", KIT) for a in flags]
with open(os.path.join(KIT, "kit.json")) as f:
    info = json.load(f)

# C++ uses the settings of toolchain/ps5.cmake: it has to agree with the libraries.
CPP = ["-target", "x86_64-unknown-freebsd9", "-D__PROSPERO__=1", "-D__SCE__=1", "-fshort-wchar", "-fPIC", "-femulated-tls", "-fno-stack-protector",
       "-march=znver2", "-nostdlibinc", "-nostdinc++", "-isystem", sdk + "/include/c++/v1", "-isystem", sdk + "/include", "-O2",
       "-fno-rtti", "-fno-exceptions", "-w", "-I", CLANG + "/include", "-I", PYTHON + "/include"]
C = place(info["target_flags"]) + ["-march=znver2", "-std=gnu17", "-O2", "-Wall", "-Wextra", "-Werror", "-I", APP]
# What the libraries call and a PS5 app doesn't get from the system: ps5-kit has most of it.
BIND = ["realpath", "getcwd", "strsignal", "posix_madvise", "isatty", "getpwnam_r", "statfs", "fstatfs", "wait4", "umask", "getpwuid", "fork"]
# These libraries link here and give an app nothing: a call into them would jump to address 0 (learned from dread-ps5's link.sh).
NOTHING = {"libkernel_sys.so", "libScePosixForWebKit.so", "libSceRandom.so"}


def names(path, *kind):
    text = subprocess.run([tool("llvm-nm"), *kind, path], capture_output=True, text=True).stdout
    return {l.split()[-1].split("@")[0] for l in text.splitlines() if l.strip() and not l.endswith(":")}


def lifter():
    """What build needs for ../lifter and Python: (sources, libraries, flags, local)"""
    here = os.path.join(ROOT, "lifter")
    python = ["-I" + PYTHON + "/include", "-Wno-unused-parameter", "-Wno-missing-field-initializers", "-Wno-cast-function-type"]
    local = []   # what wide.c and none.c define
    for n in ("wide.c", "none.c"):
        with open(os.path.join(here, n)) as f:
            text = f.read()
        local += re.findall(r"^(?:size_t|W|int|long) \*?(\w+)\(", text, re.M) + re.findall(r"NONE\((\w+)\)(?! long)", text)
    return ([os.path.join(here, n) for n in ("python.c", "wide.c", "none.c", "_lift.cpp")], sorted(glob.glob(PYTHON + "/lib/*.a")),
            {"python.c": python, "wide.c": ["-fno-builtin", "-w"], "none.c": ["-fno-builtin", "-w"],
             "_lift.cpp": ["-std=c++20", '-DTRANSLATOR="%s/src/third_party/a64-kit/lift/suyu/arm64_to_c.h"' % KIT]}, local)


def build(title_id, name, work, sources, libraries, icon="{ }", flags={}, local=()):
    """The app in work/<title_id>, without its input. flags: more compiler flags for a source; local: names the app may not export."""
    obj, out = os.path.join(work, "obj"), os.path.join(work, title_id)
    os.makedirs(obj, exist_ok=True)

    def compile(source):
        target = os.path.join(obj, os.path.basename(source) + ".o")
        cpp = source.endswith(".cpp")
        subprocess.run([tool("clang++" if cpp else "clang")] + (CPP + ["-std=c++17"] if cpp else C) + flags.get(os.path.basename(source), []) +
                       ["-c", source, "-o", target], check=True)
        return target
    with concurrent.futures.ThreadPoolExecutor() as pool:
        objects = list(pool.map(compile, sources))
    libs = [os.path.join(sdk, "lib", n) for n in ("libc++.a", "libc++abi.a", "libunwind.a", "libps5platform.a")]
    with open(os.path.join(work, "local.map"), "w") as f:   # (the app may not export them)
        f.write("{ local: %s };\n" % " ".join(n + ";" for n in [*BIND, "sysconf", *local]))
    elf, middle = os.path.join(work, "app.elf"), os.path.join(work, "eboot.elf")
    subprocess.run([tool("ld.lld"), "-m", "elf_x86_64", "-pie", "--eh-frame-hdr", "-z", "max-page-size=0x4000", "-mllvm", "-emulated-tls"] +
                   place(info["link"]["script"]) + ["-L", sdk + "/lib"] + place(info["link"]["flags"]) + ["--defsym=%s=ps5_%s" % (n, n) for n in BIND] +
                   ["--version-script", os.path.join(work, "local.map"), "--version-script", os.path.join(KIT, "link", "native", "app-symbols.map"), "--exclude-libs=ALL", "--gc-sections",
                    "--error-limit=0", "-e", "_start", "-Map=" + os.path.join(work, "app.map"), "-o", elf, os.path.join(KIT, "obj", "app_crt.o")] +
                   objects + ["--start-group"] + libraries + libs +
                   [os.path.join(KIT, "lib", "libclang_rt.builtins-x86_64.a"), "--end-group", "--as-needed"] +
                   sorted(glob.glob(sdk + "/lib/*.so")) + ["--hash-style=gnu"], check=True)

    given = set().union(*(names(p, "-D", "--defined-only") for p in glob.glob(sdk + "/lib/*.so") if os.path.basename(p) not in NOTHING))
    # A replacement that calls the function it replaces would call itself without end.
    code = subprocess.run([tool("llvm-objdump"), "-d", "--no-show-raw-insn", "--disassemble-symbols=" + ",".join("ps5_" + n for n in BIND), elf],
                          capture_output=True, text=True, check=True).stdout
    for part in code.split("\n\n"):
        at = part.split(">:")[0].split("<")[-1]
        if at.startswith("ps5_") and any("call" in l and l.endswith(("<%s>" % at, "<%s>" % at[4:])) for l in part.splitlines()):
            raise SystemExit(at + " calls itself")
    missing = sorted(names(elf, "-D", "--undefined-only") - given)
    if missing:
        raise SystemExit("a PS5 app does not get: " + " ".join(missing))
    subprocess.run([NATIVE, "link", "--in", elf, "--out", middle, "--stub-dir", sdk + "/lib", "--module-sdk", "0x02000009", "--companion-sdk",
                    "0x08050001", "--file-name", "eboot.elf"], check=True, stdout=subprocess.DEVNULL)

    os.makedirs(os.path.join(out, "sce_sys"), exist_ok=True)
    os.makedirs(os.path.join(out, "sce_module"), exist_ok=True)
    subprocess.run([NATIVE, "self", "--sign", "--in", middle, "--out", out + "/eboot.bin", "--magic", "0x1D3D154F"], check=True, stdout=subprocess.DEVNULL)
    subprocess.run([NATIVE, "self", "--inspect", "--file", out + "/eboot.bin"], check=True)
    shutil.copyfile(os.path.join(KIT, "title", "sce_module", "libc.prx"), out + "/sce_module/libc.prx")
    subprocess.run([sys.executable, os.path.join(APP, "font.py"), out + "/font.raw"], check=True)
    font = os.path.join(APP, "font", "Montserrat-Medium.ttf")
    subprocess.run(["magick", "-size", "512x512", "gradient:#12304a-#050c14", "-font", font, "-gravity", "center", "-fill", "#f0b445", "-pointsize", "190",
                    "-annotate", "+0-40", icon, "-fill", "white", "-pointsize", "52", "-annotate", "+0+130", name, "-strip", "-alpha", "off",
                    "-define", "png:color-type=2", "-depth", "8", out + "/sce_sys/icon0.png"], check=True)
    param = {"ageLevel": {"default": 0}, "applicationCategoryType": 0, "applicationDrmType": "free", "attribute": 0, "attribute2": 0,
             "attribute3": 139722816, "conceptId": title_id[4:], "contentBadgeType": 1, "contentId": "UP9000-%s_00-PS5CLANGTEST0000" % title_id,
             "contentVersion": "01.000.001", "downloadDataSize": 256,
             "gameIntent": {"permittedIntents": [{"intentType": "launchActivity"}]}, "kernel": {"flexibleMemorySize": 754974720},
             "localizedParameters": {"defaultLanguage": "en-US", "en-US": {"titleName": name}}, "masterVersion": "01.00",
             "requiredSystemSoftwareVersion": "0x0000000000000000", "sdkVersion": "0x0000000000000000", "titleId": title_id, "versionFileUri": ""}
    with open(out + "/sce_sys/param.json", "w") as f:
        json.dump(param, f, indent=2)
    print("built %s, eboot.bin %.1f MB" % (out, os.path.getsize(out + "/eboot.bin") / 1e6))
    return out
