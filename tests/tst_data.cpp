// Sup/Data on the host: the app's plain C++11 (no WinRT), built here with
// -std=c++11 so nothing newer than MSVC 2013 slips in (tests/CMakeLists.txt,
// app_test). The setup wizard's decisions (spec §8.3) live here so they are
// tested apart from XAML.

#include <stdint.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <set>
#include <vector>

#include <gtest/gtest.h>

#include "Data/callpalette.h"
#include "Data/chatlistmerge.h"
#include "Data/chattime.h"
#include "Data/languages.h"
#include "Data/mainstatus.h"
#include "Data/noisemath.h"
#include "Data/phonematch.h"
#include "Data/vcard.h"
#include "Data/tilemath.h"
#include "Data/tilequeue.h"
#include "Data/phoneformat.h"
#include "Data/plurals.h"
#include "Data/preview.h"
#include "Data/qr.h"
#include "Data/reloadgate.h"
#include "Data/rows.h"
#include "Data/selfwindow.h"
#include "Data/daypicker.h"
#include "Data/setupflow.h"
#include "Data/tileid.h"
#include "Data/typing.h"
#include "wire/protocol.h"

using namespace sup::data;
namespace wire = sup::wire;

namespace {

wire::State state(wire::Conn conn, const std::string &qr = std::string(), const std::string &code = std::string(),
                  const std::string &error = std::string())
{
    wire::State s;
    s.conn = conn;
    s.qr = qr;
    s.pairingCode = code;
    s.error = error;
    return s;
}

wire::Reply reply(wire::ErrorCode code, const std::string &error)
{
    wire::Reply r;
    r.code = code;
    r.error = error;
    return r;
}

std::string key(const LoginView &v)
{
    return v.statusKey ? v.statusKey : "";
}

} // namespace

TEST(Languages, DefaultFromSystemTag)
{
    EXPECT_EQ(defaultLanguage("ru-RU"), "ru-RU");
    EXPECT_EQ(defaultLanguage("de-AT"), "de-DE");
    EXPECT_EQ(defaultLanguage("es-419"), "es-ES");
    EXPECT_EQ(defaultLanguage("tr"), "tr-TR");
    EXPECT_EQ(defaultLanguage("cs"), "cs-CZ");
    EXPECT_EQ(defaultLanguage("EN-gb"), "en-US");
    EXPECT_EQ(defaultLanguage("fr-FR"), "en-US");
    EXPECT_EQ(defaultLanguage(""), "en-US");
    EXPECT_EQ(languageIndex("es-ES"), 3);
    EXPECT_EQ(languageIndex("fr-FR"), -1);
    EXPECT_EQ(std::string(kLanguages[0].tag), "ru-RU");
    EXPECT_EQ(std::string(kLanguages[0].nativeName), "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9");  // Русский
}

TEST(SetupFlow, FirstStepAndBack)
{
    EXPECT_EQ(int(firstStep(false)), int(SetupStep::Language));
    EXPECT_EQ(int(firstStep(true)), int(SetupStep::Signin));
    EXPECT_EQ(backTarget(SetupStep::Language, false), -1);
    EXPECT_EQ(backTarget(SetupStep::Notifications, false), 0);
    EXPECT_EQ(backTarget(SetupStep::BackgroundInstall, false), 1);
    EXPECT_EQ(backTarget(SetupStep::Signin, false), 1);
    EXPECT_EQ(backTarget(SetupStep::Qr, false), 3);
    EXPECT_EQ(backTarget(SetupStep::Phone, false), 3);
    EXPECT_EQ(backTarget(SetupStep::Qr, true), -1);
}

TEST(SetupFlow, NextSteps)
{
    typedef std::vector<SetupStep> Steps;
    EXPECT_EQ(nextSteps(SetupStep::Language), (Steps{SetupStep::Notifications, SetupStep::Signin}));
    EXPECT_EQ(nextSteps(SetupStep::Notifications), (Steps{SetupStep::Signin}));
    EXPECT_EQ(nextSteps(SetupStep::BackgroundInstall), (Steps{SetupStep::Signin}));
    EXPECT_TRUE(nextSteps(SetupStep::Signin).empty());
    EXPECT_TRUE(nextSteps(SetupStep::Qr).empty());
    EXPECT_TRUE(nextSteps(SetupStep::Phone).empty());
}

TEST(SetupFlow, ConnectingThenQr)
{
    LoginFlow f;
    f.onLoginSent();
    f.onState(state(wire::Conn::Connecting));
    EXPECT_TRUE(f.view().waiting);
    EXPECT_EQ(key(f.view()), "SupLoginConnecting");
    f.onState(state(wire::Conn::Pairing, "2@x"));
    EXPECT_EQ(f.view().qr, "2@x");
    EXPECT_TRUE(f.view().statusKey == nullptr);  // the code says it all; the steps under it explain
    EXPECT_FALSE(f.view().waiting);
}

TEST(SetupFlow, QrExpiredOffersRetry)
{
    LoginFlow f;
    f.onLoginSent();
    f.onState(state(wire::Conn::Pairing, "2@x"));
    f.onState(state(wire::Conn::LoggedOut));
    EXPECT_TRUE(f.view().tapToRetry);
    EXPECT_EQ(key(f.view()), "SupLoginCodeExpired");
    EXPECT_TRUE(f.shouldLoginOnEnter());  // by conn: LoggedOut
    f.onLoginSent();
    f.onState(state(wire::Conn::Connecting));
    EXPECT_FALSE(f.view().tapToRetry);
    EXPECT_FALSE(f.shouldLoginOnEnter());
}

TEST(SetupFlow, ClosedBeforeQrOffersRetry)
{
    LoginFlow f;
    f.onState(state(wire::Conn::LoggedOut));  // before any Login: just waiting
    EXPECT_TRUE(f.view().waiting);
    EXPECT_TRUE(f.view().statusKey == nullptr);
    f.onLoginSent();
    f.onState(state(wire::Conn::Connecting));
    f.onState(state(wire::Conn::LoggedOut));
    EXPECT_TRUE(f.view().tapToRetry);
    EXPECT_EQ(key(f.view()), "SupLoginClosed");
}

TEST(SetupFlow, PairingCode)
{
    LoginFlow f;
    f.onState(state(wire::Conn::Pairing, "2@x", "ABCD-EFGH"));
    EXPECT_EQ(f.view().pairingCode, "ABCD-EFGH");
    EXPECT_TRUE(f.view().statusKey == nullptr);
}

TEST(SetupFlow, CoreErrorsTranslated)
{
    EXPECT_STREQ(coreErrorKey("Logged out on the phone"), "SupLoginUnlinkedPhone");
    EXPECT_STREQ(coreErrorKey("WhatsApp refused this account"), "SupLoginRefused");
    EXPECT_STREQ(coreErrorKey("The session is no longer valid"), "SupLoginSessionInvalid");
    EXPECT_STREQ(coreErrorKey("The session was opened elsewhere"), "SupLoginReplaced");
    EXPECT_STREQ(coreErrorKey("Enter the phone number with the country code"), "SupLoginPhoneFull");
    EXPECT_STREQ(coreErrorKey("storage full"), "SupStorageFull");
    EXPECT_STREQ(coreErrorKey("storage failed"), "SupStorageFailed");
    EXPECT_TRUE(coreErrorKey("something else") == nullptr);

    LoginFlow f;
    f.onState(state(wire::Conn::LoggedOut, "", "", "Logged out on the phone"));
    EXPECT_EQ(key(f.view()), "SupLoginUnlinkedPhone");

    LoginFlow g;
    g.onPairingReply(reply(wire::ErrorCode::BadRequest, "Enter the phone number with the country code"));
    EXPECT_EQ(key(g.view()), "SupLoginPhoneFull");
    g.onPairingReply(reply(wire::ErrorCode::Failed, "boom"));
    EXPECT_EQ(key(g.view()), "SupLoginCodeFailed");
    EXPECT_EQ(g.view().statusRaw, "boom");

    LoginFlow h;
    h.onState(state(wire::Conn::Offline, "", "", "xyz"));
    EXPECT_TRUE(h.view().statusKey == nullptr);
    EXPECT_EQ(h.view().statusRaw, "xyz");
}

TEST(SetupFlow, OfflineThenOnline)
{
    LoginFlow f;
    EXPECT_FALSE(f.offline());
    f.onNetwork(false);
    EXPECT_TRUE(f.offline());
    f.onNetwork(true);
    EXPECT_FALSE(f.offline());

    f.onState(state(wire::Conn::Offline));  // the core retries: no error of its own
    EXPECT_TRUE(f.view().waiting);
    EXPECT_EQ(key(f.view()), "SupLoginNoServer");
}

TEST(SetupFlow, OpenFinishes)
{
    LoginFlow f;
    f.onState(state(wire::Conn::Open));
    EXPECT_TRUE(f.view().finished);
}

TEST(Qr, EncodesWhatsAppRef)
{
    QrModules q;
    ASSERT_TRUE(encodeQr("2@" + std::string(200, 'A'), &q));
    EXPECT_EQ(q.size % 4, 1);
    EXPECT_GE(q.size, 21);
    ASSERT_EQ(q.dark.size(), size_t(q.size * q.size));
    EXPECT_EQ(q.dark[0], 1);                // finder pattern corner
    EXPECT_EQ(q.dark[7 * q.size + 7], 0);   // its separator
}

