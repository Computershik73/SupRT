"""Check that every import of a Windows binary exists on the phone.

A native exe for WP8.1 is linked against import libs (lib/phone) or a foreign
toolchain's own (llvm-mingw links KERNEL32.dll and its own msvcrt.dll list), and
the loader on the device refuses the whole image if a single DLL or symbol is
missing - with nothing on the console to say which. lib/phone/exports_index.tsv
lists what the device's DLLs export (symbol <TAB> dll, taken from the phone), so
an image can be checked here, before it is copied anywhere.

How an import is judged, first match wins:

  --local DLLs       a DLL shipped in the app package (SupCore.dll, sqlite3.dll):
                     against that DLL's own exports.
  --framework appx   a DLL of a framework package (VCLibs: vccorlib120_app.dll,
                     msvcp120_app.dll, msvcr120_app.dll and their d variants):
                     against the DLLs inside that .appx.
  api-ms-win-*.dll   an API set: the phone resolves it through its schema to a
                     host DLL. API_SET_HOSTS approximates that schema by
                     prefix - the set's version suffix is not checked, and a
                     set hosted outside its prefix's DLL may pass falsely or
                     fail - until the device's schema is dumped. The symbol
                     must be exported by one of the hosts in the index.
  anything else      a DLL of the phone: it must be in the index and export
                     the name.

An import by ordinal passes when its DLL is known: the index has names only.

    python tools/check_imports.py [--local DLL_OR_DIR ...] [--framework APPX ...]
                                  image [more ...]

Exit status 0 when every import resolves. For a symbol that is missing from the
DLL named, the DLLs that do export it are listed: a KERNEL32.dll import found in
KERNELBASE.DLL is a link-line fix, not a dead end.
"""

import argparse
import glob
import os
import subprocess
import sys
import tempfile
import zipfile
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INDEX = os.path.join(ROOT, "lib", "phone", "exports_index.tsv")
READOBJ_CANDIDATES = [
    os.environ.get("LLVM_READOBJ", ""),
    os.path.join(os.environ.get("LLVM_MINGW", ""), "bin", "llvm-readobj.exe"),
    "llvm-readobj",
]

# API-set prefix -> host DLLs, first match wins: an approximation of Windows
# 8.1's apisetschema by prefix (see the docstring), not a dump of it.
API_SET_HOSTS = [
    ("api-ms-win-core-com-", ["combase.dll"]),
    ("api-ms-win-core-winrt-", ["combase.dll"]),
    ("api-ms-win-core-rtlsupport-", ["ntdll.dll", "kernelbase.dll"]),
    ("api-ms-win-security-sddl-", ["sechost.dll"]),
    ("api-ms-win-security-lsalookup-", ["sechost.dll"]),
    ("api-ms-win-security-", ["kernelbase.dll", "sechost.dll"]),
    ("api-ms-win-core-", ["kernelbase.dll"]),
    ("api-ms-win-", ["kernelbase.dll"]),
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


def exports_of(readobj, dll_path):
    out = subprocess.run([readobj, "--coff-exports", dll_path],
                         capture_output=True, text=True, check=True).stdout
    return {line.split(":", 1)[1].strip() for line in out.splitlines()
            if line.strip().startswith("Name:")}


def local_exports(readobj, paths):
    result = {}
    for p in paths:
        dlls = glob.glob(os.path.join(p, "*.dll")) if os.path.isdir(p) else [p]
        for d in dlls:
            result[os.path.basename(d).lower()] = exports_of(readobj, d)
    return result


def framework_exports(readobj, appxs):
    result = {}
    for appx in appxs:
        with zipfile.ZipFile(appx) as z, tempfile.TemporaryDirectory() as tmp:
            for n in z.namelist():
                if n.lower().endswith(".dll") and "/" not in n:
                    z.extract(n, tmp)
                    result[n.lower()] = exports_of(readobj, os.path.join(tmp, n))
    return result


def api_set_hosts(dll):
    for prefix, hosts in API_SET_HOSTS:
        if dll.startswith(prefix):
            return hosts
    return None


def resolve(dll, name, by_dll, local, framework):
    """(ok, note) for one import: dll as the image names it, name '' when by ordinal."""
    # An import by ordinal (no name) passes when its DLL is known: the index
    # has names only, but a DLL that is nowhere is still a refused image.
    d = dll.lower()
    if d in local:
        return (not name or name in local[d]), "package DLL"
    if d in framework:
        return (not name or name in framework[d]), "framework DLL"
    hosts = api_set_hosts(d)
    if hosts is not None:
        for h in hosts:
            if not name or name in by_dll.get(h, ()):
                return True, "API set -> " + h
        return False, "API set, not in " + ", ".join(hosts)
    exported = by_dll.get(d)
    if exported is None:
        return False, "DLL not on the device"
    return (not name or name in exported), ("by ordinal, not checked" if not name else "")


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.strip().splitlines()[0])
    ap.add_argument("--local", action="append", default=[], help="package DLL or folder of them")
    ap.add_argument("--framework", action="append", default=[], help="framework package .appx")
    ap.add_argument("images", nargs="+")
    args = ap.parse_args(argv[1:])

    by_dll, by_symbol = load_index()
    readobj = find_readobj()
    local = local_exports(readobj, args.local)
    framework = framework_exports(readobj, args.framework)
    failed = False
    for image in args.images:
        imports = imports_of(readobj, image)
        bad = [(dll, name, note) for dll, name in imports
               for ok, note in [resolve(dll, name, by_dll, local, framework)] if not ok]
        dlls = sorted({d for d, _ in imports}, key=str.lower)
        print("%s: %d imports from %s" % (image, len(imports), ", ".join(dlls)))
        for dll, name, note in sorted(bad, key=lambda b: (b[0].lower(), b[1])):
            failed = True
            where = sorted(by_symbol.get(name, ()))
            print("  missing %s!%s (%s) %s" % (dll, name, note,
                                               ("- found in " + ", ".join(where)) if where else "- NOWHERE"))
        if not bad:
            print("  all imports resolve on the device")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
