// Shared/wire against itself: what one side encodes the other decodes. Sup's
// tst_wire (sup/tests/tst_wire.cpp) test by test, plus SupRT's own frames.
// SupRT: FrameBuffer::next(Frame *) returns bool (C++11, no std::optional), so
// `fb.next()` of Sup is `next(fb, &f)` here.

#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "wire/protocol.h"

using namespace sup::wire;

namespace {

bool next(FrameBuffer &fb, Frame *f)
{
    return fb.next(f);
}

Frame onlyFrame(const std::string &bytes)
{
    FrameBuffer buf;
    buf.append(bytes.data(), bytes.size());
    Frame f;
    EXPECT_TRUE(buf.next(&f));
    return f;
}

}  // namespace

TEST(Wire, fieldsRoundTrip)
{
    const std::string frame = Writer(Type::SendText, 7)
                                  .u8(0xab)
                                  .u16(0xbeef)
                                  .u32(0xdeadbeef)
                                  .i64(-42)
                                  .str("привет")
                                  .str("")
                                  .finish();
    FrameBuffer fb;
    fb.append(frame.data(), frame.size());
    Frame f;
    ASSERT_TRUE(next(fb, &f));
    EXPECT_EQ(int(f.type), int(Type::SendText));
    EXPECT_EQ(f.reqId, 7u);
    Reader r(f.body);
    EXPECT_EQ(int(r.u8()), 0xab);
    EXPECT_EQ(int(r.u16()), 0xbeef);
    EXPECT_EQ(r.u32(), 0xdeadbeefu);
    EXPECT_EQ(r.i64(), int64_t(-42));
    EXPECT_EQ(r.str(), std::string("привет"));
    EXPECT_EQ(r.str(), std::string());
    EXPECT_TRUE(r.atEnd());
    EXPECT_FALSE(next(fb, &f));
}

TEST(Wire, littleEndianLayout)
{
    const std::string frame = Writer(Type::Hello, 0x01020304).u32(5).finish();
    // [len=10][type=1][reqId][5]
    const unsigned char expect[] = {10, 0, 0, 0, 1, 0, 4, 3, 2, 1, 5, 0, 0, 0};
    ASSERT_EQ(frame.size(), sizeof expect);
    EXPECT_EQ(std::memcmp(frame.data(), expect, sizeof expect), 0);
}

// Socket reads split and merge frames arbitrarily.
TEST(Wire, reassemblesByteByByte)
{
    const std::string a = encode(1, Hello{});
    const std::string b = encode(2, Reply{ErrorCode::Failed, "boom"});
    const std::string stream = a + b;
    FrameBuffer fb;
    std::vector<Frame> got;
    for (char c : stream) {
        fb.append(&c, 1);
        Frame f;
        while (next(fb, &f))
            got.push_back(f);
    }
    ASSERT_EQ(got.size(), size_t(2));
    EXPECT_EQ(got[1].reqId, 2u);
    Reply r;
    decode(got[1].body, r);
    EXPECT_EQ(int(r.code), int(ErrorCode::Failed));
    EXPECT_EQ(r.error, std::string("boom"));
}

TEST(Wire, rejectsBadLength)
{
    const unsigned char tooShort[] = {2, 0, 0, 0, 1, 0};
    FrameBuffer fb;
    fb.append(reinterpret_cast<const char *>(tooShort), sizeof tooShort);
    Frame f;
    EXPECT_THROW(next(fb, &f), Error);

    const unsigned char tooLong[] = {0xff, 0xff, 0xff, 0x7f};
    FrameBuffer fb2;
    fb2.append(reinterpret_cast<const char *>(tooLong), sizeof tooLong);
    EXPECT_THROW(next(fb2, &f), Error);
}

TEST(Wire, rejectsTruncatedAndTrailingFields)
{
    Reader r("\x05\x00\x00\x00" "abc", 7);  // says 5 bytes, has 3
    EXPECT_THROW(r.str(), Error);

    Hello h;
    const std::string extra = std::string(8, '\0') + "x";
    EXPECT_THROW(decode(extra, h), Error);
}

