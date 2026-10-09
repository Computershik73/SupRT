"""Check that every import of a Windows Phone 8.1 DLL exists on the phone.

The WP8.1 build of the native DLLs links VS2022's static CRT/STL against the
phone's API-set import library (WindowsPhoneCore.lib), runtimeobject.lib and
ws2_32.lib. The loader on the phone refuses the whole DLL if a single imported
DLL or symbol is missing - the app just fails to load WaCore.dll, with nothing
to say which import it was. This script checks a DLL here, before packaging.

What a symbol is checked against:

  api-ms-win-*.dll   an API set: WP8.1 resolves it through its schema to a host
                     DLL. The symbol must be exported by that host in
                     phone/exports_index.tsv (symbol TAB dll, taken from a real
                     WP8.1 phone, ARM). API_SET_HOSTS gives the host per
                     prefix; a symbol found only in another core host is
                     accepted with a note (an error with --strict).
  WS2_32.dll etc.    a plain DLL: it must be in the index and export the name.
                     Imports by ordinal are named through WS2_32_ORDINALS.
  msvcr120_app.dll   the VCLibs 12.0 Phone framework package (LovitTls.dll):
  vccorlib120_app... checked against the DLLs inside the framework .appx of
                     the Windows Phone 8.1 SDK, when that is installed.
  Qt5Core.dll,       a DLL that ships inside the app package (--local-dll):
  WaCore.dll ...     checked against that DLL's own exports. The Qt app's exe
                     imports Qt5Core.dll, which is on no phone; without this
                     every one of its imports would be an error.

The index is ARM. For --arch x86 (the emulator) the x86-only exports of the
phone's KERNELBASE (the Interlocked* and XState functions, which ARM has as
intrinsics) are accepted as well.

    python check_imports.py [--arch arm|x86] [--strict] [--index FILE]
                            [--local-dll DIR_OR_DLL ...] image [...]

--local-dll takes a folder (every *.dll in it) or one DLL, and may be repeated:
the package-local DLLs, e.g. the Qt kit's bin folder and native\\out\\wp81-arm.

Exit status: 0 when every import resolves, 1 when one does not, 2 on usage or
tool errors. Reads only; dumpbin comes from PATH or vswhere, llvm-readobj from
LLVM_READOBJ / PATH / C:\\Program Files\\LLVM when there is no dumpbin.
"""

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_INDEX = os.path.join(HERE, "phone", "exports_index.tsv")

# API-set prefix -> host DLLs on WP8.1 (Windows 8.1 apisetschema), first match
# wins. Hosts are compared case-insensitively against the index's DLL column.
API_SET_HOSTS = [
    ("api-ms-win-core-com-", ["combase.dll"]),
    ("api-ms-win-core-winrt-", ["combase.dll"]),
    ("api-ms-win-core-rtlsupport-", ["ntdll.dll", "kernelbase.dll"]),
    ("api-ms-win-security-sddl-", ["sechost.dll"]),
    ("api-ms-win-security-lsalookup-", ["sechost.dll"]),
    ("api-ms-win-service-", ["sechost.dll"]),
    ("api-ms-win-eventing-", ["sechost.dll", "kernelbase.dll"]),
    ("api-ms-win-security-", ["kernelbase.dll", "sechost.dll"]),
    ("api-ms-win-core-", ["kernelbase.dll"]),
    # Not on WP8.1 at all: the UCRT's API sets are Windows 10's, and an
    # extension set may be absent from a device.
    ("api-ms-win-crt-", []),
    ("ext-ms-win-", []),
    ("api-ms-win-", ["kernelbase.dll"]),
]
# Accepted with a note when the schema's host does not export the symbol:
# the forwarders and the other core hosts of the phone.
FALLBACK_HOSTS = ["kernelbase.dll", "ntdll.dll", "combase.dll", "sechost.dll",
                  "k32.dll", "kernel32legacy.dll", "rpcrt4.dll"]

