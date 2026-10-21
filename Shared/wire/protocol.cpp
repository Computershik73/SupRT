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
    return Writer(Reply::kType, reqId).u32(static_cast<uint32_t>(m.code)).str(m.error).finish();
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

}} // namespace sup::wire