TEST(Wire, stateAndChangedRoundTrip)
{
    State s;
    s.conn = Conn::Pairing;
    s.me = "79001234567@s.whatsapp.net";
    s.qr = "2@abc,def";
    s.pairingCode = "ABCD-EFGH";
    State s2;
    decode(onlyFrame(encode(0, s)).body, s2);
    EXPECT_EQ(int(s2.conn), int(Conn::Pairing));
    EXPECT_EQ(s2.me, s.me);
    EXPECT_EQ(s2.qr, s.qr);
    EXPECT_EQ(s2.pairingCode, s.pairingCode);
    EXPECT_EQ(s2.error, std::string());

    Changed c;
    c.seq = 1234567890123;
    c.chats = {1, 5, 9};
    Changed c2;
    decode(onlyFrame(encode(0, c)).body, c2);
    EXPECT_EQ(c2.seq, c.seq);
    EXPECT_TRUE(c2.chats == c.chats);
}

TEST(Wire, commandsRoundTrip)
{
    RequestPairingCode m;
    m.phone = "+7 900 123-45-67";
    Frame f = onlyFrame(encode(5, m));
    EXPECT_EQ(int(f.type), int(Type::RequestPairingCode));
    RequestPairingCode m2;
    decode(f.body, m2);
    EXPECT_EQ(m2.phone, m.phone);

    SetActiveChat a;
    a.jid = "7900@s.whatsapp.net";
    SetActiveChat a2;
    decode(onlyFrame(encode(7, a)).body, a2);
    EXPECT_EQ(a2.jid, a.jid);

    FetchHistory h;
    h.jid = "7911@s.whatsapp.net";
    Frame hf = onlyFrame(encode(8, h));
    EXPECT_EQ(int(hf.type), int(Type::FetchHistory));
    FetchHistory h2;
    decode(hf.body, h2);
    EXPECT_EQ(h2.jid, h.jid);

    const std::string login = encode(6, Login());
    EXPECT_EQ(login.size(), size_t(4 + kHeader));  // no body
}

// Protocol v8: a local file to send (photo, video, audio, document).
TEST(Wire, sendMediaRoundTrip)
{
    SendMedia m;
    m.jid = "7900@s.whatsapp.net";
    m.path = "/home/user/MyDocs/DCIM/cat.jpg";
    m.type = 1;
    m.caption = "кот";
    Frame f = onlyFrame(encode(9, m));
    EXPECT_EQ(int(f.type), int(Type::SendMedia));
    SendMedia m2;
    decode(f.body, m2);
    EXPECT_EQ(m2.jid, m.jid);
    EXPECT_EQ(m2.path, m.path);
    EXPECT_EQ(m2.type, m.type);
    EXPECT_EQ(m2.caption, m.caption);
    EXPECT_THROW(decode(f.body.substr(0, f.body.size() - 1), m2), Error);
}

// Protocol v9: our reaction to a message ("" removes it).
TEST(Wire, reactRoundTrip)
{
    React m;
    m.msgId = 4242;
    m.emoji = "👍";
    Frame f = onlyFrame(encode(3, m));
    EXPECT_EQ(int(f.type), int(Type::React));
    React m2;
    decode(f.body, m2);
    EXPECT_EQ(m2.msgId, int64_t(4242));
    EXPECT_EQ(m2.emoji, m.emoji);
}

// Protocol v12: editing and deleting our messages.
TEST(Wire, editDeleteRoundTrip)
{
    EditMessage e;
    e.msgId = 7;
    e.text = "fixed ✓";
    Frame f = onlyFrame(encode(4, e));
    EXPECT_EQ(int(f.type), int(Type::EditMessage));
    EditMessage e2;
    decode(f.body, e2);
    EXPECT_EQ(e2.msgId, int64_t(7));
    EXPECT_EQ(e2.text, e.text);

    DeleteMessage d;
    d.msgId = 8;
    d.forEveryone = true;
    f = onlyFrame(encode(5, d));
    EXPECT_EQ(int(f.type), int(Type::DeleteMessage));
    DeleteMessage d2;
    decode(f.body, d2);
    EXPECT_EQ(d2.msgId, int64_t(8));
    EXPECT_TRUE(d2.forEveryone);
}