TEST(Qr, RasterIntegerModules)
{
    QrModules q;
    q.size = 21;
    q.dark.assign(21 * 21, 0);
    q.dark[0] = 1;
    std::vector<uint32_t> px;
    int side = 0;
    rasterizeQr(q, 260, 2, &px, &side);
    EXPECT_EQ(side, 250);  // module 10 = 260 / 25
    ASSERT_EQ(px.size(), size_t(250 * 250));
    EXPECT_EQ(px[0], 0xFFFFFFFFu);              // quiet zone
    EXPECT_EQ(px[20 * 250 + 20], 0xFF000000u);  // module (0,0)
    EXPECT_EQ(px[30 * 250 + 30], 0xFFFFFFFFu);  // module (1,1)
    rasterizeQr(q, 10, 2, &px, &side);
    EXPECT_EQ(side, 25);  // never below one pixel a module
}

TEST(Noise, ExpoEaseOut)
{
    EXPECT_DOUBLE_EQ(expoEaseOut(0, 6), 0);
    EXPECT_DOUBLE_EQ(expoEaseOut(1, 6), 1);
    EXPECT_NEAR(expoEaseOut(0.5, 6), 0.95257, 1e-4);
    EXPECT_DOUBLE_EQ(expoEaseOut(2, 6), 1);   // clamped
    EXPECT_DOUBLE_EQ(expoEaseOut(-1, 6), 0);
}

TEST(Noise, Reveal)
{
    EXPECT_NEAR(revealRadius(0.4, 100), 100 * expoEaseOut(0.5, 6), 1e-4);
    EXPECT_FLOAT_EQ(revealRadius(5, 100), 100);
    EXPECT_FLOAT_EQ(concealRadius(0, 100), 100);
    EXPECT_FLOAT_EQ(concealRadius(0.2, 100), revealRadius(0.6, 100));
    EXPECT_FLOAT_EQ(concealRadius(5, 100), 0);
    EXPECT_FLOAT_EQ(farCorner(0, 0, 3, 4), 5);
    EXPECT_NEAR(farCorner(1, 1, 4, 4), 4.2426, 1e-3);  // sqrt(18)
}

TEST(Noise, FieldTimeWrapsSeamlessly)
{
    EXPECT_NEAR(fieldTime(5780 / 0.15 + 10), fieldTime(10), 1e-3);
    EXPECT_LT(fieldTime(1e9), 5780);
}

TEST(Noise, Palettes)
{
    float f[16];
    paletteFloats(kSupPalette, f);
    EXPECT_FLOAT_EQ(f[0], 5 / 255.0f);
    EXPECT_FLOAT_EQ(f[1], 76 / 255.0f);
    EXPECT_FLOAT_EQ(f[2], 67 / 255.0f);
    EXPECT_FLOAT_EQ(f[3], 1);
    EXPECT_EQ(kErrorPalette[1], 0xB4300Du);
    EXPECT_FLOAT_EQ(paletteMix(0.4), 0.5f);
    EXPECT_FLOAT_EQ(paletteMix(2), 1);
    EXPECT_FLOAT_EQ(paletteMix(-1), 0);
}

namespace {
// Feeds `frames` intervals of `seconds` each; the sync interval after the last.
int feed(FramePacer *pacer, int frames, double seconds)
{
    int sync = pacer->interval();
    for (int i = 0; i < frames; ++i)
        sync = pacer->frame(seconds);
    return sync;
}
}

TEST(Noise, PacerKeepsUpAtEveryBlank)
{
    FramePacer pacer;
    EXPECT_EQ(pacer.interval(), 1);
    EXPECT_EQ(feed(&pacer, 10 * 60, 1 / 60.0), 1);
}

TEST(Noise, PacerSlowStartIsIgnored)
{
    FramePacer pacer;
    EXPECT_EQ(feed(&pacer, kPaceWarmup, 0.1), 1);  // first frames are slow everywhere
    EXPECT_EQ(feed(&pacer, 10 * 60, 1 / 60.0), 1);
}

TEST(Noise, PacerHalvesWhenBehind)
{
    FramePacer pacer;
    feed(&pacer, kPaceWarmup, 1 / 60.0);
    EXPECT_EQ(feed(&pacer, kPaceWindow + kPaceSettle, 1 / 40.0), 2);  // 40 fps judders: an even 30
    EXPECT_EQ(feed(&pacer, 60, 1 / 30.0), 2);
}

TEST(Noise, PacerProbesBackAndStaysIfItKeepsUp)
{
    FramePacer pacer;
    feed(&pacer, kPaceWarmup, 1 / 60.0);
    feed(&pacer, kPaceWindow + kPaceSettle, 1 / 40.0);  // a busy moment
    EXPECT_EQ(feed(&pacer, kPaceProbeFrames - 1, 1 / 30.0), 2);
    EXPECT_EQ(pacer.frame(1 / 30.0), 1);                // the probe
    EXPECT_EQ(feed(&pacer, 10 * 60, 1 / 60.0), 1);      // it keeps up now
}

TEST(Noise, PacerProbeOfASlowDeviceFallsBack)
{
    FramePacer pacer;
    feed(&pacer, kPaceWarmup, 1 / 60.0);
    feed(&pacer, kPaceWindow + kPaceSettle, 1 / 40.0);
    feed(&pacer, kPaceProbeFrames, 1 / 30.0);
    EXPECT_EQ(pacer.interval(), 1);
    EXPECT_EQ(feed(&pacer, kPaceWindow + kPaceSettle, 1 / 40.0), 2);
}

TEST(MainStatus, WhatTheTitleSays)
{
    using sup::wire::Conn;
    EXPECT_EQ(mainStatus(true, Conn::Open, true, false), MainStatus::None);
    EXPECT_EQ(mainStatus(true, Conn::Open, true, true), MainStatus::Syncing);
    EXPECT_EQ(mainStatus(true, Conn::Open, false, true), MainStatus::NoNetwork);
    EXPECT_EQ(mainStatus(false, Conn::LoggedOut, true, false), MainStatus::Connecting);
    EXPECT_EQ(mainStatus(true, Conn::Connecting, true, false), MainStatus::Connecting);
    EXPECT_EQ(mainStatus(true, Conn::Offline, true, false), MainStatus::NoNetwork);
    EXPECT_EQ(mainStatus(true, Conn::LoggedOut, true, false), MainStatus::None);
}

TEST(MainStatus, FirstSyncEndsWhenChangesStop)
{
    SyncWatch w;
    EXPECT_FALSE(w.syncing(0));  // never begun
    w.onChanged(0);
    EXPECT_FALSE(w.active());
    w.begin(1000);
    EXPECT_TRUE(w.syncing(1000 + kSyncIdleMs - 1));  // nothing yet: waits longer
    w.onChanged(20000);
    EXPECT_TRUE(w.syncing(20000 + kSyncQuietMs - 1));
    w.onChanged(27000);
    EXPECT_TRUE(w.syncing(27000 + kSyncQuietMs - 1));
    EXPECT_FALSE(w.syncing(27000 + kSyncQuietMs));
    EXPECT_FALSE(w.active());
    w.begin(50000);  // no change at all: over after the idle time
    EXPECT_FALSE(w.syncing(50000 + kSyncIdleMs));
}

TEST(MainStatus, FirstSyncFollowsTheCoresWord)
{
    SyncWatch w;
    w.begin(0);
    w.onSync(true, false, 1000);  // messages coming: quiet does not end it
    EXPECT_TRUE(w.syncing(1000 + kSyncQuietMs * 5));
    EXPECT_FALSE(w.syncing(1000 + kSyncHeldMs));  // but not for ever
    w.begin(0);
    w.onSync(false, false, 1000);  // chats or contacts: the usual quiet
    EXPECT_FALSE(w.syncing(1000 + kSyncQuietMs));
    w.begin(0);
    w.onSync(true, false, 1000);
    w.onSync(false, true, 2000);  // done: over at once
    EXPECT_FALSE(w.active());
    w.onSync(true, false, 3000);  // a late word does not start it again
    EXPECT_FALSE(w.active());
}

TEST(Phone, ExampleOfTheLanguagesCountry)
{
    EXPECT_EQ(regionOfTag("ru-RU"), "RU");
    EXPECT_EQ(regionOfTag("en-US"), "US");
    EXPECT_EQ(regionOfTag("tr"), "");
    EXPECT_EQ(phoneExample("RU"), "7 912 345-67-89");
    EXPECT_EQ(phoneExample("US"), "1 201-555-0123");
    EXPECT_EQ(phoneExample("DE"), "49 1512 3456789");
    EXPECT_EQ(phoneExample("XX"), "");
}

TEST(Phone, GroupsAsTheCountryWritesIt)
{
    EXPECT_EQ(formatPhone("79001234567", "RU").text, "7 900 123-45-67");
    EXPECT_EQ(formatPhone("79001234567", "RU").ghost, "");
    EXPECT_EQ(formatPhone("12015550123", "RU").text, "1 201-555-0123");    // the code typed decides
    EXPECT_EQ(formatPhone("447400123456", "RU").text, "44 7400 123456");
    EXPECT_EQ(formatPhone("+7 (900) 12", "RU").text, "7 900 12");          // only digits count
    EXPECT_EQ(formatPhone("", "RU").text, "");
    EXPECT_EQ(formatPhone("", "RU").ghost, "");                             // the placeholder's turn
}

