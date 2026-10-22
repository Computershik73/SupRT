"""Brings WhatsApp's interface strings into a .resw (spec §9).

    python -I tools/import-resx.py <AppResources.resx> <Strings/en-US/Resources.resw>

Every string of WhatsApp's AppResources.resx (WhatsApp 2.18.370 for WP,
..\\WhatsAppDecompilated\\WhatsAppCommon\\WhatsAppCommon\\Loc) replaces the
.resw's strings, names and values unchanged; Sup's own keys - "Sup" and an
uppercase letter (SupSetupNext; WhatsApp's SupportIssueHeader is not one) -
are kept as they were. The .resw keeps its header (schema, resheaders).
WhatsApp's keys come sorted, then Sup's; UTF-8 with a BOM and CRLF, as Visual
Studio writes it, so a second run changes nothing.
"""

import re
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
    whatsapp = {k: v for k, v in strings(resx).items() if not OWN.match(k)}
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
