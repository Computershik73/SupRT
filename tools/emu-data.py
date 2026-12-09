"""A signed-in Sup kept off the emulator and put back after a reset.

The emulator forgets everything when it is closed, and signing in again on
each run means linking a device to the phone again. This saves Sup's
LocalFolder (the core's auth.db and sup.db, media, logs) from an emulator
or phone with the SDK's ISETool and restores it on a fresh install.

What ISETool cannot reach is LocalSettings, where the app keeps "signed in"
(setup.done), the language and the style: save also writes
debug-settings.txt ("<language tag> <style>") into the copy, and a Debug
build takes it on its first launch (Sup/Services/Settings.cpp) and deletes it.

    python -I tools/emu-data.py list
    python -I tools/emu-data.py save    [--device 2] [--language en-US] [--style metro]
    python -I tools/emu-data.py restore [--device 2] [--install <.appx or .appxbundle>]

save needs Sup closed (not only suspended): SQLite holds its files open while
the app lives, and ISETool stops at the first locked file. Close it in the
task switcher (hold Back, swipe Sup down) before saving.
restore wants the app installed and freshly so (or after "uninstall"):
--install does both - removes Sup, installs the package (its VCLibs
dependency must already be there, as after any deploy from Visual Studio) and
puts the copy back; then it launches Sup.

The copy is credentials: it lives in %LOCALAPPDATA%\\SupRT\\emu-data (--dir to
change), never in the repository. Do not run two emulators on one copy at
once: WhatsApp drops one of two connections of the same linked device. A
restored copy rolls the Signal sessions back to the moment of saving - save
again now and then, or the contacts' phones must re-send what fails to
decrypt.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

SDK = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                   "Microsoft SDKs", "Windows Phone", "v8.1", "Tools")
ISETOOL = os.path.join(SDK, "IsolatedStorageExplorerTool", "ISETool.exe")
DEPLOY = os.path.join(SDK, "AppDeploy", "AppDeployCmd.exe")
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STYLES = {"zune": 0, "metro": 1}


def product_id():
    """The PhoneProductId of Sup/Package.appxmanifest: ISETool's and AppDeploy's name for Sup."""
    with open(os.path.join(ROOT, "Sup", "Package.appxmanifest"), encoding="utf-8") as f:
        m = re.search(r'PhoneProductId="([0-9a-fA-F-]+)"', f.read())
    if not m:
        sys.exit("no PhoneProductId in Sup/Package.appxmanifest")
    return m.group(1)


def run(args):
    """Runs an SDK tool; (ok, its output). The tools answer in the console's OEM code page
    and say "error" in the system's language, but set no exit code: a line that
    starts with an error word is a failure."""
    p = subprocess.run(args, capture_output=True)
    out = p.stdout.decode("cp866", "replace") + p.stderr.decode("cp866", "replace")
    failed = p.returncode != 0 or re.search(r"^\s*(Ошибка|Error)\b", out, re.MULTILINE | re.IGNORECASE)
    return not failed, out.strip()


def must(args, what):
    ok, out = run(args)
    if not ok:
        sys.exit("%s failed:\n%s" % (what, out))
    return out


def save(a):
    target = a.dir
    work = tempfile.mkdtemp(prefix="emu-data-")
    try:
        ok, out = run([ISETOOL, "ts", "deviceindex:%d" % a.device, product_id(), work])
        if not ok:
            sys.exit("ISETool could not copy Sup's LocalFolder:\n%s\n\n"
                     "Is Sup closed (task switcher: hold Back, swipe it down), not only suspended?" % out)
        store = os.path.join(work, "IsolatedStore")
        if not os.path.isfile(os.path.join(store, "sup", "auth.db")):
            sys.exit("the copy has no sup/auth.db: the core never opened on that device")
        with open(os.path.join(store, "debug-settings.txt"), "w", encoding="ascii", newline="") as f:
            f.write("%s %d" % (a.language, STYLES[a.style]))
        if os.path.isdir(target):
            shutil.rmtree(target)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.move(store, target)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("saved to %s" % target)


def restore(a):
    source = a.dir
    if not os.path.isfile(os.path.join(source, "sup", "auth.db")):
        sys.exit("nothing saved in %s (save first)" % source)
    pid = product_id()
    target = "/targetdevice:%d" % a.device
    if a.install:
        run([DEPLOY, "/uninstall", pid, target])  # not installed yet is fine
        package = os.path.abspath(a.install)  # AppDeployCmd takes no relative path
        must([DEPLOY, "/install", package, target], "installing %s" % package)
    must([ISETOOL, "rs", "deviceindex:%d" % a.device, pid, source], "ISETool restore")
    must([DEPLOY, "/launch", pid, target], "launching Sup")
    print("restored from %s and launched" % source)


def main():
    default_dir = os.path.join(os.environ.get("LOCALAPPDATA", tempfile.gettempdir()), "SupRT", "emu-data")
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("list", help="the devices and their indexes")
    for name in ("save", "restore"):
        p = sub.add_parser(name)
        p.add_argument("--device", type=int, default=2, help="index from 'list' (2: Emulator 8.1 WVGA 4 inch)")
        p.add_argument("--dir", default=default_dir)
        if name == "save":
            p.add_argument("--language", default="en-US", help="the app's language after restore")
            p.add_argument("--style", choices=sorted(STYLES), default="metro")
        else:
            p.add_argument("--install", help="package to install fresh before restoring")
    a = parser.parse_args()
    if a.command == "list":
        print(must([DEPLOY, "/EnumerateDevices"], "listing devices"))
    elif a.command == "save":
        save(a)
    else:
        restore(a)


if __name__ == "__main__":
    main()
