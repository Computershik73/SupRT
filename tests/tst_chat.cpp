// Sup/Data on the host, the chat's half (plan U3): the message window, the
// bubbles' grouping, emoji pieces, rich text and a bubble's time - plain
// C++11 like the rest of app_data, tested apart from XAML.

#include <stdint.h>

#include <string>
#include <chrono>
#include <cmath>
#include <vector>

#include <gtest/gtest.h>

#include "Data/bubblelayout.h"
#include "Data/viewerclose.h"
#include "Data/annexb.h"
#include "Data/calllog.h"
#include "Data/callview.h"
#include "Data/resample.h"
#include "Data/tones.h"
#include "Data/chattime.h"
#include "Data/emoji.h"
#include "Data/mediabutton.h"
#include "Data/mediagroup.h"
#include "Data/messagewindow.h"
#include "Data/preview.h"
#include "Data/richtext.h"

using namespace sup::data;

namespace {

MessageRow row(int64_t id, int64_t ts, bool fromMe = false)
{
    MessageRow r;
    r.id = id;
    r.ts = ts;
    r.fromMe = fromMe;
    return r;
}

MessagesResult result(int64_t from, int64_t count, bool reachedStart = false, int64_t epoch = 1)
{
    MessagesResult r;
    r.chatId = 7;
    r.epoch = epoch;
    r.seq = 100;
    r.reachedStart = reachedStart;
    for (int64_t i = 0; i < count; ++i)
        r.rows.push_back(row(from + i, (from + i) * 1000));
    return r;
}

bool same(const WindowOp &op, WindowOp::Kind kind, int index, int count)
{
    return op.kind == kind && op.index == index && op.count == count;
}

} // namespace

TEST(MessageWindow, LatestResets)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    w.applyLatest(result(1, 3, true), &ops);
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_EQ(ops[0].kind, WindowOp::Reset);
    ASSERT_EQ(w.rows().size(), 3u);
    EXPECT_EQ(w.rows()[0].id, 1);
    EXPECT_TRUE(w.atStart());
    EXPECT_EQ(w.chatId(), 7);
    EXPECT_EQ(w.seq(), 100);
    EXPECT_EQ(w.epoch(), 1);
}

TEST(MessageWindow, OlderPrepends)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    w.applyLatest(result(51, 50), &ops);
    ops.clear();
    EXPECT_TRUE(w.applyOlder(result(1, 50), &ops));
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_TRUE(same(ops[0], WindowOp::Insert, 0, 50));
    ASSERT_EQ(w.rows().size(), 100u);
    EXPECT_EQ(w.rows()[0].id, 1);
    EXPECT_EQ(w.rows()[99].id, 100);
    ops.clear();
    EXPECT_FALSE(w.applyOlder(result(1, 5, false, 2), &ops));  // a logout in between: start again
}

TEST(MessageWindow, ChangedAppendsAndTrims)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    w.applyLatest(result(1, 500, true), &ops);
    ops.clear();
    EXPECT_TRUE(w.applyChanged(result(501, 2), &ops));
    ASSERT_EQ(ops.size(), 3u);
    EXPECT_TRUE(same(ops[0], WindowOp::Insert, 500, 1));
    EXPECT_TRUE(same(ops[1], WindowOp::Insert, 501, 1));
    EXPECT_TRUE(same(ops[2], WindowOp::Remove, 0, 2));
    ASSERT_EQ(w.rows().size(), 500u);
    EXPECT_EQ(w.rows()[0].id, 3);
    EXPECT_EQ(w.rows()[499].id, 502);
    EXPECT_FALSE(w.atStart());
}

// Modern Metro M3: away from the bottom (a quote or a search read far back)
// the oldest are kept; the bound comes back with the next change at the bottom.
TEST(MessageWindow, HeldOldestAreNotTrimmed)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    w.applyLatest(result(1, 500, true), &ops);
    w.holdOldest(true);
    ops.clear();
    EXPECT_TRUE(w.applyChanged(result(501, 2), &ops));
    ASSERT_EQ(ops.size(), 2u);
    EXPECT_EQ(w.rows().size(), 502u);
    EXPECT_TRUE(w.atStart());
    w.holdOldest(false);
    ops.clear();
    EXPECT_TRUE(w.applyChanged(result(503, 1), &ops));
    ASSERT_EQ(ops.size(), 2u);
    EXPECT_TRUE(same(ops[1], WindowOp::Remove, 0, 3));
    EXPECT_EQ(w.rows().size(), 500u);
}

TEST(MessageWindow, ChangedUpdatesInPlace)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    w.applyLatest(result(1, 3), &ops);
    ops.clear();
    MessagesResult r = result(2, 1);
    r.rows[0].status = MsgStatus::Delivered;
    EXPECT_TRUE(w.applyChanged(r, &ops));
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_TRUE(same(ops[0], WindowOp::Update, 1, 1));
    EXPECT_EQ(w.rows()[1].status, MsgStatus::Delivered);
}

TEST(MessageWindow, HiddenRemoved)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    w.applyLatest(result(1, 3), &ops);
    ops.clear();
    MessagesResult r = result(2, 1);
    r.rows[0].flags = kHidden;
    MessagesResult gone = result(9, 1);
    gone.rows[0].flags = kHidden;
    r.rows.push_back(gone.rows[0]);
    EXPECT_TRUE(w.applyChanged(r, &ops));
    ASSERT_EQ(ops.size(), 1u);  // the one never shown: nothing
    EXPECT_TRUE(same(ops[0], WindowOp::Remove, 1, 1));
    ASSERT_EQ(w.rows().size(), 2u);
    EXPECT_EQ(w.rows()[1].id, 3);
}

TEST(MessageWindow, OlderThanWindowSkippedUnlessAtStart)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    w.applyLatest(result(10, 3), &ops);
    ops.clear();
    MessagesResult old;
    old.chatId = 7;
    old.epoch = 1;
    old.seq = 101;
    old.rows.push_back(row(5, 5000));
    EXPECT_TRUE(w.applyChanged(old, &ops));
    EXPECT_TRUE(ops.empty());  // it shows up when scrolled to

    MessageWindow start;
    start.applyLatest(result(10, 3, true), &ops);
    ops.clear();
    old.rows[0] = row(5, 10000);  // the first one's time: before it by id
    EXPECT_TRUE(start.applyChanged(old, &ops));
    ASSERT_EQ(ops.size(), 1u);
    EXPECT_TRUE(same(ops[0], WindowOp::Insert, 0, 1));
    EXPECT_EQ(start.rows()[0].id, 5);
    EXPECT_EQ(start.seq(), 101);
}

TEST(MessageWindow, NextOlderAsksPhoneOncePer10s)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    EXPECT_EQ(w.nextOlder(1000), MessageWindow::Older::Nothing);  // nothing loaded yet
    w.applyLatest(result(1, 50), &ops);
    EXPECT_EQ(w.nextOlder(1000), MessageWindow::Older::Query);
    w.applyLatest(result(1, 3, true), &ops);
    EXPECT_EQ(w.nextOlder(20000), MessageWindow::Older::AskPhone);
    EXPECT_EQ(w.nextOlder(29999), MessageWindow::Older::Nothing);
    EXPECT_EQ(w.nextOlder(30000), MessageWindow::Older::AskPhone);
}

TEST(MessageWindow, IndexOf)
{
    MessageWindow w;
    std::vector<WindowOp> ops;
    w.applyLatest(result(1, 3), &ops);
    EXPECT_EQ(w.indexOf(2), 1);
    EXPECT_EQ(w.indexOf(42), -1);
}

// ---- bubble layout (WhatsApp 2.16's MessageViewModel, x0.8) -----------------

namespace {

MessageRow in(const char *sender = "")
{
    MessageRow r;
    r.senderJid = sender;
    return r;
}

MessageRow ours()
{
    MessageRow r;
    r.fromMe = true;
    return r;
}

} // namespace

TEST(BubbleLayout, PeerRunInOneToOne)
{
    std::vector<MessageRow> rows;
    rows.push_back(in());
    rows.push_back(in());
    rows.push_back(ours());
    rows.push_back(ours());
    rows.push_back(ours());
    const std::vector<Grouped> g = groupPositions(rows, false);
    ASSERT_EQ(g.size(), 5u);
    EXPECT_EQ(g[0], Grouped::Top);
    EXPECT_EQ(g[1], Grouped::Bottom);
    EXPECT_EQ(g[2], Grouped::Top);
    EXPECT_EQ(g[3], Grouped::Middle);
    EXPECT_EQ(g[4], Grouped::Bottom);
}

