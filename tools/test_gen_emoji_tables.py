"""Tests for gen-emoji-tables.py: Unicode's emoji-data.txt into Sup/Data/emojitables.inc.

    python -I tools/test_gen_emoji_tables.py
"""

import importlib.util
import os
import re
import shutil
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "gen-emoji-tables.py")

DATA = """# emoji-data.txt
# Used with Emoji Version 15.0 and subsequent minor revisions (if any)

00A9          ; Emoji                # E0.6   [1] (copyright)
1F600..1F602  ; Emoji_Presentation   # E1.0   [3] grinning
1F603         ; Emoji_Presentation   # E0.6   [1] smiley
231A..231B    ; Emoji_Presentation   # E0.6   [2] watch..hourglass
00A9          ; Extended_Pictographic# E0.6   [1] (copyright)
2640          ; Extended_Pictographic# E4.0   [1] female sign
2642          ; Extended_Pictographic# E4.0   [1] male sign
1F3FB..1F3FF  ; Emoji_Modifier       # E1.0   [5] skin tones
"""


def load():
    spec = importlib.util.spec_from_file_location("gen_emoji_tables", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class GenEmojiTables(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.data = os.path.join(self.dir, "emoji-data.txt")
        self.out = os.path.join(self.dir, "emojitables.inc")
        with open(self.data, "w", encoding="utf-8") as f:
            f.write(DATA)

    def tearDown(self):
        shutil.rmtree(self.dir)

    def generate(self):
        self.assertEqual(load().run(["--emoji-data", self.data, "--out", self.out]), 0)
        with open(self.out, encoding="utf-8") as f:
            return f.read()

    def table(self, text, name):
        start = text.index("const EmojiRange %s[] = {" % name)
        body = text[start:text.index("};", start)]
        return [(int(a, 16), int(b, 16)) for a, b in re.findall(r"\{(0x[0-9A-F]+), (0x[0-9A-F]+)\}", body)]

    def test_ranges_merge(self):
        text = self.generate()
        self.assertEqual(self.table(text, "kEmojiPresentation"), [(0x231A, 0x231B), (0x1F600, 0x1F603)])

    def test_each_property_its_table(self):
        text = self.generate()
        self.assertEqual(self.table(text, "kPictographic"), [(0xA9, 0xA9), (0x2640, 0x2640), (0x2642, 0x2642)])
        self.assertEqual(self.table(text, "kModifier"), [(0x1F3FB, 0x1F3FF)])

    def test_names_the_version(self):
        self.assertIn("Emoji Version 15.0", self.generate())


if __name__ == "__main__":
    unittest.main()
