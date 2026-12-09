"""Gives the installed Sup a capability its 8.1 manifest cannot ask for
(ID_CAP_VOIP), on the phone, over telnet to CMD Injector (SYSTEM).

The phone keeps an app's capabilities in three places, and every deploy from
Visual Studio writes them again from the manifest - so this runs again after
each deploy:

  HKLM\\Software\\Microsoft\\SecurityManager\\Applications\\<PRODUCTID>_<hash>
      RequiredCapabilities (names), RequiredCapabilitySIDs (a count, then
      attributes + SID each): the capabilities the token gets at launch.
  HKU\\<DefApps>_Classes\\Local Settings\\...\\AppModel\\Repository\\Packages\\<full name>
      CapabilitySids (SID + attributes each), CapabilityCount: what RPCSS
      expects of the package's COM server (IdentityType 2, ActivateAsPackage).
      Given in the first place and not here, Sup dies in Application::Start
      with CO_E_WRONG_SERVER_IDENTITY (0x80004015) - seen on a Lumia 930.
  HKLM\\Software\\Microsoft\\SecurityManager\\Capabilities\\<CAP>
      BoundCapabilityRequiringElements: who holds it, kept in step as the
      phone keeps it for its own apps.

A capability SID is S-1-15-3-1024-<SHA-256 of the upper-case name in UTF-16>;
it goes after the other ones of that form, as the phone orders them. Each key
is exported to C:\\Data\\Users\\Public\\Documents\\phone-cap-<n>.reg on the
phone before it changes; what already has the capability is left alone.

    python -I tools/phone-cap.py [--cap ID_CAP_VOIP] [--host 192.168.4.61]

Then start Sup (no reboot): the self-test's voip-cap line says whether the
token has it.
"""

import argparse
import hashlib
import os
import re
import socket
import struct
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SM = r"HKEY_LOCAL_MACHINE\Software\Microsoft\SecurityManager"
REPOSITORY = r"_Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\Repository\Packages"
BACKUP = r"C:\Data\Users\Public\Documents\phone-cap-{}.reg"
DONE = "PHONECAP_DONE"


def product_id():
    """The PhoneProductId of Sup/Package.appxmanifest: the phone's name for Sup."""
    with open(os.path.join(ROOT, "Sup", "Package.appxmanifest"), encoding="utf-8") as f:
        m = re.search(r'PhoneProductId="([0-9a-fA-F-]+)"', f.read())
    if not m:
        sys.exit("no PhoneProductId in Sup/Package.appxmanifest")
    return m.group(1)


def capability_sid(name):
    """S-1-15-3-1024-<SHA-256 of the name>, as a binary SID."""
    digest = hashlib.sha256(name.upper().encode("utf-16-le")).digest()
    return bytes([1, 10, 0, 0, 0, 0, 0, 15]) + struct.pack("<II", 3, 1024) + digest


def sid_size(blob, pos):
    return 8 + 4 * blob[pos + 1]


def is_named(sid):
    """A SID made from a capability's name (S-1-15-3-1024-...)."""
    return sid[1] == 10 and sid[2:8] == bytes([0, 0, 0, 0, 0, 15]) and sid[8:16] == struct.pack("<II", 3, 1024)


def add_to_security_manager(blob, sid):
    """RequiredCapabilitySIDs (count, then attributes + SID each) with sid after
    the last named SID; None when it is already there."""
    count, = struct.unpack_from("<I", blob)
    pos, insert, entries = 4, None, []
    for _ in range(count):
        size = sid_size(blob, pos + 4)
        entries.append(blob[pos + 4:pos + 4 + size])
        pos += 4 + size
        if is_named(entries[-1]):
            insert = pos
    if sid in entries:
        return None
    assert pos == len(blob), "RequiredCapabilitySIDs: bytes past its count"
    insert = insert or 4
    return struct.pack("<I", count + 1) + blob[4:insert] + struct.pack("<I", 1) + sid + blob[insert:]


def add_to_repository(blob, sid):
    """CapabilitySids (SID + attributes each) with sid after the last named SID;
    (new blob, count) or None when it is already there."""
    pos, insert, entries = 0, None, []
    while pos < len(blob):
        size = sid_size(blob, pos)
        entries.append(blob[pos:pos + size])
        pos += size + 4
        if is_named(entries[-1]):
            insert = pos
    if sid in entries:
        return None
    assert pos == len(blob), "CapabilitySids: a cut entry"
    insert = insert or 0
    return blob[:insert] + sid + struct.pack("<I", 4) + blob[insert:], len(entries) + 1


def values(text):
    """{name: (type, data)} of a `reg query <key>` output (one key)."""
    found = {}
    for line in text.splitlines():
        m = re.match(r"^\s+(\S+)\s+(REG_\w+)\s+(.*?)\s*$", line)
        if m:
            found[m.group(1)] = (m.group(2), m.group(3))
    return found