TEST(BubbleLayout, GroupRunsBySender)
{
    std::vector<MessageRow> rows;
    rows.push_back(in("a@s.whatsapp.net"));
    rows.push_back(in("a@s.whatsapp.net"));
    rows.push_back(in("b@s.whatsapp.net"));
    rows.push_back(in("a@s.whatsapp.net"));
    rows.push_back(ours());
    rows.push_back(ours());
    rows.push_back(in(""));  // an author not known: never joined
    rows.push_back(in(""));
    const std::vector<Grouped> g = groupPositions(rows, true);
    EXPECT_EQ(g[0], Grouped::Top);
    EXPECT_EQ(g[1], Grouped::Bottom);
    EXPECT_EQ(g[2], Grouped::None);
    EXPECT_EQ(g[3], Grouped::None);
    EXPECT_EQ(g[4], Grouped::Top);
    EXPECT_EQ(g[5], Grouped::Bottom);
    EXPECT_EQ(g[6], Grouped::None);
    EXPECT_EQ(g[7], Grouped::None);
}

TEST(BubbleLayout, MarginsIncoming)
{
    BubbleLayout top = bubbleLayout(in(), Grouped::Top, false);
    EXPECT_FALSE(top.outgoing);
    // The gap above, as ours: both sides follow each other evenly.
    EXPECT_DOUBLE_EQ(top.marginTop, 14.4);
    EXPECT_DOUBLE_EQ(top.marginBottom, 0);
    EXPECT_TRUE(top.tail);
    BubbleLayout middle = bubbleLayout(in(), Grouped::Middle, false);
    EXPECT_DOUBLE_EQ(middle.marginTop, 4.8);
    EXPECT_FALSE(middle.tail);
    BubbleLayout none = bubbleLayout(in(), Grouped::None, false);
    EXPECT_DOUBLE_EQ(none.marginTop, 14.4);
    EXPECT_TRUE(none.tail);
    BubbleLayout bottom = bubbleLayout(in(), Grouped::Bottom, false);
    EXPECT_DOUBLE_EQ(bottom.marginTop, 4.8);
    EXPECT_DOUBLE_EQ(bottom.marginBottom, 0);
    EXPECT_FALSE(bottom.tail);
    EXPECT_STREQ(mediaWordKey(MsgType::Image), "MediaImage");
    EXPECT_STREQ(mediaWordKey(MsgType::Voice), "SupVoiceMessage");
    EXPECT_EQ(mediaWordKey(MsgType::Text), nullptr);
    const char *key = nullptr;
    std::string rest = "x";
    EXPECT_TRUE(corePreviewWord("Voice message", &key, &rest));
    EXPECT_STREQ(key, "SupVoiceMessage");
    EXPECT_TRUE(rest.empty());
    EXPECT_TRUE(corePreviewWord("Photo: at the sea", &key, &rest));
    EXPECT_STREQ(key, "MediaImage");
    EXPECT_EQ(rest, "at the sea");
    EXPECT_FALSE(corePreviewWord("Photos of you", &key, &rest));
    EXPECT_FALSE(corePreviewWord("hello", &key, &rest));
}

TEST(BubbleLayout, MarginsOutgoing)
{
    BubbleLayout bottom = bubbleLayout(ours(), Grouped::Bottom, false);
    EXPECT_TRUE(bottom.outgoing);
    EXPECT_DOUBLE_EQ(bottom.marginTop, 4.8);
    EXPECT_DOUBLE_EQ(bottom.marginBottom, 0);
    EXPECT_TRUE(bottom.tail);
    BubbleLayout middle = bubbleLayout(ours(), Grouped::Middle, false);
    EXPECT_DOUBLE_EQ(middle.marginTop, 4.8);
    EXPECT_FALSE(middle.tail);
    BubbleLayout none = bubbleLayout(ours(), Grouped::None, false);
    EXPECT_DOUBLE_EQ(none.marginTop, 14.4);
    EXPECT_TRUE(none.tail);
    BubbleLayout top = bubbleLayout(ours(), Grouped::Top, false);
    EXPECT_DOUBLE_EQ(top.marginTop, 14.4);
    EXPECT_FALSE(top.tail);
}

TEST(BubbleLayout, HeaderOnlyFirstIncomingInGroup)
{
    BubbleLayout first = bubbleLayout(in("a@s.whatsapp.net"), Grouped::Top, true);
    EXPECT_TRUE(first.header);
    EXPECT_DOUBLE_EQ(first.contentTop, 0);
    EXPECT_TRUE(bubbleLayout(in("a@s.whatsapp.net"), Grouped::None, true).header);
    BubbleLayout next = bubbleLayout(in("a@s.whatsapp.net"), Grouped::Bottom, true);
    EXPECT_FALSE(next.header);
    EXPECT_DOUBLE_EQ(next.contentTop, 8);
    EXPECT_FALSE(bubbleLayout(in(), Grouped::None, false).header);
    EXPECT_FALSE(bubbleLayout(ours(), Grouped::None, true).header);
}

TEST(BubbleLayout, RegroupAfterRemove)
{
    std::vector<MessageRow> rows;
    rows.push_back(in("a@s.whatsapp.net"));
    rows.push_back(in("a@s.whatsapp.net"));
    rows.push_back(in("a@s.whatsapp.net"));
    EXPECT_EQ(groupPositions(rows, true)[1], Grouped::Middle);
    rows.erase(rows.begin() + 1);
    const std::vector<Grouped> g = groupPositions(rows, true);
    EXPECT_EQ(g[0], Grouped::Top);
    EXPECT_EQ(g[1], Grouped::Bottom);
}

// ---- the message menu (Sup's MessageModel::actions) ------------------------------

TEST(MessageMenu, RevokeOursOnTheServerWithin60Hours)
{
    const int64_t now = 1800000000000LL, hour = 3600 * 1000LL;
    MessageRow r = row(1, now - 59 * hour, true);
    r.status = MsgStatus::Delivered;
    EXPECT_TRUE(canRevoke(r, now));
    r.ts = now - 61 * hour;
    EXPECT_FALSE(canRevoke(r, now));       // too old
    r.ts = now - hour;
    r.status = MsgStatus::Pending;
    EXPECT_FALSE(canRevoke(r, now));       // not on the server yet
    r.status = MsgStatus::Read;
    r.flags = kRevoked;
    EXPECT_FALSE(canRevoke(r, now));       // deleted already
    MessageRow theirs = row(2, now - hour, false);
    theirs.status = MsgStatus::Delivered;
    EXPECT_FALSE(canRevoke(theirs, now));  // not ours
}

// ---- emoji pieces (UTS #51) ---------------------------------------------------

namespace {

std::wstring piece(const std::wstring &text, const TextPiece &p)
{
    return text.substr(p.begin, p.end - p.begin);
}

} // namespace

TEST(BubbleLayout, GroupIncomingTailBelowWithThePicture)
{
    MessageRow theirs;
    theirs.fromMe = false;
    const BubbleLayout top = bubbleLayout(theirs, Grouped::Top, true);
    EXPECT_TRUE(top.header);
    EXPECT_FALSE(top.tail);
    EXPECT_FALSE(top.avatar);
    const BubbleLayout bottom = bubbleLayout(theirs, Grouped::Bottom, true);
    EXPECT_TRUE(bottom.tail);
    EXPECT_TRUE(bottom.tailBelow);
    EXPECT_TRUE(bottom.avatar);
    EXPECT_FALSE(bottom.header);
    const BubbleLayout alone = bubbleLayout(theirs, Grouped::None, true);
    EXPECT_TRUE(alone.tail && alone.avatar && alone.header);
    const BubbleLayout direct = bubbleLayout(theirs, Grouped::Top, false);  // 1:1 as 2.16
    EXPECT_TRUE(direct.tail);
    EXPECT_FALSE(direct.tailBelow);
    EXPECT_FALSE(direct.avatar);
}

// ---- the feed's layout (modern Metro M3) ------------------------------------

namespace {

const int64_t kM3Now = 1794657600000LL;  // 2026-11-14 12:00 UTC
const int64_t kH = 3600 * 1000LL;
const int64_t kMsk = 3 * kH;

MessageRow photo(const char *album, bool fromMe = false, const char *sender = "")
{
    MessageRow r;
    r.type = MsgType::Image;
    r.album = album;
    r.fromMe = fromMe;
    r.senderJid = sender;
    return r;
}

} // namespace