TEST(Phone, GhostIsTheRestOfTheExample)
{
    EXPECT_EQ(formatPhone("7", "RU").ghost, " 912 345-67-89");
    EXPECT_EQ(formatPhone("7900", "RU").text, "7 900");
    EXPECT_EQ(formatPhone("7900", "RU").ghost, " 345-67-89");
    EXPECT_EQ(formatPhone("4", "RU").ghost, "");                 // 4x: no country yet
    EXPECT_EQ(formatPhone("44", "RU").ghost, " 7400 123456");    // another country's example
    EXPECT_EQ(formatPhone("9", "TR").ghost, "0 501 234 56 78");  // the default's code, half typed
}

TEST(Phone, LongerThanTheExample)
{
    EXPECT_EQ(formatPhone("790012345678", "RU").text, "7 900 123-45-678");  // the rest joins the last group
    EXPECT_EQ(formatPhone("790012345678", "RU").ghost, "");
    EXPECT_EQ(formatPhone("7900123456789012345", "RU").text, "7 900 123-45-678901");  // E.164: 15 digits
}

TEST(Phone, CaretFollowsTheDigits)
{
    EXPECT_EQ(digitsBefore("7 900 12", 4), 3u);
    EXPECT_EQ(caretAfterDigits("7 900 123", 0), 0u);
    EXPECT_EQ(caretAfterDigits("7 900 123", 1), 1u);
    EXPECT_EQ(caretAfterDigits("7 900 123", 2), 3u);   // after the 9, the space passed
    EXPECT_EQ(caretAfterDigits("7 900 123", 99), 9u);  // the end
}

TEST(Phone, BackspaceOverASeparatorTakesTheDigitBeforeIt)
{
    size_t caret = 1;  // "7 |900" -> backspace -> "7|900"
    EXPECT_EQ(phoneDigitsAfterEdit("7 900", "7900", &caret), "900");
    EXPECT_EQ(caret, 0u);
    caret = 4;         // a digit deleted: as it is
    EXPECT_EQ(phoneDigitsAfterEdit("7 9001", "7 901", &caret), "7901");
    EXPECT_EQ(caret, 3u);
    caret = 5;         // typed: as it is
    EXPECT_EQ(phoneDigitsAfterEdit("7 90", "7 901", &caret), "7901");
    EXPECT_EQ(caret, 4u);
}

// The main page's chat rows (phase 3): what a row says, Sup's data in
// WhatsApp's words (spec §8.7).

namespace {

ChatRow lastMessage(MsgType type, const std::string &text, int flags = 0, bool fromMe = false, int duration = 0)
{
    ChatRow r;
    r.hasLast = true;
    r.lastType = type;
    r.lastText = text;
    r.lastFlags = flags;
    r.lastFromMe = fromMe;
    r.lastDuration = duration;
    return r;
}

std::string keyOf(const Preview &p)
{
    return p.key ? p.key : "";
}

std::string repeat(const std::string &s, int n)
{
    std::string out;
    for (int i = 0; i < n; ++i)
        out += s;
    return out;
}

} // namespace

TEST(Rows, PhoneTitle)
{
    EXPECT_EQ(phoneTitle("79001234567@s.whatsapp.net"), "+79001234567");
    EXPECT_EQ(phoneTitle("12345@lid"), "12345");
    EXPECT_EQ(phoneTitle("120363@g.us"), "120363");
    EXPECT_EQ(phoneTitle("x"), "x");
}

TEST(Preview, Text)
{
    // GetPreviewText(oneLine): the whole text, line breaks as spaces...
    Preview p = previewOf(lastMessage(MsgType::Text, "a\nb\r\nc"));
    EXPECT_EQ(p.key, nullptr);
    EXPECT_EQ(p.text, "a b  c");
    EXPECT_EQ(p.icon, PreviewIcon::None);

    // ... cut at 128 UTF-16 units, never between a surrogate pair's halves.
    const std::string zhe = "\xD0\xB6";  // one unit, two bytes
    EXPECT_EQ(previewOf(lastMessage(MsgType::Text, repeat(zhe, 130))).text, repeat(zhe, 128));
    const std::string grin = "\xF0\x9F\x98\x80";  // two units (a surrogate pair), four bytes
    EXPECT_EQ(previewOf(lastMessage(MsgType::Text, repeat(grin, 70))).text, repeat(grin, 64));
    EXPECT_EQ(previewOf(lastMessage(MsgType::Text, "x" + repeat(grin, 70))).text, "x" + repeat(grin, 63));
}

TEST(Preview, Media)
{
    Preview p = previewOf(lastMessage(MsgType::Image, ""));
    EXPECT_EQ(keyOf(p), "MediaImage");
    EXPECT_EQ(p.icon, PreviewIcon::Picture);
    p = previewOf(lastMessage(MsgType::Image, "cap\nx"));
    EXPECT_EQ(p.key, nullptr);
    EXPECT_EQ(p.text, "cap x");
    EXPECT_EQ(p.icon, PreviewIcon::Picture);
    p = previewOf(lastMessage(MsgType::Video, ""));
    EXPECT_EQ(keyOf(p), "MediaVideo");
    EXPECT_EQ(p.icon, PreviewIcon::Video);
    p = previewOf(lastMessage(MsgType::Video, "", kGif));
    EXPECT_EQ(keyOf(p), "MediaGif");
    EXPECT_EQ(p.icon, PreviewIcon::Gif);
    p = previewOf(lastMessage(MsgType::Sticker, ""));
    EXPECT_EQ(keyOf(p), "MediaSticker");
    EXPECT_EQ(p.icon, PreviewIcon::Sticker);
    p = previewOf(lastMessage(MsgType::Audio, ""));
    EXPECT_EQ(keyOf(p), "MediaAudio");
    EXPECT_EQ(p.icon, PreviewIcon::Audio);

    p = previewOf(lastMessage(MsgType::Contact, "Ann"));
    EXPECT_EQ(p.key, nullptr);
    EXPECT_EQ(p.text, "Ann");
    EXPECT_EQ(p.icon, PreviewIcon::Contact);
    EXPECT_EQ(keyOf(previewOf(lastMessage(MsgType::Contact, ""))), "MediaContact");
    p = previewOf(lastMessage(MsgType::Location, ""));
    EXPECT_EQ(keyOf(p), "MediaLocation");
    EXPECT_EQ(p.icon, PreviewIcon::Location);
    p = previewOf(lastMessage(MsgType::Document, ""));
    EXPECT_EQ(keyOf(p), "AttachButtonDocument");
    EXPECT_EQ(p.icon, PreviewIcon::Document);

    // Polls came after 2.18: unsupported there, as any unknown type, and no icon.
    p = previewOf(lastMessage(MsgType::Poll, "Lunch?"));
    EXPECT_EQ(keyOf(p), "UnsupportedMessage");
    EXPECT_EQ(p.icon, PreviewIcon::None);
    EXPECT_EQ(keyOf(previewOf(lastMessage(MsgType::Other, "x"))), "UnsupportedMessage");

    ChatRow none;
    p = previewOf(none);
    EXPECT_EQ(p.key, nullptr);
    EXPECT_EQ(p.text, "");
    EXPECT_EQ(p.icon, PreviewIcon::None);
}

TEST(Preview, Call)
{
    ChatRow r;
    r.lastIsCall = true;
    EXPECT_STREQ(previewOf(r).key, "CallLogItemMissedCall");
    EXPECT_EQ(previewOf(r).icon, PreviewIcon::Call);
    r.callResult = CallResult::Answered;
    EXPECT_STREQ(previewOf(r).key, "CallLogItemIncoming");
    r.lastFromMe = true;
    r.callVideo = true;
    EXPECT_STREQ(previewOf(r).key, "CallLogItemOutgoing");
    EXPECT_EQ(previewOf(r).icon, PreviewIcon::Video);
}

TEST(Preview, Voice)
{
    // One line: the duration only, beside the microphone (DateTimeUtils.FormatDuration).
    Preview p = previewOf(lastMessage(MsgType::Voice, "", 0, false, 75));
    EXPECT_EQ(p.key, nullptr);
    EXPECT_EQ(p.text, "1:15");
    EXPECT_EQ(p.icon, PreviewIcon::Mic);
    EXPECT_EQ(p.mic, MicColor::Green);  // someone else's
    EXPECT_EQ(previewOf(lastMessage(MsgType::Voice, "", 0, false, 0)).text, "0:00");
    EXPECT_EQ(previewOf(lastMessage(MsgType::Voice, "", 0, false, 3725)).text, "1:02:05");

    ChatRow ours = lastMessage(MsgType::Voice, "", 0, true, 5);
    ours.lastStatus = MsgStatus::Delivered;
    EXPECT_EQ(previewOf(ours).mic, MicColor::Subtle);
    ours.lastStatus = MsgStatus::Played;
    EXPECT_EQ(previewOf(ours).mic, MicColor::Blue);
}

TEST(Preview, Revoked)
{
    Preview p = previewOf(lastMessage(MsgType::Text, "x", kRevoked, true));
    EXPECT_EQ(keyOf(p), "SentDeleted");
    EXPECT_EQ(p.icon, PreviewIcon::Revoked);
    EXPECT_EQ(keyOf(previewOf(lastMessage(MsgType::Text, "x", kRevoked, false))), "ReceivedDeleted");
}

