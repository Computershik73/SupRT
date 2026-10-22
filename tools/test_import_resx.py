"""Tests for import-resx.py: WhatsApp's AppResources.resx into a .resw.

    python -I tools/test_import_resx.py
"""

import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "import-resx.py")

RESX = """<?xml version="1.0" encoding="utf-8"?>
<root>
  <!--
    <data name="Color1" type="System.Drawing.Color, System.Drawing">Blue</data>
  -->
  <resheader name="resmimetype"><value>text/microsoft-resx</value></resheader>
  <data name="Zebra" xml:space="preserve"><value>Z &amp; z</value></data>
  <data name="NContactsPlural" xml:space="preserve"><value>|{0} contact|{0} contacts</value></data>
  <data name="SupportIssueHeader" xml:space="preserve"><value>Support</value></data>
  <data name="Icon1" type="System.Drawing.Icon, System.Drawing"><value>AAAA</value></data>
</root>
"""

RESW = """﻿<?xml version="1.0" encoding="utf-8"?>\r
<root>\r
  <resheader name="resmimetype">\r
    <value>text/microsoft-resx</value>\r
  </resheader>\r
  <data name="Old" xml:space="preserve">\r
    <value>gone</value>\r
  </data>\r
  <data name="SupX" xml:space="preserve">\r
    <value>mine</value>\r
  </data>\r
</root>\r
"""


class ImportResx(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.resx = os.path.join(self.dir, "AppResources.resx")
        self.resw = os.path.join(self.dir, "Resources.resw")
        with open(self.resx, "w", encoding="utf-8") as f:
            f.write(RESX)
        with open(self.resw, "w", encoding="utf-8", newline="") as f:
            f.write(RESW)

    def tearDown(self):
        shutil.rmtree(self.dir)

    def run_script(self):
        subprocess.run([sys.executable, "-I", SCRIPT, self.resx, self.resw], check=True)
        with open(self.resw, "rb") as f:
            return f.read()

    def test_imports_strings_keeps_own(self):
        out = self.run_script()
        self.assertTrue(out.startswith(b"\xef\xbb\xbf"))
        text = out.decode("utf-8-sig")
        self.assertIn('<data name="Zebra" xml:space="preserve">\r\n    <value>Z &amp; z</value>', text)
        self.assertIn("<value>|{0} contact|{0} contacts</value>", text)
        self.assertIn('<data name="SupportIssueHeader"', text)   # WhatsApp's, not ours
        self.assertIn('<data name="SupX" xml:space="preserve">\r\n    <value>mine</value>', text)
        self.assertNotIn('name="Old"', text)       # not WhatsApp's, not ours: replaced
        self.assertNotIn("Color1", text)           # commented sample
        self.assertNotIn("Icon1", text)            # typed, not a string
        self.assertIn('<resheader name="resmimetype">', text)
        # WhatsApp's keys sorted, then ours.
        self.assertLess(text.index("NContactsPlural"), text.index("SupportIssueHeader"))
        self.assertLess(text.index("Zebra"), text.index("SupX"))
        self.assertNotIn("\n", text.replace("\r\n", ""))

    def test_second_run_changes_nothing(self):
        first = self.run_script()
        self.assertEqual(self.run_script(), first)

    def test_satellite_assembly(self):
        # A translation: WhatsApp's <lang>/WhatsAppCommon.resources.dll from the
        # XAP - a .resources stream inside an assembly. Both stream versions.
        for version in (1, 2):
            dll = os.path.join(self.dir, "WhatsAppCommon.resources.dll")
            strings = [("Zebra", "Зебра & з"), ("NContactsPlural", "|{0} контакт|{0} контакта|{0} контактов")]
            with open(dll, "wb") as f:
                f.write(b"MZ\x90\x00 some PE bytes " + struct.pack("<i", 0) + resources(strings, version) + b"\x00tail")
            subprocess.run([sys.executable, "-I", SCRIPT, dll, self.resw], check=True)
            with open(self.resw, "rb") as f:
                text = f.read().decode("utf-8-sig")
            self.assertIn('<data name="Zebra" xml:space="preserve">\r\n    <value>Зебра &amp; з</value>', text)
            self.assertIn("<value>|{0} контакт|{0} контакта|{0} контактов</value>", text)
            self.assertIn('<data name="SupX"', text)
            self.assertNotIn('name="Old"', text)


def seven_bit(n):
    out = b""
    while n >= 0x80:
        out += bytes([(n & 0x7F) | 0x80])
        n >>= 7
    return out + bytes([n])


def resources(strings, version):
    """A .resources stream as System.Resources.ResourceWriter writes it."""
    def lp(s, enc="utf-8"):
        b = s.encode(enc)
        return seven_bit(len(b)) + b
    reader = lp("System.Resources.ResourceReader, mscorlib") + lp("System.Resources.RuntimeResourceSet")
    out = struct.pack("<iii", -1091581234, 1, len(reader)) + reader  # 0xBEEFCACE
    types = [] if version == 2 else ["System.String, mscorlib"]
    out += struct.pack("<iii", version, len(strings), len(types)) + b"".join(lp(t) for t in types)
    while len(out) % 8:
        out += b"PAD"[len(out) % 3:len(out) % 3 + 1]
    data = b""
    names = b""
    positions = []
    for name, value in strings:
        positions.append(len(names))
        names += lp(name, "utf-16-le") + struct.pack("<i", len(data))
        data += seven_bit(1 if version == 2 else 0) + lp(value)  # String: type code 1 / type index 0
    header_len = len(out) + 8 * len(strings) + 4
    out += b"".join(struct.pack("<i", 0) for _ in strings)  # hashes: unused by the reader here
    out += b"".join(struct.pack("<i", p) for p in positions)
    out += struct.pack("<i", header_len + len(names))
    return out + names + data


if __name__ == "__main__":
    unittest.main()