def keys(text, pattern):
    """The HKEY_... lines of a `reg query /f` output that match pattern."""
    return [line.strip() for line in text.splitlines()
            if line.startswith("HKEY_") and re.search(pattern, line.strip(), re.IGNORECASE)]


class Telnet:
    """CMD Injector's console: it echoes every line char by char, redrawing it,
    so each command ends with an echo of a marker, and what it printed is what
    lies between the last redraw and the marker's line."""

    def __init__(self, host):
        self.sock = socket.create_connection((host, 23), timeout=15)  # the phone's Wi-Fi dozes: ~0.6 s pings
        self.sock.settimeout(1.0)
        self.buffer = b""
        self.read_until(rb">\s*$", 5)

    def read_until(self, pattern, seconds):
        deadline = time.time() + seconds
        while time.time() < deadline:
            m = re.search(pattern, self.buffer)
            if m:
                got, self.buffer = self.buffer[:m.end()], self.buffer[m.end():]
                return got
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                break
            self.buffer += re.sub(rb"\xff[\xfb-\xfe].|\x1b\[[0-9;]*[A-Za-z]", b"", chunk)
        sys.exit("telnet: no answer in %d s" % seconds)

    def run(self, command):
        line = command + " & echo " + DONE
        self.sock.sendall(line.encode("ascii") + b"\r\n")
        got = self.read_until(rb"(?:^|\n)" + DONE.encode() + rb"\r?\n", 300)
        tail = ("echo " + DONE).encode()
        got = got[got.rfind(tail) + len(tail):]
        return got[:got.rfind(DONE.encode())].decode("ascii", "replace")

    def must(self, command):
        out = self.run(command)
        if "ERROR" in out:
            sys.exit(command + "\n" + out.strip())
        return out


class Backup:
    def __init__(self, telnet):
        self.telnet, self.n = telnet, 0

    def save(self, key):
        self.n += 1
        path = BACKUP.format(self.n)
        self.telnet.must('reg export "%s" %s /y' % (key, path))
        print("  backup", path)


def grant(telnet, cap, pid):
    sid = capability_sid(cap)
    backup = Backup(telnet)

    found = keys(telnet.must(r"reg query %s\Applications /f %s /k" % (SM, pid)), r"\\Applications\\" + pid + "_")
    if len(found) != 1:
        sys.exit("Sup is not installed (SecurityManager: %s)" % (found or "nothing"))
    app = found[0]
    holder = app.rsplit("\\", 1)[1]
    have = values(telnet.must('reg query "%s"' % app))
    names = have["RequiredCapabilities"][1].split("\\0")
    sids = add_to_security_manager(bytes.fromhex(have["RequiredCapabilitySIDs"][1]), sid)
    if cap in names and sids is None:
        print("SecurityManager: has", cap)
    else:
        backup.save(app)
        if cap not in names:
            telnet.must('reg add "%s" /v RequiredCapabilities /t REG_MULTI_SZ /d %s /f' % (app, "\\0".join(names + [cap])))
        if sids is not None:
            telnet.must('reg add "%s" /v RequiredCapabilitySIDs /t REG_BINARY /d %s /f' % (app, sids.hex().upper()))
        print("SecurityManager: given", cap)

    found = keys(telnet.must("reg query HKU /f %s /s /k" % pid), re.escape(REPOSITORY) + r"\\" + pid + "_")
    if len(found) != 1:
        sys.exit("no package in the AppModel repository: %s" % (found or "nothing"))
    package = found[0]
    have = values(telnet.must('reg query "%s"' % package))
    added = add_to_repository(bytes.fromhex(have["CapabilitySids"][1]), sid)
    if added is None:
        print("repository: has", cap)
    else:
        backup.save(package)
        telnet.must('reg add "%s" /v CapabilitySids /t REG_BINARY /d %s /f' % (package, added[0].hex().upper()))
        telnet.must('reg add "%s" /v CapabilityCount /t REG_DWORD /d %d /f' % (package, added[1]))
        print("repository: given", cap)

    bound = r"%s\Capabilities\%s" % (SM, cap)
    have = values(telnet.must('reg query "%s" /v BoundCapabilityRequiringElements' % bound))
    holders = [h for h in have["BoundCapabilityRequiringElements"][1].split("\\0") if h]
    if holder.upper() in (h.upper() for h in holders):
        print("holders: has Sup")
    else:
        backup.save(bound)
        telnet.must('reg add "%s" /v BoundCapabilityRequiringElements /t REG_MULTI_SZ /d %s /f'
                    % (bound, "\\0".join(holders + [holder])))
        print("holders: Sup added")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--cap", default="ID_CAP_VOIP")
    parser.add_argument("--host", default="192.168.4.61")
    args = parser.parse_args()
    grant(Telnet(args.host), args.cap.upper(), product_id().upper())


if __name__ == "__main__":
    main()