// Protocol v13: a chat's profile (info page).
TEST(Wire, profileRoundTrip)
{
    Profile p;
    p.jid = "7900@s.whatsapp.net";
    p.photo = "/home/user/.sup/avatars/full/x.jpg";
    p.about = "Hey there";
    p.since = 1700000000;
    p.name = "Me";
    Frame f = onlyFrame(encode(0, p));
    EXPECT_EQ(int(f.type), int(Type::Profile));
    Profile p2;
    decode(f.body, p2);
    EXPECT_EQ(p2.jid, p.jid);
    EXPECT_EQ(p2.photo, p.photo);
    EXPECT_EQ(p2.about, p.about);
    EXPECT_EQ(p2.since, p.since);
    EXPECT_EQ(p2.name, p.name);

    UpdateProfile u;
    u.field = UpdateProfile::About;
    u.value = "Busy";
    f = onlyFrame(encode(1, u));
    EXPECT_EQ(int(f.type), int(Type::UpdateProfile));
    UpdateProfile u2;
    decode(f.body, u2);
    EXPECT_EQ(int(u2.field), int(UpdateProfile::About));
    EXPECT_EQ(u2.value, u.value);
    EXPECT_EQ(kProtocolVersion, uint32_t(24));
}

// Protocol 19: the call log is deleted whole; the frame carries nothing.
TEST(Wire, ClearCallsRoundTrip)
{
    const Frame f = onlyFrame(encode(4, ClearCalls()));
    EXPECT_EQ(int(f.type), int(Type::ClearCalls));
    EXPECT_EQ(f.reqId, 4u);
    ClearCalls back;
    decode(f.body, back);
}

// Protocol 20: a chat's own state, one frame for every change of it.
TEST(Wire, ChatActionRoundTrip)
{
    ChatAction m;
    m.jid = "7900@s.whatsapp.net";
    m.action = ChatAction::Mute;
    m.value = -1;
    Frame f = onlyFrame(encode(9, m));
    EXPECT_EQ(int(f.type), int(Type::ChatAction));
    EXPECT_EQ(f.reqId, 9u);
    ChatAction back;
    decode(f.body, back);
    EXPECT_EQ(back.jid, m.jid);
    EXPECT_EQ(int(back.action), int(ChatAction::Mute));
    EXPECT_EQ(back.value, -1);

    m.action = ChatAction::Pin;
    m.value = 1700000000000LL;
    f = onlyFrame(encode(10, m));
    decode(f.body, back);
    EXPECT_EQ(int(back.action), int(ChatAction::Pin));
    EXPECT_EQ(back.value, 1700000000000LL);
    EXPECT_THROW(decode(f.body.substr(0, f.body.size() - 1), back), Error);
}

// Protocol 21: a message starred or not.
// Protocol 22: a contact's name edited.
TEST(Wire, EditContactRoundTrip)
{
    EditContact m;
    m.jid = "79001234567@s.whatsapp.net";
    m.firstName = "ÐÐ²Ð°Ð½";  // Иван
    m.fullName = "ÐÐ²Ð°Ð½ Petrov";
    Frame f = onlyFrame(encode(9, m));
    EXPECT_EQ(int(f.type), int(Type::EditContact));
    EXPECT_EQ(f.reqId, 9u);
    EditContact back;
    decode(f.body, back);
    EXPECT_EQ(back.jid, m.jid);
    EXPECT_EQ(back.firstName, m.firstName);
    EXPECT_EQ(back.fullName, m.fullName);
    EXPECT_THROW(decode(f.body.substr(0, f.body.size() - 1), back), Error);
}

TEST(Wire, StarMessageRoundTrip)
{
    StarMessage m;
    m.msgId = 42;
    m.on = false;
    Frame f = onlyFrame(encode(7, m));
    EXPECT_EQ(int(f.type), int(Type::StarMessage));
    EXPECT_EQ(f.reqId, 7u);
    StarMessage back;
    decode(f.body, back);
    EXPECT_EQ(back.msgId, 42);
    EXPECT_FALSE(back.on);
    EXPECT_THROW(decode(f.body.substr(0, f.body.size() - 1), back), Error);
}

TEST(Wire, CancelDownloadRoundTrip)
{
    CancelDownload m;
    m.msgId = 42;
    Frame f = onlyFrame(encode(7, m));
    EXPECT_EQ(int(f.type), int(Type::CancelDownload));
    EXPECT_EQ(f.reqId, 7u);
    CancelDownload back;
    decode(f.body, back);
    EXPECT_EQ(back.msgId, 42);
    EXPECT_THROW(decode(f.body.substr(0, f.body.size() - 1), back), Error);
}