TEST(DayStarts, FirstAndEachNewLocalDay)
{
    // 23:50, 00:10, 00:20 at UTC+3.
    std::vector<MessageRow> rows;
    rows.push_back(row(1, 1794603000000LL));
    rows.push_back(row(2, 1794603000000LL + 20 * 60000));
    rows.push_back(row(3, 1794603000000LL + 30 * 60000));
    const std::vector<bool> d = dayStarts(rows, kMsk);
    ASSERT_EQ(d.size(), 3u);
    EXPECT_TRUE(d[0]);
    EXPECT_TRUE(d[1]);
    EXPECT_FALSE(d[2]);
    EXPECT_FALSE(dayStarts(rows, 0)[1]);  // at UTC all three are one day
}

TEST(DayStarts, CallsCount)
{
    std::vector<MessageRow> rows;
    MessageRow call = row(-1, kM3Now - 30 * kH);
    call.call = true;
    rows.push_back(call);
    rows.push_back(row(1, kM3Now));
    const std::vector<bool> d = dayStarts(rows, kMsk);
    EXPECT_TRUE(d[0]);
    EXPECT_TRUE(d[1]);
}

TEST(DayTitle, Styles)
{
    EXPECT_EQ(dayTitleStyle(kM3Now - kH, kM3Now, kMsk), DayTitleStyle::Today);
    EXPECT_EQ(dayTitleStyle(kM3Now - 24 * kH, kM3Now, kMsk), DayTitleStyle::Yesterday);
    EXPECT_EQ(dayTitleStyle(kM3Now - 3 * 24 * kH, kM3Now, kMsk), DayTitleStyle::Weekday);
    EXPECT_EQ(dayTitleStyle(kM3Now - 20 * 24 * kH, kM3Now, kMsk), DayTitleStyle::Date);
    EXPECT_EQ(dayTitleStyle(kM3Now - 400 * 24 * kH, kM3Now, kMsk), DayTitleStyle::DateYear);
    // 2025-12-31 seen on 2026-01-02: the year is said, though it is days ago.
    const int64_t jan2 = 1767355200000LL;  // 2026-01-02 12:00 UTC
    EXPECT_EQ(dayTitleStyle(jan2 - 2 * 24 * kH, jan2, kMsk), DayTitleStyle::Weekday);
    EXPECT_EQ(dayTitleStyle(jan2 - 9 * 24 * kH, jan2, kMsk), DayTitleStyle::DateYear);
}

TEST(Album, FourMakeAMosaic)
{
    std::vector<MessageRow> rows(4, photo("A"));
    rows.insert(rows.begin(), row(0, 0));
    const std::vector<AlbumRole> a = albumRoles(rows, 4);
    ASSERT_EQ(a.size(), 5u);
    EXPECT_EQ(a[0], AlbumRole::None);
    EXPECT_EQ(a[1], AlbumRole::Member);
    EXPECT_EQ(a[3], AlbumRole::Member);
    EXPECT_EQ(a[4], AlbumRole::Head);
}

TEST(Album, ThreeStayApart)
{
    const std::vector<MessageRow> rows(3, photo("A"));
    for (AlbumRole r : albumRoles(rows, 4))
        EXPECT_EQ(r, AlbumRole::None);
}

TEST(Album, BrokenByAnotherSender)
{
    std::vector<MessageRow> rows(2, photo("A", false, "a@s.whatsapp.net"));
    rows.push_back(photo("A", false, "b@s.whatsapp.net"));
    rows.push_back(photo("A", false, "a@s.whatsapp.net"));
    rows.push_back(photo("A", false, "a@s.whatsapp.net"));
    for (AlbumRole r : albumRoles(rows, 4))
        EXPECT_EQ(r, AlbumRole::None);
    rows.assign(4, photo("A"));
    rows.push_back(photo("B"));
    const std::vector<AlbumRole> a = albumRoles(rows, 4);
    EXPECT_EQ(a[3], AlbumRole::Head);
    EXPECT_EQ(a[4], AlbumRole::None);
}

TEST(Album, RevokedOrTextLeavesIt)
{
    std::vector<MessageRow> rows(4, photo("A"));
    rows[1].flags = kRevoked;
    for (AlbumRole r : albumRoles(rows, 4))
        EXPECT_EQ(r, AlbumRole::None);
    rows.assign(4, photo("A"));
    rows[2].type = MsgType::Text;
    for (AlbumRole r : albumRoles(rows, 4))
        EXPECT_EQ(r, AlbumRole::None);
    rows.assign(4, photo("A"));
    rows[0].type = MsgType::Video;
    EXPECT_EQ(albumRoles(rows, 4)[3], AlbumRole::Head);
}

// The folded members of an album leave its holder the run's start and the
// day's title they had (the reviewer's finding: an incoming album lost its
// tail, a group's its author, an album opening a day its "today").
TEST(Album, HolderTakesTheRunsStartAndTheDay)
{
    std::vector<MessageRow> rows;
    rows.push_back(row(1, 1000, true));  // ours, then their album of four
    for (int i = 0; i < 4; ++i)
        rows.push_back(photo("A"));
    std::vector<Grouped> g = groupPositions(rows, false);
    std::vector<bool> days(rows.size(), false);
    days[1] = true;  // the album's first photo opens a day
    foldAlbumPlaces(albumRoles(rows, 4), &g, &days);
    EXPECT_EQ(g[4], Grouped::None);  // alone: it starts and ends its run
    EXPECT_TRUE(days[4]);
    // Followed by one more of theirs: the holder starts a run, not ends it.
    rows.push_back(photo(""));
    g = groupPositions(rows, false);
    days.assign(rows.size(), false);
    foldAlbumPlaces(albumRoles(rows, 4), &g, &days);
    EXPECT_EQ(g[4], Grouped::Top);
    EXPECT_FALSE(days[4]);
}

TEST(BubbleLayout, ADayEndsARun)
{
    std::vector<MessageRow> rows(4, ours());
    std::vector<bool> days(4, false);
    days[0] = days[2] = true;
    const std::vector<Grouped> g = groupPositions(rows, false, &days);
    EXPECT_EQ(g[0], Grouped::Top);
    EXPECT_EQ(g[1], Grouped::Bottom);  // the day's last: its tail
    EXPECT_EQ(g[2], Grouped::Top);
    EXPECT_EQ(g[3], Grouped::Bottom);
}

TEST(Emoji, SegmentsZwjAndFlags)
{
    // a 👨‍👩‍👧 b 🇷🇺🏳️‍🌈
    const std::wstring text = L"a \xD83D\xDC68\x200D\xD83D\xDC69\x200D\xD83D\xDC67 b "
                              L"\xD83C\xDDF7\xD83C\xDDFA\xD83C\xDFF3\xFE0F\x200D\xD83C\xDF08";
    const std::vector<TextPiece> p = splitEmoji(text);
    ASSERT_EQ(p.size(), 4u);
    EXPECT_FALSE(p[0].emoji);
    EXPECT_EQ(piece(text, p[0]), L"a ");
    EXPECT_TRUE(p[1].emoji);
    EXPECT_EQ(p[1].end - p[1].begin, 8u);
    EXPECT_FALSE(p[2].emoji);
    EXPECT_EQ(piece(text, p[2]), L" b ");
    EXPECT_TRUE(p[3].emoji);
    EXPECT_EQ(p[3].end, text.size());
}

TEST(Emoji, KeycapsTakeTheFontsPrivateCodes)
{
    // 1️⃣ #⃣ 🇷🇺 *️⃣ - and a lone digit stays itself
    EXPECT_EQ(emojiFontText(L"1\xFE0F\x20E3#\x20E3\xD83C\xDDF7\xD83C\xDDFA*\xFE0F\x20E3"),
              std::wstring(L"\xE101\xE10A\xD83C\xDDF7\xD83C\xDDFA\xE10B"));
    EXPECT_EQ(emojiFontText(L"7"), L"7");
}

TEST(Emoji, PreviousCharacterTakesWholeSequences)
{
    // "ab" + family (8 units) + flag (4) + surrogate pair
    const std::wstring s = L"ab\xD83D\xDC68\x200D\xD83D\xDC69\x200D\xD83D\xDC67\xD83C\xDDF7\xD83C\xDDFA\xD83D\xDE00";
    EXPECT_EQ(previousCharacter(s, s.size()), 14u);  // the grinning face, both halves
    EXPECT_EQ(previousCharacter(s, 14), 10u);         // the flag pair
    EXPECT_EQ(previousCharacter(s, 10), 2u);          // the family
    EXPECT_EQ(previousCharacter(s, 2), 1u);
    EXPECT_EQ(previousCharacter(s, 0), 0u);
    EXPECT_EQ(previousCharacter(s, 5), 2u);           // inside the family: from its start
}