// WhatsApp's plurals (Plurals.cs 2.16): forms in separator-first arrays,
// the category by WhatsApp's own rules per language.
TEST(Plurals, EnglishGermanSpanish)
{
    EXPECT_EQ(pluralCategory("en", 1), 0);
    EXPECT_EQ(pluralCategory("en", 0), 1);
    EXPECT_EQ(pluralCategory("en", 2), 1);
    EXPECT_EQ(pluralCategory("de", 1), 0);
    EXPECT_EQ(pluralCategory("es", 5), 1);
}

TEST(Plurals, Russian)
{
    // Plurals.cs: hr ru sr uk be bs sh.
    EXPECT_EQ(pluralCategory("ru", 1), 0);
    EXPECT_EQ(pluralCategory("ru", 21), 0);
    EXPECT_EQ(pluralCategory("ru", 101), 0);
    EXPECT_EQ(pluralCategory("ru", 2), 1);
    EXPECT_EQ(pluralCategory("ru", 22), 1);
    EXPECT_EQ(pluralCategory("ru", 5), 2);
    EXPECT_EQ(pluralCategory("ru", 11), 2);
    EXPECT_EQ(pluralCategory("ru", 12), 2);
    EXPECT_EQ(pluralCategory("ru", 0), 2);
    EXPECT_EQ(pluralCategory("ru", 111), 2);
}

TEST(Plurals, Czech)
{
    // Plurals.cs: cs sk - 21 is as 5, not as 1.
    EXPECT_EQ(pluralCategory("cs", 1), 0);
    EXPECT_EQ(pluralCategory("cs", 2), 1);
    EXPECT_EQ(pluralCategory("cs", 4), 1);
    EXPECT_EQ(pluralCategory("cs", 0), 2);
    EXPECT_EQ(pluralCategory("cs", 5), 2);
    EXPECT_EQ(pluralCategory("cs", 21), 2);
}

TEST(Plurals, TurkishAndUnknownHaveOneForm)
{
    EXPECT_EQ(pluralCategory("tr", 1), 0);
    EXPECT_EQ(pluralCategory("tr", 7), 0);
    EXPECT_EQ(pluralCategory("xx", 7), 0);
}

TEST(Plurals, PicksAndFormats)
{
    EXPECT_EQ(pluralString("|{0} favorite|{0} favorites", "en", 1), "1 favorite");
    EXPECT_EQ(pluralString("|{0} favorite|{0} favorites", "en", 30), "30 favorites");
    EXPECT_EQ(pluralString("|{0} ÐºÐ¾Ð½ÑÐ°ÐºÑ"
                           "|{0} ÐºÐ¾Ð½ÑÐ°ÐºÑÐ°"
                           "|{0} ÐºÐ¾Ð½ÑÐ°ÐºÑÐ¾Ð²", "ru", 21),
              "21 ÐºÐ¾Ð½ÑÐ°ÐºÑ");  // "21 контакт"
    EXPECT_EQ(pluralString("|{0} a|{0} b|{0} c", "ru", 0), "0 c");
    EXPECT_EQ(pluralString("|a|b", "ru", 5), "b");  // a category past the forms: the last one (GetStringWithIndex)
    EXPECT_EQ(pluralString("", "en", 1), "");
}

// The "all" tab reads the phone's address book when first shown and again
// after a resume - but only while it is on screen, else when next shown
// (spec UI 5.2; a screen unlock is a resume on WP8.1).
TEST(ReloadGate, FirstShowReadsOnce)
{
    ReloadGate gate;
    EXPECT_TRUE(gate.shown());
    EXPECT_FALSE(gate.shown());
}

TEST(ReloadGate, ResumeOffScreenWaitsForTheTab)
{
    ReloadGate gate;
    gate.shown();
    EXPECT_FALSE(gate.resumed(false));
    EXPECT_FALSE(gate.resumed(false));
    EXPECT_TRUE(gate.shown());
    EXPECT_FALSE(gate.shown());
}

TEST(ReloadGate, ResumeOnScreenReadsNow)
{
    ReloadGate gate;
    gate.shown();
    EXPECT_TRUE(gate.resumed(true));
    EXPECT_FALSE(gate.shown());
}

TEST(ReloadGate, ResumeBeforeEverShownReadsNothing)
{
    ReloadGate gate;
    EXPECT_FALSE(gate.resumed(true));
    EXPECT_TRUE(gate.shown());
}

TEST(ChatTime, Rules)
{
    const int64_t hour = 3600 * 1000, day = 24 * hour;
    const int64_t offset = 3 * hour;
    const int64_t now = 1792659600000LL;  // 2026-10-22 12:00 at UTC+3
    EXPECT_EQ(chatTimeStyle(now - hour, now, offset), ChatTimeStyle::Time);
    EXPECT_EQ(chatTimeStyle(now - 13 * hour, now, offset), ChatTimeStyle::Weekday);  // yesterday 23:00
    EXPECT_EQ(chatTimeStyle(now - 11 * hour, now, offset), ChatTimeStyle::Time);     // today 01:00
    EXPECT_EQ(chatTimeStyle(now - 5 * day, now, offset), ChatTimeStyle::Weekday);
    EXPECT_EQ(chatTimeStyle(now - 7 * day, now, offset), ChatTimeStyle::ShortDate);
    EXPECT_EQ(chatTimeStyle(now - 40 * day, now, offset), ChatTimeStyle::FullDate);
    EXPECT_EQ(chatTimeStyle(now + 2 * day, now, offset), ChatTimeStyle::FullDate);
    EXPECT_EQ(chatTimeStyle(now + hour, now, offset), ChatTimeStyle::Time);
    EXPECT_EQ(chatTimeStyle(0, now, offset), ChatTimeStyle::None);
}

// The chat list catching up by seq (spec §7.3): merged in place, never reset,
// one query at a time however many Changed come.

namespace {

ChatRow chat(int64_t id, int64_t ts, bool pinned = false)
{
    ChatRow r;
    r.id = id;
    r.lastTs = ts;
    r.pinned = pinned;
    return r;
}

ChatsResult partial(const std::vector<ChatRow> &rows, const std::vector<int64_t> &gone = std::vector<int64_t>(),
                    int64_t seq = 1, int64_t epoch = 1)
{
    ChatsResult r;
    r.seq = seq;
    r.epoch = epoch;
    r.full = false;
    r.rows = rows;
    r.gone = gone;
    return r;
}

ChatsResult full(int64_t seq, int64_t epoch)
{
    ChatsResult r = partial(std::vector<ChatRow>(), std::vector<int64_t>(), seq, epoch);
    r.full = true;
    return r;
}

std::vector<int64_t> idsOf(const std::vector<ChatRow> &rows)
{
    std::vector<int64_t> ids;
    for (size_t i = 0; i < rows.size(); ++i)
        ids.push_back(rows[i].id);
    return ids;
}

// The ops applied to a list of ids, as ChatListModel applies them to its items.
void replay(std::vector<int64_t> *ids, const std::vector<ListOp> &ops)
{
    for (size_t i = 0; i < ops.size(); ++i) {
        const ListOp &op = ops[i];
        switch (op.kind) {
        case ListOp::Insert: ids->insert(ids->begin() + op.index, op.id); break;
        case ListOp::Remove: ASSERT_EQ((*ids)[op.index], op.id); ids->erase(ids->begin() + op.index); break;
        case ListOp::Move:
            ASSERT_EQ((*ids)[op.index], op.id);
            ids->erase(ids->begin() + op.index);
            ids->insert(ids->begin() + op.to, op.id);
            break;
        case ListOp::Update: ASSERT_EQ((*ids)[op.index], op.id); break;
        }
    }
}

} // namespace

TEST(ChatListMerge, InsertsInOrder)
{
    std::vector<ChatRow> rows;
    rows.push_back(chat(1, 30));
    rows.push_back(chat(2, 10));
    const std::vector<ListOp> ops = mergeChats(&rows, partial(std::vector<ChatRow>(1, chat(3, 20))), ChatPart::Main);
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_EQ(ops[0].kind, ListOp::Insert);
    EXPECT_EQ(ops[0].index, 1);
    EXPECT_EQ(ops[0].id, 3);
    EXPECT_EQ(idsOf(rows), (std::vector<int64_t>{1, 3, 2}));
}

TEST(ChatListMerge, NewMessageMovesUp)
{
    std::vector<ChatRow> rows;
    rows.push_back(chat(1, 30));
    rows.push_back(chat(2, 10));
    const std::vector<ListOp> ops = mergeChats(&rows, partial(std::vector<ChatRow>(1, chat(2, 40))), ChatPart::Main);
    ASSERT_EQ(ops.size(), 2u);
    EXPECT_EQ(ops[0].kind, ListOp::Move);
    EXPECT_EQ(ops[0].index, 1);
    EXPECT_EQ(ops[0].to, 0);
    EXPECT_EQ(ops[1].kind, ListOp::Update);
    EXPECT_EQ(ops[1].index, 0);
    EXPECT_EQ(idsOf(rows), (std::vector<int64_t>{2, 1}));
}

TEST(ChatListMerge, UpdateInPlace)
{
    std::vector<ChatRow> rows;
    rows.push_back(chat(1, 30));
    rows.push_back(chat(2, 10));
    ChatRow a = chat(1, 30);
    a.unread = 3;
    const std::vector<ListOp> ops = mergeChats(&rows, partial(std::vector<ChatRow>(1, a)), ChatPart::Main);
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_EQ(ops[0].kind, ListOp::Update);
    EXPECT_EQ(ops[0].index, 0);
    EXPECT_EQ(rows[0].unread, 3);
}