// Protocol v11: a reply names its quoted message.
TEST(Wire, replyRoundTrip)
{
    SendText m;
    m.jid = "7900@s.whatsapp.net";
    m.text = "ok";
    m.quotedMsgId = 77;
    SendText m2;
    decode(onlyFrame(encode(5, m)).body, m2);
    EXPECT_EQ(m2.text, m.text);
    EXPECT_EQ(m2.quotedMsgId, int64_t(77));
}

// Protocol v10: presence of the watched chat.
TEST(Wire, presenceRoundTrip)
{
    Presence m;
    m.jid = "123@g.us";
    m.participant = "79001234567@s.whatsapp.net";
    m.state = "composing";
    m.lastSeen = 1790000000;
    m.online = -1;
    Frame f = onlyFrame(encode(0, m));
    EXPECT_EQ(int(f.type), int(Type::Presence));
    Presence m2;
    decode(f.body, m2);
    EXPECT_EQ(m2.jid, m.jid);
    EXPECT_EQ(m2.participant, m.participant);
    EXPECT_EQ(m2.state, m.state);
    EXPECT_EQ(m2.lastSeen, m.lastSeen);
    EXPECT_EQ(m2.online, -1);
}

TEST(Wire, rejectsHugeListCount)
{
    const std::string body = std::string(8, '\0') + std::string("\xff\xff\xff\xff", 4);
    Changed c;
    EXPECT_THROW(decode(body, c), Error);
}

// ---- SupRT's own frames ----------------------------------------------------

TEST(Wire, SelfTestRoundTrip)
{
    Frame f = onlyFrame(encode(7, SelfTest()));
    EXPECT_EQ(f.type, Type::SelfTest);
    EXPECT_EQ(f.reqId, 7u);
    EXPECT_TRUE(f.body.empty());
}

TEST(Wire, SelfTestReportRoundTrip)
{
    SelfTestReport r;
    r.text = "exception ok\ntls FAIL timeout\n";
    Frame f = onlyFrame(encode(9, r));
    EXPECT_EQ(f.type, Type::SelfTestReport);
    EXPECT_EQ(f.reqId, 9u);
    SelfTestReport back;
    decode(f.body, back);
    EXPECT_EQ(back.text, r.text);
}

TEST(Wire, SelfTestReportTruncatedThrows)
{
    SelfTestReport r;
    r.text = "abc";
    Frame f = onlyFrame(encode(1, r));
    SelfTestReport back;
    EXPECT_THROW(decode(f.body.substr(0, f.body.size() - 1), back), Error);
}

TEST(Wire, NotifyRoundTrip)
{
    Notify n;
    n.jid = "79001234567@s.whatsapp.net";
    n.title = "Ann";
    n.body = "Bob: hi <&>";
    n.unread = 3;
    n.clear = false;
    Frame f = onlyFrame(encode(0, n));
    EXPECT_EQ(f.type, Type::Notify);
    Notify back;
    decode(f.body, back);
    EXPECT_EQ(back.jid, n.jid);
    EXPECT_EQ(back.title, n.title);
    EXPECT_EQ(back.body, n.body);
    EXPECT_EQ(back.unread, 3);
    EXPECT_FALSE(back.clear);

    Notify clear;
    clear.jid = n.jid;
    clear.clear = true;
    decode(onlyFrame(encode(0, clear)).body, back);
    EXPECT_TRUE(back.clear);
    EXPECT_EQ(back.unread, 0);
}

// ---- calls (voip spec §3.3)

TEST(Wire, ReplyCarriesAValueOnlyWhenItHasOne)
{
    Reply r;
    r.value = "123@g.us";
    Reply back;
    decode(onlyFrame(encode(1, r)).body, back);
    EXPECT_TRUE(back.ok());
    EXPECT_EQ(back.value, "123@g.us");
    Reply plain;
    plain.error = "x";
    const Frame f = onlyFrame(encode(2, plain));
    EXPECT_EQ(f.body.size(), 4u + 4u + 1u);  // code, the error's length, "x": as protocol 15
    decode(f.body, back);
    EXPECT_TRUE(back.value.empty());
}