# x86-only exports of the phone's KERNELBASE (WindowsPhoneCore.lib x86 minus
# ARM): ARM compiles these as intrinsics, so the ARM index cannot list them.
X86_ONLY = {
    "InterlockedCompareExchange", "InterlockedCompareExchange64", "InterlockedDecrement",
    "InterlockedExchange", "InterlockedExchangeAdd", "InterlockedIncrement",
    "GetEnabledXStateFeatures", "GetXStateFeaturesMask", "LocateXStateFeature",
    "SetXStateFeaturesMask",
}

# WS2_32 imports by ordinal (Windows Phone Kits 8.1 lib\<arch>\ws2_32.lib).
WS2_32_ORDINALS = {
    1: "accept", 2: "bind", 3: "closesocket", 4: "connect", 5: "getpeername",
    6: "getsockname", 7: "getsockopt", 8: "htonl", 9: "htons", 10: "ioctlsocket",
    11: "inet_addr", 12: "inet_ntoa", 13: "listen", 14: "ntohl", 15: "ntohs",
    16: "recv", 17: "recvfrom", 18: "select", 19: "send", 20: "sendto",
    21: "setsockopt", 22: "shutdown", 23: "socket", 51: "gethostbyaddr",
    52: "gethostbyname", 53: "getprotobyname", 54: "getprotobynumber",
    55: "getservbyname", 56: "getservbyport", 57: "gethostname",
    101: "WSAAsyncSelect", 102: "WSAAsyncGetHostByAddr", 103: "WSAAsyncGetHostByName",
    104: "WSAAsyncGetProtoByNumber", 105: "WSAAsyncGetProtoByName",
    106: "WSAAsyncGetServByPort", 107: "WSAAsyncGetServByName",
    108: "WSACancelAsyncRequest", 109: "WSASetBlockingHook", 110: "WSAUnhookBlockingHook",
    111: "WSAGetLastError", 112: "WSASetLastError", 113: "WSACancelBlockingCall",
    114: "WSAIsBlocking", 115: "WSAStartup", 116: "WSACleanup", 151: "__WSAFDIsSet",
    500: "WEP",
}
ORDINALS = {"ws2_32.dll": WS2_32_ORDINALS}

# Framework package DLLs: (appx relative to the WP8.1 SDK, per arch).
VCLIBS_APPX = os.path.join(
    os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
    r"Microsoft SDKs\Windows Phone\v8.1\ExtensionSDKs\Microsoft.VCLibs\12.0\AppX\Retail",
    "{ARCH}", "Microsoft.VCLibs.{arch}.12.00.Phone.appx")
FRAMEWORK_DLLS = {"msvcr120_app.dll", "msvcp120_app.dll", "vccorlib120_app.dll", "vcomp120_app.dll"}


# ----------------------------------------------------------------- tools

def find_dumpbin():
    exe = shutil.which("dumpbin")
    if exe:
        return exe
    vswhere = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                           r"Microsoft Visual Studio\Installer\vswhere.exe")
    if not os.path.exists(vswhere):
        return None
    try:
        out = subprocess.run([vswhere, "-latest", "-products", "*", "-property", "installationPath"],
                             capture_output=True, text=True, check=True).stdout.strip().splitlines()
    except (OSError, subprocess.CalledProcessError):
        return None
    for root in out:
        hits = sorted(glob.glob(os.path.join(root, r"VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe")))
        if hits:
            return hits[-1]
    return None


def find_readobj():
    for c in (os.environ.get("LLVM_READOBJ", ""), shutil.which("llvm-readobj") or "",
              r"C:\Program Files\LLVM\bin\llvm-readobj.exe"):
        if c and os.path.exists(c):
            return c
    return None


def run(cmd):
    # VSLANG=1033 as in build.cmd: the headings parsed below are English, and
    # so are the tools' error messages then.
    return subprocess.run(cmd, capture_output=True, text=True, errors="replace", check=True,
                          env=dict(os.environ, VSLANG="1033")).stdout