TEST(Emoji, TextStyleStaysText)
{
    const std::wstring plain = L"\xA9 \x2642 1 \x2764";  // © ♂ 1 ❤
    const std::vector<TextPiece> p = splitEmoji(plain);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_FALSE(p[0].emoji);
    EXPECT_EQ(p[0].end, plain.size());

    // ❤️ 1️⃣ 🤦‍♂️
    const std::wstring styled = L"\x2764\xFE0F 1\xFE0F\x20E3 \xD83E\xDD26\x200D\x2642\xFE0F";
    const std::vector<TextPiece> q = splitEmoji(styled);
    ASSERT_EQ(q.size(), 5u);
    EXPECT_TRUE(q[0].emoji);
    EXPECT_EQ(piece(styled, q[0]), L"\x2764\xFE0F");
    EXPECT_FALSE(q[1].emoji);
    EXPECT_TRUE(q[2].emoji);
    EXPECT_EQ(piece(styled, q[2]), L"1\xFE0F\x20E3");
    EXPECT_FALSE(q[3].emoji);
    EXPECT_TRUE(q[4].emoji);
    EXPECT_EQ(piece(styled, q[4]), L"\xD83E\xDD26\x200D\x2642\xFE0F");
}

TEST(Emoji, SkinToneJoins)
{
    const std::wstring text = L"\xD83D\xDC4D\xD83C\xDFFD";  // 👍🏽
    const std::vector<TextPiece> p = splitEmoji(text);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_TRUE(p[0].emoji);
    EXPECT_EQ(p[0].end - p[0].begin, 4u);
}

TEST(Emoji, BrokenSurrogatesAreText)
{
    const std::wstring text = L"x\xD83Dy\xDC4D";
    const std::vector<TextPiece> p = splitEmoji(text);
    ASSERT_EQ(p.size(), 1u);
    EXPECT_FALSE(p[0].emoji);
}

TEST(Emoji, LargeEmoji)
{
    EXPECT_EQ(largeEmojiCount(L"\xD83D\xDE00"), 1);                                           // 😀
    EXPECT_EQ(largeEmojiCount(L"\xD83D\xDE00 \xD83D\xDC4D\xD83C\xDFFD \xD83C\xDDF7\xD83C\xDDFA"), 3);
    EXPECT_EQ(largeEmojiCount(L"\xD83D\xDE00\xD83D\xDE00\xD83D\xDE00\xD83D\xDE00"), 0);
    EXPECT_EQ(largeEmojiCount(L"\xD83D\xDE00 a"), 0);
    EXPECT_EQ(largeEmojiCount(L"\x2642"), 0);  // text style alone
    EXPECT_EQ(largeEmojiCount(L""), 0);
}

// ---- rich text (WhatsApp's markers, LinkDetector's links) --------------------

namespace {

std::wstring spanText(const RichText &r, const RichSpan &s)
{
    return r.text.substr(s.begin, s.end - s.begin);
}

// The span covering text offset `at`.
const RichSpan *spanAt(const RichText &r, size_t at)
{
    for (size_t i = 0; i < r.spans.size(); ++i)
        if (r.spans[i].begin <= at && at < r.spans[i].end) return &r.spans[i];
    return nullptr;
}

} // namespace

TEST(RichText, BoldItalicStrikeMono)
{
    const RichText r = parseRichText(L"*a* _b_ ~c~ ```d```");
    EXPECT_EQ(r.text, L"a b c d");
    EXPECT_EQ(spanAt(r, 0)->formats, kBold);
    EXPECT_EQ(spanAt(r, 1)->formats, 0);
    EXPECT_EQ(spanAt(r, 2)->formats, kItalic);
    EXPECT_EQ(spanAt(r, 4)->formats, kStrike);
    EXPECT_EQ(spanAt(r, 6)->formats, kMono);
    ASSERT_FALSE(r.spans.empty());
    EXPECT_EQ(r.spans.front().begin, 0u);
    EXPECT_EQ(r.spans.back().end, r.text.size());
}

TEST(RichText, Nested)
{
    const RichText r = parseRichText(L"*_both_*");
    EXPECT_EQ(r.text, L"both");
    EXPECT_EQ(spanAt(r, 0)->formats, kBold | kItalic);
}

TEST(RichText, MarkersNeedBoundaries)
{
    const wchar_t *const plain[] = {L"2*3*4", L"snake_case_name", L"* a*", L"*a *", L"a*b*", L"*a\nb*", L"**"};
    for (size_t i = 0; i < sizeof(plain) / sizeof(plain[0]); ++i)
    {
        const RichText r = parseRichText(plain[i]);
        EXPECT_EQ(r.text, plain[i]);
        for (size_t s = 0; s < r.spans.size(); ++s)
            EXPECT_EQ(r.spans[s].formats, 0) << i;
    }
    EXPECT_EQ(parseRichText(L"(*yes*)").text, L"(yes)");
}

TEST(RichText, Links)
{
    const RichText r = parseRichText(L"see example.com/a?b=1, mail me@x.org and http://Q.io.");
    const size_t site = r.text.find(L"example.com");
    const RichSpan *a = spanAt(r, site);
    ASSERT_NE(a, nullptr);
    EXPECT_EQ(a->formats, kLink);
    EXPECT_EQ(spanText(r, *a), L"example.com/a?b=1");
    EXPECT_EQ(a->uri, L"http://example.com/a?b=1");
    const RichSpan *mail = spanAt(r, r.text.find(L"me@x.org"));
    ASSERT_NE(mail, nullptr);
    EXPECT_EQ(spanText(r, *mail), L"me@x.org");
    EXPECT_EQ(mail->uri, L"mailto:me@x.org");
    const RichSpan *web = spanAt(r, r.text.find(L"http://"));
    ASSERT_NE(web, nullptr);
    EXPECT_EQ(spanText(r, *web), L"http://Q.io");
    EXPECT_EQ(web->uri, L"http://Q.io");
    EXPECT_EQ(spanAt(r, r.text.find(L"mail "))->formats, 0);
}

TEST(RichText, NotLinks)
{
    const wchar_t *const plain[] = {L"file.txt", L"v1.2.3", L"a.b", L"me@host", L"x.comm"};
    for (size_t i = 0; i < sizeof(plain) / sizeof(plain[0]); ++i)
    {
        const RichText r = parseRichText(plain[i]);
        for (size_t s = 0; s < r.spans.size(); ++s)
            EXPECT_EQ(r.spans[s].formats, 0) << i;
    }
}

TEST(RichText, LinkInsideBoldKeepsBoth)
{
    const RichText r = parseRichText(L"*see x.com*");
    EXPECT_EQ(r.text, L"see x.com");
    EXPECT_EQ(spanAt(r, 0)->formats, kBold);
    const RichSpan *link = spanAt(r, 4);
    ASSERT_NE(link, nullptr);
    EXPECT_EQ(link->formats, kBold | kLink);
    EXPECT_EQ(link->uri, L"http://x.com");
}

TEST(RichText, MarkersInsideLinksStay)
{
    const RichText r = parseRichText(L"http://a.com/x_y_z ok");
    EXPECT_EQ(r.text, L"http://a.com/x_y_z ok");
    EXPECT_EQ(spanText(r, *spanAt(r, 0)), L"http://a.com/x_y_z");
}

TEST(RichText, LongWordNoBackTracking)
{
    std::wstring text = L"*";
    for (int i = 0; i < 2000; ++i)
        text += L"a *";
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    const RichText r = parseRichText(text);
    const long long ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    EXPECT_LT(ms, 50);
    EXPECT_EQ(r.text.size(), text.size());
}

// ---- a bubble's time, last seen, file sizes --------------------------------

namespace {

const int64_t kHourMs = 3600 * 1000;
const int64_t kDayMs = 24 * kHourMs;
// 2026-10-24 12:00 UTC, in a zone 3 hours east.
const int64_t kNow = 1792843200000LL;
const int64_t kOffset = 3 * kHourMs;

} // namespace

TEST(BubbleTime, SameDayIsTime)
{
    const BubbleTimeStyle s = bubbleTimeStyle(kNow - 5 * kHourMs, kNow, kOffset);
    EXPECT_EQ(s.date, ChatTimeStyle::Time);
    EXPECT_FALSE(s.withTime);
}

TEST(BubbleTime, OlderAddsTime)
{
    BubbleTimeStyle s = bubbleTimeStyle(kNow - 3 * kDayMs, kNow, kOffset);
    EXPECT_EQ(s.date, ChatTimeStyle::Weekday);
    EXPECT_TRUE(s.withTime);
    s = bubbleTimeStyle(kNow - 20 * kDayMs, kNow, kOffset);
    EXPECT_EQ(s.date, ChatTimeStyle::ShortDate);
    EXPECT_TRUE(s.withTime);
    s = bubbleTimeStyle(kNow - 40 * kDayMs, kNow, kOffset);
    EXPECT_EQ(s.date, ChatTimeStyle::FullDate);
    EXPECT_TRUE(s.withTime);
}