TEST(ChatListMerge, ArchivedAndGoneRemoved)
{
    std::vector<ChatRow> rows;
    rows.push_back(chat(1, 30));
    rows.push_back(chat(2, 10));
    ChatRow a = chat(1, 30);
    a.archived = true;
    std::vector<ListOp> ops = mergeChats(&rows, partial(std::vector<ChatRow>(1, a)), ChatPart::Main);
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_EQ(ops[0].kind, ListOp::Remove);
    EXPECT_EQ(ops[0].index, 0);
    ops = mergeChats(&rows, partial(std::vector<ChatRow>(), std::vector<int64_t>(1, 2)), ChatPart::Main);
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_EQ(ops[0].kind, ListOp::Remove);
    EXPECT_EQ(ops[0].index, 0);
    EXPECT_TRUE(rows.empty());
}

TEST(ChatListMerge, PinnedGoToTheirPart)
{
    std::vector<ChatRow> source;
    source.push_back(chat(1, 30));
    source.push_back(chat(9, 1, true));
    source.push_back(chat(2, 0));  // no activity: not listed
    std::vector<ChatRow> rows = listedSorted(source, ChatPart::Main);
    std::vector<ChatRow> pinned = listedSorted(source, ChatPart::Pinned);
    EXPECT_EQ(idsOf(rows), (std::vector<int64_t>{1}));
    EXPECT_EQ(idsOf(pinned), (std::vector<int64_t>{9}));
    mergeChats(&rows, partial(std::vector<ChatRow>(1, chat(3, 50))), ChatPart::Main);
    mergeChats(&rows, partial(std::vector<ChatRow>(1, chat(1, 60))), ChatPart::Main);
    EXPECT_EQ(idsOf(rows), (std::vector<int64_t>{1, 3}));
}

// A pinned chat archived leaves the tiles for the archive; brought back
// (unpinned, as WhatsApp does it) it joins the main list.
TEST(ChatListMerge, ArchivingAPinnedChatMovesItToArchive)
{
    std::vector<ChatRow> source(1, chat(9, 10, true));
    std::vector<ChatRow> main = listedSorted(source, ChatPart::Main);
    std::vector<ChatRow> pinned = listedSorted(source, ChatPart::Pinned);
    std::vector<ChatRow> archived = listedSorted(source, ChatPart::Archived);
    ChatRow a = chat(9, 10, true);
    a.archived = true;
    const ChatsResult r1 = partial(std::vector<ChatRow>(1, a));
    EXPECT_TRUE(mergeChats(&main, r1, ChatPart::Main).empty());
    std::vector<ListOp> ops = mergeChats(&pinned, r1, ChatPart::Pinned);
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_EQ(ops[0].kind, ListOp::Remove);
    ops = mergeChats(&archived, r1, ChatPart::Archived);
    ASSERT_FALSE(ops.empty());
    EXPECT_EQ(ops[0].kind, ListOp::Insert);
    const ChatsResult r2 = partial(std::vector<ChatRow>(1, chat(9, 10, false)));
    ops = mergeChats(&archived, r2, ChatPart::Archived);
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_EQ(ops[0].kind, ListOp::Remove);
    ops = mergeChats(&main, r2, ChatPart::Main);
    ASSERT_FALSE(ops.empty());
    EXPECT_EQ(ops[0].kind, ListOp::Insert);
    EXPECT_TRUE(pinned.empty());
    EXPECT_TRUE(archived.empty());
    EXPECT_EQ(idsOf(main), (std::vector<int64_t>{9}));
}

TEST(ChatListMerge, PartsTogetherHoldEveryListedChatOnce)
{
    std::vector<ChatRow> source;
    source.push_back(chat(1, 30));
    source.push_back(chat(2, 20, true));
    source.push_back(chat(3, 0, true));  // pinned without a message: still a tile
    source.push_back(chat(4, 0));        // nothing: nowhere
    ChatRow a = chat(5, 10);
    a.archived = true;
    source.push_back(a);
    ChatRow b = chat(6, 0);
    b.archived = true;  // archived without a message: nowhere
    source.push_back(b);
    const ChatPart parts[] = {ChatPart::Main, ChatPart::Pinned, ChatPart::Archived};
    std::vector<int64_t> all;
    for (int p = 0; p < 3; ++p) {
        const std::vector<int64_t> ids = idsOf(listedSorted(source, parts[p]));
        all.insert(all.end(), ids.begin(), ids.end());
    }
    std::sort(all.begin(), all.end());
    EXPECT_EQ(all, (std::vector<int64_t>{1, 2, 3, 5}));
}

TEST(ChatListMerge, OpsReplayToSameOrder)
{
    std::mt19937 rng(1);
    const ChatPart parts[] = {ChatPart::Main, ChatPart::Pinned, ChatPart::Archived};
    std::vector<ChatRow> rows[3];
    std::vector<int64_t> ids[3];
    for (int round = 0; round < 200; ++round) {
        std::vector<ChatRow> changed;
        std::vector<int64_t> used;
        const int n = 1 + static_cast<int>(rng() % 5);
        for (int i = 0; i < n; ++i) {
            const int64_t id = 1 + static_cast<int64_t>(rng() % 30);
            if (std::find(used.begin(), used.end(), id) != used.end())
                continue;  // a query returns a chat once
            used.push_back(id);
            const int64_t ts = rng() % 20 == 0 ? 0 : 1 + static_cast<int64_t>(rng() % 1000);
            ChatRow r = chat(id, ts, rng() % 10 == 0);
            r.archived = rng() % 10 == 0;
            changed.push_back(r);
        }
        std::vector<int64_t> gone;
        if (rng() % 4 == 0) {
            const int64_t id = 1 + static_cast<int64_t>(rng() % 30);
            if (std::find(used.begin(), used.end(), id) == used.end())
                gone.push_back(id);
        }
        const ChatsResult r = partial(changed, gone);
        for (int p = 0; p < 3; ++p) {
            replay(&ids[p], mergeChats(&rows[p], r, parts[p]));
            ASSERT_EQ(ids[p], idsOf(rows[p])) << "round " << round << " part " << p;
            for (size_t i = 1; i < rows[p].size(); ++i)
                ASSERT_TRUE(chatBefore(rows[p][i - 1], rows[p][i])) << "round " << round;
        }
    }
}

TEST(RefreshGate, FirstIsFull)
{
    RefreshGate gate;
    RefreshRequest q;
    ASSERT_TRUE(gate.take(&q));
    EXPECT_TRUE(q.full);
    EXPECT_EQ(gate.finished(full(5, 1)), RefreshGate::Replace);
    EXPECT_EQ(gate.seq(), 5);
    EXPECT_EQ(gate.epoch(), 1);
    EXPECT_FALSE(gate.take(&q));
}

TEST(RefreshGate, BurstWhileBusy)
{
    RefreshGate gate;
    RefreshRequest q;
    ASSERT_TRUE(gate.take(&q));
    gate.finished(full(5, 1));
    gate.onChanged(6, std::vector<int64_t>());
    ASSERT_TRUE(gate.take(&q));
    EXPECT_FALSE(q.full);
    EXPECT_EQ(q.since, 5);
    for (int64_t seq = 6; seq <= 15; ++seq)
        gate.onChanged(seq, std::vector<int64_t>(1, 7));
    EXPECT_FALSE(gate.take(&q));  // one query at a time
    EXPECT_EQ(gate.finished(partial(std::vector<ChatRow>(), std::vector<int64_t>(), 6, 1)), RefreshGate::Merge);
    ASSERT_TRUE(gate.take(&q));
    EXPECT_FALSE(q.full);
    EXPECT_EQ(q.since, 6);  // not 15: seq catches up by answers only
    EXPECT_EQ(q.hints, std::vector<int64_t>(1, 7));
    EXPECT_FALSE(gate.take(&q));
}

TEST(RefreshGate, EpochChangeDiscards)
{
    RefreshGate gate;
    RefreshRequest q;
    gate.take(&q);
    gate.finished(full(5, 1));
    gate.onChanged(6, std::vector<int64_t>());
    ASSERT_TRUE(gate.take(&q));
    EXPECT_EQ(gate.finished(partial(std::vector<ChatRow>(), std::vector<int64_t>(), 2, 2)), RefreshGate::Discard);
    ASSERT_TRUE(gate.take(&q));
    EXPECT_TRUE(q.full);
}

TEST(RefreshGate, StaleHintIgnored)
{
    RefreshGate gate;
    RefreshRequest q;
    gate.take(&q);
    gate.finished(full(5, 1));
    gate.onChanged(3, std::vector<int64_t>());
    EXPECT_FALSE(gate.take(&q));
}

TEST(RefreshGate, FailedFreesTheGate)
{
    RefreshGate gate;
    RefreshRequest q;
    ASSERT_TRUE(gate.take(&q));
    gate.failed();
    EXPECT_FALSE(gate.take(&q));  // nothing new asked for
    gate.onChanged(6, std::vector<int64_t>());
    ASSERT_TRUE(gate.take(&q));
    EXPECT_TRUE(q.full);  // the first load never arrived
}

