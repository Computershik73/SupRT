// supd's toast text (SupDaemon/toastinfo): what goes into the phone's toast -
// the app it shows under, the XML, the tag that keeps one toast per chat. The
// WinRT calls themselves are the device's (SupDaemon/toaster.cpp).
#include "gtest/gtest.h"
#include "toastinfo.h"
#include "toasttag.h"

using namespace sup::supd;

// supd is started with the app's LocalState\sup: the package family name is in
// that path, and a toast shows under <PFN>!App.
TEST(Toast, AumidFromTheDataFolder)
{
    EXPECT_EQ(L"f46a7bbe-a0f4_4sh3ptjsry6b2!App",
              aumidFromDataDir(L"C:\\Data\\Users\\DefApps\\APPDATA\\Local\\Packages\\f46a7bbe-a0f4_4sh3ptjsry6b2\\LocalState\\sup"));
    EXPECT_EQ(L"x_y!App", aumidFromDataDir(L"C:\\Data\\Users\\DefApps\\AppData\\Local\\packages\\x_y\\LocalState\\sup"));
    EXPECT_EQ(L"", aumidFromDataDir(L"C:\\temp\\sup"));        // no package: no toasts
    EXPECT_EQ(L"", aumidFromDataDir(L"C:\\Packages\\"));
}

// WP8.1 takes a tag of at most 16 characters; a JID is longer. The app
// removes by the same tag (Shared/toasttag.h), so its value is pinned too.
TEST(Toast, TagIsShortAndStable)
{
    const std::wstring a = sup::toast::tagFor("79001234567@s.whatsapp.net");
    EXPECT_EQ(16u, a.size());
    EXPECT_EQ(L"6651e5a2365991d1", sup::toast::tagFor("79935301254@s.whatsapp.net"));  // seen on the phone
    EXPECT_EQ(a, sup::toast::tagFor("79001234567@s.whatsapp.net"));
    EXPECT_NE(a, sup::toast::tagFor("79001234568@s.whatsapp.net"));
}

// Names and texts come from the network: escaped, never markup.
TEST(Toast, XmlEscapesWhatTheNetworkSends)
{
    const std::wstring x = toastXml("A<b>&\"c'", "1 < 2 & \"3\"", "j@s.whatsapp.net");
    EXPECT_NE(std::wstring::npos, x.find(L"template=\"ToastText02\""));
    EXPECT_NE(std::wstring::npos, x.find(L"launch=\"j@s.whatsapp.net\""));
    EXPECT_NE(std::wstring::npos, x.find(L">A&lt;b&gt;&amp;&quot;c&apos;<"));
    EXPECT_NE(std::wstring::npos, x.find(L">1 &lt; 2 &amp; &quot;3&quot;<"));
    EXPECT_EQ(std::wstring::npos, x.find(L"<b>"));
}

TEST(Toast, XmlKeepsUnicode)
{
    const std::wstring x = toastXml("\xd0\x90\xd0\xbd\xd1\x8f", "\xf0\x9f\x91\x8d", "j");  // "Аня", thumbs up
    EXPECT_NE(std::wstring::npos, x.find(L"\u0410\u043d\u044f"));
    EXPECT_NE(std::wstring::npos, x.find(L"\xd83d\xdc4d"));
}