TEST(LastSeen, TodayYesterdayThenDates)
{
    // local now 15:00: 16 hours ago is yesterday 23:00, 14 hours ago today 01:00
    EXPECT_EQ(lastSeenStyle(kNow - 14 * kHourMs, kNow, kOffset).day, LastSeenDay::Today);
    EXPECT_EQ(lastSeenStyle(kNow - 16 * kHourMs, kNow, kOffset).day, LastSeenDay::Yesterday);
    const LastSeenStyle week = lastSeenStyle(kNow - 3 * kDayMs, kNow, kOffset);
    EXPECT_EQ(week.day, LastSeenDay::Other);
    EXPECT_EQ(week.date, ChatTimeStyle::Weekday);
    EXPECT_TRUE(week.withTime);
    const LastSeenStyle old = lastSeenStyle(kNow - 40 * kDayMs, kNow, kOffset);
    EXPECT_EQ(old.date, ChatTimeStyle::FullDate);
    EXPECT_FALSE(old.withTime);  // SameMonthOnly
}

TEST(FileSize, Units)
{
    EXPECT_EQ(formatFileSize(0), "");
    EXPECT_EQ(formatFileSize(512), "512 bytes");
    EXPECT_EQ(formatFileSize(1536), "1.5 KB");
    EXPECT_EQ(formatFileSize(1536, ','), "1,5 KB");
    EXPECT_EQ(formatFileSize(300 * 1024), "300 KB");
    EXPECT_EQ(formatFileSize(12LL * 1024 * 1024), "12 MB");
    EXPECT_EQ(formatFileSize(3LL * 1024 * 1024 * 1024 / 2), "1.5 GB");
}

// ---- which view a message gets ------------------------------------------------

TEST(MessageKind, ByTypeFlagsAndEmoji)
{
    MessageRow r;
    r.text = "hello";
    EXPECT_EQ(messageKind(r), MessageKind::Text);
    r.text = "\xF0\x9F\x98\x80";  // 😀
    EXPECT_EQ(messageKind(r), MessageKind::LargeEmoji);
    r.flags = kRevoked;
    EXPECT_EQ(messageKind(r), MessageKind::Revoked);
    r.flags = kEdited;
    r.type = MsgType::Image;
    EXPECT_EQ(messageKind(r), MessageKind::Image);  // a caption of one emoji stays a photo
    r.type = MsgType::Video;
    r.flags = kGif;
    EXPECT_EQ(messageKind(r), MessageKind::Video);
    r.flags = 0;
    r.type = MsgType::Voice;
    EXPECT_EQ(messageKind(r), MessageKind::Voice);
    r.type = MsgType::Audio;
    EXPECT_EQ(messageKind(r), MessageKind::Audio);
    r.type = MsgType::Document;
    EXPECT_EQ(messageKind(r), MessageKind::Document);
    r.type = MsgType::Contact;
    EXPECT_EQ(messageKind(r), MessageKind::Contact);
    r.type = MsgType::Location;
    EXPECT_EQ(messageKind(r), MessageKind::Location);
    r.type = MsgType::Sticker;
    EXPECT_EQ(messageKind(r), MessageKind::Sticker);
    r.type = MsgType::Poll;
    EXPECT_EQ(messageKind(r), MessageKind::Unsupported);
    r.type = MsgType::Other;
    EXPECT_EQ(messageKind(r), MessageKind::Unsupported);
}

// ---- forwarding (2.16's SendMessage.ChooseRecipientAndForwardExisting) ---------

TEST(Forward, TextsAndDownloadedMediaInOrder)
{
    std::vector<MessageRow> rows;
    MessageRow photo = row(5, 200);
    photo.type = MsgType::Image;
    photo.hasMedia = true;
    photo.mediaState = MediaState::Done;
    photo.mediaPath = "C:\sup\media\a.jpg";
    photo.text = "caption";
    rows.push_back(photo);
    MessageRow text = row(3, 100, true);
    text.text = "hello";
    rows.push_back(text);
    MessageRow voice = row(4, 200);  // same ts as the photo, smaller id: before it
    voice.type = MsgType::Voice;
    voice.hasMedia = true;
    voice.mediaState = MediaState::Done;
    voice.mediaPath = "C:\sup\media\v.opus";
    rows.push_back(voice);
    MessageRow doc = row(6, 300);
    doc.type = MsgType::Document;
    doc.hasMedia = true;
    doc.mediaState = MediaState::Done;
    doc.mediaPath = "C:\sup\media\r.pdf";
    doc.text = "report.pdf";  // a document's text is its file name, no caption
    rows.push_back(doc);

    std::vector<ForwardItem> plan;
    ASSERT_TRUE(forwardPlan(rows, &plan));
    ASSERT_EQ(plan.size(), 4u);
    EXPECT_FALSE(plan[0].media);
    EXPECT_EQ(plan[0].text, "hello");
    EXPECT_TRUE(plan[1].media);
    EXPECT_EQ(plan[1].type, MsgType::Audio);  // the core sends no voice notes
    EXPECT_EQ(plan[1].path, "C:\sup\media\v.opus");
    EXPECT_EQ(plan[2].type, MsgType::Image);
    EXPECT_EQ(plan[2].text, "caption");
    EXPECT_EQ(plan[3].type, MsgType::Document);
    EXPECT_EQ(plan[3].text, "");
}

TEST(Forward, BadForwardRefusesAll)
{
    // 2.16's ForwardMessages_Click: one message that cannot go stops them all.
    MessageRow text = row(1, 100);
    text.text = "hi";
    MessageRow photo = row(2, 200);
    photo.type = MsgType::Image;
    photo.hasMedia = true;
    photo.mediaState = MediaState::None;  // not downloaded
    std::vector<MessageRow> rows(1, text);
    rows.push_back(photo);
    std::vector<ForwardItem> plan;
    EXPECT_FALSE(forwardPlan(rows, &plan));
    EXPECT_TRUE(plan.empty());

    MessageRow place = row(3, 100);
    place.type = MsgType::Location;  // nothing in Sup sends a place
    EXPECT_FALSE(forwardPlan(std::vector<MessageRow>(1, place), &plan));
    MessageRow gone = text;
    gone.flags = kRevoked;
    EXPECT_FALSE(forwardPlan(std::vector<MessageRow>(1, gone), &plan));
    EXPECT_FALSE(forwardPlan(std::vector<MessageRow>(), &plan));
}

TEST(Forward, CanForwardOne)
{
    MessageRow text = row(1, 100);
    text.text = "hi";
    EXPECT_TRUE(canForward(text));
    MessageRow loading = row(2, 100);
    loading.type = MsgType::Video;
    loading.hasMedia = true;
    loading.mediaState = MediaState::Loading;
    EXPECT_TRUE(canForward(loading));  // the menu shows it; BadForward says why at the tap
    MessageRow contact = row(3, 100);
    contact.type = MsgType::Contact;
    EXPECT_FALSE(canForward(contact));
}

// ---- the media tab's groups, mute's end, media lists (plan U4 task 2) -----------

TEST(MediaGroup, Keys)
{
    const int64_t now = 1792843200000LL;  // 2026-10-24 12:00 UTC
    EXPECT_EQ(mediaGroupKey(1792756800000LL, now, 0).group, MediaGroup::Recent);     // a day ago
    EXPECT_EQ(mediaGroupKey(1792584000000LL, now, 0).group, MediaGroup::ThisWeek);   // 3 days
    EXPECT_EQ(mediaGroupKey(1791979200000LL, now, 0).group, MediaGroup::ThisMonth);  // 10 days, October
    const MediaGroupKey sept = mediaGroupKey(1789387200000LL, now, 0);               // 40 days
    EXPECT_EQ(sept.group, MediaGroup::Month);
    EXPECT_EQ(sept.month, 9);
    EXPECT_EQ(sept.year, 2026);
    const MediaGroupKey old = mediaGroupKey(1758283200000LL, now, 0);                // 400 days
    EXPECT_EQ(old.group, MediaGroup::Year);
    EXPECT_EQ(old.year, 2025);
    EXPECT_EQ(mediaGroupKey(1760961600000LL, now, 0).group, MediaGroup::Year);       // October a year ago
}