TEST(RefreshGate, FailedKeepsItsHints)
{
    RefreshGate gate;
    RefreshRequest q;
    gate.take(&q);
    gate.finished(full(5, 1));
    gate.onChanged(6, std::vector<int64_t>(1, 7));
    ASSERT_TRUE(gate.take(&q));
    gate.failed();
    gate.onChanged(7, std::vector<int64_t>());
    ASSERT_TRUE(gate.take(&q));
    EXPECT_EQ(q.since, 5);
    EXPECT_EQ(q.hints, std::vector<int64_t>(1, 7));  // a deleted chat's hint is not lost
}

TEST(ChatTime, UntilNextLocalDay)
{
    const int64_t hour = 3600 * 1000;
    const int64_t now = 1792659600000LL;  // 2026-10-22 12:00 at UTC+3
    EXPECT_EQ(untilNextLocalDay(now, 3 * hour), 12 * hour);
    EXPECT_EQ(untilNextLocalDay(now, 0), 15 * hour);              // 09:00 in UTC
    EXPECT_EQ(untilNextLocalDay(now + 12 * hour, 3 * hour), 24 * hour);  // at midnight: the next one
}

TEST(Rows, LocalFileUri)
{
    // The core's files (avatars) by absolute path; XAML reads them as ms-appdata URIs.
    const std::string local = "C:\\Data\\Users\\DefApps\\AppData\\{GUID}\\LocalState";
    EXPECT_EQ(localFileUri(local, local + "\\sup\\avatars\\79001234567@s.whatsapp.net.jpg"),
              "ms-appdata:///local/sup/avatars/79001234567@s.whatsapp.net.jpg");
    EXPECT_EQ(localFileUri(local, local + "/sup/avatars/a b.jpg"), "ms-appdata:///local/sup/avatars/a%20b.jpg");
    EXPECT_EQ(localFileUri("C:\\Local", "c:\\local\\x.jpg"), "ms-appdata:///local/x.jpg");  // case-blind
    EXPECT_EQ(localFileUri(local, "D:\\elsewhere\\x.jpg"), "");  // outside LocalState: not readable
    EXPECT_EQ(localFileUri(local, ""), "");
}

// ---- the in-app banner's news (2.16 App's new-message alert, InAppToast) -------

namespace {

ChatRow incoming(int64_t id, int64_t ts, int unread)
{
    ChatRow r = chat(id, ts);
    r.hasLast = true;
    r.unread = unread;
    return r;
}

} // namespace

TEST(NewIncoming, NewerUnreadFromOthers)
{
    const int64_t now = 1800000000000LL;
    std::vector<ChatRow> listed;
    listed.push_back(incoming(1, 100, 0));
    listed.push_back(incoming(2, 100, 1));
    listed.push_back(incoming(3, 100, 0));
    std::vector<ChatRow> answer;
    answer.push_back(incoming(1, 200, 1));  // a new message: yes
    answer.push_back(incoming(2, 100, 0));  // read on the phone: no
    ChatRow ours = incoming(3, 200, 0);
    ours.lastFromMe = true;                 // our own, from the phone: no
    answer.push_back(ours);
    answer.push_back(incoming(4, 200, 1));  // a chat new to the list: yes
    const std::vector<int64_t> ids = newIncoming(listed, answer, now);
    ASSERT_EQ(ids.size(), 2u);
    EXPECT_EQ(ids[0], 1);
    EXPECT_EQ(ids[1], 4);
}

TEST(NewIncoming, MutedChannelsAndArchivedStayQuiet)
{
    const int64_t now = 1800000000000LL;
    std::vector<ChatRow> listed(1, incoming(1, 100, 0));
    ChatRow muted = incoming(1, 200, 1);
    muted.mutedUntil = now + 1000;
    EXPECT_TRUE(newIncoming(listed, std::vector<ChatRow>(1, muted), now).empty());
    muted.mutedUntil = -1;  // for ever
    EXPECT_TRUE(newIncoming(listed, std::vector<ChatRow>(1, muted), now).empty());
    muted.mutedUntil = now - 1;  // over
    EXPECT_EQ(newIncoming(listed, std::vector<ChatRow>(1, muted), now).size(), 1u);
    ChatRow channel = incoming(1, 200, 1);
    channel.kind = ChatKind::Newsletter;
    EXPECT_TRUE(newIncoming(listed, std::vector<ChatRow>(1, channel), now).empty());
    ChatRow archived = incoming(1, 200, 1);
    archived.archived = true;
    EXPECT_TRUE(newIncoming(listed, std::vector<ChatRow>(1, archived), now).empty());
}

// ---- an address-book number as a WhatsApp JID (plan U4 task 3) ------------------

TEST(PhoneMatch, LocalAndInternational)
{
    const std::string me = "79001234567@s.whatsapp.net";
    EXPECT_EQ(internationalDigits("+7 (912) 345-67-89", me), "79123456789");
    EXPECT_EQ(internationalDigits("8 912 345 67 89", me), "79123456789");
    EXPECT_EQ(internationalDigits("0049 30 1234567", me), "49301234567");
    EXPECT_EQ(internationalDigits("912-345-67-89", me), "79123456789");
    EXPECT_EQ(internationalDigits("123", me), "");
    EXPECT_EQ(internationalDigits("030 1234567", "4915112345678@s.whatsapp.net"), "49301234567");
    EXPECT_EQ(userJid("79123456789"), "79123456789@s.whatsapp.net");
}

TEST(Vcard, WhatsAppsCardWithWaidAndEscapes)
{
    std::vector<std::string> phones, digits, emails;
    phones.push_back("+7 900 123-45-67");
    digits.push_back("79001234567");
    phones.push_back("112");
    digits.push_back("");
    emails.push_back("ann@example.com");
    EXPECT_EQ(makeVcard("Ann; Smith, Jr", phones, digits, emails),
              "BEGIN:VCARD\nVERSION:3.0\nN:Ann\\; Smith\\, Jr;;;;\nFN:Ann\\; Smith\\, Jr\n"
              "TEL;type=CELL;type=VOICE;waid=79001234567:+7 900 123-45-67\n"
              "TEL;type=CELL;type=VOICE:112\nEMAIL;type=INTERNET:ann@example.com\nEND:VCARD");
}

TEST(PhoneMatch, BareJid)
{
    EXPECT_EQ(bareJid("79001234567:29@s.whatsapp.net"), "79001234567@s.whatsapp.net");
    EXPECT_EQ(bareJid("79001234567@s.whatsapp.net"), "79001234567@s.whatsapp.net");
    EXPECT_EQ(bareJid("150930:3@lid"), "150930@lid");
    EXPECT_EQ(bareJid(""), "");
}

TEST(PhoneMatch, CallingCodeOf)
{
    EXPECT_EQ(callingCodeOf("79001234567"), "7");
    EXPECT_EQ(callingCodeOf("4915112345678"), "49");
    EXPECT_EQ(callingCodeOf("12015550123"), "1");
    EXPECT_EQ(callingCodeOf(""), "");
}

// The slippy map of LocationPage: Web Mercator in tiles.
TEST(TileMath, CoordinatesToTilesAndBack)
{
    EXPECT_DOUBLE_EQ(tileX(0.0, 0), 0.5);
    EXPECT_NEAR(tileY(0.0, 0), 0.5, 1e-12);
    EXPECT_DOUBLE_EQ(tileX(-180.0, 3), 0.0);
    EXPECT_DOUBLE_EQ(tileX(180.0, 3), 8.0);
    // Moscow's Kremlin at zoom 10: tile 619 / 320 (OSM's own numbering).
    EXPECT_EQ(static_cast<int>(tileX(37.6176, 10)), 619);
    EXPECT_EQ(static_cast<int>(tileY(55.7520, 10)), 320);
    EXPECT_NEAR(tileLon(tileX(37.6176, 16), 16), 37.6176, 1e-9);
    EXPECT_NEAR(tileLat(tileY(55.7520, 16), 16), 55.7520, 1e-9);
    EXPECT_NEAR(tileLat(tileY(-33.8688, 5), 5), -33.8688, 1e-9);
    // The poles are off the map: clamped to its edge.
    EXPECT_NEAR(tileY(90.0, 2), 0.0, 1e-6);
    EXPECT_NEAR(tileY(-90.0, 2), 4.0, 1e-6);
}

TEST(TileMath, WrapsAroundTheDateLine)
{
    EXPECT_EQ(wrapTile(-1, 2), 3);
    EXPECT_EQ(wrapTile(4, 2), 0);
    EXPECT_EQ(wrapTile(5, 3), 5);
    EXPECT_EQ(wrapTile(0, 0), 0);
}

TEST(TileMath, DistanceBetweenPlaces)
{
    EXPECT_DOUBLE_EQ(distanceMetres(55.75, 37.62, 55.75, 37.62), 0.0);
    // A degree of latitude: 111.2 km on a sphere of 6371 km.
    EXPECT_NEAR(distanceMetres(0, 0, 1, 0), 111195, 1);
    // Moscow's Kremlin to St Petersburg's Palace Square: about 634 km.
    EXPECT_NEAR(distanceMetres(55.7520, 37.6176, 59.9390, 30.3158), 634000, 3000);
    // Across the date line, the short way.
    EXPECT_NEAR(distanceMetres(0, 179.9, 0, -179.9), 22239, 1);
}

