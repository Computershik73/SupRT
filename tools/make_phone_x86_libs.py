"""Make lib/phone-x86: the WP8.1 emulator's import libraries, for llvm-mingw.

lib/phone holds the phone's import libraries, ARM only. The emulator is the
same system on x86, where stdcall names are decorated (_Func@N) - so the same
export lists (taken from the ARM libraries) are written as .def files with the
decoration llvm-mingw's own i686 import libraries give each name, and turned
into libraries by llvm-dlltool. A name mingw does not know stays undecorated
(cdecl). build/toolchain/phone.cmake links these for the i686 toolchain.

    python tools/make_phone_x86_libs.py [LLVM_MINGW]
"""

import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MINGW = sys.argv[1] if len(sys.argv) > 1 else os.environ.get(
    "LLVM_MINGW", r"C:\tools\llvm-mingw-20261006-msvcrt-x86_64")
NM = os.path.join(MINGW, "bin", "llvm-nm.exe")
DLLTOOL = os.path.join(MINGW, "bin", "llvm-dlltool.exe")
SRC = os.path.join(ROOT, "lib", "phone")
OUT = os.path.join(ROOT, "lib", "phone-x86")


def nm(path):
    return subprocess.run([NM, path], capture_output=True, text=True, errors="replace").stdout


# name -> decorated name ("Func@8"), from every i686 import library of mingw
decorated = {}
libdir = os.path.join(MINGW, "i686-w64-mingw32", "lib")
for f in os.listdir(libdir):
    if f.endswith(".a"):
        for m in re.finditer(r" T __imp__(\w+)@(\d+)$", nm(os.path.join(libdir, f)), re.M):
            decorated.setdefault(m.group(1), m.group(1) + "@" + m.group(2))

os.makedirs(OUT, exist_ok=True)
for f in sorted(os.listdir(SRC)):
    if not f.endswith(".lib"):
        continue
    text = nm(os.path.join(SRC, f))
    dll = re.search(r"__IMPORT_DESCRIPTOR_(\S+)", text).group(1)
    names = sorted(set(re.findall(r" T __imp_(\w+)$", text, re.M)))
    names = [n for n in names if not n.startswith("_")] or names
    deff = os.path.join(OUT, f[:-4] + ".def")
    with open(deff, "w") as d:
        d.write("LIBRARY %s.dll\nEXPORTS\n" % dll)
        for n in names:
            d.write("  %s\n" % decorated.get(n, n))
    subprocess.run([DLLTOOL, "-m", "i386", "-k", "-d", deff, "-l", os.path.join(OUT, f)], check=True)
    os.remove(deff)
    print("%-20s %-20s %4d names" % (f, dll + ".dll", len(names)))