TEST(Wire, GroupFramesRoundTrip)
{
    CreateGroup c;
    c.subject = "Team";
    c.participants.push_back("1@s.whatsapp.net");
    c.participants.push_back("2@s.whatsapp.net");
    Frame f = onlyFrame(encode(4, c));
    EXPECT_EQ(f.type, Type::CreateGroup);
    CreateGroup c2;
    decode(f.body, c2);
    EXPECT_EQ(c2.subject, "Team");
    EXPECT_EQ(c2.participants, c.participants);

    GroupAction a;
    a.jid = "g@g.us";
    a.action = GroupAction::Remove;
    a.participants.push_back("1@s.whatsapp.net");
    f = onlyFrame(encode(5, a));
    EXPECT_EQ(f.type, Type::GroupAction);
    GroupAction a2;
    decode(f.body, a2);
    EXPECT_EQ(a2.jid, a.jid);
    EXPECT_EQ(int(a2.action), int(GroupAction::Remove));
    EXPECT_TRUE(a2.value.empty());
    EXPECT_EQ(a2.participants, a.participants);

    // Protocol 24: a new group's icon, its file's path as the value.
    GroupAction pic;
    pic.jid = "g@g.us";
    pic.action = GroupAction::Picture;
    pic.value = "C:/Data/outbox/1-group.jpg";
    GroupAction pic2;
    decode(onlyFrame(encode(6, pic)).body, pic2);
    EXPECT_EQ(int(pic2.action), int(GroupAction::Picture));
    EXPECT_EQ(pic2.value, pic.value);

    GroupAction truncated;
    EXPECT_THROW(decode(f.body.substr(0, f.body.size() - 3), truncated), Error);
}

TEST(Wire, CardFramesRoundTrip)
{
    SendLocation l;
    l.jid = "7900@s.whatsapp.net";
    l.latE7 = 557558000;
    l.lonE7 = -376173000;
    l.name = "Here";
    SendLocation l2;
    decode(onlyFrame(encode(1, l)).body, l2);
    EXPECT_EQ(l2.latE7, l.latE7);
    EXPECT_EQ(l2.lonE7, l.lonE7);
    EXPECT_EQ(l2.name, "Here");
    EXPECT_TRUE(l2.address.empty());

    SendContact c;
    c.jid = l.jid;
    c.name = "Ann";
    c.vcard = "BEGIN:VCARD";
    const Frame f = onlyFrame(encode(2, c));
    EXPECT_EQ(f.type, Type::SendContact);
    SendContact c2;
    decode(f.body, c2);
    EXPECT_EQ(c2.vcard, c.vcard);
}

TEST(Wire, PostStatusRoundTrip)
{
    PostStatus m;
    m.text = "busy";
    PostStatus back;
    decode(onlyFrame(encode(3, m)).body, back);
    EXPECT_EQ(back.text, "busy");
}

TEST(Wire, TileStateRoundTrip)
{
    TileState m;
    m.unread = 12;
    m.mediumTile = "C:\\d\\tiles\\m-5.png";
    m.smallTile = "C:\\d\\tiles\\s-5.png";
    m.chats = {"a@s.whatsapp.net", "1-2@g.us"};
    m.wide = {"C:\\d\\tiles\\w-5-0.png", "C:\\d\\tiles\\w-5-1.png"};
    Frame f = onlyFrame(encode(0, m));
    EXPECT_EQ(f.type, Type::TileState);
    TileState back;
    decode(f.body, back);
    EXPECT_EQ(back.unread, 12);
    EXPECT_EQ(back.mediumTile, m.mediumTile);
    EXPECT_EQ(back.smallTile, m.smallTile);
    EXPECT_EQ(back.chats, m.chats);
    EXPECT_EQ(back.wide, m.wide);
}

TEST(Wire, SyncStateRoundTrip)
{
    SyncState m;
    m.stage = SyncStage::Messages;
    m.percent = 45;
    Frame f = onlyFrame(encode(0, m));
    EXPECT_EQ(f.type, Type::SyncState);
    SyncState back;
    decode(f.body, back);
    EXPECT_EQ(back.stage, SyncStage::Messages);
    EXPECT_EQ(back.percent, 45);
    EXPECT_FALSE(back.done);
}

