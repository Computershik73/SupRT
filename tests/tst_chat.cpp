// Sup/Data on the host, the chat's half (plan U3): the message window, the
// bubbles' grouping, emoji pieces, rich text and a bubble's time - plain
// C++11 like the rest of app_data, tested apart from XAML.

#include <stdint.h>

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Data/bubblelayout.h"
#include "Data/emoji.h"
#include "Data/messagewindow.h"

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
    EXPECT_DOUBLE_EQ(top.marginTop, 0);
    EXPECT_DOUBLE_EQ(top.marginBottom, 3.2);
    EXPECT_TRUE(top.tail);
    BubbleLayout middle = bubbleLayout(in(), Grouped::Middle, false);
    EXPECT_DOUBLE_EQ(middle.marginBottom, 3.2);
    EXPECT_FALSE(middle.tail);
    BubbleLayout none = bubbleLayout(in(), Grouped::None, false);
    EXPECT_DOUBLE_EQ(none.marginBottom, 9.6);
    EXPECT_TRUE(none.tail);
    BubbleLayout bottom = bubbleLayout(in(), Grouped::Bottom, false);
    EXPECT_DOUBLE_EQ(bottom.marginBottom, 9.6);
    EXPECT_FALSE(bottom.tail);
}

TEST(BubbleLayout, MarginsOutgoing)
{
    BubbleLayout bottom = bubbleLayout(ours(), Grouped::Bottom, false);
    EXPECT_TRUE(bottom.outgoing);
    EXPECT_DOUBLE_EQ(bottom.marginTop, 3.2);
    EXPECT_DOUBLE_EQ(bottom.marginBottom, 0);
    EXPECT_TRUE(bottom.tail);
    BubbleLayout middle = bubbleLayout(ours(), Grouped::Middle, false);
    EXPECT_DOUBLE_EQ(middle.marginTop, 3.2);
    EXPECT_FALSE(middle.tail);
    BubbleLayout none = bubbleLayout(ours(), Grouped::None, false);
    EXPECT_DOUBLE_EQ(none.marginTop, 9.6);
    EXPECT_TRUE(none.tail);
    BubbleLayout top = bubbleLayout(ours(), Grouped::Top, false);
    EXPECT_DOUBLE_EQ(top.marginTop, 9.6);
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
    EXPECT_DOUBLE_EQ(next.contentTop, 9.6);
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

// ---- emoji pieces (UTS #51) ---------------------------------------------------

namespace {

std::wstring piece(const std::wstring &text, const TextPiece &p)
{
    return text.substr(p.begin, p.end - p.begin);
}

} // namespace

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
