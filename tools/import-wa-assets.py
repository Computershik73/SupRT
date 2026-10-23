"""WhatsApp's pictures from its XAPs into Sup/Assets/Wa (spec UI §3.3).

WhatsApp chose a picture itself (AssetStore.LoadAsset): Images/assets/hd/ or
Images/assets/wvga/ by the screen, dark/light/notheme by the theme. WinRT's
resource system (MRT) does the first by the file's name: hd becomes
<name>.scale-240.png and wvga <name>.scale-100.png, and the phone takes the
one of its scale or the nearest larger. The theme is always dark here, so the
list names which of dark/notheme to take. Pictures at the root of Images/
come in one size and stay unqualified. A few of Sup's features exist only in
WhatsApp 2.18 (spec UI §7); those come from its XAP, whose Images/assets/
has no resolution folders.

The list (tools/wa-assets.txt) has one "<source> <name>" per line:
  216:assets/<theme>/<file>   - Images/assets/{wvga,hd}/<theme>/<file> of 2.16
  216:<file>                  - Images/<file> of 2.16
  218:<path>                  - Images/<path> of 2.18
A source found in neither size is an error, and then nothing is written.

    python -I tools/import-wa-assets.py --xap216 whatsapp.xap --xap218 WhatsApp_v2_18_370_0.xap \
        --list tools/wa-assets.txt --out Sup/Assets/Wa [--items]

--items prints the .vcxproj lines for what was written.
"""

import argparse
import os
import sys
import zipfile


def plan(line, xaps):
    """(source, name) -> [(xap member, output file)] or None when nothing exists."""
    source, name = line
    version, _, path = source.partition(":")
    names = set(xaps[version].namelist())
    if version == "216" and path.startswith("assets/"):
        rest = path[len("assets/"):]
        found = []
        for folder, scale in (("wvga", "100"), ("hd", "240")):
            member = "Images/assets/%s/%s" % (folder, rest)
            if member in names:
                found.append((member, "%s.scale-%s.png" % (name, scale)))
        return found or None
    member = "Images/" + path
    return [(member, name + ".png")] if member in names else None


def run(argv):
    parser = argparse.ArgumentParser(description="WhatsApp's PNGs into Sup/Assets/Wa")
    parser.add_argument("--xap216", required=True)
    parser.add_argument("--xap218", required=True)
    parser.add_argument("--list", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--items", action="store_true")
    args = parser.parse_args(argv)

    with zipfile.ZipFile(args.xap216) as x216, zipfile.ZipFile(args.xap218) as x218:
        xaps = {"216": x216, "218": x218}
        jobs = []
        with open(args.list, encoding="utf-8") as f:
            for number, text in enumerate(f, 1):
                text = text.strip()
                if not text or text.startswith("#"):
                    continue
                fields = text.split()
                if len(fields) != 2 or fields[0][:4] not in ("216:", "218:"):
                    print("%s: line %d: expected '<216:|218:path> <name>': %s" % (args.list, number, text),
                          file=sys.stderr)
                    return 1
                found = plan(fields, xaps)
                if found is None:
                    print("%s: line %d: not in the XAP: %s" % (args.list, number, fields[0]), file=sys.stderr)
                    return 1
                jobs.extend((xaps[fields[0][:3]], member, out) for member, out in found)

        os.makedirs(args.out, exist_ok=True)
        for xap, member, out in jobs:
            with open(os.path.join(args.out, out), "wb") as f:
                f.write(xap.read(member))

    if args.items:
        for out in sorted(out for _, _, out in jobs):
            print('<Image Include="Assets\\Wa\\%s" />' % out)
    return 0


if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))
