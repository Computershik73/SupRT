"""Tests for check_imports.resolve: how one import of an image is judged.

    python -I tools/test_check_imports.py
"""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_imports import resolve  # noqa: E402

BY_DLL = {"kernelbase.dll": {"AcquireSRWLockExclusive", "GetTokenInformation"},
          "combase.dll": {"RoInitialize"}}
LOCAL = {"supcore.dll": {"sup_core_abi"}}
FRAMEWORK = {"vccorlib120d_app.dll": {"?GetCmdArguments@Details@Platform@@YAPAPA_WPAH@Z"}}


def ok(dll, name):
    return resolve(dll, name, BY_DLL, LOCAL, FRAMEWORK)[0]


class Resolve(unittest.TestCase):
    def test_api_set_core(self):
        self.assertTrue(ok("api-ms-win-core-synch-l1-2-0.dll", "AcquireSRWLockExclusive"))

    def test_api_set_winrt(self):
        self.assertTrue(ok("api-ms-win-core-winrt-l1-1-0.dll", "RoInitialize"))

    def test_api_set_missing(self):
        self.assertFalse(ok("api-ms-win-core-synch-l1-2-0.dll", "NoSuchFunction"))

    def test_local(self):
        self.assertTrue(ok("SupCore.dll", "sup_core_abi"))

    def test_local_missing(self):
        self.assertFalse(ok("SupCore.dll", "sup_core_gone"))

    def test_framework(self):
        self.assertTrue(ok("vccorlib120d_app.DLL", "?GetCmdArguments@Details@Platform@@YAPAPA_WPAH@Z"))

    def test_plain(self):
        self.assertTrue(ok("KERNELBASE.dll", "GetTokenInformation"))

    def test_unknown_dll(self):
        self.assertFalse(ok("KERNEL32.dll", "Sleep"))

    def test_ordinal_from_unknown_dll(self):
        self.assertFalse(ok("FOO.dll", ""))

    def test_ordinal_from_known_dll(self):
        self.assertTrue(ok("KERNELBASE.dll", ""))


if __name__ == "__main__":
    unittest.main()