// The map's tiles (Data/tilequeue): what the screen wants now, nearest first,
// each fetched once at a time, a failed one left alone for a while.
TEST(TileQueue, TakesWhatIsWantedInOrderOnce)
{
    TileQueue q;
    std::vector<TileKey> want;
    want.push_back(TileKey(16, 5, 5));
    want.push_back(TileKey(16, 6, 5));
    q.want(want, 0);
    TileKey k;
    ASSERT_TRUE(q.next(&k));
    EXPECT_TRUE(k == TileKey(16, 5, 5));
    // Wanted again while it is fetched: not twice.
    q.want(want, 0);
    ASSERT_TRUE(q.next(&k));
    EXPECT_TRUE(k == TileKey(16, 6, 5));
    EXPECT_FALSE(q.next(&k));
    // Done, and asked for again (scrolled away and back): fetched again (the
    // loader finds it in its cache).
    q.done(TileKey(16, 5, 5), true, 0);
    q.want(want, 0);
    ASSERT_TRUE(q.next(&k));
    EXPECT_TRUE(k == TileKey(16, 5, 5));
    EXPECT_FALSE(q.next(&k));
}

TEST(TileQueue, WhatLeftTheScreenIsDropped)
{
    TileQueue q;
    std::vector<TileKey> a(1, TileKey(3, 1, 1)), b(1, TileKey(4, 2, 2));
    q.want(a, 0);
    q.want(b, 0);  // another zoom: the first waits no more
    TileKey k;
    ASSERT_TRUE(q.next(&k));
    EXPECT_TRUE(k == TileKey(4, 2, 2));
    EXPECT_FALSE(q.next(&k));
}

TEST(TileQueue, AFailedTileRestsBeforeAnotherTry)
{
    TileQueue q;
    std::vector<TileKey> want(1, TileKey(10, 1, 2));
    q.want(want, 1000);
    TileKey k;
    ASSERT_TRUE(q.next(&k));
    q.done(k, false, 2000);
    q.want(want, 2000 + TileQueue::kRetryMs - 1);
    EXPECT_FALSE(q.next(&k));
    q.want(want, 2000 + TileQueue::kRetryMs);
    EXPECT_TRUE(q.next(&k));
}

// "typing..." in the chat list (modern Metro §6.1): every chat's Presence,
// lapsing on its own when nothing ends it.
TEST(Typing, ComposingThenPaused)
{
    TypingBook book;
    TypingState s;
    EXPECT_TRUE(book.onPresence("a", "", "composing", 1000));
    ASSERT_TRUE(book.stateOf("a", 1000, &s));
    EXPECT_FALSE(s.recording);
    EXPECT_FALSE(book.onPresence("a", "", "composing", 2000));  // the same: no change
    EXPECT_TRUE(book.onPresence("a", "", "paused", 3000));
    EXPECT_FALSE(book.stateOf("a", 3000, &s));
    EXPECT_FALSE(book.onPresence("b", "", "paused", 3000));  // nobody typed there
}

TEST(Typing, RecordingIsNotTyping)
{
    TypingBook book;
    TypingState s;
    book.onPresence("a", "", "recording", 0);
    ASSERT_TRUE(book.stateOf("a", 0, &s));
    EXPECT_TRUE(s.recording);
    EXPECT_TRUE(book.onPresence("a", "", "composing", 10));
    ASSERT_TRUE(book.stateOf("a", 10, &s));
    EXPECT_FALSE(s.recording);
}

TEST(Typing, LapsesAfter25s)
{
    TypingBook book;
    TypingState s;
    book.onPresence("a", "", "composing", 1000);
    EXPECT_TRUE(book.stateOf("a", 1000 + TypingBook::kLapseMs - 1, &s));
    EXPECT_FALSE(book.stateOf("a", 1000 + TypingBook::kLapseMs, &s));
    EXPECT_TRUE(book.expire(1000 + TypingBook::kLapseMs - 1).empty());
    EXPECT_EQ(book.expire(1000 + TypingBook::kLapseMs), std::vector<std::string>(1, "a"));
    EXPECT_TRUE(book.expire(1000 + TypingBook::kLapseMs).empty());
    EXPECT_TRUE(book.empty());
}

TEST(Typing, AvailableEndsIt)
{
    TypingBook book;
    TypingState s;
    book.onPresence("a", "", "composing", 0);
    EXPECT_TRUE(book.onPresence("a", "", "available", 1));
    EXPECT_FALSE(book.stateOf("a", 1, &s));
}

TEST(Typing, GroupKeepsTheParticipant)
{
    TypingBook book;
    TypingState s;
    book.onPresence("g@g.us", "7900@s.whatsapp.net", "composing", 0);
    ASSERT_TRUE(book.stateOf("g@g.us", 0, &s));
    EXPECT_EQ(s.participant, "7900@s.whatsapp.net");
    EXPECT_TRUE(book.onPresence("g@g.us", "7911@s.whatsapp.net", "composing", 5));  // someone else now
    ASSERT_TRUE(book.stateOf("g@g.us", 5, &s));
    EXPECT_EQ(s.participant, "7911@s.whatsapp.net");
}

// A chat on Start (modern Metro §6.1): SecondaryTile ids take letters,
// digits, '.' and '_' only, fewer than 64.
TEST(TileId, SafeAndShort)
{
    EXPECT_EQ(chatTileId("7900@s.whatsapp.net"), "7900_s.whatsapp.net");
    EXPECT_EQ(chatTileId("120363-1@g.us"), "120363_1_g.us");
    EXPECT_EQ(chatTileId(std::string(80, '7')).size(), 63u);
}

// The people tab (modern Metro §6.1): an address-book person is on WhatsApp
// when any of their numbers is a JID sup.db knows.
TEST(PhoneMatch, OnWhatsAppByAnyNumber)
{
    const std::string me = "79001234567@s.whatsapp.net";
    std::vector<std::string> numbers;
    numbers.push_back("8 900 111-22-33");
    numbers.push_back("+7 900 555 00 00");
    std::set<std::string> known;
    known.insert("79005550000@s.whatsapp.net");
    EXPECT_TRUE(onWhatsApp(numbers, me, known));
    std::set<std::string> other;
    other.insert("79009999999@s.whatsapp.net");
    EXPECT_FALSE(onWhatsApp(numbers, me, other));
    EXPECT_FALSE(onWhatsApp(std::vector<std::string>(), me, known));
    known.insert("79001112233@s.whatsapp.net");  // the national one, our country's code before it
    numbers.pop_back();
    EXPECT_TRUE(onWhatsApp(numbers, me, known));
}

// ---- the call screen's palette from the peer's picture (M5 spec §3.1)

