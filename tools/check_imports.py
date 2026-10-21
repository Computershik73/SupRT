"""Check that every import of a Windows binary exists on the phone.

A native exe for WP8.1 is linked against import libs (lib/phone) or a foreign
toolchain's own (llvm-mingw links KERNEL32.dll and its own msvcrt.dll list), and
the loader on the device refuses the whole image if a single DLL or symbol is
missing - with nothing on the console to say which. lib/phone/exports_index.tsv
lists what the device's DLLs export (symbol <TAB> dll, taken from the phone), so
an image can be checked here, before it is copied anywhere.

Imports by ordinal are reported, not checked: the index has names only.

    python tools/check_imports.py path/to/supd.exe [more.exe ...]

Exit status 0 when every import resolves. For a symbol that is missing from the
DLL named, the DLLs that do export it are listed: a KERNEL32.dll import found in
KERNELBASE.DLL is a link-line fix, not a dead end.
"""

import os
import subprocess
import sys
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INDEX = os.path.join(ROOT, "lib", "phone", "exports_index.tsv")
READOBJ_CANDIDATES = [
    os.environ.get("LLVM_READOBJ", ""),
    os.path.join(os.environ.get("LLVM_MINGW", ""), "bin", "llvm-readobj.exe"),
    "llvm-readobj",
]


def load_index():
    by_dll = defaultdict(set)
    by_symbol = defaultdict(set)
    with open(INDEX, encoding="utf-8", errors="replace") as f:
        for line in f:
            parts = line.rstrip("\r\n").split("\t")
            if len(parts) != 2:
                continue
            symbol, dll = parts
            by_dll[dll.lower()].add(symbol)
            by_symbol[symbol].add(dll)
    return by_dll, by_symbol


def find_readobj():
    for c in READOBJ_CANDIDATES:
        if not c:
            continue
        try:
            subprocess.run([c, "--version"], capture_output=True, check=True)
            return c
        except (OSError, subprocess.CalledProcessError):
            continue
    sys.exit("llvm-readobj not found: set LLVM_MINGW or LLVM_READOBJ")


def imports_of(readobj, image):
    out = subprocess.run([readobj, "--coff-imports", image],
                         capture_output=True, text=True, check=True).stdout
    dll, result = None, []
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("Name:"):
            dll = line.split(":", 1)[1].strip()
        elif line.startswith("Symbol:") and dll:
            sym = line.split(":", 1)[1].strip()
            # "Symbol: CreateFileW (204)" -> name and hint
            name = sym.split(" (")[0].strip()
            result.append((dll, name))
    return result


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip().splitlines()[0])
        print("usage: check_imports.py image.exe [...]")
        return 2
    by_dll, by_symbol = load_index()
    readobj = find_readobj()
    failed = False
    for image in argv[1:]:
        imports = imports_of(readobj, image)
        missing_dlls = defaultdict(list)
        missing = []
        for dll, name in imports:
            exported = by_dll.get(dll.lower())
            if exported is None:
                missing_dlls[dll].append(name)
            elif name and name not in exported:
                missing.append((dll, name))
        dlls = sorted({d for d, _ in imports}, key=str.lower)
        print("%s: %d imports from %s" % (image, len(imports), ", ".join(dlls)))
        for dll, names in sorted(missing_dlls.items()):
            failed = True
            print("  DLL not on the device: %s (%d symbols)" % (dll, len(names)))
            for n in sorted(names):
                where = sorted(by_symbol.get(n, ()))
                print("    %-40s %s" % (n, ("found in " + ", ".join(where)) if where else "NOWHERE"))
        for dll, n in sorted(missing):
            failed = True
            where = sorted(by_symbol.get(n, ()))
            print("  missing %s!%s %s" % (dll, n, ("- found in " + ", ".join(where)) if where else "- NOWHERE"))
        if not missing_dlls and not missing:
            print("  all imports resolve on the device")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