# An import is (dll, name, ordinal): name is None for an import by ordinal.
def imports_dumpbin(dumpbin, image):
    out = run([dumpbin, "/nologo", "/imports", image])
    result, dll, state = [], None, None
    for raw in out.splitlines():
        line = raw.rstrip()
        if line.strip() == "Summary":
            break
        if re.match(r"^ {4}\S+$", line):            # "    KERNEL32.dll"
            dll, state = line.strip(), "header"
            continue
        if dll is None:
            continue
        if not line.strip():
            state = "symbols" if state == "header" else None
            if state is None:
                dll = None
            continue
        if state != "symbols":
            continue
        tok = line.split()
        if tok[0] == "Ordinal":
            result.append((dll, None, int(tok[1])))
        else:
            result.append((dll, tok[-1], None))
    return result


def imports_readobj(readobj, image):
    out = run([readobj, "--coff-imports", image])
    result, dll = [], None
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("Name:"):
            dll = line.split(":", 1)[1].strip()
        elif line.startswith("Symbol:") and dll:
            m = re.match(r"Symbol:\s*(\S*)\s*\((\d+)\)", line)
            if not m:
                continue
            if m.group(1):
                result.append((dll, m.group(1), None))
            else:
                result.append((dll, None, int(m.group(2))))
        elif line == "}":
            dll = None
    return result


def exports_of(tool, kind, image):
    names = set()
    if kind == "dumpbin":
        out = run([tool, "/nologo", "/exports", image])
        body = False
        for line in out.splitlines():
            if re.match(r"^\s+ordinal\s+hint\s+RVA\s+name", line):
                body = True
                continue
            if body:
                if line.strip() == "Summary":
                    break
                tok = line.split()
                if len(tok) >= 3 and tok[0].isdigit():
                    # "ordinal hint RVA name" or "ordinal hint name (forwarded to ...)"
                    name = tok[3] if len(tok) >= 4 and re.match(r"^[0-9A-F]{8}$", tok[2]) else tok[2]
                    names.add(name)
    else:
        out = run([tool, "--coff-exports", image])
        for line in out.splitlines():
            m = re.match(r"\s*Name:\s*(\S+)", line)
            if m:
                names.add(m.group(1))
    return names


# ------------------------------------------------------------------ data

def load_index(path):
    by_dll, by_symbol = defaultdict(set), defaultdict(set)
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            parts = line.rstrip("\r\n").split("\t")
            if len(parts) == 2:
                by_dll[parts[1].lower()].add(parts[0])
                by_symbol[parts[0]].add(parts[1])
    return by_dll, by_symbol


_FW_CACHE = {}


def framework_exports(tool, kind, arch, cache=_FW_CACHE):
    if arch in cache:
        return cache[arch]
    appx = VCLIBS_APPX.format(ARCH="ARM" if arch == "arm" else "x86", arch=arch)
    found = {}
    if os.path.exists(appx):
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(appx) as z:
            for n in z.namelist():
                if n.lower() in FRAMEWORK_DLLS:
                    z.extract(n, tmp)
                    found[n.lower()] = exports_of(tool, kind, os.path.join(tmp, n))
    cache[arch] = found
    return found


def local_dlls(paths):
    """--local-dll arguments -> {lowercase dll name: path}."""
    found = {}
    for path in paths or ():
        if os.path.isdir(path):
            for name in sorted(os.listdir(path)):
                if name.lower().endswith(".dll"):
                    found.setdefault(name.lower(), os.path.join(path, name))
        elif os.path.isfile(path):
            found.setdefault(os.path.basename(path).lower(), path)
        else:
            raise FileNotFoundError(path)
    return found


_LOCAL_CACHE = {}


def local_exports(tool, kind, path, cache=_LOCAL_CACHE):
    if path not in cache:
        cache[path] = exports_of(tool, kind, path)
    return cache[path]


def hosts_for(dll):
    d = dll.lower()
    for prefix, hosts in API_SET_HOSTS:
        if d.startswith(prefix):
            return hosts
    return None


# ------------------------------------------------------------------ check

