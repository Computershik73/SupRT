#include "wire/protocol.h"

namespace sup { namespace wire {
namespace {

void done(const Reader &r)
{
    if (!r.atEnd())
        throw Error("wire: trailing bytes");
}

std::string empty(Type type, uint32_t reqId)
{
    return Writer(type, reqId).finish();
}

} // namespace

// ----- encode: field order is Sup's, and is the wire contract ---------------

std::string encode(uint32_t reqId, const Hello &m)
{
    return Writer(Hello::kType, reqId).u32(m.protocol).u32(m.schema).finish();
}

std::string encode(uint32_t reqId, const Reply &m)
{
    Writer w(Reply::kType, reqId);
    w.u32(static_cast<uint32_t>(m.code)).str(m.error);
    if (!m.value.empty())
        w.str(m.value);  // protocol 16; a Reply without it reads as before
    return w.finish();
}

std::string encode(uint32_t reqId, const State &m)
{
    return Writer(State::kType, reqId)
        .u8(static_cast<uint8_t>(m.conn))
        .str(m.me)
        .str(m.qr)
        .str(m.pairingCode)
        .str(m.error)
        .finish();
}

std::string encode(uint32_t reqId, const Changed &m)
{
    Writer w(Changed::kType, reqId);
    w.i64(m.seq).u32(static_cast<uint32_t>(m.chats.size()));
    for (size_t i = 0; i < m.chats.size(); ++i)
        w.i64(m.chats[i]);
    return w.finish();
}

std::string encode(uint32_t reqId, const Login &) { return empty(Login::kType, reqId); }
std::string encode(uint32_t reqId, const Logout &) { return empty(Logout::kType, reqId); }

std::string encode(uint32_t reqId, const RequestPairingCode &m)
{
    return Writer(RequestPairingCode::kType, reqId).str(m.phone).finish();
}

std::string encode(uint32_t reqId, const SendText &m)
{
    return Writer(SendText::kType, reqId).str(m.jid).str(m.text).i64(m.quotedMsgId).finish();
}

std::string encode(uint32_t reqId, const SendMedia &m)
{
    return Writer(SendMedia::kType, reqId).str(m.jid).str(m.path).u32(uint32_t(m.type)).str(m.caption).finish();
}

std::string encode(uint32_t reqId, const React &m)
{
    return Writer(React::kType, reqId).i64(m.msgId).str(m.emoji).finish();
}

std::string encode(uint32_t reqId, const EditMessage &m)
{
    return Writer(EditMessage::kType, reqId).i64(m.msgId).str(m.text).finish();
}

std::string encode(uint32_t reqId, const DeleteMessage &m)
{
    return Writer(DeleteMessage::kType, reqId).i64(m.msgId).u8(m.forEveryone ? 1 : 0).finish();
}

std::string encode(uint32_t reqId, const MarkRead &m)
{
    return Writer(MarkRead::kType, reqId).str(m.jid).finish();
}

std::string encode(uint32_t reqId, const SetActiveChat &m)
{
    return Writer(SetActiveChat::kType, reqId).str(m.jid).finish();
}

std::string encode(uint32_t reqId, const SetForeground &m)
{
    return Writer(SetForeground::kType, reqId).u8(m.on ? 1 : 0).finish();
}

std::string encode(uint32_t reqId, const FetchHistory &m)
{
    return Writer(FetchHistory::kType, reqId).str(m.jid).finish();
}

std::string encode(uint32_t reqId, const DownloadMedia &m)
{
    return Writer(DownloadMedia::kType, reqId).i64(m.msgId).finish();
}

std::string encode(uint32_t reqId, const Thumbnail &m)
{
    return Writer(Thumbnail::kType, reqId).i64(m.msgId).finish();
}

std::string encode(uint32_t reqId, const ThumbData &m)
{
    return Writer(ThumbData::kType, reqId).i64(m.msgId).str(m.jpeg).finish();
}

std::string encode(uint32_t reqId, const Progress &m)
{
    return Writer(Progress::kType, reqId).i64(m.msgId).i64(m.done).i64(m.total).finish();
}

std::string encode(uint32_t reqId, const FetchAvatar &m)
{
    return Writer(FetchAvatar::kType, reqId).str(m.jid).finish();
}

std::string encode(uint32_t reqId, const FetchProfile &m)
{
    return Writer(FetchProfile::kType, reqId).str(m.jid).finish();
}

std::string encode(uint32_t reqId, const Profile &m)
{
    return Writer(Profile::kType, reqId).str(m.jid).str(m.photo).str(m.about).i64(m.since).str(m.name).finish();
}

std::string encode(uint32_t reqId, const UpdateProfile &m)
{
    return Writer(UpdateProfile::kType, reqId).u8(m.field).str(m.value).finish();
}

std::string encode(uint32_t reqId, const Presence &m)
{
    return Writer(Presence::kType, reqId)
        .str(m.jid)
        .str(m.participant)
        .str(m.state)
        .i64(m.lastSeen)
        .u32(static_cast<uint32_t>(m.online))
        .finish();
}

std::string encode(uint32_t reqId, const NetworkChanged &m)
{
    return Writer(NetworkChanged::kType, reqId).u8(m.up ? 1 : 0).finish();
}

std::string encode(uint32_t reqId, const Suspend &) { return empty(Suspend::kType, reqId); }
std::string encode(uint32_t reqId, const Resume &) { return empty(Resume::kType, reqId); }
std::string encode(uint32_t reqId, const SelfTest &) { return empty(SelfTest::kType, reqId); }

std::string encode(uint32_t reqId, const SelfTestReport &m)
{
    return Writer(SelfTestReport::kType, reqId).str(m.text).finish();
}

std::string encode(uint32_t reqId, const Notify &m)
{
    return Writer(Notify::kType, reqId).str(m.jid).str(m.title).str(m.body).i64(m.unread).u8(m.clear ? 1 : 0).finish();
}

std::string encode(uint32_t reqId, const StartCall &m)
{
    return Writer(StartCall::kType, reqId)
        .str(m.jid)
        .u8(m.video ? 1 : 0)
        .finish();
}

std::string encode(uint32_t reqId, const AcceptCall &m)
{
    return Writer(AcceptCall::kType, reqId)
        .str(m.callId)
        .finish();
}

std::string encode(uint32_t reqId, const RejectCall &m)
{
    return Writer(RejectCall::kType, reqId)
        .str(m.callId)
        .finish();
}

std::string encode(uint32_t reqId, const EndCall &m)
{
    return Writer(EndCall::kType, reqId)
        .str(m.callId)
        .finish();
}

std::string encode(uint32_t reqId, const SetCallMuted &m)
{
    return Writer(SetCallMuted::kType, reqId)
        .str(m.callId)
        .u8(m.muted ? 1 : 0)
        .finish();
}

std::string encode(uint32_t reqId, const SetCallVideo &m)
{
    return Writer(SetCallVideo::kType, reqId)
        .str(m.callId)
        .u8(m.on ? 1 : 0)
        .finish();
}

std::string encode(uint32_t reqId, const AnswerVideoUpgrade &m)
{
    return Writer(AnswerVideoUpgrade::kType, reqId)
        .str(m.callId)
        .u8(m.accept ? 1 : 0)
        .finish();
}

std::string encode(uint32_t reqId, const SetCallOrientation &m)
{
    return Writer(SetCallOrientation::kType, reqId)
        .str(m.callId)
        .u8(m.quarterTurns)
        .finish();
}

std::string encode(uint32_t reqId, const CallState &m)
{
    return Writer(CallState::kType, reqId)
        .str(m.callId)
        .str(m.jid)
        .u8(m.incoming ? 1 : 0)
        .u8(m.video ? 1 : 0)
        .u8(static_cast<uint8_t>(m.phase))
        .str(m.reason)
        .u8(m.muted ? 1 : 0)
        .u8(m.peerMuted ? 1 : 0)
        .u8(m.sendingVideo ? 1 : 0)
        .u8(m.peerVideo ? 1 : 0)
        .u8(m.upgradeRequested ? 1 : 0)
        .u8(m.peerOrientation)
        .i64(m.startedAt)
        .finish();
}

// ----- decode ---------------------------------------------------------------

void decode(const std::string &body, Hello &m)
{
    Reader r(body);
    m.protocol = r.u32();
    m.schema = r.u32();
    done(r);
}

void decode(const std::string &body, Reply &m)
{
    Reader r(body);
    m.code = static_cast<ErrorCode>(r.u32());
    m.error = r.str();
    m.value = r.atEnd() ? std::string() : r.str();
    done(r);
}

void decode(const std::string &body, State &m)
{
    Reader r(body);
    m.conn = static_cast<Conn>(r.u8());
    m.me = r.str();
    m.qr = r.str();
    m.pairingCode = r.str();
    m.error = r.str();
    done(r);
}

void decode(const std::string &body, Changed &m)
{
    Reader r(body);
    m.seq = r.i64();
    const uint32_t n = r.u32();
    if (n > kMaxFrame / 8)
        throw Error("wire: bad list length");
    m.chats.clear();
    m.chats.reserve(n);
    for (uint32_t i = 0; i < n; ++i)
        m.chats.push_back(r.i64());
    done(r);
}

void decode(const std::string &body, RequestPairingCode &m)
{
    Reader r(body);
    m.phone = r.str();
    done(r);
}

void decode(const std::string &body, SendText &m)
{
    Reader r(body);
    m.jid = r.str();
    m.text = r.str();
    m.quotedMsgId = r.i64();
    done(r);
}

void decode(const std::string &body, SendMedia &m)
{
    Reader r(body);
    m.jid = r.str();
    m.path = r.str();
    m.type = static_cast<int32_t>(r.u32());
    m.caption = r.str();
    done(r);
}

void decode(const std::string &body, React &m)
{
    Reader r(body);
    m.msgId = r.i64();
    m.emoji = r.str();
    done(r);
}

void decode(const std::string &body, EditMessage &m)
{
    Reader r(body);
    m.msgId = r.i64();
    m.text = r.str();
    done(r);
}

void decode(const std::string &body, DeleteMessage &m)
{
    Reader r(body);
    m.msgId = r.i64();
    m.forEveryone = r.u8() != 0;
    done(r);
}

void decode(const std::string &body, MarkRead &m)
{
    Reader r(body);
    m.jid = r.str();
    done(r);
}

void decode(const std::string &body, SetActiveChat &m)
{
    Reader r(body);
    m.jid = r.str();
    done(r);
}

void decode(const std::string &body, SetForeground &m)
{
    Reader r(body);
    m.on = r.u8() != 0;
    done(r);
}

void decode(const std::string &body, FetchHistory &m)
{
    Reader r(body);
    m.jid = r.str();
    done(r);
}

void decode(const std::string &body, DownloadMedia &m)
{
    Reader r(body);
    m.msgId = r.i64();
    done(r);
}

void decode(const std::string &body, Thumbnail &m)
{
    Reader r(body);
    m.msgId = r.i64();
    done(r);
}

void decode(const std::string &body, ThumbData &m)
{
    Reader r(body);
    m.msgId = r.i64();
    m.jpeg = r.str();
    done(r);
}

void decode(const std::string &body, Progress &m)
{
    Reader r(body);
    m.msgId = r.i64();
    m.done = r.i64();
    m.total = r.i64();
    done(r);
}

void decode(const std::string &body, FetchAvatar &m)
{
    Reader r(body);
    m.jid = r.str();
    done(r);
}

void decode(const std::string &body, FetchProfile &m)
{
    Reader r(body);
    m.jid = r.str();
    done(r);
}

void decode(const std::string &body, Profile &m)
{
    Reader r(body);
    m.jid = r.str();
    m.photo = r.str();
    m.about = r.str();
    m.since = r.i64();
    m.name = r.str();
    done(r);
}

void decode(const std::string &body, UpdateProfile &m)
{
    Reader r(body);
    m.field = r.u8();
    m.value = r.str();
    done(r);
}

void decode(const std::string &body, Presence &m)
{
    Reader r(body);
    m.jid = r.str();
    m.participant = r.str();
    m.state = r.str();
    m.lastSeen = r.i64();
    m.online = static_cast<int32_t>(r.u32());
    done(r);
}

void decode(const std::string &body, NetworkChanged &m)
{
    Reader r(body);
    m.up = r.u8() != 0;
    done(r);
}

void decode(const std::string &body, SelfTestReport &m)
{
    Reader r(body);
    m.text = r.str();
    done(r);
}

void decode(const std::string &body, Notify &m)
{
    Reader r(body);
    m.jid = r.str();
    m.title = r.str();
    m.body = r.str();
    m.unread = r.i64();
    m.clear = r.u8() != 0;
    done(r);
}

void decode(const std::string &body, StartCall &m)
{
    Reader r(body);
    m.jid = r.str();
    m.video = r.u8() != 0;
    done(r);
}

void decode(const std::string &body, AcceptCall &m)
{
    Reader r(body);
    m.callId = r.str();
    done(r);
}

void decode(const std::string &body, RejectCall &m)
{
    Reader r(body);
    m.callId = r.str();
    done(r);
}

void decode(const std::string &body, EndCall &m)
{
    Reader r(body);
    m.callId = r.str();
    done(r);
}

void decode(const std::string &body, SetCallMuted &m)
{
    Reader r(body);
    m.callId = r.str();
    m.muted = r.u8() != 0;
    done(r);
}

void decode(const std::string &body, SetCallVideo &m)
{
    Reader r(body);
    m.callId = r.str();
    m.on = r.u8() != 0;
    done(r);
}

void decode(const std::string &body, AnswerVideoUpgrade &m)
{
    Reader r(body);
    m.callId = r.str();
    m.accept = r.u8() != 0;
    done(r);
}

void decode(const std::string &body, SetCallOrientation &m)
{
    Reader r(body);
    m.callId = r.str();
    m.quarterTurns = r.u8();
    done(r);
}

void decode(const std::string &body, CallState &m)
{
    Reader r(body);
    m.callId = r.str();
    m.jid = r.str();
    m.incoming = r.u8() != 0;
    m.video = r.u8() != 0;
    m.phase = static_cast<CallPhase>(r.u8());
    m.reason = r.str();
    m.muted = r.u8() != 0;
    m.peerMuted = r.u8() != 0;
    m.sendingVideo = r.u8() != 0;
    m.peerVideo = r.u8() != 0;
    m.upgradeRequested = r.u8() != 0;
    m.peerOrientation = r.u8();
    m.startedAt = r.i64();
    done(r);
}

namespace {

void putList(Writer &w, const std::vector<std::string> &list)
{
    w.u32(static_cast<uint32_t>(list.size()));
    for (size_t i = 0; i < list.size(); ++i)
        w.str(list[i]);
}

std::vector<std::string> takeList(Reader &r)
{
    const uint32_t n = r.u32();
    std::vector<std::string> list;
    for (uint32_t i = 0; i < n; ++i)
        list.push_back(r.str());  // a short body throws before a huge n allocates
    return list;
}

} // namespace

std::string encode(uint32_t reqId, const CreateGroup &m)
{
    Writer w(CreateGroup::kType, reqId);
    w.str(m.subject);
    putList(w, m.participants);
    return w.finish();
}

std::string encode(uint32_t reqId, const GroupAction &m)
{
    Writer w(GroupAction::kType, reqId);
    w.str(m.jid).u8(m.action).str(m.value);
    putList(w, m.participants);
    return w.finish();
}

void decode(const std::string &body, CreateGroup &m)
{
    Reader r(body);
    m.subject = r.str();
    m.participants = takeList(r);
    done(r);
}

void decode(const std::string &body, GroupAction &m)
{
    Reader r(body);
    m.jid = r.str();
    m.action = r.u8();
    m.value = r.str();
    m.participants = takeList(r);
    done(r);
}

std::string encode(uint32_t reqId, const SendLocation &m)
{
    return Writer(SendLocation::kType, reqId).str(m.jid).i64(m.latE7).i64(m.lonE7).str(m.name).str(m.address).finish();
}

std::string encode(uint32_t reqId, const SendContact &m)
{
    return Writer(SendContact::kType, reqId).str(m.jid).str(m.name).str(m.vcard).finish();
}

void decode(const std::string &body, SendLocation &m)
{
    Reader r(body);
    m.jid = r.str();
    m.latE7 = r.i64();
    m.lonE7 = r.i64();
    m.name = r.str();
    m.address = r.str();
    done(r);
}

void decode(const std::string &body, SendContact &m)
{
    Reader r(body);
    m.jid = r.str();
    m.name = r.str();
    m.vcard = r.str();
    done(r);
}

std::string encode(uint32_t reqId, const PostStatus &m)
{
    return Writer(PostStatus::kType, reqId).str(m.text).finish();
}

void decode(const std::string &body, PostStatus &m)
{
    Reader r(body);
    m.text = r.str();
    done(r);
}

std::string encode(uint32_t reqId, const TileState &m)
{
    Writer w(TileState::kType, reqId);
    w.i64(m.unread).str(m.mediumTile).str(m.smallTile);
    putList(w, m.chats);
    putList(w, m.wide);
    return w.finish();
}

void decode(const std::string &body, TileState &m)
{
    Reader r(body);
    m.unread = r.i64();
    m.mediumTile = r.str();
    m.smallTile = r.str();
    m.chats = takeList(r);
    m.wide = takeList(r);
    done(r);
}

std::string encode(uint32_t reqId, const ClearCalls &)
{
    return Writer(ClearCalls::kType, reqId).finish();
}

void decode(const std::string &body, ClearCalls &)
{
    Reader r(body);
    done(r);
}

std::string encode(uint32_t reqId, const ChatAction &m)
{
    return Writer(ChatAction::kType, reqId).str(m.jid).u8(m.action).i64(m.value).finish();
}

void decode(const std::string &body, ChatAction &m)
{
    Reader r(body);
    m.jid = r.str();
    m.action = r.u8();
    m.value = r.i64();
    done(r);
}

std::string encode(uint32_t reqId, const StarMessage &m)
{
    return Writer(StarMessage::kType, reqId).i64(m.msgId).u8(m.on ? 1 : 0).finish();
}

void decode(const std::string &body, StarMessage &m)
{
    Reader r(body);
    m.msgId = r.i64();
    m.on = r.u8() != 0;
    done(r);
}

std::string encode(uint32_t reqId, const EditContact &m)
{
    return Writer(EditContact::kType, reqId).str(m.jid).str(m.firstName).str(m.fullName).finish();
}

void decode(const std::string &body, EditContact &m)
{
    Reader r(body);
    m.jid = r.str();
    m.firstName = r.str();
    m.fullName = r.str();
    done(r);
}

std::string encode(uint32_t reqId, const CancelDownload &m)
{
    return Writer(CancelDownload::kType, reqId).i64(m.msgId).finish();
}

void decode(const std::string &body, CancelDownload &m)
{
    Reader r(body);
    m.msgId = r.i64();
    done(r);
}

std::string encode(uint32_t reqId, const SyncState &m)
{
    return Writer(SyncState::kType, reqId).u8(static_cast<uint8_t>(m.stage)).u8(m.percent).u8(m.done ? 1 : 0).finish();
}

void decode(const std::string &body, SyncState &m)
{
    Reader r(body);
    m.stage = static_cast<SyncStage>(r.u8());
    m.percent = r.u8();
    m.done = r.u8() != 0;
    done(r);
}

}} // namespace sup::wire