namespace {

std::vector<uint8_t> picture(int n, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
{
    std::vector<uint8_t> px;
    for (int i = 0; i < n; ++i)
    {
        px.push_back(b); px.push_back(g); px.push_back(r); px.push_back(a);
    }
    return px;
}

// 16 x 16 of one colour.
std::vector<uint8_t> fill(uint8_t r, uint8_t g, uint8_t b) { return picture(256, r, g, b); }

void put(std::vector<uint8_t> &px, int from, int count, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
{
    for (int i = from; i < from + count; ++i)
    {
        px[i * 4] = b; px[i * 4 + 1] = g; px[i * 4 + 2] = r; px[i * 4 + 3] = a;
    }
}

struct Hsl { double h, s, l; };

Hsl hsl(uint32_t rgb)
{
    const double r = ((rgb >> 16) & 0xFF) / 255.0, g = ((rgb >> 8) & 0xFF) / 255.0, b = (rgb & 0xFF) / 255.0;
    const double mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn;
    Hsl o;
    o.l = (mx + mn) / 2;
    o.s = d == 0 ? 0 : d / (1 - std::fabs(2 * o.l - 1));
    if (d == 0) o.h = 0;
    else if (mx == r) o.h = 60 * std::fmod((g - b) / d + 6, 6.0);
    else if (mx == g) o.h = 60 * ((b - r) / d + 2);
    else o.h = 60 * ((r - g) / d + 4);
    return o;
}

double hueGap(double a, double b)
{
    const double d = std::fabs(a - b);
    return std::min(d, 360 - d);
}

bool palette(const std::vector<uint8_t> &px, uint32_t out[4])
{
    return callPalette(&px[0], 16, int(px.size() / 4 / 16), out);
}

}  // namespace

TEST(CallPalette, GreyHasNone)
{
    uint32_t out[4];
    EXPECT_FALSE(palette(fill(128, 128, 128), out));
    EXPECT_FALSE(palette(fill(0, 0, 0), out));
    EXPECT_FALSE(palette(fill(255, 255, 255), out));
}

TEST(CallPalette, SmallPatchHasNone)
{
    std::vector<uint8_t> px = fill(128, 128, 128);
    put(px, 0, 16, 220, 30, 30);  // 6 %
    uint32_t out[4];
    EXPECT_FALSE(palette(px, out));
}

TEST(CallPalette, TransparentIgnored)
{
    std::vector<uint8_t> px = fill(128, 128, 128);
    put(px, 0, 200, 220, 30, 30, 0);
    uint32_t out[4];
    EXPECT_FALSE(palette(px, out));
}

TEST(CallPalette, HueKept)
{
    uint32_t out[4];
    ASSERT_TRUE(palette(fill(220, 30, 30), out));
    EXPECT_LE(hueGap(hsl(out[2]).h, 0), 10);
    ASSERT_TRUE(palette(fill(30, 80, 220), out));
    EXPECT_LE(hueGap(hsl(out[2]).h, 223), 10);
    ASSERT_TRUE(palette(fill(40, 180, 90), out));
    EXPECT_LE(hueGap(hsl(out[2]).h, 142), 10);
}

TEST(CallPalette, CleanTones)
{
    const double band[4] = { 0.16, 0.22, 0.30, 0.48 };
    const uint8_t colours[3][3] = { { 220, 30, 30 }, { 30, 80, 220 }, { 40, 180, 90 } };
    for (int c = 0; c < 3; ++c)
    {
        uint32_t out[4];
        ASSERT_TRUE(palette(fill(colours[c][0], colours[c][1], colours[c][2]), out));
        for (int i = 0; i < 4; ++i)
        {
            EXPECT_GE(hsl(out[i]).s, 0.8) << c << " " << i;
            EXPECT_NEAR(hsl(out[i]).l, band[i], 0.02) << c << " " << i;
            if (i > 0) EXPECT_GT(hsl(out[i]).l, hsl(out[i - 1]).l);
        }
    }
}

TEST(CallPalette, BrownNotBrown)
{
    uint32_t out[4];
    ASSERT_TRUE(palette(fill(107, 68, 35), out));
    for (int i = 0; i < 2; ++i)
    {
        const double h = hsl(out[i]).h;
        EXPECT_FALSE(h >= 20 && h < 60) << i << " " << h;
    }
    for (int i = 2; i < 4; ++i)
    {
        EXPECT_GE(hsl(out[i]).h, 20) << i;
        EXPECT_LE(hsl(out[i]).h, 40) << i;
        EXPECT_GE(hsl(out[i]).s, 0.8) << i;
    }
}

TEST(CallPalette, MajorityWins)
{
    std::vector<uint8_t> px = fill(30, 80, 220);
    put(px, 0, 102, 220, 30, 30);  // 40 % red, 60 % blue
    uint32_t out[4];
    ASSERT_TRUE(palette(px, out));
    EXPECT_LE(hueGap(hsl(out[2]).h, 223), 10);
}

// ---- our own camera's window over a video call (M5 spec §5)

namespace {

const SelfRoom kRoom = { 19.2, 40, 291.2, 500 };
const double kMagnet = 70.4;

bool stuck(const SelfStick &s, int x, int y) { return s.x == x && s.y == y; }

}  // namespace

TEST(SelfWindow, MiddleGoesToNearestSide)
{
    const SelfStick mid = selfStick(150, 300, kRoom, kMagnet);
    EXPECT_TRUE((mid.x == -1) != (mid.y == -1));
    EXPECT_TRUE(stuck(selfStick(30, 300, kRoom, kMagnet), 0, -1));
    EXPECT_TRUE(stuck(selfStick(280, 200, kRoom, kMagnet), 1, -1));
    EXPECT_TRUE(stuck(selfStick(150, 495, kRoom, kMagnet), -1, 1));
}

TEST(SelfWindow, NearTwoSidesIsCorner)
{
    EXPECT_TRUE(stuck(selfStick(280, 480, kRoom, kMagnet), 1, 1));
    EXPECT_TRUE(stuck(selfStick(25, 50, kRoom, kMagnet), 0, 0));
}

TEST(SelfWindow, PlaceKeepsFreeAxis)
{
    const SelfStick left = { 0, -1 };
    double x = 0, y = 0;
    selfPlace(left, 60, 300, kRoom, &x, &y);
    EXPECT_DOUBLE_EQ(x, 19.2);
    EXPECT_DOUBLE_EQ(y, 300);
}

TEST(SelfWindow, GlideKeepsTheThrowAndNeverPasses)
{
    // A hard throw right: it starts at the finger's speed and stops at its place.
    const SelfGlide g = selfGlide(100, 300, 291.2, 300, 3, 0, 0.014);
    EXPECT_GT(g.omega, 0.014);  // stiffer than the throw's carry
    double x = 0, y = 0, last = 100;
    selfGlideAt(g, 1, &x, &y);
    EXPECT_NEAR(x - 100, 3, 0.1);
    const double end = selfGlideEnd(g);
    for (double t = 0; t <= end + 200; t += 4)
    {
        selfGlideAt(g, t, &x, &y);
        EXPECT_LE(x, 291.2 + 1e-9);
        EXPECT_GE(x, last - 1e-9);  // on, never back
        EXPECT_DOUBLE_EQ(y, 300);
        last = x;
    }
    EXPECT_LT(end, 1000);
}

TEST(SelfWindow, GlideDropsASpeedIntoAHeldSide)
{
    // Already at the right side, thrown further right and down: x stays.
    const SelfGlide g = selfGlide(291.2, 200, 291.2, 396.8, 2, 1, 0.014);
    EXPECT_EQ(g.vx, 0);
    double x = 0, y = 0;
    for (double t = 0; t < 1000; t += 8)
    {
        selfGlideAt(g, t, &x, &y);
        EXPECT_DOUBLE_EQ(x, 291.2);
        EXPECT_LE(y, 396.8 + 1e-9);
    }
}

TEST(SelfWindow, GlideFromRestEases)
{
    const SelfGlide g = selfGlide(19.2, 396.8, 19.2, 496.4, 0, 0, 0.014);
    double x = 0, y0 = 0, y1 = 0;
    selfGlideAt(g, 0, &x, &y0);
    selfGlideAt(g, 16, &x, &y1);
    EXPECT_DOUBLE_EQ(y0, 396.8);
    EXPECT_LT(y1 - y0, 3);  // out of rest, no jump
    EXPECT_GT(selfGlideEnd(g), 300);
}

// ---- the chat's day picker (2026-11-23)

namespace {

MessageDay pickerDay(int y, int m, int d, int count)
{
    // Days since 1970-01-01 of a date (Howard Hinnant's days_from_civil).
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    MessageDay day;
    day.day = era * 146097 + doe - 719468;
    day.firstId = day.day;
    day.count = count;
    return day;
}

}  // namespace

TEST(DayPicker, MonthsHoldTheirDays)
{
    std::vector<MessageDay> days;
    days.push_back(pickerDay(2025, 12, 31, 1));
    days.push_back(pickerDay(2026, 1, 2, 1));
    days.push_back(pickerDay(2026, 1, 30, 1));
    days.push_back(pickerDay(2026, 11, 23, 1));
    const std::vector<PickerMonth> months = pickerMonths(days);
    ASSERT_EQ(months.size(), 3u);
    EXPECT_EQ(months[0].year, 2025);
    EXPECT_EQ(months[0].month, 12);
    EXPECT_EQ(months[1].year, 2026);
    EXPECT_EQ(months[1].month, 1);
    EXPECT_EQ(months[1].first, 1u);
    EXPECT_EQ(months[1].end, 3u);
    EXPECT_EQ(months[2].month, 11);
    EXPECT_EQ(pickerDate(days[2].day).day, 30);
    EXPECT_TRUE(pickerMonths(std::vector<MessageDay>()).empty());
}

TEST(DayPicker, MonthOfADay)
{
    std::vector<MessageDay> days;
    days.push_back(pickerDay(2026, 9, 5, 1));
    days.push_back(pickerDay(2026, 11, 1, 1));
    const std::vector<PickerMonth> months = pickerMonths(days);
    EXPECT_EQ(pickerMonthOf(months, days, pickerDay(2026, 11, 20, 1).day), 1u);
    EXPECT_EQ(pickerMonthOf(months, days, pickerDay(2026, 10, 20, 1).day), 0u);  // none in October: September's
    EXPECT_EQ(pickerMonthOf(months, days, pickerDay(2020, 1, 1, 1).day), 0u);
}

TEST(DayPicker, ReachIsWhatAQuoteReaches)
{
    std::vector<MessageDay> days;
    days.push_back(pickerDay(2026, 1, 1, 1000));
    days.push_back(pickerDay(2026, 1, 2, 600));
    days.push_back(pickerDay(2026, 1, 3, 100));
    // 50 in the window: day 2 lies 650 away, day 1 1650.
    const std::vector<bool> reach = pickerReach(days, 50, 1500);
    EXPECT_FALSE(reach[0]);
    EXPECT_TRUE(reach[1]);
    EXPECT_TRUE(reach[2]);
    EXPECT_TRUE(pickerReach(days, 200, 1500)[0]);
}

TEST(SelfWindow, FollowsControls)
{
    const SelfRoom shown = selfRoom(400, 666, 89.6, 150.4, 19.2, 40, 560, 12.8);
    const SelfRoom hidden = selfRoom(400, 666, 89.6, 150.4, 19.2, 40, -1, 12.8);
    EXPECT_NEAR(shown.bottom, 396.8, 1e-9);
    EXPECT_NEAR(hidden.bottom, 496.4, 1e-9);
    EXPECT_NEAR(shown.left, 19.2, 1e-9);
    EXPECT_NEAR(shown.right, 291.2, 1e-9);
    EXPECT_NEAR(shown.top, 40, 1e-9);
    const SelfStick corner = selfStart();
    EXPECT_TRUE(stuck(corner, 1, 1));
    double x = 0, y = 0;
    selfPlace(corner, 0, 0, shown, &x, &y);
    EXPECT_NEAR(y, 396.8, 1e-9);
    selfPlace(corner, 0, 0, hidden, &x, &y);
    EXPECT_NEAR(y, 496.4, 1e-9);
    const SelfStick free = { 1, -1 };
    selfPlace(free, 0, 450, shown, &x, &y);
    EXPECT_NEAR(y, 396.8, 1e-9);
}
