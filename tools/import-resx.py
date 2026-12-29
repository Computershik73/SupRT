"""Brings WhatsApp's interface strings into a .resw (spec §9).

    python -I tools/import-resx.py <AppResources.resx> <Strings/en-US/Resources.resw>
    python -I tools/import-resx.py <xap>/ru/WhatsAppCommon.resources.dll <Strings/ru-RU/Resources.resw>

Every string of WhatsApp's AppResources.resx (WhatsApp 2.18.370 for WP,
..\\WhatsAppDecompilated\\WhatsAppCommon\\WhatsAppCommon\\Loc) replaces the
.resw's strings, names and values unchanged; Sup's own keys - "Sup" and an
uppercase letter (SupSetupNext; WhatsApp's SupportIssueHeader is not one) -
are kept as they were. The .resw keeps its header (schema, resheaders).
WhatsApp's keys come sorted, then Sup's; UTF-8 with a BOM and CRLF, as Visual
Studio writes it, so a second run changes nothing.

A translation comes from the XAP of WhatsApp 2.18.370 itself: its satellite
assembly <lang>/WhatsAppCommon.resources.dll carries the language's strings as
a .resources stream (System.Resources.ResourceWriter, version 1 or 2), read
here without .NET. A key its translators left out is not written: the PRI then
falls back to en-US, as .NET fell back to the neutral strings.

cs-CZ is from WhatsApp 2.17.52's XAP, not 2.18's: what 2.17 lacks and Sup uses
(DeleteForEveryoneButton, PinTitle...) was translated by hand, and a second
import of 2.17 would drop it.
"""

import re
import struct
import sys
import xml.etree.ElementTree as ET
from xml.sax.saxutils import escape

OWN = re.compile(r"^Sup[A-Z]")


def strings(path):
    """name -> value of the plain string entries (no type: not an image, colour...)."""
    out = {}
    for d in ET.parse(path).getroot().findall("data"):
        if d.get("type") is not None or d.get("mimetype") is not None:
            continue
        v = d.find("value")
        out[d.get("name")] = v.text or "" if v is not None else ""
    return out


def seven_bit(data, pos):
    """A 7-bit encoded int (BinaryReader.Read7BitEncodedInt) -> (value, next pos)."""
    value = shift = 0
    while True:
        b = data[pos]
        pos += 1
        value |= (b & 0x7F) << shift
        shift += 7
        if b < 0x80:
            return value, pos


def prefixed(data, pos, encoding="utf-8"):
    n, pos = seven_bit(data, pos)
    return data[pos:pos + n].decode(encoding), pos + n


def satellite_strings(path):
    """name -> value of the string resources in an assembly's .resources stream."""
    with open(path, "rb") as f:
        blob = f.read()
    base = blob.find(struct.pack("<I", 0xBEEFCACE))
    if base < 0:
        raise SystemExit("%s: no .resources stream" % path)
    data = blob[base:]
    _, _, skip = struct.unpack_from("<iii", data, 0)
    pos = 12 + skip
    version, count, ntypes = struct.unpack_from("<iii", data, pos)
    pos += 12
    types = []
    for _ in range(ntypes):
        t, pos = prefixed(data, pos)
        types.append(t)
    pos += -pos % 8                      # "PAD" up to 8 bytes
    pos += 4 * count                     # name hashes
    positions = struct.unpack_from("<%di" % count, data, pos)
    pos += 4 * count
    data_section = struct.unpack_from("<i", data, pos)[0]
    names_section = pos + 4
    out = {}
    for p in positions:
        name, q = prefixed(data, names_section + p, "utf-16-le")
        offset = struct.unpack_from("<i", data, q)[0]
        code, q = seven_bit(data, data_section + offset)
        if version == 1:
            is_string = code < len(types) and types[code].startswith("System.String")
        else:
            is_string = code == 1        # ResourceTypeCode.String
        if is_string:
            out[name], _ = prefixed(data, q)
    return out


def header(text):
    """The .resw up to its last </resheader> line (or <root> when it has none)."""
    end = text.rfind("</resheader>")
    if end < 0:
        end = text.find("<root>")
    return text[: text.find("\n", end) + 1]


def entry(name, value):
    return '  <data name="%s" xml:space="preserve">\n    <value>%s</value>\n  </data>\n' % (name, escape(value))


def main():
    resx, resw = sys.argv[1], sys.argv[2]
    source = satellite_strings(resx) if resx.lower().endswith(".dll") else strings(resx)
    whatsapp = {k: v for k, v in source.items() if not OWN.match(k)}
    own = {k: v for k, v in strings(resw).items() if OWN.match(k)}
    with open(resw, encoding="utf-8-sig") as f:
        text = f.read().replace("\r\n", "\n")
    out = header(text)
    out += "".join(entry(k, whatsapp[k]) for k in sorted(whatsapp))
    out += "".join(entry(k, own[k]) for k in sorted(own))
    out += "</root>\n"
    with open(resw, "w", encoding="utf-8-sig", newline="\r\n") as f:
        f.write(out)


if __name__ == "__main__":
    main()
