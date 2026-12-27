"""Build the test app into work/test/<title ID>: python3 app/test_app.py SOURCE

SOURCE is a file of a game's generated C (see inputs.py). Needs work/ps5-clang (build.sh, or its archive unpacked there), LLVM 18,
ps5-kit (PS5_KIT, or ~/ps5-kit), ps5-native-tool (PS5_NATIVE_TOOL) and ImageMagick.
The app holds your game's code in input/. Never publish it.
"""
import concurrent.futures
import glob
import json
import os
import shutil
import subprocess
import sys

APP = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(APP)
KIT = os.path.join(os.environ.get("PS5_KIT") or os.path.expanduser("~/ps5-kit"), "kit")
LLVM = os.environ.get("LLVM_BIN") or next(d for d in ("/opt/homebrew/opt/llvm@18/bin", "/usr/lib/llvm-18/bin") if os.path.isdir(d))
NATIVE = os.environ.get("PS5_NATIVE_TOOL") or os.path.expanduser("~/Developer/Squid2Recomp/tools/bin/ps5-native-tool")
CLANG = os.path.join(ROOT, "work", "ps5-clang")
ID, NAME = "PPSA99336", "Compiler test"
work = os.path.join(ROOT, "work", "test")
obj, out = os.path.join(work, "obj"), os.path.join(work, ID)
sdk = os.path.join(KIT, "sdk", "target")
tool = lambda name: os.path.join(LLVM, name)
with open(os.path.join(KIT, "kit.json")) as f:
    info = json.load(f)
place = lambda flags: [a.replace("{kit}", KIT) for a in flags]
os.makedirs(obj, exist_ok=True)

# C++ uses the settings of toolchain/ps5.cmake: it has to agree with the libraries.
CPP = ["-target", "x86_64-unknown-freebsd9", "-D__PROSPERO__=1", "-D__SCE__=1", "-fshort-wchar", "-fPIC", "-femulated-tls", "-fno-stack-protector",
       "-march=znver2", "-nostdlibinc", "-nostdinc++", "-isystem", sdk + "/include/c++/v1", "-isystem", sdk + "/include", "-std=c++17", "-O2",
       "-fno-rtti", "-fno-exceptions", "-w", "-I", CLANG + "/include"]
C = place(info["target_flags"]) + ["-march=znver2", "-std=gnu17", "-O2", "-Wall", "-Wextra", "-Werror"]


def compile(source):
    target = os.path.join(obj, os.path.basename(source) + ".o")
    subprocess.run([tool("clang++" if source.endswith(".cpp") else "clang")] + (CPP if source.endswith(".cpp") else C) +
                   ["-c", source, "-o", target], check=True)
    return target


sources = [os.path.join(APP, n) for n in ("test_main.c", "compiler.cpp", "fast_heap.c", "missing.c", "ui.c", "draw.c", "screen.c")]
with concurrent.futures.ThreadPoolExecutor() as pool:
    objects = list(pool.map(compile, sources))

# What LLVM calls and a PS5 app doesn't get from the system: ps5-kit has most of it.
BIND = ["realpath", "getcwd", "strsignal", "posix_madvise", "isatty", "getpwnam_r", "statfs", "fstatfs", "wait4", "sysconf", "umask", "getpwuid", "fork"]
libs = [os.path.join(sdk, "lib", n) for n in ("libc++.a", "libc++abi.a", "libunwind.a", "libps5platform.a")]
with open(os.path.join(work, "local.map"), "w") as f:   # (the app may not export them)
    f.write("{ local: %s };\n" % " ".join(n + ";" for n in BIND))
elf, middle = os.path.join(work, "test.elf"), os.path.join(work, "eboot.elf")
subprocess.run([tool("ld.lld"), "-m", "elf_x86_64", "-pie", "--eh-frame-hdr", "-z", "max-page-size=0x4000", "-mllvm", "-emulated-tls"] +
               place(info["link"]["script"]) + ["-L", sdk + "/lib"] + place(info["link"]["flags"]) + ["--defsym=%s=ps5_%s" % (n, n) for n in BIND] +
               ["--version-script", os.path.join(work, "local.map"), "--version-script", os.path.join(KIT, "link", "native", "app-symbols.map"), "--exclude-libs=ALL", "--gc-sections",
                "--error-limit=0", "-e", "_start", "-Map=" + os.path.join(work, "test.map"), "-o", elf, os.path.join(KIT, "obj", "app_crt.o")] +
               objects + ["--start-group"] + sorted(glob.glob(CLANG + "/lib/lib*.a")) + libs +
               [os.path.join(KIT, "lib", "libclang_rt.builtins-x86_64.a"), "--end-group", "--as-needed"] +
               sorted(glob.glob(sdk + "/lib/*.so")) + ["--hash-style=gnu"], check=True)


def names(kind, path):
    text = subprocess.run([tool("llvm-nm"), "-D", kind, path], capture_output=True, text=True).stdout
    return {l.split()[-1].split("@")[0] for l in text.splitlines() if l.strip()}


# These libraries link here and give an app nothing: a call into them would jump to address 0 (learned from dread-ps5's link.sh).
nothing = {"libkernel_sys.so", "libScePosixForWebKit.so", "libSceRandom.so"}
given = set().union(*(names("--defined-only", p) for p in glob.glob(sdk + "/lib/*.so") if os.path.basename(p) not in nothing))
missing = sorted(names("--undefined-only", elf) - given)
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
shutil.rmtree(out + "/input", ignore_errors=True)
subprocess.run([sys.executable, os.path.join(APP, "inputs.py"), sys.argv[1], out + "/input"], check=True)
font = os.path.join(APP, "font", "Montserrat-Medium.ttf")
subprocess.run(["magick", "-size", "512x512", "gradient:#12304a-#050c14", "-font", font, "-gravity", "center", "-fill", "#f0b445", "-pointsize", "190",
                "-annotate", "+0-40", "{ }", "-fill", "white", "-pointsize", "52", "-annotate", "+0+130", NAME, "-strip", "-alpha", "off",
                "-define", "png:color-type=2", "-depth", "8", out + "/sce_sys/icon0.png"], check=True)
param = {"ageLevel": {"default": 0}, "applicationCategoryType": 0, "applicationDrmType": "free", "attribute": 0, "attribute2": 0,
         "attribute3": 139722816, "conceptId": ID[4:], "contentBadgeType": 1, "contentId": "UP9000-%s_00-PS5CLANGTEST0000" % ID,
         "contentVersion": "01.000.001", "downloadDataSize": 256,
         "gameIntent": {"permittedIntents": [{"intentType": "launchActivity"}]}, "kernel": {"flexibleMemorySize": 754974720},
         "localizedParameters": {"defaultLanguage": "en-US", "en-US": {"titleName": NAME}}, "masterVersion": "01.00",
         "requiredSystemSoftwareVersion": "0x0000000000000000", "sdkVersion": "0x0000000000000000", "titleId": ID, "versionFileUri": ""}
with open(out + "/sce_sys/param.json", "w") as f:
    json.dump(param, f, indent=2)
print("built %s, eboot.bin %.1f MB" % (out, os.path.getsize(out + "/eboot.bin") / 1e6))