TEST(MuteEnd, Styles)
{
    const int64_t now = 1792843200000LL;  // 2026-10-24 12:00 UTC
    EXPECT_EQ(muteEndStyle(-1, now, 0), MuteEnd::Forever);
    EXPECT_EQ(muteEndStyle(1792850400000LL, now, 0), MuteEnd::Today);     // 14:00
    EXPECT_EQ(muteEndStyle(1792918800000LL, now, 0), MuteEnd::Tomorrow);  // tomorrow 09:00
    EXPECT_EQ(muteEndStyle(1793102400000LL, now, 0), MuteEnd::Full);      // in 3 days
}

TEST(MediaDiff, ByIds)
{
    std::vector<MediaRow> before(3), after(3);
    before[0].id = 1; before[1].id = 2; before[2].id = 3;
    after[0].id = 2; after[1].id = 3; after[2].id = 4;
    after[1].state = MediaState::Done;  // 3's download finished
    const MediaDiff d = diffMedia(before, after);
    ASSERT_EQ(d.added.size(), 1u);
    EXPECT_EQ(d.added[0], 4);
    ASSERT_EQ(d.removed.size(), 1u);
    EXPECT_EQ(d.removed[0], 1);
    ASSERT_EQ(d.changed.size(), 1u);
    EXPECT_EQ(d.changed[0], 3);
}

// ---- the call screen (voip plan V2): what it shows for a CallState

namespace {

sup::wire::CallState callIn(sup::wire::CallPhase phase, bool incoming)
{
    sup::wire::CallState s;
    s.callId = "C1";
    s.jid = "79001111111@s.whatsapp.net";
    s.incoming = incoming;
    s.phase = phase;
    return s;
}

}  // namespace

TEST(CallView, IncomingRinging)
{
    CallView v = callView(callIn(sup::wire::CallPhase::Ringing, true), 0);
    EXPECT_EQ(v.screen, CallScreen::Incoming);
    EXPECT_EQ(v.labelKey, "CallScreenLabelIncomingCall");
    EXPECT_TRUE(v.ringtone);
    EXPECT_FALSE(v.audio);
}

TEST(CallView, OutgoingDialing)
{
    CallView v = callView(callIn(sup::wire::CallPhase::Calling, false), 0);
    EXPECT_EQ(v.screen, CallScreen::InCall);
    EXPECT_EQ(v.labelKey, "CallScreenLabelDialing");
    EXPECT_FALSE(v.ringback);
    EXPECT_FALSE(v.ringtone);
}

TEST(CallView, OutgoingRinging)
{
    CallView v = callView(callIn(sup::wire::CallPhase::Ringing, false), 0);
    EXPECT_EQ(v.screen, CallScreen::InCall);
    EXPECT_EQ(v.labelKey, "CallScreenLabelRinging");
    EXPECT_TRUE(v.ringback);
}

TEST(CallView, Connecting)
{
    CallView v = callView(callIn(sup::wire::CallPhase::Connecting, true), 0);
    EXPECT_EQ(v.screen, CallScreen::InCall);
    EXPECT_EQ(v.labelKey, "CallScreenLabelConnecting");
    EXPECT_TRUE(v.audio);
    EXPECT_FALSE(v.ringback);
}

TEST(CallView, ActiveShowsDuration)
{
    sup::wire::CallState s = callIn(sup::wire::CallPhase::Active, false);
    s.startedAt = 1000;
    CallView v = callView(s, 66000);
    EXPECT_EQ(v.screen, CallScreen::InCall);
    EXPECT_EQ(v.labelKey, "");
    EXPECT_EQ(v.duration, "1:05");
    EXPECT_TRUE(v.audio);
}

TEST(CallView, EndedRejected)
{
    sup::wire::CallState s = callIn(sup::wire::CallPhase::Ended, false);
    s.reason = "rejected";
    CallView v = callView(s, 0);
    EXPECT_EQ(v.screen, CallScreen::Ended);
    EXPECT_EQ(v.labelKey, "CallScreenLabelRejected");
}

TEST(CallView, EndedUnanswered)
{
    sup::wire::CallState s = callIn(sup::wire::CallPhase::Ended, false);
    s.reason = "timeout";
    EXPECT_EQ(callView(s, 0).labelKey, "CallScreenLabelUnavailable");
}

// Suspended mid-call: the core ended it, the Ended came after the resume.
TEST(CallView, EndedAfterResume)
{
    sup::wire::CallState s = callIn(sup::wire::CallPhase::Ended, true);
    s.reason = "connection_closed";
    CallView v = callView(s, 0);
    EXPECT_EQ(v.screen, CallScreen::Ended);
    EXPECT_EQ(v.labelKey, "CallScreenLabelEnded");
    EXPECT_FALSE(v.audio);
    EXPECT_FALSE(v.ringtone);
    EXPECT_FALSE(v.ringback);
}

TEST(CallView, TintRinging)
{
    EXPECT_EQ(callView(callIn(sup::wire::CallPhase::Calling, false), 0).tint, CallTint::Sup);
    EXPECT_EQ(callView(callIn(sup::wire::CallPhase::Ringing, false), 0).tint, CallTint::Sup);
    EXPECT_EQ(callView(callIn(sup::wire::CallPhase::Ringing, true), 0).tint, CallTint::Sup);
    EXPECT_EQ(callView(callIn(sup::wire::CallPhase::Connecting, true), 0).tint, CallTint::Sup);
}

TEST(CallView, TintActive)
{
    EXPECT_EQ(callView(callIn(sup::wire::CallPhase::Active, false), 0).tint, CallTint::Photo);
}

TEST(CallView, TintEnded)
{
    const char *bad[] = { "rejected", "timeout", "busy", "relay_timeout", "media_failed", "server:500", "send_failed" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
    {
        sup::wire::CallState s = callIn(sup::wire::CallPhase::Ended, i % 2 == 0);
        s.reason = bad[i];
        EXPECT_EQ(callView(s, 0).tint, CallTint::Error) << bad[i];
    }
    const char *fine[] = { "hangup", "" };
    for (size_t i = 0; i < 2; ++i)
    {
        sup::wire::CallState s = callIn(sup::wire::CallPhase::Ended, false);
        s.reason = fine[i];
        EXPECT_EQ(callView(s, 0).tint, CallTint::Keep) << fine[i];
    }
}

TEST(CallView, VideoCall)
{
    sup::wire::CallState s = callIn(sup::wire::CallPhase::Active, false);
    EXPECT_FALSE(callView(s, 0).videoCall);
    s.video = true;
    EXPECT_TRUE(callView(s, 0).videoCall);
    s.video = false;
    s.sendingVideo = true;
    EXPECT_TRUE(callView(s, 0).videoCall);
    s.sendingVideo = false;
    s.peerVideo = true;
    EXPECT_TRUE(callView(s, 0).videoCall);
}

TEST(CallView, VideoCallKeepsRowWhenPeerStops)
{
    sup::wire::CallState s = callIn(sup::wire::CallPhase::Active, false);
    s.video = true;
    s.sendingVideo = true;
    const CallView v = callView(s, 0);
    EXPECT_TRUE(v.videoCall);
    EXPECT_TRUE(v.peerCameraOff);
    s.peerVideo = true;
    EXPECT_FALSE(callView(s, 0).peerCameraOff);
}

TEST(CallView, PeerCameraOffOnlyActive)
{
    sup::wire::CallState s = callIn(sup::wire::CallPhase::Ringing, false);
    s.video = true;
    EXPECT_TRUE(callView(s, 0).videoCall);
    EXPECT_FALSE(callView(s, 0).peerCameraOff);
}

TEST(CallView, IncomingVideoLabel)
{
    sup::wire::CallState s = callIn(sup::wire::CallPhase::Ringing, true);
    s.video = true;
    EXPECT_EQ(callView(s, 0).labelKey, "SupCallLabelIncomingVideo");
    s.video = false;
    EXPECT_EQ(callView(s, 0).labelKey, "CallScreenLabelIncomingCall");
}

// ---- call audio (voip plan V2): resampling and the ringback

namespace {

std::vector<float> sine(double hz, int rate, size_t n, float amp)
{
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = amp * static_cast<float>(std::sin(2 * 3.14159265358979 * hz * i / rate));
    return v;
}

float peakFrom(const std::vector<float> &v, size_t from)
{
    float p = 0;
    for (size_t i = from; i < v.size(); ++i) p = std::max(p, std::fabs(v[i]));
    return p;
}

} // namespace

TEST(Resample, DownKeepsLengthAndTone)
{
    Resampler r(48000, 16000);
    std::vector<float> out;
    r.process(sine(1000, 48000, 4800, 0.5f).data(), 4800, out);
    EXPECT_NEAR(double(out.size()), 1600.0, 1.0);
    EXPECT_NEAR(peakFrom(out, 64), 0.5f, 0.05f);
}

TEST(Resample, UpTriples)
{
    Resampler r(16000, 48000);
    std::vector<float> out;
    r.process(sine(440, 16000, 960, 0.5f).data(), 960, out);
    EXPECT_NEAR(double(out.size()), 2880.0, 2.0);
}

TEST(Resample, DownRemovesAlias)
{
    Resampler r(48000, 16000);
    std::vector<float> out;
    r.process(sine(12000, 48000, 4800, 0.5f).data(), 4800, out);
    EXPECT_LT(peakFrom(out, 64), 0.05f);
}

TEST(Resample, ChunksEqualWhole)
{
    std::vector<float> in = sine(700, 48000, 4800, 0.5f);
    Resampler whole(48000, 16000), chunked(48000, 16000);
    std::vector<float> a, b;
    whole.process(in.data(), in.size(), a);
    for (size_t i = 0; i < in.size(); i += 480) chunked.process(in.data() + i, 480, b);
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); ++i) ASSERT_NEAR(a[i], b[i], 1e-5f) << i;
}

