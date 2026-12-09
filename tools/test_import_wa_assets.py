"""Tests for import-wa-assets.py: WhatsApp's PNGs from its XAPs into Sup/Assets/Wa.

    python -I -m unittest tools/test_import_wa_assets.py -v
"""

import contextlib
import importlib.util
import io
import os
import shutil
import tempfile
import unittest
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "import-wa-assets.py")


def load():
    spec = importlib.util.spec_from_file_location("import_wa_assets", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class ImportWaAssets(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.out = os.path.join(self.dir, "out")
        self.xap216 = self.zip("216.xap", {
            "Images/assets/hd/dark/inline-check.png": b"hd-check",
            "Images/assets/wvga/dark/inline-check.png": b"wvga-check",
            "Images/assets/hd/dark/title-msg.png": b"hd-title",
            "Images/search.png": b"search",
            "Sounds/incoming.wav": b"RIFF-ring",
            "emoji_picker_model.json": b"[]",
        })
        self.xap218 = self.zip("218.xap", {
            "Images/assets/dark/inline-pin.png": b"pin",
        })

    def tearDown(self):
        shutil.rmtree(self.dir)

    def zip(self, name, files):
        path = os.path.join(self.dir, name)
        with zipfile.ZipFile(path, "w") as z:
            for member, data in files.items():
                z.writestr(member, data)
        return path

    def run_list(self, lines, items=False):
        listing = os.path.join(self.dir, "list.txt")
        with open(listing, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        argv = ["--xap216", self.xap216, "--xap218", self.xap218, "--list", listing, "--out", self.out]
        if items:
            argv.append("--items")
        stdout, stderr = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = load().run(argv)
        return code, stdout.getvalue(), stderr.getvalue()

    def files(self):
        return sorted(os.listdir(self.out)) if os.path.isdir(self.out) else []

    def read(self, name):
        with open(os.path.join(self.out, name), "rb") as f:
            return f.read()

    def test_hd_becomes_scale_240_and_wvga_is_left(self):
        code, _, _ = self.run_list(["216:assets/dark/inline-check.png inline-check"])
        self.assertEqual(code, 0)
        self.assertEqual(self.files(), ["inline-check.scale-240.png"])
        self.assertEqual(self.read("inline-check.scale-240.png"), b"hd-check")

    def test_only_wvga_fails(self):
        self.xap216 = self.zip("216.xap", {"Images/assets/wvga/dark/only-wvga.png": b"wvga"})
        code, _, err = self.run_list(["216:assets/dark/only-wvga.png only-wvga"])
        self.assertEqual(code, 1)
        self.assertIn("assets/dark/only-wvga.png", err)
        self.assertEqual(self.files(), [])

    def test_root_image_is_unqualified(self):
        code, _, _ = self.run_list(["216:search.png search"])
        self.assertEqual(code, 0)
        self.assertEqual(self.files(), ["search.png"])
        self.assertEqual(self.read("search.png"), b"search")

    def test_218_source(self):
        code, _, _ = self.run_list(["218:assets/dark/inline-pin.png inline-pin"])
        self.assertEqual(code, 0)
        self.assertEqual(self.files(), ["inline-pin.png"])
        self.assertEqual(self.read("inline-pin.png"), b"pin")

    def test_missing_source_fails(self):
        code, _, err = self.run_list(["216:search.png search", "216:assets/dark/nothing.png nothing"])
        self.assertEqual(code, 1)
        self.assertIn("line 2", err)
        self.assertIn("assets/dark/nothing.png", err)
        self.assertEqual(self.files(), [])

    def test_comments_and_blank_lines_ignored(self):
        code, _, _ = self.run_list(["# WhatsApp's pictures", "", "216:search.png search"])
        self.assertEqual(code, 0)
        self.assertEqual(self.files(), ["search.png"])

    def test_wav_copied_verbatim(self):
        code, _, _ = self.run_list(["216:Sounds/incoming.wav incoming"])
        self.assertEqual(code, 0)
        self.assertEqual(self.files(), ["incoming.wav"])
        self.assertEqual(self.read("incoming.wav"), b"RIFF-ring")

    def test_json_copied_verbatim_as_content(self):
        code, out, _ = self.run_list(["216:emoji_picker_model.json emoji_picker_model"], items=True)
        self.assertEqual(code, 0)
        self.assertEqual(self.read("emoji_picker_model.json"), b"[]")
        self.assertIn('<None Include="Assets\Wa\emoji_picker_model.json"><DeploymentContent>true</DeploymentContent></None>',
                      out.splitlines())

    def test_wav_item_is_deployed_none(self):
        code, out, _ = self.run_list(["216:Sounds/incoming.wav incoming"], items=True)
        self.assertEqual(code, 0)
        self.assertEqual(out.splitlines(), [
            '<None Include="Assets\Wa\incoming.wav"><DeploymentContent>true</DeploymentContent></None>'])

    def test_items_lists_every_file(self):
        code, out, _ = self.run_list(["216:search.png search", "216:assets/dark/inline-check.png inline-check"],
                                     items=True)
        self.assertEqual(code, 0)
        self.assertEqual(out.splitlines(), [
            '<Image Include="Assets\\Wa\\inline-check.scale-240.png" />',
            '<Image Include="Assets\\Wa\\search.png" />',
        ])


if __name__ == "__main__":
    unittest.main()