TEST(Wire, StartCallRoundTrip)
{
    StartCall m;
    m.jid = "7900@s.whatsapp.net";
    m.video = true;
    Frame f = onlyFrame(encode(7, m));
    EXPECT_EQ(f.type, Type::StartCall);
    EXPECT_EQ(f.reqId, 7u);
    StartCall back;
    decode(f.body, back);
    EXPECT_EQ(back.jid, m.jid);
    EXPECT_TRUE(back.video);
}

TEST(Wire, CallIdFramesRoundTrip)
{
    AcceptCall a;
    a.callId = "ABC123";
    RejectCall r;
    r.callId = "ABC123";
    EndCall e;
    e.callId = "ABC123";
    Frame fa = onlyFrame(encode(1, a)), fr = onlyFrame(encode(2, r)), fe = onlyFrame(encode(3, e));
    EXPECT_EQ(fa.type, Type::AcceptCall);
    EXPECT_EQ(fr.type, Type::RejectCall);
    EXPECT_EQ(fe.type, Type::EndCall);
    AcceptCall ba;
    RejectCall br;
    EndCall be;
    decode(fa.body, ba);
    decode(fr.body, br);
    decode(fe.body, be);
    EXPECT_EQ(ba.callId, "ABC123");
    EXPECT_EQ(br.callId, "ABC123");
    EXPECT_EQ(be.callId, "ABC123");
}

TEST(Wire, CallTogglesRoundTrip)
{
    SetCallMuted mu;
    mu.callId = "C";
    mu.muted = true;
    SetCallVideo v;
    v.callId = "C";
    v.on = true;
    AnswerVideoUpgrade u;
    u.callId = "C";
    u.accept = true;
    SetCallOrientation o;
    o.callId = "C";
    o.quarterTurns = 3;
    Frame fm = onlyFrame(encode(0, mu)), fv = onlyFrame(encode(0, v)), fu = onlyFrame(encode(0, u)),
          fo = onlyFrame(encode(0, o));
    EXPECT_EQ(fm.type, Type::SetCallMuted);
    EXPECT_EQ(fv.type, Type::SetCallVideo);
    EXPECT_EQ(fu.type, Type::AnswerVideoUpgrade);
    EXPECT_EQ(fo.type, Type::SetCallOrientation);
    SetCallMuted bm;
    SetCallVideo bv;
    AnswerVideoUpgrade bu;
    SetCallOrientation bo;
    decode(fm.body, bm);
    decode(fv.body, bv);
    decode(fu.body, bu);
    decode(fo.body, bo);
    EXPECT_TRUE(bm.muted);
    EXPECT_TRUE(bv.on);
    EXPECT_TRUE(bu.accept);
    EXPECT_EQ(bo.quarterTurns, 3);
    EXPECT_EQ(bo.callId, "C");
}

TEST(Wire, CallStateRoundTrip)
{
    CallState s;
    s.callId = "ABC123";
    s.jid = "7900@s.whatsapp.net";
    s.incoming = true;
    s.video = true;
    s.phase = CallPhase::Ended;
    s.reason = "server:439";
    s.muted = true;
    s.peerMuted = true;
    s.sendingVideo = true;
    s.peerVideo = true;
    s.upgradeRequested = true;
    s.peerOrientation = 2;
    s.startedAt = 1731000000000LL;
    Frame f = onlyFrame(encode(0, s));
    EXPECT_EQ(f.type, Type::CallState);
    CallState b;
    decode(f.body, b);
    EXPECT_EQ(b.callId, s.callId);
    EXPECT_EQ(b.jid, s.jid);
    EXPECT_TRUE(b.incoming);
    EXPECT_TRUE(b.video);
    EXPECT_EQ(b.phase, CallPhase::Ended);
    EXPECT_EQ(b.reason, "server:439");
    EXPECT_TRUE(b.muted);
    EXPECT_TRUE(b.peerMuted);
    EXPECT_TRUE(b.sendingVideo);
    EXPECT_TRUE(b.peerVideo);
    EXPECT_TRUE(b.upgradeRequested);
    EXPECT_EQ(b.peerOrientation, 2);
    EXPECT_EQ(b.startedAt, 1731000000000LL);
}

TEST(Wire, CallStateTruncatedThrows)
{
    CallState s;
    s.callId = "ABC123";
    Frame f = onlyFrame(encode(0, s));
    CallState b;
    EXPECT_THROW(decode(f.body.substr(0, f.body.size() - 1), b), Error);
}