TEST(Ringback, OnThenOff)
{
    Ringback rb;
    int16_t frame[960];
    int peak0 = 0;
    rb.next(frame);
    for (int i = 0; i < 960; ++i) peak0 = std::max(peak0, std::abs(int(frame[i])));
    EXPECT_NEAR(peak0, 8191, 30);  // the sampled sine misses its crest by a little
    for (int f = 1; f < 17; ++f) rb.next(frame);
    for (int f = 17; f <= 82; ++f) {  // 1.02 s .. 4.98 s
        rb.next(frame);
        for (int i = 0; i < 960; ++i) ASSERT_EQ(frame[i], 0) << "frame " << f;
    }
    rb.next(frame);  // frame 83 holds 5.0 s, where the tone starts again
    rb.next(frame);  // frame 84: 5.04 s, inside the next second of tone
    int peak84 = 0;
    for (int i = 0; i < 960; ++i) peak84 = std::max(peak84, std::abs(int(frame[i])));
    EXPECT_GT(peak84, 4000);
}

namespace {

CallRow call(const char *jid, int64_t ts, CallResult result, bool fromMe = false)
{
    CallRow c;
    c.jid = jid;
    c.ts = ts;
    c.result = result;
    c.fromMe = fromMe;
    return c;
}

const int64_t kHour = 3600LL * 1000;

} // namespace

TEST(CallLog, CoalescesSamePersonDayAndMissedness)
{
    // Newest first; local days at UTC+3.
    const int64_t day = 1762722000000LL;  // 21:00 UTC: a local midnight
    std::vector<CallRow> rows;
    rows.push_back(call("a", day + 5 * kHour, CallResult::Answered));
    rows.push_back(call("a", day + 4 * kHour, CallResult::Rejected, true));
    rows.push_back(call("a", day + 3 * kHour, CallResult::Missed));      // missed: a row of its own
    rows.push_back(call("a", day + 2 * kHour, CallResult::Missed));
    rows.push_back(call("b", day + 1 * kHour, CallResult::Missed));      // another person
    rows.push_back(call("b", day - 1 * kHour, CallResult::Missed));      // the day before
    const std::vector<CallGroup> g = coalesceCalls(rows, 3 * kHour);
    ASSERT_EQ(g.size(), 4u);
    EXPECT_EQ(g[0].first, 0u);
    EXPECT_EQ(g[0].count, 2u);
    EXPECT_EQ(g[1].first, 2u);
    EXPECT_EQ(g[1].count, 2u);
    EXPECT_EQ(g[2].first, 4u);
    EXPECT_EQ(g[2].count, 1u);
    EXPECT_EQ(g[3].first, 5u);
    EXPECT_TRUE(coalesceCalls(std::vector<CallRow>(), 0).empty());
}

TEST(CallLog, KindAndMissedCount)
{
    EXPECT_STREQ(callLogKindKey(call("a", 1, CallResult::Missed)), "CallLogItemMissedCall");
    EXPECT_STREQ(callLogKindKey(call("a", 1, CallResult::Rejected)), "CallLogItemIncoming");
    EXPECT_STREQ(callLogKindKey(call("a", 1, CallResult::Cancelled, true)), "CallLogItemCanceled");
    EXPECT_STREQ(callLogKindKey(call("a", 1, CallResult::Unavailable, true)), "CallLogItemOutgoing");
    std::vector<CallRow> rows;
    rows.push_back(call("a", 30, CallResult::Missed));
    rows.push_back(call("a", 20, CallResult::Answered));
    rows.push_back(call("a", 10, CallResult::Missed));
    EXPECT_EQ(missedCallsSince(rows, 0), 2);
    EXPECT_EQ(missedCallsSince(rows, 10), 1);
    EXPECT_EQ(missedCallsSince(rows, 30), 0);
}

// The arrow of a call in an opened group (modern Metro §6.2).
TEST(CallLog, Arrow)
{
    EXPECT_EQ(callArrow(call("a", 1, CallResult::Answered)), CallArrow::In);
    EXPECT_EQ(callArrow(call("a", 1, CallResult::Rejected)), CallArrow::In);
    EXPECT_EQ(callArrow(call("a", 1, CallResult::Missed)), CallArrow::Missed);
    EXPECT_EQ(callArrow(call("a", 1, CallResult::Unavailable, true)), CallArrow::Out);
    EXPECT_EQ(callArrow(call("a", 1, CallResult::Missed, true)), CallArrow::Out);  // ours, never answered
}

namespace {

// An SPS written bit by bit: baseline (66) or high (100), with emulation
// prevention as an encoder writes it.
struct BitWriter
{
    std::vector<uint8_t> bytes;
    int bit = 0;
    void u1(unsigned v)
    {
        if (bit == 0)
            bytes.push_back(0);
        if (v)
            bytes.back() |= static_cast<uint8_t>(0x80 >> bit);
        bit = (bit + 1) % 8;
    }
    void u(int n, unsigned v)
    {
        for (int i = n - 1; i >= 0; --i)
            u1((v >> i) & 1);
    }
    void ue(unsigned v)
    {
        const unsigned x = v + 1;
        int n = 0;
        while ((x >> n) > 1)
            ++n;
        u(n, 0);
        u(n + 1, x);
    }
    std::vector<uint8_t> nal() const  // header 0x67 + RBSP with 00 00 03
    {
        std::vector<uint8_t> out(1, 0x67);
        int zeros = 0;
        for (size_t i = 0; i < bytes.size(); ++i)
        {
            if (zeros >= 2 && bytes[i] <= 3)
            {
                out.push_back(3);
                zeros = 0;
            }
            out.push_back(bytes[i]);
            zeros = bytes[i] == 0 ? zeros + 1 : 0;
        }
        return out;
    }
};

std::vector<uint8_t> sps(unsigned profile, unsigned wMbs, unsigned hMbs, unsigned cropBottom, unsigned level = 30,
                         unsigned id = 0)
{
    BitWriter w;
    w.u(8, profile);
    w.u(8, 0);
    w.u(8, level);
    w.ue(id);
    if (profile == 100)
    {
        w.ue(1);   // 4:2:0
        w.ue(0);
        w.ue(0);
        w.u1(0);
        w.u1(0);   // no scaling matrix
    }
    w.ue(0);       // log2_max_frame_num_minus4
    w.ue(2);       // poc type 2
    w.ue(1);
    w.u1(0);
    w.ue(wMbs - 1);
    w.ue(hMbs - 1);
    w.u1(1);       // frame_mbs_only
    w.u1(1);
    w.u1(cropBottom ? 1 : 0);
    if (cropBottom)
    {
        w.ue(0);
        w.ue(0);
        w.ue(0);
        w.ue(cropBottom);
    }
    w.u1(0);       // vui
    w.u1(1);       // rbsp stop bit
    return w.nal();
}

} // namespace

TEST(AnnexB, SpsSize)
{
    int w = 0, h = 0;
    const std::vector<uint8_t> vga = sps(66, 40, 30, 0);
    ASSERT_TRUE(spsPictureSize(vga.data(), vga.size(), &w, &h));
    EXPECT_EQ(w, 640);
    EXPECT_EQ(h, 480);
    const std::vector<uint8_t> hd = sps(100, 80, 68, 4);  // 1280 x 1088 cropped by 8 rows
    ASSERT_TRUE(spsPictureSize(hd.data(), hd.size(), &w, &h));
    EXPECT_EQ(w, 1280);
    EXPECT_EQ(h, 1080);
    const uint8_t pps[] = {0x68, 0xce, 0x38, 0x80};
    EXPECT_FALSE(spsPictureSize(pps, sizeof pps, &w, &h));
}