def check(image, imports, by_dll, by_symbol, fw, arch, strict, local=None):
    errors, notes = [], []
    for dll, name, ordinal in imports:
        d = dll.lower()
        if local and d in local:                            # ships in the package
            path, exported = local[d]
            if name is None:
                notes.append("%s!#%d imported by ordinal from the package-local %s, not checked"
                             % (dll, ordinal, os.path.basename(path)))
            elif name not in exported:
                errors.append("%s!%s not exported by the package-local %s" % (dll, name, path))
            continue
        if name is None:
            name = ORDINALS.get(d, {}).get(ordinal)
            if name is None:
                notes.append("%s!#%d imported by ordinal, not checked" % (dll, ordinal))
                continue
        if d in FRAMEWORK_DLLS:
            if not fw:
                notes.append("%s!%s framework package not found, not checked" % (dll, name))
            elif d not in fw:
                errors.append("%s is not in the VCLibs 12.0 Phone package" % dll)
            elif name not in fw[d]:
                errors.append("%s!%s not exported by the framework package" % (dll, name))
            continue
        hosts = hosts_for(d)
        if hosts is None:                                   # a plain DLL
            if d not in by_dll:
                errors.append("%s!%s - no %s on the phone" % (dll, name, dll))
            elif name not in by_dll[d]:
                where = sorted(by_symbol.get(name, ()))
                errors.append("%s!%s not exported%s" % (dll, name,
                              (" - found in " + ", ".join(where)) if where else ""))
            continue
        if not hosts:
            errors.append("%s!%s - API set %s does not exist on WP8.1" % (dll, name, dll))
            continue
        if any(name in by_dll.get(h, ()) for h in hosts):
            continue
        if arch == "x86" and name in X86_ONLY:
            continue
        other = [h for h in FALLBACK_HOSTS if name in by_dll.get(h, ())]
        if other:
            msg = "%s!%s resolved only through %s" % (dll, name, ", ".join(other))
            (errors if strict else notes).append(msg)
            continue
        where = sorted(by_symbol.get(name, ()))
        errors.append("%s!%s exported by no core DLL of the phone%s" % (dll, name,
                      (" (only " + ", ".join(where[:6]) + ")") if where else ""))
    return errors, notes


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.strip().splitlines()[0])
    ap.add_argument("--arch", type=str.lower, choices=("arm", "x86"), default="arm")
    ap.add_argument("--strict", action="store_true",
                    help="fail on a symbol found only outside the API set's host")
    ap.add_argument("--index", default=DEFAULT_INDEX)
    ap.add_argument("--local-dll", action="append", default=[], metavar="DIR_OR_DLL",
                    help="a DLL shipped inside the package (or a folder of them): "
                         "imports from it are checked against its own exports")
    ap.add_argument("images", nargs="+")
    args = ap.parse_args(argv[1:])

    if not os.path.exists(args.index):
        print("check_imports: no index at %s" % args.index)
        return 2
    by_dll, by_symbol = load_index(args.index)
    tool, kind = find_dumpbin(), "dumpbin"
    if not tool:
        tool, kind = find_readobj(), "readobj"
    if not tool:
        print("check_imports: neither dumpbin (Visual Studio) nor llvm-readobj found")
        return 2

    try:
        local_paths = local_dlls(args.local_dll)
    except FileNotFoundError as e:
        print("check_imports: no such --local-dll: %s" % e)
        return 2

    failed = False
    for image in args.images:
        try:
            imports = (imports_dumpbin if kind == "dumpbin" else imports_readobj)(tool, image)
        except subprocess.CalledProcessError as e:
            print("check_imports: %s failed on %s: %s" % (os.path.basename(tool), image,
                                                          (e.stdout or e.stderr or "").strip()))
            return 2
        fw = framework_exports(tool, kind, args.arch) if any(
            d.lower() in FRAMEWORK_DLLS for d, _, _ in imports) else {}
        local = {}
        for d, _, _ in imports:
            path = local_paths.get(d.lower())
            if path and d.lower() not in local:
                local[d.lower()] = (path, local_exports(tool, kind, path))
        errors, notes = check(image, imports, by_dll, by_symbol, fw, args.arch, args.strict, local)
        dlls = sorted({d for d, _, _ in imports}, key=str.lower)
        print("%s: %d imports from %d DLLs" % (os.path.basename(image), len(imports), len(dlls)))
        for n in notes:
            print("  note:  " + n)
        for e in errors:
            print("  ERROR: " + e)
        if errors:
            failed = True
        else:
            print("  all imports resolve on the phone")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
