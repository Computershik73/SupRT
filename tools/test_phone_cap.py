"""Tests of tools/phone-cap.py's pure parts, on Sup's blobs as a Lumia 930 had
them on 2026-11-09 (before and after ID_CAP_VOIP was given by hand, which
the phone then accepted).

    python -I tools/test_phone_cap.py
"""

import importlib.util
import os
import struct
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("phone_cap", os.path.join(HERE, "phone-cap.py"))
phone_cap = importlib.util.module_from_spec(spec)
spec.loader.exec_module(phone_cap)

VOIP = "010A00000000000F030000000004000002214D415AB3A7C59A0D8978ABA7DF7D4229B0EDD5A0BE66BE242740D818CEF7"

NAMED = [
    "0E345D8126CBEB8C824341D95235BCABB4BCDD2607260D22718D97F50D571AE7",
    "E7AFBAB5D9E8D70CAD0E6D17B7BA847B402BA28DAD0B0D20A020A74B6DA71017",
    "D1145435B9EDD86EC7851038EA394094924063791D0F38F146E63DBB1AA35D6C",
    "D02B2EDDB6CA44576E7AEA77CC6C1F92863780396239286B02521741746099DB",
    "218F4308D793AB7D1B04FFCBCA4D0CA8F7FBB58E509678650D7B9A9D4760EEB4",
    "B5154B1FCE75ACA7A1EFDBF6C8F6AF966FF24D2834E57C7E483AC69696B96D02",
    "1C655B47E27F5B46BF797A339BBB6D59ADDBD80FE54F76C504DB611206700034",
    "C5494F372534CF003E6D92C2B169CA2AD234B743ECCE315C0C10D3169F1CF484",
    "FB33B5D25BB37C57811991DB34E404D84C00A436D7A8251A34627AD9306C2BF5",
    "B9361BD8F676DD9FD0250833A5FDF7AA7610E0B2D442273C2AF0E7F8C860C928",
    "EEE70CA101BC975BE767201A0B131B3467037D0454678DE5D8C2A598928DE67B",
    "2EF45E94A01864DE3387212D6E73AEA885E709AD0F24FB97FE2E84728CB09D14",
    "5D54D1F54F97FABBECD1F376544638965D15546724C6C0488F896F7BF4D38205",
    "910512C2C4188FE7970B329576D3E1729854EC9F0094AE82DD92E73187469570",
    "4CBF1F8B12B0058FA2F5AF370ABA7D2FB0F885DD086B800784AACC28FE82053A",
    "8F28DB79F637361057FC1D910B88C60B0465ECDD939AFB491D6179EF9A101576",
    "DA181B11C92646B4F5DE074A3C17CA5830DD74F5EDED71C585314874C1046FC2",
]
NAMED = ["010A00000000000F0300000000040000" + h for h in NAMED]
# S-1-15-3-1, -2, -3, -12, the microphone's GUID SID, -4, -5, the package SID.
OTHERS = [
    "010200000000000F0300000001000000",
    "010200000000000F0300000002000000",
    "010200000000000F0300000003000000",
    "010200000000000F030000000C000000",
    "010500000000000F03000000BE81EF2EFA33004896701CD474972C3F",
    "010200000000000F0300000004000000",
    "010200000000000F0300000005000000",
    "010800000000000F020000007CAFD30F997A6E6242F9B1694E590E935634A5B888A8CA7D88BCFC36",
]
# SecurityManager's attributes for these vary (1 or 2); only the order matters here.
OTHER_ATTRS = [2, 1, 1, 2, 1, 1, 1, 1]


def security_manager(named):
    body = "".join("01000000" + s for s in named)
    body += "".join(struct.pack("<I", a).hex().upper() + s for a, s in zip(OTHER_ATTRS, OTHERS))
    return bytes.fromhex(struct.pack("<I", len(named) + len(OTHERS)).hex() + body)


def repository(named):
    return bytes.fromhex("".join(s + "04000000" for s in named + OTHERS))


class PhoneCapTest(unittest.TestCase):
    def test_sid_of_a_name(self):
        self.assertEqual(phone_cap.capability_sid("ID_CAP_VOIP").hex().upper(), VOIP)
        self.assertEqual(phone_cap.capability_sid("id_cap_voip").hex().upper(), VOIP)

    def test_security_manager_gets_it_after_the_named_ones(self):
        before = security_manager(NAMED)
        after = phone_cap.add_to_security_manager(before, bytes.fromhex(VOIP))
        self.assertEqual(after, security_manager(NAMED + [VOIP]))
        self.assertEqual(struct.unpack_from("<I", after)[0], 26)

    def test_security_manager_already_has_it(self):
        self.assertIsNone(phone_cap.add_to_security_manager(security_manager(NAMED + [VOIP]), bytes.fromhex(VOIP)))

    def test_repository_gets_it_after_the_named_ones(self):
        blob, count = phone_cap.add_to_repository(repository(NAMED), bytes.fromhex(VOIP))
        self.assertEqual(blob, repository(NAMED + [VOIP]))
        self.assertEqual(count, 26)

    def test_repository_already_has_it(self):
        self.assertIsNone(phone_cap.add_to_repository(repository(NAMED + [VOIP]), bytes.fromhex(VOIP)))

    def test_reg_query_output(self):
        text = ("\r\nHKEY_LOCAL_MACHINE\\Software\\Microsoft\\SecurityManager\\Capabilities\\ID_CAP_VOIP\r\n"
                "    BoundCapabilityRequiringElements    REG_MULTI_SZ    NOKIARCSESVC\\0MICROSOFT.MSFACEBOOK_8WEKYB3D8BBWE\r\n"
                "    CapabilityType    REG_DWORD    0x0\r\n\r\n")
        found = phone_cap.values(text)
        self.assertEqual(found["BoundCapabilityRequiringElements"],
                         ("REG_MULTI_SZ", "NOKIARCSESVC\\0MICROSOFT.MSFACEBOOK_8WEKYB3D8BBWE"))
        self.assertEqual(found["CapabilityType"], ("REG_DWORD", "0x0"))
        self.assertEqual(phone_cap.keys(text, r"\\Capabilities\\id_cap_voip$"),
                         ["HKEY_LOCAL_MACHINE\\Software\\Microsoft\\SecurityManager\\Capabilities\\ID_CAP_VOIP"])


if __name__ == "__main__":
    unittest.main()