TEST(AnnexB, SpsWithEmulationPrevention)
{
    // Level 0 and id 63: 42 00 00 02 - the encoder escapes it as 00 00 03 02.
    const std::vector<uint8_t> tiny = sps(66, 1, 1, 0, 0, 63);
    ASSERT_GE(tiny.size(), 5u);
    EXPECT_EQ(tiny[4], 3);
    int w = 0, h = 0;
    ASSERT_TRUE(spsPictureSize(tiny.data(), tiny.size(), &w, &h));
    EXPECT_EQ(w, 16);
    EXPECT_EQ(h, 16);
}

TEST(AnnexB, NalsAndAvcc)
{
    const uint8_t au[] = {0, 0, 0, 1, 0x67, 1, 2, 0, 0, 1, 0x68, 3, 0, 0, 0, 1, 0x65, 9, 9, 9};
    const std::vector<Nal> nals = annexBNals(au, sizeof au);
    ASSERT_EQ(nals.size(), 3u);
    EXPECT_EQ(nals[0].type, kNalSps);
    EXPECT_EQ(nals[0].offset, 4u);
    EXPECT_EQ(nals[0].size, 3u);
    EXPECT_EQ(nals[1].type, kNalPps);
    EXPECT_EQ(nals[1].size, 2u);
    EXPECT_EQ(nals[2].type, kNalIdr);
    EXPECT_EQ(nals[2].size, 4u);

    const uint8_t avcc[] = {0, 0, 0, 2, 0x41, 7, 0, 0, 0, 1, 0x41};
    std::vector<uint8_t> out;
    ASSERT_TRUE(avccToAnnexB(avcc, sizeof avcc, out));
    const uint8_t want[] = {0, 0, 0, 1, 0x41, 7, 0, 0, 0, 1, 0x41};
    EXPECT_EQ(out, std::vector<uint8_t>(want, want + sizeof want));
    const uint8_t broken[] = {0, 0, 0, 9, 0x41};
    EXPECT_FALSE(avccToAnnexB(broken, sizeof broken, out));
}

TEST(AnnexB, IdrGetsTheSequenceHeader)
{
    const uint8_t header[] = {0, 0, 0, 1, 0x67, 1, 0, 0, 0, 1, 0x68, 2};
    const std::vector<uint8_t> seq(header, header + sizeof header);
    const uint8_t idr[] = {0, 0, 0, 2, 0x65, 5};  // AVCC
    std::vector<uint8_t> out;
    bool isIdr = false;
    ASSERT_TRUE(toSendableAccessUnit(idr, sizeof idr, seq, out, &isIdr));
    EXPECT_TRUE(isIdr);
    const uint8_t want[] = {0, 0, 0, 1, 0x67, 1, 0, 0, 0, 1, 0x68, 2, 0, 0, 0, 1, 0x65, 5};
    EXPECT_EQ(out, std::vector<uint8_t>(want, want + sizeof want));

    const uint8_t p[] = {0, 0, 1, 0x41, 5};  // not an IDR: as it is
    ASSERT_TRUE(toSendableAccessUnit(p, sizeof p, seq, out, &isIdr));
    EXPECT_FALSE(isIdr);
    EXPECT_EQ(out, std::vector<uint8_t>(p, p + sizeof p));

    const uint8_t withSps[] = {0, 0, 1, 0x67, 1, 0, 0, 1, 0x65, 5};  // has its own SPS: nothing added
    ASSERT_TRUE(toSendableAccessUnit(withSps, sizeof withSps, seq, out, &isIdr));
    EXPECT_EQ(out.size(), sizeof withSps);
}

// The media viewer's close by a drag down or up (plan M4 decision 8).
TEST(ViewerClose, Threshold)
{
    EXPECT_FALSE(sup::data::viewerShouldClose(100, 800, 0.1));
    EXPECT_TRUE(sup::data::viewerShouldClose(150, 800, 0.1));
    EXPECT_TRUE(sup::data::viewerShouldClose(-150, 800, -0.1));
    EXPECT_TRUE(sup::data::viewerShouldClose(30, 800, 1.0));
    EXPECT_FALSE(sup::data::viewerShouldClose(30, 800, -1.0));  // a flick against the drag
    EXPECT_FALSE(sup::data::viewerShouldClose(500, 0, 0));
}

TEST(ViewerClose, Scale)
{
    EXPECT_DOUBLE_EQ(1.0, sup::data::viewerDragScale(0, 800));
    EXPECT_DOUBLE_EQ(0.75, sup::data::viewerDragScale(-400, 800));
    EXPECT_DOUBLE_EQ(0.5, sup::data::viewerDragScale(4000, 800));
}

TEST(ViewerClose, Pinch)
{
    using sup::data::ViewerView;
    using sup::data::viewerPinch;
    const ViewerView rest = {1, 0, 0};
    // A 400x300 picture on a 400x700 page. Doubled about (100, 50) from the centre:
    // that point of the picture stays under the fingers.
    ViewerView v = viewerPinch(rest, 2, 100, 50, 100, 50, 400, 300, 400, 700);
    EXPECT_DOUBLE_EQ(v.zoom, 2);
    EXPECT_DOUBLE_EQ(v.x, -100);
    EXPECT_DOUBLE_EQ(v.y, 0);  // 600 high on a 700 page: still centred, no black to pan into
    // Past 8x nothing grows: the fingers only pan, and never past the edge.
    v = viewerPinch({8, 0, 0}, 1.5, 0, 0, 1000, -1000, 400, 300, 400, 700);
    EXPECT_DOUBLE_EQ(v.zoom, 8);
    EXPECT_DOUBLE_EQ(v.x, 1000);   // past the fingers' way, short of (400 * 8 - 400) / 2
    EXPECT_DOUBLE_EQ(v.y, -850);   // (300 * 8 - 700) / 2
    // Under 1 it stops at 1, centred.
    v = viewerPinch({1.2, 30, 0}, 0.5, 0, 0, 0, 0, 400, 300, 400, 700);
    EXPECT_DOUBLE_EQ(v.zoom, 1);
    EXPECT_DOUBLE_EQ(v.x, 0);
    // A pan at 2x follows the fingers.
    v = viewerPinch({2, 0, 0}, 1, 10, 10, 60, 10, 400, 300, 400, 700);
    EXPECT_DOUBLE_EQ(v.x, 50);
}

// ---- the media button (bubble parts design §4) -----------------------------------

namespace
{
    MessageRow mediaRow(MsgType type, MediaState state, const std::string &path, bool fromMe = false)
    {
        MessageRow r = row(1, 100, fromMe);
        r.type = type;
        r.hasMedia = true;
        r.mediaState = state;
        r.mediaPath = path;
        return r;
    }
}

TEST(MediaButton, States)
{
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Image, MediaState::None, ""), false)), int(MediaButton::Download));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Image, MediaState::Cancelled, ""), false)), int(MediaButton::Download));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Image, MediaState::Failed, ""), false)), int(MediaButton::Retry));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Image, MediaState::Loading, ""), true)), int(MediaButton::Cancel));
    MessageRow sending = mediaRow(MsgType::Image, MediaState::None, "C:/a.jpg", true);
    sending.status = MsgStatus::Pending;
    EXPECT_EQ(int(mediaButton(sending, true)), int(MediaButton::None));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Video, MediaState::Done, "C:/v.mp4"), false)), int(MediaButton::Play));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Image, MediaState::Done, "C:/a.jpg"), false)), int(MediaButton::None));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Document, MediaState::Done, "C:/r.pdf"), false)), int(MediaButton::None));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Audio, MediaState::Done, "C:/s.mp3"), false)), int(MediaButton::Play));
    // Voice notes too (their bubble's parts, 2026-11-17): download, then play.
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Voice, MediaState::None, ""), false)), int(MediaButton::Download));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Voice, MediaState::Done, "C:/v.opus"), false)), int(MediaButton::Play));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Voice, MediaState::Loading, ""), true)), int(MediaButton::Cancel));
    EXPECT_EQ(int(mediaButton(mediaRow(MsgType::Sticker, MediaState::None, ""), false)), int(MediaButton::None));
}

TEST(MediaButton, Here)
{
    EXPECT_FALSE(mediaHere(mediaRow(MsgType::Image, MediaState::Done, "")));
    EXPECT_TRUE(mediaHere(mediaRow(MsgType::Image, MediaState::Done, "C:/a.jpg")));
    EXPECT_TRUE(mediaHere(mediaRow(MsgType::Image, MediaState::None, "C:/a.jpg", true)));
    EXPECT_FALSE(mediaHere(mediaRow(MsgType::Image, MediaState::Cancelled, "C:/a.jpg")));
}
